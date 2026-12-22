#!/usr/bin/env python3
"""Return serial port for USB-TACH (*IDN? → USB-TACH,...)."""

from __future__ import annotations

import glob
import sys
import time

import serial

PORTS = sorted(glob.glob("/dev/cu.usbmodem*"))


def probe(port: str) -> str | None:
    try:
        ser = serial.Serial(port, 115200, timeout=0.15)
    except Exception:
        return None
    try:
        ser.reset_input_buffer()
        ser.write(b"*IDN?\r\n")
        ser.flush()
        buf = b""
        t0 = time.time()
        while time.time() - t0 < 0.8:
            if ser.in_waiting:
                buf += ser.read(ser.in_waiting)
                if b"\n" in buf:
                    break
            time.sleep(0.02)
        line = buf.decode("ascii", errors="replace").split("\n")[0].strip()
        if line.upper().startswith("USB-TACH"):
            return line
        return None
    finally:
        ser.close()


def main() -> None:
    for port in PORTS:
        idn = probe(port)
        if idn:
            print(port)
            print(idn, file=sys.stderr)
            return
    print("no USB-TACH port found", file=sys.stderr)
    sys.exit(1)


if __name__ == "__main__":
    main()