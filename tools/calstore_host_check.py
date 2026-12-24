#!/usr/bin/env python3
"""Build and run CALSTORE_HOST unit checks (DataFlash record logic)."""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
FW = REPO / "firmware" / "usb_tachometer"
OUT = FW / "_calstore_host"
LOG = REPO / "reports" / "m6" / "r2" / "host_check.log"


def main() -> int:
    LOG.parent.mkdir(parents=True, exist_ok=True)
    OUT.mkdir(parents=True, exist_ok=True)
    src = FW / "calstore.c"
    exe = OUT / "calstore_host"
    cc = [
        "cc",
        "-std=c99",
        "-Wall",
        "-Wextra",
        "-DCALSTORE_HOST",
        "-DFREQ_SYS=16000000UL",
        "-o",
        str(exe),
        str(src),
    ]
    lines: list[str] = []
    lines.append(" ".join(cc))
    build = subprocess.run(cc, capture_output=True, text=True)
    lines.append(build.stdout)
    if build.stderr:
        lines.append(build.stderr)
    if build.returncode != 0:
        lines.append(f"build failed: {build.returncode}")
        LOG.write_text("\n".join(lines))
        return build.returncode
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    lines.append(run.stdout)
    if run.stderr:
        lines.append(run.stderr)
    lines.append(f"exit={run.returncode}")
    LOG.write_text("\n".join(lines))
    if run.returncode != 0:
        return run.returncode
    if "CALSTORE_HOST ok" not in run.stdout:
        print("missing CALSTORE_HOST ok", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())