#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""summary.py <log.txt>: run.sh's runs per codec, the mean and the range, CPU times in seconds over all CPUs."""
import re
import statistics
import sys

runs = {}
for line in open(sys.argv[1], errors="replace"):
    m = re.search(r"RESULT (\S+) rc (\d+) (.*)", line)
    if m and m[2] == "0":
        w = m[3].replace(" ms ", " ").split()
        runs.setdefault(m[1], []).append(dict(zip(w[::2], map(int, w[1::2]))))
    elif m := re.search(r"RESULT (\S+) LATENCY (.*)", line):
        # comes right after the run's own line
        w = m[2].split()
        runs[m[1]][-1].update(zip(w[::2], map(int, w[1::2])))
    elif "FAILED" in line or "panic" in line:
        print(line.rstrip())
cols = [("real", 1e3, "real s"), ("sys", 100, "sys s"), ("user", 100, "user s"), ("pswpout", 1e6, "out M"), ("pswpin", 1e6, "in M"),
        ("refault_file", 1e6, "refault M"), ("zram_mean_orig", 2**20, "in zram MiB"), ("zram_mean_used", 2**20, "RAM MiB"),
        ("zram_max_used", 2**20, "max RAM MiB")]
if any("p50_us" in r for rs in runs.values() for r in rs):
    # per query of search, per switch of tabs
    cols[1:1] = [("p50_us", 1e3, "p50 ms"), ("p95_us", 1e3, "p95 ms"), ("max_us", 1e3, "max ms")]
print(f"{'codec':10s} {'runs':>4s} " + " ".join(f"{name:>20s}" for _, _, name in cols))
for a, rs in runs.items():
    cells = []
    for key, div, _ in cols:
        v = [r[key] / div for r in rs]
        cells.append(f"{statistics.mean(v):.4g} ({min(v):.4g}-{max(v):.4g})")
    print(f"{a:10s} {len(rs):4d} " + " ".join(f"{c:>20s}" for c in cells))
