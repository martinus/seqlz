#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""summary.py <results>...: what tm.ko (tm.c) counted in runs of ../../phone-apps/run.sh with TM=1, the rounds
after the first. Per codec, over its runs: how the calls spread over the cores, the callers and the launches,
the time and the clock per page, and per run what the prefetch of the compressed data does. Times are means in us
per page. tm.ko sums the calls up to 300 us; the longer ones, which only zstd has more than a few of, come from
the histogram, and are left out for the prefetch. "at" is the mean clock in MHz, weighted by time. The Mi 9T's
cores 0 to 5 are A55, 6 and 7 A76."""
import statistics
import sys
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "phone-apps"))
from runs import counted

BIG = 6
LONG = 82  # the first bucket all over 300 us
WHO = {"k": "kswapd", "f": "in front, system", "b": "the rest"}


def read(path):
    """(phase, cpu, op, who, prefetch) -> [n, ns, cycles, bytes, n_long, histogram...]"""
    return {tuple(w[:5]): [int(x) for x in w[5:]] for w in map(str.split, path.read_text().splitlines())}


runs = defaultdict(dict)  # codec -> run -> counts of the rounds after the first
for series in map(Path, sys.argv[1:]):
    for d in sorted(series.iterdir()):
        rounds = sorted(d.glob("tm-*.txt"))
        # tm-variants is for variants.py
        if len(rounds) < 2 or not counted(d) or d.name.endswith("-tm-variants"):
            continue
        first, last = read(rounds[0]), read(rounds[-1])
        runs[d.name.split("-", 1)[1].removeprefix("tm-")][d] = {k: [x - y for x, y in zip(v, first.get(k, [0] * len(v)))] for k, v in last.items()}


def pick(counts, op, big=None, who=None, phase=None, pf=None):
    """the sum of the slots"""
    out = [0] * 6
    for (ph, cpu, o, w, p), v in counts.items():
        if o == op and big in (None, int(cpu) >= BIG) and who in (None, w) and phase in (None, ph) and pf in (None, p):
            # the sixth: ns of the calls over 300 us, buckets of tm.c's bucket()
            long = sum(n * 2 ** (b // 8 + 8) * (1 + (b % 8 + 0.5) / 8) for b, n in enumerate(v[5:]) if b >= LONG)
            out = [a + b for a, b in zip(out, [*v[:5], long * v[4] / max(1, sum(v[5 + LONG:]))])]
    return out


def us(s):
    """with the calls over 300 us"""
    return (s[1] + s[5]) / (s[0] + s[4]) / 1000 if s[0] else float("nan")


def us_short(s):
    return s[1] / s[0] / 1000


def calls(s):
    return s[0] + s[4]


def mhz(s):
    return 1000 * s[2] / s[1] if s[1] else float("nan")


for codec, per_run in runs.items():
    print(f"\n{codec}, {len(per_run)} runs")
    total = [pick(c, op) for c in per_run.values() for op in "wr"]
    writes, reads = sum(map(calls, total[::2])), sum(map(calls, total[1::2]))
    print(f"  {writes / len(per_run) / 1e6:.2f} M pages written per run, {reads / len(per_run) / 1e6:.2f} M read, {reads / writes:.2f} reads per write, "
          f"over 300 us: {sum(s[4] for s in total[::2]) / writes:.3%} and {sum(s[4] for s in total[1::2]) / reads:.3%}")
    print(f"  {'':34}{'share':>8}{'on A76':>8}{'A76 us':>9}{'at':>6}{'A55 us':>9}{'at':>6}{'all us':>9}")
    rows = [("writes, " + n, "w", {"who": w}) for w, n in WHO.items()] + [("writes", "w", {})]
    rows += [("reads, " + n, "r", {"who": w}) for w, n in WHO.items()]
    rows += [("reads in a launch, " + WHO["f"], "r", {"who": "f", "phase": "1"}), ("reads", "r", {})]
    for name, op, sel in rows:
        # the times without the prefetch
        b, l, a = ([sum(x) for x in zip(*(pick(c, op, big=g, pf="0", **sel) for c in per_run.values()))] for g in (True, False, None))
        whole = sum(calls(pick(c, op, pf="0")) for c in per_run.values())
        if a[0]:
            print(f"  {name:34}{calls(a) / whole:8.1%}{calls(b) / calls(a):8.1%}{us(b):9.2f}{mhz(b):6.0f}{us(l):9.2f}{mhz(l):6.0f}{us(a):9.2f}")
    print("  the prefetch, change of the time per read, a number per run")
    for name, sel in {"A76": {"big": True}, "A55": {"big": False}, "all": {}, "all, launch, " + WHO["f"]: {"who": "f", "phase": "1"},
                      "all, launch, in front, A55": {"who": "f", "phase": "1", "big": False}, "all, launch, in front, A76": {"who": "f", "phase": "1", "big": True}}.items():
        d = []
        for c in per_run.values():
            off, on = pick(c, "r", pf="0", **sel), pick(c, "r", pf="1", **sel)
            if off[0] and on[0]:
                d.append(100 * (us_short(on) / us_short(off) - 1))
        if d:
            print(f"  {name:34}" + " ".join(f"{x:+6.1f}" for x in d) + f"   mean {statistics.mean(d):+.1f}%")
