#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""compare.py <results>...: the codecs against each other over the runs of one or more series of run.sh with the
same setup, from analyze.py's tables. First the means per codec. Then per pair of codecs, over the repetitions of
a series where both ran: the means, the difference with a 95% bootstrap interval, two p values of permutation
tests, over the runs within a series and in brackets with the two codecs swapped within a repetition only, which
takes the time of day out, and how many repetitions the first codec won. Runs that analyze.py does not count are
left out."""
import random
import statistics
import subprocess
import sys
from itertools import combinations
from pathlib import Path

WHAT = {"cold": "cold launches", "kills": "kills", "all_mean": "mean launch, ms", "all_med": "median launch, ms", "waited": "memory stall, ms", "kswapd": "kswapd CPU, s", "sys": "kernel CPU, s"}
SAMPLES = 20000

runs = {}  # (codec, series, repetition) -> analyze.py's row
for series in sys.argv[1:]:
    out = subprocess.run([sys.executable, Path(__file__).with_name("analyze.py"), series], capture_output=True, text=True, check=True).stdout.splitlines()
    head = out[0].split()
    for w in map(str.split, out[1:]):
        if len(w) == len(head) and w[1].isdigit() and w[-1] == "yes":
            runs[w[0], series, int(w[1])] = {k: float(v) for k, v in zip(head[2:-1], w[2:-1])}
codecs = list(dict.fromkeys(k[0] for k in sorted(runs)))
random.seed(1)

print(f"{'codec':14}{'runs':>5}" + "".join(f"{w:>32}" for w in WHAT.values()))
for c in codecs:
    v = [r for k, r in runs.items() if k[0] == c]
    print(f"{c:14}{len(v):5}" + "".join(f"{statistics.mean(r[w] for r in v):18.1f}{f'({min(r[w] for r in v):.0f} to {max(r[w] for r in v):.0f})':>14}" for w in WHAT))


def p_within_series(pairs):
    """the runs of the two codecs shuffled within each series"""
    n = len(pairs)
    seen = abs(sum(x - y for _, x, y in pairs))
    groups = [[v for s, *xy in pairs if s == g for v in xy] for g in {s for s, *_ in pairs}]
    total = sum(map(sum, groups))
    hits = sum(abs(2 * sum(sum(random.sample(g, len(g) // 2)) for g in groups) - total) >= seen - 1e-9 for _ in range(SAMPLES))
    return (hits + 1) / (SAMPLES + 1) if n else 1


def p_within_repetitions(diffs):
    seen = abs(sum(diffs))
    hits = sum(abs(sum(d if random.random() < 0.5 else -d for d in diffs)) >= seen - 1e-9 for _ in range(SAMPLES))
    return (hits + 1) / (SAMPLES + 1)


for a, b in combinations(codecs, 2):
    both = [k[1:] for k in runs if k[0] == a and (b, *k[1:]) in runs]
    if len(both) < 2:
        continue
    print(f"\n{a} against {b}, {len(both)} repetitions")
    for w, name in WHAT.items():
        pairs = [(s, runs[a, s, r][w], runs[b, s, r][w]) for s, r in both]
        d = [x - y for _, x, y in pairs]
        boot = sorted(statistics.fmean(random.choices(d, k=len(d))) for _ in range(SAMPLES // 4))
        lo, hi = boot[len(boot) // 40], boot[-len(boot) // 40]
        print(f"  {name:18}{statistics.mean(x for _, x, _ in pairs):8.1f} {statistics.mean(y for *_, y in pairs):8.1f}   {statistics.mean(d):+8.1f} "
              f"({lo:+.1f} to {hi:+.1f})   p {p_within_series(pairs):.4f} ({p_within_repetitions(d):.4f})   less in {sum(x < 0 for x in d)} of {len(d)}")
