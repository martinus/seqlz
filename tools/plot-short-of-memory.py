#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""The README's charts of the two tests short of memory, a panel per number, a bar per codec for the mean and
a dot per run: the app launches of a phone, or a kernel build in a VM.

    tools/plot-short-of-memory.py --apps results --apps results-more --note "..." --out docs/plots/apps-phone.svg
    tools/plot-short-of-memory.py --build "1280 MiB=kb-1280/log.txt" --build "1 GiB=kb-1g/log.txt" \\
        --note "..." --out docs/plots/kernel-build.svg

--apps is a results directory of tools/phone-apps/run.sh, its spoiled runs are left out, given again for more
series with the same setup, --build a log of tools/zram-build/run.sh with the VM's memory as the title. A codec whose builds all failed gets no bar but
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
ROWS = ["lzo-rle", "lz4", "seqlz-1", "seqlz-2", "seqlz-3", "zstd"]
LABEL = {"zstd": "zstd 3"}


def name_of(algo):
    algo = re.sub(r"^seqlz-\w+-(\d)$", r"seqlz-\1", algo.replace(":", "-"))
    return {"lzo": "lzo-rle", "zstd-3": "zstd"}.get(algo, algo)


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
    """codec: the cold launches after round 1 of each run, their mean time in ms, warm and hot ones included, and
    how many launches of most runs report their state; one without a time is not in the mean, as in analyze.py"""
    cold, time, counted = {}, {}, []
    for d in (d for results in series for d in sorted(Path(results).iterdir())):
        m = re.fullmatch(r"(\d+)-(.+)", d.name)
        if m and not d.name.endswith("-spoiled"):
            w = [x for x in map(str.split, open(d / "launches.txt")) if len(x) > 3 and int(x[0]) > 1]
            counted.append(sum(x[2] in ("COLD", "WARM", "HOT") for x in w))
            cold.setdefault(name_of(m[2]), []).append(sum(x[2] == "COLD" for x in w))
            time.setdefault(name_of(m[2]), []).append(statistics.mean(int(x[3]) for x in w if int(x[3]) > 0))
    return cold, time, statistics.mode(counted)


def panel(ax, title, what, runs, n, digits):
    top = max(max(v) for v in runs.values())
    for y, codec in enumerate(ROWS):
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
    ax.set_ylim(len(ROWS) - 0.4, -0.6)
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
    ap.add_argument("--title", help="the chart's title, default the device of the README's chart")
    ap.add_argument("--label", action="append", default=[], metavar="CODEC=TEXT", help="another name for a codec's row, \\n breaks the line")
    ap.add_argument("--note", default="", help="the line below the chart: runs, setup and date")
    ap.add_argument("--out", action="append", required=True, help=".svg or .png, more than once for both")
    args = ap.parse_args()

    labels = dict(LABEL)
    if args.apps:
        title = args.title or "Phone: Xiaomi Mi 9T, 25 apps launched in turn"
        labels["lzo-rle"] = "lzo"
        cold, time, counted = launches(args.apps)
        panels = [("starts from scratch, the app was closed", f"cold launches of {counted} per run", cold, {}, 1),
                  ("average launch", "mean time of all launches, ms", time, {}, 0)]
    else:
        title = args.title or "PC: kernel build in a Linux VM on a Ryzen 9 7950X"
        panels = []
        for build in args.build:
            memory, _, log = build.partition("=")
            panels.append((f"with {memory} of RAM", "build time, s", *builds(log), 1))

    labels.update(l.replace("\\n", "\n").split("=", 1) for l in args.label)
    plt.rcParams["font.family"] = ["Noto Sans", "DejaVu Sans"]
    fig, axes = plt.subplots(1, len(panels), figsize=(9.5, 4.1), sharey=True, squeeze=False)
    for ax, p in zip(axes[0], panels):
        panel(ax, *p)
    axes[0][0].set_yticks(range(len(ROWS)), [labels.get(c, c) for c in ROWS])
    axes[0][0].set_ylabel("codec")
    fig.suptitle(title, x=0.012, ha="left", fontsize=13, fontweight="bold", color="#222222")
    fig.text(0.5, 0.02, args.note, ha="center", fontsize=8, color="#555555")
    fig.tight_layout(rect=(0, 0.05, 1, 0.98), w_pad=2)
    for o in args.out:
        fig.savefig(o)


if __name__ == "__main__":
    main()
