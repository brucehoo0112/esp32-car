#!/usr/bin/env python3
"""ESP32-S3 黑匣子运行日志拉取、解码与操控优化分析工具（纯 Python 3 标准库，零外部依赖）。

用法:
  python3 tools/analyze_blackbox.py --fetch                  # 从 http://192.168.4.1 拉取实时缓冲并分析
  python3 tools/analyze_blackbox.py --fetch --file run_0001.bbl
  python3 tools/analyze_blackbox.py logs/run_0001.bbl        # 分析本地已下载的 .bbl 文件
  python3 tools/analyze_blackbox.py --self-test              # 运行内置编解码与报告自测
"""
import argparse
import base64
import binascii
import csv
import datetime
import glob
import json
import math
import os
import struct
import sys
import tempfile
import time
import urllib.request
import zlib
from pathlib import Path

HEADER_FMT = "<4sHHIIIIHHI"
RECORD_FMT = "<IIHHbbbBbBBBhhhhhh4h4h4h4h4hHHBBBBBBH"
HEADER_SIZE = struct.calcsize(HEADER_FMT)
RECORD_SIZE = struct.calcsize(RECORD_FMT)

assert HEADER_SIZE == 32, f"Header size mismatch: {HEADER_SIZE}"
assert RECORD_SIZE == 84, f"Record size mismatch: {RECORD_SIZE}"

FAULT_NAMES = {
    0: "OK",
    1: "STALL_FL",
    2: "STALL_FR",
    3: "STALL_RL",
    4: "STALL_RR",
    5: "LOW_VOLT",
    6: "NO_12V_OR_ADC_OPEN",
    7: "ESTOP_LOCKED",
}

EVENT_NAMES = {
    0: "NONE",
    1: "ARMED",
    2: "SOFT_WDT",
    3: "HARD_WDT",
    4: "ESTOP",
    5: "RESET_OK",
    6: "RESET_REJECTED",
    7: "VBAT_SENSOR_FAULT",
    8: "LOW_VOLT_CUTOFF",
    9: "POLARITY_FAULT",
    10: "HIGH_STALL_FAULT",
    11: "LOW_STALL_FAULT",
}

CSV_FIELDS = [
    "ts_ms", "tick", "cmd_age_ms", "loop_us",
    "thr", "str", "stf", "turbo", "macro", "light", "udp_cnt", "rssi",
    "mtep_cnt", "uart_bad", "tx_flags",
    "cmd_vx_mm", "cmd_vy_mm", "cmd_wz_mrad",
    "ramp_vx_mm", "ramp_vy_mm", "ramp_wz_mrad",
    "tgt_fl_mm", "tgt_fr_mm", "tgt_rl_mm", "tgt_rr_mm",
    "act_fl_mm", "act_fr_mm", "act_rl_mm", "act_rr_mm",
    "enc_fl", "enc_fr", "enc_rl", "enc_rr",
    "pwm_fl", "pwm_fr", "pwm_rl", "pwm_rr",
    "int_fl", "int_fr", "int_rl", "int_rr",
    "raw_vbat_mv", "flt_vbat_mv", "pwm_scale_pct",
    "wheel_modes", "state_flags", "fault", "event", "stall_pct",
]


