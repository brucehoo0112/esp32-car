#!/usr/bin/env python3
"""简易串口监视器（ESP32-S3 USB Serial/JTAG）。
用法: python3 tools/serial_monitor.py [--port /dev/cu.usbmodemXXXX] [--reset] [--baud 115200]
"""
import argparse
import glob
import sys
import time

import serial


def find_port():
    ports = sorted(glob.glob("/dev/cu.usbmodem*"))
    return ports[0] if ports else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--reset", action="store_true", help="启动前硬复位")
    args = ap.parse_args()

    port = args.port or find_port()
    if not port:
        sys.exit("未找到 /dev/cu.usbmodem* 设备")
    ser = serial.Serial(port, args.baud, timeout=0.2)
    if args.reset:
        ser.dtr = False
        ser.rts = True
        time.sleep(0.1)
        ser.rts = False
    print(f"--- 监听 {port} (Ctrl+C 退出) ---")
    try:
        while True:
            data = ser.read(1024)
            if data:
                sys.stdout.write(data.decode("utf-8", errors="replace"))
                sys.stdout.flush()
    except KeyboardInterrupt:
        pass
    finally:
        ser.close()


if __name__ == "__main__":
    main()
