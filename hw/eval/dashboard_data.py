#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Data files for the results dashboard, from build/results/results.json
(make results). Writes build/results/dash-{summary,ops,tls}.json, each
{"rows": [...], "meta": [...]}; meta carries this script's text, so that the
numbers can be traced to the code that shaped them.

Also writes build/results/dash-progress.json: where each configuration is in
the overnight run (build/matrix.log and the stage files' times), so that the
run can be followed from the dashboard while it goes.

Usage: dashboard_data.py   (from the repository root, after make results;
                            the progress file alone if there is no results.json)
"""

import json
import re
from datetime import datetime
from pathlib import Path

OUT = Path("build/results")
SRC = OUT / "results.json"
OPS = [("ML-KEM-768", "keygen"), ("ML-KEM-768", "encaps"), ("ML-KEM-768", "decaps"),
       ("ML-DSA-44", "keygen"), ("ML-DSA-44", "sign"), ("ML-DSA-44", "verify")]
ISOLATION = {"bare": "none", "freertos": "none (no U-mode)", "zephyr": "none (userspace off)",
             "zephyr-u": "PMP, PQC in its own domain", "zephyr-u-tls": "PMP, PQC and TLS in own domains"}


LABELS = {"bare": "Bare metal", "freertos": "FreeRTOS", "zephyr": "Zephyr",
          "zephyr-u": "Zephyr + U-mode", "zephyr-u-tls": "Zephyr + U-mode + TLS 1.3"}
LOG = Path("build/matrix.log")


def hm(t):
    return datetime.fromtimestamp(t).strftime("%H:%M")


def progress(meta):
    """One row per configuration: QEMU verdict, board stage, times."""
    log = LOG.read_text(errors="replace") if LOG.exists() else ""
    rows = []
    for i, c in enumerate(LABELS):
        q = re.search(rf"^=== {re.escape(c)} \(QEMU\): (\w+)", log, re.M)
        st = re.search(rf"^=== {re.escape(c)}: start (\S+ \S+)", log, re.M)
        ok = re.search(rf"^=== {re.escape(c)}: PASS (\S+)", log, re.M)
        bad = re.search(rf"^=== {re.escape(c)}: FAIL", log, re.M)
        row = {"order": i, "config": c, "label": LABELS[c], "qemu": q.group(1) if q else "waiting",
               "board": "waiting", "step": "", "started": None, "finished": None, "minutes": None}
        if st:
            t0 = datetime.strptime(st.group(1), "%Y-%m-%d %H:%M:%S")
            row["started"] = t0.strftime("%H:%M")
            d = Path("build/cfg") / c
            newer = lambda f: f.exists() and f.stat().st_mtime >= t0.timestamp()
            if ok:
                t1 = datetime.strptime(f"{t0:%Y-%m-%d} {ok.group(1)}", "%Y-%m-%d %H:%M:%S")
                row.update(board="PASS", step="done", finished=t1.strftime("%H:%M"),
                           minutes=round((t1 - t0).total_seconds() / 60, 1))
            elif bad:
                row.update(board="FAIL", step=f"see build/cfg-{c}.log")
            else:
                row["board"] = "running"
                if newer(d / "bit" / "NexysVideoHarness.bit"):
                    row["step"] = "board run (program, UART)"
                elif newer(d / "image.elf"):
                    row["step"] = "bitstream (Vivado)"
                else:
                    row["step"] = "software image"
                row["minutes"] = round((datetime.now() - t0).total_seconds() / 60, 1)
        rows.append(row)
    meta = meta + [{"label": "Run log", "value": "build/matrix.log"},
                   {"label": "Written", "value": datetime.now().astimezone().isoformat(timespec="seconds")}]
    (OUT / "dash-progress.json").write_text(json.dumps({"rows": rows, "meta": meta}, indent=1))
    print(f"dash-progress.json: {len(rows)} rows")


def r1(x, n=1):
    return None if x is None else round(x, n)


def main():
    me = Path(__file__).read_text()
    code = [{"label": "dashboard_data.py", "value": me, "type": "code", "lang": "python"}]
    OUT.mkdir(parents=True, exist_ok=True)
    progress(code)
    if not SRC.exists():
        return
    res = json.loads(SRC.read_text())
    cfgs, dev = res["configs"], res["device"]
    meta = code + [{"label": "Input", "value": "build/results/results.json (hw/eval/results.py, "
                    "from build/cfg/<cfg>/uart.log, size.txt, bit/utilization.txt, bit/timing.txt)"}]

    summary = []
    for i, (c, r) in enumerate(cfgs.items()):
        a, s, run = r["area"] or {}, r["size"] or {}, r["run"] or {}
        o = r["overhead_summary"]
        nopmp = "NoPMP" in a.get("core_config", "")
        summary.append({
            "order": i, "config": c, "label": r["label"], "isolation": ISOLATION.get(c, ""),
            "core": ("M only, no PMP" if nopmp else "M+U, 8 PMPs")
                    + (f", {s['spad_kib']} KiB" if s and "spad_kib" in s else ""),
            "overhead_total_pct": r1(r["overhead_total_pct"], 1),
            "overhead_min_pct": r1(o["min"], 1), "overhead_max_pct": r1(o["max"], 1),
            "ram_used_kib": r1(s["ram_used"] / 1024) if "ram_used" in s else None,
            "code_kib": r1(s["text"] / 1024) if "text" in s else None,
            "spad_kib": s.get("spad_kib"),
            "lut": a.get("LUT"), "lut_pct": r1(100 * a["LUT"] / dev["LUT"]) if a else None,
            "ff": a.get("FF"), "ff_pct": r1(100 * a["FF"] / dev["FF"]) if a else None,
            "bram36": a.get("BRAM36"), "bram_pct": r1(100 * a["BRAM36"] / dev["BRAM36"]) if a else None,
            "dsp": a.get("DSP"), "wns_ns": a.get("wns_ns"), "fmax_mhz_est": a.get("fmax_mhz_est"),
            "core_lut": a.get("core_LUT"),
            "verdicts": ", ".join(f"{k} {v}" for k, v in run.get("verdicts", {}).items()),
        })
    ops = []
    for c, r in cfgs.items():
        cyc = (r["run"] or {}).get("cycles", {})
        for s, o in OPS:
            k = f"{s} {o}"
            if k in cyc:
                ops.append({"config": c, "label": r["label"], "op": k, "cycles": cyc[k],
                            "overhead_pct": r1(r["overhead_pct"].get(k), 1)})

    tls = []
    for c, r in cfgs.items():
        t = (r["run"] or {}).get("tls") or {}
        names = [("handshake_client", "Handshake, client side", "cycles"),
                 ("handshake_server", "Handshake, server side", "cycles"),
                 ("record_1k_encrypt", "1 KiB record, encrypt", "cycles"),
                 ("record_1k_decrypt", "1 KiB record, decrypt", "cycles"),
                 ("heap_peak", "Mbed TLS heap peak", "bytes"),
                 ("bytes_c2s", "Handshake bytes, client to server", "bytes"),
                 ("bytes_s2c", "Handshake bytes, server to client", "bytes")]
        for key, name, unit in names:
            if key in t:
                tls.append({"config": c, "measure": key, "name": name, "value": t[key], "unit": unit,
                            "ms": r1(1000 * t[key] / res["clk_hz"]) if unit == "cycles" else None})

    for name, rows in (("summary", summary), ("ops", ops), ("tls", tls)):
        (OUT / f"dash-{name}.json").write_text(json.dumps({"rows": rows, "meta": meta}, indent=1))
        print(f"dash-{name}.json: {len(rows)} rows")


if __name__ == "__main__":
    main()
