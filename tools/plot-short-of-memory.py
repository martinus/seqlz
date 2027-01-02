#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""The charts of the tests short of memory, a panel per number, a bar per codec for the mean and a dot per run: jobs in
a VM for the README, or the app launches of a phone for docs/why.md.

    tools/plot-short-of-memory.py --apps results --apps results-more --note "..." --out docs/plots/apps-phone.svg
    tools/plot-short-of-memory.py --build "browser, 24 tabs, 1 GiB=tabs/log.txt" --build "kernel build, 1280 MiB=kb/log.txt" \\
        --note "..." --out docs/plots/jobs-pc.svg

--apps is a results directory of tools/phone-apps/run.sh, its spoiled runs are left out, given again for more
series with the same setup, --build a log of tools/zram-build/run.sh with the panel's title. --skip leaves a codec out. A codec whose builds all failed gets no bar but
says so. Needs matplotlib and the Noto Sans font.
"""

import argparse
import importlib.util
import re
import statistics
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

spec = importlib.util.spec_from_file_location("plot_readme", Path(__file__).resolve().parent / "plot-readme.py")
plot_readme = importlib.util.module_from_spec(spec)
spec.loader.exec_module(plot_readme)

# from the top; the phone's kernel has lzo where the VM has lzo-rle, in the same row
ROWS = ["lzo-rle", "lz4", "seqlz", "zstd"]
LABEL = {"zstd": "zstd 3"}


def name_of(algo):
    """of a phone's module seqlz-<build>, the phone's lzo, and zram's zstd:3"""
    return "seqlz" if algo.startswith("seqlz-") else {"lzo": "lzo-rle", "lzo-rle-new": "lzo-rle", "zstd:3": "zstd", "zstd-new": "zstd"}.get(algo, algo)


def builds(log):
    """codec: the build times in s of the runs that finished, and the number of runs"""
    ok, n = {}, {}
    for line in open(log, errors="replace"):
        if m := re.match(r"RUN round \d+ (\S+)", line):
            n[name_of(m[1])] = n.get(name_of(m[1]), 0) + 1
        elif m := re.search(r"RESULT (\S+) rc 0 real (\d+) ms", line):
            ok.setdefault(name_of(m[1]), []).append(int(m[2]) / 1000)
    return ok, n


def launches(series):
    """codec: the mean time in ms of the launches after round 1 of each run, and zram's memory in MiB at its end; a
    launch without a time is not in the mean, as in analyze.py"""
    time, memory = {}, {}
    for d in (d for results in series for d in sorted(Path(results).iterdir())):
        m = re.fullmatch(r"(\d+)-(.+)", d.name)
        if m and not d.name.endswith("-spoiled"):
            w = [x for x in map(str.split, open(d / "launches.txt")) if len(x) > 3 and int(x[0]) > 1]
            used = [int(line.split()[3]) for line in open(d / "stats.txt") if line.startswith("mm_stat")][-1]
            memory.setdefault(name_of(m[2]), []).append(used / 2**20)
            time.setdefault(name_of(m[2]), []).append(statistics.mean(int(x[3]) for x in w if int(x[3]) > 0))
    return time, memory


def panel(ax, rows, title, what, runs, n, digits):
    top = max(max(v) for v in runs.values())
    for y, codec in enumerate(rows):
        color = plot_readme.CODECS[codec][1]
        v = runs.get(codec)
        if not v:
            ax.text(top * 0.02, y, f"out of memory in {n[codec]} of {n[codec]} runs", va="center", fontsize=9, color="#333333")
            continue
        mean = statistics.mean(v)
        ax.barh(y, mean, height=0.5, color=color, zorder=2)
        # the runs below the bar, so that they show where they lie inside its length
        ax.scatter(v, [y + 0.36] * len(v), s=9, color="#555555", linewidths=0, alpha=0.7, zorder=3)
        ax.text(mean + top * 0.02, y, f"{mean:.{digits}f}", va="center", fontsize=9, color="#333333")
    ax.set_xlim(0, top * 1.14)
    ax.set_ylim(len(rows) - 0.4, -0.6)
    ax.grid(axis="x", color="#eeeeee", zorder=0)
    ax.tick_params(length=0)
    for side in ("top", "right", "bottom"):
        ax.spines[side].set_visible(False)
    ax.spines["left"].set_color("#bbbbbb")
    ax.set_title(title, fontsize=10.5, loc="left", color="#333333")
    ax.set_xlabel(what)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    what = ap.add_mutually_exclusive_group(required=True)
    what.add_argument("--apps", action="append", metavar="RESULTS")
    what.add_argument("--build", action="append", metavar="MEMORY=LOG")
    ap.add_argument("--title", help="the chart's title, default the one of the README's chart")
    ap.add_argument("--label", action="append", default=[], metavar="CODEC=TEXT", help="another name for a codec's row, \\n breaks the line")
    ap.add_argument("--skip", action="append", default=[], metavar="CODEC", help="leave out a codec that did not run everywhere")
    ap.add_argument("--note", default="", help="the line below the chart: runs, setup and date")
    ap.add_argument("--out", action="append", required=True, help=".svg or .png, more than once for both")
    args = ap.parse_args()

    labels = dict(LABEL)
    if args.apps:
        title = args.title or "Phone: Xiaomi Mi 9T, 24 apps launched in turn"
        # the phone's own kernel has lzo only, lzo-rle-new is the module of a current one
        if any(any(Path(d).glob("*-lzo")) for d in args.apps):
            labels["lzo-rle"] = "lzo"
        time, memory = launches(args.apps)
        panels = [("average launch", "mean time of all launches, ms", time, {}, 0),
                  ("RAM that the compressed memory takes", "zram's memory at the end, MiB", memory, {}, 0)]
    else:
        title = args.title or "PC: heavy work in a Linux VM with too little RAM"
        panels = []
        for build in args.build:
            job, _, log = build.partition("=")
            panels.append((job, "total time, s", *builds(log), 1))
    rows = [c for c in ROWS if c not in args.skip and any(c in p[2] or c in p[3] for p in panels)]

    labels.update(l.replace("\\n", "\n").split("=", 1) for l in args.label)
    plt.rcParams["font.family"] = ["Noto Sans", "DejaVu Sans"]
    fig, axes = plt.subplots(1, len(panels), figsize=(9.5, 4.1), sharey=True, squeeze=False)
    for ax, p in zip(axes[0], panels):
        panel(ax, rows, *p)
    axes[0][0].set_yticks(range(len(rows)), [labels.get(c, c) for c in rows])
    axes[0][0].set_ylabel("codec")
    fig.suptitle(title, x=0.012, ha="left", fontsize=13, fontweight="bold", color="#222222")
    fig.text(0.5, 0.02, args.note, ha="center", fontsize=8, color="#555555")
    fig.tight_layout(rect=(0, 0.05, 1, 0.98), w_pad=2)
    for o in args.out:
        fig.savefig(o)


if __name__ == "__main__":
    main()
