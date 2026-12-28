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

Status: method, 2026-10-10. Now: current.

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
