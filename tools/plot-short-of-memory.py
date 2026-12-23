#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""The README's first chart: the app launches of a phone short of memory on the left, a kernel build in a
VM short of memory on the right, a bar per codec for the mean and a dot per run.

    tools/plot-short-of-memory.py --note "..." --out docs/plots/short-of-memory.svg \\
        --build "1280 MiB=kb-1280/log.txt" --build "1 GiB=kb-1g/log.txt" --apps results

--build is a log of tools/zram-build/run.sh with the VM's memory as the title, --apps the results
directory of tools/phone-apps/run.sh, without its spoiled runs. A codec whose builds all failed gets
no bar but says so. Needs matplotlib and the Noto Sans font.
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


def cold(results):
    """codec: the cold launches after round 1, per run"""
    runs = {}
    for d in sorted(Path(results).iterdir()):
        m = re.fullmatch(r"(\d+)-(.+)", d.name)
        if m and not d.name.endswith("-spoiled"):
            w = [line.split() for line in open(d / "launches.txt")]
            runs.setdefault(name_of(m[2]), []).append(sum(x[2] == "COLD" and int(x[0]) > 1 for x in w if len(x) > 2))
    return runs, {}


def panel(ax, runs, n):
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
        ax.text(mean + top * 0.02, y, f"{mean:.1f}", va="center", fontsize=9, color="#333333")
    ax.set_xlim(0, top * 1.14)
    ax.set_ylim(len(ROWS) - 0.4, -0.6)
    ax.grid(axis="x", color="#eeeeee", zorder=0)
    ax.tick_params(length=0)
    for side in ("top", "right", "bottom"):
        ax.spines[side].set_visible(False)
    ax.spines["left"].set_color("#bbbbbb")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--build", action="append", required=True, metavar="MEMORY=LOG")
    ap.add_argument("--apps", required=True, metavar="RESULTS")
    ap.add_argument("--phone", default="Phone: Xiaomi Mi 9T", help="the heading of the left panel")
    ap.add_argument("--pc", default="PC: Linux VM on a Ryzen 9 7950X", help="the heading of the others")
    ap.add_argument("--note", default="", help="the line below the chart: hardware and date")
    ap.add_argument("--out", action="append", required=True, help=".svg or .png, more than once for both")
    args = ap.parse_args()

    plt.rcParams["font.family"] = ["Noto Sans", "DejaVu Sans"]
    n = len(args.build)
    fig = plt.figure(figsize=(11, 4.3))
    # the phone and the PC as two groups with a gap, each with its own heading and codec names
    phone_grid = fig.add_gridspec(1, 1, left=0.075, right=0.345, top=0.80, bottom=0.20)
    pc_grid = fig.add_gridspec(1, n, left=0.475, right=0.985, top=0.80, bottom=0.20, wspace=0.12)
    phone = fig.add_subplot(phone_grid[0])
    pcs = [fig.add_subplot(pc_grid[k]) for k in range(n)]
    panel(phone, *cold(args.apps))
    phone.set_title("25 apps in turn, starts from scratch", fontsize=10, loc="left", color="#333333")
    phone.set_xlabel("cold launches of 50 per run")
    phone.set_yticks(range(len(ROWS)), ["lzo" if c == "lzo-rle" else LABEL.get(c, c) for c in ROWS])
    for ax, build in zip(pcs, args.build):
        memory, _, log = build.partition("=")
        panel(ax, *builds(log))
        ax.set_title(f"kernel build with {memory} of RAM", fontsize=10, loc="left", color="#333333")
        ax.set_xlabel("build time, s")
        ax.set_yticks(range(len(ROWS)), [LABEL.get(c, c) for c in ROWS] if ax is pcs[0] else [])
    for ax in (phone, pcs[0]):
        ax.set_ylabel("codec")
    for x0, x1, title in ((0.012, 0.345, args.phone), (0.40, 0.985, args.pc)):
        fig.text(x0, 0.935, title, fontsize=13, fontweight="bold", color="#222222")
        fig.add_artist(plt.Line2D([x0, x1], [0.905, 0.905], color="#bbbbbb", lw=0.8))
    fig.text(0.5, 0.02, args.note, ha="center", fontsize=8, color="#555555")
    for o in args.out:
        fig.savefig(o)


if __name__ == "__main__":
    main()
