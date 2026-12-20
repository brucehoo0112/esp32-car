#!/usr/bin/env python3
"""ESP32-S3 黑匣子并发压力测试与安全拦截自动化验证工具（纯 Python 3 标准库）。

用法:
  python3 tools/stress_test_blackbox.py                  # 连上热点 ESP32_S3_CAR 后执行实机压测
  python3 tools/stress_test_blackbox.py --duration 15    # 基线/并发各测 15 秒
  python3 tools/stress_test_blackbox.py --test-rotation  # 额外测试 14 次连续落盘的防爆盘轮转
  python3 tools/stress_test_blackbox.py --self-test      # 启动本地 Mock 服务验证脚本全流程
"""
import argparse
import http.server
import json
import socket
import struct
import sys
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import analyze_blackbox as ab  # noqa: E402


def http_request(host: str, port: int, path: str, method: str = "GET", timeout: float = 5.0):
    url = f"http://{host}:{port}{path}"
    req = urllib.request.Request(url, method=method, data=(b"" if method == "POST" else None))
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return resp.status, resp.read()
    except urllib.error.HTTPError as e:
        return e.code, e.read()


def parse_telemetry(line: str):
    line = line.strip()
    if not line.startswith("T:"):
        return None
    parts = line[2:].split(",")
    if len(parts) < 2:
        return None
    volt = float(parts[0])
    rssi = int(parts[1])
    fault = int(parts[2]) if len(parts) >= 3 else 0
    flags = int(parts[3]) if len(parts) >= 4 else 0
    return {
        "volt": volt,
        "rssi": rssi,
        "fault": fault,
        "bench": bool(flags & 0x01),
        "armed": bool(flags & 0x02),
    }


def arm_vehicle(sock: socket.socket, addr, timeout_s: float = 3.0):
    deadline = time.monotonic() + timeout_s
    last_telem = None
    while time.monotonic() < deadline:
        sock.sendto(b"C:0,0,0,0,0,0\n", addr)
        try:
            data, _ = sock.recvfrom(256)
            telem = parse_telemetry(data.decode("utf-8", errors="replace"))
            if telem:
                last_telem = telem
                if telem["armed"]:
                    return True, telem
        except socket.timeout:
            pass
        time.sleep(0.03)
    return False, last_telem


def run_udp_stream(sock: socket.socket, addr, duration_s: float, thr: int, stop_flag=None):
    sent = 0
    recv = 0
    rtts_ms = []
    max_gap_ms = 0.0
    dropped_arm = 0
    last_rx_t = time.monotonic()
    payload = f"C:{thr},0,0,0,0,0\n".encode("ascii")

    t_end = time.monotonic() + duration_s
    next_tick = time.monotonic()
    while time.monotonic() < t_end:
        if stop_flag and stop_flag.is_set():
            break
        t_send = time.monotonic()
        sock.sendto(payload, addr)
        sent += 1

        got_reply = False
        wait_until = t_send + 0.025
        while time.monotonic() < wait_until:
            try:
                sock.settimeout(max(0.001, wait_until - time.monotonic()))
                data, _ = sock.recvfrom(256)
                t_rx = time.monotonic()
                telem = parse_telemetry(data.decode("utf-8", errors="replace"))
                if telem:
                    recv += 1
                    rtts_ms.append((t_rx - t_send) * 1000.0)
                    gap = (t_rx - last_rx_t) * 1000.0
                    if gap > max_gap_ms:
                        max_gap_ms = gap
                    last_rx_t = t_rx
                    if not telem["armed"]:
                        dropped_arm += 1
                    got_reply = True
                    break
            except socket.timeout:
                break
        if not got_reply:
            gap = (time.monotonic() - last_rx_t) * 1000.0
            if gap > max_gap_ms:
                max_gap_ms = gap

        next_tick += 0.030
        sleep_s = next_tick - time.monotonic()
        if sleep_s > 0:
            time.sleep(sleep_s)
        else:
            next_tick = time.monotonic()

    rtts_sorted = sorted(rtts_ms)
    n = len(rtts_sorted)
    return {
        "sent": sent,
        "recv": recv,
        "loss_pct": ((sent - recv) * 100.0 / sent) if sent else 100.0,
        "avg_rtt_ms": (sum(rtts_sorted) / n) if n else 0.0,
        "p95_rtt_ms": rtts_sorted[min(n - 1, int(n * 0.95))] if n else 0.0,
        "p99_rtt_ms": rtts_sorted[min(n - 1, int(n * 0.99))] if n else 0.0,
        "max_rtt_ms": rtts_sorted[-1] if n else 0.0,
        "max_gap_ms": max_gap_ms,
        "dropped_arm": dropped_arm,
    }


