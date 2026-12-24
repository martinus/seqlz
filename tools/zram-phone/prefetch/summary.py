#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""summary.py <log of phone.sh>: us per page without a prefetch, the mean over the rounds, and the change of
each prefetch in % per round. "off again" is the control."""
import collections
import re
import sys

d = collections.defaultdict(list)
cpu = None
for line in open(sys.argv[1]):
    if line.startswith("RUN"):
        cpu = line.split()[4]
    m = re.match(r"RESULT (\S+)\s+(cold|warm)\s+(\d+) KiB (.*?)\s+([\d.]+) us\s+(\S+) %", line)
    if m:
        d[cpu, m[2], m[3], m[4], m[1]].append((float(m[5]), float(m[6])))
codecs = list(dict.fromkeys(k[4] for k in d))
for cpu, name in (("7", "A76"), ("2", "A55")):
    for state in ("cold", "warm"):
        print(f"{name} {state:12}", *[f"{c:>14}" for c in codecs])
        for c, s, kib, what, a in list(d):
            if (c, s, a) != (cpu, state, codecs[0]):
                continue
            cells = []
            for q in codecs:
                v = d[c, s, kib, what, q]
                cells.append(f"{sum(x[0] for x in v) / len(v):11.2f} us" if what == "off" else " ".join(f"{x[1]:+.1f}" for x in v) + " %")
            print(f"{kib:>2} KiB {what:10}", *[f"{x:>14}" for x in cells])