def decode_bbl(data: bytes):
    if len(data) < HEADER_SIZE:
        raise ValueError(f"文件过短 ({len(data)} B < {HEADER_SIZE} B)")
    magic, version, rec_size, rec_cnt, period_ms, start_ts, end_ts, ticks_rev, diam_mm, flags = (
        struct.unpack_from(HEADER_FMT, data, 0)
    )
    if magic != b"BBL1":
        raise ValueError(f"无效文件魔数: {magic!r}")
    if rec_size != RECORD_SIZE:
        raise ValueError(f"记录大小不匹配: {rec_size} != {RECORD_SIZE}")

    header = {
        "version": version,
        "record_count": rec_cnt,
        "ctrl_period_ms": period_ms,
        "start_ts_ms": start_ts,
        "end_ts_ms": end_ts,
        "ticks_per_rev": ticks_rev,
        "wheel_diameter_mm": diam_mm,
        "flags": flags,
    }

    records = []
    offset = HEADER_SIZE
    while offset + RECORD_SIZE <= len(data):
        u = struct.unpack_from(RECORD_FMT, data, offset)
        offset += RECORD_SIZE
        input_flags = u[7]
        state_flags = u[42]
        rec = {
            "ts_ms": u[0],
            "tick": u[1],
            "cmd_age_ms": u[2],
            "loop_us": u[3],
            "thr": u[4],
            "str": u[5],
            "stf": u[6],
            "turbo": input_flags & 0x01,
            "macro": (input_flags >> 1) & 0x03,
            "light": (input_flags >> 3) & 0x01,
            "udp_cnt": (input_flags >> 4) & 0x0F,
            "rssi": u[8],
            "mtep_cnt": u[9],
            "uart_bad": u[10],
            "tx_flags": u[11],
            "cmd_vx_mm": u[12],
            "cmd_vy_mm": u[13],
            "cmd_wz_mrad": u[14],
            "ramp_vx_mm": u[15],
            "ramp_vy_mm": u[16],
            "ramp_wz_mrad": u[17],
            "tgt_mm": list(u[18:22]),
            "act_mm": list(u[22:26]),
            "enc": list(u[26:30]),
            "pwm": list(u[30:34]),
            "pid_int": list(u[34:38]),
            "raw_vbat_mv": u[38],
            "flt_vbat_mv": u[39],
            "pwm_scale_pct": u[40],
            "wheel_modes": u[41],
            "state_flags": state_flags,
            "armed": bool(state_flags & 0x01),
            "moving": bool(state_flags & 0x02),
            "soft_wdt": bool(state_flags & 0x04),
            "hard_wdt": bool(state_flags & 0x08),
            "regen_ov": bool(state_flags & 0x10),
            "low_volt_warn": bool(state_flags & 0x20),
            "bench_mode": bool(state_flags & 0x40),
            "fault": u[43],
            "event": u[44],
            "stall_pct": u[45],
        }
        records.append(rec)
    return header, records


