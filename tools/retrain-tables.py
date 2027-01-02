#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""retrain-tables.py: seqlz's tables trained again, everything that follows from the counts.

    tools/retrain-tables.py --train <build> --corpus <base> [--name <corpus name>]
    tools/retrain-tables.py --counts <counts file>

--train runs <build>/seqlz-train --corpus <base> --counts (a Release build: 2 min
for the corpus of 13th October), and the counts' head names the corpus as --name, default the
base's file name. --counts takes counts trained before. Then, from the repository's root:

- the 8 lit lines in the order that fits the committed literal tables best, by the sum of the
  differences of their code lengths, so that an unchanged table keeps its number (the order means
  nothing to the format);
- bench/seqlz_counts.txt, and src/seqlz_lengths.h by tools/kernel-port/gen-seqlz-lengths.py;
- the SHA-256 of each table in docs/format.md;
- the tables of the clean-room decoders and writer the tests and fuzzers build,
  tools/format-check/cleanroom/, by their own generators.

Prints which tables changed. The steps left to do by hand are in .claude/rules/format-and-tables.md,
"Retrain"."""

import argparse
import hashlib
import itertools
import re
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools" / "seqlz-ref"))
sys.path.insert(0, str(REPO / "tools" / "kernel-port"))
import format_rst  # noqa: E402
from seqlz_ref import parse_lengths  # noqa: E402

GEN = "tools/kernel-port/gen-seqlz-lengths.py"
COUNTS = "bench/seqlz_counts.txt"
LENGTHS = REPO / "src" / "seqlz_lengths.h"
CLEANROOM = REPO / "tools" / "format-check" / "cleanroom"
ORDER = (
    "# The 8 lit lines are in the order that matches the literal tables trained before them best, by the\n"
    "# sum of the differences of their code lengths: the order means nothing to the format.\n"
)


def gen(*args):
    return subprocess.run([sys.executable, GEN, *args], cwd=REPO, check=True, capture_output=True, text=True).stdout


def lit_lengths(text):
    """the 8 literal tables' code lengths of a seqlz_lengths.h"""
    v = parse_lengths(text)["LIT"]
    return [v[256 * k : 256 * (k + 1)] for k in range(8)]


def ordered(counts, old_text):
    """counts with the lit lines in the order that fits the committed literal tables best"""
    with tempfile.NamedTemporaryFile("w", suffix=".txt") as f:
        f.write(counts)
        f.flush()
        new = lit_lengths(gen(f.name))
    old = lit_lengths(old_text)
    cost = [[sum(abs(a - b) for a, b in zip(old[i], new[j])) for j in range(8)] for i in range(8)]
    perm = min(itertools.permutations(range(8)), key=lambda p: sum(cost[i][p[i]] for i in range(8)))
    lines = counts.split("\n")
    at = [k for k, line in enumerate(lines) if line.startswith("lit ")]
    if len(at) != 8:
        raise SystemExit(f"{len(at)} lit lines in the counts, 8 expected")
    lit = [lines[k] for k in at]
    for i, k in enumerate(at):
        lines[k] = lit[perm[i]]
    counts = "\n".join(lines)
    if list(perm) != list(range(8)) and ORDER not in counts:
        head = "# occurred as a literal on them, or as a literal's delta on the pages coded with deltas.\n"
        if head not in counts:
            raise SystemExit("the counts' head has no line 'occurred as a literal on them, or ...'")
        counts = counts.replace(head, head + ORDER, 1)
    return counts, perm


def table_bytes():
    """each table's code lengths as the bytes that tools/seqlz-ref/seqlz_ref.py hashes"""
    return {k: bytes(v) for k, v in parse_lengths(LENGTHS.read_text()).items()}


def table_hashes():
    return {k: hashlib.sha256(v).hexdigest() for k, v in table_bytes().items()}


def cleanroom_tables():
    """the clean-room code's tables again: D's and R's by the generator its agent wrote, which checks the SHA-256
    against format.md and its kernel copy, W's, which has none, written here as its agent wrote it"""
    tables = table_bytes()
    with tempfile.TemporaryDirectory() as d:
        room = Path(d)
        (room / "tables").mkdir()
        for key, v in tables.items():
            (room / "tables" / f"{key}.bin").write_bytes(v)

        def run(*cmd):
            subprocess.run([str(c) for c in cmd], cwd=room, check=True, stdout=subprocess.DEVNULL)

        src = CLEANROOM / "D" / "src"
        run(sys.executable, CLEANROOM / "D" / "tools" / "gen_tables.py", REPO / "docs" / "format.md", "tables",
            src / "decode_tables.h", CLEANROOM / "D" / "tests" / "lengths.h")
        (room / "seqlz.rst").write_text(format_rst.convert((REPO / "docs" / "format.md").read_text()))
        (room / "gen_tables.py").write_text((CLEANROOM / "R" / "gen_tables.py").read_text())
        run(sys.executable, "gen_tables.py")
        (CLEANROOM / "R" / "seqlz_tables.h").write_text((room / "seqlz_tables.h").read_text())

    path = CLEANROOM / "W" / "cr_tables.h"
    text = path.read_text()
    for key, v in tables.items():
        rows = "".join("    " + ",".join(map(str, v[i : i + 32])) + ",\n" for i in range(0, len(v), 32))
        text, n = re.subn(rf"(CR_{key}\[)\d+(\] = \{{\n)[^}}]*", lambda m: f"{m[1]}{len(v)}{m[2]}{rows}", text)
        if n != 1:
            raise SystemExit(f"{path} has {n} tables of {key}, 1 expected")
    path.write_text(text)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--train", metavar="BUILD", help="a build dir with seqlz-train")
    ap.add_argument("--corpus", help="the corpus base for --train")
    ap.add_argument("--name", help="the corpus' name in the counts' head, default the base's file name")
    ap.add_argument("--counts", help="counts trained before, instead of --train")
    args = ap.parse_args()
    if bool(args.train) == bool(args.counts) or bool(args.train) != bool(args.corpus):
        ap.error("--train and --corpus, or --counts")
    if args.train:
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "counts.txt"
            train = Path(args.train) / "seqlz-train"
            r = subprocess.run([str(train), "--corpus", args.corpus, "--counts", str(out)],
                               capture_output=True, text=True)
            if r.returncode:
                raise SystemExit(f"{train} failed:\n{r.stdout}{r.stderr}")
            counts = out.read_text()
        counts = counts.replace(f"--corpus {args.corpus} ", f"--corpus {args.name or Path(args.corpus).name} ")
    else:
        counts = Path(args.counts).read_text()
    if not re.search(r"^token \d+ ", counts, re.M):
        raise SystemExit("no token line in the counts")

    before = table_hashes()
    counts, perm = ordered(counts, LENGTHS.read_text())
    (REPO / COUNTS).write_text(counts)
    LENGTHS.write_text(gen(COUNTS))
    after = table_hashes()

    spec = REPO / "docs" / "format.md"
    text = spec.read_text()
    for key, h in after.items():
        text, n = re.subn(rf"^(\| `{key}` \| `)[0-9a-f]{{64}}(` \|)$", rf"\g<1>{h}\g<2>", text, flags=re.M)
        if n != 1:
            raise SystemExit(f"docs/format.md has {n} rows for {key}, 1 expected")
    spec.write_text(text)
    cleanroom_tables()

    print(f"lit lines in the order {list(perm)} of the trainer's")
    for key in after:
        print(f"{key}: {'changed' if after[key] != before[key] else 'the same'}")
    if after != before:
        print('next: the steps by hand, .claude/rules/format-and-tables.md, "Retrain"')


if __name__ == "__main__":
    main()
