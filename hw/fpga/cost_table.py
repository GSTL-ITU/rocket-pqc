#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Utilisation and timing of Nexys Video builds, side by side (Markdown).

Reads <generated-src>/<long name>/obj/report/{utilization,timing}.txt, which
`make fpga-bitstream` writes (Vivado's report_utilization -hierarchical and
report_timing_summary), for every configuration given.

Usage: cost_table.py <Config> [<Config> ...]   (from the repository root)
"""

import re
import sys
from pathlib import Path

GEN = Path("hw/chipyard/fpga/generated-src")
PREFIX = "chipyard.fpga.nexysvideo.NexysVideoHarness."
COLS = ["Total LUTs", "FFs", "RAMB36", "RAMB18", "DSP Blocks"]
# (label, instance name, module name prefix); the first match in the hierarchy
ROWS = [
    ("whole design", "NexysVideoHarness", "(top)"),
    ("Rocket core", "core", "Rocket"),
    ("  CSR file", "csr", "CSRFile"),
    ("  I-side PMP checker", "pmp", "PMPChecker"),
    ("D-cache / scratchpad", "dcache", "DCache"),
    ("UART-TSI bridge", "tsi2tl", "TSIToTileLink"),
    ("SiFive UART", "uart", "TLUART"),
]


def utilisation(path):
    rows = {}
    header = None
    for line in path.read_text().splitlines():
        if not line.startswith("|"):
            continue
        cells = [c.strip() for c in line.strip("|").split("|")]
        if header is None and "Instance" in cells and "Total LUTs" in cells:
            header = cells
            continue
        if header is None or len(cells) != len(header):
            continue
        rec = dict(zip(header, cells))
        for label, inst, mod in ROWS:
            if label not in rows and rec["Instance"] == inst and rec["Module"].startswith(mod):
                rows[label] = rec
    return rows


def wns(path):
    m = re.search(r"^\s*clk_out1_harnessSysPLLNode\s+(-?[\d.]+)", path.read_text(), re.M)
    return m.group(1) if m else "?"


def main():
    configs = sys.argv[1:]
    if not configs:
        sys.exit(__doc__)
    data = {}
    for c in configs:
        rep = GEN / (PREFIX + c) / "obj" / "report"
        data[c] = (utilisation(rep / "utilization.txt"), wns(rep / "timing.txt"))
    print("| | " + " | ".join(configs) + " |")
    print("|---" * (len(configs) + 1) + "|")
    for label, _, _ in ROWS:
        for col in COLS:
            vals = [data[c][0].get(label, {}).get(col, "-") for c in configs]
            if all(v in ("-", "0") for v in vals):
                continue
            print(f"| {label}: {col} | " + " | ".join(vals) + " |")
    print("| WNS at 50 MHz (ns) | " + " | ".join(data[c][1] for c in configs) + " |")


if __name__ == "__main__":
    main()
