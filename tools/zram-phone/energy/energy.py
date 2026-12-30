#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""energy.py <log of energy.sh> <power-raw.txt>: energy per million pages above that of the resting phone, per core,
direction and codec, the mean and each round. At rest is the median over all pauses of a core, a single one can have
the phone's own work in it. The first 2 s of a loop do not count for the power."""
import statistics
import sys

raw = [line.split() for line in open(sys.argv[2])]
samples = [(float(w[1]), abs(float(w[2])) * float(w[3]) / 1e12) for w in raw if len(w) == 4 and w[0] == "P"]
log = [line.split() for line in open(sys.argv[1]) if line.strip()]


def watt(a, b):
    return statistics.mean(w for t, w in samples if a <= t <= b)


rest = {}
for w in log:
    if w[0] == "IDLE":
        rest.setdefault(w[2], []).append(watt(float(w[5]), float(w[6])))
rest = {core: statistics.median(v) for core, v in rest.items()}
found = {}
for w in log:
    if w[0] == "RUN":
        key = (w[2], w[4], w[3])
    elif w[0] == "BEGIN":
        begin = float(w[1])
    elif w[0] == "END":
        end, pages = float(w[1]), int(w[3])
        found.setdefault(key, []).append(((watt(begin + 2, end) - rest[key[0]]) * (end - begin) / pages * 1e6, (end - begin) / pages * 1e6))
    elif w[0] == "FAILED":
        print(*key, *w)
print("cpu dir codec          J per million pages, each round     us per page")
for key, v in sorted(found.items()):
    print(f"{key[0]:3} {key[1]:3} {key[2]:14} {statistics.mean(x[0] for x in v):5.1f}  {', '.join(f'{x[0]:.1f}' for x in v):24} {statistics.mean(x[1] for x in v):8.2f}")
