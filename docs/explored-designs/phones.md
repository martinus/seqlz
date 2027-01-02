# Explored designs: Phones: Mi 9T, Pixel 9a

The entries of one area of the [catalog](../explored-designs.md#catalog). How to read and add them:
[explored-designs.md](../explored-designs.md).

## arm64: on a phone, `seqlz-fast-lit` is 1.7 to 1.9 times `lz4` at cold p99

Status: measurement, 2026-10-03. Now: Decoder faster since #60 and #62 ("seqlz's decoder for an in-order core", "The next token before the copies"); zram in the phone kernel: "In the phone's own kernel". Tables and format changed since.

*The gap to `lz4` is larger on arm64 than on x86-64, largest on the in-order little core.* The old phone
of `plan.md` §4: Xiaomi Mi 9T, Snapdragon 730, MIUI 12.1.1 with its Linux 4.14 kernel, rooted. Little
core cpu2 (Kryo 470 Silver, Cortex-A55 based) fixed at 1804.8 MHz, big core cpu7 (Kryo 470 Gold,
Cortex-A76 based) fixed at 2208 MHz, both with the `performance` governor and min equal to max. A busy loop
counted 1.70 to 1.80 GHz on cpu2 and 2.18 to 2.21 GHz on cpu7 in 40 samples of each. Built with the Android NDK r30 (clang 21),
the codecs with the flags of an arm64 `defconfig` build of the kernel (`cmake/kernel_codecs.cmake`).
`tools/quick-bench.sh` on the 20 000 page sample of the first zram dump, the timed runs on the phone
over `adb`. The Σ zsmalloc cost is the same on both architectures, byte for byte for `lz4`, `lzo-rle`
and `zstd`.

Timing on arm64 needed two fixes in `bench/harness.cpp`. `steady_clock` steps by 52 ns on this phone,
so the harness reads the PMU cycle counter with `perf_event_open`, user mode only; `timer_step_ns()`
then says 5.0 ns. And `clock_gettime` is a system call on this kernel, so calibrating cycles against a
loop of `steady_clock` calls missed the 69% of the time spent in the kernel, and every latency came out
3.2 times too long. The calibration now runs over user code.

Cold p50 / p99 and warm p99 in ns, median of 5 processes, Δ cold p99 against `lz4` with the smallest
and largest of the 5:

| codec | Σ cost | little: cold p50 / p99 | warm p99 | Δ cold p99 | big: cold p50 / p99 | warm p99 | Δ cold p99 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `lz4` | 34.5% | 7187 / 11 240 | 10 466 | | 2990 / 5419 | 4183 | |
| `lzo-rle` | 32.4% | 7717 / 12 579 | 11 680 | 1338 [1308, 1371] | 3775 / 6514 | 5905 | 1095 [951, 1262] |
| `zstd` | 23.6% | 26 490 / 47 545 | 42 914 | 36 298 [36 209, 36 457] | 10 075 / 17 684 | 16 660 | 12 203 [12 029, 12 638] |
| `seqlz-fast-lit` | 24.2% | 11 400 / 20 995 | 19 314 | 9760 [9747, 9880] | 4766 / 9226 | 7840 | 3778 [3475, 3952] |

Compress p50 on the little core: `lz4` 18 817 ns, `lzo-rle` 17 774, `zstd` 76 233, `seqlz-fast-lit`
31 456; on the big core 9173, 8750, 25 990 and 12 816.

Cold p99 against `lz4`:

| codec | little core | big core | x86-64 |
| --- | --- | --- | --- |
| `lzo-rle` | 1.12 | 1.20 | 0.97 |
| `zstd` | 4.23 | 3.26 | 2.59 |
| `seqlz-fast-lit` | 1.87 | 1.70 | 1.22 |

The x86-64 column is the same sample and codecs on the Ryzen 9 7950X, but with boost on and the
`powersave` governor, so its cold numbers can be off by a few hundred ns: `lz4` 2320 ns, `lzo-rle` 2260,
`zstd` 6000, `seqlz-fast-lit` 2820. `seqlz-fast-lit` keeps its place between `lz4` and `zstd` on every
core, at 0.44 and 0.52 times `zstd`'s cold p99 on the phone. What costs it more on arm64 is not known
yet; `perf` on the phone would show it. These are quick bench numbers on the sample, not a full run, and
the phone's own kernel may be built with other flags than `defconfig`, e.g. with UBSAN.

The phone's own pages tell the same story. A `dd` of the Mi 9T's `/dev/block/zram0` 50 minutes after
boot, 82 188 pages, 81 709 measured: they compress much better than the desktop's, `lz4` needs 25.8%
instead of 34.5%. Same clocks and the same quick bench, latency on a sample of 20 000 of these pages:

| codec | Σ cost | little: cold p50 / p99 | Δ cold p99 | big: cold p50 / p99 | Δ cold p99 |
| --- | --- | --- | --- | --- | --- |
| `lz4` | 25.8% | 6000 / 11 259 | | 2567 / 5241 | |
| `lzo-rle` | 24.2% | 6485 / 12 315 | 1050 [1024, 1085] | 2988 / 6213 | 972 [880, 1018] |
| `zstd` | 16.8% | 21 098 / 45 674 | 34 444 [34 309, 34 464] | 8534 / 16 914 | 11 585 [11 246, 11 985] |
| `seqlz-fast-lit` | 17.4% | 8950 / 19 745 | 8487 [8397, 8516] | 3500 / 8445 | 3136 [3106, 3501] |

`seqlz-fast-lit` needs 28% less than `lzo-rle` here, with tables trained on desktop pages, and its cold
p99 is 1.75 times `lz4`'s on the little core and 1.61 times on the big core. A dump this soon after
boot holds what Android swaps out first; a dump after a day of normal use may look different.

## The Pixel 9a again with level 3's deltas: seqlz-3 8% below zstd 3 in 63% to 68% of its time

Status: measurement, 2026-10-23. Now: Numbers again on 1 Nov with `c8f8c3f` ([1st November](score.md#the-numbers-again-on-1st-november-seqlz-3-44-below-zstd-3-in-70-of-its-time-the-readmes-charts)).

*The Pixel 9a's numbers of 16th October were from before level 3 stored its literals as deltas. The
same setup again with the code of 23rd October: level 3 stores 874.9 bytes per page, 21.4%, against
`zstd` 3's 951.4, 8% less, in 63%, 68% and 63% of its time per page written on the X4, the A720 and the
A520. Levels 1 and 2 and the other codecs are where they were: `seqlz-1` as fast as `lz4` on the X4,
5.53 against 5.52 µs per page written, `seqlz-2` 14% and 25% above `lz4` on the X4 and the A720 and 1.7
times its time on the A520.*

Code: `main` at `2d99419`; the chart `docs/plots/pixel-cores.svg`, now a row per core with its write and
read side by side (`tools/plot-cores.py`), the one of 16th October `docs/plots/pixel-cores-2026-10-16.svg`.

**Setup.** As on 16th October
([the Pixel 9a](#a-current-phone-the-pixel-9a-seqlz-1-as-fast-as-lz4-on-the-big-cores-seqlz-1-and-seqlz-2-14-and-17-times-lz4s-time-on-the-little-one)):
an NDK r30 build of `seqlz-bench-interleaved`, `tools/phone-cores.sh` on cpu7 (X4), cpu4 (A720) and
cpu0 (A520), 3 rounds, the 19 775 pages of p3, sizes from the run without `ONCE=1`, times from the run
with it, each page timed once per pass. Clocks not fixed, no root: every run of the first ended at its
core's highest clock, 3105, 2600 and 1849 MHz; the battery was at 28.2 to 30.9 C. Means of the 3 rounds,
µs per page, and `write + 0.73 * cold read`:

| codec | bytes per page | X4 write / cold read / score | A720 write / cold read / score | A520 write / cold read / score |
| --- | ---: | ---: | ---: | ---: |
| `lz4` | 1364.0 | 4.42 / 1.51 / 5.52 | 4.95 / 1.80 / 6.26 | 12.09 / 3.88 / 14.92 |
| `lzo-rle` | 1312.7 | 4.11 / 1.72 / 5.37 | 4.52 / 2.10 / 6.05 | 11.27 / 4.73 / 14.72 |
| level 1 | 1071.1 | 4.43 / 1.51 / 5.53 | 5.30 / 2.02 / 6.77 | 17.94 / 5.09 / 21.66 |
| level 2 | 997.0 | 5.04 / 1.69 / 6.27 | 6.07 / 2.38 / 7.81 | 20.78 / 6.18 / 25.29 |
| `zstd` 3 | 951.4 | 13.09 / 5.01 / 16.75 | 14.86 / 5.85 / 19.13 | 52.77 / 16.97 / 65.16 |
| level 3 | 874.9 | 8.87 / 2.33 / 10.57 | 10.66 / 3.13 / 12.94 | 34.91 / 8.06 / 40.79 |

Not measured: zram in the Pixel's kernel, its own pages, the cycles, which its kernel does not count.

## A current phone, the Pixel 9a: seqlz-1 as fast as lz4 on the big cores, seqlz-1 and seqlz-2 1.4 and 1.7 times lz4's time on the little one

Status: measurement, 2026-10-16. Now: measured again with level 3's deltas 23 Oct, level 3 8% below `zstd` 3 in 63% to 68% of its time ([the Pixel 9a again](#the-pixel-9a-again-with-level-3s-deltas-seqlz-3-8-below-zstd-3-in-63-to-68-of-its-time)).

*The phones measured so far were a Mi 9T of 2019. The Pixel 9a, Tensor G4, has a Cortex-X4, three
A720 and four A520, and can only be measured in userspace, without root. On the same pages as the Mi 9T's
numbers, time per page written, write + 0.73 × cold read: `seqlz-1` 4.82 µs on the X4 against 5.06 for
`lz4`, `seqlz-2` 5.54; on the A720 5.62, 5.24 and 6.56; on the A520 21.55, 14.99 and 25.23. `seqlz-3`
stores what `zstd` 3 stores in 49%, 50% and 54% of its time. The hull is the same on all three cores,
`lzo-rle`, `seqlz-1`, `seqlz-2`, `seqlz-3`, `zstd` 3; `seqlz-2` has the lowest score from 24 to 104 bytes
per µs on the X4, 17 to 79 on the A720, 4.9 to 20 on the A520.* Code: `tools/phone-cores.sh`,
`tools/plot-cores.py`, `docs/plots/pixel-cores-2026-10-16.svg`; the harness's clock without the cycle counter in
`bench/harness.cpp`.

**The setup.** `tools/phone-cores.sh` pushes an NDK r30 build of `seqlz-bench-interleaved` and the
20 000-page sample of p3 (19 775 pages after the same-filled ones) to `/data/local/tmp`, runs each codec
alone in its own process pinned to one core, 3 rounds with the order rotated, on cpu7 (X4), cpu4 (A720)
and cpu0 (A520), and deletes the pages again. The pages are the Mi 9T's, not the Pixel's own: without
root its zram cannot be read. The clocks cannot be fixed either; every run ended at the core's highest
clock, 3105, 2600 and 1849 MHz (the A520's table says 1950), the rounds of one codec differ by at most
2%, the battery was at 27 to 28 C. The kernel opens the cycle counter, `perf_event_open` with
`security.perf_harden` 0, but never runs it: the count stays 0. The harness then times with
`steady_clock`, `cntvct_el0` at 24.576 MHz, a step of 39 to 40 ns, which the median of 5 runs per page
and the mean over 19 775 pages average out.

Means of the 3 rounds, µs per page, bytes per page in the zsmalloc model:

| codec | bytes per page | X4 write / cold read | A720 write / cold read | A520 write / cold read |
| --- | ---: | --- | --- | --- |
| `lz4` | 1364.0 | 3.50 / 2.14 | 4.10 / 1.56 | 12.16 / 3.88 |
| `lzo-rle` | 1312.7 | 3.05 / 2.03 | 3.79 / 1.57 | 11.29 / 4.38 |
| `zstd` 3 | 951.4 | 10.75 / 5.90 | 14.40 / 5.57 | 50.94 / 17.15 |
| `seqlz-1` | 1071.1 | 3.33 / 2.04 | 4.45 / 1.61 | 18.01 / 4.85 |
| `seqlz-2` | 997.0 | 3.88 / 2.27 | 5.16 / 1.91 | 20.81 / 6.04 |
| `seqlz-3` | 952.0 | 5.68 / 2.32 | 7.69 / 2.12 | 29.52 / 6.64 |

* **The big cores have no gap to close for `seqlz-1`.** On the X4 it writes in 3.33 µs where `lz4` takes
  3.50, and reads cold in 2.04 against 2.14. `seqlz-2` costs 0.48 µs per page written more than `lz4`
  for 367 bytes less, 761 bytes per µs.
* **The A520 is the weak spot**, as the Mi 9T's A55 was: `seqlz-1` writes 1.48 times `lz4`'s time,
  `seqlz-2` 1.71 times. From `lz4` to `seqlz-2` there it is 36 bytes per µs.
* **Cold reads on the X4 are slower than on the A720**, 2.14 against 1.56 µs for `lz4`, for every codec.
  Not looked into; the cache flush before a cold read or the X4's path to memory are guesses.
* **What it means for the phone.** Its zram held 3.28 GiB of pages: at the sizes above 1.09 GiB with
  `lz4`, 0.80 GiB with `seqlz-2`, 0.29 GiB less. It swapped out 174 pages per second on average over 7.1
  days; with all of them on the A520, `seqlz-2` would cost 174 × 10.2 µs, 1.8 ms of a little core per
  second, against `lz4`. A swap-in of 3000 pages, about what an app launch took on the Mi 9T, waits 6.5
  ms more on the A520 and 0.4 ms more on the X4. Estimates from the pages of another phone.

**Pages seen once.** The harness compresses and decodes each page 5 times, with 15 other pages in
between, which may train the branch predictor on the page ("The decoder in a fault, found"). With
`ONCE=1`, `tools/phone-cores.sh` times each page once per pass over all 19 775 pages (`--decode-loop 3`,
the median of 3 passes, after 2 s of a busy loop on the core so that its clock is up), same-filled pages
taken out of the corpus first, 3 rounds, the battery at 31 to 34 C. Means in µs, against the harness
above:

| codec | X4 write once (harness) | X4 cold read once (harness) | A720 write once | A720 cold read once | A520 write once | A520 cold read once |
| --- | --- | --- | --- | --- | --- | --- |
| `lz4` | 4.47 (3.50) | 1.50 (2.14) | 4.95 (4.10) | 1.79 (1.56) | 12.20 (12.16) | 3.70 (3.88) |
| `lzo-rle` | 4.12 (3.05) | 1.72 (2.03) | 4.55 (3.79) | 2.10 (1.57) | 11.33 (11.29) | 4.58 (4.38) |
| `zstd` 3 | 13.10 (10.75) | 5.09 (5.90) | 14.84 (14.40) | 5.87 (5.57) | 52.26 (50.94) | 16.07 (17.15) |
| `seqlz-1` | 4.38 (3.33) | 1.52 (2.04) | 5.05 (4.45) | 2.00 (1.61) | 17.88 (18.01) | 4.71 (4.85) |
| `seqlz-2` | 4.99 (3.88) | 1.71 (2.27) | 5.78 (5.16) | 2.23 (1.91) | 20.69 (20.81) | 5.86 (6.04) |
| `seqlz-3` | 7.10 (5.68) | 1.88 (2.32) | 8.45 (7.69) | 2.53 (2.12) | 29.39 (29.52) | 6.12 (6.64) |

* **Writes of a page seen once take 1.0 to 1.4 µs more on the X4 (`zstd` 3 2.4), 0.4 to 0.9 µs on the
  A720, and no more on the in-order A520.** The harness's writes are too fast on the big cores, but for
  every codec about alike: `seqlz-2` against `lz4` is +1.11 against +0.97 µs on the X4.
* **The reads hardly move against each other.** On the A720 a page seen once reads 0.22 µs slower for
  `lz4` and 0.32 for `seqlz-2`, 0.1 µs more for seqlz, where the x86-64 VM found 0.28. On the A520
  nothing moves beyond the rounds' spread.
* **The X4's cold reads in the harness are too slow**, for every codec: seen once they are 0.3 to 0.8 µs
  faster, below the A720's, so the harness's cold read on the X4 has a cost of its own, not found which.
* Time per page written, write + 0.73 × cold read, seen once: `lz4` 5.56 / 6.25 / 14.90 µs on X4 / A720
  / A520, `seqlz-1` 5.49 / 6.51 / 21.31, `seqlz-2` 6.25 / 7.41 / 24.97, `seqlz-3` 8.47 / 10.30 / 33.85,
  `zstd` 3 16.82 / 19.13 / 63.99: the same order, `seqlz-2` 12%, 19% and 68% above `lz4` instead of 10%,
  25% and 68%.
* `--cold`, 2 MiB of other data read before each decode, spread by up to 63% between rounds on the X4
  and the A520, too much to use.
* The README's chart of 16th October, `docs/plots/pixel-cores-2026-10-16.svg`, shows these numbers, pages seen once, with the sizes
  of the harness (`tools/plot-cores.py --sizes`).

Not measured: zram in the Pixel's kernel, its own pages, which core kswapd and the swap-ins run on.

```sh
ONCE=1 tools/phone-cores.sh build-android ~/seqlz-corpus/phone-dump/p3-sample20000-nosame "7 4 0" >once.log
cmake -S . -B build-android -G Ninja -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-30 -DANDROID_STL=c++_static -DSEQLZ_KERNEL_TREE=<linux tree>
cmake --build build-android --target seqlz-bench-interleaved
tools/phone-cores.sh build-android ~/seqlz-corpus/phone-dump/p3-sample20000 "7 4 0" >cores.log
tools/plot-cores.py --title "Pixel 9a (Tensor G4)" --pages "19 775 pages of a Mi 9T zram session" \
    --cpu "7=Cortex-X4, cpu7" --cpu "4=Cortex-A720, cpu4" --cpu "0=Cortex-A520, cpu0" --sizes cores.log \
    --out docs/plots/pixel-cores.svg once.log
```

## Write time on the Mi 9T by part, and where zram runs there: level 1's gap to `lz4` is the encoder's arithmetic, 96% of the writes on the A76

Status: measurement, 2026-10-19. Now: current. Four changes to the encoder's arithmetic on 31 Oct, [fewer instructions in encode_seq()](matcher.md#fewer-instructions-per-sequence-in-encode_seq-class-0s-offset-shifted-by-15-07-to-13-fewer-instructions-at-level-1-kept-the-literal-copy-the-escape-and-a-class-table-not-kept): up to 16 instructions less per sequence, the A76 no faster.

*Where do the levels lose write time against `lz4` on the Mi 9T, and on which cores does zram run?
Harness, p3, µs per page written, A55 / A76: `lz4` 16.9 / 7.63, `seqlz-1` 23.4 / 8.21, `seqlz-2` 27.2 /
8.48, `seqlz-3` 38.6 / 13.72. At level 1 the matcher alone takes `lz4`'s whole compress (A55 18.1
against 17.2, A76 6.8 against 7.5); the rest is the encoder, about 65 to 74 instructions per sequence:
5.8 µs on the A55 at IPC 1.2, 1.3 µs on the A76 at IPC 4. A second pass over `seqlz_find()`'s
sequences, a byte format and fewer offset classes do not make it cheaper. Level 2 adds
`code_literals()`, 3.6 µs on the A55 and 1.1 on the A76; level 3 its lazy step (4.1 / 1.6 µs for 15.5
bytes per page) and its own table (about 5.3 / 2.4 µs for 25.5 bytes). zram's records on the Mi 9T put
96% of the writes on the A76 cores, almost all of them from `kswapd`, and 65% to 69% of the reads.
Weighted with that mix, write + 0.73 × cold read is 11% above `lz4`'s for `seqlz-1`, 21% for
`seqlz-2`, 76% for `seqlz-3` and 234% for `zstd` 3, at 21%, 27%, 30% and 30% less memory.* Code: not
committed; `cmp.c`, `enc2.c`, `enc2s.c`, `lvl.c`, `litx.c` in
`~/seqlz-corpus/research/2026-10-17-tools/night/`; log
`~/seqlz-corpus/research/2026-10-19-page-codec.md` (R17 to R27).

Setup: `seqlz-bench-interleaved` of `d1f68b3`, NDK r30, Mi 9T, A55 cpu2 at 1.8 GHz and A76 cpu7 at
2.2 GHz, clocks fixed, p3, 19 775 pages, mean µs per page. The parts: `seqlz` and `lz4` with the kernel's
compile flags, one pass over the pages, ns per page; `simpleperf` for cycles and instructions.

| codec | A55 write | A55 cold read | A55 w + 0.73 r | A76 write | A76 cold read | A76 w + 0.73 r | zsmalloc bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 16.9 | 6.22 | 21.5 | 7.63 | 2.70 | 9.60 | 1364 |
| `seqlz-1` | 23.4 | 8.05 | 29.3 | 8.21 | 2.65 | 10.15 | 1071 |
| `seqlz-2` | 27.2 | 9.58 | 34.2 | 8.48 | 3.17 | 10.80 | 997 |
| `seqlz-3` | 38.6 | 10.31 | 46.2 | 13.72 | 3.80 | 16.50 | 952 |
| `zstd` 3 | 72.6 | 24.04 | 90.2 | 23.78 | 9.39 | 30.63 | 951 |

**The parts of a write**, ns per page, A55 / A76: `lz4` 17 164 / 7505; `seqlz_find()` of level 1 alone,
sequences into arrays, 18 063 / 6788; the lazy `seqlz_find()` of level 3 22 205 / 8417; `seqlz-1`
23 889 / 8116; `seqlz-2` 27 455 / 9273; `seqlz-3` 38 268 / 13 373. With the source page prefetched
first both get slower, `lz4` 19 850 and `seqlz-1` 27 152 on the A55.

- Level 1's encoder on the A55: compress minus find = 10 300 cycles, 12 300 instructions and 2400
  backend stall cycles per page more, about 74 instructions per sequence at IPC 1.2: instructions,
  not stalls, unlike the decoder. Spread over the literal copy (about 1460 cycles per page), the token
  code (1000), putting token and offset bits (880), the flush (970), the offset class (530), the token
  index (440). Writing a sequence of this format needs about 25 to 30 instructions.
- A second-pass encoder (`enc2.c`: from `seqlz_find()`'s arrays, literals first, the bitstream
  forward, no room checks) writes the same bytes on all 19 775 pages and takes 24 509 / 9328 with the
  find, as much as the fused `seqlz-1`. Its common path is also about 65 instructions per sequence:
  the cost is the format's arithmetic per sequence, not the fused loop.
- On the A76 the encoder adds 1.22 G instructions for 0.29 G cycles; compress IPC `seqlz-1` 1.91,
  `seqlz_find()` 1.52, `lz4` 1.50. The hottest line is `token_code()`'s table load and escape test,
  about 1000 cycles per page. 5.67% of `seqlz-1`'s sequences on p3 are escaped tokens; mispredictions
  explain 150 to 300 cycles per page, the rest is the load in the chain match length, token, code,
  accumulator.
- Level 2: `code_literals()` 6370 cycles per page on the A55 (8.3 per literal), 2352 on the A76.
  Level 3: 15 530 on the A55 (20 per literal), 7680 on the A76; of the extra the histogram in
  `lit_cost()` 4970 against 1485 cycles on the A55, `own_code()` and `own_sizes()` 2000 to 3000.
- Sizes, ten samples, mean bytes per page: level 1 1048.9, level 2 963.5, level 3 923.0; level 1's
  matcher with level 3's encoder 938.0 (own table alone -25.5), level 3's matcher with level 2's
  encoder 948.0 (lazy step alone -15.5); the two add up. Per µs on the A55: lazy step 3.8 bytes, own
  table about 4.8; `lz4` to `seqlz-1` 44, `seqlz-1` to `seqlz-2` 21.

**Where zram runs.** zramlog records of 17 Oct, Mi 9T, scripted sessions with a 1.5 GiB hog, cpu 0 to
5 A55, 6 and 7 A76. `hog1536`: 31 073 writes, 95.6% on the A76 (`kswapd` 26 518 on the A76, 1273 on
the A55; others 3181 / 101), 5461 reads, 65.2% on the A76. `peek`: writes 96.0% A76, reads 69.0%.
Weighted with this mix, harness cold reads, write / read / w + 0.73 r in µs: `lz4` 8.00 / 3.86 / 10.82,
`seqlz-1` 8.82 / 4.43 / 12.05, `seqlz-2` 9.23 / 5.29 / 13.09, `seqlz-3` 14.72 / 5.95 / 19.06, `zstd` 3
25.74 / 14.22 / 36.12. Of `seqlz-1`'s 1.23 µs more: A76 writes 0.54, A55 writes 0.26, A55 reads 0.44,
A76 reads 0. On this phone the A55's write times hardly count; it does a third of the reads. One phone,
scripted sessions, the ring buffer holds the last records only.

**Killed the same night, each below a quarter of its gap:**

- Offset classes 0, 2 and 3 only, without 1, 4 and 5 (`enc2s.c`): 0.26 µs less per page on the A55
  (24 190 against 24 452 ns) for about 5.6 bytes per page, about 21 bytes per µs on the encode, 16 with
  their decode cost. Without them a page would land about 9 bytes below the line from `lz4` to
  `seqlz-1` and above the slopes at levels 2 and 3; one format serves all levels.
- Literals in gaps of up to 4 bytes coded as XOR against the byte at the last offset (LZMA's matched
  literal), ideal order 0 per page: 7.5 / 7.4 / 0.7 bytes per page on p3 / 10-04 / 24th September
  beyond coding short and long runs apart (`litx.c`); the decoder would need each output byte before the
  next literal.
- A 32-bit hash in the matcher: about 1 cycle per probe, 0.5 µs per page on the A55; the 4-byte hash
  cost 18 to 35 bytes per page on 5 Oct.
- Sampling the literal table choice of level 2: at most 0.7 µs of the 10.3 µs from `lz4` to `seqlz-2`.
- Each stage of the matcher's chain one position ahead: tried on 3 and 4 Oct ([The matcher on an
  in-order core](matcher.md#the-matcher-on-an-in-order-core-34-fewer-compress-cycles-on-the-a55-same-output-kept)),
  clang folds every C variant back into one chain.

Candidates, not built: 4 sub-histograms in `lit_cost()` (`zstd`'s `HIST_count_parallel()`, estimate A76
-0.25 µs); level 3 without `lit_cost()` once the own table is taken (estimate A55 -1 µs, A76 -0.4).

Not measured: the Pixel 9a's core mix (`/proc/<kswapd>/stat` field 39 without root); the kernel VM;
zram in the phone's kernel for the parts.

## seqlz-fast on the phone: time goes per sequence, and code layout moves reads by 130 ns

Status: partly kept, 2026-10-03. Now: Its C5 budget argument is stale: C5 is priced, no limit since #203 ("Work memory per CPU in the score"). 64-byte alignment used again in "Stream sizes in as many bits".

*What makes `seqlz-fast`'s pages slow on the Mi 9T's little core, one change kept, and a trap in the A/B
runs.* Per page of the phone sample, the time in the harness fitted by least squares on what the matcher
makes of the page explains 96% of the read time and 99.6% of the compress time:

| per | cold read | compress |
| --- | --- | --- |
| sequence | 17.8 ns, 32 cycles | 67.8 ns, 122 cycles |
| literal byte | 1.1 ns | 11.7 ns, 21 cycles, one position without a match |
| length value of `ll` | 43.7 ns | 49.7 ns |

The slowest 1% of the reads are pages with 490 sequences instead of 165, many of them at the last
offset, and there `seqlz-fast` takes 1.11 times `lz4`'s time, less than its 1.18 on all pages: they
are slow for `lz4` too. The slowest 1% of the writes are pages with 2055 literals instead of 418, the
positions without a match, and there it takes 1.43 times `lz4`'s time. 74% of the matches are at most
12 bytes long, on the phone's pages as on the desktop's.

* **`count()` with one ctz, kept.** Its first 16 bytes computed the ctz of both words and combined
  them; now it takes the first word that differs and one ctz, still without a branch. Same output,
  every page's length checked on both dumps. Compress p50 against `lz4` on the big core 1107 instead
  of 1208 ns, p99 2396 instead of 2664; on the little core no difference in the harness, 1.6% fewer
  cycles in the compress loop; x86-64 3% fewer.
* **A minimum length for the table's matches, again, not kept.** Measured offline before, now with the
  sequences: at least 5 bytes leaves 161.0 instead of 161.3 sequences per page, the table's hash of 5
  bytes rarely finds shorter ones; 6 bytes 155.8 sequences for 761.0 instead of 749.8 bytes per page.

* **The other 8 KiB of the per CPU budget, not kept.** C5 allows `lz4`'s 16 416 bytes per CPU, and
  `seqlz-fast` uses 8192 for its table. Spent on the matcher, it could have bought memory to trade for
  a faster parse, e.g. `lz4`'s growing step. It buys almost nothing: bytes per page on the phone's /
  the desktop's dump, and sequences per page of the phone sample:

  | matcher | phone | desktop | sequences |
  | --- | --- | --- | --- |
  | today, 4096 entries | 749.8 | 1084.3 | 161.3 |
  | 8192 entries | 749.3 | 1082.6 | 161.4 |
  | 4096 entries of 2 positions | 749.0 | 1081.6 | 161.5 |
  | today with the step | 752.4 | 1088.9 | 160.6 |
  | 8192 entries with the step | 751.9 | 1087.1 | 160.7 |
  | 2 positions with the step | 751.6 | 1086.1 | 160.8 |

  A page has 4096 positions, and a table of 4096 entries already keeps nearly every candidate that
  helps. With the step the larger tables are still worse than today, so they were not timed.

* **Two streams for the sequences, not kept.** Built on the branch `seqlz-two-streams`, behind
  `SEQLZ_TWO_STREAMS`: even sequences in stream A, odd ones in stream B, behind the literals as `u16`
  bytes of A, A, B, so that the in-order A55 decodes two token chains side by side; the same for raw and
  coded literals. 2.4 bytes more per page. With both builds aligned, phone pages, median of 5 runs, cold
  reads in µs, one stream / two streams:

  | codec, core | p50 | p99 |
  | --- | --- | --- |
  | `seqlz-fast`, little | 7.31 / 7.91 | 12.44 / 13.95 |
  | `seqlz-fast`, big | 2.73 / 3.01 | 5.40 / 5.87 |
  | `seqlz-fast-lit`, little | 7.96 / 8.71 | 18.82 / 19.81 |
  | `seqlz-fast-lit`, big | 2.97 / 3.22 | 7.90 / 8.06 |

  Writes got slower too, `seqlz-fast` on the little core 0.4 µs at p50, and on x86-64 decoding took 6 to
  9% more cycles per page. Since #62 the decoder looks up the next token before the copies, so the token
  chain no longer limits it, and the second stream only adds a bit reader and the switch between them.

**Code layout.** The first A/B of the `count()` change made reads 130 ns slower on the little core,
though `seqlz_decode()` was the same code: with the kernel's `-falign-functions=4` on arm64 it had moved
by 12 bytes. Two runs of the same build differ by 10 to 20 ns. With every function on 64 bytes in both
builds, the reads are the same and only the compression differs. `-DSEQLZ_ALIGN_FUNCTIONS=ON` builds
the codecs that way, for A/B runs. #62, the next token before the copies, was measured with the kernel's
alignment, so it was measured again with 64 bytes: on the little core cold p50 against `lz4` 2062
[2050, 2103] instead of 2213 [2204, 2233] ns, p99 7317 instead of 7516, on the big core 425 instead of
553 and 3317 instead of 3456. It holds.

## A second phone dump, after 12 hours of use: seqlz-fast reads faster than lzo-rle at p99

Status: measurement, 2026-10-04. Now: This is the "second phone dump" of later sections; sizes stale after the tables of 7 October and later retrains ("The numbers again on 14th October").

*The Mi 9T's zram after 12 hours with many apps opened and used, 267 269 pages, 264 181 of them measured;
the first dump was taken an hour after boot.* These pages compress worse, `lz4` needs 30.5% of them
instead of 25.8%, and coding the literals pays more:

| codec | first dump, bytes per page | this dump | against `lzo-rle` |
| --- | --- | --- | --- |
| `lz4` | 1055.3 | 1247.5 | +4.3% |
| `lzo-rle` | 992.1 | 1195.6 | |
| `seqlz-fast` | 749.8 | 951.5 | -20.4% |
| `seqlz-fast-lit` | 714.0 | 896.1 | -25.1% |
| `zstd` | 688.9 | 857.8 | -28.3% |

Quick bench on 20 000 of these pages, clock fixed, cold reads p50 / p99 and the time per page written,
`write + 0.34 * cold read`, from `seqlz-score`, in µs:

| codec | little: read | little: per page written | big: read | big: per page written |
| --- | --- | --- | --- | --- |
| `lz4` | 6.47 / 11.76 | 18.08 | 2.68 / 5.19 | 8.16 |
| `lzo-rle` | 6.95 / 13.78 | 17.55 | 3.27 / 6.86 | 7.84 |
| `seqlz-fast` | 7.86 / 12.62 | 24.92 | 2.95 / 5.64 | 9.22 |
| `seqlz-fast-lit` | 8.51 / 20.25 | 29.12 | 2.90 / 8.78 | 9.42 |
| `zstd` | 24.10 / 47.37 | 78.65 | 9.68 / 16.79 | 25.38 |

`seqlz-fast` reads the slowest pages faster than `lzo-rle`, zram's default and what the phone runs, on
both cores, for 20% less memory, and at 1.07 times `lz4`'s cold p99 on the little core. Writing is what
is left: 1.38 times `lz4`'s time per page written on the little core, 1.13 on the big one. `-lit` saves
55 bytes per page more, but costs 4.2 µs per page written and 1.6 times the cold p99 on the little core,
so on a phone `seqlz-fast` is the better trade.

## In the phone's own kernel: cold reads on the little core cost seqlz-fast 9 µs more than lz4

Status: measurement, 2026-10-04. Now: Revisited in "Six choices made on the PC" (items 1 token table, 4 prefetching, 7 the module lacked the compressed-data prefetch) and "The A55 again".

*zram on the Mi 9T's Linux 4.14, not the harness.* zram on 4.14 takes any registered crypto compressor,
so `seqlz-fast` and `seqlz-fast-lit` became a module, `lz4` too, which this kernel does not have. Xiaomi
did not publish the source of this kernel; the modules are built against `phoenix-r-oss` of
`MiCode/Xiaomi_Kernel_OpenSource`, the Redmi K30's kernel, also 4.14.180 for the same SoC family, with
the phone's `/proc/config.gz`, NDK r21e's clang 9 and the version string of the phone's kernel. Its
symbol CRCs match the phone's only for 356 of 970 symbols, the drivers only in the phone's kernel change
structs that many CRCs depend on; `struct module` has the same size and offsets. So the modules' version
table got the phone's CRC where one of the phone's own modules uses the symbol, and lost the entry for
the other kernel symbols. They loaded without a problem.

A tool like `tools/zram-vm/init.c` wrote 19 752 pages of the second phone dump to four new zram devices,
one per algorithm, and read them back with `O_DIRECT`, the devices taking turns per page; warm after a
read of another page, cold after reading 2 MiB of other data. Median of 3 runs per page, clock fixed,
µs:

| | `lzo` | `lz4` | `seqlz-fast` | `seqlz-fast-lit` |
| --- | --- | --- | --- | --- |
| zram's `mem_used` | 24.1 MB | 25.8 MB | 19.6 MB | 18.5 MB |
| little, write p50 / p99 | 28.0 / 50.3 | 24.7 / 54.1 | 29.8 / 59.4 | 32.4 / 79.3 |
| little, read warm p50 / p99 | 11.7 / 18.0 | 10.2 / 17.1 | 12.6 / 21.5 | 13.1 / 30.4 |
| little, read cold p50 / p99 | 45.6 / 62.3 | 45.2 / 63.6 | 54.3 / 75.0 | 56.4 / 81.8 |
| big, write p50 / p99 | 10.3 / 19.9 | 9.6 / 18.6 | 11.0 / 20.8 | 10.6 / 22.5 |
| big, read warm p50 / p99 | 5.1 / 10.6 | 3.9 / 6.3 | 4.3 / 6.8 | 4.1 / 8.8 |
| big, read cold p50 / p99 | 7.6 / 13.0 | 6.7 / 9.2 | 7.9 / 10.8 | 8.0 / 14.0 |

`seqlz-fast` needs 19% less memory than `lzo`, the phone's algorithm, and 24% less than `lz4`. On the
big core it is within 1.1 to 1.2 times `lz4` everywhere and reads cold faster than `lzo` at p99. On the
little core the cold read is the outlier: 9.2 µs more than `lz4` at p50, 11.4 at p99, while warm it is
2.4 and 4.3 µs; the harness, whose tables stay in the cache, never saw this. The decoder's tables are 12
KiB, the token table alone 8 KiB since #60, prefetched as 192 lines before each page, and the little core
has few misses in flight.

**Smaller tables and fewer prefetches, in the kernel, not kept.** Each variant its own module and name,
the devices taking turns per page in one run, cold reads on the little core, p50 in µs:

| decoder | run 1 | run 2 | warm p50, run 2 |
| --- | --- | --- | --- |
| `lz4` | 45.9 | 45.6 | 10.6 |
| `main` | 56.7 | 55.7 | 14.0 |
| without the prefetch of the length tables | 59.7 | | |
| without any prefetch | 73.0 | | |
| `main` with token entries of 2 bytes, 4 KiB | | 56.1 | 14.7 |
| before #60, 4 KiB | 53.1 | 55.2 | 15.0 |

The prefetch is needed on the little core, also the one of the length tables, though they are rarely
read; on the big core no prefetch was 0.5 µs faster. The 4 KiB table looked 3.6 µs faster in the first
run and was not in the second: the same decoder moved by up to 2 µs between runs, so a difference of 1
or 2 µs needs several runs. The gap to `lz4` stays at about 10 µs, and it fits what a cold read has to
fetch from DRAM, the 12 KiB of tables and the decoder's code, where `lz4` has no tables. Fewer table
bytes would need shorter token codes, which changes the format. How cold a read really is depends on
bursts: after the first swap-in of a burst the tables are in L2 again.

**How cold is cold: the read time by the data read in between.** The same tool, the reads after
reading 0, 64 KiB, 256 KiB, 1 MiB or 2 MiB of other data, the little core, p50 in µs:

| other data | `lzo` | `lz4` | `seqlz-fast` | `seqlz-fast` - `lz4` |
| --- | --- | --- | --- | --- |
| 0 | 11.7 | 10.4 | 13.5 | 3.1 |
| 64 KiB | 12.6 | 11.3 | 14.9 | 3.6 |
| 256 KiB | 13.9 | 12.7 | 16.3 | 3.6 |
| 1 MiB | 22.9 | 20.5 | 27.3 | 6.8 |
| 2 MiB | 45.7 | 45.6 | 56.8 | 11.1 |

Up to 256 KiB of other work between two swap-ins the gap stays at 3.1 to 3.6 µs; it grows when the
other data pushes the tables out of the 1 MiB L3. Already the warm gap is larger than in the harness,
where `seqlz-fast` decodes these pages 2.0 µs slower than `lz4` at p50 on the same core.

Two causes for the kernel's extra, measured, neither is it:

* **Tables from `kzalloc` instead of `vzalloc`**, in the linear map instead of 4 KiB pages of their
  own: cold p50 54.8 instead of 56.6 µs, warm 13.3 instead of 13.4. The TLB misses of the tables cost
  about 2 µs at most of the 11.
* **`seqlz.o` built with clang 21 instead of the kernel's clang 9**, the rest of the module the same:
  warm reads 0.1 to 0.2 µs faster, writes 0.3 to 0.4 µs, cold reads the same.


## Swap-in of 16 and 64 KiB in one fault: 1.3 to 2.0 times as fast per page as 4 KiB for every codec if all pages are used, the next page's prefetch not worth it

Status: measurement, 2026-12-24. Now: current; its open point, the page's own prefetch, is [in the backend](#the-pages-own-prefetch-in-zrams-backend-swap-ins-11-to-21-faster-in-the-vm-and-5-to-8-on-the-mi-9t-kept).

*What helps every codec, outside the codec? Two ideas: several pages per page fault, which Linux does
since 6.12 with large folios on zram (242d12c98174, off by default), and a prefetch of the next page's
compressed data while this one is decompressed. In the kernel VM a page costs `seqlz-2` 4.12 µs in
faults of 4 KiB, 2.75 of 16 KiB and 2.32 of 64 KiB. The next page's prefetch changes the cold time by
-1.1 to +1.4%, and costs 1 to 5% where the data are still in a cache. On the Mi 9T it makes the A76 2 to 3%
slower with `lz4` and the A55 6% faster with `seqlz-2`, but a prefetch of the page itself gives the A55 the
same or more. Not kept.* Code: `MODE=folio tools/zram-vm/run.sh`, `folio_main()` in `tools/zram-vm/init.c`,
`zram_prefetch` bits 4, 16 and 32 in `tools/zram-vm/zram-prefetch-sg.patch`, `tools/zram-vm/folio.py`;
`tools/zram-phone/prefetch/`.

**Kernel VM**, moonnova 4405c18c95d2, gcc 16.2.1, CPU 2 at 4.5 GHz, boost off, 20 000 pages of
`zram0-2026-09-24` in 4 boots and of p3 in 2 boots. Regions of 64 KiB swapped out with `MADV_PAGEOUT` and
touched in order, in folios of 4, 16 or 64 KiB; 17 configurations in random order, 3 runs, every page
compared, large swap-ins counted. "Cold": all RAM flushed from the caches between the swap-out and the
swap-in. µs per 4 KiB page, all 16 pages of a region used, 4 / 16 / 64 KiB per fault:

| codec | swap-in, zram0-2026-09-24 | swap-in, p3 | swap-out, zram0-2026-09-24 | pages used from which one fault pays, 16 / 64 KiB |
| --- | --- | --- | --- | --- |
| `lz4` | 3.36 / 2.14 / 1.75 | 3.24 / 2.00 / 1.60 | 6.19 / 5.40 / 5.10 | 2.5 of 4 / 8.3 of 16 |
| `lzo-rle` | 3.96 / 2.72 / 2.32 | 3.59 / 2.37 / 1.96 | 6.10 / 5.26 / 4.96 | 2.8 / 9.4 |
| `seqlz-1` | 3.78 / 2.46 / 2.05 | 3.51 / 2.20 / 1.78 | 6.25 / 5.42 / 5.11 | 2.6 / 8.7 |
| `seqlz-2` | 4.12 / 2.75 / 2.32 | 3.75 / 2.42 / 1.98 | 6.78 / 5.90 / 5.57 | 2.7 / 9.0 |
| `seqlz-3` | 4.27 / 2.89 / 2.47 | 4.11 / 2.75 / 2.31 | 7.89 / 6.98 / 6.64 | 2.7 / 9.3 |
| `zstd` 3 | 6.79 / 5.36 / 4.86 | 6.37 / 4.95 / 4.48 | 15.28 / 14.32 / 14.03 | 3.2 / 11.5 |

The saving is the kernel's part of a fault, 1.2 to 1.4 µs per page at 16 KiB and 1.6 to 1.9 at 64 KiB, about
the same for each codec. The last column is the time of the whole fault over a 4 KiB fault, on
`zram0-2026-09-24`: a slow codec needs more of the pages to be used. An app that needs one page of the 16
waits 37 µs with `seqlz-2` instead of 4.4, 78 with `zstd`. What apps use: the next entry.

The prefetches on `zram0-2026-09-24`, change of the cold time in %, `lz4` / `seqlz-2` / `zstd` 3. The control
(no prefetch a second time) is within 0.5; on p3, with 2 boots, one of its cells is at 1.2:

| prefetch | 4 KiB | 16 KiB | 64 KiB |
| --- | --- | --- | --- |
| this page, whole object | -0.2 / -1.2 / -1.4 | -1.1 / -1.8 / -1.8 | -1.9 / -2.6 / -1.5 |
| next page of the bio | | +1.4 / +0.1 / -0.3 | +1.0 / -0.1 / +0.3 |
| both | | +1.4 / -0.3 / -0.7 | +1.5 / +0.5 / +0.3 |

With 2 MiB of other data read before each region, which puts the kernel's own code and data out of the L2
cache, every time is 0.1 to 0.2 µs per page higher, and what a prefetch changes is the same within 0.8 points.

Right after the swap-out, with the data still in a cache, the next page's prefetch is a loss for each of
them: +3.2 / +2.7 / +1.3 at 16 KiB, +5.0 / +3.9 / +2.1 at 64.

**Mi 9T.** Its 4.14 has zram built in and swaps in one page per fault, so `tools/zram-phone/prefetch/`
builds a copy of its zram and zsmalloc as a module and reads the device with `O_DIRECT`, 4, 16 or 64 KiB per
bio: zram's part, without the fault. 6000 pages of p3, A76 at 2208 MHz, A55 at 1804.8, 5 passes in random
order, 2 rounds. "Cold": 4 MiB of other data read before each region. µs per page without a prefetch, then
the change in %, the mean of the rounds, the control within 0.3, 0.4 for one cell:

| core, bio | prefetch | `lz4` | `seqlz-2` | `seqlz-3` | `zstd` 3 |
| --- | --- | --- | --- | --- | --- |
| A76, 4 KiB | none | 3.89 | 4.69 | 5.43 | 16.42 |
| | this page | +3.4 | +1.2 | +0.8 | +0.6 |
| | next index | +3.2 | +1.2 | +0.7 | +0.8 |
| A76, 64 KiB | none | 3.34 | 4.07 | 4.79 | 15.61 |
| | this page | +3.9 | +0.9 | +0.6 | +0.3 |
| | next page | +2.2 | -0.7 | -0.5 | -0.2 |
| A55, 4 KiB | none | 11.96 | 17.39 | 21.50 | 49.17 |
| | this page | -0.8 | -5.1 | -5.3 | -7.2 |
| | next index | +0.4 | -4.1 | -4.2 | -6.4 |
| A55, 64 KiB | none | 9.63 | 14.37 | 18.16 | 45.53 |
| | this page | -2.0 | -6.8 | -6.4 | -7.9 |
| | next page | -1.5 | -6.0 | -5.8 | -7.4 |

Warm, the next page's prefetch costs 1 to 4% on both cores with `lz4` and `seqlz`, and nothing or 1% with
`zstd`. The rule before the run was at least 3% on both cores with `lz4` and `seqlz-2` and at most 1% lost
warm. It fails all of it but the A55 with `seqlz-2`. `lz4` reads its input front to back, which the hardware
prefetcher follows; `seqlz` and `zstd` read several streams at once, which the A55's does not. The next page
into the L2 cache instead of the L1 is within 1.1 points of these cold. The module looks the page's object up
a second time to prefetch it, which the backend would not, so the page's own prefetch is worth a bit more than
these numbers. The A55's 5 to 7% for the page itself is open: the backend could prefetch its compressed data on in-order cores, as item 7
of "Six choices made on the PC" had it; `zram-phone/glue.c` and the kernel copy had no such prefetch on 24 Dec. Measured there on 26 Dec: [the page's own prefetch](#the-pages-own-prefetch-in-the-phones-backend-a-cold-swap-in-5-to-7-faster-on-the-a55-06-slower-on-the-a76).

Not measured: a swap-in of large folios on a phone; what it does to memory, a fault of 64 KiB brings back
pages nobody asked for; folios with more than one reader. The module's first version crashed the phone:
4.14 does not call the startup function of a `CPUHP_BP_PREPARE_DYN` state for the CPUs that already run.

```sh
MODE=folio ALGOS=lz4,lzo-rle,zstd,seqlz-1,seqlz-2,seqlz-3 BOOTS=4 tools/zram-vm/run.sh <linux tree> <corpus> >log
tools/zram-vm/folio.py log
tools/zram-phone/prefetch/phone.sh   # its header has the steps
```

## The page's own prefetch in zram's backend: swap-ins 1.1% to 2.1% faster in the VM and 5% to 8% on the Mi 9T, kept

Status: kept, 2026-12-27. Now: current.

*Should the kernel's backend prefetch the compressed page before it decodes it? In real use on the Mi 9T the codec's swap-ins get 7.8%, 6.6% and 5.4% faster at levels 1 to 3,
on the A55 and on the A76 ([app test](#the-codecs-timed-inside-the-app-test-on-the-mi-9t-with-seqlz-2-63-of-the-swap-ins-on-the-a55-and-97-of-the-writes-in-kswapd-the-pages-own-prefetch-66-faster)). In the x86-64 VM the whole page fault gets 1.1% to 2.1% faster, 0.04 to 0.08 µs, with cold compressed data and also without the flush. No case got slower. It is four lines, on
every core.* Code: `seqlz_zcomp_decompress()` in `tools/kernel-port/backend_seqlz.c`; the phone's module does the same, `tools/zram-phone/glue.c`, `pf=0` switches it off.

**A gap closed.** The VM runs since October have it on with `KARGS=zram.zram_prefetch=8`, "the prefetch that its backend has", from the second line on. The kernel's backend did not have it. So the README's times in the VM
were for a backend with it, and are right only now. The runs with `PORT=1` of 23 Dec use the kernel's backend, so they are without it.

**Setup.** Kernel VM, `MODE=swap`, 3 boots, gcc 16.2.1, CPU 2 of the Ryzen 9 7950X at 4.5 GHz, 20 000 pages per dump, 27 Dec. Two variants of the same `src/` in one boot. `on` is the VM's backend changed to prefetch every line of the
compressed page, `off` and the base do not prefetch, and `off` against the base is the noise. Page fault of a swap-in in µs, without and with it:

| | p3, no flush | p3, flushed | `zram0-2026-09-24`, no flush | `zram0-2026-09-24`, flushed |
| --- | ---: | ---: | ---: | ---: |
| `seqlz-1` | 3.575, -1.4% | 3.586, -1.5% | 3.920, -2.1% | 3.861, -1.1% |
| `seqlz-2` | 3.805, -1.3% | 3.831, -1.6% | 4.218, -1.4% | 4.218, -1.6% |
| `seqlz-3` | 4.138, -1.1% | 4.181, -1.6% | 4.372, -1.4% | 4.385, -1.7% |
| control, `seqlz-2` | +0.4% | +0.1% | +0.0% | +0.1% |

Swap-outs are the same within 0.4%. Now `tools/zram-vm/backend_seqlz.c` has the same loop as the kernel's, without `KARGS`.

Not measured: app launches with it; the kernel's backend itself in the VM, only the VM's with the same loop; clang; newer arm64 cores; the page's last line, which the loop misses
where the data does not start at a cache line; a prefetch in zram itself, before it copies an object that is in two pages, for every codec.

## The codecs timed inside the app test on the Mi 9T: with `seqlz-2` 63% of the swap-ins on the A55 and 97% of the writes in `kswapd`, the page's own prefetch 6.6% faster

Status: measurement, 2026-12-26. Now: current. The prefetch is in the backend since [27 Dec](#the-pages-own-prefetch-in-zrams-backend-swap-ins-11-to-21-faster-in-the-vm-and-5-to-8-on-the-mi-9t-kept).

*How long do zram's codecs take inside the app test, on which cores and for whom? With `seqlz-2` a write takes 13.10 µs and a swap-in 11.86 µs, the codec alone, over all cores.
`kswapd` does 97% of the writes, nearly all on the A76. 63% of the swap-ins run on the A55, with `seqlz-1` 67% and with `seqlz-3` 61%. A prefetch of the page's compressed data before the decoder, for
every other page at random, makes the swap-ins of `seqlz-2` 6.6% faster, 7.5% on the A55 and 2.5% on the A76. It was faster in all 15 runs on both kinds of core, with every codec. The rule set before was: worth it
on every core if it is faster over all swap-ins in each of the 3 runs with `seqlz-2`. So it is worth it.*
Code: `tools/zram-phone/timer/`, `TM=1 tools/phone-apps/run.sh`.

**Setup** as for [the 20 runs](#the-app-test-with-20-runs-per-codec-60-cold-launches-of-48-with-seqlz-3-114-with-zstd-3-161-with-seqlz-2-439-with-lz4), 1536 MiB locked, 26 Dec, the codecs of `2c75b08`, 3 runs per codec in turns, rounds 2 and 3 count. `tm.ko` registers `tm-<codec>`, hands every page to the codec and
times the call per core and caller. "In front" is a process with an `oom_score_adj` of at most 0, the app in front and the system. The launch times of these runs are not used. `zstd` 3 is the
phone's own, with the large tables of [the next entry](#zstd-3-on-the-mi-9t-with-the-tables-zram-gives-it-since-linux-612-670-ms-per-launch-in-the-app-test-seqlz-3-598-seqlz-2-783-with-the-older-ones-a-write-takes-24-times-as-long), and `zstd` 3 new is one run with the small ones. Means in µs per page:

| | `lz4` | `seqlz-1` | `seqlz-2` | `seqlz-3` | `zstd` 3 | `zstd` 3 new |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| write, all cores | 12.62 | 12.78 | 13.10 | 17.03 | 112.04 | 47.4 |
| write, A76 | 11.12 | 11.57 | 11.98 | 15.91 | 79.18 | 42.7 |
| write, A55 | 23.98 | 28.48 | 32.36 | 42.13 | 319.88 | 109.9 |
| share of the writes in `kswapd` | 95.8% | 96.7% | 97.1% | 97.1% | 81.8% | 91.9% |
| swap-in, all cores | 7.73 | 10.11 | 11.86 | 13.85 | 40.67 | 39.5 |
| swap-in, A76 | 4.22 | 4.90 | 5.64 | 6.77 | 23.19 | 21.7 |
| swap-in, A55 | 9.07 | 12.65 | 15.45 | 18.34 | 51.11 | 51.8 |
| share of the swap-ins on the A55 | 72% | 67% | 63% | 61% | 63% | 59% |
| the same, in front during a launch | 38% | 32% | 25% | 24% | 31% | 26% |
| swap-ins per write | 0.49 | 0.66 | 0.75 | 0.79 | 0.72 | 0.72 |

The time per swap-in with the prefetch against without, mean of the 3 runs:

| | `lz4` | `seqlz-1` | `seqlz-2` | `seqlz-3` | `zstd` 3 |
| --- | ---: | ---: | ---: | ---: | ---: |
| all cores | -1.7% | -7.8% | -6.6% | -5.4% | -3.2% |
| A55 | -1.5% | -8.8% | -7.5% | -6.2% | -3.9% |
| A76 | -2.9% | -3.0% | -2.5% | -2.0% | -1.0% |
| in front during a launch | -3.3% | -6.6% | -4.8% | -4.0% | -2.6% |

With [the clocks fixed](#the-pages-own-prefetch-in-the-phones-backend-a-cold-swap-in-5-to-7-faster-on-the-a55-06-slower-on-the-a76) the A76 was 0.6% slower with it. In real use both cores gain. Why the A76 differs is not measured.

The time of a write matters less than the score says on this phone: `kswapd` runs on the big cores and keeps up with all three levels, the share of the pages freed by direct reclaim stays at 2 to 3%.
It does not keep up with `zstd`. So the limit is somewhere between 17 and 47 µs per write.

Not measured: launch times with the prefetch; `zstd` 3 new with more than one run; another phone.

## `zstd` 3 on the Mi 9T with the tables zram gives it since Linux 6.12: 670 ms per launch in the app test, `seqlz-3` 598, `seqlz-2` 783, with the older ones a write takes 2.4 times as long

Status: measurement, 2026-12-27. Now: current. For a kernel up to 6.11 the numbers of [the 20 runs](#the-app-test-with-20-runs-per-codec-60-cold-launches-of-48-with-seqlz-3-114-with-zstd-3-161-with-seqlz-2-439-with-lz4) hold. With the library of a current kernel (29 Dec) the gap in the launch time is [gone](#the-app-test-with-the-same-disksize-for-every-codec-seqlz-3-launches-apps-26-faster-than-lz4-with-34-less-memory-as-fast-as-zstd-157-for-10-less-cpu-time-in-the-kernel).

*The phone's `zstd` 3 needs 79 µs per write on the A76 in the app test and 34 in a loop. Why? `crypto/zstd.c`, which zram used up to Linux 6.11, tells the library nothing about the size of the input. It
then takes 768 KiB of tables for a page of 4 KiB, and they are not in the cache in real use. zram's own backend, since 6.12, passes the page size and gets 32 KiB. With those a cold write takes
44 µs instead of 79, and the app test is closer: 670 ms per launch against 598 with `seqlz-3` and 783 with `seqlz-2`, 8 runs each. `seqlz-3` was faster in 8 of 8 repetitions, 72 ms on average. `seqlz-2` is behind.
So all numbers of `zstd` 3 on the Mi 9T before this entry hold for kernels up to 6.11, e.g. Android's 6.6. The ones of the PC, the VM and the Pixel 9a do not change.*
Code: `tools/zram-phone/zstd-page/`, `WCOLD=2097152 tools/zram-phone/run.sh`.

`zstd-4k` is the library of the phone's 4.14 with `ZSTD_getParams(3, 4096, 0)` instead of `(3, 0, 0)`: hash and chain table of 2^12 entries instead of 2^17 and 2^16, 59 320 bytes of work memory instead of
1 289 144. On 6000 pages of p3 its output is 0.4% smaller.

**Cold writes.** 6000 pages of p3, 2 rounds, 26 Dec, A76 at 2208 MHz, A55 at 1804.8 MHz, the memory's clocks at their highest. Cold is a write after 2 MiB of other data were read. µs per page with zram's own work, warm / cold:

| | `lz4` | `seqlz-2` | `seqlz-3` | `zstd-4k` | `zstd` |
| --- | ---: | ---: | ---: | ---: | ---: |
| write, A76 | 9.98 / 13.77 | 10.52 / 15.70 | 12.40 / 18.59 | 32.80 / 43.68 | 33.95 / 79.41 |
| write, A55 | 24.53 / 51.25 | 28.24 / 66.64 | 33.50 / 74.46 | 87.61 / 167.75 | 108.51 / 247.17 |
| read, A76 | 3.66 / 6.14 | 4.33 / 8.56 | 5.04 / 9.18 | 16.11 / 21.21 | 15.97 / 20.22 |
| read, A55 | 8.97 / 24.60 | 12.72 / 32.38 | 14.21 / 36.98 | 38.76 / 69.73 | 38.46 / 70.12 |

Warm, the tables make 3% on the A76, so the phone's benchmark could not show it. With the memory's clocks left to their governor the A76 is the same within 4%, and a cold write on the A55 takes 77 / 104 / 119 / 251 / 399 µs.

**App test**, set up as [the 20 runs](#the-app-test-with-20-runs-per-codec-60-cold-launches-of-48-with-seqlz-3-114-with-zstd-3-161-with-seqlz-2-439-with-lz4), 1536 MiB locked, 22:08 on 26 Dec to 05:47 on 27 Dec, codecs in turns, the rules written down before. No launch hung.

| mean of 8 runs | `seqlz-2` | `seqlz-3` | `zstd-4k` |
| --- | ---: | ---: | ---: |
| all launches, mean | 783 ms | 598 ms | 670 ms |
| range of the runs | 609-950 | 546-760 | 592-842 |
| all launches, median | 658 ms | 549 ms | 588 ms |
| cold launches of 48 | 18.1 | 4.8 | 7.0 |
| range of the runs | 4-30 | 0-19 | 0-24 |
| processes killed or died | 143 | 102 | 108 |
| kswapd CPU | 198 s | 175 s | 222 s |
| pages freed by direct reclaim, rounds 2 and 3 | 2.6% | 2.3% | 6.0% |
| zram's `mem_used` at the end | 670 MiB | 665 MiB | 668 MiB |

Two-sided permutation tests, in brackets the same within the repetitions:

| p | cold launches | kills | mean launch | kswapd CPU |
| --- | ---: | ---: | ---: | ---: |
| `seqlz-3` against `zstd-4k` | 0.52 (0.078) | 0.56 (0.18) | 0.066 (0.007) | <0.001 (0.008) |
| `seqlz-2` against `zstd-4k` | 0.014 (0.016) | 0.012 (0.008) | 0.032 (0.057) | 0.012 (0.007) |
| `seqlz-3` against `seqlz-2` | 0.005 (0.008) | 0.007 (0.007) | 0.001 (0.008) | 0.019 (0.033) |

The lead of `seqlz-3` in the mean launch is 72 ms, 95% interval 50 to 91, or 11%. With the older tables it was 24%. In the apps kept the two can't be told apart. `seqlz-2` stores more bytes per page, and with memory this
tight that costs more than its shorter times give back. With 1280 MiB locked `seqlz-2` was level with `seqlz-3`, `zstd-4k` is not measured there.

Not measured: the library of a newer kernel, [done on 29 Dec](#zstd-157-of-a-current-kernel-on-the-mi-9t-warm-reads-26-to-39-faster-than-with-the-phones-own-library-seqlz-3-still-ahead-in-every-column); `zstd-4k` with less pressure; `lz4` in the same series; another phone.

## The page's own prefetch in the phone's backend: a cold swap-in 5 to 7% faster on the A55, 0.6% slower on the A76

Status: measurement, 2026-12-26. Now: in the app test the prefetch is [faster on both cores](#the-codecs-timed-inside-the-app-test-on-the-mi-9t-with-seqlz-2-63-of-the-swap-ins-on-the-a55-and-97-of-the-writes-in-kswapd-the-pages-own-prefetch-66-faster), 2.5% on the A76 with `seqlz-2`, and it is [in the backend](#the-pages-own-prefetch-in-zrams-backend-swap-ins-11-to-21-faster-in-the-vm-and-5-to-8-on-the-mi-9t-kept).

*Should zram's backend prefetch a page's compressed data before it decodes it? On the Mi 9T's A55 a cold swap-in gets 4.9 to 7.1% faster, about
1 µs. On the A76 it gets 0.6% slower, 0.03 µs. The limit set before the run was 0.5% there, so on every core it narrowly fails. With a check for the A55 it passes, but then the backend looks at
the core on every page. Neither was in the backend at that time.* Code: `tools/zram-phone/glue-prefetch.patch` at `7b4d4af`, since then `pf` of `glue.c` without the choice of the A55, `tools/zram-phone/prefetch/`.

It is the open point of [Swap-in of 16 and 64 KiB in one fault](#swap-in-of-16-and-64-kib-in-one-fault-13-to-20-times-as-fast-per-page-as-4-kib-for-every-codec-if-all-pages-are-used-the-next-pages-prefetch-not-worth-it). There the zram module did the prefetch and looked the object up a second time. Here the codec's
module does it at the start of its decompress call, for every 64-byte line of the compressed data, as a backend would.

**Setup** as there: 6000 pages of p3 in 375 regions of 64 KiB, 2 rounds, 5 passes in random order, 26 Dec, A76 at 2208 MHz, A55 at 1804.8 MHz. Every page came back equal. The
rule: worth it on every core if the A55 is at least 3% faster and the A76 at most 0.5% slower cold and 1% warm, `seqlz-2` at 4 KiB first. In µs per page without a prefetch, and the change with it in %, round 1 / round 2:

| | `seqlz-1` | `seqlz-2` | `seqlz-3` |
| --- | ---: | ---: | ---: |
| A55, 4 KiB, cold, none | 14.71 µs | 17.35 µs | 21.82 µs |
| on every core | -7.0 / -7.1 | -5.6 / -5.5 | -4.9 / -5.1 |
| on the A55 only | -7.0 / -7.1 | -5.6 / -5.6 | -5.1 / -5.2 |
| A76, 4 KiB, cold, none | 4.19 µs | 4.81 µs | 5.52 µs |
| on every core | +0.5 / +0.8 | +0.4 / +0.9 | +0.0 / +0.7 |
| on the A55 only | -0.2 / +0.2 | +0.0 / -0.1 | -0.3 / -0.1 |
| A55, 64 KiB, cold, none | 11.94 µs | 14.37 µs | 18.53 µs |
| on every core | -8.3 / -8.2 | -6.3 / -6.7 | -5.8 / -6.3 |
| A76, 64 KiB, cold, none | 3.66 µs | 4.23 µs | 4.90 µs |
| on every core | +0.8 / +0.5 | +0.5 / +0.5 | +0.6 / +0.6 |

The controls, the same read without a prefetch twice more, are within 0.4% of it. Warm, the prefetch on every core is within 0.4% on both cores. The check for the A55 alone costs the
A76 0.3 to 0.5% warm.

For a phone the gain on the little core is about 30 times the loss on the big one, per cold swap-in. In the x86 VM the page's own prefetch made `seqlz-2` 1.2% faster at 4 KiB (24 Dec).

Not measured: app launches with it; newer cores. Which core does the swap-ins: [26 Dec](#the-codecs-timed-inside-the-app-test-on-the-mi-9t-with-seqlz-2-63-of-the-swap-ins-on-the-a55-and-97-of-the-writes-in-kswapd-the-pages-own-prefetch-66-faster).

```sh
git checkout 7b4d4af && git apply tools/zram-phone/glue-prefetch.patch    # then tools/zram-phone/build.sh; the steps are in prefetch/phone.sh
MODULE=seqlz_pfg CODECS="seqlz-pfg-1 seqlz-pfg-2 seqlz-pfg-3" sh phone.sh    # on the phone
```

## Neighbouring pages that come back from swap together on the Mi 9T: 3.0 of 4 and 10.5 of 16 in the app that is opened, 2.6 and 7.7 in the rest

Status: measurement, 2026-12-24. Now: current.

*Would swap-in of 16 or 64 KiB pay on a phone? Of the aligned blocks that were in swap as a whole, the app
being opened used 3.0 of 4 pages and 10.5 of 16 by the time `am` returned, everything else that ran 2.6 and
7.7. With the PC's times of the entry before, 2.7 and 9.0 pages are where one fault for the whole block
starts to pay with `seqlz-2`. So 16 KiB would pay for the app in front and be even for the rest, 64 KiB only
for the app in front.* Code: `NBR=1 tools/phone-apps/run.sh`, `tools/phone-apps/nbr.c`, `nbr.py`.

Mi 9T, 4.14, the app test with 25 apps, zram with `seqlz-3` of `c1f7ad2` so that most apps live on, 3 rounds
of which 2 count, 2 runs with 1280 MiB locked and 1 with 1536. `nbr` reads `/proc/<pid>/pagemap` of every
process before a launch, when `am` returns and about 6 s later. A page counts as used if it was in swap and
is not in the same slot any more. It reads no contents. 150 launches, 10 of them cold. A block counts if all
its pages were in swap and at least one was used; the range is over the 3 runs:

| pages used per block | until the app is open | until it is left | one page only | all pages |
| --- | --- | --- | --- | --- |
| app, 16 KiB, of 4 | 3.02 (2.95 to 3.07) | 3.13 | 19% | 53% |
| app, 32 KiB, of 8 | 5.50 (5.31 to 5.65) | 5.77 | 13% | 44% |
| app, 64 KiB, of 16 | 10.51 (10.12 to 10.76) | 11.09 | 10% | 41% |
| rest, 16 KiB, of 4 | 2.64 (2.63 to 2.67) | 2.63 | 32% | 43% |
| rest, 32 KiB, of 8 | 4.44 (4.39 to 4.52) | 4.37 | 28% | 34% |
| rest, 64 KiB, of 16 | 7.69 (7.49 to 7.90) | 7.51 | 24% | 28% |

The time of the swap-ins with whole blocks against 4 KiB faults, calculated from these means and the PC's
times on `zram0-2026-09-24`, not measured: `seqlz-2` -11% for the app and +1% for the rest at 16 KiB, -14%
and +17% at 64; `lz4` -16% and -4%, -21% and +8%; `zstd` 3 +5% and +20%, +9% and +49%. The slower the codec,
the less it can afford the pages nobody uses. Whole blocks of 16 KiB would bring back 32% more pages than
the app uses, of 64 KiB 52%, on a phone that is short of memory.

What limits it: 31% of the app's used pages at 16 KiB, and 60% at 64, were in blocks of which only a part
was in swap, as this kernel swaps out page by page; with large folios the whole block goes out. The PC's
times are not the phone's. A swap slot that processes share since their fork counts once per process, which
is why the app stands first. `seqlz-3` was the only codec.

A first run is not counted: `nbr` then kept an entry for every page of each 2 MiB, 220 MB locked during a
launch, and 32 of the launches were cold. It keeps the swapped pages only since, 13 to 14 MB.

## How much more RAM `lz4` needs to open apps as fast as `seqlz-3` on the Mi 9T: about 1 GiB, 95% 920 to 1085 MiB

Status: measurement, 2026-12-26. Now: current. The cold launches of `lz4` came from its disksize, which filled up; with the same one for all it is [another test](#the-app-test-with-the-same-disksize-for-every-codec-seqlz-3-launches-apps-26-faster-than-lz4-with-34-less-memory-as-fast-as-zstd-157-for-10-less-cpu-time-in-the-kernel), and the GiB was not measured there.

*What is `seqlz-3` worth in RAM? `lz4` gets more and more of it until it launches the 25 apps as fast as `seqlz-3`. That takes
1035 MiB, 95% interval 920 to 1085. Even with 1152 MiB more it still has more cold launches, 6.5 of 48 against 4.2.* Code: `HOG=<MiB> tools/phone-apps/run.sh`, `tools/phone-apps/ram.py`.

**Setup** as for [the 20 runs](#the-app-test-with-20-runs-per-codec-60-cold-launches-of-48-with-seqlz-3-114-with-zstd-3-161-with-seqlz-2-439-with-lz4), same modules and disksizes, 18:56 on 25 Dec to 08:26 on 26 Dec. `seqlz-3` runs with 1536 MiB locked by `hog`, `lz4` with less, so it has the
difference as more RAM. The rules were written down before the first run: +512 to +896 MiB in 6 repetitions, and if `lz4` is still slower at +896, 4 more with +1024
and +1152, which have `seqlz-3` runs of their own. That was the case.

| mean of the runs | `seqlz-3` | `lz4` +512 | +640 | +768 | +896 | +1024 | +1152 MiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| runs | 10 | 6 | 6 | 6 | 6 | 3 | 4 |
| all launches, mean | 647 ms | 939 ms | 838 ms | 823 ms | 755 ms | 656 ms | 531 ms |
| range of the runs | 583-687 | 815-1078 | 613-1022 | 534-935 | 581-880 | 571-728 | 489-564 |
| all launches, median | 573 ms | 813 ms | 735 ms | 720 ms | 634 ms | 576 ms | 449 ms |
| cold launches of 48 | 4.2 | 32.2 | 27.3 | 27.0 | 21.3 | 15.3 | 6.5 |
| processes killed or died | 101 | 192 | 168 | 173 | 152 | 134 | 104 |
| kswapd CPU | 198 s | 155 s | 138 s | 132 s | 119 s | 107 s | 95 s |
| mean launch, `lz4` minus `seqlz-3` | | +281 ms | +180 ms | +165 ms | +97 ms | +9 ms | -100 ms |

The last row compares runs of the same repetitions. The 1035 MiB are where straight lines between its values reach 0, the interval is a bootstrap over
the repetitions. The median launch gives 1052 MiB, 890 to 1084. Cold launches and kills do not get to `seqlz-3`'s numbers within the range, the lower ends of their intervals
are 1139 and 1147 MiB.

**Why so much.** In the 20 runs zram took about the same RAM with both codecs, 667 and 686 MiB, but held 2982 MiB of pages with `seqlz-3` and 2122 MiB with
`lz4`, 860 MiB less. So most of it is the denser pages. The disksizes differ by codec to get there, and `lz4` keeps the one it had with 1536 MiB locked.

**Hung launches.** `lz4` at +1024 hung once, on Photos, and its repeat did not count either, so that cell has 3 runs. With the hung run in its place the result is
1012 MiB, 893 to 1072.

Not measured: more runs at +1024 and +1152, `lz4`'s runs spread a lot; another phone, other apps. The RAM is taken by a locked process, so it is not a phone with more memory
chips. `zstd` 3 and the other levels were not tried.

```sh
HOG=640 ALGOS=lz4 REPS=1 RESULTS=results-ram/lz4-640 tools/phone-apps/run.sh   # and so on, the cells in turns
tools/phone-apps/ram.py results-ram seqlz-main-3-1536 1-6 7-10
```

## The app test with 20 runs per codec: 6.0 cold launches of 48 with `seqlz-3`, 11.4 with `zstd` 3, 16.1 with `seqlz-2`, 43.9 with `lz4`

Status: measurement, 2026-12-25. Now: `zstd` 3 here is the one of kernels up to 6.11, with the tables of 6.12 the gap to `seqlz-3` is [11% instead of 24%](#zstd-3-on-the-mi-9t-with-the-tables-zram-gives-it-since-linux-612-670-ms-per-launch-in-the-app-test-seqlz-3-598-seqlz-2-783-with-the-older-ones-a-write-takes-24-times-as-long); the rest current; in RAM the lead of `seqlz-3` over `lz4` is [about 1 GiB](#how-much-more-ram-lz4-needs-to-open-apps-as-fast-as-seqlz-3-on-the-mi-9t-about-1-gib-95-920-to-1085-mib). With the same disksize for all and `zstd` 1.5.7 (29 Dec) the cold launches are almost gone and `seqlz-3` and `zstd` launch [equally fast](#the-app-test-with-the-same-disksize-for-every-codec-seqlz-3-launches-apps-26-faster-than-lz4-with-34-less-memory-as-fast-as-zstd-157-for-10-less-cpu-time-in-the-kernel).

*Do the results of [the 10 runs](#the-app-test-with-10-runs-per-codec-all-levels-and-lzo-78-cold-launches-of-480-with-seqlz-3-160-with-seqlz-2-163-with-zstd-3-437-with-lz4) come again? Yes, 10 more runs per codec have the same order: `seqlz-3`
opens apps faster than `zstd` 3 (p = 0.001) and `seqlz-2` (p = 0.019), and all levels are far ahead of `lz4` and `lzo`. The gap to `zstd` 3 is smaller than
before, 129 ms per launch instead of 295. Over all 20 runs it is 212 ms, 95% interval 138 to 296, and `seqlz-3` was faster in 18 of 20 repetitions.*
Code: `tools/phone-apps/run.sh`, `compare.py`.

**Setup** as for the 10 runs, with the same modules, disksizes and 1536 MiB locked, 23:06 on 24 Dec to 18:40 on 25 Dec. The rules were written down before
the first run: 10 repetitions whatever the numbers say in between, first the new runs alone, then all 20, with p values from runs shuffled within each series only.
YouTube and YouTube Music had updated themselves between the two series. No launch hung this time.

| mean of the new 10 runs | `lzo` | `lz4` | `seqlz-1` | `seqlz-2` | `seqlz-3` | `zstd` 3 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| cold launches of 48 | 43.5 | 44.1 | 20.9 | 16.3 | 4.3 | 6.6 |
| range of the runs | 41-45 | 43-45 | 7-34 | 2-31 | 0-13 | 2-14 |
| processes killed or died | 241 | 249 | 154 | 133 | 102 | 111 |
| all launches, mean | 1278 ms | 1274 ms | 891 ms | 787 ms | 649 ms | 777 ms |
| all launches, median | 1041 ms | 1039 ms | 735 ms | 680 ms | 581 ms | 638 ms |
| kswapd CPU | 230 s | 218 s | 208 s | 205 s | 195 s | 294 s |
| share of direct reclaim in the freed pages, rounds 2 and 3 | 2.1% | 1.7% | 2.0% | 2.4% | 2.4% | 11.6% |
| zram's `mem_used` at the end | 673 MiB | 684 MiB | 682 MiB | 676 MiB | 668 MiB | 679 MiB |

| mean of all 20 runs | `lzo` | `lz4` | `seqlz-1` | `seqlz-2` | `seqlz-3` | `zstd` 3 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| cold launches of 48 | 42.5 | 43.9 | 22.2 | 16.1 | 6.0 | 11.4 |
| range of the runs | 26-45 | 39-45 | 6-37 | 2-35 | 0-22 | 0-39 |
| processes killed or died | 231 | 242 | 157 | 128 | 99 | 121 |
| all launches, mean | 1272 ms | 1297 ms | 921 ms | 804 ms | 682 ms | 894 ms |
| range of the runs | 988-1458 | 1180-1593 | 650-1187 | 610-1146 | 542-954 | 671-1536 |
| all launches, median | 1058 ms | 1079 ms | 750 ms | 670 ms | 585 ms | 708 ms |
| kswapd CPU | 230 s | 223 s | 217 s | 205 s | 199 s | 310 s |

Cold launches of the new runs, in the order of the repetitions:

| | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `lzo` | 43 | 44 | 45 | 43 | 42 | 44 | 44 | 44 | 45 | 41 |
| `lz4` | 45 | 45 | 43 | 44 | 45 | 43 | 43 | 44 | 44 | 45 |
| `seqlz-1` | 7 | 13 | 29 | 8 | 24 | 33 | 16 | 34 | 22 | 23 |
| `seqlz-2` | 25 | 12 | 8 | 9 | 5 | 24 | 29 | 31 | 18 | 2 |
| `seqlz-3` | 5 | 3 | 5 | 1 | 2 | 13 | 8 | 5 | 0 | 1 |
| `zstd` 3 | 3 | 3 | 11 | 3 | 4 | 6 | 14 | 13 | 7 | 2 |

Two-sided permutation tests with 20 000 random shuffles, in brackets the same within the repetitions. Not corrected for the number of pairs.

| p, the new 10 runs | cold launches | kills | mean launch | kswapd CPU |
| --- | ---: | ---: | ---: | ---: |
| `seqlz-3` against `zstd` 3 | 0.26 (0.17) | 0.076 (0.054) | 0.001 (0.004) | <0.001 (0.003) |
| `seqlz-3` against `seqlz-2` | 0.003 (0.002) | 0.008 (0.008) | 0.019 (0.009) | 0.28 (0.27) |
| `seqlz-2` against `zstd` 3 | 0.018 (0.013) | 0.056 (0.034) | 0.85 (0.82) | <0.001 (0.002) |

| p, all 20 runs | cold launches | kills | mean launch | kswapd CPU |
| --- | ---: | ---: | ---: | ---: |
| `seqlz-3` against `zstd` 3 | 0.051 (0.005) | 0.012 (<0.001) | <0.001 (<0.001) | <0.001 (<0.001) |
| `seqlz-3` against `seqlz-2` | <0.001 (<0.001) | <0.001 (<0.001) | 0.004 (<0.001) | 0.43 (0.29) |
| `seqlz-2` against `zstd` 3 | 0.16 (0.060) | 0.47 (0.32) | 0.17 (0.091) | <0.001 (<0.001) |
| `seqlz-2` against `seqlz-1` | 0.061 (0.068) | 0.007 (0.012) | 0.017 (0.024) | 0.098 (0.13) |
| `lz4` against `lzo` | 0.17 (0.17) | 0.12 (0.14) | 0.46 (0.47) | 0.15 (0.14) |

Every level against `lz4` and against `lzo` has p < 0.001 for the cold launches, the kills and the mean launch, over all 20 runs.

**`zstd` 3 is what moved.** Its mean launch went from 1011 to 777 ms, that of `seqlz-3` from 716 to 649. In the first series 3 of 10 `zstd` runs had more than 30
cold launches, now none has more than 14. Why is not known. For `seqlz-2` against `zstd` 3 this decides: ahead in the first series, 191 ms per launch, and level in this one, with more
cold launches. Over all runs they can't be told apart, but `seqlz-2` needs a third less CPU time in `kswapd`.

**Hung launches.** The first series has 6 runs that hung and were repeated. With them in place of their repeats the cold launches of all 20 are 41.5, 43.9, 23.0,
15.7, 6.0 and 11.6, the mean launches 1256, 1297, 932, 795, 682 and 894 ms, and no verdict changes.

**Time.** 126 runs of 19.6 minutes, the 6 repeats included: 41 hours on the phone.

Not measured: a person using the phone; another phone. The size of the gaps belongs to this setup, as for the 10 runs.

```sh
tools/phone-apps/compare.py results results-more
```

## Why `zstd` 3 opens apps slower than `seqlz-3` on the Mi 9T: its time and its bytes, the bytes about a third of it, the split not settled

Status: measurement, 2026-12-24. Now: holds for the `zstd` of kernels up to 6.11; a large part of its time is [tables of 768 KiB that are cold in real use](#zstd-3-on-the-mi-9t-with-the-tables-zram-gives-it-since-linux-612-670-ms-per-launch-in-the-app-test-seqlz-3-598-seqlz-2-783-with-the-older-ones-a-write-takes-24-times-as-long), since 6.12 they are 32 KiB.

*In the app test `seqlz-3` opens apps faster than `zstd` 3, and it is both smaller and faster. Which of the two is it? Two
modules change one at a time. `seqlz-3` with `zstd`'s bytes and its own speed launches apps in 665 ms, `seqlz-3` itself in 605 and
`zstd` 3 in 778: the bytes are 0.35 of the gap, 95% interval 0.04 to 0.87. `seqlz-3` made slower with its own bytes is between the
two as well, 762 ms of 675 and 885, but it did not get as slow as `zstd` in the real test. So both count, the time probably more.*
Code: `tools/zram-phone/glue-pad.patch`, `glue-slow.patch`, for `tools/zram-phone/glue.c`; `tools/phone-apps/compare.py`.

**Setup** as in [the 10 runs](#the-app-test-with-10-runs-per-codec-all-levels-and-lzo-78-cold-launches-of-480-with-seqlz-3-160-with-seqlz-2-163-with-zstd-3-437-with-lz4),
1536 MiB locked, codecs in turns, 23 and 24 Dec. The rules were written down before each series.

* `seqlz-pad-3` adds 48/1024 to the bytes of every page and drops them before the decoder. Its disksize is `zstd`'s.
* `seqlz-slow-3` runs an empty loop after every page, so that on 6000 pages of p3 a write and a cold read take `zstd`'s time: 33.6 and
  21.3 µs on the A76 at 2208 MHz, `zstd` 34.5 and 21.8, `seqlz-3` 12.3 and 9.1.

| mean of the runs | `seqlz-3` | `seqlz-pad-3` | `zstd` 3 | `seqlz-3` | `seqlz-slow-3` | `zstd` 3 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| runs | 6 | 6 | 6 | 4 | 4 | 4 |
| all launches, mean | 605 ms | 665 ms | 778 ms | 675 ms | 762 ms | 885 ms |
| range of the runs | 572-681 | 596-766 | 657-969 | 627-757 | 696-858 | 755-992 |
| cold launches of 48 | 2.3 | 6.3 | 7.0 | 3.8 | 4.8 | 11.5 |
| processes killed or died | 84 | 101 | 93 | 83 | 103 | 109 |
| kswapd CPU | 185 s | 201 s | 294 s | 205 s | 252 s | 319 s |
| pages freed by direct reclaim, rounds 2 and 3 | 2.0% | 2.5% | 11.3% | 2.3% | 5.7% | 13.3% |
| compressed bytes of the pages in zram | 21.2% | 21.9% | 22.0% | 21.3% | 21.4% | 22.3% |

Mean launch, exact permutation test, in brackets within the repetitions: `seqlz-3` against `zstd` 3 p = 0.004 (0.062) with 6 runs,
`seqlz-pad-3` against `seqlz-3` 0.061 (0.094) and against `zstd` 3 0.039 (0.125).

**What the two modules are not.** `seqlz-pad-3` had to stay within 5% of `seqlz-3`'s `kswapd` time and is at +8.5%. `seqlz-slow-3` had to get near
`zstd`'s `kswapd` time and direct reclaim and got 41% and 31% of the way. In the calibration it is as slow as `zstd`, so `zstd` takes longer in the
real test than on pages in a loop. The reason is its work memory, 1.2 MiB on this kernel and not 188 KiB as first written here: warm in a loop and not between other work ([measured](#zstd-3-on-the-mi-9t-with-the-tables-zram-gives-it-since-linux-612-670-ms-per-launch-in-the-app-test-seqlz-3-598-seqlz-2-783-with-the-older-ones-a-write-takes-24-times-as-long)).

One run of the first series hung (`seqlz-3`, Maps) and was repeated. With the hung run in place of its repeat `seqlz-3` is at 628 ms, the share of
the bytes at 0.25, its interval from -0.37 to 0.87. In the second one a run of each codec hung on YouTube and was repeated.

Not measured: more runs; another phone.

## The app test with 1280 MiB locked instead of 1536: `seqlz-2` and `seqlz-3` equal, 663 and 645 ms per launch, `zstd` 3 751, `lz4` 1123

Status: measurement, 2026-12-24. Now: current, `zstd` 3 is the one of kernels up to 6.11 ([the one since 6.12](#zstd-3-on-the-mi-9t-with-the-tables-zram-gives-it-since-linux-612-670-ms-per-launch-in-the-app-test-seqlz-3-598-seqlz-2-783-with-the-older-ones-a-write-takes-24-times-as-long) is not measured at 1280 MiB).

*Does the order of the codecs hold with less memory pressure? All levels are ahead of `lz4` and `lzo` again (p = 0.002). `seqlz-3` opens
apps faster than `zstd` 3 (p = 0.012), but keeps no more of them. `seqlz-2` and `seqlz-3` can't be told apart (p = 0.69), so `seqlz-3` pays only when
memory is tighter than this. In flight mode the phone needs so little memory that no codec matters.* Code: `HOG=1280 tools/phone-apps/run.sh`.

Setup as in [the 10 runs](#the-app-test-with-10-runs-per-codec-all-levels-and-lzo-78-cold-launches-of-480-with-seqlz-3-160-with-seqlz-2-163-with-zstd-3-437-with-lz4)
but for `hog`, the same disksizes, 6 runs per codec as planned before, 23 and 24 Dec:

| mean of 6 runs | `lzo` | `lz4` | `seqlz-1` | `seqlz-2` | `seqlz-3` | `zstd` 3 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| all launches, mean | 1115 ms | 1123 ms | 845 ms | 663 ms | 645 ms | 751 ms |
| range of the runs | 1022-1197 | 1028-1248 | 632-924 | 587-818 | 588-742 | 690-862 |
| cold launches of 48 | 40.2 | 41.8 | 19.3 | 6.3 | 4.7 | 6.3 |
| range of the runs | 35-44 | 38-45 | 4-26 | 0-19 | 1-18 | 2-11 |
| processes killed or died | 221 | 232 | 145 | 109 | 96 | 102 |
| kswapd CPU | 209 s | 191 s | 198 s | 179 s | 184 s | 266 s |
| pages freed by direct reclaim, rounds 2 and 3 | 2.0% | 1.9% | 2.0% | 1.4% | 2.5% | 9.5% |

7 runs hung and were repeated: `seqlz-1` 4, `lzo`, `seqlz-3` and `zstd` 3 one each, on YouTube, Photos, Maps and the gallery.

**Flight mode**, to get rid of the hung launches and of what the network adds to the spread: 11 runs with 1536 MiB locked, online and offline in turns, 24 Dec, stopped before
the planned 16. Offline 0.9 million pages are swapped out instead of 2.6, and `seqlz-3` and `zstd` 3 launch in 471 and 502 ms, 3 runs each. It
is another, lighter test, probably as the apps load nothing. No launch hung in either mode, so it says nothing about that. The test stays online.

Not measured: which `hog` gives the pressure of a phone in daily use.

## The app test with 10 runs per codec, all levels and `lzo`: 78 cold launches of 480 with `seqlz-3`, 160 with `seqlz-2`, 163 with `zstd` 3, 437 with `lz4`

Status: measurement, 2026-12-23. Now: 10 more runs in [20 runs per codec](#the-app-test-with-20-runs-per-codec-60-cold-launches-of-48-with-seqlz-3-114-with-zstd-3-161-with-seqlz-2-439-with-lz4), same order, a smaller gap between `seqlz-3` and `zstd` 3; quote those. `zstd` 3 is the one of kernels up to 6.11, see [the one since 6.12](#zstd-3-on-the-mi-9t-with-the-tables-zram-gives-it-since-linux-612-670-ms-per-launch-in-the-app-test-seqlz-3-598-seqlz-2-783-with-the-older-ones-a-write-takes-24-times-as-long).

*How many apps does each codec keep on the Mi 9T, and what does it cost, with enough runs to tell the codecs apart? All
three levels keep more apps than `lz4` and the phone's own `lzo`: of 480 launches per codec 236 were cold with
`seqlz-1`, 160 with `seqlz-2`, 78 with `seqlz-3`, 437 with `lz4`, 414 with `lzo`. `zstd` 3 had 163, with 1.6 times the CPU time
of `seqlz-3` in `kswapd`. `seqlz-3` has the lowest mean of the six for cold launches, killed processes and launch time. Its lead over
`zstd` 3 holds for the launch time (p = 0.010) and the kills (0.047), for the cold launches alone it is weak
(0.11).* Code: `tools/phone-apps/`, `swapbench.sh` with the diagnosis of hung launches below; `seqlz` of `c1f7ad2`.

**Setup.** As [the afternoon before](#the-app-test-again-with-todays-seqlz-2-32-cold-launches-in-3-runs-against-132-of-lz4-as-many-apps-kept-as-zstd-3-for-37-less-kswapd-time): Android 11, 25 apps in turn, a reboot before every run,
`hog` locks 1536 MiB, `lmkd` kills by memory pressure, 3 rounds of which 2 and 3 count, so 50 launches per run. 48 of them count:
for `com.google.android.videos` `am start -W` reports the state `UNKNOWN` and no time, in every run and with every codec. The six
codecs took turns, each repetition started at another one, from 17:48 on 22 Dec to 15:24 on 23 Dec. Disksizes for
the RAM that `lzo` takes with 2.5 GiB, this time from the zsmalloc cost of the corpus mapped to what the afternoon's runs took: `lzo` 2560 MiB,
`lz4` 2435, `seqlz-1` 3012, `seqlz-2` 3156, `seqlz-3` 3351, `zstd` 3 3254. The afternoon's runs had other
disksizes and are not pooled with these.

| mean of 10 runs | `lzo` | `lz4` | `seqlz-1` | `seqlz-2` | `seqlz-3` | `zstd` 3 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| cold launches of 48 | 41.4 | 43.7 | 23.6 | 16.0 | 7.8 | 16.3 |
| range of the runs | 26-45 | 39-45 | 6-37 | 5-35 | 1-22 | 0-39 |
| processes killed or died | 221 | 236 | 161 | 124 | 95 | 130 |
| all launches, mean | 1266 ms | 1319 ms | 952 ms | 820 ms | 716 ms | 1011 ms |
| all launches, median | 1076 ms | 1119 ms | 765 ms | 660 ms | 589 ms | 779 ms |
| kswapd CPU | 231 s | 228 s | 226 s | 204 s | 203 s | 326 s |
| pages freed by direct reclaim, rounds 2 and 3 | 370 K | 393 K | 364 K | 214 K | 272 K | 1832 K |
| their share of all freed pages | 2.3% | 2.5% | 2.6% | 1.8% | 2.5% | 15.5% |
| zram's `mem_used` at the end | 679 MiB | 688 MiB | 694 MiB | 676 MiB | 666 MiB | 674 MiB |
| pages in zram at the end | 2219 MiB | 2114 MiB | 2625 MiB | 2770 MiB | 2988 MiB | 2873 MiB |

This time the RAM is about the same, the means are within 4%. `seqlz-3` had the least, 3% less than `lz4` (p = 0.018) and 4% less than `seqlz-1`
(0.039), so the RAM did not help it.

Cold launches per run, in the order of the repetitions:

| | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `lzo` | 44 | 44 | 26 | 42 | 37 | 44 | 44 | 44 | 45 | 44 |
| `lz4` | 44 | 45 | 44 | 39 | 44 | 45 | 45 | 43 | 45 | 43 |
| `seqlz-1` | 32 | 28 | 28 | 6 | 21 | 22 | 15 | 36 | 37 | 11 |
| `seqlz-2` | 22 | 12 | 5 | 14 | 6 | 20 | 35 | 14 | 16 | 16 |
| `seqlz-3` | 11 | 6 | 3 | 1 | 5 | 5 | 22 | 3 | 16 | 6 |
| `zstd` 3 | 32 | 18 | 0 | 2 | 5 | 7 | 39 | 19 | 34 | 7 |

Exact two-sided permutation tests over the runs. In brackets the same within the repetitions, which takes out the time of day; that one was
added after the drift below was seen. Not corrected for the number of pairs.

| p | cold launches | kills | mean launch | kswapd CPU |
| --- | ---: | ---: | ---: | ---: |
| `seqlz-1` against `lz4` | <0.001 (0.002) | <0.001 (0.002) | <0.001 (0.002) | 0.83 (0.80) |
| `seqlz-2` against `lz4` | <0.001 (0.002) | <0.001 (0.002) | <0.001 (0.002) | 0.008 (0.016) |
| `seqlz-2` against `seqlz-1` | 0.10 (0.15) | 0.022 (0.055) | 0.083 (0.13) | 0.084 (0.14) |
| `seqlz-2` against `zstd` 3 | 0.97 (0.95) | 0.72 (0.56) | 0.11 (0.045) | <0.001 (0.002) |
| `seqlz-3` against `zstd` 3 | 0.11 (0.031) | 0.047 (0.010) | 0.010 (0.004) | <0.001 (0.002) |
| `seqlz-3` against `seqlz-2` | 0.026 (0.004) | 0.028 (0.014) | 0.11 (0.027) | 0.91 (0.89) |
| `lz4` against `lzo` | 0.30 (0.38) | 0.30 (0.36) | 0.35 (0.37) | 0.72 (0.74) |

**6 runs were planned, 10 were run.** The plan was 6 per codec. Then there was time for 4 more, and they were added after the first 34 runs
and their p values were seen, so the p values of all 10 are a bit too good. No run was stopped or added by its result after that. After the planned
6 the cold launches were 39.5, 43.5, 22.8, 13.2, 5.2 and 10.7 per run in the table's order. All levels against `lz4` had p = 0.002 for them already then,
`seqlz-3` against `zstd` 3 had 0.38, and 0.063 for the mean launch.

**The time of day moves every codec.** The mean of the six codecs was 17 and 18 cold launches in the repetitions from 22:00 to 02:12, and 33 in the one of the
morning. Why is not known. The codecs take turns within a repetition, so it adds spread but favours none.

**6 runs were spoiled by a hung launch** and repeated, by `run.sh`'s rule from before: `seqlz-2` 3, `lzo`, `seqlz-1` and
`zstd` 3 one each. YouTube hung 5 times and Maps once. From repetition 8 on `swapbench.sh` writes what is in front when a launch hangs. Both hangs since then
were the Google account's sign-in window (`com.google.android.gms/.auth.uiflows.addaccount.ErrorActivity`) over
YouTube, which slept in `epoll_wait`; the kernel's log had no error of zram. So it is not the codec there, for the 4 before it is
likely, but not shown. With the spoiled runs in place of their repeats the cold launches per run are 39.6, 43.7, 25.1, 15.0, 7.8 and 16.6 and
no verdict changes: 16, 24, 5, 30, 22 and 17 cold launches in the spoiled runs.

**Why `zstd` 3 keeps fewer apps than `seqlz-3`** is not settled by this, two more series are in [Why `zstd` 3 opens apps slower](#why-zstd-3-opens-apps-slower-than-seqlz-3-on-the-mi-9t-its-time-and-its-bytes-the-bytes-about-a-third-of-it-the-split-not-settled). Its pages take 4% more bytes, and it is slower: `kswapd`
took 1.7 times the CPU time per page freed in rounds 2 and 3 and did not keep up, so the apps freed 7 times as many pages themselves, in direct reclaim. That
stalls them, and `lmkd` kills by stalls.

Not measured: a person using the phone; another phone. Less pressure: [1280 MiB](#the-app-test-with-1280-mib-locked-instead-of-1536-seqlz-2-and-seqlz-3-equal-663-and-645-ms-per-launch-zstd-3-751-lz4-1123). It is one phone with Android 11 and one set of apps,
every app gets a launch and 2 swipes, and the memory is set so tight that the apps do not fit with `lz4`. So the order of the codecs is the result, the
size of the gap belongs to this setup.

```sh
# on the phone in /data/local/tmp/seqlz as in the entry below, seqlz_main.ko as seqlz_crypto.ko
ALGOS="lzo lz4 seqlz-main-1 seqlz-main-2 seqlz-main-3 zstd" REPS="1 2 3 4 5 6 7 8 9 10" HOG=1536 LMK=psi ROUNDS=3 \
    DISKS="lzo:2684354560 lz4:2553602048 seqlz-main-1:3158593536 seqlz-main-2:3308781568 seqlz-main-3:3513446400 zstd:3411918848" \
    RESULTS=results tools/phone-apps/run.sh
tools/phone-apps/analyze.py results
```

## The app test again with today's `seqlz-2`: 32 cold launches in 3 runs against 132 of `lz4`, as many apps kept as `zstd` 3 for 37% less kswapd time

Status: measurement, 2026-12-22. Now: 10 runs per codec with about equal RAM, all levels and `lzo` on 23 Dec: `seqlz-2` 16.0 cold launches per run, `lz4` 43.7, `zstd` 3 16.3 ([10 runs](#the-app-test-with-10-runs-per-codec-all-levels-and-lzo-78-cold-launches-of-480-with-seqlz-3-160-with-seqlz-2-163-with-zstd-3-437-with-lz4)).

*Does the result of 5th October, [no cold launch with seqlz against 54 with `lz4`](#apps-on-the-phone-with-the-same-ram-no-cold-launch-in-6-runs-of-seqlz-54-in-3-runs-of-lz4), hold with
today's `seqlz-2` and today's apps? Yes. On the Mi 9T with 25 apps and about the same RAM for zram,
`seqlz-2` had 11, 6 and 15 cold launches of 50 per run, `lz4` 43, 45 and 44, `zstd` 3 11, 7 and 11.
The 50 include 2 launches of `com.google.android.videos`, which mostly report no state and so are never cold.
`seqlz-2` ended with 13% more RAM in zram than `lz4`, but a run of `lz4` with 787 MiB, more
than `seqlz-2`'s mean of 746, had 44 as well. `seqlz-2` keeps as many apps as `zstd` 3 for 37% less CPU time in
`kswapd`.* Code: `tools/phone-apps/`, unchanged; `seqlz-2` of `c1f7ad2`.

**Setup.** As on 5th October: Android 11 on the Mi 9T, 25 apps launched in turn with `am start -W`, a
reboot before every run, `hog` locks 1536 MiB, the kernel's lowmemorykiller off so that `lmkd` kills by
memory pressure, at most 96 cached processes. New: 3 rounds instead of 4, so that 3 runs per codec fit
into 3 hours, and today's app versions, the same ones in all runs. All numbers are of rounds 2 and 3, 50
launches per run. `seqlz-2` is `tools/zram-phone/build.sh`'s module, `lz4` and `zstd` 3 are those of the
phone's 4.14 tree, all with clang 9 and `-O3`. The codecs took turns, each repetition started at another
one. No run was spoiled.

Each codec's disksize is the one that takes the RAM of `lzo`, the phone's own codec, with its 2.5 GiB. The
ratio is from the zsmalloc cost on the samples `phone-mi9t-2026-10-03`, `phone-mi9t-2026-10-04`, `p3` and
`p5`: 1250.2 bytes per page for `lz4`, 1172.9 `lzo`, 888.2 `seqlz-2`, 851.2 `zstd` 3.

| mean of 3 runs | `lz4` | `seqlz-2` | `zstd` 3 |
| --- | ---: | ---: | ---: |
| disksize | 2.35 GiB | 3.30 GiB | 3.44 GiB |
| cold launches, per run | 43, 45, 44 | 11, 6, 15 | 11, 7, 11 |
| processes killed or died, per run | 319, 237, 263 | 122, 103, 133 | 112, 102, 111 |
| all launches, mean | 1291 ms | 721 ms | 908 ms |
| all launches, median | 1036 ms | 621 ms | 709 ms |
| kswapd CPU, per run | 229, 208, 219 s | 228, 189, 222 s | 354, 328, 338 s |
| pages in zram at the end | 2075 MiB | 3001 MiB | 3088 MiB |
| zram's `mem_used` at the end | 661 MiB | 746 MiB | 743 MiB |
| pages swapped in | 1.30 M | 1.84 M | 1.96 M |

**The RAM was not the same.** `seqlz-2` and `zstd` 3 ended with 13% and 12% more than `lz4`. So `lz4` ran
once more with a disksize 13% larger, 2.65 GiB. It ended with 787 MiB, more than the mean of `seqlz-2`,
and had 44 cold launches, 254 killed processes and a mean launch of 1430 ms. So the RAM is not the
reason. What is left is the room: 2417 MiB of pages in zram in this run, against 2885 to 3219 MiB in the
runs of `seqlz-2` and `zstd` 3. As far as I can say the 25 apps more or less fit into the one and not
into the other. With fewer apps or more free RAM the difference should be smaller, down to none.

**Harder than in October.** `lz4` had 88% cold launches here and 11 to 23 of 75 in October, and `seqlz` and
`zstd` had none then. The apps are other versions, e.g. Chrome 159. That they need more memory is
likely, but not measured. So these counts do not compare with October's, only with each other.

**Launch times.** The mean of all launches was 614 to 809 ms with `seqlz-2` and 838 to 986 ms with `zstd` 3,
the runs do not overlap, but [the spread](measuring.md#the-app-tests-spread-zrams-memory-moves-by-2-to-3-between-runs-cold-launches-by-51-to-173) asks for 6 runs per codec before launch times count.
A line through the launch time against the pages swapped in, warm and hot launches, has 33 µs per page
for `seqlz-2` and 59 for `zstd` 3, per run 29 to 37 and 39 to 67. `lz4` has too few warm launches for one.

Not measured: `seqlz-1` and `seqlz-3`; `lzo` itself, the phone's default; 6 runs per codec; less pressure,
i.e. a smaller `hog`; a person using the phone; another phone. It is one phone with Android 11, one set of
apps, and every app gets a launch and 2 swipes.

```sh
# in /data/local/tmp/seqlz on the phone: setup.sh, swapbench.sh, hog, lz4.ko, lz4_compress.ko, xxhash.ko,
# zstd.ko, zstd_compress.ko, zstd_decompress.ko, and build.sh main's seqlz_main.ko as seqlz_crypto.ko
ALGOS="lz4 seqlz-main-2 zstd" REPS="1 2 3" HOG=1536 LMK=psi ROUNDS=3 \
    DISKS="lz4:2518380544 seqlz-main-2:3544784896 zstd:3698868224" RESULTS=results tools/phone-apps/run.sh
ALGOS=lz4 REPS=1 HOG=1536 LMK=psi ROUNDS=3 DISKS=lz4:2842271744 RESULTS=control tools/phone-apps/run.sh
tools/phone-apps/analyze.py results; tools/phone-apps/perlaunch.py results
```

## Apps on the phone: with the same RAM, no cold launch in 6 runs of seqlz, 54 in 3 runs of lz4

Status: measurement, 2026-10-05. Now: Spread measured in "The app test's spread": cold launches move 51% to 173% between runs, zram memory 2.3% to 3.3%; again on 22 Dec with `seqlz-2` as it is now, 32 cold launches in 3 runs against 132 of `lz4` ([again](#the-app-test-again-with-todays-seqlz-2-32-cold-launches-in-3-runs-against-132-of-lz4-as-many-apps-kept-as-zstd-3-for-37-less-kswapd-time)), and with 10 runs per codec on 23 Dec ([10 runs](#the-app-test-with-10-runs-per-codec-all-levels-and-lzo-78-cold-launches-of-480-with-seqlz-3-160-with-seqlz-2-163-with-zstd-3-437-with-lz4)).

*Android 11 on the Mi 9T, the modules of the previous section, 25 apps. Not the harness.* The question
here is if the smaller pages change anything a user sees, and if the slower reads do. `tools/phone-apps/`
launches 25 apps in turn with `am start -W`, which reports the launch time and if the app was still
there: cold means it was killed in between and starts from scratch, warm or hot means it came back from
memory, with what zram has of it. Chrome opens 4 pages in round 1, every app gets 2 swipes. Before each
run the phone reboots and waits 90 s, then `hog` locks 1536 MiB, so the 25 apps do not fit into the
phone's 5.4 GiB, and `zram0` gets the algorithm. 4 rounds; round 1 starts most apps cold, so all numbers
are of rounds 2 to 4, 75 launches per run. 3 runs per algorithm, each repetition starts at another
algorithm.

Two settings of Android decide before memory does, so both are changed:

* The kernel's lowmemorykiller of this phone kills by free memory and ignores swap. With it and the
  limit below, almost all launches after round 1 were cold. `setup.sh` switches it off and hides its parameters, so `lmkd`
  kills by memory pressure (PSI), like on current phones.
* ActivityManager keeps at most 32 cached processes here and kills the rest by count. `device_config`
  raises it to 96; a flag sync after boot sets it back, so `swapbench.sh` checks it before every
  launch. It was reset 17 times in series C, always in round 1.

**The same disksize for all, the phone's 2.5 GiB.** Mean of 3 runs, the launch times of rounds 2 to 4,
cold launches the sum of the 3 runs:

| | `lz4` | `lzo` | `seqlz-fast` | `seqlz-fast-lit` | `zstd` |
| --- | --- | --- | --- | --- | --- |
| zram's `mem_used` | 687 MiB | 650 MiB | 526 MiB | 484 MiB | 459 MiB |
| cold launches | 24 | 21 | 18 | 3 | 6 |
| all launches, median | 427 ms | 433 ms | 462 ms | 446 ms | 451 ms |
| all launches, mean | 536 ms | 573 ms | 575 ms | 516 ms | 551 ms |
| warm and hot only, median | 391 ms | 414 ms | 421 ms | 439 ms | 441 ms |
| pages swapped out | 1.90 M | 1.84 M | 1.72 M | 1.63 M | 1.65 M |
| kswapd CPU | 136 s | 140 s | 145 s | 132 s | 199 s |

In every run the 2.5 GiB were full, about 2200 MiB of pages, and about 1 million pages were swapped in.
`lmkd` also kills when swap runs low, and it counts swap in pages, not in RAM, so with the same disksize
a better ratio helps only with the RAM it frees. It did help `seqlz-fast-lit` and `zstd`, 3 and 6 cold
launches against 24 for `lz4`; `seqlz-fast`, with 18, hardly.

The median of the warm and hot launches alone made `seqlz-fast-lit` look 48 ms slower than `lz4`, and
that is mostly because it kept more apps: an app that survives makes a slow warm launch, with lots of
swap-ins, instead of a cold one that is not counted there. With the cold launches the median is 19 ms
above `lz4` and the mean 20 ms below. `zstd` costs 60 s more CPU in `kswapd` per run than all others,
that is its compression; both `seqlz` variants are at `lz4`'s and `lzo`'s.

**The same RAM for all: the disksize scaled by the ratio.** That is what a phone vendor would do who
picks the disksize for the algorithm. Every algorithm gets the RAM that `lzo` gets with 2.5 GiB, with the
ratios of the runs above: 2.33 GiB for `lz4`, 3.05 GiB for `seqlz-fast`, 3.26 GiB for `seqlz-fast-lit`,
3.42 GiB for `zstd`. Mean of 3 runs:

| | `lz4` | `lzo` | `seqlz-fast` | `seqlz-fast-lit` | `zstd` |
| --- | --- | --- | --- | --- | --- |
| zram's `mem_used` | 647 MiB | 644 MiB | 653 MiB | 617 MiB | 558 MiB |
| pages in zram | 2080 MiB | 2217 MiB | 2699 MiB | 2708 MiB | 2587 MiB |
| cold launches | 54 | 23 | 0 | 0 | 0 |
| killed processes per run | 145 | 124 | 63 | 66 | 71 |
| all launches, median | 534 ms | 440 ms | 417 ms | 411 ms | 459 ms |
| all launches, mean | 624 ms | 570 ms | 470 ms | 466 ms | 508 ms |
| warm and hot only, median | 426 ms | 411 ms | 417 ms | 411 ms | 459 ms |
| kswapd CPU | 145 s | 139 s | 133 s | 138 s | 200 s |

No app was killed between two rounds in any of the 9 runs of `seqlz-fast`, `seqlz-fast-lit` and `zstd`;
`lz4` had 11, 20 and 23 cold launches. The mean of all launches is 154 ms lower with `seqlz-fast` than
with `lz4`, and even the warm and hot launches alone are not slower. `zstd` keeps all apps too, but its
launches are about 45 ms slower than `seqlz`'s, and its 3.42 GiB were full before its RAM was.

**Where the slower reads went.** `swapbench.sh` reads `pswpin` before and after every launch, the
median launch swapped in about 3000 pages. A line through the launch time against these pages, all warm
and hot launches of an algorithm: 37.9 µs per page for `lz4`, 38.4 `lzo`, 45.7 `seqlz-fast`, 42.9
`seqlz-fast-lit`, 51.8 `zstd`. The runs of one algorithm spread by up to 14 µs per page. The slope also
holds the work of apps that need more pages, so only differences mean something: `zstd`'s slower reads
show, and the 3 to 11 µs per page that `seqlz-fast` reads slower in the previous section are within the
spread. Per launch that is 10 to 30 ms, less than what one cold launch more costs.

Before that, with the lowmemorykiller off and nothing killed at all, 10 apps, 6 rounds, 3 runs each:
`seqlz-fast` used 367 MiB against 481 MiB of `lz4` and 468 MiB of `lzo`, swapped in 146 000 pages against
177 000 and 231 000, and its launches took 469 ms on average against 480 and 483 ms.

All of this is one phone, one set of apps, 3 runs per setting; the median of one algorithm moved by up
to 90 ms between runs, so differences of 30 ms in a single row mean nothing. The cold launches are
counts of a few dozen, but the order held in every run of the second table. In one run of the second
table, the launch of YouTube stopped at a Google sign-in and the run hung; that run was repeated and
`swapbench.sh` now gives up a launch after 30 s, which happened once more. The first table ran without
the swap-ins per launch.

**`seqlz-fast` against `seqlz-fast-lit`, 5 runs each, the phone's 2.5 GiB.** In the first table
`seqlz-fast-lit` had 3 cold launches against 18 of `seqlz-fast`, so both ran again, alternating, with
the scripts of `tools/phone-apps/` as committed:

| | `seqlz-fast` | `seqlz-fast-lit` |
| --- | --- | --- |
| zram's `mem_used` | 528 MiB | 494 MiB |
| cold launches, per run | 18, 7, 4, 7, 2 | 7, 3, 3, 5, 7 |
| all launches, mean per run | 608, 535, 519, 523, 491 ms | 502, 490, 488, 510, 572 ms |
| all launches, median | 433 ms | 398 ms |
| warm and hot only, median | 402 ms | 386 ms |
| kswapd CPU | 137 s | 135 s |

`seqlz-fast-lit` needs 6% less RAM and is not slower, but that it keeps more apps is not shown: 25
cold launches against 38, and a rank test of the runs gives p = 0.33 for them, 0.056 with the runs of
the first table, and 0.11 for the mean of all launches. After 7 of the 10 runs it looked clearly
better, the last two runs took that back. Cold launches come in bursts: in every run round 2 had 0 to 6
and round 3 had 0 or 1, but run 1 of `seqlz-fast` had 11 in round 4 alone, one app after the other. Free
swap was at 276 MiB then and `lmkd`'s log shows `swap_free_percentage` at 10% to 11%, while the other
runs ended at 298 to 404 MiB. So a few dozen MiB decide if `lmkd` kills a whole burst of apps, and
5 runs are not enough to tell 6% of RAM apart in this test.

## Six choices made on the PC, measured on the phone: the token table and the prefetches matter, the rest does not

Status: measurement, 2026-10-05. Now: Noise cut by "Less noise on the phone: one codec per process" (8 Oct) to 0.11 µs (A55) and 0.06 µs (A76) write spread. Byte numbers predate later table retrains.

*Six parts of `seqlz` were chosen with measurements on x86-64: the token table's 11 bits, the literal
tables' 10 bits, 8 literal streams, prefetching all tables before each read, the matcher's hash of 5
bytes into 4096 slots, and the fast path's fixed copies. Each again, in the Mi 9T's own kernel.* Three
of them change the format, which is still free to change before upstreaming.

How: each variant is its own module (`~/opt/mi9t-kernel/mkvar.sh`) next to `lz4`, `lzo` and `zstd`, the
`seqlz` ones never next to each other, `zramphone` on 20 000 pages of the second phone dump, clocks
fixed, on the A76 (CPU 7) and the A55 (CPU 2). 2 or 3 rounds, the order of the variants rotated by one
each round, the current `seqlz-fast-lit` with the 51-byte rule in every run. Cold means a read after
reading 2 MiB of other data. Time per page written is write + 0.34 × cold read, in µs.

The noise first, because it decides what can be seen. On the A76 the same module gives the same time per
page written within 0.15 µs from round to round, but not from module to module: the same source built
twice under two names, in one run, 3 rounds, read cold in 9.68 and 9.22 µs, at p99 in 17.0 and 15.8,
warm in 4.77 and 4.55, and wrote in 12.43 and 11.93; 0.66 µs per page written for nothing but where the
module and its tables landed. The same module also moved by up to 1.4 µs of cold reads from one run to
the next. On the A55 the time per page written moves by up to 3.6 µs between rounds, 55.6 to 59.2,
because the cold reads of all codecs drift together; within a round two variants differ by ±2 µs for no
reason. Its warm reads are steady, within 0.4 µs for every module. So on the A76 only differences of
more than about 1 µs count, best seen again with other modules, on the A55 only differences of several
µs, and warm reads.

zsmalloc bytes per page of `seqlz-fast-lit`, all pages of the four dumps, from the harness; phone 10-03
is part of the pages the tables are trained on:

| variant | desktop 1 | desktop 2 | phone 10-03 | phone 10-04 |
| --- | --- | --- | --- | --- |
| as now | 1002.8 | 1312.3 | 705.3 | 896.3 |
| token table of 10 bits | 1005.8 | 1318.5 | 707.2 | 899.0 |
| token table of 9 bits | 1009.5 | 1325.6 | 709.4 | 901.9 |
| literal tables trained again, 10 bits | 997.1 | 1308.8 | 707.3 | 896.9 |
| literal tables of 9 bits | 1011.3 | 1376.5 | 708.7 | 899.3 |
| 4 literal streams | 1000.5 | 1309.7 | 703.9 | 894.5 |
| hash of 4 bytes | 1021.0 | 1347.7 | 724.6 | 918.6 |
| hash table of 2048 slots | 1004.3 | 1315.0 | 705.8 | 897.1 |
| hash table of 8192 slots | 1002.0 | 1311.4 | 704.9 | 895.9 |

### 1. The token table in 10 bits: cold reads 2 to 3 µs faster on both cores, for 3 to 6 bytes

Status: not kept, 2026-10-05. Now: "The token table in 10 bits again" (11 Oct, every core prefetches since #152): A55 cold reads 1.3 µs faster, A76 within noise, x86-64 swap-ins 2% to 4% slower; not kept.

The token table has 2048 entries of 4 bytes, 8 KiB, and the decoder prefetches all of it before each
page. With 10 bits it is 4 KiB, with 9 bits 2 KiB. Fewer tokens get a code of their own: the trainer
gives 512 tokens a code with 11 bits, 320 with 10, the others take the escape and 12 raw bits. Trained
again on the same pages, the 11 bits gave exactly the tables compiled in. Two runs, the first with 2
rounds, the second with 3, means in µs:

| token table | bytes | A76 warm | A76 cold | A76 cold p99 | A55 warm | A55 cold | A55 cold p99 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 11 bits, as now | 936.9 | 4.74 / 4.78 | 11.00 / 11.81 | 20.08 / 21.68 | 15.19 / 15.34 | 63.16 / 61.72 | 90.91 / 88.85 |
| 10 bits | 941.7 | 4.93 / 5.04 | 9.04 / 9.48 | 16.09 / 16.98 | 15.24 / 15.43 | 60.73 / 59.38 | 88.44 / 86.56 |
| 9 bits | 944.4 | 5.04 | 9.64 | 17.05 | 15.50 | 59.59 | 87.10 |

10 bits reads cold 2.0 and 2.3 µs faster on the A76 and 2.4 and 2.3 on the A55, at p99 4.0 and 4.7 µs
faster on the A76; a third run, in item 4, gave 2.7 and 3.2 µs. Per page written that is 0.65 µs on the
A76 and about 0.8 on the A55, for 4.8 bytes on these pages and 2 to 6 on the dumps: 6 to 7 bytes per µs.
The warm reads are 0.2 µs slower, more tokens take the escape. 9 bits gains nothing more for 2.7 bytes.
On the A76 the cold p99 of 21.7 µs is more than twice `lz4`'s 9.7, with 10 bits it is 17.0.

On the PC it costs almost no time. Kernel VM, 20 000 pages of the first desktop dump, two boots each
taking turns: cold reads 2.86 and 2.85 µs against 2.83 and 2.83, at p99 4.96 against 4.77, warm reads
2.33 against 2.32 and 2.33, writes the same except one boot with 11 bits. zsmalloc took 1051.9 against
1055.3 bytes per page there, for some reason 3.4 bytes less with 10 bits on these 20 000 pages. The hot
loop decodes 2.4% slower, 7595 against 7418 cycles per page; 9 bits 7.6% slower. Where the time comes
from is in the next item: on the A76 most of it is the prefetch of 64 lines less.

### 2. The literal tables in 9 bits: no faster, up to 64 bytes larger, not kept

Status: not kept, 2026-10-05. Now: Tables retrained since ("The tables trained again: 4% less", "The tables trained on phone sessions"). Longer codes tried in "Literal codes of up to 11 bits" (14 Oct), not kept.

Each literal table has 1024 entries of 2 bytes, the byte and its code length, 2 KiB; with 9 bits it is 1
KiB, half the cache lines on a cold read. Trained again for 9 bits on the same pages, and for 10 bits for
comparison, because the tables compiled in were trained with the old rule of 19 bytes. Three rounds:

| literal tables | bytes, the 20 000 pages | A76 cold / per page written | A55 cold / per page written |
| --- | --- | --- | --- |
| as now | 936.9 | 11.51 / 16.40 | 60.83 / 57.16 |
| trained again, 10 bits | 940.0 | 11.26 / 15.90 | 60.60 / 56.69 |
| trained again, 9 bits | 940.4 | 11.30 / 16.55 | 60.21 / 56.83 |

9 bits saves nothing measurable on either core, the warm read on the A76 is even 0.3 µs slower (4.93
against 4.62), and desktop 2 gets 64 bytes per page larger, most likely its pages with literals that need
codes longer than 9 bits. Not kept. The tables trained again for 51 bytes are 3.5 to 5.7 bytes smaller on
the desktop dumps and 0.6 and 2.0 bytes larger on the phone dumps; their 0.5 µs on the A76 is in the
write, which the literal tables do not change much, so most likely the layout of the module. Left as they
are.

### 3. 4 literal streams instead of 8: 2.7 bytes, no faster, not kept

Status: not kept, 2026-10-05. Now: "Five simplifications measured in the VM and on the phone" (10 Oct): 4 streams slower with gcc and clang in the VM, not kept again.

8 streams were chosen so that x86-64 decodes 8 chains side by side. With 4, the header has 4 sizes
instead of 8 and every stream rounds up to a byte once less: 2.7 bytes per page on these pages, 1.4 to
2.6 on the dumps. Two rounds, means:

| streams | A76 cold / per page written | A55 cold / per page written |
| --- | --- | --- |
| 8, as now | 11.48 / 16.49 | 61.98 / 57.24 |
| 4 | 11.74 / 16.47 | 60.92 / 56.58 |

The A76 reads 0.26 µs slower, the A55 1.1 µs faster, both within what the rounds scatter. The PC's hot
loop decodes 2.8% slower, 7627 against 7418 cycles per page. A format change for 2.7 bytes and no time:
not kept. It would also need a 13th bit for the stream sizes of 16 KiB pages. The code is on the branch
`seqlz-4-streams`: the encoder in one pass of 4 streams, `decode_literals()` with 4 chains.

### 4. Prefetching the tables: the A55 needs it, the A76 is faster without

Status: partly kept, 2026-10-05. Now: Per-core choice decided in "The sequences' bitstream most significant bit first", then replaced: token table prefetched on every core since #152 ("The kernel copy's choices measured in one boot").

`seqlz_decode()` prefetches the token table, 128 lines of 64 bytes, and the two tables of the length
values, 16 lines each, before each page; `decode_literals()` the page's literal table, 32 lines. On x86
that made the cold misses overlap. The variants, each run against the decoder as now, the decoder only,
the bytes the same; cold reads, means in µs:

| prefetch | runs × rounds | A76 cold, now / variant | A76 cold p99 | A55 cold, now / variant | A55 cold p99 |
| --- | --- | --- | --- | --- | --- |
| no table | 1 × 3 | 11.10 / 9.88 | 19.62 / 17.54 | 62.76 / 77.28 | 90.26 / 120.45 |
| only the token table | 1 × 3 | 11.10 / 11.59 | 19.62 / 19.98 | 62.76 / 65.60 | 90.26 / 95.03 |
| the literal table first | 1 × 2 | 11.08 / 10.51 | 19.79 / 19.58 | 62.01 / 62.59 | 89.35 / 90.23 |
| not the token table | 1 × 3 | 11.87 / 10.58 | 21.74 / 19.81 | 63.06 / 75.35 | 90.94 / 110.52 |
| not the token table, its codes in one range | 1 × 3 | 11.87 / 9.69 | 21.74 / 16.79 | 63.06 / 71.95 | 90.94 / 104.05 |
| half of it, codes in one range | 1 × 3 | 10.96 / 9.97 | 19.46 / 17.50 | 63.49 / 68.72 | 91.01 / 98.25 |
| a quarter, codes in one range | 1 × 3 | 10.96 / 10.13 | 19.46 / 17.69 | 63.49 / 71.21 | 91.01 / 102.80 |
| the token table on in-order cores only, codes in one range | 1 × 2 | 10.87 / 9.64 | 20.00 / 16.74 | 61.73 / 61.99 | 88.57 / 89.35 |

The two cores want opposite things. The A55 needs every prefetch: without them its cold reads are 14.5 µs
slower and 30 µs at p99, and even the 32 lines of the length values cost it 2.8 µs. It is in order, and a
miss it did not see coming stops it. The A76 reads 1.2 µs faster without any: a page touches only about
55 of the token table's 128 lines, the out-of-order core fetches those as it needs them, and most likely
the 128 prefetches are in the way of the misses that matter, on the compressed data and the page. The
literal table first, before the token table, moves nothing beyond what modules differ.

Codes in one range: the bitstream is read least significant bit first, so the 2^(11 - l) entries of a
code of l bits are spread over the whole table, every 2^l entries. Indexed by the next 11 bits reversed,
`__builtin_bitreverse32()` and a shift, one `rbit` more on arm64, the entries of a code are one range and
a page touches 42.5 instead of 55.3 lines, counted on the 20 000 pages. That is decoder only, the format
and the encoder stay. Without the token table's prefetch it makes the A76's cold reads another 0.9 µs
faster than the spread layout, and the A55's 3.4 µs less slow. Prefetching only the first part does not
suit both: by probability the codes take as much of the table as they are used, so the first half has 48%
of the lookups, the first quarter 23%.

What suits both is to ask which core it is: prefetch the token table only on an in-order core, here
Cortex-A53, A55, A510, A520 and Qualcomm's Kryo silver cores by `read_cpuid_id()`, which the Mi 9T's
little cores are (implementer 0x51, part 0x805; the big ones 0x804). The A76 then reads 1.2 µs faster and
3.3 µs at p99, the A55 as before; in two more runs, item 7, 2.5 and 2.1 µs. On x86-64 the reversed index costs 19% more decode cycles in the hot
loop, 9347 against 7838 per page with clang, because it has no instruction for it: arm64 only.

With the token table of 10 bits, item 1, the A76 gets most of this already, it prefetches 64 lines less.
Both together, 3 rounds against 10 bits alone and 11 bits as now: cold 9.49 against 9.57 and 12.30 µs on
the A76, at p99 16.30 against 17.07 and 22.14; the A55 62.12 against 60.64 and 63.84, at p99 89.79
against 88.00 and 91.34, within its noise. So:

* **Decoder only**, the core asked and the codes in one range on arm64: the A76's cold reads 1.2 to 2.5
  µs faster and 3.3 to 6 µs at p99, the A55 unchanged, no bytes.
* **10 bits**: 2.0 to 2.7 µs on the A76, 2.3 to 3.2 µs on the A55, for 4.8 bytes per page, a format
  change.
* **Both**: the A76 as with the decoder only, the A55 2.0 to 2.6 µs of cold reads faster from the 10
  bits, measured again with the compressed data prefetched in item 7.

Decided in "The sequences' bitstream most significant bit first" below: the token table prefetched only
on in-order cores, with a code's entries in one range by the bit order, and 11 bits. Reading the CPU's
id in a codec is arm64 specific and new for zram's backends.

### 5. The matcher's hash: 5 bytes into 4096 slots stays

Status: kept, 2026-10-05. Now: current; [a hash with a 64-bit multiplier](matcher.md#the-matchers-hash-with-a-40-bit-mask-and-a-64-bit-multiplier-better-avalanche-001-to-002-more-memory-not-kept) mixes better and stores 0.01% to 0.02% more (2026-10-28), not kept.

A hash of 4 bytes instead of 5 finds more matches, which on x86-64 cost 5% more compress cycles for 0.6
points of memory then. With today's tables it is the other way round: `seqlz-fast-lit` gets 18 to 35
bytes per page larger, `seqlz-fast` 8 bytes on the phone dumps and the same on the desktop ones. Most
likely a match of 4 bytes at a new offset takes more bits than the 4 coded literals it replaces, and the
greedy matcher then skips the longer match behind it. Not timed: larger, and on x86-64 slower to
compress. The table with 2048 and 8192 slots instead of 4096, three rounds:

| slots | bytes | A76 write / per page written | A55 write / per page written |
| --- | --- | --- | --- |
| 4096, as now | 936.9 | 12.62 / 16.41 | 36.22 / 57.21 |
| 2048 | 939.6 | 12.61 / 16.68 | 36.11 / 57.35 |
| 8192 | 937.1 | 12.95 / 16.80 | 37.85 / 58.61 |

Clearing 4 KiB less per page saves nothing measurable, 8 KiB more costs the A55 1.6 µs per write and
needs 16 KiB per CPU, right at C5. Both not kept.

### 6. The fast path's copies: as they are

Status: kept, 2026-10-05. Now: "A branch or more work, again in a swap-in" (7 Oct): copies without their branches 30 ns slower per decode in a VM swap-in; choice holds.

A sequence on the fast path copies 16 bytes of literals and 16 bytes of the match, and 16 or 8 more where
the match is longer than 16 or 32 bytes, each behind a branch. On an in-order core a branch that
mispredicts costs more than a store, so two variants without them for offsets of 8 and more: 32 bytes
always and 8 more for matches longer than 32, and 40 bytes always. Three rounds, means:

| copies | A76 warm / cold | A55 warm / cold | per page written, A76 / A55 |
| --- | --- | --- | --- |
| 16, 32 or 40, as now | 4.72 / 10.86 | 15.37 / 60.84 | 16.34 / 56.71 |
| 32 or 40 | 4.84 / 11.95 | 15.87 / 62.49 | 16.80 / 57.72 |
| always 40 | 4.87 / 12.08 | 16.18 / 62.71 | 16.67 / 57.37 |

Both are slower: warm reads by 0.1 µs on the A76 and 0.5 to 0.8 µs on the A55, cold reads by 1.1 and 1.2
µs on the A76. On the PC's hot loop too, 2% and 4% more cycles. 79% of the matches are at most 16 bytes,
the copies behind them cost more than the branches they save. As they are.

### 7. The phone's module did not prefetch the compressed data: 2.3 µs faster warm reads on the A55

Status: kept, 2026-10-06. Now: Phone module prefetches the compressed data since ("The numbers again, with the bit order"). Its per-core token prefetch replaced by prefetch on every core (#152). The next page's data too, and the Mi 9T's A55 and A76: "Swap-in of 16 and 64 KiB in one fault" (24 Dec). In the codec's module: [26 Dec](#the-pages-own-prefetch-in-the-phones-backend-a-cold-swap-in-5-to-7-faster-on-the-a55-06-slower-on-the-a76).

zram's backend for `seqlz` on the PC, `src/zram_seqlz.c`, prefetches the compressed data from its
second line on and the page it decodes into, before `seqlz_decode()`, as "zram: prefetch the compressed
data before decompression" proposes for every codec. The phone's module for its 4.14 kernel,
`~/opt/mi9t-kernel/seqlz-mod/seqlz_crypto_glue.c`, did neither, so every phone number above is
without it, as `lz4`'s and the others' are; what it gives `lz4` on the phone is not measured. `seqlz`
reads the literals from the front and the bitstream behind them, with coded literals 8 streams more,
most likely more than the A55's hardware prefetcher follows. Three rounds, the decoder as now:

| prefetch in the module | A76 warm / cold / cold p99 | A55 warm / cold / cold p99 |
| --- | --- | --- |
| none, as on the phone so far | 4.77 / 11.52 / 20.78 | 15.29 / 63.23 / 90.62 |
| the compressed data | 4.91 / 10.70 / 19.33 | 13.04 / 62.33 / 86.16 |
| the compressed data and the page | 4.91 / 12.67 / 22.81 | 13.11 / 63.18 / 87.62 |

The compressed data: the A55's warm reads 2.3 µs faster, 15%, and its cold p99 4.5 µs, the A76's cold
reads 0.8 µs and its p99 1.5, which is within what modules differ. The page too costs the A76 2 µs cold,
as the token table's prefetch does: the A76 wants as few prefetches as possible, the A55 as many. On x86
the page's prefetch cost nothing and helped nothing in the kernel either; a backend should prefetch the
compressed data only.

And `lz4`? The same prefetch in a module of its own, `lz4` as `crypto/lz4.c` once without and once with
it, 3 rounds: cold 6.77 and 6.80 µs on the A76, 47.93 and 47.43 on the A55, warm the same, the kernel's
`lz4` in the same run 6.68 and 48.12. `lz4` reads its input front to back, the hardware prefetcher keeps
up. So the prefetch is `seqlz`'s gain only, and the comparisons with `lz4` above stay as they are. The
writes of the three `lz4` in that run are not usable, 8.3 to 10.1 µs on the A76 from round to round:
an `lz4` written right after another one is faster, as a `seqlz` after a `seqlz`.

With the compressed data prefetched, item 4's decoder again, and with the token table of 10 bits too,
3 rounds:

| decoder, with the compressed data prefetched | A76 warm / cold / cold p99 | A55 warm / cold / cold p99 |
| --- | --- | --- |
| as now | 4.88 / 12.42 / 22.59 | 13.01 / 60.85 / 85.57 |
| token table on in-order cores only, codes in one range | 4.86 / 9.88 / 16.61 | 13.32 / 61.07 / 85.90 |
| the same with 10 bits | 4.98 / 9.64 / 16.35 | 13.30 / 59.36 / 83.79 |

The decoder-only change holds: the A76's cold reads 2.5 µs faster and 6 µs at p99, the A55 the same,
its warm reads 0.3 µs slower. 10 bits adds 0.24 µs on the A76 and 1.7 on the A55, which is within the
A55's noise. Time per page written on the A76: 15.94 and 15.93 µs, `lz4` 12.79.

10 bits on top of that, again with a second build of both under other names, two runs of 3 rounds,
cold reads in µs, 10 bits against 11:

| run | A76 | A55 | A55 per page written |
| --- | --- | --- | --- |
| 1 | 9.45 and 9.66 against 9.91 | 60.17 and 60.52 against 62.31 | 56.46 and 56.68 against 57.48 |
| 2 | 9.49 against 9.37 and 9.33 | 60.10 against 62.38 and 63.03 | 56.78 against 57.78 and 57.91 |

With the token table prefetched only on in-order cores, 10 bits gives the A76 nothing, its warm reads
are 0.1 to 0.3 µs slower, and the A55 2.0 to 2.6 µs of cold reads, 0.8 to 1.1 µs per page written: 4.8
bytes for that is 5 to 7 bytes per µs, on the little core only.

Also without the prefetches of the length and literal tables on the A76, 64 lines more, in a run of its
own: cold 9.84 against 9.90 µs, at p99 16.49 against 16.60, the decoder as now 11.99 and 21.56. Only
the token table's prefetch is in the A76's way.

With all of it, `seqlz-fast` against `seqlz-fast-lit` again, 3 rounds, in µs per page written: 14.28
against 14.97 on the A76 and 51.63 against 56.23 on the A55, `lz4` 12.77 and 43.82, `lzo` 13.94 and
46.64. `seqlz-fast-lit` stores 53.9 bytes per page less, which means it is the better choice from 78
bytes per µs on the A76 and from 12 on the A55. Cold p99 on the A76: `seqlz-fast` 13.14, `seqlz-fast-lit`
15.99, `lz4` 9.93, `lzo` 13.56. In the same run, the lines the literals are decoded into prefetched for
writing on the A55: 57.22 against 56.23, nothing; in this run it read 1.1 µs slower on the A76, where
it runs the same code as the module it was measured against, and 0.3 µs slower in the next.

### 8. Coded literals on the A55: 7.8 instructions per literal at one per cycle

Status: not kept, 2026-10-06. Now: code_literals() rewritten in "Coded literals from the matcher's table" (9 Oct); decode_literals() streams as arrays in "Five simplifications" (10 Oct). Cycle numbers predate both.

Where the A55's time for coded literals goes, in userspace on the phone: `seqlz-bench-interleaved` built
with the NDK r30 (clang 21), the hot loop on the 20 000 pages, `simpleperf stat`, 6 loops minus 1, 5
processes each. `seqlz-fast-lit` decodes a page in 15 987 cycles, `seqlz-fast` in 13 877 on the same
pages: about 8400 cycles more per page with coded literals, 25% of them, 8 cycles per literal.
`simpleperf record` puts 14% of the decoder's samples into `decode_literals()`, spread evenly over its
instructions, no hot spot. Its loop is 312 instructions for 40 literals: per literal a shift for the
index, the load, a shift for the byte, the store and the shift of the stream, 5, and 2.8 more for the 8
refills and for the stream pointers, which do not fit into registers and go to the stack. The A55 runs
them at about one per cycle.

The 8 loads of a round first and their uses after, instead of each load followed by its uses: the same
instructions, 15 545 against 15 987 cycles per page on the A55, 2.8%, and 7196 against 7254 on the A76.
That is about 1 µs per page with coded literals on the A55, and 0.1 µs per page written; not built into
the kernel module.

Writing costs the A55 more: `seqlz-fast-lit` compresses in 47 640 cycles per page in the hot loop,
`seqlz-fast` in 42 241, 5400 cycles or 3 µs for `code_literals()`, on every page with literals. 14 582
of the 19 387 pages stay raw, with 404 literals each, and for each of them all literals are counted in
all 8 tables first. Every 8th literal counted first, to send pages back that cannot get near paying:
with a margin of 3/16 for the sample's error the bytes stay the same, 0.1 bytes per page more at most
on the four dumps, but compressing takes 1150 instructions more per page, 48 300 against 47 766 cycles
on the A55 and 21 498 against 21 227 on the A76. Too few pages are sent back: the literals of most raw
pages come close to paying. Not kept.

### 9. The 51 bytes of "Coded literals only where they save 51 bytes" again, with item 4's and 7's prefetches

Status: kept, 2026-10-06. Now: Measured with the per-core token prefetch, replaced by prefetch on every core since #152. 35 at level 2 and 19 at level 3 since 31 Oct ([thresholds per level](literals.md#the-literal-coding-thresholds-per-level-35-bytes-at-level-2-19-at-level-3-own-tables-from-32-33-and-49-bytes-per-page-less-kept)).

The minimum for coding literals was chosen with the decoder as it was, without the compressed data
prefetched and with all tables prefetched on both cores. Again with both changes, 3 rounds:

| minimum | bytes | A76 warm / cold / per page written | A55 warm / cold / per page written |
| --- | --- | --- | --- |
| 19 | 929.0 | 5.04 / 10.45 / 16.44 | 13.62 / 61.16 / 57.49 |
| 51 | 936.9 | 4.92 / 9.86 / 16.05 | 13.25 / 59.90 / 56.71 |
| 83 | 946.4 | 4.87 / 10.19 / 15.99 | 13.01 / 58.17 / 55.88 |

51 instead of 19 saves 0.4 µs per page written on the A76 and 0.8 on the A55, where it saved 1.1 and
2.7 before: the prefetches took most of the fixed cost of a page with coded literals. That is 20 and 10
bytes per µs, against `seqlz-fast-lit`'s 78 and 12 against `seqlz-fast` (item 7). 83 is not measurably
faster than 51. 51 stays, with less reason than it had: the A55's 0.8 µs is within its noise between
rounds, only its warm reads, 0.37 µs faster, are clear, and the A76's 0.4 µs is within what modules
differ.

## The numbers again, with the bit order and the token table's prefetch: cold reads on the A76 3 µs faster

Status: measurement, 2026-10-06. Now: VM numbers replaced by "The numbers again on 14th October". Per-core prefetch replaced (#152). Phone runs since 8 Oct use one codec per process and BUS=1 ("Less noise on the phone").

*The bitstream most significant bit first and the token table prefetched only on in-order cores,
measured as "The numbers again, with the format as it is now" was, on the same 20 000 pages of the first
desktop dump on the PC and on the phone.* The phone's module prefetches the compressed data now, as the
PC's backend always did.

Kernel VM, one boot with all five codecs, means in µs:

| codec | bytes per page | write | cold read | cold p99 | µs per page written |
| --- | --- | --- | --- | --- | --- |
| `lz4` | 1450.4 | 5.23 | 2.54 | 4.76 | 6.09 |
| `lzo-rle` | 1361.1 | 5.07 | 2.72 | 4.86 | 5.99 |
| `zstd` 3 | 1012.3 | 13.29 | 5.28 | 9.54 | 15.08 |
| `seqlz-fast` | 1122.7 | 5.87 | 2.61 | 4.28 | 6.75 |
| `seqlz-fast-lit` | 1055.3 | 6.30 | 2.62 | 4.35 | 7.19 |

On 5th October `seqlz-fast-lit` stored 1034.9 bytes per page, wrote in 6.44 µs and read in 2.70: the 51
bytes of "Coded literals only where they save 51 bytes" store 20 bytes more on this sample and write
0.14 µs faster. The PC decodes as before, the token table is prefetched on x86-64.

The Mi 9T, zramphone, cold after reading 2 MiB of other data, clocks fixed, the order `lz4 seqlz lzo
seqlz-lit zstd`, µs, p50 / p99 / mean, the first of two runs; the means of the second were within 0.3
µs on the big core and 2 µs on the little one, for every codec but `zstd`:

| | `lz4` | `lzo` | `zstd` 3 | `seqlz-fast` | `seqlz-fast-lit` |
| --- | --- | --- | --- | --- | --- |
| memory, % of the pages | 36.0 | 33.1 | 24.6 | 27.5 | 25.5 |
| big, write | 12.5 / 22.4 / 12.1 | 12.5 / 23.0 / 12.3 | 47.2 / 119.3 / 49.0 | 13.5 / 21.9 / 12.8 | 14.1 / 25.5 / 13.6 |
| big, read cold | 7.2 / 9.7 / 7.2 | 8.2 / 13.9 / 8.3 | 25.1 / 37.1 / 24.0 | 9.3 / 12.6 / 9.1 | 9.4 / 15.8 / 9.7 |
| big, read warm | 4.3 / 6.2 / 4.1 | 5.2 / 11.3 / 5.2 | 18.2 / 29.0 / 17.3 | 4.9 / 7.8 / 4.7 | 4.9 / 9.9 / 5.1 |
| little, write | 30.5 / 61.4 / 30.9 | 32.1 / 55.0 / 32.3 | 164.3 / 616.3 / 185.8 | 36.0 / 64.9 / 35.8 | 38.8 / 80.1 / 39.5 |
| little, read cold | 52.2 / 72.8 / 52.1 | 49.9 / 64.8 / 50.0 | 128.8 / 171.8 / 122.4 | 58.6 / 76.8 / 58.3 | 61.2 / 86.6 / 63.0 |
| little, read warm | 11.5 / 18.1 / 11.5 | 12.4 / 19.1 / 12.5 | 46.7 / 91.4 / 45.8 | 13.2 / 20.2 / 13.0 | 13.9 / 28.3 / 14.5 |

Against the table of 5th October, one module each, the little core's warm reads are 3.0 µs faster for
`seqlz-fast` and 1.8 for `seqlz-fast-lit`, from the compressed data prefetched, and its cold reads 2.3
for `seqlz-fast-lit`. The big core's cold reads look the same, 9.7 against 10.1, but modules differ by
about 1 µs there. Directly, three modules in one run, 3 rounds, `seqlz-fast-lit` on these pages:

| decoder | A76 cold / cold p99 / warm | A55 cold / cold p99 / warm |
| --- | --- | --- |
| main before this | 13.38 / 22.90 / 5.48 | 63.19 / 88.26 / 16.79 |
| with the compressed data prefetched | 13.49 / 23.16 / 5.64 | 61.19 / 83.61 / 14.54 |
| and the bit order and the token table's prefetch | 10.43 / 16.67 / 5.63 | 62.40 / 85.31 / 14.72 |

The A76 reads cold 3.0 µs faster and 6.2 µs at p99, the A55 2.2 µs faster warm. On the score's hull
`seqlz-fast-lit` is the best choice from 5.5 to 153 bytes per µs on the PC, from 0.9 to 82 on the big
core, where `seqlz-fast` follows up to 252 and `lzo` is no longer on the hull, and from 0.2 to 16 on the
little core, `seqlz-fast` up to 36. `tools/plot-devices.py`, docs/plots/devices.svg:

![The codecs on the PC and the phone, in the kernel](../plots/devices.svg)

## The A55 again: the write as on 4 October, the decoder's code prefetched for cold reads, not kept

Status: not kept, 2026-10-06. Now: "The matcher without its step back" (15 Oct) removed the backward step at levels 1 and 2, part of the 9.6% the profile counted after a hit; the decoder's code prefetched again on 1 Jan 2027, not kept either ([the decoder](decoder.md#the-decoder-checks-its-room-for-two-sequences-at-once-and-prefetches-in-steps-the-swap-cost-23-lower-in-the-vm-and-53-to-57-on-the-mi-9t-the-same-format-kept)), and on 2 Jan inside the app test, where it costs 5% ([in turns](decoder.md#the-decoders-prefetches-in-turns-inside-the-app-test-on-the-mi-9t-the-one-of-its-tables-saves-5-to-7-of-a-swap-in-one-of-its-code-costs-5-not-kept)).

*With the ratio close to what this design can give, the time on the little core is the larger gap:
per page written `seqlz-fast-lit` takes 57.1 µs on the Mi 9T's A55, `lz4` 43.9, 30% more.* The write
is 36.4 against 27.5 µs of that, the cold read 60.8 against 48.0.

**The write.** `seqlz-bench-interleaved` from `main`, NDK r30 (clang 21), on the A55 with the clock
fixed at 1.8 GHz, the 20 000 pages of phone 10-04, `simpleperf stat` of 6 passes minus 1, median of 3:

| codec | cycles per page | instructions |
| --- | --- | --- |
| `lz4` | 30 032 | 25 095 |
| `seqlz-fast` | 42 298 | 37 870 |
| `seqlz-fast-lit` | 47 776 | 44 189 |

17 700 cycles apart are 9.8 µs, about the 8.9 µs between the writes in zram. `simpleperf record` by
source line, the share of `seqlz-fast-lit`'s compression:

| part | share |
| --- | --- |
| the positions without a match, with the hash | 36% |
| `count()` | 19.5% |
| writing the sequences | 18% |
| `code_literals()` | 13% |
| after a hit: the backward extension, the restart after the match | 9.6% |
| clearing the hash table, `memset` of 8 KiB | 3.6% |

The same picture as on 4 October ("The matcher's table with the bytes, its loop in assembly"), whose C
variants of the loop over the positions all lost against the chain clang makes of it. A page has 643
literals and 163 sequences, a run without a match is 4 positions long. `code_literals()` counts each
literal in all 8 tables at once, a load of the byte, a load of its 8 costs and an add, on every page,
also on the 3 of 4 that stay raw. clang added an add per byte for the address, because the index is
32 bits: with a pointer instead, 380 instructions per page fewer, but the cycles the same, 48 056
against 47 687, median of 5 alternating, the loop waits for its loads. Not kept. Nothing else new to
try here in C.

**The cold read.** In userspace, the same build and pages, `--cold` reads 2 MiB of other data and
flushes the page and the output before each decode, mean over the pages of the median of 3 loops:

| codec | cold | warm | cold - warm |
| --- | --- | --- | --- |
| `lz4` | 9.14 µs | 5.58 µs | 3.56 µs |
| `seqlz-fast` | 13.64 µs | 7.27 µs | 6.37 µs |
| `seqlz-fast-lit` | 15.92 µs | 8.32 µs | 7.60 µs |

In zram the same difference is 36.7 µs for `lz4` and 47.3 µs for `seqlz-fast-lit`, 10.6 µs apart,
where userspace has 4.0. "In the phone's own kernel" above put the gap on the tables and the code that
come from DRAM, and the tables are prefetched since. The code is not: in the kernel module
`seqlz_decode` is 2760 bytes, `decode_literals` 4036, 108 lines of 64 bytes next to the 192 of the
tables. So the decoder's code prefetched like its tables, at the start of `seqlz_decode`. 3 codecs
alternating per round, 6 rounds, mean of each round, paired against `main` in the same round:

| variant | A55 cold | A55 warm | A76 cold |
| --- | --- | --- | --- |
| the first 3 KiB of `seqlz_decode` | -1.66 µs [-4.09, +0.51] | +0.09 to +0.37 µs | +0.40 to +0.78 µs |
| and the 4 KiB of `decode_literals` | -0.94 µs [-3.30, +1.24] | +0.36 to +0.69 µs | +0.87 to +1.36 µs |
| the first 3 KiB, on the A55 only, the modules loaded again | -0.83 µs [-3.20, +1.68] | +0.22 to +0.48 µs | the same |

On the A55 the cold read moves by up to 4 µs between rounds; against that, about 1 µs less is not
clear, while every warm read pays 0.2 to 0.5 µs for the prefetches. On the A76 they only cost. Not
kept. The warm reads are 2.2 µs apart, so most of the 10.6 µs are misses that only a cold page has;
the token table of 4 KiB in "In the phone's own kernel" did not show a clear difference either.

## `zstd` 1.5.7 of a current kernel on the Mi 9T: warm reads 26 to 39% faster than with the phone's own library, `seqlz-3` still ahead in every column

Status: measurement, 2026-12-29. Now: current.

*All numbers of `zstd` on the phone so far are with the library of its Linux 4.14, also those of [`zstd-4k`](#zstd-3-on-the-mi-9t-with-the-tables-zram-gives-it-since-linux-612-670-ms-per-launch-in-the-app-test-seqlz-3-598-seqlz-2-783-with-the-older-ones-a-write-takes-24-times-as-long),
which only has the newer tables. How fast is the one of today? A warm read takes 28.6 µs instead of 38.8 on the A55 and 9.9 instead of 16.1 on the A76. A cold write is slower, by 19% and 3%.* Code: `tools/zram-phone/zstd-page/build-new.sh`.

`zstd-new` is `lib/zstd` of Linux 7.4-rc3 (`4405c18c95d2`) linked into one module for 4.14, called as `backend_zstd.c` does without a dictionary, level 3, `zstd_get_params(3, 4096)`. It is built with `-O3`, as `seqlz` and the phone's own library
are, and the kernel tree builds it with `-O2`. Window, hash and chain log are 12, 13 and 12. The work memory is 90 120 bytes to compress and 95 960 to decompress.

6000 pages of p3, 2 rounds, 29 Dec, A55 at 1804.8 MHz, A76 at 2208 MHz, the memory's clocks at their highest. Every page came back as it was. µs per page with zram's own work, warm / cold, cold is after 2 MiB of other data were read:

| | `lz4` | `seqlz-3` | `zstd-new` | `zstd-4k` |
| --- | ---: | ---: | ---: | ---: |
| write, A55 | 24.44 / 50.97 | 33.53 / 76.15 | 81.93 / 194.15 | 87.36 / 163.05 |
| read, A55 | 8.98 / 25.08 | 13.85 / 36.24 | 28.63 / 61.45 | 38.82 / 68.60 |
| write, A76 | 9.95 / 13.91 | 12.43 / 17.83 | 27.90 / 44.55 | 32.68 / 43.31 |
| read, A76 | 3.67 / 6.14 | 5.12 / 9.90 | 9.88 / 14.85 | 16.09 / 20.86 |

Against `seqlz-3` it takes 2.1 and 1.9 times as long for a warm read and 1.7 and 1.5 times for a cold one, 2.4 and 2.2 times for a warm write, 2.5 for a cold one on both cores.

The rest of the phone is still 4.14, its zram and its memory management. Not measured: `-O2`. [The app test with it](#the-app-test-with-the-same-disksize-for-every-codec-seqlz-3-launches-apps-26-faster-than-lz4-with-34-less-memory-as-fast-as-zstd-157-for-10-less-cpu-time-in-the-kernel).

## The app test with the same disksize for every codec: `seqlz-3` launches apps 26% faster than `lz4` with 34% less memory, as fast as `zstd` 1.5.7 for 10% less CPU time in the kernel

Status: measurement, 2026-12-29. Now: current.

*What is left of [the 20 runs](#the-app-test-with-20-runs-per-codec-60-cold-launches-of-48-with-seqlz-3-114-with-zstd-3-161-with-seqlz-2-439-with-lz4) when no codec gets its own disksize and `zstd` is the one of a current kernel? Against `lz4` a clear lead: 636 ms per launch instead of 855, with 513 instead of 768 MiB for zram, faster in 7 of 7
repetitions (p = 0.017). Against [`zstd` 1.5.7](#zstd-157-of-a-current-kernel-on-the-mi-9t-warm-reads-26-to-39-faster-than-with-the-phones-own-library-seqlz-3-still-ahead-in-every-column) none in the launch time: 636 and 642 ms, p = 0.65. `seqlz-3` takes 10% less CPU time in the kernel there, in 7 of 7 repetitions. The three levels launch equally fast. The old test had 44 cold launches of 48 with `lz4` and 6 with
`seqlz-3`; now it is 3.9 and 0.1, because the swap no longer fills up.* Code: `tools/phone-apps/` at `4c5c34a`.

**Setup.** [The steadier test](measuring.md#the-app-test-steadier-the-mean-launch-moves-by-34-to-55-between-runs-of-a-codec-instead-of-89-kept): Mi 9T, 24 apps, 3 rounds, rounds 2 and 3 count, 48 launches, offline, 2304 MiB locked, 5 GiB of disksize for every codec, 7 runs per codec in turns, 10:25 to 20:57 on 29 Dec. The rules were written down before. 4
repetitions were planned, 3 more were decided after 14 of the first 20 runs, because 4 could not tell `seqlz-3` and `zstd` apart. One run of `lz4` was spoiled and repeated. Means, and the range for the launch:

| | `lz4` | `seqlz-1` | `seqlz-2` | `seqlz-3` | `zstd` 1.5.7 |
| --- | ---: | ---: | ---: | ---: | ---: |
| all launches, mean | 855 ms | 637 ms | 644 ms | 636 ms | 642 ms |
| range of the runs | 751-994 | 595-664 | 592-695 | 590-685 | 599-672 |
| all launches, median | 656 ms | 564 ms | 559 ms | 558 ms | 581 ms |
| waiting for memory per launch (PSI) | 168 ms | 109 ms | 115 ms | 119 ms | 131 ms |
| zram's `mem_used` at the end | 768 MiB | 579 MiB | 559 MiB | 513 MiB | 516 MiB |
| CPU time in the kernel | 812 s | 730 s | 711 s | 690 s | 768 s |
| `kswapd` CPU | 209 s | 170 s | 163 s | 161 s | 186 s |
| cold launches of 48 | 3.9 | 0.1 | 0.4 | 0.1 | 0.7 |

| `seqlz-3` against | difference in the mean launch, 95% | faster in | p, in brackets within the repetitions |
| --- | ---: | ---: | ---: |
| `lz4` | -219 ms (-279 to -168) | 7 of 7 | <0.001 (0.017) |
| `zstd` 1.5.7 | -6 ms (-29 to +18) | 3 of 7 | 0.76 (0.65) |

After the planned 4 repetitions `seqlz-3` was 22 ms ahead of `zstd`, the 3 more took that away.

**Why the lead over `zstd` is gone.** `zstd` 1.5.7 reads a warm page 26% to 39% faster than the library of 4.14, and it has the small tables since 6.12. `seqlz-3` still takes 40% to 67% of its time per page. But the phone swaps only about 4000 pages per second here,
and `kswapd` frees 97% to 99% of the memory in the background, so little of the codec's time is in a launch ([where the CPU time goes](#where-the-cpu-time-goes-in-the-app-test-with-zstd-157-the-codec-is-10-of-it-finding-the-pages-to-swap-out-12)). [A search server and a browser](score.md#a-search-server-and-a-browser-short-of-memory-seqlz-2-16-to-27-faster-than-lz4-lzo-rle-and-zstd-3-at-the-tight-size-4-to-26-at-the-moderate-one) swap 30 to 40 times as much, and there `zstd` takes 12% to 36% more time than `seqlz-2`.

Not measured: `lzo-rle`, which is zram's default and not in this kernel; apps kept when the swap is full; another phone.

## The Mi 9T without its big cores: `seqlz-3` launches apps 7% faster than `zstd` 1.5.7 and waits 26% less for memory

Status: measurement, 2026-12-30. Now: current.

*Is the codec more important on a slower phone? Yes. With only the six A55 the mean launch takes 807 ms with `seqlz-3` and 866 with `zstd` 1.5.7, and `seqlz-3` is faster in 6 of 6 repetitions (p = 0.030). [With all cores](#the-app-test-with-the-same-disksize-for-every-codec-seqlz-3-launches-apps-26-faster-than-lz4-with-34-less-memory-as-fast-as-zstd-157-for-10-less-cpu-time-in-the-kernel) the two are equal.* Code: `LITTLE=1
tools/phone-apps/run.sh`.

**Setup** as with all cores, but `cpu6` and `cpu7`, the two A76, are off, 6 repetitions of the two codecs in turns, 23 h to 6 h on 29 and 30 Dec, a run of [the power test](#energy-per-page-on-the-mi-9t-zstd-157-takes-20-to-25-times-that-of-seqlz-3-the-whole-phone-in-the-app-test-2-more-within-the-noise) after each. The question, the number of runs and the primary number, the mean launch, were written down before.
MIUI's `mi_thermald` switches the cores on again with every app that starts. So it gets a dummy file for the switches, and every run logs the cores that are on. The first run was before that and does not count.

| mean of 6 runs | `seqlz-3` | `zstd` 1.5.7 | difference, 95% | less in | p within the repetitions |
| --- | ---: | ---: | ---: | ---: | ---: |
| all launches, mean | 807 ms | 866 ms | -59 ms (-88 to -31) | 6 of 6 | 0.030 |
| all launches, median | 679 ms | 740 ms | -61 ms (-83 to -40) | 6 of 6 | 0.033 |
| waiting for memory per launch (PSI) | 199 ms | 267 ms | -68 ms (-95 to -42) | 6 of 6 | 0.034 |
| `kswapd` CPU | 273 s | 342 s | -70 s (-85 to -57) | 6 of 6 | 0.032 |
| zram's `mem_used` at the end | 483 MiB | 522 MiB | -39 MiB | 6 of 6 | |
| cold launches of 48 | 1.7 | 0.8 | +0.8 (0 to 1.7) | 1 of 6 | 0.25 |

With 6 repetitions 0.031 is the smallest p there is. Without the A76 `kswapd` can't keep up as well: in rounds 2 and 3 the apps had to free 11.9% of the memory themselves with `zstd` and 7.3% with `seqlz-3`, against 3.0% and 1.4% with all cores. Then a launch waits for the codec.

It is not a cheap phone, which would have slower storage and less memory as well. Not measured: `lz4` and the other levels there.

## Energy per page on the Mi 9T: `zstd` 1.5.7 takes 2.0 to 2.5 times that of `seqlz-3`, the whole phone in the app test 2% more, within the noise

Status: measurement, 2026-12-30. Now: current.

*Does the faster codec save battery? Per page a lot, for the phone too little to measure. In a loop on one core a million pages written take 13 to 15 J with `seqlz-3` and 33 to 34 J with `zstd` 1.5.7. In the app test the phone draws 1.63 W with `seqlz-3` and 1.66 W with `zstd`, which is 2% less, but only in 3 of 6
repetitions (p = 0.38).* Code: `tools/zram-phone/energy/`, `POWER=1 tools/phone-apps/run.sh`, `tools/phone-apps/power.py`.

**Setup.** Mi 9T, charging paused with `input_suspend`, current times voltage of the battery's gauge. For the pages `zloop` writes or reads 4000 pages of p3 over and over for 20 s, in calls of 128 KiB, on one core at its highest clock, 3 rounds, 29 Dec. What the phone draws at rest with the screen on, 0.47 W, is taken off.
J per million pages:

| | `lz4` | `seqlz-1` | `seqlz-2` | `seqlz-3` | `zstd` 1.5.7 |
| --- | ---: | ---: | ---: | ---: | ---: |
| write, A55 | 12.3 | 12.1 | 11.6 | 13.1 | 32.5 |
| write, A76 | 12.2 | 12.4 | 13.2 | 15.2 | 33.6 |
| read, A55 | 3.6 | 3.6 | 4.1 | 5.3 | 10.4 |
| read, A76 | 4.3 | 4.0 | 4.6 | 5.3 | 11.2 |

The power is about the same for all codecs, so the energy follows the time. On the A55 the first round is up to 60% above the other two, for `lz4`; the A76's rounds are within 10%.

For the whole phone the app test ran as [with all cores](#the-app-test-with-the-same-disksize-for-every-codec-seqlz-3-launches-apps-26-faster-than-lz4-with-34-less-memory-as-fast-as-zstd-157-for-10-less-cpu-time-in-the-kernel), 6 repetitions of the two codecs in turns with the runs without the big cores. Energy of rounds 2 and 3, 505 to 521 s: 833 J with `seqlz-3` and 850 with `zstd`, -2.1%, less in 4 of 6, p = 0.34. The runs of one codec differ by up to 16%. From the energy per page
1.5% to 2.5% were to be expected.

Not measured: `lz4` in the app test; the gauge against a power meter.

## Where the CPU time goes in the app test with `zstd` 1.5.7: the codec is 10% of it, finding the pages to swap out 12%

Status: measurement, 2026-12-29. Now: current.

*`seqlz-3` takes half the time of `zstd` per page. Why does the phone gain so little from it? Because compressing and decompressing are 10% of the CPU time, also with the slower `zstd` 1.5.7. A codec that takes no time at all would save 10%, `seqlz-3` about 5%.* Code: not in the tree, below.

One run of the app test with all cores, `simpleperf record -a -e cpu-cycles -f 300 -g` over rounds 2 and 3, 1 060 206 samples, sorted by the kernel functions in their call chains. Share of the busy cycles, without idle and without the profiler, which added 13%:

| | share |
| --- | ---: |
| apps and Android, outside the kernel | 44.4% |
| the rest of the kernel, system calls and storage | 22.5% |
| `kswapd` without the codec, mostly finding pages that were not used | 9.9% |
| page faults without swap | 7.3% |
| the codec: compression | 6.9% |
| the codec: decompression | 2.7% |
| apps that free memory themselves, without the codec | 2.5% |
| the idle task and interrupts | 2.0% |
| zram and zsmalloc without the codec | 1.1% |
| swap-in faults without zram | 0.7% |

76% of the compression's cycles are on the A76, 13% of the decompression's. Finding the pages costs more than compressing them, `page_vma_mapped_walk()` alone is half of `kswapd`'s part.

It is one run, of `zstd` only, and cycles, not time. The raw samples of a run with `seqlz-3` were lost, its 5% are the share of `zstd` times the ratio of the times per page.

## The Mi 9T's times per page again with `zstd` 1.5.7: `seqlz-3` takes 50% and 48% of its time, 39% of that of the phone's own library

Status: measurement, 2026-12-30. Now: again on 1 Jan 2027 with a faster seqlz ([1st January](score.md#the-numbers-again-on-1st-january-2027-seqlz-2-stores-28-less-than-lz4-in-3-more-time-in-the-vm-seqlz-1-is-smaller-and-faster-than-lz4)); the chart of this day is `docs/plots/levels-phone-2026-12-30.svg`.

*The chart of `docs/why.md` had the `zstd` of the phone's Linux 4.14 ([22nd December](level3.md#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)), and [1.5.7 is faster](#zstd-157-of-a-current-kernel-on-the-mi-9t-warm-reads-26-to-39-faster-than-with-the-phones-own-library-seqlz-3-still-ahead-in-every-column). Again with that one and all levels in one run: per page
written `seqlz-3` takes 20.21 µs on the A76 and 63.65 on the A55, `zstd` 1.5.7 40.20 and 131.37. So half of its time, not 39%. The other codecs are within 2.6% of 22nd December.* Code: `src/` of `main` at `370d949`; charts
`docs/plots/levels-phone.svg` and, of 22nd December, `docs/plots/levels-phone-2026-12-22.svg`.

The 19 775 pages of p3 (`p3-sample20000-nosame`), `BUS=1`, 5 rounds, each codec once in every place, A76 at 2208 MHz, A55 at 1804.8, every run held its clock. `zstd` 3 is [`zstd-new`](#zstd-157-of-a-current-kernel-on-the-mi-9t-warm-reads-26-to-39-faster-than-with-the-phones-own-library-seqlz-3-still-ahead-in-every-column), `lib/zstd` of 7.4-rc3 with `-O3`.
Means in µs, per page written = `write + 0.73 * cold read`:

| codec | bytes per page | A76 write / warm / cold | A76 per page written | A55 write / warm / cold | A55 per page written |
| --- | ---: | --- | ---: | --- | ---: |
| `lz4` | 1364.0 | 10.01 / 3.60 / 6.37 | 14.66 | 25.22 / 8.78 / 25.09 | 43.54 |
| `seqlz-1` | 1071.1 | 10.08 / 3.91 / 7.63 | 15.65 | 27.56 / 10.14 / 28.77 | 48.56 |
| `seqlz-2` | 994.5 | 10.72 / 4.55 / 8.49 | 16.92 | 29.80 / 12.14 / 33.14 | 53.99 |
| `seqlz-3` | 897.5 | 13.10 / 5.45 / 9.74 | 20.21 | 36.43 / 14.58 / 37.29 | 63.65 |
| `zstd` 3 | 951.4 | 29.22 / 9.90 / 15.04 | 40.20 | 85.73 / 29.04 / 62.52 | 131.37 |

The rounds of a codec differ by up to 0.9 µs on the A76 and 2.0 µs on the A55, most in the cold read. Hull: `lz4`, `seqlz-1`, `seqlz-2`, `seqlz-3` at 296, 60 and 30 bytes per µs on the A76, 58, 14 and 10 on the A55.

Not measured: `lzo-rle`, which the phone's kernel does not have, and a cold write, where `zstd` was [2.5 times as slow as `seqlz-3`](#zstd-157-of-a-current-kernel-on-the-mi-9t-warm-reads-26-to-39-faster-than-with-the-phones-own-library-seqlz-3-still-ahead-in-every-column).

```sh
CODECS="lz4 zstd-new seqlz-main-1 seqlz-main-2 seqlz-main-3" BUS=1 COOL=45 ROUNDS=5 tools/zram-phone/run.sh \
    ~/seqlz-corpus/phone-dump/p3-sample20000-nosame.pages <out> seqlz_main.ko >summary.txt   # lz4 and zstd_new.ko loaded before
tools/plot-levels.py summary.txt sizes-p3.txt docs/plots/levels-phone.svg   # sizes-p3.txt as on 22 Dec; the script is in the tag three-levels
```
