#!/usr/bin/env python3
"""从 ESP32-S3 FFat 分区原始镜像（含 ESP-IDF Wear Levelling v2）提取黑匣子 .bbl 与其他文件。

纯 Python 3 标准库实现，无外部依赖。
用法:
  python3 tools/extract_ffat_bbl.py logs/usb_backup_xxx/ffat_raw.img --out-dir logs/usb_backup_xxx/extracted
"""
import argparse
import struct
import sys
import zlib
from pathlib import Path

WL_CFG_SIZE = 36  # 8 * uint32 + uint32 crc (ESP-IDF wl_config_t)
WL_STATE_HDR_SIZE = 64  # wl_state_t without pos_bits
WL_DEFAULT_SECTOR = 4096

BBL_MAGIC = b"BBL1"
BBL_HEADER_FMT = "<4sHHIIIIHHI"
BBL_HEADER_SIZE = struct.calcsize(BBL_HEADER_FMT)
BBL_RECORD_SIZE = 84


def esp_crc32(data: bytes) -> int:
    """ESP-IDF esp_rom_crc32_le(0xFFFFFFFF, buf, len) 等价于 standard CRC32 ^ 0? 实际上 zlib.crc32 就是标准 IEEE 802.3 CRC32."""
    return zlib.crc32(data) & 0xFFFFFFFF


def is_all_ff(buf: bytes) -> bool:
    if not buf:
        return True
    # 快速抽样检查
    sample = buf[:4096]
    if any(b != 0xFF for b in sample):
        return False
    return buf == b"\xFF" * len(buf)


def looks_like_fat_boot(sector: bytes) -> bool:
    if len(sector) < 512:
        return False
    if sector[510:512] != b"\x55\xAA":
        return False
    return (b"FAT" in sector[54:62]) or (b"FAT32" in sector[82:90])


def parse_wl_state(state_region: bytes, sector_size: int, wr_size: int):
    """解析单个 WL_State_t 区域，返回 dict 或 None."""
    if len(state_region) < WL_STATE_HDR_SIZE:
        return None
    hdr = state_region[:WL_STATE_HDR_SIZE]
    pos, max_pos, move_count, access_count, max_count, block_size, version = struct.unpack_from(
        "<7I", hdr, 0
    )
    # 接下来 16B 是 device_id (4 x uint32), 之后 4B reserved? 实际上 ESP-IDF wl_state_t:
    # uint32_t pos; (0)
    # uint32_t max_pos; (4)
    # uint32_t move_count; (8)
    # uint32_t access_count; (12)
    # uint32_t max_count; (16)
    # uint32_t block_size; (20)
    # uint32_t version; (24)
    # uint32_t device_id; (28)
    # uint32_t reserved[7]; (32..59)
    # uint32_t crc; (60)
    (device_id,) = struct.unpack_from("<I", hdr, 28)
    (stored_crc,) = struct.unpack_from("<I", hdr, 60)
    calc_crc = esp_crc32(hdr[:60])
    if calc_crc != stored_crc:
        return None
    if max_pos == 0 or block_size == 0 or sector_size == 0:
        return None

    # 统计 pos_bits 区域中已写入的步进记录数（每个 wr_size 块非全 0xFF 记 1 次 pos 推进）
    # 注意: WL_State_t 的 pos_bits 从第 WL_STATE_HDR_SIZE 字节开始，到 state_region 末尾。
    # 在 ESP-IDF v2 中，pos 会随每个写入标记递增，或直接以 hdr.pos 为起点。
    step_count = 0
    tail = state_region[WL_STATE_HDR_SIZE:]
    stride = wr_size if wr_size > 0 else 16
    ff_block = b"\xFF" * stride
    for off in range(0, len(tail) - stride + 1, stride):
        chunk = tail[off : off + stride]
        if chunk == ff_block:
            break
        step_count += 1

    eff_pos = (pos + step_count) % max_pos if max_pos > 0 else pos
    return {
        "pos": pos,
        "step_count": step_count,
        "eff_pos": eff_pos,
        "max_pos": max_pos,
        "move_count": move_count,
        "access_count": access_count,
        "max_count": max_count,
        "block_size": block_size,
        "version": version,
        "device_id": device_id,
        "crc": stored_crc,
    }


