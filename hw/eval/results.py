#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Tables of the configuration matrix (Makefile: make results).

Reads, for every configuration given, what `make cfg CFG=<cfg>` left in
build/cfg/<cfg>/:

  uart.log        the board run (cycles per PQC operation, TLS lines, verdicts)
  size.txt        the image's size (riscv64-zephyr-elf-size), _image_ram_end,
                  the core's scratchpad size
  bit/            Vivado's post-route utilization.txt and timing.txt, core.txt

and writes build/results/results.json (everything) and results.md (the
tables). Timing overhead is relative to the first configuration (bare metal),
operation by operation. A configuration without a run or a bitstream gets
empty cells.

Usage: results.py <cfg> [<cfg> ...]   (from the repository root)
"""

import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "fpga"))
from cost_table import utilisation, wns  # noqa: E402

CFG_DIR = Path("build/cfg")
OUT = Path("build/results")
BASE = 0x8000_0000
CLK_HZ = 50_000_000
# XC7A200T (Nexys Video)
DEVICE = {"LUT": 133_800, "FF": 267_600, "BRAM36": 365, "DSP": 740}
SCHEMES = {"Kyber768": "ML-KEM-768", "Dilithium2": "ML-DSA-44"}
OPS = [("ML-KEM-768", "keygen"), ("ML-KEM-768", "encaps"), ("ML-KEM-768", "decaps"),
       ("ML-DSA-44", "keygen"), ("ML-DSA-44", "sign"), ("ML-DSA-44", "verify")]
LABELS = {
    "bare": "Bare metal",
    "freertos": "FreeRTOS",
    "zephyr": "Zephyr",
    "zephyr-u": "Zephyr + U-mode",
    "zephyr-u-tls": "Zephyr + U-mode + TLS 1.3",
}
VERDICTS = ["PQC KAT", "ISOLATION TEST", "TLS TEST"]


def last_run(text):
    """The UART text of the last boot (the capture starts before programming,
    so it can begin with the previous program's output)."""
    i = text.rfind("*** Booting")
    return text[i:] if i >= 0 else text


def parse_uart(path):
    run = {"cycles": {}, "instret": {}, "tls": {}, "verdicts": {}, "stack": {}}
    if not path.exists():
        return None
    scheme = None
    for line in last_run(path.read_text(errors="replace")).splitlines():
        m = re.match(r"(Kyber768|Dilithium2) runs=", line)
        if m:
            scheme = SCHEMES[m.group(1)]
            continue
        m = re.match(r"cycles (\w+) 0 (\d+) (\d+)", line)
        if m and scheme:
            run["cycles"][f"{scheme} {m.group(1)}"] = int(m.group(2))
            run["instret"][f"{scheme} {m.group(1)}"] = int(m.group(3))
            continue
        m = re.match(r"tls cycles (\w+) (\d+)", line)
        if m:
            run["tls"][m.group(1)] = int(m.group(2))
            continue
        m = re.match(r"tls heap_peak (\d+) blocks \d+ of (\d+)", line)
        if m:
            run["tls"]["heap_peak"] = int(m.group(1))
            run["tls"]["heap_size"] = int(m.group(2))
            continue
        m = re.match(r"tls bytes client_to_server (\d+) server_to_client (\d+)", line)
        if m:
            run["tls"]["bytes_c2s"], run["tls"]["bytes_s2c"] = int(m.group(1)), int(m.group(2))
            continue
        m = re.match(r"tls: handshake done: (\S+), (\S+)", line)
        if m:
            run["tls"]["version"], run["tls"]["suite"] = m.group(1), m.group(2)
            continue
        m = re.match(r"rocket-pqc: (\w+) (?:thread )?stack (\d+) of (\d+) bytes used", line)
        if m:
            run["stack"]["pqc"] = int(m.group(2))
            continue
        for v in VERDICTS:
            if line.startswith(v + ": "):
                run["verdicts"][v] = line[len(v) + 2:].split(" ")[0]
    run["complete"] = "rocket-pqc: run end, exit 0" in path.read_text(errors="replace")
    return run


def parse_size(path):
    if not path.exists():
        return None
    s = {}
    for line in path.read_text().splitlines():
        f = line.split()
        if len(f) >= 4 and f[0].isdigit():
            s["text"], s["data"], s["bss"] = int(f[0]), int(f[1]), int(f[2])
        elif line.endswith("_image_ram_end"):
            s["ram_used"] = int(f[0], 16) - BASE
        elif f and f[0] == "spad_kib":
            s["spad_kib"] = int(f[1])
    return s


def parse_area(bit):
    rep = bit / "utilization.txt"
    if not rep.exists():
        return None
    rows = utilisation(rep)
    top = rows.get("whole design", {})
    core = rows.get("Rocket core", {})

    def num(rec, key):
        try:
            return float(rec.get(key, "0"))
        except ValueError:
            return 0.0

    w = wns(bit / "timing.txt")
    area = {
        "core_config": (bit / "core.txt").read_text().strip() if (bit / "core.txt").exists() else "",
        "LUT": int(num(top, "Total LUTs")),
        "FF": int(num(top, "FFs")),
        "BRAM36": num(top, "RAMB36") + num(top, "RAMB18") / 2,
        "DSP": int(num(top, "DSP Blocks")),
        "core_LUT": int(num(core, "Total LUTs")),
        "core_FF": int(num(core, "FFs")),
        "wns_ns": float(w) if w not in ("?", "") else None,
    }
    if area["wns_ns"] is not None:
        # what the 50 MHz implementation's slack allows (an estimate, not a run at that clock)
        area["fmax_mhz_est"] = round(1000.0 / (1000.0 / (CLK_HZ / 1e6) - area["wns_ns"]), 1)
    return area


def pct(x, base):
    return None if x is None or not base else 100.0 * (x - base) / base


def fmt_pct(p):
    return "" if p is None else f"{p:+.1f} %"


def fmt_int(x):
    return "" if x is None else f"{x:,}"


def main():
    cfgs = sys.argv[1:] or list(LABELS)
    res = {}
    for c in cfgs:
        d = CFG_DIR / c
        res[c] = {
            "label": LABELS.get(c, c),
            "run": parse_uart(d / "uart.log"),
            "size": parse_size(d / "size.txt"),
            "area": parse_area(d / "bit"),
        }
    base = res.get("bare", {}).get("run") or {}
    base_cyc = base.get("cycles", {})
    for c, r in res.items():
        cyc = (r["run"] or {}).get("cycles", {})
        over = {f"{s} {o}": pct(cyc.get(f"{s} {o}"), base_cyc.get(f"{s} {o}")) for s, o in OPS}
        vals = [v for v in over.values() if v is not None]
        r["overhead_pct"] = over
        r["overhead_summary"] = {
            "mean": sum(vals) / len(vals) if vals else None,
            "min": min(vals) if vals else None,
            "max": max(vals) if vals else None,
        }
        # ML-DSA-44 sign dominates the total; the total over all six operations
        tot = sum(cyc.get(f"{s} {o}", 0) for s, o in OPS) if len(cyc) == len(OPS) else None
        btot = sum(base_cyc.values()) if len(base_cyc) == len(OPS) else None
        r["overhead_total_pct"] = pct(tot, btot)

    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "results.json").write_text(json.dumps({"configs": res, "device": DEVICE,
                                                   "clk_hz": CLK_HZ}, indent=2))

    md = ["# Bare metal vs FreeRTOS vs Zephyr vs Zephyr + U-mode (+ TLS)", "",
          "TinyRocket (RV32IMAC) on the Nexys Video (XC7A200T) at 50 MHz, every configuration on "
          "the smallest core it runs on, program preloaded in the bitstream. PQC library -Os. "
          "Overhead: board cycles relative to bare metal.", "",
          "## Summary", "",
          "| Configuration | Core | PQC time overhead (all 6 ops) | per op, range | RAM used | "
          "Scratchpad | LUT | FF | BRAM36 | DSP | WNS @ 50 MHz | Verdicts |",
          "|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|"]
    for c, r in res.items():
        a, s, run = r["area"] or {}, r["size"] or {}, r["run"] or {}
        o = r["overhead_summary"]
        rng = "" if o["min"] is None else f"{o['min']:+.1f} .. {o['max']:+.1f} %"
        cc = a.get("core_config", "")
        core = ("?" if not cc else "M only, no PMP" if "NoPMP" in cc else "M+U, 8 PMPs")
        ram = f"{s['ram_used'] / 1024:.1f} KiB" if "ram_used" in s else ""
        spad = f"{s['spad_kib']} KiB" if "spad_kib" in s else ""
        lut = f"{a['LUT']:,} ({100 * a['LUT'] / DEVICE['LUT']:.1f} %)" if a else ""
        ff = f"{a['FF']:,} ({100 * a['FF'] / DEVICE['FF']:.1f} %)" if a else ""
        bram = f"{a['BRAM36']:g} ({100 * a['BRAM36'] / DEVICE['BRAM36']:.1f} %)" if a else ""
        dsp = f"{a['DSP']}" if a else ""
        w = f"{a['wns_ns']:.2f} ns" if a.get("wns_ns") is not None else ""
        ver = ", ".join(f"{k} {v}" for k, v in run.get("verdicts", {}).items())
        md.append(f"| {r['label']} | {core} | {fmt_pct(r['overhead_total_pct'])} | {rng} | {ram} | "
                  f"{spad} | {lut} | {ff} | {bram} | {dsp} | {w} | {ver} |")

    md += ["", "## Cycles per operation (board, 50 MHz) and overhead vs bare metal", "",
           "| Operation | " + " | ".join(r["label"] for r in res.values()) + " |",
           "|---|" + "---:|" * len(res)]
    for s, o in OPS:
        k = f"{s} {o}"
        cells = []
        for r in res.values():
            cyc = (r["run"] or {}).get("cycles", {}).get(k)
            p = r["overhead_pct"].get(k)
            cells.append("" if cyc is None else
                         f"{cyc:,}" + ("" if p is None or r is res.get("bare") else f" ({p:+.1f} %)"))
        md.append(f"| {s} {o} | " + " | ".join(cells) + " |")

    md += ["", "## Memory", "",
           "| Configuration | RAM used (image end) | code + rodata | data | bss + stacks | Scratchpad |",
           "|---|---:|---:|---:|---:|---:|"]
    for r in res.values():
        s = r["size"] or {}
        md.append(f"| {r['label']} | {fmt_int(s.get('ram_used'))} B | {fmt_int(s.get('text'))} B | "
                  f"{fmt_int(s.get('data'))} B | {fmt_int(s.get('bss'))} B | {s.get('spad_kib', '')} KiB |")

    tls = {c: r for c, r in res.items() if (r["run"] or {}).get("tls")}
    for c, r in tls.items():
        t = r["run"]["tls"]
        ms = lambda n: f"{n:,} ({1000 * n / CLK_HZ:.1f} ms)" if n is not None else ""  # noqa: E731
        md += ["", f"## TLS ({r['label']})", "",
               f"{t.get('version', '?')}, {t.get('suite', '?')}, X25519 key exchange, ECDSA P-256 "
               "certificate; client and server in one image, records through memory; the TLS stack "
               "and the server key in their own user-mode domain.", "",
               "| Measure | Value |", "|---|---:|",
               f"| Handshake, client side (cycles) | {ms(t.get('handshake_client'))} |",
               f"| Handshake, server side (cycles) | {ms(t.get('handshake_server'))} |",
               f"| 1 KiB record encrypt (cycles) | {ms(t.get('record_1k_encrypt'))} |",
               f"| 1 KiB record decrypt (cycles) | {ms(t.get('record_1k_decrypt'))} |",
               f"| Handshake bytes client to server / server to client | "
               f"{t.get('bytes_c2s', '')} / {t.get('bytes_s2c', '')} |",
               f"| Mbed TLS heap peak (both ends alive) | {fmt_int(t.get('heap_peak'))} of "
               f"{fmt_int(t.get('heap_size'))} B |"]
    (OUT / "results.md").write_text("\n".join(md) + "\n")
    print("\n".join(md))


if __name__ == "__main__":
    main()
