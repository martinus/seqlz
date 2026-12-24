#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""nbr.py <results of NBR=1 run.sh>: how many pages of an aligned block of 16, 32 or 64 KiB came back from
swap together, for blocks with every page in swap before the launch and at least one used after it. Phase 1
is until am returned, phase 2 until the app was left; "app" is the app launched, "rest" everything else. The
last lines are the runs one by one, phase 1."""
import glob
import os
import sys
from collections import Counter, defaultdict

from runs import counted

whole = defaultdict(Counter)  # (phase, who, kind, KiB) -> used pages -> blocks
part = defaultdict(Counter)  # the same for blocks that were in swap in part
runs = defaultdict(Counter)  # (run, who, KiB)
states = Counter()
for name in sorted(glob.glob(sys.argv[1] + "/*/nbr.txt")):
    if not counted(os.path.dirname(name)):
        print("not counted:", name.split("/")[-2])
        continue
    run = name.split("/")[-2]
    lines = []
    for line in open(name):
        w = line.split()
        if w[0] == "LAUNCH":
            lines = []
        elif w[0] != "STATE":
            lines.append(w)
        else:  # the end of a launch: its lines count
            states[w[3]] += 1
            for kind, phase, who, mem, *n in (x for x in lines if x[0] in "BP"):
                kib, used, blocks = map(int, n)
                for m in (mem, "all"):
                    (whole if kind == "B" else part)[int(phase), who, m, kib][used] += blocks
                if kind == "B" and phase == "1":
                    runs[run, who, kib][used] += blocks


def mean(h):
    return sum(k * v for k, v in h.items()) / sum(h.values())


print("launches by state:", dict(states))
for (phase, who, mem, kib), h in sorted(whole.items()):
    n, full = sum(h.values()), kib // 4
    in_part = sum(k * v for k, v in part[phase, who, mem, kib].items())
    in_whole = sum(k * v for k, v in h.items())
    print(f"phase {phase} {who:4} {mem:6} {kib} KiB: {n:7} blocks, used {mean(h):5.2f} of {full}, all used {100 * h[full] / n:3.0f}%, "
          f"one only {100 * h[1] / n:3.0f}%; used pages in blocks partly in swap {100 * in_part / (in_part + in_whole):.0f}%")
for (run, who, kib), h in sorted(runs.items()):
    print(f"{run} {who:4} {kib} KiB: {mean(h):.2f}")
