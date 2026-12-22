#!/usr/bin/env python3
"""Compare disp_frame_encode vs display-digits protocol_encode (6 golden RPM vectors)."""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
FW = REPO / "firmware" / "usb_tachometer"
DD = REPO.parent / "display-digits" / "firmware"

VECTORS = [
    (0, 1),
    (127, 3),
    (128, 3),
    (200, 3),
    (10000, 5),
    (32768, 5),
]

HARNESS = r"""
#include "protocol.h"
#include <stdio.h>
#include <stdint.h>

static uint8_t digit_len(uint32_t v)
{
    uint8_t n = 0;
    if (v == 0U) return 1U;
    while (v > 0U) { n++; v /= 10U; }
    return n;
}

int main(void)
{
    static const int32_t values[] = {0, 127, 128, 200, 10000, 32768};
    uint8_t i;
    for (i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
        Measure m;
        uint8_t buf[PROTOCOL_PACKET_MAX];
        uint8_t n;
        uint8_t j;
        int32_t v = values[i];
        m.value = v;
        m.display_len = digit_len((uint32_t)(v < 0 ? -v : v));
        m.decimals = 0;
        n = protocol_encode(&m, buf);
        printf("%ld", (long)v);
        for (j = 0; j < n; j++) printf(" %02x", buf[j]);
        printf("\n");
    }
    return 0;
}
"""


def run_lines(cmd: list[str], cwd: Path | None = None) -> list[str]:
    proc = subprocess.run(cmd, cwd=cwd, text=True, capture_output=True)
    if proc.returncode != 0:
        sys.stderr.write(proc.stderr)
        raise SystemExit(proc.returncode)
    return [ln.strip() for ln in proc.stdout.splitlines() if ln.strip()]


def parse_line(line: str) -> tuple[int, list[int]]:
    parts = line.split()
    value = int(parts[0])
    bytes_ = [int(p, 16) for p in parts[1:]]
    return value, bytes_


def main() -> int:
    build_dir = REPO / "reports" / "m4" / "p17" / "r1" / "_golden_build"
    build_dir.mkdir(parents=True, exist_ok=True)
    harness = build_dir / "dd_harness.c"
    harness.write_text(HARNESS, encoding="utf-8")

    dd_bin = build_dir / "dd_golden"
    disp_bin = build_dir / "disp_golden"

    dd_src = DD / "src" / "protocol.c"
    dd_inc = DD / "src"

    subprocess.check_call(
        [
            "gcc",
            "-std=c11",
            "-Wall",
            "-Wextra",
            f"-I{dd_inc}",
            str(dd_src),
            str(harness),
            "-o",
            str(dd_bin),
        ]
    )

    subprocess.check_call(
        [
            "gcc",
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-DDISP_GOLDEN_HOST",
            f"-I{FW}",
            str(FW / "disp.c"),
            "-o",
            str(disp_bin),
        ]
    )

    dd_lines = run_lines([str(dd_bin)])
    disp_lines = run_lines([str(disp_bin)])

    if len(dd_lines) != len(VECTORS) or len(disp_lines) != len(VECTORS):
        print("fail: unexpected line count")
        return 1

    failed = 0
    for i, (exp_val, exp_dl) in enumerate(VECTORS):
        dd_val, dd_bytes = parse_line(dd_lines[i])
        disp_val, disp_bytes = parse_line(disp_lines[i])
        if dd_val != exp_val or disp_val != exp_val:
            print(f"fail: vector index {i} value mismatch")
            failed += 1
            continue
        if dd_bytes != disp_bytes:
            print(
                f"fail: value {exp_val} dd={disp_bytes.hex()} disp={disp_bytes.hex()}"
            )
            failed += 1
            continue
        if dd_bytes[2] != exp_dl:
            print(f"fail: value {exp_val} display_len {dd_bytes[2]} != {exp_dl}")
            failed += 1
            continue
        print(f"ok  {exp_val} dl={exp_dl} frame={' '.join(f'{b:02x}' for b in dd_bytes)}")

    if failed:
        print(f"{failed} failed")
        return 1
    print("golden: all 6 vectors match protocol_encode")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())