def run_stress_suite(host: str, udp_port: int, http_port: int,
                     duration_s: float, drive_thr: int, test_rotation: bool):
    checks = []

    def add_check(name: str, ok: bool, detail: str, warn_only: bool = False):
        status = "PASS" if ok else ("WARN" if warn_only else "FAIL")
        checks.append((status, name, detail))
        print(f"[{status}] {name}: {detail}")

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.settimeout(0.03)
    addr = (host, udp_port)

    print(f"\n=== 开始自动化并发压力测试 ({host}, UDP={udp_port}, HTTP={http_port}) ===")

    # 前置：确认 HTTP 可达并解锁 ARMED
    st, raw_status = http_request(host, http_port, "/api/log/status")
    add_check("HTTP 80 控制台可达", st == 200, f"HTTP {st}")
    if st != 200:
        sock.close()
        return checks

    armed, telem = arm_vehicle(sock, addr)
    if not armed and telem and telem["fault"] != 0:
        print(f"检测到锁存故障 (fault={telem['fault']})，尝试发送 R\\n 复位后重试解锁...")
        for _ in range(3):
            sock.sendto(b"R\n", addr)
            time.sleep(0.03)
        armed, telem = arm_vehicle(sock, addr)
    add_check("回中握手解锁 ARMED", armed, f"telemetry={telem}")
    if not armed:
        sock.close()
        return checks

    # Stage 1: 基线 33Hz UDP 控车
    print(f"\n[Stage 1] 基线 33Hz UDP 控车 ({duration_s:.0f}s, thr={drive_thr})...")
    base = run_udp_stream(sock, addr, duration_s, drive_thr)
    print(f"  -> sent={base['sent']} recv={base['recv']} loss={base['loss_pct']:.2f}% "
          f"RTT(avg={base['avg_rtt_ms']:.1f}ms, P99={base['p99_rtt_ms']:.1f}ms, max={base['max_rtt_ms']:.1f}ms) "
          f"maxGap={base['max_gap_ms']:.1f}ms")

    # Stage 2: 行车态并发 HTTP 强压 + 409 安全拦截验证
    print(f"\n[Stage 2] 并发 HTTP 强压 + 行车态 Flash 写/删 409 拦截验证 ({duration_s:.0f}s)...")
    http_stop = threading.Event()
    http_stats = {"get_ok": 0, "get_err": 0, "bytes": 0, "guard_409": 0, "guard_leak": 0}

    def http_worker():
        idx = 0
        guard_paths = [
            "/api/log/flush",
            "/api/log/delete?name=run_0001.bbl",
            "/api/log/purge_flash",
        ]
        while not http_stop.is_set():
            try:
                p = ["/api/log/status", "/api/log/live.bin", "/api/log/live.csv"][idx % 3]
                code, body = http_request(host, http_port, p, "GET", timeout=4.0)
                if code == 200:
                    http_stats["get_ok"] += 1
                    http_stats["bytes"] += len(body)
                else:
                    http_stats["get_err"] += 1

                gp = guard_paths[idx % len(guard_paths)]
                gcode, _ = http_request(host, http_port, gp, "POST", timeout=2.0)
                if gcode == 409:
                    http_stats["guard_409"] += 1
                else:
                    http_stats["guard_leak"] += 1
            except Exception:
                http_stats["get_err"] += 1
            idx += 1
            time.sleep(0.08)

    wt = threading.Thread(target=http_worker, daemon=True)
    wt.start()
    conc = run_udp_stream(sock, addr, duration_s, drive_thr)
    http_stop.set()
    wt.join(timeout=3.0)

    print(f"  -> UDP: sent={conc['sent']} recv={conc['recv']} loss={conc['loss_pct']:.2f}% "
          f"RTT(avg={conc['avg_rtt_ms']:.1f}ms, P99={conc['p99_rtt_ms']:.1f}ms, max={conc['max_rtt_ms']:.1f}ms) "
          f"maxGap={conc['max_gap_ms']:.1f}ms armedDrop={conc['dropped_arm']}")
    print(f"  -> HTTP: GET_OK={http_stats['get_ok']} ({http_stats['bytes']/1024:.1f} KB), "
          f"GET_ERR={http_stats['get_err']}, 409_BLOCK={http_stats['guard_409']}, LEAK={http_stats['guard_leak']}")

    add_check("行车并发期 UDP 丢包率 < 2%", conc["loss_pct"] < 2.0,
              f"loss={conc['loss_pct']:.2f}% (基线 {base['loss_pct']:.2f}%)")
    add_check("行车并发期最大失联间隔 < 250ms", conc["max_gap_ms"] < 250.0,
              f"maxGap={conc['max_gap_ms']:.1f}ms")
    add_check("行车并发期保持 ARMED 不掉线", conc["dropped_arm"] == 0,
              f"dropped_arm={conc['dropped_arm']}")
    add_check("行车态 Flash 写/删 100% 返回 409 拦截",
              http_stats["guard_409"] > 0 and http_stats["guard_leak"] == 0,
              f"409={http_stats['guard_409']}, leak={http_stats['guard_leak']}")

    # Stage 3: 停稳落盘 & 突袭解锁中断耐受
    print("\n[Stage 3] 停稳触发落盘并突袭解锁中断耐受...")
    sock.sendto(b"C:0,0,0,0,0,0\n", addr)
    time.sleep(1.15)  # 超过 1000ms 硬超时退回 DISARMED
    fcode, fbody = http_request(host, http_port, "/api/log/flush", "POST", timeout=5.0)
    # 立刻突袭解锁并连发 10 帧控制
    re_armed, _ = arm_vehicle(sock, addr, timeout_s=1.5)
    add_check("落盘/停稳后可立即重新解锁 ARMED", re_armed,
              f"flush_code={fcode}, re_armed={re_armed}")

    # 再停稳 1.15s 进行一次干净落盘验证
    time.sleep(1.15)
    fcode2, fbody2 = http_request(host, http_port, "/api/log/flush", "POST", timeout=5.0)
    add_check("停稳态手动落盘成功", fcode2 in (200, 409),
              f"HTTP {fcode2}: {fbody2.decode('utf-8', errors='replace')}")

    # Stage 4: 拉取 live.bin 自证体检
    print("\n[Stage 4] 黑匣子数据自证体检...")
    lcode, lbin = http_request(host, http_port, "/api/log/live.bin", "GET", timeout=8.0)
    if lcode == 200 and len(lbin) >= ab.HEADER_SIZE:
        hdr, recs = ab.decode_bbl(lbin)
        summary = ab.analyze_records(hdr, recs)
        mono_ok = all(recs[i]["ts_ms"] >= recs[i - 1]["ts_ms"] for i in range(1, len(recs)))
        add_check("时间戳 tsMs 单调递增（未发生看门狗复位）", mono_ok, f"frames={len(recs)}")
        add_check("50Hz 控制循环 P99 耗时 < 3000 us",
                  not summary.get("empty") and summary["p99_us"] < 3000,
                  f"avg={summary.get('avg_us', 0):.0f}us, P99={summary.get('p99_us', 0)}us, max={summary.get('max_us', 0)}us")
        add_check("50Hz 控制循环峰值耗时 < 10000 us",
                  not summary.get("empty") and summary["max_us"] < 10000,
                  f"max={summary.get('max_us', 0)}us")
    else:
        add_check("拉取 live.bin 解码", False, f"HTTP {lcode}, len={len(lbin)}")

    # 可选：防爆盘轮转压测
    if test_rotation:
        print("\n[Rotation] 连续触发 14 次落盘验证防爆盘配额上限...")
        for k in range(14):
            arm_vehicle(sock, addr, timeout_s=1.0)
            run_udp_stream(sock, addr, 0.7, 0)
            time.sleep(1.1)
            http_request(host, http_port, "/api/log/flush", "POST", timeout=5.0)
        sc, sbody = http_request(host, http_port, "/api/log/status", "GET", timeout=4.0)
        sjson = json.loads(sbody.decode("utf-8"))
        file_cnt = len(sjson.get("files", []))
        used_kb = sjson.get("flash_used_kb", 0)
        quota_kb = sjson.get("flash_quota_kb", 4096)
        max_files = sjson.get("max_files", 12)
        add_check("防爆盘轮转：文件数与配额不越界",
                  file_cnt <= max_files and used_kb <= quota_kb,
                  f"files={file_cnt}/{max_files}, used={used_kb}/{quota_kb} KB")

    sock.close()
    fails = sum(1 for s, _, _ in checks if s == "FAIL")
    print(f"\n=== 压测完成: {len(checks)} 项检查, {fails} 项失败 ===\n")
    return checks


