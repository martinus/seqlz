#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""variants.py <results> <name>...: the time per page of up to 4 builds of a codec that took turns in the same runs of
../../phone-apps/run.sh, ALGOS=tm-variants TM=1 VARIANTS=..., the names in that order. The first one in us, the others in
percent against it, over all rounds, with the standard error over the rounds. Put the same build in twice, under another
name: what it differs by is noise. Calls over 300 us are left out, tm.c. Cores 0 to 5 are A55, 6 and 7 A76."""
import statistics
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "phone-apps"))
from runs import counted

BIG = 6
ROWS = [
    ("reads, A55", "r", {"big": False}),
    ("reads, A76", "r", {"big": True}),
    ("reads", "r", {}),
    ("reads, in front, A55", "r", {"big": False, "who": "f"}),
    ("reads, in front, A76", "r", {"big": True, "who": "f"}),
    ("reads in a launch, in front", "r", {"who": "f", "phase": "1"}),
    ("writes", "w", {}),
]


def read(path):
    """(phase, cpu, op, who, variant) -> [n, ns]"""
    return {tuple(w[:5]): [int(x) for x in w[5:7]] for w in map(str.split, path.read_text().splitlines())}


def rounds(results):
    """the counts of every round on its own: /proc/tm goes on counting"""
    for d in sorted(Path(results).glob("*-tm-variants")):
        last = {}
        for f in sorted(d.glob("tm-*.txt")) if counted(d) else []:
            now = read(f)
            yield {k: [x - y for x, y in zip(v, last.get(k, (0, 0)))] for k, v in now.items()}
            last = now


def pick(counts, op, variant, big=None, who=None, phase=None):
    """pages and ns"""
    found = [
        v
        for (ph, cpu, o, w, i), v in counts.items()
        if o == op and int(i) == variant and big in (None, int(cpu) >= BIG) and who in (None, w) and phase in (None, ph)
    ]
    return [sum(x) for x in zip(*found)] or [0, 0]


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    names = sys.argv[2:]
    parts = list(rounds(sys.argv[1]))
    print(f"{len(parts)} rounds\n{'':29}{'M pages':>8}{names[0]:>10}" + "".join(f"{n:>16}" for n in names[1:]))
    for name, op, sel in ROWS:
        total = [[sum(x) for x in zip(*(pick(c, op, v, **sel) for c in parts))] for v in range(len(names))]
        if not total[0] or not all(n for n, _ in total):
            continue
        us = [ns / n / 1000 for n, ns in total]
        line = f"{name:29}{sum(n for n, _ in total) / 1e6:8.2f}{us[0]:7.2f} us"
        for v in range(1, len(names)):
            pairs = [(pick(c, op, 0, **sel), pick(c, op, v, **sel)) for c in parts]
            # a round with few pages says nothing
            change = [100 * (b[1] / b[0] / (a[1] / a[0]) - 1) for a, b in pairs if min(a[0], b[0]) > 2000]
            error = f"{statistics.stdev(change) / len(change) ** 0.5:.1f}" if len(change) > 1 else "?"
            line += f"{100 * (us[v] / us[0] - 1):+10.1f} ±{error}%"
        print(line)


main()
