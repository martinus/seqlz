#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""The table of `MODE=folio tools/zram-vm/run.sh ... | tee log`: folio.py [<log>...], default stdin

Per codec, state, folio size and prefetch: the mean time per 4 KiB page when all 16 pages of a 64 KiB
region are used, and of the first touch of a region, in us. Per boot the median of its runs, then the
mean over the boots and the smallest and largest. "control" is the configuration without a prefetch
measured a second time. The change is against no prefetch with folios of the same size, paired in each
boot; it is real only if its range excludes 0 and is outside the control's.
"""
import re
import statistics
import sys
from collections import defaultdict

PF = {0: "none", 32: "this page", 4: "next page", 36: "both", 16: "next index", 48: "both, index"}
rows = defaultdict(lambda: defaultdict(list))  # (algo, state, order, pf name) -> boot -> [(out, first, page)]
boot = 0
bad = []
for name in sys.argv[1:] or ["/dev/stdin"]:
    boot += 1
    for line in open(name, errors="replace"):
        if line.startswith("BOOT ") and not line.startswith("BOOT 1 "):
            boot += 1
        m = re.search(r"RAW (\S+) order (\d) prefetch (\d+) control (\d) (\S+) run \d+ out (\d+) first (\d+) page (\d+) "
                      r"(?:max \d+ )?reads (\d+) large (\d+) of (\d+)", line)
        if m:
            algo, order, pf, control, state, out, first, page, reads, large, want = m.groups()
            if reads != want or (order != "0" and large != want):
                bad.append(line.strip())
            key = (algo, state, int(order), "control" if control == "1" else PF[int(pf)])
            rows[key][boot].append((int(out), int(first), int(page)))
        elif "RESULT" in line and "RAW" not in line:
            bad.append(line.strip())

print(f"{boot} boots")
for b in bad[:10]:
    print("CHECK:", b)
med = {k: {b: tuple(statistics.median(x[i] for x in v) / 1000 for i in range(3)) for b, v in d.items()} for k, d in rows.items()}
algos = list(dict.fromkeys(k[0] for k in sorted(med)))
for state in ("cold", "other", "after-out"):
    for algo in algos:
        print(f"\n{algo}, {state}: us per page of 16 used (range), change; first touch, change; swap-out per page")
        for order in (0, 2, 4):
            base = med[algo, state, order, "none"]
            for pf in ("none", "control", "this page", "next page", "both", "next index", "both, index"):
                v = med.get((algo, state, order, pf))
                if not v:
                    continue
                cells = []
                for i in (2, 1):
                    x = [v[b][i] for b in v]
                    d = [100 * (v[b][i] / base[b][i] - 1) for b in v]
                    c = "" if pf == "none" else f" {statistics.mean(d):+5.1f}% ({min(d):+5.1f} to {max(d):+5.1f})"
                    cells.append(f"{statistics.mean(x):6.2f} ({min(x):.2f} to {max(x):.2f}){c}")
                print(f"  {4 << order:2d} KiB {pf:12s} {cells[0]:58s} {cells[1]:60s} {statistics.mean(v[b][0] for b in v):.2f}")