def wl_unpack_image(raw: bytes):
    """尝试按 ESP-IDF Wear Levelling v2 解包逻辑 FAT 镜像。返回 (logical_bytes, info_dict)."""
    total_size = len(raw)
    if is_all_ff(raw):
        return None, {"mode": "empty_ff", "size": total_size}

    # 先尝试按 ESP-IDF WL_Flash_v2 布局探测末尾 cfg/state 区域；
    # 注意: 即使 raw[0:512] 看起来像 FAT 引导扇区，也绝不能直接当作 raw_fat，
    # 因为 WL 的 dummy 扇区位于分区中间，跳过它才会对齐后面的簇！
    sector_size = WL_DEFAULT_SECTOR
    if total_size < sector_size * 4:
        return None, {"mode": "too_small", "size": total_size}

    cfg_sector = raw[total_size - sector_size :]
    cfg_fields = struct.unpack_from("<8I", cfg_sector, 0)
    (
        start_addr,
        full_mem_size,
        page_size,
        cfg_sector_size,
        updaterate,
        wr_size,
        cfg_version,
        temp_buff_size,
    ) = cfg_fields
    (cfg_crc,) = struct.unpack_from("<I", cfg_sector, 32)
    cfg_crc_ok = (cfg_crc == esp_crc32(cfg_sector[:32])) and (cfg_sector_size in (512, 4096))
    cfg_struct_ok = (
        start_addr == 0
        and full_mem_size == total_size
        and cfg_sector_size in (512, 4096)
        and page_size == cfg_sector_size
        and wr_size in (16, 32, 64)
        and cfg_version in (1, 2)
    )

    if cfg_crc_ok or cfg_struct_ok:
        sector_size = cfg_sector_size
        data_sectors = total_size // sector_size
        st1 = st2 = None
        state_size = 0
        state_sectors = 0

        def parse_state_relaxed(region: bytes):
            if len(region) < WL_STATE_HDR_SIZE:
                return None
            pos, max_pos, move_count, access_count, max_count, block_size, version, device_id = (
                struct.unpack_from("<8I", region, 0)
            )
            (stored_crc,) = struct.unpack_from("<I", region, 60)
            crc_ok = (stored_crc == esp_crc32(region[:60]))
            struct_ok = (
                block_size == sector_size
                and version == cfg_version
                and max_pos > 0
                and max_pos < data_sectors
                and pos < max_pos
                and max_count == updaterate
            )
            if not (crc_ok or struct_ok):
                return None
            tail = region[WL_STATE_HDR_SIZE:]
            stride = wr_size if wr_size > 0 else 16
            ff_block = b"\xFF" * stride
            step_count = 0
            for off in range(0, len(tail) - stride + 1, stride):
                if tail[off : off + stride] == ff_block:
                    break
                step_count += 1
            eff_pos = (pos + step_count) % max_pos
            return {
                "pos": pos,
                "step_count": step_count,
                "eff_pos": eff_pos,
                "max_pos": max_pos,
                "move_count": move_count,
                "access_count": access_count,
                "max_count": max_count,
                "block_size": block_size,
                "version": version,
                "device_id": device_id,
                "crc_ok": crc_ok,
            }

        for s_sectors in range(1, 32):
            s_size = s_sectors * sector_size
            pos1 = total_size - sector_size - 2 * s_size
            pos2 = total_size - sector_size - s_size
            if pos1 < sector_size:
                break
            c1 = parse_state_relaxed(raw[pos1 : pos1 + s_size])
            c2 = parse_state_relaxed(raw[pos2 : pos2 + s_size])
            if c1 or c2:
                # ESP-IDF WL v2 布局可能含额外 temp/对齐扇区: 只要 <= data_sectors 且余量很小即可
                st_probe = c1 or c2
                gap = data_sectors - (st_probe["max_pos"] + 1 + 2 * s_sectors + 1)
                if 0 <= gap <= 16:
                    state_sectors = s_sectors
                    state_size = s_size
                    st1, st2 = c1, c2
                    break

        if st1 is not None or st2 is not None:
            if st1 and st2:
                if (st2["move_count"], st2["eff_pos"], st2["step_count"]) > (
                    st1["move_count"], st1["eff_pos"], st1["step_count"]
                ):
                    active, active_name = st2, "state2"
                else:
                    active, active_name = st1, "state1"
            elif st1:
                active, active_name = st1, "state1"
            else:
                active, active_name = st2, "state2"

            max_pos = active["max_pos"]
            move_count = active["move_count"]
            pos = active["pos"]
            eff_pos = active["eff_pos"]

            def reconstruct(use_pos: int) -> bytes:
                out = bytearray(max_pos * sector_size)
                for logical in range(max_pos):
                    raw_idx = (logical + move_count) % max_pos
                    if raw_idx >= use_pos:
                        raw_idx += 1
                    out[logical * sector_size : (logical + 1) * sector_size] = raw[
                        raw_idx * sector_size : (raw_idx + 1) * sector_size
                    ]
                return bytes(out)

            # ESP-IDF WL_Flash v2 中: hdr.pos = 0 且 pos_bits 已写 N 步时，实际 dummy 位于 eff_pos
            logical_img = reconstruct(eff_pos)
            used_pos = eff_pos
            if not looks_like_fat_boot(logical_img[:512]) and eff_pos != pos:
                alt = reconstruct(pos)
                if looks_like_fat_boot(alt[:512]):
                    logical_img = alt
                    used_pos = pos
            return logical_img, {
                "mode": "wl_v2",
                "cfg_crc_ok": cfg_crc_ok,
                "cfg_struct_ok": cfg_struct_ok,
                "sector_size": sector_size,
                "wr_size": wr_size,
                "state_sectors": state_sectors,
                "active_state": active_name,
                "hdr_pos": pos,
                "step_count": active["step_count"],
                "used_pos": used_pos,
                "max_pos": max_pos,
                "move_count": move_count,
                "fat_boot_ok": looks_like_fat_boot(logical_img[:512]),
            }

    # 若未检测到 WL 布局，再判断是否为裸 FAT 镜像
    if looks_like_fat_boot(raw[:512]):
        return raw, {"mode": "raw_fat", "size": total_size}

    return None, {
        "mode": "unknown_wl",
        "cfg_crc_ok": cfg_crc_ok,
        "cfg_struct_ok": cfg_struct_ok,
        "cfg_fields": cfg_fields,
    }