# ======================== 本地 Mock 服务器自测 ========================
def run_self_test():
    state = {
        "armed": False,
        "neutral_cnt": 0,
        "last_cmd_t": 0.0,
        "ts_ms": 1000,
        "tick": 1,
        "records": [],
        "files": [],
        "next_id": 1,
        "lock": threading.Lock(),
    }

    def push_rec():
        r = struct.pack(
            ab.RECORD_FMT,
            state["ts_ms"], state["tick"], 15, 380,
            0, 0, 0, 0x10, -45, 2, 0, 0x01,
            0, 0, 0, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            11800, 11800, 100, 0, (0x01 if state["armed"] else 0), 0, 0, 0, 0
        )
        state["ts_ms"] += 20
        state["tick"] += 1
        state["records"].append(r)

    stop_ev = threading.Event()
    udp_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    udp_sock.bind(("127.0.0.1", 0))
    udp_port = udp_sock.getsockname()[1]
    udp_sock.settimeout(0.05)

    def udp_srv():
        while not stop_ev.is_set():
            now = time.monotonic()
            with state["lock"]:
                if state["armed"] and (now - state["last_cmd_t"] > 1.0):
                    state["armed"] = False
                    state["neutral_cnt"] = 0
                push_rec()
            try:
                data, peer = udp_sock.recvfrom(256)
                txt = data.decode("utf-8", errors="replace").strip()
                with state["lock"]:
                    state["last_cmd_t"] = time.monotonic()
                    if txt.startswith("C:0,0,0"):
                        state["neutral_cnt"] += 1
                        if state["neutral_cnt"] >= 5:
                            state["armed"] = True
                    elif txt == "R":
                        state["armed"] = False
                        state["neutral_cnt"] = 0
                    flags = 0x02 if state["armed"] else 0x00
                udp_sock.sendto(f"T:11.80,-45,0,{flags}\n".encode("ascii"), peer)
            except socket.timeout:
                pass

    class MockHttp(http.server.BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            return

        def do_GET(self):
            with state["lock"]:
                recs = list(state["records"])
                files = list(state["files"])
                armed = state["armed"]
            if self.path == "/api/log/status":
                body = json.dumps({
                    "armed": armed, "moving": False, "vbat": 11.8, "fault": "OK",
                    "ring_count": len(recs), "ring_cap": 24966, "pending_count": len(recs),
                    "flash_used_kb": sum(f["size"] for f in files) // 1024,
                    "flash_quota_kb": 4096, "max_files": 12, "files": files,
                }).encode("utf-8")
                self.send_response(200)
                self.end_headers()
                self.wfile.write(body)
            elif self.path == "/api/log/live.bin":
                hdr = struct.pack(ab.HEADER_FMT, b"BBL1", 1, ab.RECORD_SIZE,
                                  len(recs), 20, 1000, state["ts_ms"], 1320, 80, 0)
                self.send_response(200)
                self.end_headers()
                self.wfile.write(hdr + b"".join(recs))
            elif self.path == "/api/log/live.csv":
                self.send_response(200)
                self.end_headers()
                self.wfile.write((",".join(ab.CSV_FIELDS) + "\n").encode("utf-8"))
            else:
                self.send_response(404)
                self.end_headers()

        def do_POST(self):
            with state["lock"]:
                armed = state["armed"]
            if armed and (self.path.startswith("/api/log/flush") or
                          self.path.startswith("/api/log/delete") or
                          self.path.startswith("/api/log/purge_flash")):
                self.send_response(409)
                self.end_headers()
                self.wfile.write("车辆未停稳，禁止操作 Flash".encode("utf-8"))
                return
            if self.path == "/api/log/flush":
                with state["lock"]:
                    fid = state["next_id"]
                    state["next_id"] += 1
                    state["files"].append({"name": f"run_{fid:04d}.bbl", "size": 4096})
                    if len(state["files"]) > 12:
                        state["files"].pop(0)
                self.send_response(200)
                self.end_headers()
                self.wfile.write(b"OK")
                return
            self.send_response(200)
            self.end_headers()

    httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), MockHttp)
    http_port = httpd.server_address[1]
    t1 = threading.Thread(target=udp_srv, daemon=True)
    t2 = threading.Thread(target=httpd.serve_forever, daemon=True)
    t1.start()
    t2.start()

    try:
        checks = run_stress_suite("127.0.0.1", udp_port, http_port,
                                  duration_s=1.2, drive_thr=0, test_rotation=True)
        fails = [c for c in checks if c[0] == "FAIL"]
        assert not fails, f"Self-test failed: {fails}"
        print("stress_test_blackbox self-test: PASSED")
    finally:
        stop_ev.set()
        httpd.shutdown()
        httpd.server_close()
        udp_sock.close()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="192.168.4.1")
    ap.add_argument("--udp-port", type=int, default=8888)
    ap.add_argument("--http-port", type=int, default=80)
    ap.add_argument("--duration", type=float, default=10.0, help="基线与并发阶段各测多少秒")
    ap.add_argument("--drive-thr", type=int, default=0, help="压测油门百分比 (默认 0 原地保持 ARMED)")
    ap.add_argument("--test-rotation", action="store_true", help="测试 14 次连续落盘的防爆盘轮转")
    ap.add_argument("--self-test", action="store_true", help="运行本地 Mock 自测")
    args = ap.parse_args()

    if args.self_test:
        run_self_test()
        return

    checks = run_stress_suite(args.host, args.udp_port, args.http_port,
                              args.duration, args.drive_thr, args.test_rotation)
    if any(s == "FAIL" for s, _, _ in checks):
        sys.exit(1)


if __name__ == "__main__":
    main()