def write_csv(records, csv_path: Path):
    with csv_path.open("w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(CSV_FIELDS)
        for r in records:
            w.writerow([
                r["ts_ms"], r["tick"], r["cmd_age_ms"], r["loop_us"],
                r["thr"], r["str"], r["stf"], r["turbo"], r["macro"], r["light"],
                r["udp_cnt"], r["rssi"], r["mtep_cnt"], r["uart_bad"], r["tx_flags"],
                r["cmd_vx_mm"], r["cmd_vy_mm"], r["cmd_wz_mrad"],
                r["ramp_vx_mm"], r["ramp_vy_mm"], r["ramp_wz_mrad"],
                *r["tgt_mm"], *r["act_mm"], *r["enc"], *r["pwm"], *r["pid_int"],
                r["raw_vbat_mv"], r["flt_vbat_mv"], r["pwm_scale_pct"],
                r["wheel_modes"], r["state_flags"], r["fault"], r["event"], r["stall_pct"],
            ])


def analyze_records(header, records):
    if not records:
        return {"empty": True}

    loop_us = sorted(r["loop_us"] for r in records)
    p99_us = loop_us[min(len(loop_us) - 1, int(len(loop_us) * 0.99))]
    max_us = loop_us[-1]
    avg_us = sum(loop_us) / len(loop_us)

    armed_recs = [r for r in records if r["armed"]]
    mtep_hist = {}
    for r in armed_recs:
        c = r["mtep_cnt"]
        mtep_hist[c] = mtep_hist.get(c, 0) + 1
    mtep_zero_cnt = mtep_hist.get(0, 0)
    resent_upload_cnt = sum(1 for r in records if r["tx_flags"] & 0x02)
    uart_bad_total = sum(r["uart_bad"] for r in records)

    # 四轮跟踪误差与积分峰值（仅统计目标速度 >= 50 mm/s 的有效闭环段）
    wheel_names = ["FL", "FR", "RL", "RR"]
    wheel_stats = []
    for i in range(4):
        errs = [
            (r["tgt_mm"][i] - r["act_mm"][i]) / 1000.0
            for r in records
            if r["armed"] and abs(r["tgt_mm"][i]) >= 50
        ]
        rmse = math.sqrt(sum(e * e for e in errs) / len(errs)) if errs else 0.0
        mae = sum(abs(e) for e in errs) / len(errs) if errs else 0.0
        max_int = max((abs(r["pid_int"][i]) for r in records), default=0) / 1000.0
        wheel_stats.append({
            "name": wheel_names[i],
            "samples": len(errs),
            "rmse_mps": rmse,
            "mae_mps": mae,
            "max_int": max_int,
        })

    # 起转死区延迟（首次下发非零 PWM 到编码器出现脉冲）
    startup_delays_ms = []
    for i in range(4):
        wait_ts = None
        for r in records:
            if r["pwm"][i] != 0 and r["enc"][i] == 0 and wait_ts is None:
                wait_ts = r["ts_ms"]
            elif wait_ts is not None and r["enc"][i] != 0:
                startup_delays_ms.append(max(0, r["ts_ms"] - wait_ts))
                wait_ts = None
            elif r["pwm"][i] == 0:
                wait_ts = None

    vbat_mv = [r["raw_vbat_mv"] for r in records if r["raw_vbat_mv"] > 0]
    min_v = min(vbat_mv) / 1000.0 if vbat_mv else 0.0
    max_v = max(vbat_mv) / 1000.0 if vbat_mv else 0.0
    sat_cnt = sum(1 for r in armed_recs if r["pwm_scale_pct"] < 100)
    max_stall_pct = max(r["stall_pct"] for r in records)
    max_cmd_age = max(r["cmd_age_ms"] for r in armed_recs) if armed_recs else 0

    events = []
    for r in records:
        if r["event"] != 0 or r["fault"] != 0:
            events.append({
                "ts_ms": r["ts_ms"],
                "event": EVENT_NAMES.get(r["event"], str(r["event"])),
                "fault": FAULT_NAMES.get(r["fault"], str(r["fault"])),
                "vbat": r["flt_vbat_mv"] / 1000.0,
            })

    return {
        "empty": False,
        "count": len(records),
        "duration_s": (records[-1]["ts_ms"] - records[0]["ts_ms"]) / 1000.0,
        "avg_us": avg_us,
        "p99_us": p99_us,
        "max_us": max_us,
        "armed_count": len(armed_recs),
        "mtep_hist": mtep_hist,
        "mtep_zero_cnt": mtep_zero_cnt,
        "resent_upload_cnt": resent_upload_cnt,
        "uart_bad_total": uart_bad_total,
        "max_cmd_age": max_cmd_age,
        "wheel_stats": wheel_stats,
        "startup_delay_avg_ms": (sum(startup_delays_ms) / len(startup_delays_ms)) if startup_delays_ms else None,
        "min_v": min_v,
        "max_v": max_v,
        "sat_cnt": sat_cnt,
        "max_stall_pct": max_stall_pct,
        "events": events[:40],
    }


def print_summary(summary):
    if summary.get("empty"):
        print("日志为空，暂无可分析记录。")
        return
    print("\n================ ESP32-S3 黑匣子调优诊断报告 ================")
    print(f"总帧数: {summary['count']} 帧 | 跨度: {summary['duration_s']:.1f} s | ARMED 帧: {summary['armed_count']}")
    print(f"50Hz 控制耗时: avg={summary['avg_us']:.0f} us, P99={summary['p99_us']} us, max={summary['max_us']} us")
    print(f"UART1 编码器通信 (ARMED): $MTEP 分布={summary['mtep_hist']}, 零回包={summary['mtep_zero_cnt']}, "
          f"重发$upload={summary['resent_upload_cnt']}, 畸形帧={summary['uart_bad_total']}")
    print(f"UDP 指令最大延迟 cmdAgeMs(ARMED): {summary['max_cmd_age']} ms | 防饱和缩限帧数: {summary['sat_cnt']}")
    if summary["startup_delay_avg_ms"] is not None:
        print(f"起转滞后 (PWM->编码器首脉冲): avg={summary['startup_delay_avg_ms']:.1f} ms")
    print(f"母线电压范围: {summary['min_v']:.2f}V ~ {summary['max_v']:.2f}V | 最高堵转进度: {summary['max_stall_pct']}%")
    print("\n--- 四轮闭环跟踪精度 ---")
    for w in summary["wheel_stats"]:
        print(f"  {w['name']}: 有效样本={w['samples']:4d} | RMSE={w['rmse_mps']:.3f} m/s | "
              f"MAE={w['mae_mps']:.3f} m/s | 积分峰值={w['max_int']:.3f}")
    if summary["events"]:
        print("\n--- 关键事件/故障时间线 ---")
        for ev in summary["events"][:15]:
            print(f"  t={ev['ts_ms']} ms | event={ev['event']} | fault={ev['fault']} | V={ev['vbat']:.2f}V")
    print("=============================================================\n")


def write_html_report(records, summary, html_path: Path):
    compact = {
        "ts": [round((r["ts_ms"] - records[0]["ts_ms"]) / 1000.0, 3) for r in records] if records else [],
        "tgt": [[r["tgt_mm"][i] / 1000.0 for r in records] for i in range(4)],
        "act": [[r["act_mm"][i] / 1000.0 for r in records] for i in range(4)],
        "pwm": [[r["pwm"][i] for r in records] for i in range(4)],
        "vbat": [r["flt_vbat_mv"] / 1000.0 for r in records],
        "mtep": [r["mtep_cnt"] for r in records],
    }
    html = f"""<!doctype html>
<html lang="zh-CN"><head><meta charset="utf-8"><title>ESP32-S3 黑匣子波形分析</title>
<style>
body{{font-family:-apple-system,sans-serif;background:#0f172a;color:#e2e8f0;margin:0;padding:16px}}
.card{{background:#1e293b;border:1px solid #334155;border-radius:10px;padding:14px;margin-bottom:14px}}
canvas{{width:100%;height:240px;background:#0b1220;border-radius:8px;display:block}}
h1{{font-size:18px;margin:0 0 10px}}h2{{font-size:14px;margin:0 0 8px;color:#93c5fd}}
.meta{{font-size:13px;color:#cbd5e1}}
</style></head><body>
<h1>ESP32-S3 黑匣子调优波形报告</h1>
<div class="card meta">总帧数: {summary.get('count', 0)} | 时长: {summary.get('duration_s', 0):.1f}s |
最低/最高电压: {summary.get('min_v', 0):.2f}V ~ {summary.get('max_v', 0):.2f}V |
50Hz P99 耗时: {summary.get('p99_us', 0)} us</div>
<div class="card"><h2>FL / FR 目标轮速 (虚线) vs 实测轮速 (实线) [m/s]</h2><canvas id="c1"></canvas></div>
<div class="card"><h2>RL / RR 目标轮速 (虚线) vs 实测轮速 (实线) [m/s]</h2><canvas id="c2"></canvas></div>
<div class="card"><h2>四轮下发 PWM (-3600..+3600) 与母线电压</h2><canvas id="c3"></canvas></div>
<script>
const D = {json.dumps(compact)};
function drawChart(id, series, minY, maxY){{
  const c = document.getElementById(id);
  const ctx = c.getContext('2d');
  const w = c.width = c.clientWidth * 2, h = c.height = 460;
  ctx.fillStyle = '#0b1220'; ctx.fillRect(0,0,w,h);
  const n = D.ts.length; if(n < 2) return;
  const pad = 44;
  ctx.strokeStyle = '#1e293b'; ctx.lineWidth = 1;
  for(let g=0;g<=4;g++){{
    const y = pad + (h - 2*pad)*g/4;
    ctx.beginPath(); ctx.moveTo(pad,y); ctx.lineTo(w-16,y); ctx.stroke();
    ctx.fillStyle='#64748b'; ctx.font='20px monospace';
    ctx.fillText((maxY - (maxY-minY)*g/4).toFixed(2), 4, y+6);
  }}
  series.forEach(s=>{{
    ctx.strokeStyle = s.color; ctx.lineWidth = 2;
    ctx.setLineDash(s.dash || []);
    ctx.beginPath();
    for(let i=0;i<n;i++){{
      const x = pad + (w - pad - 16)*i/(n-1);
      const v = Math.max(minY, Math.min(maxY, s.data[i]));
      const y = h - pad - (h - 2*pad)*(v - minY)/(maxY - minY || 1);
      if(i===0) ctx.moveTo(x,y); else ctx.lineTo(x,y);
    }}
    ctx.stroke();
  }});
  ctx.setLineDash([]);
}}
drawChart('c1',[
  {{data:D.tgt[0],color:'#38bdf8',dash:[8,6]}},{{data:D.act[0],color:'#38bdf8'}},
  {{data:D.tgt[1],color:'#f472b6',dash:[8,6]}},{{data:D.act[1],color:'#f472b6'}}
], -1.1, 1.1);
drawChart('c2',[
  {{data:D.tgt[2],color:'#34d399',dash:[8,6]}},{{data:D.act[2],color:'#34d399'}},
  {{data:D.tgt[3],color:'#fbbf24',dash:[8,6]}},{{data:D.act[3],color:'#fbbf24'}}
], -1.1, 1.1);
drawChart('c3',[
  {{data:D.pwm[0],color:'#38bdf8'}},{{data:D.pwm[1],color:'#f472b6'}},
  {{data:D.pwm[2],color:'#34d399'}},{{data:D.pwm[3],color:'#fbbf24'}}
], -3600, 3600);
</script></body></html>"""
    html_path.write_text(html, encoding="utf-8")


def run_self_test():
    hdr = struct.pack(HEADER_FMT, b"BBL1", 1, RECORD_SIZE, 20, 20, 1000, 1400, 1320, 80, 0)
    chunks = [hdr]
    for i in range(20):
        ts = 1000 + i * 20
        tgt = 400 if i >= 2 else 0
        act = 380 if i >= 4 else 0
        pwm = 1500 if i >= 2 else 0
        enc = 12 if i >= 4 else 0
        ev = 1 if i == 1 else 0
        rec = struct.pack(
            RECORD_FMT,
            ts, i + 1, 15, 420,
            50, -10, 20, 0x11, -52, 200, 1, 0x03,
            tgt, 0, 0, tgt, 0, 0,
            tgt, tgt, tgt, tgt,
            act, act, act, act,
            enc, enc, enc, enc,
            pwm, pwm, pwm, pwm,
            11, 22, 33, 44,
            11750, 11780, 100, 0xAA, 0x03, 5 if i == 19 else 0, 8 if i == 1 else ev, 77, 0
        )
        chunks.append(rec)
    raw = b"".join(chunks)
    header, records = decode_bbl(raw)
    assert len(records) == 20
    assert records[0]["thr"] == 50 and records[0]["str"] == -10 and records[0]["stf"] == 20
    assert records[0]["mtep_cnt"] == 200 and records[0]["uart_bad"] == 1 and records[0]["tx_flags"] == 0x03
    assert records[0]["pid_int"] == [11, 22, 33, 44]
    assert records[0]["state_flags"] == 0x03 and records[0]["armed"] and records[0]["moving"]
    assert records[1]["event"] == 8
    assert records[19]["fault"] == 5
    assert records[0]["stall_pct"] == 77
    summary = analyze_records(header, records)
    assert summary["count"] == 20
    assert summary["startup_delay_avg_ms"] == 40.0
    with tempfile.TemporaryDirectory() as td:
        p = Path(td)
        write_csv(records, p / "test.csv")
        write_html_report(records, summary, p / "test.html")
        assert (p / "test.csv").exists()
        assert (p / "test.html").exists()
    print("analyze_blackbox self-test: PASSED")


def find_serial_port(explicit_port=None):
    if explicit_port:
        return explicit_port
    for pattern in ("/dev/cu.usbmodem*", "/dev/cu.usbserial*"):
        ports = sorted(glob.glob(pattern))
        if ports:
            return ports[0]
    return None


class SerialBlackboxClient:
    """ESP32-S3 原生 USB CDC 黑匣子导出客户端（@@BBX_* 前缀帧 + Base64 + CRC32 校验）。"""

    def __init__(self, port: str, baud: int = 115200, timeout: float = 1.0):
        try:
            import serial  # type: ignore
        except ImportError as exc:
            raise RuntimeError("缺少 pyserial，请先运行: pip3 install pyserial") from exc
        self.port = port
        self.ser = serial.Serial()
        self.ser.port = port
        self.ser.baudrate = baud
        self.ser.timeout = timeout
        self.ser.rtscts = False
        self.ser.dsrdtr = False
        self.ser.dtr = False
        self.ser.rts = False
        self.ser.open()
        # 等待 USB CDC 稳定并清空开机残留缓存
        time.sleep(0.15)
        self.ser.reset_input_buffer()

    def close(self):
        try:
            self.ser.close()
        except Exception:
            pass

    def _send_cmd(self, cmd: str):
        self.ser.write((cmd.strip() + "\n").encode("ascii"))
        self.ser.flush()

    def _read_bbx_line(self, deadline: float):
        while time.monotonic() < deadline:
            raw = self.ser.readline()
            if not raw:
                continue
            line = raw.decode("utf-8", errors="replace").strip()
            if line.startswith("@@BBX_"):
                return line
        return None

    def ping(self, retries: int = 4) -> bool:
        for _ in range(retries):
            self.ser.reset_input_buffer()
            self._send_cmd("BBX PING")
            line = self._read_bbx_line(time.monotonic() + 1.2)
            if line == "@@BBX_PONG":
                return True
            time.sleep(0.2)
        return False

    def get_status(self) -> dict:
        self._send_cmd("BBX STATUS")
        line = self._read_bbx_line(time.monotonic() + 3.0)
        if not line or not line.startswith("@@BBX_JSON "):
            raise RuntimeError(f"获取状态失败，收到: {line!r}")
        return json.loads(line[len("@@BBX_JSON "):])

    def _recv_stream(self, cmd: str, timeout_s: float = 120.0):
        self._send_cmd(cmd)
        begin_line = self._read_bbx_line(time.monotonic() + 5.0)
        if not begin_line:
            raise RuntimeError(f"命令 {cmd!r} 无响应")
        if begin_line.startswith("@@BBX_ERR "):
            raise RuntimeError(begin_line[len("@@BBX_ERR "):])
        if not begin_line.startswith("@@BBX_BEGIN "):
            raise RuntimeError(f"意外起始响应: {begin_line!r}")
        parts = begin_line.split()
        if len(parts) < 3:
            raise RuntimeError(f"无效 BEGIN 帧: {begin_line!r}")
        name = parts[1]
        expected_len = int(parts[2])

        chunks = []
        received = 0
        crc = 0
        deadline = time.monotonic() + timeout_s
        while True:
            line = self._read_bbx_line(deadline)
            if not line:
                raise RuntimeError(f"接收 {name} 超时（已收到 {received}/{expected_len} B）")
            if line.startswith("@@BBX_DATA "):
                b64 = line[len("@@BBX_DATA "):]
                try:
                    payload = base64.b64decode(b64, validate=True)
                except (binascii.Error, ValueError) as exc:
                    raise RuntimeError(f"Base64 校验失败 ({name}): {exc}") from exc
                chunks.append(payload)
                received += len(payload)
                crc = zlib.crc32(payload, crc)
                deadline = time.monotonic() + 5.0
            elif line.startswith("@@BBX_END "):
                expected_crc = int(line[len("@@BBX_END "):].strip(), 16)
                break
            elif line.startswith("@@BBX_ERR "):
                raise RuntimeError(line[len("@@BBX_ERR "):])

        data = b"".join(chunks)
        actual_crc = crc & 0xFFFFFFFF
        if len(data) != expected_len:
            raise RuntimeError(f"长度校验失败 ({name}): 收到 {len(data)} B != 预期 {expected_len} B")
        if actual_crc != expected_crc:
            raise RuntimeError(
                f"CRC32 校验失败 ({name}): 收到 0x{actual_crc:08x} != 预期 0x{expected_crc:08x}"
            )
        return name, data

    def fetch_live(self) -> bytes:
        _, data = self._recv_stream("BBX LIVE")
        return data

    def fetch_file_chunked(self, name: str, chunk_size: int = 4096, max_retries: int = 4) -> bytes:
        chunks = []
        offset = 0
        while True:
            last_err = None
            data = None
            for attempt in range(max_retries):
                try:
                    if attempt > 0:
                        time.sleep(0.08)
                        self.ser.reset_input_buffer()
                    _, data = self._recv_stream(f"BBX READ {name} {offset} {chunk_size}", timeout_s=15.0)
                    break
                except RuntimeError as exc:
                    last_err = exc
            if data is None:
                raise RuntimeError(f"分块读取 {name} @ {offset} 失败 (重试 {max_retries} 次): {last_err}")
            if not data:
                break
            chunks.append(data)
            offset += len(data)
            if len(data) < chunk_size:
                break
        return b"".join(chunks)

    def fetch_file(self, name: str) -> bytes:
        return self.fetch_file_chunked(name)

    def fetch_events(self) -> bytes:
        _, data = self._recv_stream("BBX EVENTS")
        return data

    def flush(self) -> str:
        self._send_cmd("BBX FLUSH")
        line = self._read_bbx_line(time.monotonic() + 10.0)
        if not line:
            raise RuntimeError("BBX FLUSH 无响应")
        if line.startswith("@@BBX_ERR "):
            raise RuntimeError(line[len("@@BBX_ERR "):])
        return line[len("@@BBX_OK "):] if line.startswith("@@BBX_OK ") else line

    def purge(self) -> str:
        self._send_cmd("BBX PURGE")
        line = self._read_bbx_line(time.monotonic() + 10.0)
        if not line:
            raise RuntimeError("BBX PURGE 无响应")
        if line.startswith("@@BBX_ERR "):
            raise RuntimeError(line[len("@@BBX_ERR "):])
        return line[len("@@BBX_OK "):] if line.startswith("@@BBX_OK ") else line


def print_status_info(status: dict):
    print("\n================ ESP32-S3 黑匣子状态 ================")
    print(f"底盘: {'ARMED' if status.get('armed') else 'DISARMED'} | "
          f"运动: {status.get('moving')} | 电压: {status.get('vbat', 0):.2f}V | 故障: {status.get('fault')}")
    print(f"RAM 缓冲: {status.get('ring_count')}/{status.get('ring_cap')} 帧 "
          f"(PSRAM={status.get('psram')}, 待落盘={status.get('pending_count')})")
    print(f"FFat: ready={status.get('ffat_ready')} | 已用 {status.get('flash_used_kb')}/"
          f"{status.get('flash_quota_kb')} KB | 物理空闲 {status.get('flash_free_kb')} KB")
    files = status.get("files", [])
    print(f"历史文件 ({len(files)}/{status.get('max_files')}):")
    for f in files:
        print(f"  - {f['name']} ({f['size']} bytes)")
    print("=====================================================\n")


def process_and_save_bbl(raw: bytes, stem: str, out_dir: Path):
    bbl_path = out_dir / f"{stem}.bbl"
    bbl_path.write_bytes(raw)
    print(f"已保存原始文件: {bbl_path} ({len(raw)} bytes)")
    header, records = decode_bbl(raw)
    csv_path = out_dir / f"{stem}.csv"
    html_path = out_dir / f"{stem}.html"
    write_csv(records, csv_path)
    summary = analyze_records(header, records)
    print_summary(summary)
    write_html_report(records, summary, html_path)
    print(f"已生成 CSV:  {csv_path}")
    print(f"已生成波形:  {html_path}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("input_bbl", nargs="?", help="本地 .bbl 文件路径")
    ap.add_argument("--fetch", action="store_true", help="从车端 HTTP 服务拉取日志")
    ap.add_argument("--serial", action="store_true", help="通过 USB 串口直接拉取黑匣子日志")
    ap.add_argument("--port", help="USB 串口设备路径（默认自动查找 /dev/cu.usbmodem*）")
    ap.add_argument("--baud", type=int, default=115200, help="串口波特率 (默认 115200)")
    ap.add_argument("--host", default="192.168.4.1", help="车端 IP (默认 192.168.4.1)")
    ap.add_argument("--file", help="指定拉取 Flash 历史文件名 (如 run_0001.bbl)")
    ap.add_argument("--status", action="store_true", help="查看车端黑匣子状态与文件清单")
    ap.add_argument("--all", action="store_true", help="批量拉取 Flash 中的全部历史 .bbl 文件")
    ap.add_argument("--events", action="store_true", help="拉取离散文本事件日志 events.txt")
    ap.add_argument("--flush", action="store_true", help="通知车端将待保存会话写入 Flash（须停稳）")
    ap.add_argument("--purge", action="store_true", help="清空车端 Flash 中的全部历史 .bbl 文件（须停稳）")
    ap.add_argument("--out-dir", default="logs", help="输出目录 (默认 logs)")
    ap.add_argument("--self-test", action="store_true", help="运行内置编解码自测")
    args = ap.parse_args()

    if args.self_test:
        run_self_test()
        return

    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    if args.serial:
        port = find_serial_port(args.port)
        if not port:
            sys.exit("未找到 /dev/cu.usbmodem* 或 /dev/cu.usbserial* 设备，请用 --port 指定")
        print(f"正在通过 USB 串口连接 {port} ...")
        cli = SerialBlackboxClient(port, baud=args.baud)
        try:
            if not cli.ping():
                sys.exit("USB 串口握手失败（未收到 @@BBX_PONG），请确认已烧录支持 BBX 的新固件")
            if args.status:
                print_status_info(cli.get_status())
                return
            if args.flush:
                print("落盘结果:", cli.flush())
                return
            if args.purge:
                print("清空结果:", cli.purge())
                return
            if args.events:
                data = cli.fetch_events()
                evt_path = out_dir / "events.txt"
                evt_path.write_bytes(data)
                print(f"已保存事件日志: {evt_path} ({len(data)} bytes)")
                if data:
                    print(data.decode("utf-8", errors="replace"))
                return
            if args.all:
                st = cli.get_status()
                files = st.get("files", [])
                if not files:
                    print("Flash 中暂无历史日志文件。")
                    return
                for f in files:
                    name = f["name"]
                    print(f"正在拉取 {name} ({f['size']} bytes) ...")
                    raw = cli.fetch_file(name)
                    process_and_save_bbl(raw, Path(name).stem, out_dir)
                return
            if args.file:
                print(f"正在拉取 {args.file} ...")
                raw = cli.fetch_file(args.file)
                stem = Path(args.file).stem
            else:
                print("正在拉取实时 PSRAM 缓冲 live.bbl ...")
                raw = cli.fetch_live()
                stem = "blackbox_" + datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
            process_and_save_bbl(raw, stem, out_dir)
            return
        finally:
            cli.close()

    if args.fetch:
        if args.status:
            url = f"http://{args.host}/api/log/status"
            with urllib.request.urlopen(url, timeout=10) as resp:
                print_status_info(json.loads(resp.read().decode("utf-8")))
            return
        if args.flush:
            req = urllib.request.Request(f"http://{args.host}/api/log/flush", method="POST")
            with urllib.request.urlopen(req, timeout=10) as resp:
                print("落盘结果:", resp.read().decode("utf-8", errors="replace"))
            return
        if args.purge:
            req = urllib.request.Request(f"http://{args.host}/api/log/purge_flash", method="POST")
            with urllib.request.urlopen(req, timeout=10) as resp:
                print("清空结果:", resp.read().decode("utf-8", errors="replace"))
            return
        if args.events:
            url = f"http://{args.host}/api/log/events"
            with urllib.request.urlopen(url, timeout=10) as resp:
                data = resp.read()
            evt_path = out_dir / "events.txt"
            evt_path.write_bytes(data)
            print(f"已保存事件日志: {evt_path} ({len(data)} bytes)")
            return
        if args.all:
            with urllib.request.urlopen(f"http://{args.host}/api/log/status", timeout=10) as resp:
                st = json.loads(resp.read().decode("utf-8"))
            files = st.get("files", [])
            if not files:
                print("Flash 中暂无历史日志文件。")
                return
            for f in files:
                name = f["name"]
                url = f"http://{args.host}/api/log/file?name={name}"
                print(f"正在从 {url} 拉取黑匣子日志...")
                with urllib.request.urlopen(url, timeout=20) as resp:
                    raw = resp.read()
                process_and_save_bbl(raw, Path(name).stem, out_dir)
            return
        if args.file:
            url = f"http://{args.host}/api/log/file?name={args.file}"
            stem = Path(args.file).stem
        else:
            url = f"http://{args.host}/api/log/live.bin"
            stem = "blackbox_" + datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
        print(f"正在从 {url} 拉取黑匣子日志...")
        with urllib.request.urlopen(url, timeout=10) as resp:
            raw = resp.read()
        process_and_save_bbl(raw, stem, out_dir)
        return
    elif args.input_bbl:
        bbl_path = Path(args.input_bbl)
        raw = bbl_path.read_bytes()
        stem = bbl_path.stem
    else:
        ap.print_help()
        sys.exit(1)

    header, records = decode_bbl(raw)
    csv_path = out_dir / f"{stem}.csv"
    html_path = out_dir / f"{stem}.html"
    write_csv(records, csv_path)
    summary = analyze_records(header, records)
    print_summary(summary)
    write_html_report(records, summary, html_path)
    print(f"已生成 CSV:  {csv_path}")
    print(f"已生成波形:  {html_path}")


if __name__ == "__main__":
    main()
