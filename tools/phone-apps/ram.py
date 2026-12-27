#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""ram.py <results> <reference cell> [<first>-<last>]...: how much more RAM a codec needs to do what the
reference does. <results> holds a directory of run.sh per cell, <codec>-<HOG in MiB>. A cell with less locked
than the reference has that much more RAM. Per number of analyze.py: the mean difference to the reference in the
same repetitions, and the RAM where straight lines between the cells reach 0, the largest if there are several,
with a 95% bootstrap interval over the repetitions. The ranges are repetitions that were run as a part of their
own and are drawn apart, e.g. 1-6 7-10."""
import random
import statistics
import subprocess
import sys
from pathlib import Path

WHAT = {"all_mean": "mean launch, ms", "all_med": "median launch, ms", "cold": "cold launches", "kills": "kills"}
SAMPLES = 10000

cells = {}  # name -> {repetition: analyze.py's row}
for cell in sorted(Path(sys.argv[1]).iterdir()):
    out = subprocess.run([sys.executable, Path(__file__).with_name("analyze.py"), cell], capture_output=True, text=True, check=True).stdout.splitlines()
    head = out[0].split()
    for w in map(str.split, out[1:]):
        if len(w) == len(head) and w[1].isdigit() and w[-1] == "yes":
            cells.setdefault(cell.name, {})[int(w[1])] = {k: float(v) for k, v in zip(head[2:-1], w[2:-1])}
ref = cells[sys.argv[2]]


def hog(name):
    return int(name.rsplit("-", 1)[1])


more = sorted((hog(sys.argv[2]) - hog(c), c) for c in cells if c != sys.argv[2])
parts = [range(int(a), int(b) + 1) for a, b in (x.split("-") for x in sys.argv[3:])] or [sorted(ref)]
random.seed(1)

print(f"{'cell':22}{'runs':>5}" + "".join(f"{w:>28}" for w in WHAT.values()))
for _, c in [(0, sys.argv[2]), *more]:
    v = cells[c].values()
    print(f"{c:22}{len(v):5}" + "".join(f"{statistics.mean(r[w] for r in v):14.1f}{f'({min(r[w] for r in v):.0f} to {max(r[w] for r in v):.0f})':>14}" for w in WHAT))


def differences(drawn, w):
    """(MiB more than the reference, mean difference) per cell, over the drawn repetitions"""
    rows = []
    for mib, c in more:
        d = [cells[c][r][w] - ref[r][w] for r in drawn if r in cells[c] and r in ref]
        if d:
            rows.append((mib, statistics.fmean(d)))
    return rows


def equal_at(rows):
    if rows[-1][1] > 0:
        return float("inf")
    for (a, x), (b, y) in reversed(list(zip(rows, rows[1:]))):
        if x > 0 >= y:
            return a + (b - a) * x / (x - y)
    return float("-inf")


for w, name in WHAT.items():
    rows = differences([r for p in parts for r in p], w)
    boot = sorted(equal_at(differences([r for p in parts for r in random.choices(p, k=len(p))], w)) for _ in range(SAMPLES))
    print(f"\n{name}, difference to {sys.argv[2]}: " + ", ".join(f"{mib:+} MiB {d:+.1f}" for mib, d in rows))
    print(f"  equal at {equal_at(rows):+.0f} MiB, 95% {boot[SAMPLES // 40]:+.0f} to {boot[-SAMPLES // 40 - 1]:+.0f}")
