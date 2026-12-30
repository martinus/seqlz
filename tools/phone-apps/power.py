#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""power.py <results> [<codec> <codec>]: the battery's mean power and energy in rounds 2 and on of runs with POWER=1, from
power.txt (uptime in s, uA, uV, charge in %, status) and marks.txt. With two codecs their difference over the
repetitions, with the p value of a permutation test that swaps the two within a repetition."""
import itertools
import statistics
import sys
from pathlib import Path

from runs import counted

power = {}  # codec -> repetition -> (W, J)
for d in sorted(Path(sys.argv[1]).iterdir()):
    if not d.is_dir() or d.name.endswith("-spoiled") or not counted(d) or not (d / "power.txt").exists():
        continue
    marks = [line.split() for line in (d / "marks.txt").read_text().splitlines()]
    a, b = (float(t) for name, t in marks if name in ("round1", marks[-1][0]))
    lines = [line.split() for line in (d / "power.txt").read_text().splitlines()]
    p = [(float(w[0]), abs(int(w[1])) * int(w[2]) / 1e12, w[4]) for w in lines if len(w) >= 5 and a <= float(w[0]) <= b]
    joule = sum((y[0] - x[0]) * (x[1] + y[1]) / 2 for x, y in itertools.pairwise(p))
    watt = joule / (p[-1][0] - p[0][0])
    charging = sum(x[2] != "Discharging" for x in p)
    print(f"{d.name:22} {b - a:5.0f} s {watt:6.3f} W {joule:6.0f} J" + (f"  {charging} s not on battery" if charging else ""))
    rep, codec = d.name.split("-", 1)
    power.setdefault(codec, {})[rep] = (watt, joule)
for codec, v in power.items():
    print(f"{codec:22} mean of {len(v)}: {statistics.mean(x[0] for x in v.values()):.3f} W, {statistics.mean(x[1] for x in v.values()):.0f} J")
if len(sys.argv) == 4:
    one, two = (power[c] for c in sys.argv[2:])
    reps = sorted(one.keys() & two.keys())
    for k, unit in enumerate("WJ"):
        diff = [one[r][k] - two[r][k] for r in reps]
        as_far = sum(abs(sum(s * x for s, x in zip(sign, diff))) >= abs(sum(diff)) - 1e-9 for sign in itertools.product((1, -1), repeat=len(diff)))
        part = sum(diff) / sum(two[r][k] for r in reps)
        print(f"{sys.argv[2]} - {sys.argv[3]}: {statistics.mean(diff):+.3f} {unit} ({100 * part:+.1f}%), less in {sum(x < 0 for x in diff)} of {len(diff)}, p {as_far / 2 ** len(diff):.3f}")