class FatReader:
    def __init__(self, img: bytes):
        self.img = img
        if not looks_like_fat_boot(img[:512]):
            raise ValueError("不是有效的 FAT 引导扇区")

        self.bps = struct.unpack_from("<H", img, 11)[0]
        self.spc = img[13]
        self.rsv = struct.unpack_from("<H", img, 14)[0]
        self.num_fats = img[16]
        self.root_ent_cnt = struct.unpack_from("<H", img, 17)[0]
        tot16 = struct.unpack_from("<H", img, 19)[0]
        fat_sz16 = struct.unpack_from("<H", img, 22)[0]
        tot32 = struct.unpack_from("<I", img, 32)[0]
        self.tot_sec = tot16 if tot16 != 0 else tot32
        self.fat_sz = fat_sz16 if fat_sz16 != 0 else struct.unpack_from("<I", img, 36)[0]
        self.root_dir_sectors = ((self.root_ent_cnt * 32) + (self.bps - 1)) // self.bps
        self.first_data_sec = self.rsv + (self.num_fats * self.fat_sz) + self.root_dir_sectors
        self.data_sec = self.tot_sec - self.first_data_sec
        self.count_of_clusters = self.data_sec // self.spc

        if self.count_of_clusters < 4085:
            self.fat_type = 12
        elif self.count_of_clusters < 65525:
            self.fat_type = 16
        else:
            self.fat_type = 32
            self.root_cluster = struct.unpack_from("<I", img, 44)[0]

        self.fat_offset = self.rsv * self.bps
        self.cluster_size = self.bps * self.spc

    def _next_cluster(self, cl: int) -> int:
        if self.fat_type == 12:
            off = self.fat_offset + cl + (cl // 2)
            if off + 2 > len(self.img):
                return 0xFFF
            val = struct.unpack_from("<H", self.img, off)[0]
            if cl & 1:
                val >>= 4
            else:
                val &= 0x0FFF
            return val
        elif self.fat_type == 16:
            off = self.fat_offset + cl * 2
            if off + 2 > len(self.img):
                return 0xFFFF
            return struct.unpack_from("<H", self.img, off)[0]
        else:
            off = self.fat_offset + cl * 4
            if off + 4 > len(self.img):
                return 0x0FFFFFFF
            return struct.unpack_from("<I", self.img, off)[0] & 0x0FFFFFFF

    def _is_eoc(self, val: int) -> bool:
        if self.fat_type == 12:
            return val >= 0xFF8
        if self.fat_type == 16:
            return val >= 0xFFF8
        return val >= 0x0FFFFFF8

    def _cluster_data(self, cl: int) -> bytes:
        first_sec = self.first_data_sec + (cl - 2) * self.spc
        off = first_sec * self.bps
        return self.img[off : off + self.cluster_size]

    def read_chain(self, start_cluster: int, max_size: int = None) -> bytes:
        if start_cluster < 2:
            return b""
        chunks = []
        cl = start_cluster
        seen = set()
        while cl >= 2 and not self._is_eoc(cl) and cl not in seen:
            seen.add(cl)
            chunks.append(self._cluster_data(cl))
            if max_size is not None and sum(len(c) for c in chunks) >= max_size:
                break
            cl = self._next_cluster(cl)
        data = b"".join(chunks)
        if max_size is not None:
            data = data[:max_size]
        return data

    def _parse_dir_entries(self, raw_dir: bytes):
        entries = []
        lfn_parts = {}
        for off in range(0, len(raw_dir) - 31, 32):
            ent = raw_dir[off : off + 32]
            first = ent[0]
            if first == 0x00:
                break
            if first == 0xE5:
                lfn_parts.clear()
                continue
            attr = ent[11]
            if attr == 0x0F:
                # VFAT LFN entry
                seq = first & 0x1F
                chars = ent[1:11] + ent[14:26] + ent[28:32]
                part = chars.decode("utf-16-le", errors="ignore").split("\x00")[0]
                lfn_parts[seq] = part
                continue
            if attr & 0x08:
                # Volume ID
                lfn_parts.clear()
                continue

            if lfn_parts:
                name = "".join(lfn_parts[k] for k in sorted(lfn_parts.keys())).strip()
                lfn_parts.clear()
            else:
                stem = ent[0:8].decode("ascii", errors="ignore").rstrip(" ")
                ext = ent[8:11].decode("ascii", errors="ignore").rstrip(" ")
                name = f"{stem}.{ext}" if ext else stem

            if name in (".", ".."):
                continue

            fst_clus_hi = struct.unpack_from("<H", ent, 20)[0]
            fst_clus_lo = struct.unpack_from("<H", ent, 26)[0]
            file_size = struct.unpack_from("<I", ent, 28)[0]
            start_cl = ((fst_clus_hi << 16) | fst_clus_lo) if self.fat_type == 32 else fst_clus_lo
            entries.append({
                "name": name,
                "is_dir": bool(attr & 0x10),
                "start_cluster": start_cl,
                "size": file_size,
            })
        return entries

    def walk(self, rel_prefix=""):
        results = []
        if self.fat_type == 32 and rel_prefix == "":
            raw_root = self.read_chain(self.root_cluster)
            entries = self._parse_dir_entries(raw_root)
        elif rel_prefix == "":
            root_off = (self.rsv + self.num_fats * self.fat_sz) * self.bps
            root_len = self.root_dir_sectors * self.bps
            entries = self._parse_dir_entries(self.img[root_off : root_off + root_len])
        else:
            entries = []

        return self._walk_entries(entries, rel_prefix, results)

    def _walk_entries(self, entries, rel_prefix, results):
        for e in entries:
            rel_path = f"{rel_prefix}/{e['name']}" if rel_prefix else e["name"]
            if e["is_dir"]:
                sub_raw = self.read_chain(e["start_cluster"])
                sub_entries = self._parse_dir_entries(sub_raw)
                self._walk_entries(sub_entries, rel_path, results)
            else:
                data = self.read_chain(e["start_cluster"], e["size"])
                results.append((rel_path, data))
        return results


def validate_bbl(data: bytes):
    if len(data) < BBL_HEADER_SIZE:
        return False, "文件过短"
    magic, version, rec_size, rec_cnt, period_ms, start_ts, end_ts, ticks_rev, diam_mm, flags = (
        struct.unpack_from(BBL_HEADER_FMT, data, 0)
    )
    if magic != BBL_MAGIC:
        return False, f"魔数不匹配: {magic!r}"
    if rec_size != BBL_RECORD_SIZE:
        return False, f"recordSize 不匹配: {rec_size}"
    expected = BBL_HEADER_SIZE + rec_cnt * rec_size
    if len(data) != expected:
        return False, f"长度不匹配: 实际 {len(data)} B != 头部预期 {expected} B (rec_cnt={rec_cnt})"
    return True, f"OK (v{version}, {rec_cnt} 帧, 周期 {period_ms}ms, {start_ts}->{end_ts}ms)"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("raw_img", help="esptool 导出的 ffat 分区原始镜像")
    ap.add_argument("--out-dir", required=True, help="提取文件输出目录")
    ap.add_argument("--save-logical", help="可选：保存解包后的逻辑 FAT 镜像路径")
    args = ap.parse_args()

    raw_path = Path(args.raw_img)
    raw = raw_path.read_bytes()
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    logical, info = wl_unpack_image(raw)
    print(f"[WL] 解包信息: {info}")
    if logical is None:
        print("[WL] 无法从镜像还原 FAT 文件系统。", file=sys.stderr)
        sys.exit(2)

    if args.save_logical:
        Path(args.save_logical).write_bytes(logical)
        print(f"[WL] 已保存逻辑镜像: {args.save_logical} ({len(logical)} bytes)")

    if not looks_like_fat_boot(logical[:512]):
        print("[FAT] 未检测到有效 FAT 引导扇区，停止提取。", file=sys.stderr)
        sys.exit(3)

    reader = FatReader(logical)
    print(
        f"[FAT] FAT{reader.fat_type} | bps={reader.bps} spc={reader.spc} "
        f"clusters={reader.count_of_clusters} root_ents={reader.root_ent_cnt}"
    )

    files = reader.walk()
    if not files:
        print("[FAT] 分区内未找到任何文件。")
        return

    print(f"[FAT] 共发现 {len(files)} 个文件:")
    for rel_path, data in files:
        dst = out_dir / rel_path.lstrip("/")
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(data)
        extra = ""
        if rel_path.lower().endswith(".bbl"):
            ok, msg = validate_bbl(data)
            extra = f" | BBL校验: {msg}"
        print(f"  - {rel_path} ({len(data)} bytes){extra}")


if __name__ == "__main__":
    main()
