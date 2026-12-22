#!/usr/bin/env python3
"""Poll TACH:READ? and print CSV for live RPM debug."""

from __future__ import annotations

import argparse
import csv
import subprocess
import sys
import time
from pathlib import Path

import serial


def find_port() -> str:
    script = Path(__file__).resolve().parent / "find_usb_tach.py"
    out = subprocess.check_output([sys.executable, str(script)], text=True).strip()
    return out.splitlines()[0].strip()


def parse_read(line: str) -> dict[str, str]:
    parts = [p.strip() for p in line.split(",")]
    if len(parts) < 2 or parts[0].upper() != "RPM":
        raise ValueError(line)
    out = {"rpm": parts[1]}
    i = 2
    while i + 1 < len(parts):
        out[parts[i].lower()] = parts[i + 1]
        i += 2
    return out


def query(ser: serial.Serial) -> str:
    ser.reset_input_buffer()
    ser.write(b"TACH:READ?\r\n")
    ser.flush()
    buf = b""
    t0 = time.time()
    while time.time() - t0 < 1.5:
        if ser.in_waiting:
            buf += ser.read(ser.in_waiting)
            if b"\n" in buf:
                return buf.decode("ascii", errors="replace").strip().split("\n")[-1].strip()
        time.sleep(0.01)
    raise TimeoutError(buf.decode("ascii", errors="replace"))


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default=None)
    ap.add_argument("--hz", type=float, default=5.0)
    ap.add_argument("--seconds", type=float, default=20.0)
    ap.add_argument("--csv", type=Path, default=None)
    args = ap.parse_args()
    port = args.port or find_port()
    interval = 1.0 / args.hz
    ser = serial.Serial(port, 115200, timeout=0.05)
    fields = [
        "t_s",
        "rpm",
        "raw_rpm",
        "pulses",
        "total",
        "dt_ms",
        "stale",
        "cal",
    ]
    writer = None
    csv_file = None
    if args.csv:
        args.csv.parent.mkdir(parents=True, exist_ok=True)
        csv_file = args.csv.open("w", newline="")
        writer = csv.DictWriter(csv_file, fieldnames=fields, extrasaction="ignore")
        writer.writeheader()
    print(f"# port={port} hz={args.hz}", flush=True)
    print(",".join(fields), flush=True)
    t_start = time.monotonic()
    n = 0
    try:
        while time.monotonic() - t_start < args.seconds:
            t_loop = time.monotonic()
            try:
                line = query(ser)
                row = parse_read(line)
                row["t_s"] = f"{t_loop - t_start:.3f}"
                print(",".join(row.get(k, "") for k in fields), flush=True)
                if writer:
                    writer.writerow(row)
                n += 1
            except Exception as exc:
                print(f"# err {exc!r}", file=sys.stderr, flush=True)
            sleep = interval - (time.monotonic() - t_loop)
            if sleep > 0:
                time.sleep(sleep)
    finally:
        ser.close()
        if csv_file:
            csv_file.close()
    print(f"# samples={n}", file=sys.stderr)


if __name__ == "__main__":
    main()