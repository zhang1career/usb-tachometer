#!/usr/bin/env python3
"""Smoke-test USB-TACH CDC v1 on a serial port (default: first WCH usbmodem)."""

from __future__ import annotations

import argparse
import sys
import time
from pathlib import Path

try:
    import serial
except ImportError:
    print("pip install pyserial", file=sys.stderr)
    raise SystemExit(1)


def default_port() -> str:
    script = Path(__file__).resolve().parent / "find_usb_tach.py"
    import subprocess

    out = subprocess.check_output([sys.executable, str(script)], text=True).strip()
    return out.splitlines()[0].strip()


def query(ser: serial.Serial, cmd: str, wait_s: float = 1.0) -> str:
    ser.reset_input_buffer()
    ser.write(f"{cmd}\r\n".encode())
    ser.flush()
    buf = b""
    t0 = time.time()
    while time.time() - t0 < wait_s:
        n = ser.in_waiting
        if n:
            buf += ser.read(n)
            if b"\n" in buf:
                return buf.decode("ascii", errors="replace").strip()
        else:
            time.sleep(0.02)
    return buf.decode("ascii", errors="replace").strip()


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--port", default=default_port())
    p.add_argument("--baud", type=int, default=115200)
    args = p.parse_args()
    ser = serial.Serial(args.port, args.baud, timeout=0.05)
    for cmd in ("*IDN?", "TACH:PIN?", "TACH:CAL:GET?", "TACH:READ?"):
        print(f">> {cmd}")
        print(query(ser, cmd))
    ser.close()


if __name__ == "__main__":
    main()