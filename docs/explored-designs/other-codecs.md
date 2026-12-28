# Explored designs: other codecs, baselines, other designs

The entries of one area of the [catalog](../explored-designs.md#catalog). How to read and add them:
[explored-designs.md](../explored-designs.md).

## zstd at every level, in a swap-in: no level stores less in less time than seqlz-fast-lit

Status: measurement, 2026-10-07. Now: Tables of 7 October since replaced ('The tables trained again without the last sequences', 'Offset 2 in 1 bit'); seqlz-3 (kept 15 Oct) is compared with zstd 3 in 'Level 3, a lazy matcher'. Again with today's code in one run on 11 Nov ([all alternatives](score.md#all-alternatives-in-one-run-11th-november-no-zstd-level-stores-less-than-seqlz-2-in-less-time-wkdm-on-the-hull-at-the-fast-end)).

*zram lets `zstd` run at any level, from the fast negative ones to 22, through `algorithm_params`. So is
there a level that beats `seqlz-fast-lit`? Not in a swap-in: every level that stores less takes at least
6.6 µs more per page written, and every faster negative level stores more and is still slower. With
the score's exchange rates `seqlz-fast-lit` is the best choice from 3.2 to 318 bytes per µs on the
first desktop dump and from 5.1 to 342 on the second phone dump.* Code: `tools/zram-vm/init.c` takes
a level as `zstd:5`, `tools/plot-zstd-levels.py` draws it.

![seqlz-fast-lit against zstd at each level, memory against time](../plots/zstd-levels.svg)

VM of `tools/zram-vm/run.sh` at `986c24e0fe44`, gcc 16.2.1, `MODE=swap`, the backend's prefetch,
20 000 pages per dump, CPU 2 at 4.5 GHz, boost off, the tables of 7 October. zram has 8 devices, so two
groups of levels per dump, each with `lz4` and `seqlz-fast-lit`, each group booted twice, in turns.
Bytes per page and µs per page from `seqlz-score`, the means of the boots, first desktop dump /
second phone dump; time per page written is swap-out + 0.34 × swap-in:

| codec | bytes per page | swap-out | swap-in, cold | time per page written |
| --- | ---: | ---: | ---: | ---: |
| `lz4` | 1450.3 / 1291.2 | 6.38 / 5.83 | 3.23 / 3.11 | 7.48 / 6.89 |
| `seqlz-fast-lit` | 1037.5 / 944.5 | 7.51 / 6.71 | 3.74 / 3.51 | 8.78 / 7.90 |
| `zstd` -5 | 1551.9 / 1346.9 | 9.13 / 8.22 | 5.03 / 4.64 | 10.84 / 9.80 |
| `zstd` -3 | 1359.8 / 1193.9 | 9.71 / 8.74 | 5.15 / 4.75 | 11.46 / 10.36 |
| `zstd` -1 | 1148.9 / 1019.2 | 10.23 / 9.23 | 5.33 / 4.86 | 12.04 / 10.88 |
| `zstd` 1 | 1022.3 / 921.3 | 13.54 / 12.43 | 6.62 / 6.17 | 15.79 / 14.52 |
| `zstd` 2 | 1024.8 / 909.7 | 13.73 / 12.66 | 6.68 / 6.23 | 16.01 / 14.78 |
| `zstd` 3 | 1012.3 / 906.8 | 14.46 / 13.27 | 6.44 / 6.06 | 16.65 / 15.34 |
| `zstd` 5 | 973.4 / 885.7 | 30.35 / 26.82 | 6.21 / 5.86 | 32.46 / 28.81 |
| `zstd` 7 | 971.9 / 881.4 | 52.45 / 44.66 | 6.08 / 5.76 | 54.52 / 46.62 |
| `zstd` 9 | 972.3 / 881.0 | 79.97 / 67.49 | 6.11 / 5.76 | 82.05 / 69.45 |
| `zstd` 12 | 957.0 / 841.1 | 209.38 / 175.18 | 6.49 / 6.21 | 211.58 / 177.28 |
| `zstd` 15 | 936.9 / 826.3 | 485.39 / 419.23 | 6.63 / 6.28 | 487.64 / 421.37 |
| `zstd` 19 | 939.4 / 827.4 | 946.63 / 816.81 | 6.67 / 6.29 | 948.90 / 818.95 |

The lowest score for some exchange rate, the same on both dumps: `lz4`, `seqlz-fast-lit`, `zstd` 3,
`zstd` 5, `zstd` 12, `zstd` 15. From `seqlz-fast-lit` to `zstd` 3 it is 25 and 38 bytes per page for
7.9 and 7.4 µs, 3.2 and 5.1 bytes per µs; from `lz4` to `seqlz-fast-lit` 413 and 347 bytes for 1.3 and
1.0 µs.

* **The negative levels lose on both axes.** `zstd` -1 stores 111 and 75 bytes per page more than
  `seqlz-fast-lit` and takes 3.3 and 3.0 µs more; `zstd` -5 stores more than `lz4`. Their swap-in
  alone is 4.6 to 5.3 µs, `seqlz-fast-lit`'s 3.5 and 3.7.
* **`zstd` 1 is the closest that stores less**: 15 and 23 bytes per page, 1.5% and 2.5%, for 7.0 and 6.6
  µs more per page written, and a swap-in of 6.6 and 6.2 µs against 3.7 and 3.5.
* **Above level 3 only the swap-out grows.** The swap-in stays at 5.8 to 6.7 µs, and the last 75 and 80
  bytes per page, down to `zstd` 15, cost 470 and 406 µs per swap-out. Levels 1, 2, 7, 9 and 19 do not
  have the lowest score for any exchange rate, the line between their neighbours is below them.

Not measured: the phone's own kernel with `zstd`'s levels, and the levels above 19.

```sh
KARGS=zram.zram_prefetch=8 MODE=swap ALGOS=lz4,seqlz-lit,zstd:-5,zstd:-3,zstd:-1,zstd:1,zstd:2,zstd:3 \
    tools/zram-vm/run.sh <linux tree> <corpus> >g1.log
KARGS=zram.zram_prefetch=8 MODE=swap ALGOS=lz4,seqlz-lit,zstd:5,zstd:7,zstd:9,zstd:12,zstd:15,zstd:19 \
    tools/zram-vm/run.sh <linux tree> <corpus> >g2.log
tools/plot-zstd-levels.py --row "First desktop dump=g1.log,g2.log" --out zstd-levels.svg
```

## lz4 in hardware, a what-if: seqlz-fast-lit stays on the hull, up to 73 and 72 bytes per µs instead of 155 and 211

Status: measurement, 2026-10-08. Now: again with today's code in one run on 11 Nov ([all alternatives](score.md#all-alternatives-in-one-run-11th-november-no-zstd-level-stores-less-than-seqlz-2-in-less-time-wkdm-on-the-hull-at-the-fast-end)).

*Qualcomm posted a zram backend `qpace-lz4` for a page compression engine in its new SoCs on 30th
September 2026 ([series 1177021](https://patchwork.kernel.org/series/1177021/), `docs/plan.md` R12).
It makes `lz4` faster and stores the same bytes, so how fast must `lz4` get before `seqlz-fast-lit`
has the lowest score for no lambda at all? It never gets there: even with `lz4`'s own time at 0,
`seqlz-fast-lit` stays on the hull from 3.1 to 73 bytes per µs on the first desktop dump and from 10.3
to 72 on the second. Without the hardware it was up to 155 and 211.* Nothing is measured on the
hardware, there is no such device here. Code: `seqlz-score --what-if <codec>:<factor>`
(`bench/score.cpp`, `what_if()`).

`--what-if lz4:x` adds a codec with `lz4`'s bytes and `lz4`'s own time times x. In a log of
`MODE=swap` the time of a same-filled page is the kernel's part, zram stores such a page without the
codec, and that part stays: about 2.5 µs per swap-out and 1.8 µs per swap-in. For the reads that fits
what `zcomp_decompress()` takes alone in the same boot, 1.43 µs of `lz4`'s swap-in against 1.45 µs
from the difference.

The logs of "The score with the swap times": VM of `tools/zram-vm/run.sh` at `986c24e0fe44`, gcc
16.2.1, 20 000 pages per dump, CPU 2 at 4.5 GHz, boost off, the tables of 7 October, 2 boots per dump,
the means of the two. `r = 0.34`, `b = 1`, first dump / second dump:

| x | `lz4`'s µs per page written | `seqlz-fast-lit` on the hull, bytes per µs | faster codecs on the hull |
| ---: | ---: | --- | --- |
| 1 | 7.50 / 8.10 | 3.1 to 155 / 10.3 to 211 | `lzo-rle`, `seqlz-fast` / `lz4`, `lzo-rle`, `seqlz-fast` |
| 0.75 | 6.41 / 6.86 | 3.1 to 155 / 10.3 to 167 | `lz4` x, `seqlz-fast` / `lz4` x |
| 0.5 | 5.30 / 5.62 | 3.1 to 120 / 10.3 to 116 | `lz4` x |
| 0.25 | 4.21 / 4.37 | 3.1 to 91 / 10.3 to 89 | `lz4` x |
| 0.1 | 3.55 / 3.62 | 3.1 to 80 / 10.3 to 78 | `lz4` x |
| 0 | 3.11 / 3.12 | 3.1 to 73 / 10.3 to 72 | `lz4` x |

The lower end does not move, it is the step to `zstd` 3. The upper end is the step from `lz4` x, and
at x = 0 it is simply what `seqlz-fast-lit` saves per page divided by its own time: 413 and 470 bytes
for 5.6 and 6.6 µs per page written. So whoever values 1 µs at less than about 72 bytes still gets the
lowest score with `seqlz-fast-lit` instead of free hardware `lz4`. `seqlz-fast` leaves the hull at x =
0.5 on the first dump and at x = 0.75 on the second; `lzo-rle` at x = 0.75.

A faster `lz4` cannot push `seqlz-fast-lit` off the hull, it only lowers the upper end. Off the hull
means the upper end falls below the lower end, so that no lambda is left. On the first dump that is
413 / (8.74 µs - `lz4`'s time) < 3.1, which needs `lz4` at 8.74 - 133 µs per page written, on the
second 9.68 - 45.6 µs: both below 0. Only a codec that also stores small can do it, from below, e.g. a
`zstd` that is much faster.

The Mi 9T has no log that `seqlz-score` reads, so its numbers come from the table of "The numbers
again, with the bit order and the token table's prefetch", zramphone, the first desktop dump's 20 000
pages, bytes from the rounded memory column. Its times are zram's reads and writes, with zram's own
work in them, and the factor scales all of it. At x = 1 this gives the hull of that entry again, 0.9 to
82 and 0.2 to 16. Big core / little core:

| x | `seqlz-fast-lit` on the hull, bytes per µs |
| ---: | --- |
| 1 | 0.9 to 82 / 0.2 to 16 |
| 0.75 | 0.9 to 72 / 0.2 to 16 |
| 0.5 | 0.9 to 45 / 0.2 to 12 |
| 0.25 | 0.9 to 32 / 0.2 to 8.8 |
| 0.1 | 0.9 to 28 / 0.2 to 7.7 |
| 0 | 0.9 to 25 / 0.2 to 7.1 |

At x = 0 on the phone that is 430 bytes for 16.9 µs on the big core and 60.9 µs on the little one.

x = 0 is the limit, not a likely value. `qpace-lz4` copies the page into a DMA buffer and the result
out of one, and the CPU polls until the engine is done, which is time the factor does not see. Also the
kernel's part above is a same-filled page's, which skips `zs_malloc()` and the copy into zsmalloc, so x =
0 takes those away from `lz4` too, and the phone's rows scale zram's own work. All of this makes the
hardware `lz4` faster than it can be, and the ranges end lower than they would. Not known: whether
`qpace-lz4` stores the bytes of software `lz4` at all (if it stores more, the gap grows), and the swap
times of a phone with the engine.

```sh
./build/seqlz-score --what-if lz4:0.5 swap.log
```

## The first runs with dictionaries, Phases 0 to 2

Status: measurement, 2026-09-23. Now: powersave governor, unfixed frequency, one run. Summary in "`lz4` with a dictionary"; seqlz tables per device via zram's dictionary rejected in "The format written down".

*Before any codec: is there room between `lzo-rle` and `zstd`, and does a dictionary close it for
`lz4`?* This was the cheapest check that could have disproved the project, so it came first. The
harness ran `lz4`, `lzo`, `lzo-rle` and `zstd` from the kernel tree with kernel flags, with and without
a dictionary. The zsmalloc cost model, `bench/zsmalloc_cost.cpp`, stored exactly as many pages
uncompressed as zram on the first dump.

First run with dictionaries, only to shake out the harness. 61 043 resident pages of the
development machine (the biased collector 1), split by process name: 72 names to train a 64 KiB
dictionary with `zstd --train -B4096 --maxdict=64KB` (Honor's settings), 32 other names with 8937
measured pages to test on. Ryzen 9 7950X pinned to one core, `powersave` governor so the frequency
was not fixed, median of 5 runs per page, TSC resolution about 10 ns:

| codec | Σ zsmalloc cost | per CPU | per device | decompress cold p50 / p99 |
| --- | --- | --- | --- | --- |
| `lz4` | 38.2% | 16 440 B | 0 | 1840 / 2940 ns |
| `lz4` + dict | 36.6% | 16 472 B | 16 416 B | 1740 / 3010 ns |
| `lzo-rle` | 36.0% | 16 384 B | 0 | 1820 / 3480 ns |
| `lzo` | 35.2% | 16 384 B | 0 | 2240 / 3800 ns |
| `zstd -1` | 30.2% | 169 728 B | 75 112 B | 3490 / 5120 ns |
| `zstd -1` + dict | 29.5% | 153 344 B | 58 728 B | 3150 / 4820 ns |
| `zstd 3` (zram default) | 27.6% | 186 112 B | 91 496 B | 4260 / 6570 ns |
| `zstd 3` + dict | 27.3% | 186 112 B | 435 560 B | 4890 / 7820 ns |

The dictionary saves `lz4` 4% here, not enough to beat `lzo-rle`. The Phase 2 gate proxy:
`zstd -1` needs 16% less memory than `lzo-rle`, the better of `lz4` + dict and `lzo-rle`, above the
12% bar. Still not the gate: wrong page population, one run, unfixed frequency.

Two side findings. `backend_zstd.c` creates a cdict and a ddict also without a dictionary, which
costs 73 to 89 KiB per zram device for nothing. And the `zstd --train ... --split=4096` in the
f0f6f7871430 commit message is not an option zstd 1.5.7 accepts; `-B4096` cuts the samples into
pages.

The same codecs on the pages zram really holds, the first zram dump (Phase 1): 455 239 pages
measured, 5684 same-filled skipped. Same machine and setup, median of 3 runs per page. The
dictionary is the one from above, trained on resident pages. Memory per CPU and per device are the
same as in the table above:

| codec | Σ zsmalloc cost | stored uncompressed | compress p99 | decompress cold p50 / p99 |
| --- | --- | --- | --- | --- |
| `lz4` | 34.5% | 10 523 | 3540 ns | 1660 / 2930 ns |
| `lz4` + dict | 33.7% | 11 783 | 3910 ns | 1670 / 3060 ns |
| `lzo-rle` | 32.4% | 11 852 | 3770 ns | 1660 / 3040 ns |
| `lzo` | 31.9% | 11 831 | 3770 ns | 2020 / 6270 ns |
| `zstd -1` | 26.9% | 9638 | 8680 ns | 3290 / 4730 ns |
| `zstd -1` + dict | 26.8% | 9846 | 9930 ns | 3020 / 5560 ns |
| `zstd 3` (zram default) | 23.6% | 7491 | 15 700 ns | 3990 / 7080 ns |
| `zstd 3` + dict | 24.2% | 7499 | 18 530 ns | 3860 / 7210 ns |

The gate proxy holds up on swapped pages: `zstd -1` needs 16.9% less Σ zsmalloc cost than
`lzo-rle`, which is again better than `lz4` + dict. A dictionary trained on resident pages saves
`lz4` only 2.3% on swapped pages, and makes `zstd 3` worse. Still not the gate: one machine,
one dump, no confidence intervals, and the dictionary was trained on a different page population.

`lz4` + dict stores 1292 pages uncompressed that `lz4` alone does not, and 75 the other way. The
harness is right about that, upstream LZ4 1.10.0 gives the same sizes. The dictionary gains 2.72% Σ
zsmalloc cost on the pages it helps and loses 0.35% on the others, mostly on pages that already
compress to 2.5 to 3.5 KiB, 0.107% alone for the pages pushed over the cliff. The extreme case is
weird: a page of `ff`×16 `00`×16 repeated compresses to 49 bytes without a dictionary and to 1543
bytes with one, and a dictionary of the 8 bytes `00 00 00 00 00 00 00 04` is enough. A match into
the dictionary at the start shifts the greedy parse, and from then on the "test next position"
shortcut of `LZ4_compress_generic` only finds matches of 5 to 11 bytes with offsets 2 and 21 to 27,
512 of them, and never gets back to the search that would find the 4019-byte match at offset 32.
Without a dictionary the same chain happens too, but it breaks after 72 bytes. Rotating the page
shows that it is the dictionary: without one, all 32 rotations compress to 36 to 49 bytes, with the
8-byte dictionary 8 of 32 rotations go to about 1540 bytes. On the zram dump only 107 pages got
more than twice as large, 0.01%, so it does not change the table. Reported upstream as
[lz4/lz4#1805](https://github.com/lz4/lz4/issues/1805).

## Baselines

Status: measurement, 2026-09-23. Now: Cold p99 is a guard now, the score judges ("The designs by the score"); reference is zstd 3, not -1. Co-run codecs move harness times ("The harness on the PC").

Full run, all 455 239 pages. Cold p99 over all pages is what zram sees: for pages stored uncompressed
it is a `memcpy`. The last column is over the 290 693 pages that neither `lz4` nor any candidate
below stores uncompressed, which compares the decoders on the same work.

| codec | Σ zsmalloc cost | stored raw | per CPU | compress p99 | cold p99, all pages | cold p99, compressed pages |
| --- | --- | --- | --- | --- | --- | --- |
| `lz4` | 34.5% | 10 523 | 16 440 B | 3500 ns | 2350 ns | 2450 ns |
| `lzo-rle` | 32.4% | 11 852 | 16 384 B | 3740 ns | 2330 ns | 2360 ns |
| `zstd -1` | 26.9% | 9638 | 169 728 B | 8650 ns | 3850 ns | 3880 ns |

The target is the gap between the first two rows and the third: `zstd -1` needs 17% less memory than
`lzo-rle`, and 60% more time at cold p99 than `lz4`.

## Where the ratio of `zstd` comes from

Status: measurement, 2026-09-23. Now: Built as seqlz in the next section ("seqlz: `lz4`'s matches, Huffman coded sequences"). zstd 3's size reached by "Level 3, a lazy matcher and a literal table of the page's own".

*The most useful result so far: the gap to `zstd -1` is how the sequences are coded, not the literals
and not better matching.* Code: `bench/lz_analysis_main.cpp`, `explore/zstd_nolit.c`,
`bench/kernel_codecs/zram_lz4hc.c`.

Σ zsmalloc cost on all 455 239 pages, without timing, so exact:

| codec | Σ zsmalloc cost | what changes |
| --- | --- | --- |
| `lz4` | 34.5% | |
| `lz4hc` 1 / 3 / 9 / 16 | 32.4% / 31.3% / 30.7% / 30.6% | better matches, same `lz4` format and decoder |
| `lzo-rle` | 32.4% | |
| `zstd -5` | 37.1% | |
| `zstd -1` | 26.9% | |
| `zstd` 1 / 3 / 9 / 19 | 23.9% / 23.6% / 22.7% / 21.7% | |
| `zstd-nolit` 1 / 3 / 9 / 19 | 26.9% / 25.9% / 24.9% / 22.7% | the same without Huffman coded literals |

* **`zstd` never Huffman codes literals at negative levels.** `zstd-nolit 1` writes exactly the bytes
  of `zstd -1`, so the difference between `zstd -1` and `zstd 1`, 26.9% against 23.9%, is the
  Huffman coding of the literals and nothing else.
* **Better matching within the `lz4` format ends at about 30.7%**, reached at `lz4hc` level 9. That is
  11% less than `lz4` and 5% less than `lzo-rle`, with `lz4`'s decoder.
* So `zstd -1` gets from 30.7% to 26.9% without coding literals and with a fast matcher that is no
  better than `lz4hc`'s: through how it codes the sequences.

`seqlz-lz-analysis` puts a number on that. It takes the matches `lz4hc` level 9 finds, checks that
every page comes back from them, and costs the same matches with zstd-like symbols and a static
entropy model trained on the whole corpus (tables fixed in the decoder, because a 4 KiB page has no
room for its own):

| the same `lz4hc` level 9 matches, coded as | Σ zsmalloc cost |
| --- | --- |
| `lz4` format, what `lz4hc` writes | 30.7% |
| entropy coded literal lengths, match lengths and offsets, raw literals | 25.8% |
| ... with repeat offsets like `zstd`'s | 25.1% |
| ... and entropy coded literals | 23.6% |

This is an estimate: a real entropy coder needs a bit more than -log2 of the frequency, and the model
is trained on the pages it is measured on, so it is on the optimistic side. With `lz4hc` level 3 it
is 31.3%, 26.1%, 25.4% and 23.7%, the matching quality barely matters once the sequences are
entropy coded. A page has 636 literal bytes and 182 sequences on average: `lz4` spends a byte on
every token and two on every offset, where 4 KiB of page need 12 bits of offset at most, and
usually fewer.

Latency with the clock fixed at 4.5 GHz, the median of 5 runs of `tools/quick-bench.sh`, and in
brackets the smallest and largest difference to `lz4` at cold p99:

| codec | cold p50 / p99 | Δ cold p99 | warm p99 | compress p50 / p99 |
| --- | --- | --- | --- | --- |
| `lz4` | 1130 / 2770 ns | | 2370 ns | 2.3 / 4.2 µs |
| `lzo-rle` | 1010 / 2570 ns | -200 [-320, -10] | 2290 ns | 2.0 / 4.7 µs |
| `lz4hc` level 9 | 840 / 2370 ns | -400 [-440, -200] | 2180 ns | 23 / 97 µs |
| `zstd -1` | 2530 / 4560 ns | +1830 [+1730, +1880] | 3970 ns | 5.2 / 10.4 µs |
| `zstd 1` | 3640 / 6600 ns | +3850 [+3770, +4010] | 5480 ns | 8.3 / 14.9 µs |

* `lz4hc` decodes faster than `lz4`: the same decoder, and fewer, longer sequences. But it
  compresses 10 to 23 times slower, `plan.md` C3 allows 1.2 times `lz4`.
* Huffman coded literals, `zstd 1` over `zstd -1`, cost another 2000 ns at cold p99 for 3 points of
  Σ zsmalloc cost.

For the design this means: an LZ whose sequences are entropy coded with static tables, and literals
raw, is worth about 25% Σ zsmalloc cost by this estimate, better than `zstd -1`, and the matcher can
be cheap. Whether its decoder is fast is the open question. `zstd -1` also decodes entropy coded
sequences and is slow; what in its decoder costs the time is not measured yet.

## WKdm in the kernel VM: 8.18 µs per page written against `lz4`'s 9.21, at 50.1% of the page against 36.5%, not pursued

Status: not pursued, 2026-10-16. Now: again with today's code in one run on 11 Nov ([all alternatives](score.md#all-alternatives-in-one-run-11th-november-no-zstd-level-stores-less-than-seqlz-2-in-less-time-wkdm-on-the-hull-at-the-fast-end)).

*Is WKdm, the classic page compressor (Wilson and Kaplan, 1997; Apple's macOS and iOS compress memory
with descendants of it), a better answer than seqlz? Apple's C version as a zram backend, in one kernel
VM run with the six codecs of the README, the mean over the four VM samples at `r = 0.73`: `wkdm` stores
50.1% of the page, `lz4` 36.5%, `seqlz-1` 29.1%, and takes 8.18 µs per page written, `lz4` 9.21, `seqlz-1`
9.66. It writes 1.5 µs faster than `lz4` and reads 0.67 µs slower. It is on the hull at the fast end,
in place of `lz4`: `wkdm` to `seqlz-1` at 580 bytes per µs (526 at `r = 0.34`); whoever values a µs per page
at less than that loses memory with it. The levels and their exchange rates stay as they were. Not
pursued: zram's users already chose `lzo-rle` and `lz4` over a codec of half the page, and its decoder
trusts the offsets in its header (C6).* Code: `tools/zram-vm/backend_wkdm.c`, the `wkdm` part of
`tools/zram-vm/run.sh`.

WKdm reads a page as 1024 32-bit words, each against a 16-entry dictionary of recent words picked by a
hash of bits 10 to 17: a 2-bit tag for zero, exact match, match of the upper 22 bits (4-bit index and the
10 low bits) or miss (the whole word). Tags, indices and low bits go into packed areas after a 16-byte
header; tags take 256 bytes on every page. No matches of byte strings, no entropy coding, 32-bit words
on pages of 64-bit pointers. Our 64-bit variant of 23 Sep ([word model](#word-model-wkdm-style-64-bit-words))
was 55.7% of the page in userspace.

Setup: `WKdm.h` (`libkern/libkern/`), `WKdmCompress.c` and `WKdmDecompress.c` (`libkern/kxld/`) of
xnu-2050.48.11, downloaded by `run.sh` and checked by SHA-256; APSL 2.0, not in this repository. The
`.c` files of xnu-12377.1.9 (Oct 2025) differ only in whitespace and `register`. Changed in the copy:
the three work arrays, 7200 bytes on the stack in each of compress and decompress, are `static` (one CPU,
one zram stream in the VM; a kernel backend would hold them per CPU, 8192 bytes as `kmalloc()` rounds
7200); `__unused` defined as `__maybe_unused`. Built with `-O3` as `lz4` is. Not measured: Apple's
current versions, hand-written assembly for arm64 and x86-64 (`osfmk/arm64/WKdmCompress_4k.s`,
`osfmk/x86_64/WKdmCompress_new.s`), another format.

`tools/zram-vm/run.sh` at `986c24e0fe44`, `MODE=swap`, `BOOTS=3`, `KARGS=zram.zram_prefetch=8` (only
seqlz's backend reads it), CPU 2 of the Ryzen 9 7950X at 4.5 GHz, boost off, gcc 16.2.1, the code of
`8125132`. Bytes per page from `mm_stat`, swap-out and cold swap-in in µs, means of 3 boots from
`seqlz-score`, then the mean over p3, p5, 23rd and 24th September. Every page came back equal:

| codec | bytes per page | % of 4 KiB | swap-out | swap-in | per page written, `r = 0.34` | `r = 0.73` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `wkdm` | 2051.7 | 50.1 | 5.26 | 4.00 | 6.62 | 8.18 |
| `lz4` | 1494.9 | 36.5 | 6.78 | 3.33 | 7.91 | 9.21 |
| `lzo-rle` | 1427.6 | 34.9 | 6.56 | 3.81 | 7.86 | 9.34 |
| `seqlz-1` | 1193.7 | 29.1 | 7.03 | 3.60 | 8.25 | 9.66 |
| `seqlz-2` | 1084.5 | 26.5 | 7.63 | 3.88 | 8.95 | 10.46 |
| `seqlz-3` | 1039.5 | 25.4 | 9.68 | 4.03 | 11.04 | 12.62 |
| `zstd` 3 | 1038.0 | 25.3 | 15.05 | 6.58 | 17.29 | 19.85 |

The bytes of the six other codecs equal those of 16 Oct ([16th
October](score.md#the-numbers-again-on-16th-october-all-three-levels-with-lzo-rle-the-readmes-chart)); every one
of them takes 0.38 to 0.47 µs more per page written than in that run. Hull of the means at
`r = 0.73`: `wkdm`, `seqlz-1`, `seqlz-2`, `seqlz-3`, `zstd` 3 at 580, 136, 21 and 0.2 bytes per µs. Per
sample `wkdm` is first on the hull on all four, followed by `lzo-rle` (p3, 853 bytes per µs), `seqlz-1`
(p5, 598) or `lz4` (23rd and 24th September, 636 and 500). With memory per CPU (`--per-cpu`, `wkdm` 8192) at 8 or 32
CPUs and 64 MiB or 1 GiB `wkdm` stays first on the hull of every sample; `zstd` 3 drops off as in [work
memory per CPU](score.md#work-memory-per-cpu-in-the-score-zstd-3-drops-off-the-hull-below-27-and-79-mib-in-zram-per-cpu),
and `lz4` on 24th September at 32 CPUs and 64 MiB.

Per sample, p3 / p5 / 23rd / 24th September:

| | p3 | p5 | 23rd Sep | 24th Sep |
| --- | ---: | ---: | ---: | ---: |
| `wkdm` bytes per page | 1747.5 | 1663.9 | 2107.3 | 2687.9 |
| `lz4` bytes per page | 1408.1 | 1367.3 | 1450.3 | 1754.4 |
| pages stored raw (`huge_pages`), `wkdm` | 1751 | 1318 | 4615 | 8065 |
| the same, `lz4` | 910 | 538 | 472 | 852 |
| the same, `seqlz-2` | 349 | 344 | 360 | 558 |
| swap-out p99, `wkdm` / `lz4`, µs | 7.84 / 10.78 | 7.98 / 10.42 | 7.70 / 10.96 | 8.53 / 11.97 |
| cold swap-in p99, `wkdm` / `lz4`, µs | 7.05 / 5.45 | 6.92 / 5.34 | 6.95 / 5.64 | 7.13 / 5.64 |

- Part of `wkdm`'s speed is pages it does not compress: on the desktop dumps about 23% and 40% of the
  pages stay raw, which zram writes and reads with a copy. On the phone samples, about 7% and 9%, it
  still writes 1.3 µs faster than `lz4` (4.99 and 5.01 against 6.25 and 6.29).
- Its swap-ins are slower than `lz4`'s on all four, by 0.92, 0.88, 0.62 and 0.23 µs; least on 24th
  September, where 40% of its pages are raw. Its cold p99 is the highest of the four codecs above on all
  four, 1.3 to 1.6 µs above `lz4`'s.
- The decoder reads three word offsets from the header and unpacks between them into arrays of 300 and
  1200 words without a check: a damaged page writes past them. A checked decoder needs three
  comparisons; their cost is not measured.

Not measured: the phones (in-order A55 and A520, where its 32-bit word loop may do better or worse), WK4x4,
16 KiB pages, Apple's assembly versions.

```sh
ALGOS=lz4,lzo-rle,zstd,seqlz-1,seqlz-2,seqlz-3,wkdm BOOTS=3 MODE=swap KARGS=zram.zram_prefetch=8 \
    tools/zram-vm/run.sh <linux tree> ~/seqlz-corpus/phone-dump/p3-sample20000 >p3.log    # and p5, zram0, zram0-2026-09-24
./build/seqlz-score p3.log                       # --reads-per-write 0.34 for the desktop's r
./build/seqlz-score --per-cpu wkdm:8192 --per-cpu lz4:20512 ... p3.log
```

## Word model: WKdm-style 64-bit words

Status: not kept, 2026-09-23. Now: Bound with a path for runs: "The word model with a path for runs" (30 Sep), not even lz4's memory. Per-page choice in "The ideas of #29 and #31": no gain. Apple's 32-bit WKdm in the kernel VM, 16 Oct: 50.1% of the page, the fastest per page written ([WKdm in the kernel VM](#wkdm-in-the-kernel-vm-818-µs-per-page-written-against-lz4s-921-at-501-of-the-page-against-365-not-pursued)).

*Kept as a direction for the decoder, not as a format.* Code: `spike/`, `plan.md` Phase 2b.

Every 64-bit word gets a 2-bit tag: zero, exact match or high-32-bits match against a 16-entry table
of recent words, or literal. Four decoders of the same format:

| decoder | cold p99, compressed pages | what it does |
| --- | --- | --- |
| `spike-switch` | about `lz4` (separate runs) | `switch` on the tag |
| `spike-branchless` | 3690 ns, `lz4` 2790 ns (separate runs) | masks instead of branches |
| `spike-zeroskip` | about `lz4` (separate runs) | `switch`, and 4 zero words at once |
| `spike-slots` | 1940 ns, `lz4` 2450 ns | table slot from the stream |

Σ zsmalloc cost 55.7%, 110 284 pages stored raw.

What was learned:

* Branchless is slower everywhere. Data-independent control flow is not the win `plan.md` §3.2
  hoped for.
* The win is a short dependency chain per word. The first decoders stored every word at
  `slot_of(w)`, a hash of the decoded word, so the store address waited for the table load.
  `spike-slots` takes the slot from the stream, and an exact match needs no store at all.
* `spike-slots` against `lz4` at cold p99: -480 and -820 ns in the two runs of PR #14, with 64-byte
  aligned buffers; -350 ns [-360, -330] in the full run with kernel-like alignment. The last one is
  the number to use.
* `lz4` stays faster on pages it compresses below 512 bytes, 73% zero words: it copies long matches,
  the word model visits every tag.

## The word model with a path for runs: not even `lz4`'s memory, not built

Status: not built, 2026-09-30. Now: current.

*Priced with a bound, not built.* `plan.md` Phase 3, candidate 3: the word model of the spike, plus
a path for runs and long repeats, where the word model loses to `lz4`. A bound that no real format
of this kind can beat: every match of at least L bytes that `seqlz`'s matcher finds costs 3 bytes,
and every 8-byte word not wholly inside such a match costs what the model of `spike/wk64.h` pays for
it (2-bit tag, 4-bit index for exact and partial words, 4 or 8 bytes), its table updated by those
words only. Without repeats the bound gives 2260 and 2915 bytes per page where the spike measures
2286 and 2929, so it is the spike's model. Throwaway code, not in the repository.

![The word model with a path for runs](../plots/word-model-runs.svg)

| bytes per page, 20 000 pages | 23rd September | 24th September | 28th September |
| --- | --- | --- | --- |
| word model (`spike-slots`) | 2286.0 | 2928.6 | 3170.5 |
| ... repeats from 64 bytes almost free | 1930.0 | 2677.3 | 2970.9 |
| ... from 32 bytes | 1796.3 | 2526.1 | 2620.1 |
| ... from 16 bytes | 1700.3 | 2286.5 | 2310.5 |
| ... from 8 bytes | 1673.0 | 2237.4 | 2203.3 |
| `lz4` | 1411.8 | 1737.3 | 1619.2 |
| `seqlz-fast-lit` | 993.0 | 1287.9 | 1277.5 |

Even with every repeat of 8 bytes and more for 3 bytes, the word model needs more memory than `lz4`,
and 68% to 74% more than `seqlz-fast-lit`. What it lacks is not the long repeats but the short
matches at any byte offset and the entropy coding. The smaller of the bound from 8 bytes and
`seqlz-fast-lit` per page, one mode per page, would save 0.04, 0.01 and 0.01 bytes per page: the
bound is smaller on 51, 19 and 8 of the pages. So the word model stays what it is on the hull, the
fastest point for exchange rates above about 590 bytes per us, and a path for runs could only make
it slower there.
## Byte shuffle + `lz4`

Status: not kept, 2026-09-23. Now: Shuffle as per-page choice before seqlz-2 in "The ideas of #29 and #31": 0.6 and 0.7 points, no cheap rule picks the pages, not built.

*Dropped as a codec. The per-page result is a hint for later.* Code: `explore/shuffle.c`,
`explore/zram_explore.c`.

Byte `j` of every 8-byte word goes to plane `j` (the blosc trick for arrays), then the kernel's `lz4`
compresses the shuffled page. The idea: the high bytes of pointers into the same region turn into
long runs. Unshuffling works on 8x8-byte blocks with 64-bit shifts and masks, no SIMD.

| | Σ zsmalloc cost | stored raw | cold p99, all pages | cold p99, compressed pages |
| --- | --- | --- | --- | --- |
| `shuffle-lz4` | 40.9% | 26 078 | 2770 ns | 2720 ns |

* Worse than `lz4` overall: 40.9% against 34.5%. Shuffling destroys byte-level repeats that are not
  word aligned, e.g. text: a text page needs 3543 bytes shuffled.
* But it is cheaper than `lz4` on 111 871 pages, a quarter of them. Taking the cheaper of `lz4` and
  `shuffle-lz4` per page gives 32.1%, as good as `lzo-rle`. Word structure matters for a quarter of
  the pages, and a per-page mode could pick it up.
* Decoding is 270 to 420 ns slower than `lz4` at cold p99: `lz4` decodes into a per-CPU buffer, and
  the unshuffle writes the page again.

## Base + delta per 64-byte block (BDI)

Status: not kept, 2026-09-23. Now: Per-page choice against seqlz-2 in "The ideas of #29 and #31": 0.04 and 0.18 points.

*Dropped.* Code: `explore/bdelta.c`. After Pekhimenko et al., "Base-Delta-Immediate Compression",
PACT 2012, a design for CPU cache lines.

Each block of 8 words gets a 4-bit mode: zero, one repeated word, or a base with 1, 2 or 4 byte
deltas (64-bit or 32-bit values), where each value is either base + delta or a small immediate, or
raw.

| | Σ zsmalloc cost | stored raw | cold p99, all pages | cold p99, compressed pages |
| --- | --- | --- | --- | --- |
| `bdelta` | 70.5% | 162 920 | 1430 ns | 1490 ns |

* The fastest decoder measured so far, 960 ns faster than `lz4` at cold p99 on compressed pages. It
  decides once per 64 bytes, not once per word or per sequence.
* Hopeless on memory. A block only compresses when all 8 words are close to one base or small, and
  real pages mix. It is cheaper than `lz4` on only 9163 pages. Taking the cheaper of `lz4`,
  `shuffle-lz4` and `bdelta` per page gives 32.1%, the same as without `bdelta`.

## memlz

Status: not kept, 2026-09-23. Now: current.

*Dropped.* Code: `explore/zram_memlz.c`, built only with `-DSEQLZ_MEMLZ_DIR=<checkout>`, measured at
[rrrlasse/memlz](https://github.com/rrrlasse/memlz) commit 3b28cc5.

memlz is an 8-byte word version of the Chameleon algorithm: each word is either found through a
16-bit hash in a table of recent words, then 2 bytes are written, or stored whole; runs of equal bytes
are coded separately. It is built for streams of megabytes, and for those it is very fast. Its state
is two tables of 65 536 entries, 768 KiB, and the decoder rebuilds them from the data like the
encoder, so for independent 4 KiB pages both sides reset them for every page.

| | Σ zsmalloc cost | stored raw | per CPU | cold p50 / p99 | compress p50 / p99 |
| --- | --- | --- | --- | --- | --- |
| `memlz` | 63.6% | 60 449 | 1.5 MB | 9710 / 10 190 ns | 12.8 / 13.4 µs |

* Worse on memory than the word model spike (55.7%): a word only compresses when it came before
  exactly, there are no partial matches.
* The latency is almost the same at p50 and p99 because nearly all of it is the 768 KiB reset before
  every page, in both directions. For pages its tables would have to be a hundred times smaller, and
  then it is the spike's design again.
* In the same run the 768 KiB resets made the cold decodes of the other codecs slower too (`lz4` cold
  p99 3480 instead of about 2700 ns), so a codec with a large working area needs its own run.

## lz4's format from a compressor for pages, measured, not kept

Status: not kept, 2026-09-25. Now: current.

*Code on the branch `feat/lz4page`, not merged.* The lzo-rle route: no new decoder, a compressor that
writes `lz4`'s block format for pages, read by the kernel's `LZ4_decompress_safe()` as it is. It gets at
best `lzo-rle`'s memory, for twice the write time, where `seqlz-fast-lit` writes about as fast as its
cheapest variant with 25% less memory. What it does bring: the same decoder reads its pages 5% to 10%
faster than `lz4`'s own, fewer and longer sequences.

`lz4page` is `seqlz_find`'s matcher, the last offset and a hash of 5 bytes, writing `lz4`'s format with
its rules for the end of a block (the last 5 bytes are literals, the last match starts at least 12
bytes before the end); `-2way` keeps the 2 newest positions per hash, `-lazy` takes the match at the
next position where it is longer by more than one byte. Kernel VM, 20 000 pages per dump, one boot per
dump, means over the pages, first dump / second dump:

| | bytes per page | write | cold read | us per page written |
| --- | --- | --- | --- | --- |
| `lz4` | 1450.4 / 1754.5 | 5.24 / 5.73 | 2.48 / 2.52 | 6.09 / 6.59 |
| `lzo-rle` | 1361.1 / 1678.5 | 5.10 / 5.67 | 2.75 / 2.88 | 6.03 / 6.65 |
| `lz4page` | 1429.7 / 1737.1 | 6.69 / 7.20 | 2.36 / 2.41 | 7.49 / 8.02 |
| `lz4page-lazy` | 1404.9 / 1711.5 | 8.16 / 8.65 | 2.30 / 2.33 | 8.94 / 9.45 |
| `lz4page-2way` and `-lazy` | 1376.3 / 1682.0 | 10.24 / 10.83 | 2.29 / 2.27 | 11.02 / 11.60 |
| `seqlz-fast-lit` | 1035.3 / 1331.8 | 6.76 / 7.49 | 3.01 / 3.21 | 7.79 / 8.58 |

In the model on 20 000 pages: `lz4` 34.5% and 42.4%, `lzo-rle` 32.4% and 40.2%, `lz4page` 33.9% and
41.9%, with 2 positions per hash 33.3% and 41.2%, lazy 33.4% and 41.2%, both 32.8% and 40.6%, `lz4hc` 3
31.3% and 38.6%, `lz4hc` 9 30.7% and 38.1%. In loops over 2000 pages, second dump / first dump: `lz4`
compresses in 19 400 / 17 500 cycles, `lzo-rle` 18 600 / 16 200, `lz4page` 22 800 / 20 900, both options
37 100 / 34 800, `lz4hc` 3 70 900 / 63 600; `lz4`'s decoder reads `lz4`'s pages in 5300 / 5200 cycles,
`lz4page`'s in 4800 / 4900, with both options 4600 / 4700, `lzo-rle`'s decoder its own in 7700 / 6800.
By the score none of them is on the hull: `lzo-rle` is as fast and smaller, `seqlz-fast-lit` far smaller.
`lz4`'s format has a byte per token and two per offset; better matches within it end near `lzo-rle`,
which gets there with a format that spends fewer bytes on short matches.

## `lz4` with a dictionary

Status: measurement, 2026-09-23. Now: current.

*A baseline, not a candidate. Kept in the comparison because zram supports it.* Details in
[The first runs with dictionaries](#the-first-runs-with-dictionaries-phases-0-to-2).

* Trained on resident pages, measured on swapped pages: 2.4% less Σ zsmalloc cost than `lz4`, still
  worse than `lzo-rle`. For `zstd 3` the same dictionary costs 2.7% more.
* The dictionary gains 2.72% on the pages it helps and loses 0.35% on the others. In the extreme case
  an 8-byte dictionary makes a periodic page 1543 bytes instead of 49: the greedy parse gets stuck in
  a chain of short matches. Reported as [lz4/lz4#1805](https://github.com/lz4/lz4/issues/1805).
* Trained on swapped pages helps even less. `tools/bench-dict.sh` with a 64 KiB dictionary trained
  on the zram dump of 24th September (191 644 pages, without the 114 141 that are also in the next
  dump), measured on the dump of 28th September (1 981 898 pages), CPU 2 fixed at 4.5 GHz, 5 runs
  per page. Σ zsmalloc cost against the same codec without the dictionary, 95% interval below 0.02%:

  | codec | Σ cost | with dict | stored raw | compress p99 ns | cold p50 / p99 ns |
  | --- | --- | --- | --- | --- | --- |
  | `lz4` | 39.6% | 39.3%, saves 0.70% | 75 905 / 77 488 | 4440 / 9260 | 1520 / 2920, 1380 / 2700 |
  | `lzo-rle` | 38.0% | | 79 875 | 5550 | 1640 / 3240 |
  | `zstd -1` | 33.5% | 33.9%, costs 1.27% more | 74 155 / 74 738 | 9840 / 12 020 | 3430 / 5950, 2890 / 5230 |
  | `zstd 3` | 27.3% | 29.3%, costs 6.97% more | 53 401 / 53 506 | 19 440 / 27 910 | 4620 / 7710, 4200 / 7020 |

  `lz4` with the dictionary still needs 3.48% more than `lzo-rle`, and its compress p99 doubles.
  `seqlz-fast-lit` on the same dump, quick benchmark: 31.3%, 17.6% less than `lzo-rle`, 20.4% less
  than `lz4` with the dictionary and 6.5% less than `zstd -1`.
* The first run of `tools/bench-dict.sh` read a freed dictionary: `run_interleaved` copied the
  options per codec, and `codec_instance` kept a pointer into the copy. `zstd -1` then failed its
  roundtrip, `lz4` looked 0.19% worse than it is. The numbers above are from the fixed harness; the
  ones before were measured with `run_codec` before `40f4392` and are not affected.

## Reference pages per device on the Mi 9T: 1024 of them save `zstd` 3 9.5% with their own memory, any earlier page 34%, not built

Status: not built, 2026-10-17. Now: current; across boots measured 19 Oct, below.

*Does a small set of reference pages per device, chosen from what zram already holds, make pages smaller as
a prefix dictionary? Causal: K references from the first half of each dump's slots, a 20 000-page sample of
the second half, each page with the reference of the most min-hashes in common, the smaller of with and
without. Eight Mi 9T dumps, mean zsmalloc cost per page against `zstd` 3 alone: K = 16, 64, 256, 1024 save
1.7%, 3.3%, 6.3%, 12.0%, and 1.7%, 3.2%, 5.7%, 9.5% once the references' own memory (stored raw) is counted.
`lz4` gains about a point more. Any first-half page as the reference saves 34%: 11.6% of the second-half
pages are a byte-for-byte copy of a first-half page, and the other pages still save 26%. That is a delta
against a similar page, as in "The ideas of #29 and #31" (2.3 to 3.9 points on desktop dumps), about twice
as much on the phone. Not built: zram's work more than the codec's (an index over the pages, the references
kept alive, a fault on a page decodes its reference too), and nothing of it is in `seqlz`'s format. On
19 Oct the references were taken from a dump of another boot: 1024 of them save 3.8% to 6.7% net for
`zstd` 3, about half of the gain within a boot.* Code: not committed; offline tools `refs.cpp`,
`dups.cpp`, `xrefs.cpp`, `xrefs2.cpp`, `priceB.py`, `priceXB.py`, `priceXC.py` in
`~/seqlz-corpus/research/2026-10-17-tools/offline/`, libzstd 1.5.7, liblz4 1.10.0.

Setup: the raw dumps `phone-dump/p1.raw` to `p5.raw`, `phone-mi9t-2026-10-03.raw`, `-10-04.raw`, `-10-16.raw`
in slot order. Normal pages only (not zero, not same-filled). The first half by slot order holds the
candidates; the kernel hands out slots about in the order of time. From the second half 20 000 pages at
random (seed 1), the first 2000 of them also for the oracle columns.

- Sketch: one-permutation min-hash, 16 bins: per 8-byte window at every position one 64-bit hash (murmur3's
  finalizer), its top 4 bits pick the bin, the rest is the value, the smallest per bin is kept. Windows of 8
  equal bytes are left out. Similarity = bins with the same value. An index of (bin, value) to the first
  2000 first-half pages that have it.
- Candidates of a first-half page: the first-half pages with at least 4 bins in common, the 64 best kept.
- Selection "vote": the K pages that are the best candidate of the most first-half pages. Selection
  "cover": greedy maximum coverage, each step the page that is a candidate of the most first-half pages not
  covered yet. The 1024 cover pages are candidates of 35% to 55% of the first half.
- Per sampled page: the reference with the most bins in common (none if 0), `zstd` 3 with it as a
  raw-content prefix (`ZSTD_CCtx_refPrefix()`, level 3, pledged 4096), `lz4` with it as a dictionary
  (`LZ4_loadDict()` and `LZ4_compress_fast_continue()`, as zram's `lz4` with a dictionary), and with
  `LZ4_loadDictSlow()` of lz4 1.10, which indexes every position of the dictionary. Kept: the smaller of
  with the reference plus 2 bytes for its number, and `zstd` 3 / `lz4` alone, as zram calls them. Every page
  decoded again with its reference and compared.
- "All first half": the first-half page with the most bins in common through the index, any of them, no K.
- Oracle: the smallest over all K cover references, and over the 32 first-half pages with the most bins in
  common.

**`zstd` 3**, zsmalloc cost per page, change against `zstd` 3 alone:

| dump | alone | vote 16 | 64 | 256 | 1024 | cover 16 | 64 | 256 | 1024 | all first half |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| p1 | 811 | -1.3% | -2.9% | -5.5% | -12.6% | -2.5% | -4.6% | -8.1% | -13.4% | -31.1% |
| p2 | 902 | -0.5% | -1.2% | -3.8% | -10.0% | -1.0% | -2.4% | -4.9% | -9.8% | -34.1% |
| p3 | 1048 | -0.9% | -1.8% | -3.7% | -13.9% | -1.6% | -3.1% | -5.2% | -9.8% | -41.8% |
| p4 | 907 | -0.9% | -2.1% | -5.2% | -12.2% | -0.7% | -3.0% | -5.8% | -12.1% | -36.6% |
| p5 | 925 | -0.4% | -2.6% | -4.6% | -10.0% | -0.5% | -1.7% | -5.8% | -10.2% | -31.9% |
| 10-03 | 671 | -2.4% | -4.4% | -6.7% | -10.0% | -3.0% | -4.4% | -7.4% | -10.7% | -21.8% |
| 10-04 | 830 | -0.7% | -2.2% | -5.4% | -12.0% | -2.3% | -4.1% | -6.6% | -13.5% | -33.6% |
| 10-16 | 711 | -1.5% | -2.7% | -6.8% | -17.7% | -2.8% | -4.1% | -7.5% | -18.6% | -37.5% |
| mean | 851 | -1.0% | -2.4% | -5.1% | -12.2% | -1.7% | -3.3% | -6.3% | -12.0% | -34.1% |

Compressed bytes per page, mean: 825 alone; cover 811, 797, 772, 724 (-1.7%, -3.4%, -6.4%, -12.2%); all first
half 539 (-34.6%).

**`lz4`**, zsmalloc cost per page, mean of the eight dumps (per dump in the same order as above):

| selection | alone | 16 | 64 | 256 | 1024 | all first half |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| vote, `LZ4_loadDict()` | 1241 | -2.0% | -3.5% | -6.2% | -13.7% | |
| cover, `LZ4_loadDict()` | 1241 | -2.7% | -4.5% | -7.6% | -13.5% | -34.6% |
| cover, `LZ4_loadDictSlow()` | 1241 | -2.9% | -4.8% | -8.1% | -14.1% | |

Bytes per page, mean: 1209 alone, cover 1176, 1154, 1115, 1044, all 787.

**The references' own memory.** Stored raw, K × 4096 bytes per device, spread over the dump's normal
pages: 0.1 to 0.8 bytes per page for K = 16, 8.9 to 51.3 for K = 1024 (51.3 on the smallest dump, 10-03,
81 709 pages). With it, cover selection, change against alone:

| codec | 16 | 64 | 256 | 1024 |
| --- | ---: | ---: | ---: | ---: |
| `zstd` 3 | -1.7% | -3.2% | -5.7% | -9.5% (10-03 -3.0%, 10-16 -14.4%) |
| `lz4` | -2.7% | -4.4% | -7.2% | -11.8% |

**Pages that take their reference** (smaller with it), `zstd` 3, cover / vote: K = 16: 18% to 28%; 1024: 47% to
54% / 43% to 50%. `lz4` takes one more often: 34% to 44% at 16, 62% to 67% at 1024. All first half: 64% to 76%
(`zstd` 3), 75% to 84% (`lz4`).

**Exact copies.** Of the 20 000 sampled second-half pages, 7.2% (10-03) to 14.8% (p3), mean 11.6%, are a
byte-for-byte copy of a first-half page; 11.4% to 17.2% are a copy of any page in an earlier slot. A zram
that stores a copy for free would save `zstd` 3 12.0% of the sample's cost on its own (4.4% to 21.5%). On the
pages that are no copy, `zstd` 3 with a reference still saves, mean: cover 16 -1.7%, 64 -3.1%, 256 -5.4%,
1024 -9.2%, all first half -25.9% (-18.8% to -28.7%).

**The sketch's choice against the best**, first 2000 pages of the sample, zsmalloc cost, change against
alone, sketch / best of the K: K = 16: `zstd` 3 -0.5% to -3.3% / -0.9% to -4.0%; K = 1024: -9.2% to -19.0% /
-10.6% to -20.9%. All first half, sketch top-1 / best of the 32 best by sketch: -22.7% to -38.0% / -25.0% to
-40.4%. The sketch is within 0.4 to 2.9 points of trying them all.

The selection matters less than K: "cover" beats "vote" at K = 16 to 256 by 0.7 to 1.2 points, at 1024 they
are the same. The gain about doubles for each 4 times K and is far from "all first half" even at 1024: the pages that
help are spread over the whole dump, not a small set.

Not measured: times (`zstd` 3 with a 4 KiB prefix, `lz4` with a dictionary copies a 16 KiB stream per page in
zram); references chosen and replaced while the device runs, and when a reference is freed; a reference
stored compressed (a fault then decodes two pages); `seqlz` with a prefix (its format has no offsets before
the page); other thresholds, bins or window sizes.

```sh
scan <raw> slots/<d>.slots                 # one byte per slot: 0 zero, 1 same-filled, 2 normal
refs <raw> slots/<d>.slots 1 B/<d>.tsv      # selection, sample, sizes; 52 to 65 s per dump
dups <raw> slots/<d>.slots B/<d>.tsv B/<d>.dup
python3 priceB.py p1 p2 p3 p4 p5 m03 m04 m16
```

Run time, Ryzen 9 7950X, `nice -n 19`, 7 dumps in parallel: 65 s; sketches and index of a first half 0.4 to
1.9 s, candidates 0.6 to 3.7 s more, the rest is compression (the oracle columns most of it).

**Across boots (19 Oct).** zram takes a dictionary only when the device is set up, so references
would come from data of an earlier boot, and Android lays out memory anew at every boot. The 1024
cover references of one dump's first half used on 20 000 pages of a later dump's second half
(`xrefs.cpp`, the same sketch and selection), zsmalloc cost against no reference, net of the
references' memory; "`seqlz-1` estimate" = the reference and the page compressed together by the
16 KiB build at level 1, minus the reference alone (tables of the 16 KiB emulator pages; level 1 so
that no literal table mixes reference and page):

| references from -> used on | boot | `zstd` 3, net | `seqlz-1` estimate, net | `lz4` | any page of the first dump, `zstd` 3 | copies of a page of the first dump | copies of a reference |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| p3 -> p3 | same, first half | -8.5% | -8.9% | -11.4% | -41.8% | 14.8% | 2.3% |
| p5 -> p5 | same, first half | -9.2% | -10.3% | -12.8% | -31.9% | 11.5% | 2.8% |
| 10-04 -> 10-04 | same, first half | -11.5% | -12.3% | -14.7% | -33.6% | 11.2% | 2.7% |
| 10-16 -> 10-16 | same, first half | -14.4% | -15.3% | -19.3% | -37.5% | 14.3% | 5.5% |
| p1 -> p3 | other | -4.7% | -5.0% | -6.9% | -22.3% | 7.6% | 1.3% |
| p2 -> p3 | other | -4.6% | -5.0% | -6.9% | -32.4% | 9.1% | 1.2% |
| p4 -> p5 | other | -6.3% | -7.3% | -9.2% | -28.2% | 7.7% | 1.8% |
| p2 -> p5 | other | -3.8% | -4.2% | -6.9% | -30.6% | 7.1% | 1.3% |
| 10-03 -> 10-04 | other | -5.0% | -5.5% | -8.6% | -32.0% | 31.8% | 2.4% |
| 10-04 -> 10-16 | other, 12 days | -6.7% | -7.0% | -10.5% | -34.4% | 9.9% | 2.4% |
| p2 (13 Oct) -> 10-16 | other | -6.1% | -6.2% | -10.1% | -37.4% | 10.4% | 2.5% |

`lz4` without the references' memory. Across boots the 1024 references save the `seqlz-1` estimate
4.2% to 7.3%, 5.7% on average, also 12 days apart: a new layout costs about half of the gain, not all.
Any page of the earlier boot as the reference still gives `zstd` 3 22% to 37% less, and 7% to 10% of
the pages are copies of a page of the earlier boot (32% from 3rd to 4th October): 1024 references pick
up a small part of that pool. The `seqlz-1` estimate follows `zstd` 3 on every pair.

**A cheaper sketch (19 Oct).** The sketch above hashes every position of a page, about 20 000
instructions per write. With only every 8th to 64th position hashed (`xrefs2.cpp`), the `seqlz-1`
estimate, 1024 references, net, mean over the 4 pairs of one boot / the 7 pairs of two boots: every
position (4089 windows) -11.7% / -5.7%, every 8th -11.0% / -5.3%, every 16th -10.3% / -4.8%, every
32nd -9.7% / -4.3%, every 64th -9.0% / -3.8%. With 256 references, means over all eleven pairs: -4.8%
for every position, -3.7% for every 32nd. `zstd` 3 a few tenths lower. The cheap sketch picks the full
sketch's reference in only 10% to 30% of the pages and is nearly as good: many references fit a page
about equally well. Estimate, not measured: every 32nd position is 128 loads and multiplies and 16
lookups in an index of 16 entries per reference, 0.5 to 1 µs per write on the A55 and about 0.15 on
the A76.

Not measured either: a `seqlz` with references (offsets into the reference, a short form for an exact
copy of a reference) for true sizes, write and cold read times.

```sh
xrefs <raw A> slots/<a>.slots <raw B> slots/<b>.slots 1 XB/<a>-<b>.tsv     # runXB.sh, 11 pairs
xrefs2 <raw A> slots/<a>.slots <raw B> slots/<b>.slots 1 XC/<a>-<b>.tsv    # runXC.sh
python3 priceXB.py <pairs>; python3 priceXC.py <pairs>
```

## File data of an Android 17 image in 4 KiB blocks: `seqlz-3` 0.9 points behind `zstd` 3 at 2.1 times `lz4`'s decode cycles on the A55, not pursued

Status: not pursued, 2026-10-19. Now: current.

*Would seqlz fit a read-only file system such as EROFS? The files of an Android 17 emulator image in
blocks of fixed input size, 40 000 test blocks: `seqlz-3` stores 56.8% of 4 KiB blocks and 53.8% of
16 KiB blocks, `zstd` 3 55.9% and 51.7%, `lz4hc` 12 66.3% and 60.6%, `lz4` 69.2% and 64.8%. On the Mi
9T's A55 `seqlz-3` decodes a 4 KiB block in 29 743 cycles, `lz4` in 13 862, `lz4hc`'s blocks in
13 366, `zstd` 3 in 73 876: 2.1 times `lz4` where `zstd` 3 takes 5.3 times. Tables trained on the
image gain only 0.4 to 0.7 points at level 3. File blocks have three times the literals of swap
pages (2270 against 765 per 4 KiB at level 1's parse, the same number of sequences), and coded
literals are most of seqlz's decode time there. Not pursued: against `lz4hc`, Android's choice for
read speed, it is 14% fewer bytes for about twice the decode time, the flash I/O of a cold read is not
measured, and EROFS needs format work seqlz does not have (fixed-size output, decoding in place,
partial decoding). seqlz in `lib/` through zram comes first.* Code: not committed; `mkblocks.py`,
`blk.c`, `ratio.py`, `eloop.sh` and the results in `~/seqlz-corpus/erofs-exp/`.

Setup: the files of `system`, `system_ext`, `product` and `vendor` of the Android 17 x86-64 emulator
image, split into training and test by file name. Test: 40 000 random blocks of fixed input size, 74%
of them from APKs and JARs. Real EROFS packs a variable amount of input into a fixed 4 KiB of output,
so these sizes compare the codecs but are not EROFS's. A block counts at most its own size,
same-filled blocks 0. seqlz tables trained on the training files with `tools/retrain-tables.py`
(`retrain-4k.log`, `retrain-16k.log`), against the tables of `main` trained on swap pages.

Compressed bytes as % of the input:

| codec | 4 KiB blocks | 16 KiB blocks |
| --- | ---: | ---: |
| `lz4` | 69.2% | 64.8% |
| `lz4hc` 12 | 66.3% | 60.6% |
| `seqlz-1` | 64.0% | 59.7% |
| `seqlz-2` | 58.7% | 55.4% |
| `seqlz-3` | 56.8% | 53.8% |
| `seqlz-3`, tables of `main` | 57.2% | 54.5% |
| `zstd` 3 | 55.9% | 51.7% |
| `zstd` 19 | 52.5% | 47.7% |

4 KiB blocks by kind, tables of `main`, all / APK / `.so` / `.oat` / other: `lz4` 69.2 / 66.3 / 60.7 /
65.1 / 90.2%, `zstd` 3 55.9 / 51.5 / 47.0 / 49.1 / 85.3%, `seqlz-3` 57.2 / 52.9 / 48.4 / 50.8 / 86.1%.

Decode on the Mi 9T, 4 KiB blocks, `seqlz-bench-interleaved` of an NDK build with the kernel's
`lz4` and `zstd` code, the core's clock fixed (A55 cpu2 1.8 GHz, A76 cpu7 2.2 GHz), 6 decode loops
minus 1, cycles from the cycle counter, median of 3 rounds:

| codec | A55 cycles | A55 instructions | A76 cycles |
| --- | ---: | ---: | ---: |
| `lz4` | 13 862 | 9984 | 6226 |
| `lz4hc` 12 | 13 366 | 9229 | 5990 |
| `seqlz-1` | 16 853 | 14 048 | 8900 |
| `seqlz-2` | 27 392 | 24 249 | 12 342 |
| `seqlz-3` | 29 743 | 27 802 | 13 974 |
| `zstd` 3 | 73 876 | 57 568 | 26 063 |
| `zstd` 19 | 76 425 | 67 337 | 30 461 |

The rounds stay within a few percent, two `zstd` 19 rounds on the A55 up to 12% slower. The 10 200
instructions from `seqlz-1` to `seqlz-2` are the coded literals, about 4.5 per literal. On the PC
(x86-64, userspace libraries, 16 KiB blocks) the order is the same: `seqlz-3` 2.5 times `lz4hc`'s
time, `zstd` 3 4.1 times. Against a straight line from `lz4hc` 12 to `zstd` 19, `seqlz-3` stores 5.9
points less on the A55 and 5 on the A76.

Not measured: EROFS itself (fixed-size output clusters, partial decoding, decoding in place, the read
path with flash I/O); clusters of 64 KiB and more, where `lz4hc` gains (5.7 points from 4 to 16 KiB,
`zstd` 3 4.2) and seqlz's offsets stop at 16 KiB; arm64 libraries (the image has x86-64 ones); 16 KiB
blocks on the phone; level 3's own table recounted after training.
