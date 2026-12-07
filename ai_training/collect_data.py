#!/usr/bin/env python3
"""
Giai doan 1: Thu thap du lieu rung dong 100 Hz tu ESP32-S3 (Data Logger Mode)
va luu thanh file CSV co timestamp + kiem tra chat luong lay mau.

Vi du chay:
  python collect_data.py --port COM3 --duration 120 --output data/idle_noise.csv
  python collect_data.py --port COM3 --duration 900 --output data/normal_bridge_data.csv
"""

import argparse
import csv
import os
import sys
import time
import numpy as np
import serial


def parse_args():
    parser = argparse.ArgumentParser(description="Thu thap du lieu MPU6050 100 Hz qua Serial")
    parser.add_argument("--port", required=True, help="Cong COM (VD: COM3 hoac /dev/ttyACM0)")
    parser.add_argument("--baud", type=int, default=115200, help="Toc do baud (mac dinh: 115200)")
    parser.add_argument("--duration", type=int, default=900, help="Thoi gian thu (giay), mac dinh 900s = 15 phut")
    parser.add_argument("--output", default="data/normal_bridge_data.csv", help="Duong dan file CSV dau ra")
    return parser.parse_args()


def main():
    args = parse_args()
    os.makedirs(os.path.dirname(os.path.abspath(args.output)), exist_ok=True)

    print(f"[INFO] Dang ket noi {args.port} @ {args.baud} baud...")
    try:
        ser = serial.Serial(args.port, args.baud, timeout=2.0)
    except serial.SerialException as e:
        print(f"[ERROR] Khong the mo cong {args.port}: {e}")
        sys.exit(1)

    time.sleep(1.5)
    ser.reset_input_buffer()

    timestamps = []
    rows_written = 0
    start_time = time.time()
    last_print = start_time

    print(f"[INFO] Bat dau thu thap trong {args.duration}s -> {args.output}")
    print("[INFO] Nhan Ctrl+C de dung som va luu file.")

    try:
        with open(args.output, "w", newline="", encoding="utf-8") as f:
            writer = csv.writer(f)
            writer.writerow(["timestamp_ms", "accX", "accY", "accZ"])

            while (time.time() - start_time) < args.duration:
                raw_line = ser.readline().decode("utf-8", errors="ignore").strip()
                if not raw_line or raw_line.startswith("[") or raw_line.startswith("=") or raw_line.startswith("timestamp"):
                    continue

                parts = raw_line.split(",")
                if len(parts) != 4:
                    continue

                try:
                    ts = int(parts[0])
                    ax = float(parts[1])
                    ay = float(parts[2])
                    az = float(parts[3])
                except ValueError:
                    continue

                writer.writerow([ts, f"{ax:.5f}", f"{ay:.5f}", f"{az:.5f}"])
                timestamps.append(ts)
                rows_written += 1

                now = time.time()
                if now - last_print >= 5.0:
                    elapsed = now - start_time
                    rate = rows_written / max(elapsed, 1e-3)
                    print(f"  -> {elapsed:6.1f}s / {args.duration}s | {rows_written:6d} mau | ~{rate:5.1f} Hz")
                    last_print = now

    except KeyboardInterrupt:
        print("\n[INFO] Nguoi dung dung thu thap som.")
    finally:
        ser.close()

    print(f"\n[DONE] Da luu {rows_written} mau vao {args.output}")
    if len(timestamps) > 2:
        dts = np.diff(np.array(timestamps, dtype=np.float64))
        mean_dt = float(np.mean(dts))
        std_dt = float(np.std(dts))
        dropped = int(np.sum(dts > 15.0))  # > 15 ms khi ky vong la 10 ms
        eff_hz = 1000.0 / mean_dt if mean_dt > 0 else 0.0
        print(f"[STATS] dt trung binh = {mean_dt:.2f} ms (std = {std_dt:.2f} ms) | Tan so thuc = {eff_hz:.2f} Hz")
        print(f"[STATS] So khoang co kha nang mat mau (dt > 15ms): {dropped}")


if __name__ == "__main__":
    main()
