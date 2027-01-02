---
paths:
  - "bench/**"
  - "docs/measuring.md"
  - "docs/swap-cost.md"
  - "docs/explored-designs.md"
  - "docs/explored-designs/**"
  - "tools/swap-cost.py"
  - "tools/quick-bench.sh"
  - "tools/zram-vm/**"
  - "tools/zram-phone/**"
---

# Measuring and recording

Commands: `docs/measuring.md`, one section per place (kernel, userspace, phone) and the rules that
came from wrong results. Read the section you need.

## Before a run

- The PC is Martin's desktop: ask before a benchmark on it. Plain CPU work needs no question.
- Nothing else may run: `pgrep -af '[s]eqlz-|[q]emu|[r]un.sh'`. Not even a few seconds pinned to another
  core; it spoiled numbers twice.
- The benchmark's header must show minimum = maximum frequency and `boost: 0`. Else ask Martin.

## What to run

- Is a change of `src/` better than `main`? From its checkout, `<pages>` = the VM's four samples below
  without `.pages`:
  1. `tools/swap-cost.py check` (the hard rules, 20 s)
  2. `tools/swap-cost.py quick --linux /home/martinus/gra/linux/moonnova <pages>...` (userspace, 2 minutes)
  3. the same with `final` and `--log <file>` (kernel VM, 15 to 20 minutes): this one decides
  4. the phone, for the matcher, the encoder or the decoder: `tools/zram-phone/build.sh <name> <src>
     <out>` for `main` twice and the change once, then `tools/zram-phone/run.sh`. The change counts only
     where it differs by more than the two builds of `main` do.
- Trying out several candidates: `tools/quick-bench.sh <build> <corpus> <out> lz4,<candidates>` (about
  90 s, exact sizes). Only the VM and the phone's kernel decide.
- Compare within one run or boot only. One VM boot can be off by 18%. A cold-latency difference is real
  only if quick-bench's min/max range excludes 0.
- A branch against `main` in the VM, from the branch's worktree:
  `VARIANTS="main=<worktree of main> same=." ALGOS=lz4,seqlz,main,same BOOTS=3 MODE=swap
  tools/zram-vm/run.sh`, then `tools/zram-vm/variants.py <log>`. `same` is a copy of the branch: a
  difference within its spread is noise. Variants need the interface since 1 Jan 2027.
- Against other codecs in the VM: `ALGOS=lz4,zstd,seqlz BOOTS=3 MODE=swap tools/zram-vm/run.sh <kernel
  tree> <base>`, then `seqlz-score <log>`. About 4 minutes per dump, at most 8 codecs per boot.
- The PC never swaps: no live sampling of swap there.
- `seqlz-bench-interleaved` needs `SEQLZ_KERNEL_TREE`. No `CMAKE_BUILD_TYPE` means Release, which the
  trainer and the benchmarks need.

## Samples

20 000 pages each, `~/seqlz-corpus/<name>-sample20000.pages`: `phone-dump/p1` to `p5` (p1, p2, p4 are
in `train-mix`, which the tables are trained on), `zram0`, `zram0-2026-09-24`, `zram0-2026-09-28`,
`phone-mi9t-2026-10-03`, `phone-mi9t-2026-10-04`. Sizes: all ten, mean per row. VM: p3, p5, `zram0`,
`zram0-2026-09-24`.

Compressed bytes per page (a page stored raw = 4096) are not zsmalloc memory, which is the mean of
column `cost` of quick-bench's `<out>/sizes/<codec>.tsv`. `tools/seqlz-bound/` counts token and offset
bits only.

## Phones

- Xiaomi Mi 9T (A76 and A55, kernel 4.14): the test phone, rooted, `su` works in `adb shell`. MIUI
  refuses `adb install`: push the APK, install it in the file manager.
- Pixel 9a: a static binary in `/data/local/tmp` only. Never root, flash or unlock it. Its cycle counter
  does not run. `tools/phone-cores.sh` runs the codecs per core.
- Delete the test files and every copy of the corpus afterwards.

## Record it

Every measured design, kept or not, gets an entry in its area's file in `docs/explored-designs/` in
the same PR as the code: what, numbers, code location, kept or not and why, its `Status:` line, and its
line in the Catalog of `docs/explored-designs.md`. Older entries it revisits get `Status:` and the
Catalog's `Now:` updated. Format: that file's "Adding or changing an entry".
