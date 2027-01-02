# Measuring

How to get the numbers that the other documents report: in a kernel, in userspace, and on a phone.
The numbers that count come from a kernel, because a codec's time depends on everything around it.
The userspace harness is faster to run and is for trying out a change.

- [Pages to measure on](#pages-to-measure-on)
- [Fix the clock first](#fix-the-clock-first)
- [In the kernel](#in-the-kernel)
- [In userspace](#in-userspace)
- [On an Android phone](#on-an-android-phone)
- [Rules that came from getting it wrong](#rules-that-came-from-getting-it-wrong)

## Pages to measure on

Everything here runs on a **corpus**: `<base>.pages` with the pages, 4096 bytes each, and
`<base>.tsv` with one line per page. The paths in the commands below are examples, e.g. `corpus/test`
is the corpus `corpus/test.pages` and `corpus/test.tsv`.

> [!CAUTION]
> The pages contain whatever was in memory, keys and passwords included. `corpus/` and `*.pages` are
> in `.gitignore`. Never commit or publish these files, and delete copies on other machines, e.g. a
> phone, after use.

**Resident pages.** This samples the resident anonymous memory of all processes you may read:

```sh
mkdir -p corpus
./build/seqlz-collect-resident --out corpus/desktop --max-per-process 2000
```

**The pages zram really holds**, the ones reclaim swapped out, come from the zram device itself. zram
decompresses every page on read. The second `dd` runs as you and leaves free slots as holes:

```sh
mkdir -m 700 -p ~/seqlz-corpus
sudo dd if=/dev/zram0 bs=1M iflag=direct status=progress |
    dd of=$HOME/seqlz-corpus/zram0.raw bs=4096 iflag=fullblock conv=sparse
./build/seqlz-import-raw --in ~/seqlz-corpus/zram0.raw --out ~/seqlz-corpus/zram0
```

A dump of 16 KiB pages needs `--page-size 16384`; seqlz compresses blocks of 4 KiB only, so such a
corpus is for the other codecs. It needs an arm64 kernel with 16 KiB pages: the 16 KiB image of the x86-64
Android emulator swaps pages of 4 KiB. The emulator gives Android's 4 KiB pages, see
[tools/android-emu/](../tools/android-emu/README.md).

A dump has no process names, so take a second dump some days later, train on one and measure on the
other. [The plan, §5.3](plan.md#53-statistical-presentation) says why the pages that are trained on
must not be the ones that are measured. `seqlz-split-corpus` splits a corpus into a training and a
test part, and `seqlz-sample-corpus --pages 20000` draws a fixed random sample, the same one for the same
`--seed`, e.g. for the quick benchmark.

## Fix the clock first

The times depend on the clock of the CPU, cold reads most of all: with boost on, two identical runs
differed by up to 520 ns. `tools/pc-bench.sh` sets it, for CPU 2 at 4.5 GHz by default: boost off, the
governor `performance`, the minimum and the maximum frequency the same.

```sh
sudo tools/pc-bench.sh set                # CPU 2, 4.5 GHz; set 3800000 2 3 for other clocks and CPUs
tools/pc-bench.sh show                    # what it is now
sudo tools/pc-bench.sh restore            # boost on, powersave, the hardware's range, on every CPU
```

Every benchmark prints the frequency range and the boost state in its header. A number that goes into
a document needs the minimum equal to the maximum and `boost: 0`. A reboot resets it.

## In the kernel

`tools/zram-vm/run.sh` builds a kernel from a Linux tree with seqlz as a zram backend, boots it in a
VM pinned to CPU 2, and measures zram's reads and writes. With `MODE=swap` it measures the whole page
fault of a swap-out and a swap-in instead. zram stores a same-filled page without the codec, so a fault
on such a page is the kernel's part. `KARGS` adds to the kernel command line.
`LLVM=1` builds the kernel with
clang, as Android does. `run.sh` works on trees with zram's contexts split into compression and
decompression (`tools/kernel-port/zcomp-split.sh` makes one from `mm-unstable`), and on trees whose zram
reads the compressed data through a scatterlist, with `zram-prefetch-sg.patch`. `VARIANTS` puts more builds of
seqlz into the same kernel, from another checkout's `src/` or with other flags, as backends `<name>`: variants of the codec are compared in one
boot, taking turns, which a kernel per variant cannot do. A `src/` from before 1st January 2027, with three
levels and another interface, is refused. At most 8 codecs fit into one boot, `run.sh` refuses more. 7 codecs, 3 boots and 20 000 pages take
about 5 minutes per kernel. `PORT=1` builds the kernel copy as
`tools/kernel-port/port.py` writes it instead of `src/` with the VM's backend, `ALGOS=lz4,seqlz`:
the code the kernel would get, with its tables in one global; it is what to measure a change of
`port.py` or of `static` and inlining with. `wkdm` in `ALGOS` adds WKdm, the page compressor of Wilson
and Kaplan, in Apple's C version: `run.sh` downloads it from xnu, checks its SHA-256 and builds it as
backend `wkdm`; Apple's code is not in this repository.

```sh
ALGOS=lz4,lzo-rle,zstd,seqlz tools/zram-vm/run.sh <linux tree> corpus/first >reads.log
VARIANTS="o2=.:-O2 same=." ALGOS=seqlz,o2,same BOOTS=3 MODE=swap \
    tools/zram-vm/run.sh <linux tree> corpus/first >variants.log
tools/zram-vm/variants.py variants.log    # each variant against seqlz, in us and %
MODE=swap ALGOS=lz4,lzo-rle,zstd,seqlz \
    tools/zram-vm/run.sh <linux tree> corpus/first >swap.log
```

`tools/zram-build/run.sh` measures a whole job: a VM with too little memory builds the kernel with zram as
its only swap, on each codec in turns. It needs no page dump. `MEM` decides what it shows, with 2 GiB the
codecs do not differ, with 1 GiB `lz4` runs out of memory. A build takes 1.5 to 15 minutes, 6 rounds of 6
codecs with 1280 MiB take 2 hours:

```sh
cputune lock 3600MHz -c all    # or any other way to fix the clock of all cores
MEM=1280M tools/zram-build/run.sh <linux tree> out    # out/log.txt, and a table
```

Two more jobs, where the time per request counts next to the total: `JOB=search` is a small search server, 4
processes with a full text index of the kernel source in their memory. `JOB=tabs` is Chrome, headless, with 24 pages
open, which come to the front in turn.

```sh
tools/zram-build/pages.sh pages                        # 24 long Wikipedia articles, once
JOB=search SIZE=150 COUNT=40000 CPUS=4 MEM=1024M tools/zram-build/run.sh <linux tree> out-search
JOB=tabs PAGES=pages COUNT=10 CPUS=4 MEM=1280M tools/zram-build/run.sh <linux tree> out-tabs
```

On pages of your own, `tools/your-dump.sh` does the comparison of [why.md](why.md#8-on-a-dump-of-your-own)
in one command: it imports a zram dump, draws a sample of 20 000 pages, warns if the clock is not
fixed, runs `run.sh` with `MODE=swap`, `BOOTS=3` and zram's prefetch on `lz4`, `lzo-rle`, `zstd` 3 and
`seqlz`, and prints `seqlz-score`'s table:

```sh
tools/your-dump.sh build <linux tree> zram0.raw out    # out/ has the pages, delete it after use
```

`tools/swap-fault/swap_fault.c` does the swap measurement on a running Linux as root, e.g. a rooted
phone, with zram devices that are not in use. `tools/plot-swap-fault.py` draws both, memory against
time, and `tools/plot-codecs.py` the reads and writes of the VM:

```sh
swap_fault corpus/first.pages 2 1 lz4 lzo zstd >cpu2.log    # pages, CPU, first zram index, codecs
tools/plot-swap-fault.py --row "PC=swap.log" --row "Phone, little core=cpu2.log" --out swap-fault.svg
tools/plot-codecs.py --run "first dump=reads.log" --out codecs.svg
```

Some options are for finding where a fault's time goes, all in `KARGS`:

- `zram.zram_warm=1` to `7` warms something right before the timed decompression: seqlz's tables, its
  code, the destination page, or a decode of another or of the same page.
- `zram.zram_pmu=1` counts cycles, instructions, branch and cache misses around every timed
  `zcomp_decompress()`, in the guest. Each read of a counter exits to the host, about 77 µs, so the times
  of such a boot are useless, only the counts are not.
- `seqlz.decomp=1` times `zcomp_decompress()` alone in the read benchmark too, and
  `seqlz.cond=3` runs only its condition "flushed, other page first".

A profile of the whole boot comes from the host, with `perf kvm`. Add `nokaslr` to `KARGS`, else the
guest's addresses move, and give a fixed period, so that the sample counts of two boots compare:

```sh
perf kvm --guest --guestvmlinux=<build>/vmlinux record -e cycles:G,instructions:G -c 50000 -C 2 -- <boot>
```

perf ends with "double free", the data is written anyway. `perf kvm report` did not resolve the
guest's symbols here: map the `[g] 0xffffffff8...` addresses with `<build>/System.map`. A kernel built
once in a directory that stays, with the build steps of `run.sh`, saves the build per run. Short
periods disturb the guest: at 100 000 cycles `lz4`'s swap-in took 7.1 instead of 3.5 µs, so for the
time of one fault use `zram.zram_pmu=1` instead
([explored-designs.md](explored-designs/page-fault.md#the-decoder-in-a-fault-found-110-branch-mispredictions-per-page-that-a-decode-of-the-same-page-before-hides)).

`tools/kernel-port/stress.sh` is the gate of Phase 5, not a benchmark: the kernel's own seqlz from
`port.py`, built with KASAN, lockdep, `DEBUG_ATOMIC_SLEEP` and UBSan, booted in a VM with 4 CPUs. It
writes the corpus to new zram devices, prints `mm_stat` and reads it back, also into a page that another
process writes to, swaps to zram with seqlz under memory pressure for `MINUTES` per boot and compares
every page, and runs the kernel's zram selftests. It fails on any report in the console. With `BUILD`, the
model's memory for the same pages is printed next to `mm_stat`. The boots, 4 CPUs and 2 GiB each, run at
the same time, about 17 minutes with the defaults:

```sh
BUILD=build tools/kernel-port/stress.sh <linux tree> corpus/first stress-logs
```

See [explored-designs.md, "The decoder in a fault"](explored-designs/page-fault.md#the-decoder-in-a-fault-028-µs-slower-than-in-zrams-read-benchmark-warm-caches-give-back-012)
and ["The decoder in a fault, found"](explored-designs/page-fault.md#the-decoder-in-a-fault-found-110-branch-mispredictions-per-page-that-a-decode-of-the-same-page-before-hides).

> [!TIP]
> A single boot can be off: `zstd` came out 18% slower in one boot with nothing changed. Compare
> codecs within one boot, and use `BOOTS=3` before you trust a difference of a few percent: the kernel
> is built once and booted 3 times, the order of `ALGOS` rotated by one per boot, and the end of the
> output has the range of every mean over the boots. `seqlz-score` takes the mean over the boots.

## In userspace

The harness builds zram's `lz4`, `lzo`, `lzo-rle` and `zstd` from a Linux source tree with the
kernel's compiler flags, and seqlz with `lz4`'s. The kernel sources are compiled in place and never
copied into this repository.

```sh
cmake -S . -B build -G Ninja -DSEQLZ_KERNEL_TREE=$HOME/linux
cmake --build build
./build/seqlz-bench-interleaved --codecs lz4,lzo-rle,zstd,seqlz --corpus corpus/test --cpu 2 --out results
./build/seqlz-compare --baseline results/lz4.tsv --candidate results/seqlz.tsv
```

`seqlz-bench-interleaved` runs all codecs in one binary, in turns on the same page, so that drift
of the clock hits all of them alike. Between codecs the kernel VM is still the better judge.
`--no-timing` gives only the sizes. `seqlz-compare` pairs two runs page by page: the saving, and the
difference of every latency percentile, with 95% confidence intervals from a bootstrap over the pages.
Since 31st December 2026 it overwrites what a compressor leaves behind its block, as nothing of that reaches the decoder in zram.
Do not compare its times with older ones.

**For trying out a change, use the quick benchmark.** It takes about 90 s: exact sizes on the whole
corpus, and the times of a sample of 20 000 pages in 5 separate processes, with the median and the
range of the 5. Run the full `seqlz-bench-interleaved` only to confirm a result that goes into a
document.

```sh
tools/quick-bench.sh build corpus/test results lz4,lzo-rle,zstd,seqlz
```

**The swap cost.** `tools/swap-cost.py` measures your `src/` against `main`, with one number at the end. It is what a change
is judged by, see [swap-cost.md](swap-cost.md). `tools/swap-cost.py report <log>...` prints the cost of every codec in the logs
of `tools/zram-vm/run.sh` with `MODE=swap`.

**The score of the charts.** `seqlz-score` puts memory against time per page, the score of
[the plan, §1.1](plan.md#11-the-score-memory-against-time-not-bars), from the output of
`seqlz-bench-*` or of `tools/zram-vm/run.sh`, in either mode; with `MODE=swap` its times are the
swap-out with one call per page and the swap-in with the compressed data flushed, the ones the plan
uses. `--what-if lz4:0.5` adds `lz4` with its own time halved, and with `MODE=swap` the kernel's part
unchanged, for the question of hardware `lz4` (plan R12). The work memory per CPU is in the bytes per
page for each `--device <cpus>:<MiB>`, by default 8 and 32 CPUs with 64 MiB and 1 GiB in zram. A bench
log has it in its "memory per CPU" line, what `kmalloc()` and `vmalloc()` hand out; a log of `run.sh`
does not, `--per-cpu` gives it, with the codec's name in the log. `r`, the reads per write, is 0.73 by
default, a phone's; `--reads-per-write 0.34` is the desktop's. On a running machine it is `pswpin /
pswpout` of `/proc/vmstat` since boot, which `adb shell` can read on an Android phone without root, or
from `seqlz-swap-bursts`:

```sh
./build/seqlz-score --reads-per-write 0.34 run.txt      # the desktop's r
adb shell 'grep -E "^(pswpin|pswpout|workingset_refault_anon) " /proc/vmstat; cat /proc/uptime'
./build/seqlz-score --what-if lz4:0.5 swap.log
./build/seqlz-bench-interleaved --no-timing --codecs lz4,lzo-rle,zstd,seqlz --corpus corpus/test | grep -E '^codec|memory per CPU'
./build/seqlz-score --per-cpu lz4:20512 --per-cpu lzo-rle:16384 --per-cpu zstd:192544 \
    --per-cpu seqlz:16384 --device 8:256 swap.log
./build/seqlz-swap-bursts --seconds 3600
adb shell /data/local/tmp/seqlz-swap-bursts --seconds 900    # an NDK build, on a phone in use, no root
```

**Dictionaries and levels.** `--level` is zram's `algorithm_params` level, which seqlz does not have, `--dict` a dictionary as
zram takes one. `tools/bench-dict.sh` trains one on one dump and measures every codec with and
without it on another. `seqlz-lz-analysis` prices the matches of `lz4hc` or of seqlz's matcher
with other encodings.

**For `perf`.** `--decode-loop <n>` compresses every page once and then only decodes, n times. With
`--cold` the compressed page is flushed and 2 MiB of other data read before each decode, and with
`--compress` it times the compression instead. The difference of two runs with different n, e.g. with
`perf stat -e cycles,instructions,branch-misses`, is the decoder alone.

> [!NOTE]
> The `seqlz-bench-*` binaries contain GPL-2.0-only kernel code, so they are GPL-2.0 works. They
> are for measuring, not for distribution.

## On an Android phone

For arm64 timings on a rooted Android phone, build with the Android NDK and run the binaries over
`adb`. The kernel tree is the same, and its codecs get the flags of an arm64 kernel build:

```sh
cmake -S . -B build-android -G Ninja -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-30 -DANDROID_STL=c++_static \
    -DSEQLZ_KERNEL_TREE=$HOME/linux
cmake --build build-android
adb shell mkdir -p /data/local/tmp/seqlz
adb push build-android/seqlz-bench-interleaved corpus/test.pages corpus/test.tsv /data/local/tmp/seqlz/
```

On arm64 the harness counts cycles with `perf_event_open`, which needs root or
`setprop security.perf_harden 0`. A kernel that opens the counter and never runs it, the Pixel 9a's,
gets `steady_clock` instead, 24.576 MHz there, which the header's `timer` line shows as a step of 40 ns.
`tools/phone-cores.sh` runs the codecs on several cores of a phone without root, each alone in its own
process, and `tools/plot-cores.py` draws them. Fix the clock of the cluster first, e.g. for cpu2 of a Snapdragon 730
at 1804.8 MHz, as root:

```sh
cd /sys/devices/system/cpu/cpu2/cpufreq
echo performance > scaling_governor
echo 1804800 > scaling_max_freq
echo 1804800 > scaling_min_freq
```

To compare two builds, configure both with `-DSEQLZ_ALIGN_FUNCTIONS=ON`. With the kernel's
alignment, a change in one function moves the ones behind it, and on the phone's little core that
alone moved reads by 130 ns. `tools/phone-apps/` is the app launch test: 24 apps, switched in turn,
with the same disksize and the same locked RAM for every codec.

For zram in the phone's own kernel, `tools/zram-phone/` builds the codec as a module for the Mi 9T's
Linux 4.14 and runs `zramphone` on it, each codec alone in its own process, in turns:

```sh
tools/zram-phone/build.sh a <src copy A> out/a     # out/a/seqlz_a.ko: seqlz-a-1 to seqlz-a-3
tools/zram-phone/build.sh b <src copy B> out/b
BUS=1 tools/zram-phone/run.sh corpus/phone.pages out/run out/a/seqlz_a.ko out/b/seqlz_b.ko
```

`run.sh` fixes the cores' clocks, logs the clocks and five temperatures before and after every run,
sets everything back at the end and deletes the pages. Its table is the mean and the range over the
rounds. What it does against noise, measured with one module 3 rounds each
([explored-designs.md](explored-designs/measuring.md#less-noise-on-the-phone-one-codec-per-process-and-the-memorys-clocks-fixed)):

- **One codec per process.** All codecs in one process moved times by up to 1 µs; alone, the writes of
  3 rounds spread by 0.07 to 0.56 µs on the A55 and 0.11 to 0.19 µs on the A76.
- **`BUS=1` fixes the memory's clocks**, the devfreq devices of the L3, the LLCC and the DDR, at their
  highest frequency. On the A55 the writes then spread by 0.04 to 0.11 µs and the cold reads by 0.6 to
  1.5 µs instead of 1.2 to 1.7. The A55's cold reads also get much faster, 25.5 instead of 43.5 µs for
  `lz4`: with one busy core the memory's governors keep its clocks low. So `BUS=1` is for choosing
  between variants of seqlz, not for numbers against `lz4`.
- **`STOP=1` stops Android** while timing. It made no difference beyond `BUS=1`, and the phone has no UI
  meanwhile.
- **Two copies of the same code** under two names show the noise of code placement: 0.07 µs in the
  writes on the A55, 0.16 to 0.22 µs on the A76, up to 0.5 µs in the cold reads. A difference between
  variants below theirs does not count.
- **`COOL=45`**, the default, waits before every run until both clusters are below 45 C. With `BUS=1`
  a long run heated them to 69 C and the kernel held the A76 at 1843 MHz; the summary leaves out a run
  whose core was not at its clock.
- **`COUNTS=1`** adds the kernel instructions per page from `simpleperf`, which do not depend on where
  the code is.

The app test, `tools/phone-apps/run.sh`, has rules of its own
([explored-designs.md](explored-designs/measuring.md#the-app-tests-spread-zrams-memory-moves-by-2-to-3-between-runs-cold-launches-by-51-to-173)).
The phone stays in flight mode after it, `adb shell su -c 'cmd connectivity airplane-mode disable'` ends that:

- **The same for every codec:** disksize, locked RAM and apps. Until 28 Dec 2026 each codec had its own disksize,
  scaled to the same RAM. `lz4` got the smallest one, it filled up, and `lmkd` kills apps once less than
  10% of the swap is free.
- **The mean launch first**, then the memory stall per launch, the kernel's and `kswapd`'s CPU time and zram's memory.
  Not the CPU time of everything: the apps are half of it, and it moves for reasons other than the codec. The mean moves
  by 3.4 to 5.5% between runs of one codec, by 11.4% with `lz4`, which still has cold launches
  ([steadier test](explored-designs/measuring.md#the-app-test-steadier-the-mean-launch-moves-by-34-to-55-between-runs-of-a-codec-instead-of-89-kept)).
  `analyze.py` prints at the end how much each number spreads between runs against between codecs.
- **6 runs per codec** and the codecs in turns. That tells 11% apart in every repetition, 3% it does not.
- **A change of the decoder's prefetches, tables or code size** in turns within one run: `ALGOS=tm-variants TM=1
  VARIANTS=seqlz-base,seqlz-same,seqlz-a tools/phone-apps/run.sh`, then `tools/zram-phone/timer/variants.py`. 3 runs, 66 minutes,
  tell about 3% per swap-in apart. The benchmarks throw more or less out of the caches than real use does, and had the sign
  wrong for one of them ([in turns](explored-designs/decoder.md#the-decoders-prefetches-in-turns-inside-the-app-test-on-the-mi-9t-the-one-of-its-tables-saves-5-to-7-of-a-swap-in-one-of-its-code-costs-5-not-kept)).
- **Lock enough RAM, `HOG`.** 2304 MiB on the Mi 9T. With less the codecs get closer to each other.
- **On a slower phone** the codec matters more. `LITTLE=1` switches the Mi 9T's two big cores off, and every run logs the cores
  that were on. `POWER=1` pauses charging and logs the battery's power, a run takes about 5% of the battery.
- **Never against another series.** The absolute times depend on the setup, and before 29 Dec 2026 it was another one.
- **A spoiled run is repeated.** Android can set the limit on cached processes back, and a launch can hang on a
  dialog; both kill apps for reasons other than the codec. `run.sh`
  repeats such a run once and keeps the spoiled one, `analyze.py` leaves it out. `END=05:55` starts no run
  that would end later.

The pages are as private on the phone as anywhere else: delete them from `/data/local/tmp` afterwards.

## Rules that came from getting it wrong

Each of these cost a wrong result first. The measurements behind them are in
[explored-designs.md, "How the numbers are measured"](explored-designs/measuring.md#how-the-numbers-are-measured).

- **Nothing else runs while a benchmark times.** A build or a test run during a benchmark gave numbers
  that the next clean run did not reproduce.
- **Sample literals with a prime step.** Every 4th or 8th literal is the same byte of each 4- or
  8-byte field, so the sample sees one lane of the page's records: every 4th made the deltas' pricing
  1.0 byte per page worse, the literal table's choice 5.3 bytes, and every 8th lost a third of the hot
  bytes' gain (#299, #301, 31 Oct). The codec samples every 7th. The step is measured for each
  sampler, not taken from another: every 11th, good enough for other uses, cost the table's choice more bytes than every 7th.
- **Interleave, always.** Separate runs drifted by 6%, as much as the effects measured.
- **Reverse the codec order** when a difference is below about 200 ns. All codecs are in one binary,
  and the code layout of one shifts the others.
- **Several processes.** One process's confidence interval covers which pages were sampled, not which
  physical pages its buffers got. Five identical runs gave `zstd -1` against `lz4` from +1800 to
  +4620 ns, with about ±80 ns each.
- **Decode each page once, for the decoder's time.** A decode of the same page just before trains the
  branch predictor: seqlz then decodes a page in a fault in 1.41 instead of 2.01 µs. The read
  benchmark of `tools/zram-vm/run.sh` reads every page 6 times in a row, the userspace harness takes
  the median of 5 decodes, so both make `seqlz` look faster than it is in a swap-in. `MODE=swap` decodes
  each page once per pass and is the one to trust ([explored-designs.md](explored-designs/page-fault.md#the-decoder-in-a-fault-found-110-branch-mispredictions-per-page-that-a-decode-of-the-same-page-before-hides)).
- **Branch misses by variant, not by the sampled line.** `simpleperf record -e branch-misses` on the
  A76 puts the samples on the instructions after a mispredicted branch: in `add4()`, which has no
  branch. That profile put the deltas' misses in the loops of `undelta_literals()`; rewriting the
  loops took 37% of them on the A76 and 22% on the A55, and the two branches per sequence that picked
  the delta's distance took a further 8% and 11%
  ([explored-designs.md](explored-designs/decoder.md#the-deltas-undone-16-bytes-at-a-time-their-distance-picked-once-per-block-22-to-30-fewer-branch-misses-per-page-with-deltas-level-3s-warm-reads-006-to-010-µs-faster-on-the-mi-9t-kept)).
  Use the profile for the function, then count a build without each suspect branch with `misses.c`.
- **On the phone, one codec per process for differences below 1 µs.** With all codecs in one zramphone
  process, the devices taking turns per page, a codec's time depends on the others whose calls run
  between its own: two copies of the same code differed by 0.44 µs, a change looked 0.6 to 1.0 µs slower
  on writes that was the same speed alone, within 0.1 µs between two runs
  ([explored-designs.md](explored-designs/kernel.md#the-compressor-into-a-buffer-of-any-size-the-bitstream-from-the-back-the-same-bytes-in-zram-writes-2-faster-in-the-vm-kept)).
  `tools/zram-phone/run.sh` runs each codec alone, in turns; all codecs in one process only for
  differences of several µs.
- **On the phone, a second module of the same source.** Each module lands its code elsewhere: two
  copies of `main` differed by 0.13 µs in the A55's warm reads and by 2.2 µs in its cold reads, and the
  same decode loop in another module read 0.2 to 0.3 µs slower warm
  ([explored-designs.md](explored-designs/kernel.md#the-kernel-copys-choices-measured-in-one-boot-and-on-the-phone--o3-kept-one-decode-loop-prefetch-no-__aligned64-no-load16)).
  Build the base twice, `build.sh a` and `build.sh a2` from one `src/`, and count a variant's
  difference only where it is larger than `a` against `a2`. The A55's cold reads of 20 000 pages
  decide nothing below 2 µs.
- **In the VM, a copy of the base as a variant too**, `same=.` in `VARIANTS`, as `a2` on the phone. Each
  variant is code in another place of the kernel: the copy of the same source moved swap-ins by up to
  1.2% with clang and 0.6% with gcc, and swap-outs by 0.05 µs. A difference within the copy's, or one
  whose sign turns between gcc and clang, is where the code lands. For a simplification that is no
  reason to keep the complex code: `copy_match()` without its dead branch was first rejected for 0.01
  to 0.03 µs of clang's swap-ins, then kept
  ([explored-designs.md](explored-designs/decoder.md#copy_match-without-its-dead-branch-within-what-the-codes-place-moves-kept)).
- **A change of the decoder goes on the phone, also when the VM finds nothing.** Two simplifications
  stayed within the VM's copy of the same source and still cost the phone: one prefetch per loop
  iteration 0.8 µs of the A76's cold reads, two compares in the fast path 0.2 µs of the A55's warm
  reads
  ([explored-designs.md](explored-designs/decoder.md#five-simplifications-measured-in-the-vm-and-on-the-phone-the-literal-streams-as-arrays-kept-four-not)).
  The A55 is in order, and the A76's cold reads wait for memory, where x86-64 does not.
- **Compressions apart from decompressions.** `lz4hc` touches 256 KiB when it compresses, and moved the
  next codec's cold reads by 300 ns. Every repetition times all compressions first, then all
  decompressions.
