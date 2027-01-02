# Explored designs: how to measure

The entries of one area of the [catalog](../explored-designs.md#catalog). How to read and add them:
[explored-designs.md](../explored-designs.md).

## How the numbers are measured

Status: method, 2026-09-23. Now: Codecs are now judged in the kernel VM and on the phone (docs/measuring.md); 'The harness on the PC: a codec's times depend' and 'Less noise on the phone' add later rules.

All numbers here are from the first zram dump of the development machine (`plan.md` Phase 1): 460 923
pages swapped out by a Fedora desktop, 5684 of them same-filled and skipped, 455 239 measured. Ryzen 9
7950X, one core pinned, `powersave` governor, so the frequency is not fixed. Every codec is built with
the kernel's compiler flags (`cmake/kernel_codecs.cmake`), the candidates with `lz4`'s `-O3`.

Two benchmarks, and a few rules that came from getting it wrong first:

* **Fast:** `tools/quick-bench.sh build <corpus> <out> lz4,<candidates>`, 91s for five codecs. The
  zsmalloc cost comes from the whole corpus without timing (`--no-timing`), so it is exact. Latency
  comes from a fixed random sample of 20 000 pages (`seqlz-sample-corpus`), interleaved, in 5
  separate processes.
* **Full:** `seqlz-bench-interleaved` on the whole corpus, 89s for six codecs. Only to confirm a
  result that goes into this file or `plan.md`. The fast one agreed with it within 2% to 4% for five
  of six codecs; for `spike-slots` the fast one said 1800 ns cold p99, the full one 2000 ns. So a
  difference below about 300 ns needs the full run.
* **Interleaved, always.** Separate runs drifted by 6%, as much as the effects measured.
  `run_interleaved` runs every codec once per repetition on the same page, in rotating order.
* **Reverse the codec order** when a difference is below about 200 ns. All codecs are in one binary
  and the code layout of one shifts the others: `shuffle-lz4` against `lz4` was +380 ns in one order
  and +210 ns in the other.
* **Buffers aligned like the kernel.** The output page is page aligned, allocations of a page or more
  too, and the compressed data starts at a different offset for every page, like zsmalloc objects.
  With 64-byte aligned buffers the difference of `shuffle-lz4` to `lz4` moved from +390 to -110 ns
  between two builds that only differed in how the corpus was allocated.
* **Nothing else runs on the machine while a benchmark times.** A build or a test run during a
  benchmark gave numbers that the next clean run did not reproduce.
* **Fixed clock, compressions apart from decompressions, and several processes.** Cold latency was
  the hard part; warm latency and compression time were always stable to 1% or 2%. Three causes,
  found one after the other:
  * The clock. With boost on, warm decoding ran at 5.3 GHz every time, but the cold numbers of two
    identical runs differed by up to 520 ns. With CPU 2 fixed at 4.5 GHz and boost off, identical
    runs agreed within 10 to 80 ns. Counting cycles (APERF via `rdpru`) instead of time did not help:
    the time spent waiting for DRAM counts more cycles at a higher clock.
  * The other codecs in the run. With `lz4hc` in a run, `lzo-rle` against `lz4` moved from -100 to
    +200 ns. `lz4hc` touches a 256 KiB workspace when it compresses, and that ran right before the
    next codec's decompression. Now every repetition first times all compressions, then all
    decompressions; `lzo-rle` against `lz4` was then -50 to -110 ns with and without `lz4hc`.
  * The process. Five identical runs gave `zstd -1` against `lz4` +2390, +4620, +2300, +1800 and
    +2490 ns, while each run's own confidence interval was about ±80 ns. It only covers which pages
    were sampled, not e.g. which physical pages the buffers got. So `tools/quick-bench.sh` runs the
    latency in 5 processes and shows the median and the smallest and largest difference.

  Every benchmark prints the frequency range and boost state, a table needs min equal to max and
  boost off. The commands for that are in [`measuring.md`](../measuring.md#fix-the-clock-first).

The latencies in the sections on the word model, byte shuffle and base + delta were measured before
these three fixes, with boost on and one process. Their differences to `lz4` can be off by a few
hundred ns; the Σ zsmalloc cost is exact in every section.

## zram's memory against the model: exact on a new device, Σ zsmalloc cost 0.35 to 0.47% below it

Status: kept, 2026-10-08. Now: current.

*The gate of [plan.md Phase 5](../plan.md#phase-5-kernel-port-and-validation-in-a-vm-16-weeks) asks
whether `mm_stat` in the VM confirms the userspace prediction within 2%. It does: after writing all
pages of a dump to a new zram device, `mem_used_total` is exactly what the model gives for a new
pool, to the byte, for `lz4` and both seqlz levels. The sum of the per-page costs, the score's
memory, is 0.35 to 0.47% below it.* Kept, as `zsmalloc_model::fresh_pool_bytes()`.

The per-page cost of the model, `cost()`, spreads each zspage's tail over its objects, so it has no
partly filled zspage. A new device has one in every class it uses: per class, zsmalloc takes as many
whole zspages as the class's objects need, the last one partly filled. `fresh_pool_bytes()` counts
that, and `seqlz-bench-*` prints it as `zsmalloc new device`. Without frees there is no
fragmentation, so on a new device it is the whole story.

`tools/kernel-port/stress.sh`, phase 1: the kernel's own seqlz (`tools/kernel-port/`, kernel
`986c24e0fe44` with KASAN and lockdep), every page written to a new device with `O_DIRECT`,
`mem_used_total` from `mm_stat` right after, bytes:

| pages | zram | `mem_used_total` | model, new device | Σ zsmalloc cost |
| --- | --- | ---: | ---: | ---: |
| 20 000, the second phone dump's sample | `lz4` | 25 825 280 | 25 825 280 | 24 665 262, -4.5% |
| | `seqlz` level 1 | 19 820 544 | 19 820 544 | 18 808 935, -5.1% |
| | `seqlz` level 2 | 18 890 752 | 18 890 752 | 17 756 217, -6.0% |
| 267 269, the whole second phone dump | `lz4` | 330 706 944 | 330 706 944 | 329 558 036, -0.35% |
| | `seqlz` level 1 | 252 211 200 | 252 211 200 | 251 043 035, -0.46% |
| | `seqlz` level 2 | 238 022 656 | 238 022 656 | 236 933 698, -0.46% |

The partly filled zspages are about 1.1 MB per device, nearly the same for every codec, so on 20 000
pages they are 4.5 to 6% and on the whole dump below 0.5%. The score's comparisons between codecs are
not changed by them. Under churn it is different. At the end of each 15 minutes of swap thrash in the
same runs, 8.6 to 8.8 million pages swapped out, the workers had exited and 953 pages were left in
zram: 3.9 MB, compressed to 2.2 to 2.5 MB, held in 6.1 to 6.5 MB of zsmalloc, after a peak of 338 to
358 MB and 186 335 to 267 113 pages compacted. That is fragmentation, which a model of sizes can't
predict; [plan.md §3.1](../plan.md#31-zram-does-not-pay-for-bytes-it-pays-for-zsmalloc-size-classes)
has how large it got on the development machine.

## The harness on the PC: a codec's times depend on the other codecs in the run, not found why

Status: method, 2026-10-05. Now: "The compressor into a buffer of any size" (8 Oct) saw the same effect in one zramphone process, up to 1 µs, gone with one codec per process; rule in docs/measuring.md.

*`seqlz-bench-interleaved` gave `seqlz-fast-lit` faster writes than `seqlz-fast`, which does less.*
Ryzen 9 7950X, CPU 2 at a fixed 4.5 GHz, boost off, the 2000 page sample of the first dump, means in µs:

| run | `lz4` write | `lz4` cold read |
| --- | --- | --- |
| alone | 2.64 | 1.64 |
| 5 instances of `lz4` in one run | 2.56 to 2.59 | 1.08 to 1.10 |
| with `lzo-rle` / `seqlz-fast` | 2.88 / 2.86 | 1.52 / 1.49 |
| with `zstd`, either order | 3.27 to 3.30 | 1.51 to 1.54 |
| with all five, 20 000 pages | 3.65 | 1.13 |

Writes get slower when another codec runs between them, on every page, the more the larger the other
one's code and data, `zstd` most; another instance of the same codec costs nothing. `seqlz-fast` wrote
in 2.73 alone, 3.16 with `lz4`, 4.08 with `zstd` and 4.21 with all five, `seqlz-fast-lit` in 3.22
alone and 3.39 with all five, where it always came right after `seqlz-fast` and its matcher. Cold
reads are slowest alone and fastest with five codecs taking turns. Each of these changed nothing, so
none is kept:

* the compressions into one buffer of two pages, as zram's per-CPU buffer, instead of the slot the
  cold decompressions flush;
* the compressions codec by codec over the 16 pages of a block, instead of codec after codec on the
  same page;
* the page flushed from the cache before every compression, as a page that is swapped out is not in
  it;
* one compression untimed before each codec's 16, so that it does not start cold;
* the output page flushed after each cold decompression instead of right before the next one.

That a warm-up page does not help and the slower writes are spread over all pages points at the branch
predictors rather than the caches, not measured. Until it is found, the harness is for sizes, and for
times only within one codec, e.g. an A/B of two builds of the same codec; between codecs the kernel
VM and zramphone in the phone's kernel gave orders that hold. The phone's harness tables above did not
show such a reversal, but may have the same effect.

## Less noise on the phone: one codec per process and the memory's clocks fixed

Status: method, 2026-10-08. Now: current; later phone runs use BUS=1 and COOL=45 (e.g. "The matcher without its step back").

*#130 listed what moved the Mi 9T's numbers: the A55's times by up to 3.6 µs between rounds, two copies
of the same code by 0.66 µs on the A76. Most of it was the setup.* With every codec alone in its own
zramphone process, the writes of 3 rounds spread by at most 0.56 µs on the A55 and 0.19 µs on the A76.
With the memory's clocks fixed as well, by at most 0.11 and 0.06 µs. Stopping Android added nothing.
Code: `tools/zram-phone/`, `run.sh` and `summary.py`.

zramphone in the phone's 4.14 kernel, 20 000 pages of the second phone dump, the A55 at 1.80 GHz and the
A76 at 2.21 GHz, one module of `main` before #129 (`ma`) and `lz4`, 3 rounds, each codec alone, in turns.
The range over the rounds, max minus min, of the means in µs, write / warm read / cold read:

| setting | A55, `lz4` | A55, `seqlz-fast-lit` | A76, `lz4` | A76, `seqlz-fast-lit` |
| --- | --- | --- | --- | --- |
| core clocks fixed | 0.07 / 0.11 / 1.65 | 0.35 / 0.54 / 1.51 | 0.15 / 0.08 / 0.47 | 0.19 / 0.09 / 0.36 |
| and `BUS=1` | 0.11 / 0.01 / 0.55 | 0.04 / 0.09 / 0.61 | 0.03 / 0.05 / 0.31 | 0.03 / 0.04 / 0.11 |
| and `STOP=1` | 0.09 / 0.06 / 0.91 | 0.12 / 0.03 / 0.65 | 0.03 / 0.02 / 0.52 | 0.07 / 0.02 / 0.19 |

**`BUS=1`** puts the memory's devfreq devices on `performance`, which holds them at their highest
frequency: the L3 of each cluster at 1459 MHz, the LLCC and the DDR bandwidth votes at their top. Before,
their governors (`mem_latency`, `bw_hwmon`, `compute`) moved them with the load; between two runs the
big cluster's L3 sat at 300 MHz. It also changes the A55's numbers, not only their spread: its cold
reads take 25.5 instead of 43.5 µs for `lz4` and 32.9 instead of 56.6 µs for `seqlz-fast-lit`, its writes
24.2 instead of 26.4 µs for `lz4`. With one busy core on the small cluster, the governors keep the
memory slow. The A76 barely changes. So `BUS=1` is for choosing between variants of seqlz; the numbers
against `lz4` that a user would see are the ones without it.

**`STOP=1`** stops Android with `stop` and starts it again at the end. Beyond `BUS=1` the ranges stayed
the same, some smaller, some larger. Not kept as a default: the phone has no UI meanwhile.

**Heat.** With `BUS=1`, 42 runs in a row heated the clusters from 40 to 69 C, and the kernel's thermal
limit held the A76 at 1843 MHz instead of 2208 MHz for 6 runs, which made them 1 to 2 µs slower.
`run.sh` now waits before every run until both clusters are below `COOL`, 45 C by default, and
`summary.py` leaves out a run whose core was not at its clock before or after it.

**Code placement.** Two copies of the same code under two names, `ma` and `mb`, show what the place of
a module costs. `BUS=1`, `COOL=45`, the clusters at 36 to 44 C, 3 rounds, together with #129 (`nb`), means in
µs:

| | `ma` | `mb` | `nb` |
| --- | ---: | ---: | ---: |
| A55, `seqlz-fast` write / cold read | 28.85 / 30.05 | 28.92 / 29.66 | 29.00 / 29.79 |
| A55, `seqlz-fast-lit` write / cold read | 31.79 / 32.64 | 31.72 / 32.12 | 32.08 / 32.57 |
| A76, `seqlz-fast` write / cold read | 11.05 / 6.89 | 10.83 / 7.07 | 10.92 / 7.40 |
| A76, `seqlz-fast-lit` write / cold read | 11.98 / 7.65 | 11.82 / 7.82 | 11.91 / 7.80 |

The copies differ by 0.07 µs in the writes on the A55 and by 0.16 to 0.22 µs on the A76, and by 0.17
to 0.52 µs in the cold reads. A difference between two variants below that does not count. #129 is
within it on the A76, and 0.3 µs slower on the A55 for `seqlz-fast-lit`, about the copies' difference in
the cold reads but four times theirs in the writes.

**Counts.** `COUNTS=1` adds the kernel instructions of each run from `simpleperf`, writes and reads of
all pages together. They move by at most 15 per page on the A76 and 600 on the A55 between two rounds,
out of 335 000. #129 executes 3800 more per page, 1.1%, which the times alone could not tell from the
noise: on the A76 its writes take 0.05 µs longer, on the in-order A55 0.17 µs, 0.6%. That is the check
before every sequence and the copy of the bitstream at the end.

The app test's spread, the last item of #130, is in
[the next section](#the-app-tests-spread-zrams-memory-moves-by-2-to-3-between-runs-cold-launches-by-51-to-173).

## The app test's spread: zram's memory moves by 2 to 3% between runs, cold launches by 51 to 173%

Status: method, 2026-10-10. Now: superseded by [the steadier app test](#the-app-test-steadier-the-mean-launch-moves-by-34-to-55-between-runs-of-a-codec-instead-of-89-kept) of 29 Dec, which has a process limit that holds and no full swap; the mean launch counts first now, not zram's memory.

*#130 asked if cold launches, `pswpin` and zram's memory spread less between runs than the launch
times, and if so, to report them first. zram's memory and `pswpin` do, cold launches do not.* In 5
series of `tools/phone-apps/` on the Mi 9T, 64 runs, zram's memory moved by 2.3 to 3.3% between runs of
one codec and told the codecs apart in every series. Cold launches moved by 51 to 173%. Launch times
moved by 3 to 11% and told the codecs apart only with 6 runs per codec. Two runs of 9th October were
spoiled by the setup and not by the codec, `run.sh` now repeats such a run. Code:
`tools/phone-apps/analyze.py` and `run.sh`.

**How the spread is counted.** Per series and number: the standard deviation of a codec's runs around
the codec's mean, pooled over the codecs, in % of the mean, and F, the variance between the codecs'
means against the variance within, as in a one-way ANOVA. Chance alone gives an F above the last column
in 1 of 20 series of that size. `analyze.py` prints both now. Each cell is spread / F, the runs after
round 1, 2.5 GiB of disksize unless the same RAM is given:

| series | codecs, runs each | zram's memory | kswapd CPU | `pswpin` | median launch | cold launches | F, 1 in 20 |
| --- | --- | --- | --- | --- | --- | --- | ---: |
| C, 4th October | 5, 3 | 2.3% / 189 | 5.4% / 34 | 2.1% / 8.6 | 5.9% / 0.9 | 51% / 4.9 | 3.5 |
| D, 4th October, the same RAM | 5, 3 | 3.3% / 11 | 7.1% / 20 | 4.8% / 9.1 | 6.9% / 5.8 | 78% / 13 | 3.6 |
| E, 5th October | `seqlz-fast` and `-lit`, 5 | 2.9% / 12.5 | 4.9% / 0.2 | 3.1% / 0.0 | 10.8% / 1.5 | 73% / 0.8 | 5.3 |
| F, 9th October | `lz4`, `seqlz-fast-lit`, `zstd`, 3 | 2.3% / 209 | 4.9% / 67 | 2.7% / 3.8 | 5.8% / 1.7 | 76% / 9.8 | 6.9 |
| G, the night after | the same, 6 | 3.3% / 321 | 3.5% / 265 | 1.6% / 75 | 3.5% / 12.9 | 173% / 4.3 | 3.7 |

D has one run less, F two: they were spoiled, see below.

**zram's memory** told the codecs apart in every series, also the two `seqlz` variants in E, and is what
the test is for. **kswapd's CPU time** does where the codecs compress at a different cost: `zstd` took
183 to 207 s per run, the others 124 to 160 s; between `seqlz-fast` and `seqlz-fast-lit` it is the same.
**`pswpin`** spread least, 1.6 to 4.8%, but the codecs differ by little in it, so it counts only with
more runs, as in G.

**Launch times** need more runs. With 3 to 5 runs per codec, in C, E and F, none of the medians and means
told the codecs apart; in D, where `lz4` lost apps, the mean of all launches did. With 6 runs in G all of
them did: the median of all launches was 458 ms for `lz4`, 420 for `seqlz-fast-lit`, 461 for `zstd`. G
also spread less than F, 2.7 to 3.7% instead of 4.3 to 7.6%; it ran at night and had no spoiled run, so
the repeat in `run.sh` had no part in it. Why the night spread less is not known.

**Cold launches** are counts of a few per run and move with anything that kills an app. In G, all runs
clean, `lz4` had 2, 4, 1, 6, 13 and 0. They tell codecs apart only where one codec loses apps in most
runs and another in none: in D `lz4` had 11 to 23 per run and `seqlz-fast`, `seqlz-fast-lit` and `zstd`
none in 9 runs, in G `lz4` 26 in 6 runs against 3 and 0. Without the spoiled runs, `lz4` had 4 to 10
per run with 2.5 GiB on 4th October and 0 to 13 on 9th October and the night after, so the data shows no
shift between days, but two days are too few to rule one out.

**Spoiled runs.** On 9th October two runs had 37 and 18 cold launches where the other runs of their
codec had 0 to 8. In the one, Android's flag sync set the limit on cached processes from 96 back to 32
twice in round 2, and Android killed down to 32 before `swapbench.sh` set it again; in the other, a
YouTube launch hung for 30 s in round 2. A reset in round 1 is harmless, round 1 is not counted, and
every run had one. Android 11 has no way to stop the sync: `device_config` has no command for it, and
`am` none to set the limit. So `run.sh` repeats a spoiled run once and keeps it as
`<rep>-<algo>-spoiled`, and `analyze.py` leaves a spoiled run out. Of the runs before, one in D was
spoiled, by a hung launch; none in C, E and G.

`analyze.py` now prints zram's memory, `pswpin` and kswapd's CPU time first. Launch times count with 6
runs per codec, cold launches only as the sum of a series run in one day with the codecs in turns, never
against another series. All of this is one phone with Android 11 and one set of 25 apps. Chrome opens
BBC News and The Verge in round 1, whose pages change by the day; what that adds to the spread between
days is not measured.

## The app test, steadier: the mean launch moves by 3.4 to 5.5% between runs of a codec instead of 8.9%, kept

Status: kept, 2026-12-29. Now: current.

*Why did the app test's mean launch time move by 9 to 26% between runs of the same codec? Because of the apps that `lmkd` killed. The disksize filled up, and below 10% of free swap `lmkd` starts to kill, so small
differences decided between no kill and many. With a disksize that does not fill up, flight mode, and a process limit that Android can't set back, it is 3.4% in one series and 5.5% in the next. `lz4` still moves by 11.4%.* Code: `tools/phone-apps/`.

**What was wrong.** 163 runs of five series, 23 to 28 Dec, the runs of `seqlz` and `zstd` that count:

| series | runs | spread of the mean launch between runs of a codec | r with the cold launches |
| --- | ---: | ---: | ---: |
| 10 runs, 1536 MiB locked | 40 | 205 ms | 0.93 |
| 10 more | 40 | 109 ms | 0.95 |
| 1280 MiB locked | 24 | 81 ms | 0.92 |
| `zstd` with the tables of 6.12 | 24 | 87 ms | 0.95 |
| level 4, 1792 MiB locked | 35 | 66 ms | 0.48 |

The single launches alone would give 54 to 85 ms. The rest is the run, and in four of the five series it is the cold launches.

* **The swap was full.** Each codec had its own disksize, scaled to the same RAM. In the last series most of `lmkd`'s messages late in a run have 7 to 19% of it free, and `lmkd`'s limit is 10%, `ro.lmk.swap_free_low_percentage`. The few
  of its kill lines that were left in the log all say "low watermark is breached and swap is low".
* **Android killed by count.** The flag `max_cached_processes` was set back in round 1 of all 163 runs, and Android killed about 6 of the 25 apps each time, for having too many empty processes. How early that came
  does not explain the spread, r is -0.53 to 0.24.

**What changed.**

* The process limit is set with `setProcessLimit()`, which a flag sync does not touch. The entry above says that Android 11 has no way to do that. It does: `service call activity 43 i32 200`.
* 5 GiB of disksize for every codec instead of one each, so the codec is the only thing that differs. A better ratio shows up as RAM that is left for the apps.
* Flight mode. In 11 runs on 24 Dec the ones offline had 0 to 5 cold launches, the ones online 1 to 13.
* The start waits until the CPU is 80% idle, at least 100 s after boot. Google TV is out, `am` never gave a time for it, so there are 24 apps.
* New numbers per run: the time a launch waits for memory (PSI, `waited`), all of `lmkd`'s kills with their reason, and the kernel's CPU time on all cores (`sys`). Not the time of the apps, which moves by far more than a codec can cause.

**Result.** Mi 9T, 29 Dec, 05:04 to 10:19, 2304 MiB locked, the module of `33b69a3` for level 3, a test build of a denser level 4, `zstd-4k` with the library of 4.14, 6 runs each in turns, the rules written down before. No
run was spoiled. Against the series of 27 Dec with the same three codecs:

| spread between runs of a codec | 27 Dec, 35 runs | 29 Dec, 18 runs |
| --- | ---: | ---: |
| mean launch | 8.9% | 3.4% |
| median launch | 7.6% | 5.8% |
| `kswapd` CPU time | 6.1% | 3.7% |
| zram's memory | 3.1% | 2.3% |
| cold launches per run | 5.3 | 0.1 |

The next series was less steady, 29 Dec, 10:25 to 20:57, the same setup, 7 runs each of `lz4`, the three levels and `zstd` 1.5.7:

| codec | mean launch, range of the 7 runs | spread | cold launches per run |
| --- | ---: | ---: | ---: |
| `lz4` | 751 to 994 ms | 11.4% | 3.9 |
| `seqlz-1` | 595 to 664 ms | 3.9% | 0.1 |
| `seqlz-2` | 592 to 695 ms | 6.8% | 0.4 |
| `seqlz-3` | 590 to 685 ms | 6.4% | 0.1 |
| `zstd` 1.5.7 | 599 to 672 ms | 4.0% | 0.7 |

Without `lz4` that is 5.5%. `lz4` still has cold launches, and they still move its mean. One of its runs was spoiled and repeated, Android had set the process limit back in round 2.

So the same certainty needs a seventh to two fifths of the runs. In the first series the mean launch of `seqlz-3` was 608 ms and that of `zstd-4k` 675, `seqlz-3` was faster in 6 of 6 repetitions, p = 0.002, or 0.032 within the repetitions. On 27 Dec 12
repetitions gave 742 and 776.

**1536 and 1792 MiB locked** gave 453 and 478 ms with `seqlz-3`, one run each, so there is less to tell the codecs apart. At 2304 MiB `lmkd` kills 5 to 15 processes per run, almost all of them in the background, because the file cache is
thrashing.

Cold launches no longer tell `seqlz` and `zstd` apart, there are almost none. How many apps a codec keeps open is a different test, and with a full swap it depends on the disksize as much as on the codec. The absolute times can't be compared with older
series. One phone, Android 11, one set of apps. Not measured: which of the changes does how much; the launch content without the network against the one with it.

## The pages zram's codec gets on the Mi 9T, sampled in the app test: those read back take 3% more than those written, and 29% are read by the Java heap's garbage collector

Status: measurement, 2026-12-29. Now: current.

*A dump of the zram device has every page once, no matter how often it is written or read. What does the codec really get? `cap.ko` keeps a uniform sample of the pages it compresses and one of those it decompresses, 20 000 each,
with the thread that asked. The pages read back take 2.7 to 4.6% more memory than the ones written, for every codec, and the order of the codecs is the one of the dumps.* Code: `tools/zram-phone/cap/`, `CAP=<dir>
ALGOS=cap-<codec> tools/phone-apps/run.sh`.

One run of the app test, 29 Dec, 1536 MiB locked, offline, `seqlz-3`, from the first launch to the end: 1 167 050 compressions and 557 360 decompressions. Corpora `phone-cap-2026-12-29-w` and `-r`. zsmalloc cost of the harness in
bytes per page:

| | `lz4` | `seqlz-1` | `seqlz-2` | `seqlz-3` | `zstd` 3 |
| --- | ---: | ---: | ---: | ---: | ---: |
| written | 1350.4 | 1019.3 | 956.1 | 879.3 | 914.0 |
| read back | 1411.9 | 1060.3 | 990.6 | 907.7 | 954.2 |
| dump p3 | 1364.0 | 1071.1 | 994.5 | 897.5 | 951.4 |
| dump p5 | 1328.6 | 1013.8 | 948.4 | 870.2 | 900.6 |

`kswapd` does 96% of the writes. Of the reads 29% are of `HeapTaskDaemon`, ART's garbage collector, which walks over the heap of an app that comes back, 7% of `RenderThread` and 5% of `Profile Saver`. The collector's pages
take 1005 bytes on the phone, the average page read 884.

The times of such a run are not to be used, every page is copied under a lock. The pages can hold passwords and stay out of the repository. One run, offline, 24 apps. Not measured: the same online; tables trained with it.

## The swap cost's bytes without the partly empty zspages, which moved two codecs by up to 1.3% by chance, kept

Status: kept, 2027-01-02. Now: current.

*`swap-cost.py final` took its bytes from zram's `mem_used`. zsmalloc puts pages of about the same size together into blocks, the zspages, and the last one of each size class is partly empty. With 20 000 pages that
is 5% to 7% of the memory, and how much exactly is chance. So a version of `seqlz` that stores 0.6% less came out at 0.2% less on one set and at 0.7% more on another. Now every page counts with its share of a full zspage, and a sample of 20 000 pages gives the same difference as
the whole dump.* Code: `object_bytes()` in `tools/zram-vm/init.c`, `read_vm()` in `tools/swap-cost.py`, `CONFIG_ZSMALLOC_STAT` in `tools/zram-vm/run.sh`.

**How it was found.** Two trial versions of `seqlz` wrote nearly the same number of compressed bytes, 2 per page apart on zram0. zram took 10 bytes per page more for one of them. The second build of `main` in every run cannot show this: it
writes the same blocks, so it gets the same memory to the byte.

Memory per page of one trial version against `main` of 259770a, calculated with the harness's model, same-filled pages left out:

| set | 20 000 pages, `mem_used` | 20 000 pages, full zspages | about 90 000 to 150 000 pages, full zspages |
| --- | ---: | ---: | ---: |
| p3 | -0.34% | -0.52% | -0.51% |
| p5 | +0.72% | -0.55% | |
| phone-mi9t-2026-10-04 | -0.18% | -0.56% | -0.58% |
| zram0 | -1.46% | -1.04% | -1.05% |
| zram0-2026-09-24 | -1.34% | -1.14% | -1.14% |
| zram0-2026-10-22 | -0.84% | -1.21% | |

The bytes count squared, so in the swap cost the error is twice as large.

**How it counts now.** The VM's kernel has `CONFIG_ZSMALLOC_STAT`, and `init.c` reads `/sys/kernel/debug/zsmalloc/zram<n>/classes` after the first run of swap-outs: for each class the objects times the size of a zspage by the objects that fit into one. That is
the kernel's own count, so it works for every codec. It agrees with the model within 0.3 bytes per page on zram0 and p5. `swap-cost.py quick` always had the model's number.

**Older numbers.** The swap costs from 31 Dec to 2 Jan still have the error. Differences below about 2% between codecs with other blocks are not safe there. Where the blocks are the same it does not matter. On zram0 `lz4` now
has 4% fewer bytes and `seqlz` 6%, so its cost is 51.2 instead of 53.2. Compare only costs of the same kind.

Not counted: the holes that freed pages leave in a zram in use. They depend on the order of the writes and frees, and `mem_used` of a new device does not have them either.
