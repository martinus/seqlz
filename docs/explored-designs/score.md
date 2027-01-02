# Explored designs: the score

The entries of one area of the [catalog](../explored-designs.md#catalog). How to read and add them:
[explored-designs.md](../explored-designs.md).

## The designs by the score

Status: measurement, 2026-09-25. Now: Old tables, read-benchmark times that hide branch misses: replaced by 'The score with the swap times' (seqlz-2 to zstd 3: 3.1 and 10.3 bytes per µs); newer bytes in 'The numbers again on 14th October'.

`plan.md` §1.1 replaces the bars C1 to C3 as the target with a score: zsmalloc bytes per page against
the time per page written, `write + r * read + b * recompression`, means over the pages, with `r =
0.34` reads per write from the development machine and `b` the weight of recompression. The designs on
the lower left convex hull of (time, bytes) have the lowest `bytes + lambda * time` for some lambda;
between neighbours the exchange rate in bytes per us is the lambda at which the faster one starts to
win. `seqlz-score` computes it from the logs.

**In the kernel `seqlz-fast-lit` has the lowest score for any lambda from 24 to 150 bytes per us.**
VM of `tools/zram-vm/run.sh`, 20 000 pages per dump, one boot per dump for the 7 devices and one more
per dump for #37, one CPU at a fixed 4.5 GHz; means over the pages of the median of 3 runs, cold reads
with another page before and the compressed data flushed, first dump / second dump, times in us,
`b = 1`:

| codec | bytes per page | write | cold read | recompression | us per page written |
| --- | --- | --- | --- | --- | --- |
| `lz4` | 1 450.4 / 1 754.5 | 5.28 / 5.76 | 2.55 / 2.58 | 0.0 / 0.0 | 6.15 / 6.64 |
| `lzo-rle` | 1 361.1 / 1 678.5 | 5.14 / 5.72 | 2.80 / 2.92 | 0.0 / 0.0 | 6.09 / 6.71 |
| `zstd` | 1 012.3 / 1 197.5 | 13.58 / 14.53 | 5.35 / 5.60 | 0.0 / 0.0 | 15.40 / 16.44 |
| `bytelz` | 1 250.7 / 1 600.5 | 6.09 / 6.65 | 2.71 / 2.81 | 0.0 / 0.0 | 7.01 / 7.61 |
| `seqlz` | 1 147.7 / 1 487.9 | 6.02 / 6.59 | 2.70 / 2.79 | 0.0 / 0.0 | 6.94 / 7.54 |
| `seqlz-lit` | 1 079.9 / 1 398.6 | 6.48 / 7.06 | 2.65 / 2.95 | 0.0 / 0.0 | 7.38 / 8.06 |
| `seqlz-lit+seqlz-opt` | 987.1 / 1 225.9 | 6.47 / 7.07 | 2.83 / 3.02 | 235.6 / 233.1 | 243.04 / 241.18 |
| `seqlz-lit+seqlz-opt`, own tables (#37) | 973.6 / 1 175.6 | 6.42 / 7.07 | 3.00 / 3.31 | 245.2 / 243.7 | 252.65 / 251.89 |

| `b = 1`, from the fastest to the smallest | first dump | second dump |
| --- | --- | --- |
| `lzo-rle` to `seqlz` | 213 bytes for 0.85 us, 252 per us | 191 bytes for 0.83 us, 229 per us |
| `seqlz` to `seqlz-lit` | 68 bytes for 0.45 us, 152 per us | 89 bytes for 0.52 us, 172 per us |
| `seqlz-lit` to `zstd` 3 | 68 bytes for 8.02 us, 8.4 per us | 201 bytes for 8.38 us, 24 per us |
| `zstd` 3 to the own tables of #37, recompressed | 39 bytes for 237 us, 0.2 per us | 22 bytes for 235 us, 0.1 per us |

`lz4` is on the hull of the second dump only, 76 bytes above `lzo-rle` for 0.07 us: the two are the
same speed within the noise of one boot. `bytelz` is behind `seqlz` in both, and `seqlz-opt` with the
fixed tables is not on the hull at any `b` below.

**The weight of recompression decides whether recompression pays.** It takes 233 to 245 us per page,
about 17 times a write with `zstd` 3. At `b = 0.1` the step from `zstd` 3 to the own tables is 2.3 and 1.4
bytes per us, at `b = 0.03` the own tables follow `seqlz-lit` directly with 14 and 30 bytes per us,
and `zstd` 3 drops off the hull; at `b = 0` they follow `lzo-rle` with 287 and 339 bytes per us, and
recompression with `seqlz-opt` is the best choice for every lambda below that. Where recompression is on the hull,
it is with the own tables of #37 and not the fixed ones: 13.5 and 50 bytes smaller, for 0.01 and 0.1
us more of writes and reads per page and 10 us more of recompression. Whether that is worth it depends on how many
pages get recompressed and what the CPU time of an idle CPU costs, energy on a phone and nothing much
on a desktop. #37 stays closed until there is a number for that.

**In userspace the hull is the same.** `seqlz-bench-interleaved`, 20 000 pages per dump, CPU 2 at
4.5 GHz, the mean of each page's median, same-filled pages excluded, zsmalloc cost of the model, times
in us:

| codec | bytes per page | compress | cold decompress | us per page written |
| --- | --- | --- | --- | --- |
| `lz4:1` | 1 411.8 / 1 737.3 | 3.51 / 3.95 | 1.27 / 1.29 | 3.95 / 4.39 |
| `lz4hc:9` | 1 257.1 / 1 560.0 | 36.89 / 31.00 | 1.04 / 1.07 | 37.25 / 31.37 |
| `lzo` | 1 306.6 / 1 631.7 | 3.85 / 4.41 | 1.89 / 1.83 | 4.50 / 5.03 |
| `lzo-rle` | 1 326.1 / 1 646.4 | 2.90 / 3.10 | 1.33 / 1.30 | 3.35 / 3.54 |
| `zstd:-1` | 1 101.3 / 1 449.6 | 7.85 / 8.57 | 3.01 / 3.05 | 8.87 / 9.61 |
| `zstd:3` | 964.6 / 1 163.0 | 12.44 / 13.84 | 3.90 / 4.14 | 13.77 / 15.25 |
| `bdelta:1` | 2 888.6 / 3 404.7 | 3.40 / 3.02 | 0.51 / 0.46 | 3.57 / 3.17 |
| `bytelz` | 1 212.8 / 1 574.7 | 4.72 / 5.30 | 1.57 / 1.65 | 5.26 / 5.86 |
| `seqlz:1` | 1 125.1 / 1 449.9 | 6.86 / 7.88 | 1.91 / 2.08 | 7.51 / 8.59 |
| `seqlz-fast` | 1 106.5 / 1 462.3 | 4.78 / 5.37 | 1.64 / 1.77 | 5.34 / 5.97 |
| `seqlz-fast-lit` | 1 037.6 / 1 368.6 | 3.96 / 4.43 | 1.35 / 1.43 | 4.42 / 4.91 |
| `seqlz-hc:3` | 1 049.2 / 1 350.5 | 17.51 / 19.83 | 1.61 / 1.76 | 18.05 / 20.43 |
| `seqlz-hc-lit:3` | 978.8 / 1 231.6 | 13.22 / 14.68 | 1.34 / 1.49 | 13.68 / 15.19 |
| `seqlz-opt` | 940.7 / 1 198.3 | 253.20 / 251.45 | 1.75 / 1.98 | 253.80 / 252.12 |
| `shuffle-lz4:1` | 1 678.7 / 2 109.1 | 4.45 / 5.13 | 1.73 / 1.67 | 5.04 / 5.69 |
| `spike-branchless` | 2 286.0 / 2 928.6 | 2.37 / 2.26 | 1.93 / 1.53 | 3.02 / 2.77 |
| `spike-slots` | 2 286.0 / 2 928.6 | 1.47 / 1.45 | 1.19 / 0.99 | 1.87 / 1.79 |
| `spike-switch` | 2 286.0 / 2 928.6 | 1.27 / 1.27 | 1.41 / 1.18 | 1.75 / 1.68 |
| `spike-zeroskip` | 2 286.0 / 2 928.6 | 1.24 / 1.26 | 1.40 / 1.21 | 1.72 / 1.67 |
| `zstd-nolit:3` | 1 058.4 / 1 357.5 | 8.49 / 9.69 | 2.42 / 2.58 | 9.32 / 10.57 |

The hull, the same on both dumps up to `zstd` 3: `spike-zeroskip`, `lzo-rle` (590 and 687 bytes per us
from the spike), `seqlz-fast-lit` (268 and 202), `zstd` 3 (7.8 and 19.9). Without zram and zsmalloc the
times are 1.6 to 3 us shorter per page, so the rates are higher than in the VM, the order is the
same. The spike decoders win only for lambda above 590 bytes per us. `zstd -1` is behind
`seqlz-fast-lit` on both axes, `seqlz-hc-lit` just behind the line from `seqlz-fast-lit` to `zstd` 3
(978.8 bytes for 13.68 us against 964.6 for 13.77), `lz4hc` 9 far behind. `seqlz-fast-lit`
compresses faster than `seqlz-fast` here, 3.96 against 4.78 us on the first dump, where in the VM it
is 6.48 against 6.02: the harness times compression by the codec's position in the list, see
[seqlz-fast-lit by the score](format.md#seqlz-fast-lit-by-the-score-no-budget-offsets-in-steps-of-8).

The other designs in this file have no codec in the harness any more, only the size, or ticks from
their own loops: the word model, BΔI, the shuffle, XOR, FSST, BPC, the pair matcher. None of them was
dropped for a p99 alone; they were larger than a codec that was also faster, which the score does not
change.

## Reads per write on phones: 0.73 on a Pixel 9a in daily use, the score uses it

Status: measurement, 2026-10-16. Now: current; 15 minutes of use on 16 Oct gave 0.732 again, and the bursts ([swap-in bursts](#swap-ins-on-a-pixel-9a-in-use-92-of-the-pages-in-bursts-of-1024-or-more-073-reads-per-write-again)).

*The score weighs a read by `r`, the reads per write, and took 0.34 from 27.5 days of the development
machine. A phone is what zram is for, so how often does one read a page back? The Pixel 9a in daily use,
7.1 days since boot: `pswpin` 78 335 824 against `pswpout` 106 938 781, **0.73**, more than twice the
desktop's. `workingset_refault_anon` is 78 332 612, the same within 0.004%, so the swap-ins are pages
that a task faulted on again, not readahead. The score uses 0.73 since: `seqlz-score`'s default and
the plots' are 0.73, `--reads-per-write 0.34` gives the desktop's.* Code: `bench/score.h`, the
`--reads-per-write` of `seqlz-score` and of `tools/plot-*.py`.

`/proc/vmstat` as `adb shell` reads it, without root, Android 17, kernel 6.1.162. The phone has 7.4 GiB
of RAM and 3.7 GiB of zram swap, which was 89% full; 174 pages were swapped out per second on average,
57 GiB a day. The other counts there are, with the source:

| where | `pswpin` / `pswpout` |
| --- | ---: |
| Pixel 9a, daily use, 7.1 days | 0.73 |
| the development machine, a desktop with zram only, 27.5 days (plan.md §1.1 until now) | 0.34 |
| Mi 9T, idle on a desk for 3.06 days after a boot | 0.16 |
| Mi 9T, the scripted sessions p2 to p5 of 12th and 13th October, `hog` holding 1 to 2 GiB | 0.45 to 0.57 |
| Mi 9T, session p1, MIUI's own killer, apps killed instead of swapped | 0.33 |
| Mi 9T, the app test of 5th October, 25 apps | 0.53 to 0.61 |
| Android 13 and 15 emulators, `emuapps.sh`, 3 rounds | 0.57 to 0.63 |

The Mi 9T and the desktop have `vm.page-cluster` 3, so their `pswpin` may count readahead too; the
Pixel's refaults show that its count is pages a task waited for.

**What it changes.** The VM run of [16th October](#the-numbers-again-on-16th-october-all-three-levels-with-lzo-rle-the-readmes-chart),
the mean over the four samples, µs per page written:

| codec | `r = 0.34` | `r = 0.73` |
| --- | ---: | ---: |
| `lz4` | 7.51 | 8.77 |
| `lzo-rle` | 7.48 | 8.91 |
| `seqlz-1` | 7.90 | 9.28 |
| `seqlz-2` | 8.55 | 10.03 |
| `seqlz-3` | 10.63 | 12.16 |
| `zstd` 3 | 16.85 | 19.38 |

`lz4` takes the place of `lzo-rle` at the fast end of the hull, as `lzo-rle`'s swap-ins are 0.46 µs
slower. The levels stay where they are: from `seqlz-1` to `seqlz-2` the exchange rate falls by 12% to
14% per sample, from `seqlz-2` to `seqlz-3` by 2% to 3%. `zstd` 3 loses most, its reads take twice as
long. One person's phone in one week, the only number of a phone in daily use here.

```sh
adb shell 'grep -E "^(pswpin|pswpout|workingset_refault_anon) " /proc/vmstat; cat /proc/uptime'
```

## Swap-ins on a Pixel 9a in use: 92% of the pages in bursts of 1024 or more, 0.73 reads per write again

Status: measurement, 2026-10-16. Now: current.

*The score takes the mean time per page and not p99, because a task that swaps in many pages waits
for all of them. Is that how a phone swaps? `seqlz-swap-bursts` on the Pixel 9a, 15 minutes, about
the second half of them in use, switching between apps: 366 241 pages swapped in and 500 491 out, 0.732
reads per write, the 0.73 of its 7.1 days. Single swap-ins are 114 pages, 0.0% of them; 92% of the pages
came in bursts of 1024 pages and more, 61% in 11 bursts of 8192 and more, the largest 72 621 pages,
284 MiB. A swap-in mostly waits for thousands of decompressions, so the mean is the right measure here.*
Code: `tools/swap-bursts/swap-bursts.c`, an NDK build of `seqlz-swap-bursts`.

`seqlz-swap-bursts` reads `pswpin` and `pswpout` of `/proc/vmstat` every 10 ms, which `adb shell`
can without root, and counts a run of intervals with swap-ins, with gaps of at most 5 intervals, 50 ms,
as one burst:

| burst of pages | bursts | swap-ins | share |
| --- | ---: | ---: | ---: |
| 1 | 114 | 114 | 0.0% |
| 2 to 63 | 379 | 4 687 | 1.3% |
| 64 to 1023 | 91 | 24 916 | 6.8% |
| 1024 to 8191 | 41 | 111 575 | 30.5% |
| 8192 to 16383 | 8 | 100 673 | 27.5% |
| 16384 and more | 3 | 124 276 | 33.9% |

What a burst of 8192 pages costs `seqlz-2` against `lz4`, with the reads of pages seen once of "A current
phone, the Pixel 9a": 0.21 µs more per page on the X4, 1.7 ms per burst; 0.44 µs on the A720, 3.6 ms;
2.16 µs on the A520, 17.7 ms. Not known: which core the swap-ins ran on, how long a burst took (one of
72 621 pages is seconds of reclaim and faults, several waves rather than one launch), and how much of
it is readahead; over the 7.1 days `workingset_refault_anon` equalled `pswpin`, so mostly none. One
window of 15 minutes on one phone.

```sh
cmake --build build-android --target seqlz-swap-bursts
adb push build-android/seqlz-swap-bursts /data/local/tmp/
adb shell /data/local/tmp/seqlz-swap-bursts --interval-ms 10 --gap 5 --seconds 900
```

## The score with the swap times: seqlz-fast-lit's range ends at 155 and 211 bytes per µs instead of 200 and 279

Status: measurement, 2026-10-07. Now: 'Work memory per CPU in the score' adds C5 to these numbers; 'The numbers again on 14th October' has newer bytes; seqlz-3 (kept 15 Oct) now sits between seqlz-2 and zstd 3.

*The score of "The designs by the score" took its times from zram's read and write benchmark, which
decodes every page several times. With the times of a swap-out and a swap-in, each page compressed and
decompressed once, `seqlz-fast-lit` still has the lowest score from 3.2 and 10.4 bytes per µs on, but
only up to 155 and 211 instead of 200 and 279. Its reads are 0.52 and 0.72 µs slower than `lz4`'s in a
fault, and 0.12 and 0.27 in the read benchmark.* `seqlz-score` reads the logs of `MODE=swap` now.

VM of `tools/zram-vm/run.sh` at `986c24e0fe44`, gcc 16.2.1, the backend's prefetch, 20 000 pages per
dump, CPU 2 at 4.5 GHz, boost off, the tables of 7 October. Per dump 2 boots in each mode, in turns,
the means of the two. The read mode: write with another page before, read cold with another page first
and the compressed data flushed, as before. `MODE=swap`: the swap-out with one call per page, the
swap-in with the compressed data flushed. Both are means over the 20 000 pages, the same-filled ones of
the dump included and the 2000 that `MODE=swap` adds left out. The swap times have the kernel's part
in them, about 2.5 µs per write and 1.8 µs per read for every codec, which moves every codec by the same
time and changes no exchange rate. `r = 0.34`, `b = 1`, µs, first dump / second dump:

| codec | bytes per page | write, read mode | cold read, read mode | swap-out | swap-in | µs per page written, read mode | µs per page written, swap |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1450.4 / 1754.5 | 5.25 / 5.76 | 2.64 / 2.63 | 6.41 / 6.99 | 3.23 / 3.27 | 6.16 / 6.66 | 7.51 / 8.10 |
| `lzo-rle` | 1361.1 / 1678.5 | 5.08 / 5.70 | 2.86 / 2.97 | 6.24 / 6.96 | 3.69 / 3.89 | 6.06 / 6.71 | 7.50 / 8.28 |
| `zstd` 3 | 1012.3 / 1197.5 | 13.32 / 14.42 | 5.45 / 5.69 | 14.56 / 15.81 | 6.44 / 6.73 | 15.17 / 16.36 | 16.76 / 18.10 |
| `seqlz-fast` | 1123.7 / 1472.5 | 5.88 / 6.44 | 2.72 / 2.77 | 6.96 / 7.54 | 3.59 / 3.69 | 6.81 / 7.38 | 8.19 / 8.79 |
| `seqlz-fast-lit` | 1037.5 / 1284.5 | 6.30 / 7.06 | 2.76 / 2.90 | 7.46 / 8.32 | 3.75 / 3.99 | 7.24 / 8.05 | 8.74 / 9.68 |

The hull, from the fastest to the smallest, in bytes per µs, read mode / swap:

| | first dump | second dump |
| --- | --- | --- |
| `lz4` to `lzo-rle` | `lzo-rle` is faster in both | 1689 / 422 |
| `lzo-rle` to `seqlz-fast` | 317 / 344 | 307 / 404 |
| `seqlz-fast` to `seqlz-fast-lit` | 200 / 155 | 279 / 211 |
| `seqlz-fast-lit` to `zstd` 3 | 3.2 / 3.1 | 10.5 / 10.3 |

The writes move by about the same time for every codec, `seqlz-fast-lit` is 1.05 µs behind `lz4` on the
first dump in both modes. The reads do not: in a fault `seqlz-fast` and `seqlz-fast-lit` read 0.36 to
0.72 µs slower than `lz4`, in the read benchmark 0.08 to 0.27. "The decoder in a fault, found" has why,
the branch predictor that the read benchmark trains on each page. `lzo-rle` loses as much in a fault,
for some reason, so the step from `lzo-rle` to `seqlz-fast` gets cheaper and the one from `seqlz-fast`
to `seqlz-fast-lit` dearer. The lower end does not move: `seqlz-fast-lit` is 25 and 87 bytes per page
above `zstd` 3 for 8 µs less, and with the tables of 7 October that is 3.1 and 10.3 bytes per µs, not
the 8.4 and 24 above, which had the old tables. In one boot of each dump in swap mode `lz4` and
`lzo-rle` swap places, they are the same speed within the noise of a boot.

`seqlz-fast-lit` is the codec with the lowest score for lambda from 3.1 to 155 bytes per µs on the
first dump and from 10.3 to 211 on the second, with these times. Not measured: the phone's swap times
in the score, and `r` on a phone.

```sh
KARGS=zram.zram_prefetch=8 MODE=swap ALGOS=lz4,lzo-rle,zstd,seqlz,seqlz-lit tools/zram-vm/run.sh <linux tree> <corpus> >swap.log
./build/seqlz-score swap.log
```

## Work memory per CPU in the score: zstd 3 drops off the hull below 27 and 7.9 MiB in zram per CPU

Status: method, 2026-10-14. Now: current.

*C5 was a hard limit, at most `lz4`'s 16 416 bytes of work memory per CPU, and never priced (#203).
In the score it is bytes per CPU × CPUs / pages in zram, added to the bytes per page. That moves one
step of the hull: `zstd` 3 holds 176 160 bytes per CPU more than `seqlz-fast-lit`, and below 27 and 7.9
MiB in zram per CPU, first and second desktop dump, that is more than the 25 and 87 bytes per page it
saves. The steps between `lz4`, `lzo-rle`, `seqlz-fast` and `seqlz-fast-lit` move by 5% at most with 8
CPUs, by 19% with 32 CPUs and 64 MiB.* Code:
`seqlz-score --per-cpu <codec>:<bytes> --device <cpus>:<MiB>`, `bench/score.cpp`; the bytes per
CPU from `bench/kernel_codecs/alloc.c`, which counts what `kmalloc()` and `vmalloc()` hand out.

The bytes per CPU are what the bench's glue allocates for zram's backends at `986c24e0fe44` with zram's
split contexts, 4 KiB pages, both contexts: `lzo-rle` 16 384, `lz4` 20 512, `zstd` 3 192 544 (186 112
asked, the two workspaces from `vzalloc()`), `seqlz-fast` 8192, `seqlz-fast-lit` 16 384. The bytes per
page and the times are the swap columns of
[The score with the swap times](#the-score-with-the-swap-times-seqlz-fast-lits-range-ends-at-155-and-211-bytes-per-µs-instead-of-200-and-279),
not measured again, `r = 0.34`. The hull in bytes per µs, first dump / second dump:

| step | without | 8 CPUs, 64 MiB | 8 CPUs, 256 MiB | 8 CPUs, 1 GiB | 8 CPUs, 4 GiB | 32 CPUs, 64 MiB | 32 CPUs, 1 GiB |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `lz4` to `lzo-rle` | - / 420 | - / 432 | - / 423 | - / 421 | - / 421 | - / 465 | - / 423 |
| `lzo-rle` to `seqlz-fast` | 346 / 402 | 352 / 410 | 348 / 404 | 346 / 403 | 346 / 403 | 369 / 434 | 348 / 404 |
| `seqlz-fast` to `seqlz-fast-lit` | 155 / 213 | 148 / 209 | 154 / 212 | 155 / 213 | 155 / 213 | 127 / 195 | 154 / 212 |
| `seqlz-fast-lit` to `zstd` 3 | 3.1 / 10.3 | off / 0.1 | 0.5 / 7.8 | 2.5 / 9.7 | 3.0 / 10.2 | off / off | 0.5 / 7.8 |

On the first dump `lzo-rle` is faster than `lz4` and stores less, so `lz4` is not on the hull there.
"off" means `zstd` 3 is not on the hull: with 8 CPUs and 64 MiB it holds 86 bytes per page more than
`seqlz-fast-lit` for its work memory, more than the 25 it saves on the first dump, and on the second
it is 1 byte per page smaller for 8.4 µs more. zram's own 3 pages per CPU, the same for every codec,
are left out, they move no exchange rate.

So far no design was dropped for C5 alone, and the score agrees with what C5 decided: nothing on the
hull changes order, only `zstd` 3 leaves it on a machine with little in zram. The fill level is the
open part. How much a phone keeps in zram, and for how long, is not measured. With 1 GiB or more per 8
CPUs only the step to `zstd` 3 moves by more than 1%, from 3.1 to 2.5 and from 10.3 to 9.7 bytes per µs.

## The numbers again, with the format as it is now: reads 0.3 µs faster than on 29th September

Status: measurement, 2026-10-05. Now: Replaced by "The numbers again, with the bit order" (6 Oct) and "The numbers again on 14th October". Its phone numbers lack the compressed-data prefetch (item 7 of "Six choices").

*After the tables of #69, the stream sizes of #71 and the checks of #72, the kernel VM, the hot loop and
the phone again.* Kernel VM of `tools/zram-vm/run.sh`, 20 000 pages per dump, one boot per dump with
all five codecs, CPU 2 at a fixed 4.5 GHz with boost off; means in µs, first dump / second dump, from
`seqlz-score`:

| codec | bytes per page | write | cold read | µs per page written |
| --- | --- | --- | --- | --- |
| `lz4` | 1450.4 / 1754.5 | 5.28 / 5.75 | 2.53 / 2.54 | 6.14 / 6.61 |
| `lzo-rle` | 1361.1 / 1678.5 | 5.11 / 5.69 | 2.73 / 2.83 | 6.04 / 6.65 |
| `zstd` 3 | 1012.3 / 1197.5 | 13.49 / 14.40 | 5.29 / 5.53 | 15.29 / 16.28 |
| `seqlz-fast` | 1122.7 / 1477.0 | 5.89 / 6.41 | 2.63 / 2.74 | 6.79 / 7.34 |
| `seqlz-fast-lit` | 1034.9 / 1330.6 | 6.44 / 7.13 | 2.70 / 2.88 | 7.36 / 8.11 |

On 29th September `seqlz-fast-lit` was 1039 / 1322 bytes, 6.56 / 7.29 µs to write and 2.99 / 3.23 to
read. The reads are 0.29 and 0.35 µs faster, the writes 0.12 and 0.16. The second dump is 9 bytes per
page larger: the tables trained on the desktop's resident pages and a phone dump cost it about 14
bytes, the stream sizes save 5.5. At cold p99 `seqlz-fast-lit` reads in 4.51 and 4.61 µs, `lz4` in 4.72
and 4.71, `lzo-rle` in 5.26 and 5.48; it writes in 11.2 and 11.3 µs, `lz4` in 9.3 and 9.5. On the hull
of the score, `lzo-rle` to `seqlz-fast-lit` is 247 and 238 bytes per µs, `seqlz-fast-lit` to `zstd` 2.8 and
16.3. With `seqlz-fast` on the hull too, `seqlz-fast` to `seqlz-fast-lit` is 153 and 190.

Hot loop, perf over the 2000 page sample of the first dump, the counts of 30 loops minus 10, median of
5 processes, per page:

| codec | compress cycles | decode cycles | decode instructions |
| --- | --- | --- | --- |
| `lz4` | 17 183 | 4992 | 11 899 |
| `lzo-rle` | 15 736 | 6555 | 15 559 |
| `zstd` 3 | 54 037 | 16 489 | 57 296 |
| `seqlz-fast-lit` | 22 076 | 7609 | 25 284 |

On 30th September `seqlz-fast-lit` decoded in 8507 cycles and 28 768 instructions.

The Mi 9T, clocks fixed as in "arm64: on a phone", the harness with all five codecs on 20 000 pages of
the first desktop dump, median of 5 processes, ns, Δ cold p99 against `lz4` with the smallest and largest
of the 5:

| codec | little: cold p50 / p99 | warm p99 | Δ cold p99 | big: cold p50 / p99 | warm p99 | Δ cold p99 |
| --- | --- | --- | --- | --- | --- | --- |
| `lz4` | 7217 / 11 238 | 10 429 | | 2996 / 5194 | 4265 | |
| `lzo-rle` | 7798 / 12 456 | 11 511 | 1205 [1140, 1280] | 3854 / 6678 | 6069 | 1492 [1410, 1611] |
| `zstd` 3 | 26 864 / 48 063 | 43 424 | 36 747 [36 660, 37 417] | 10 238 / 17 945 | 16 820 | 12 625 [12 399, 13 005] |
| `seqlz-fast` | 9118 / 12 847 | 11 244 | 1607 [1543, 1688] | 3471 / 6088 | 4907 | 894 [769, 1015] |
| `seqlz-fast-lit` | 10 291 / 20 430 | 18 831 | 9202 [9113, 9254] | 3554 / 8863 | 6451 | 3719 [3557, 3767] |

`seqlz-fast-lit`'s cold reads were 11 400 / 20 995 on the little core and 4766 / 9226 on the big one in
that section. The gap to `lz4` at cold p99 on the little core is still 9.2 µs: the pages with coded
literals, whose literals the in-order core decodes slowly. Time per page written on the little core:
`lz4` 20.3 µs, `lzo-rle` 20.2, `seqlz-fast` 28.2, `seqlz-fast-lit` 33.1, `zstd` 84.5.

`tools/plot-speed.py` draws docs/seqlz.md's first chart from the VM logs and the hot loop, so that it can
be drawn again.

**In the phone's own kernel, on the same pages as the PC.** The harness on the PC gave writes that do
not hold: `seqlz-fast-lit` 3.40 µs and `seqlz-fast` 4.21, also with the two apart in `--codecs` and
without `zstd`, while each alone wrote in 3.17 and 2.67 µs and the kernel VM had the expected order. Not
looked into further; the comparison of the PC and the phone is in the kernel on both. `seqlz` as a
module for the Mi 9T's Linux 4.14 (`~/opt/mi9t-kernel/mkvar.sh`, which now also copies the tables'
`.inc`), zramphone with the same 20 000 pages of the first desktop dump as the VM, devices taking turns
per page, cold after reading 2 MiB of other data, clocks fixed, µs, p50 / p99, the mean last:

| | `lz4` | `lzo` | `zstd` 3 | `seqlz-fast` | `seqlz-fast-lit` |
| --- | --- | --- | --- | --- | --- |
| memory, % of the pages | 36.0 | 33.1 | 24.6 | 27.5 | 25.2 |
| big, write | 12.4 / 22.2 / 12.0 | 12.9 / 23.2 / 12.7 | 39.8 / 84.4 / 40.0 | 13.8 / 22.1 / 13.1 | 14.5 / 25.3 / 13.9 |
| big, read cold | 7.3 / 9.5 / 7.2 | 8.3 / 14.1 / 8.4 | 26.4 / 39.1 / 25.2 | 9.1 / 12.1 / 8.9 | 10.1 / 16.0 / 10.1 |
| little, write | 30.1 / 58.6 / 30.5 | 32.0 / 54.2 / 32.3 | 136.4 / 376.8 / 145.3 | 35.9 / 62.7 / 35.7 | 39.7 / 77.7 / 39.7 |
| little, read cold | 51.6 / 73.0 / 51.6 | 49.3 / 75.9 / 49.7 | 126.0 / 168.6 / 119.3 | 58.9 / 82.6 / 58.5 | 65.2 / 90.7 / 65.3 |

The order of the devices matters for writes: with `seqlz-fast-lit` right after `seqlz-fast`, which ran
the same matcher on the same page just before, its write on the big core was 13.5 µs, the same as
`seqlz-fast`'s; the table is from a second run with the two apart, `lz4 seqlz lzo seqlz-lit zstd`. On
the score's hull `seqlz-fast-lit` is the best choice from 2.8 to 153 bytes per µs on the PC, from 0.8
to 76 on the big core and from 0.2 to 15 on the little core, with `seqlz-fast` above it up to 36 and
`lzo` above that. `tools/plot-devices.py` draws the three side by side, docs/plots/devices-2026-10-05.svg:

![The codecs on the PC and the phone, in the kernel, 5th October](../plots/devices-2026-10-05.svg)

## All alternatives in one run, 11th November: no `zstd` level stores less than seqlz-2 in less time, WKdm on the hull at the fast end

Status: measurement, 2026-11-11. Now: current but for `seqlz-3`, 25.0% of a page since 22 Dec, so `zstd` 5, 7 and 9 store less than it too ([22nd December](#the-numbers-again-on-22nd-december-in-the-vm-and-on-the-pixel-9a-seqlz-3-13-below-zstd-3-in-57-of-its-time)).

*The alternatives of `docs/why.md` came from runs of 23rd September to 1st November, with older tables
and codecs. Are they the same in one run of today's `main`? One kernel VM run with `lz4`, `lzo-rle`,
`zstd` 3, `lz4hc`, WKdm and the three levels, and two more with `zstd` from -5 to 22, `lz4` and
`seqlz-2` in each as anchors, which agree across the three runs within 0.05 µs. No `zstd` level stores
less than `seqlz-2` in less time: the negative levels store 29.5% to 38.4% of the page against its
26.4% and take 10.35 to 11.50 µs per page written against 8.24, and the levels that store less take
6.85 µs more or more. Only `zstd` 12 and above store less than `seqlz-3`, 23.2% to 23.7% against
24.2%, in 171 to 986 µs. `lz4hc` stores 32.7% in 36.14 µs. WKdm is on the hull at the fast end, 50.1%
in 6.44 µs, with `lzo-rle` and `lz4` within a few bytes per µs of each other next to it: wkdm, `lzo-rle`,
`seqlz-1`, `seqlz-2`, `seqlz-3` at 666, 624, 218 and 33 bytes per µs, the means over the four dumps.
With `lz4`'s own time at 0, the what-if of hardware `lz4`, `seqlz-2` stays the best choice up to 81 to
84 bytes per µs on the four dumps. Times are 16% to 18% lower than on 1st November for the codecs of both runs,
with boost on and a newer kernel tree: compare them within this run only.* Code: `main` at `163f00d`;
`tools/zram-vm/run.sh`, `seqlz-score`.

![seqlz's levels, lz4 and lzo-rle against zstd at every level from -5 to 22, in zram as swap: memory against the swap-out, the cold swap-in and the time per page written](../plots/zstd-levels-1111.svg)

**Setup.** `tools/zram-vm/run.sh` on `finehill` at `5b0764a53235` (a merge of 21st October 2026), gcc
16.2.1, Ryzen 9 7950X, CPU 2 at 4.501 GHz with minimum = maximum, **boost on** (`pc-bench.sh show`:
`boost: 1`; Martin's call, not fixed for this run), `MODE=swap`, `KARGS=zram.zram_prefetch=8`,
`BOOTS=3`, 20 000 pages of each of p3, p5, zram0 and zram0-2026-09-24. Run A:
`ALGOS=lz4,lzo-rle,zstd,lz4hc,wkdm,seqlz-1,seqlz-2,seqlz-3`; run B in two groups,
`lz4,seqlz-2,zstd:-5,zstd:-3,zstd:-1,zstd:1,zstd:2,zstd:5` and
`lz4,seqlz-2,zstd:7,zstd:9,zstd:12,zstd:15,zstd:19,zstd:22`. `seqlz-score` per log, `r = 0.73`, then the
mean over the dumps; the boots' means spread by 0.01 to 0.02 µs. Bytes are zram's memory per page,
µs the time per page written, swap-out + 0.73 swap-ins.

Run A, bytes per page and µs per page written:

| codec | p3 | p5 | zram0 | zram0-2026-09-24 | mean |
| --- | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1408.1, 6.92 | 1366.8, 7.01 | 1450.3, 7.34 | 1754.4, 7.83 | 36.5%, 7.28 |
| `lzo-rle` | 1362.9, 6.90 | 1308.0, 7.05 | 1361.0, 7.42 | 1678.5, 8.13 | 34.9%, 7.38 |
| `zstd` 3 | 998.4, 15.49 | 943.9, 15.40 | 1012.3, 16.33 | 1197.4, 17.37 | 25.3%, 16.15 |
| `lz4hc` | 1273.4, 37.80 | 1212.6, 40.85 | 1293.7, 35.24 | 1584.3, 30.67 | 32.7%, 36.14 |
| `wkdm` | 1747.5, 6.48 | 1663.9, 6.47 | 2107.3, 6.48 | 2687.9, 6.32 | 50.1%, 6.44 |
| `seqlz-1` | 1114.7, 7.32 | 1063.3, 7.39 | 1119.0, 7.89 | 1477.6, 8.40 | 29.1%, 7.75 |
| `seqlz-2` | 1039.5, 7.81 | 994.9, 7.81 | 1032.3, 8.32 | 1264.8, 9.09 | 26.4%, 8.26 |
| `seqlz-3` | 906.6, 10.57 | 891.2, 10.44 | 982.8, 10.81 | 1190.4, 12.04 | 24.2%, 10.96 |

Run B, first group:

| codec | p3 | p5 | zram0 | zram0-2026-09-24 | mean |
| --- | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1408.1, 6.91 | 1366.8, 6.99 | 1450.3, 7.33 | 1754.4, 7.83 | 36.5%, 7.27 |
| `seqlz-2` | 1039.5, 7.78 | 994.9, 7.77 | 1032.3, 8.30 | 1264.8, 9.10 | 26.4%, 8.24 |
| `zstd` -5 | 1472.0, 9.73 | 1415.7, 9.99 | 1551.9, 10.66 | 1858.9, 11.02 | 38.4%, 10.35 |
| `zstd` -3 | 1314.5, 10.22 | 1255.6, 10.49 | 1359.8, 11.22 | 1694.6, 11.72 | 34.3%, 10.91 |
| `zstd` -1 | 1140.1, 10.85 | 1069.8, 11.01 | 1148.9, 11.73 | 1481.4, 12.39 | 29.5%, 11.50 |
| `zstd` 1 | 1008.0, 14.50 | 964.4, 14.53 | 1022.3, 15.30 | 1224.2, 16.04 | 25.8%, 15.09 |
| `zstd` 2 | 1010.2, 14.76 | 959.8, 14.78 | 1024.8, 15.47 | 1234.1, 16.58 | 25.8%, 15.40 |
| `zstd` 5 | 974.8, 27.61 | 917.7, 27.29 | 973.4, 29.15 | 1162.6, 32.67 | 24.6%, 29.18 |

Run B, second group:

| codec | p3 | p5 | zram0 | zram0-2026-09-24 | mean |
| --- | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1408.1, 6.87 | 1366.8, 6.98 | 1450.3, 7.30 | 1754.4, 7.78 | 36.5%, 7.23 |
| `seqlz-2` | 1039.5, 7.74 | 994.9, 7.76 | 1032.3, 8.30 | 1264.8, 9.05 | 26.4%, 8.21 |
| `zstd` 7 | 968.9, 42.15 | 913.0, 42.35 | 971.9, 47.47 | 1159.5, 48.75 | 24.5%, 45.18 |
| `zstd` 9 | 964.6, 62.14 | 910.9, 63.97 | 972.3, 70.49 | 1150.3, 77.23 | 24.4%, 68.46 |
| `zstd` 12 | 929.7, 152.95 | 877.9, 157.53 | 957.0, 178.79 | 1124.5, 195.63 | 23.7%, 171.22 |
| `zstd` 15 | 909.7, 340.28 | 857.7, 363.35 | 936.9, 408.35 | 1100.5, 403.98 | 23.2%, 378.99 |
| `zstd` 19 | 916.8, 680.77 | 857.5, 706.98 | 939.4, 820.36 | 1098.3, 812.57 | 23.3%, 755.17 |
| `zstd` 22 | 914.8, 1006.45 | 854.6, 1021.48 | 936.1, 986.70 | 1096.9, 929.42 | 23.2%, 986.01 |

Means of swap-out / cold swap-in, run A: `lz4` 5.34 / 2.65, `lzo-rle` 5.16 / 3.03, `zstd` 12.25 / 5.34, `lz4hc` 34.30 / 2.52, `wkdm` 4.13 / 3.16, `seqlz-1` 5.63 / 2.90, `seqlz-2` 5.96 / 3.14, `seqlz-3` 8.46 / 3.43

The bytes of `lz4`, `lzo-rle`, `zstd` 3, `seqlz-1` and `seqlz-2` are those of 1st November to the
digit. `seqlz-3` on zram0 is 982.8 instead of 981.6: since 9e5be16 a few pages per sample lose their
deltas where records and bitstream do not fit behind `ENC_REC_AT`, and zram's memory grows by whole
zspages.

The what-if, `seqlz-score --what-if lz4:0` per dump: `lz4` at 0 µs of its own, the next step to
`seqlz-2` at 81.0, 81.5, 82.5 and 83.9 bytes per µs on p3, p5, zram0 and zram0-2026-09-24, then
`seqlz-3` as without it.

Not measured: with boost off; the Mi 9T and the Pixel 9a with these alternatives; `lz4` and `zstd` with
a dictionary in the VM (zram's `algorithm_params` takes one, `init.c` does not set it); `deflate` and
`842`.

```sh
L=<linux tree>; export BOOTS=3 MODE=swap KARGS=zram.zram_prefetch=8
for d in phone-dump/p3 phone-dump/p5 zram0 zram0-2026-09-24; do
    ALGOS=lz4,lzo-rle,zstd,lz4hc,wkdm,seqlz-1,seqlz-2,seqlz-3 tools/zram-vm/run.sh $L ~/seqlz-corpus/$d-sample20000 >A-$(basename $d).log
    ALGOS=lz4,seqlz-2,zstd:-5,zstd:-3,zstd:-1,zstd:1,zstd:2,zstd:5 tools/zram-vm/run.sh $L ~/seqlz-corpus/$d-sample20000 >B1-$(basename $d).log
    ALGOS=lz4,seqlz-2,zstd:7,zstd:9,zstd:12,zstd:15,zstd:19,zstd:22 tools/zram-vm/run.sh $L ~/seqlz-corpus/$d-sample20000 >B2-$(basename $d).log
done
for f in *.log; do ./build/seqlz-score $f; done
./build/seqlz-score --what-if lz4:0 A-p3.log
tools/plot-zstd-levels.py --clock "4.5 GHz, boost on" --source "main of 11th November 2026, 163f00d" \
    --row "Mean over four zram dumps=$(ls A-*.log B1-*.log B2-*.log | paste -sd,)" --out docs/plots/zstd-levels-1111.svg
```

## A kernel build short of memory: 13% faster with `seqlz-2` than with `lz4` at 1280 MiB, 15% faster than with `zstd` 3, and at 1 GiB `lz4` does not finish

Status: measurement, 2026-12-23. Now: current; 1280 MiB again on 1 Jan 2027, the same order ([1st January](#the-numbers-again-on-1st-january-2027-seqlz-2-stores-28-less-than-lz4-in-3-more-time-in-the-vm-seqlz-1-is-smaller-and-faster-than-lz4)).

*Is a whole job faster with seqlz, not only a page? Yes, when memory is short, and more so the shorter it
is. A VM with 16 CPUs builds the kernel with zram as its only swap. With 1.5 GiB `seqlz-2` takes 139.9 s,
`lz4` 149.9 and `zstd` 3 154.7. With 1280 MiB it is 177.5 s against 203.3 and 207.8. With 1 GiB it is
263.7 s against 331.7 of `zstd` 3, and with `lz4` the build fails in 3 of 3 runs, the OOM killer takes a
compiler. With 2 GiB all codecs are within 2%, there is not enough swapping to matter. The three levels of
seqlz are within 1.6% of each other everywhere, so this test does not tell which level to use.* Code:
`tools/zram-build/`, `seqlz` as `tools/kernel-port/port.py` writes it from `c1f7ad2`'s `src/`.

**Setup.** Kernel `4405c18c95d2` (v7.4-rc3), gcc 16.2.1, Ryzen 9 7950X, all cores fixed at 3.6 GHz, the
VM's 16 CPUs on the 16 cores. The VM builds x86-64 `defconfig` of the same tree, `make -j24 vmlinux`, from
an ext4 image into a tmpfs, so the objects and the compilers' memory are swapped, and what zram stores
takes its memory from the build. zram0 with 8 GiB is the only swap, `page-cluster` 0, `swappiness` 100. A
new VM per run, the codecs take turns and each round starts at the next one. No page dump is needed, so
everybody can run it. Mean and range:

| VM's memory | codec | runs | build | CPU time in the kernel | swapped out / in | zram's memory, mean |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 1.5 GiB | `lzo-rle` | 6 | 146.4 s (145.9 to 147.2) | 783 s | 24.7 / 7.0 M pages | 161 MiB |
| | `lz4` | 6 | 149.9 s (148.6 to 150.7) | 823 s | 26.3 / 7.7 M | 184 MiB |
| | `zstd` 3 | 6 | 154.7 s (153.8 to 156.6) | 923 s | 21.2 / 5.7 M | 101 MiB |
| | `seqlz-1` | 6 | 140.6 s (139.1 to 141.8) | 707 s | 21.5 / 5.7 M | 114 MiB |
| | `seqlz-2` | 6 | 139.9 s (139.0 to 140.9) | 698 s | 21.1 / 5.6 M | 105 MiB |
| | `seqlz-3` | 6 | 140.5 s (139.4 to 142.0) | 710 s | 20.8 / 5.5 M | 104 MiB |
| 1280 MiB | `lzo-rle` | 6 | 195.8 s (193.8 to 197.2) | 1421 s | 48.5 / 17.6 M | 224 MiB |
| | `lz4` | 6 | 203.3 s (200.5 to 205.5) | 1516 s | 51.5 / 19.2 M | 256 MiB |
| | `zstd` 3 | 6 | 207.8 s (206.8 to 208.8) | 1659 s | 41.6 / 14.1 M | 134 MiB |
| | `seqlz-1` | 6 | 179.4 s (178.4 to 180.8) | 1211 s | 41.7 / 14.0 M | 145 MiB |
| | `seqlz-2` | 6 | 177.5 s (175.7 to 178.9) | 1195 s | 40.8 / 13.7 M | 136 MiB |
| | `seqlz-3` | 6 | 179.5 s (178.0 to 180.6) | 1226 s | 40.5 / 13.6 M | 134 MiB |
| 1 GiB | `lzo-rle` | 3 | 362.2 s (344.0 to 386.4) | 3339 s | 97.5 / 50.5 M | 337 MiB |
| | `lz4` | 3 | failed after 649, 660 and 895 s | | | |
| | `zstd` 3 | 3 | 331.7 s (331.2 to 332.6) | 2990 s | 72.4 / 31.5 M | 172 MiB |
| | `seqlz-1` | 3 | 267.9 s (266.4 to 269.8) | 2187 s | 72.4 / 31.4 M | 186 MiB |
| | `seqlz-2` | 3 | 263.7 s (262.6 to 264.7) | 2122 s | 71.0 / 30.5 M | 172 MiB |
| | `seqlz-3` | 3 | 267.9 s (266.1 to 269.9) | 2182 s | 70.8 / 30.4 M | 171 MiB |

At 1.5 GiB, at 1280 MiB and at 1 GiB every run of seqlz is faster than every run of the other codecs. The time in the compilers is about the same for all codecs, the difference is in the kernel.
`lz4` takes the least time per page of these, but swaps out 25% and 26% more pages than `seqlz-2`. `zstd` 3 swaps
out about as many as `seqlz-2` and takes twice the time for each.

**How the memory was chosen.** 1.5 GiB and 1280 MiB were tuned with `lz4` alone, before any other codec ran
there. 4 GiB do not swap at all. 2 GiB swap about 3 M pages: one round of all six codecs and two more runs
took 107.4 to 109.3 s, then the series was stopped. 1 GiB was picked after `lz4` had failed there once, in
521 s, so its failures are not a surprise of the series. What the series adds is that `lzo-rle`, `zstd` 3 and
all levels of seqlz finish there in every run.

`zstd` 3 still takes the least of zram's memory at 1.5 GiB and 1280 MiB, 3% less than `seqlz-3` at 1.5 GiB and
0.4% at 1280 MiB.

Not measured: more than one machine, a kernel built with clang, a desktop's mix of programs, `zswap`, a swap
device behind zram. The build's inputs are read over 9p and an image of the host, which a refault pays for.
It is one kind of memory, that of compilers.

```sh
cputune lock 3600MHz -c all
for m in 1536M:6 1280M:6 1024M:3; do
    MEM=${m%:*} ROUNDS=${m#*:} tools/zram-build/run.sh <linux tree> out-${m%:*}
done
```

## What a microsecond and a byte cost a kernel build: 1 µs of write time as much as 60 bytes per page at 1280 MiB, a read 0.7 of a write

Status: measurement, 2026-12-23. Now: one of the four jobs behind the swap cost, 'What a microsecond and a byte cost, in four jobs'.

*The [score](#the-designs-by-the-score) has an open number, lambda, how many bytes per page a microsecond is worth. Can a whole job tell it?
Yes, for that job: `seqlz-2` made slower or larger on purpose, in the [kernel build](#a-kernel-build-short-of-memory-13-faster-with-seqlz-2-than-with-lz4-at-1280-mib-15-faster-than-with-zstd-3-and-at-1-gib-lz4-does-not-finish)
with 1280 MiB. 1 µs more per page written costs the build 2.9 s, 1 µs more per page read 2.0 s, 100 bytes
more per page 4.8 s. So 1 µs of write time is worth 60 bytes per page (95% interval 55 to 67), and a read
counts 0.70 of a write (0.64 to 0.76), what the score has with `r = 0.73`. At 60 bytes per µs the step
from `seqlz-1` to `seqlz-2`, about 200, pays, the one to `seqlz-3`, 49, does not quite.* Code: not in the tree, below.

**Setup.** As the kernel build's, 1280 MiB, all cores at 3.6 GHz, `seqlz:2` only. Its zram backend got three
boot parameters: `ndelay()` after a compression, `ndelay()` before a decompression, and bytes added to the
compressed length, which the decompression takes off again. 5 rounds, the variants in turns. The very first
run, of the unchanged backend, took 187.9 s and all later ones 180.4 to 182.0, the PC was probably in use then.
So round 1 is left out for all variants, decided after 15 of the 30 runs. Mean and range of rounds 2 to 5:

| variant | build | against unchanged | CPU time in the kernel | bytes per page in zram | swapped out / in |
| --- | ---: | ---: | ---: | ---: | ---: |
| unchanged | 181.0 s (180.4 to 182.0) | | 1219 s | 764 | 41.1 / 13.8 M |
| write 2 µs longer | 186.6 s (185.6 to 188.5) | +5.6 s | 1306 s | 762 | 41.1 / 13.8 M |
| write 4 µs longer | 192.4 s (191.3 to 194.0) | +11.4 s | 1397 s | 756 | 40.8 / 13.7 M |
| read 6 µs longer | 192.8 s (192.2 to 193.5) | +11.8 s | 1405 s | 754 | 43.8 / 15.0 M |
| 100 bytes more | 185.7 s (184.4 to 186.6) | +4.7 s | 1279 s | 861 | 42.8 / 14.7 M |
| 200 bytes more | 190.4 s (189.2 to 191.0) | +9.4 s | 1342 s | 958 | 45.1 / 15.8 M |

Both time and bytes cost in proportion, twice as much for twice as much. With round 1 it is 64 bytes per µs (57 to
74) and 0.68 for a read. The interval is from a bootstrap over the runs. A linear fit, build time against write time, read
time and bytes.

**A read costs twice what its count says.** There are only 0.34 reads per write in this build. With slower reads
7% more pages are swapped out too. Why was not looked into; a compiler that waits for a page keeps its other pages in
memory for longer, that would fit.

**It tells the other codecs' times roughly.** With these three numbers and the VM's times per page, scaled from 4.5
to 3.6 GHz, `zstd` 3 should take 33 s more than `seqlz-2` and took 30, `lz4` 20 and took 26, `seqlz-3` 4 and took 2.

Not measured: another amount of memory. From the codecs alone, with less certainty as only `zstd` 3 is much slower than the
rest, it was 82 bytes per µs at 1.5 GiB, 64 at 1280 MiB and 30 at 1 GiB, so the shorter the memory, the more a byte
is worth. Nor another job, a phone, or a delay longer than 6 µs.

## The VM's numbers with the kernel copy, two series, gcc and clang, and on five dumps the tables never saw: the same order, `seqlz-3` 0.5% below `zstd` 3 in 56% of its time

Status: measurement, 2026-12-23. Now: current.

*Do the numbers of [22nd December](#the-numbers-again-on-22nd-december-in-the-vm-and-on-the-pixel-9a-seqlz-3-13-below-zstd-3-in-57-of-its-time) hold when they are measured twice, with clang, with the code the
kernel would get, and on pages from after the training of the tables? Yes. Two series, hours apart, differ by at most
1.1% per dump, codec and compiler. On five dumps the tables were not trained on, `seqlz-2` takes 25.1% of a page in 9.59 µs per page written against 35.5% in
8.82 of `lz4`, and `seqlz-3` 24.3% in 10.64 against 24.4% in 19.17 of `zstd` 3. None of `zstd`'s
levels 3, 1, -1, -3 and -5 gets to seqlz: on the mean each takes more time than `seqlz-3` and more memory.* Code:
`c1f7ad2`, `tools/zram-vm/run.sh` with `PORT=1`.

**Setup.** Kernel `4405c18c95d2` (v7.4-rc3), gcc 16.2.1 and clang 23.1.8, Ryzen 9 7950X, CPU 2 fixed at 4.5
GHz with its boost off, logged every 10 s and never below 4.33 GHz. `PORT=1 BOOTS=6 MODE=swap
KARGS=zram.zram_prefetch=8`, 20 000 pages per dump, 3 boots for the levels of `zstd`. Bytes per page are zram's `mem_used`, µs per page
written are swap-out + 0.73 * cold swap-in, means.

The four dumps of 22nd December (p3, p5, zram0, zram0-2026-09-24), first / second series:

| codec | memory | swap-out, gcc | cold swap-in, gcc | per page written, gcc | clang |
| --- | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 36.5% | 6.36 / 6.38 | 3.19 / 3.20 | 8.68 / 8.72 | 8.66 / 8.67 |
| `lzo-rle` | 34.9% | 6.14 / 6.17 | 3.63 / 3.64 | 8.80 / 8.82 | 9.04 / 9.04 |
| `seqlz-1` | 29.1% | 6.38 / 6.42 | 3.52 / 3.52 | 8.95 / 8.99 | 8.91 / 8.91 |
| `seqlz-2` | 26.4% | 6.78 / 6.80 | 3.75 / 3.76 | 9.51 / 9.55 | 9.56 / 9.56 |
| `seqlz-3` | 25.0% | 7.81 / 7.84 | 3.98 / 3.99 | 10.71 / 10.75 | 10.71 / 10.71 |
| `zstd` 3 | 25.3% | 14.49 / 14.56 | 6.29 / 6.32 | 19.09 / 19.18 | 19.46 / 19.41 |

Five dumps from after the training set of 13th October, gcc, bytes per page and µs per page written:

| codec | Chrome | Firefox | phone | emulator, Android 15 | desktop, 22nd October | mean |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1497.6, 9.09 | 1413.7, 8.96 | 1111.6, 7.79 | 1462.2, 8.86 | 1790.9, 9.40 | 35.5%, 8.82 |
| `lzo-rle` | 1381.5, 9.27 | 1310.2, 9.08 | 1062.7, 7.75 | 1371.7, 8.93 | 1710.4, 9.82 | 33.4%, 8.97 |
| `seqlz-1` | 1083.7, 9.51 | 1026.6, 9.35 | 823.1, 7.94 | 1111.2, 9.10 | 1550.1, 9.72 | 27.3%, 9.12 |
| `seqlz-2` | 1033.6, 9.90 | 959.4, 9.74 | 795.2, 8.23 | 1043.2, 9.57 | 1316.4, 10.52 | 25.1%, 9.59 |
| `seqlz-3` | 994.0, 10.98 | 951.9, 10.57 | 736.6, 9.21 | 990.2, 10.74 | 1296.3, 11.70 | 24.3%, 10.64 |
| `zstd` 3 | 1008.2, 20.12 | 951.9, 19.33 | 770.8, 16.59 | 1017.8, 19.58 | 1244.5, 20.23 | 24.4%, 19.17 |

They are `exp-1016/` `desk-chrome-h2`, `desk-firefox-h2`, `phone-1016-h2`, `emu-a35-b`, and
`zram0-2026-10-22`, 20 000 pages each. The loss: on the last one `seqlz-3` takes 4.2% more memory than
`zstd` 3, as on the other dumps of the desktop's whole zram, 2.3% and 0.3%.

`zstd` at lower levels, the mean over the four dumps of the first table, gcc, in the same boots as `lz4` and
the levels of seqlz:

| codec | memory | swap-out | cold swap-in | per page written |
| --- | ---: | ---: | ---: | ---: |
| `zstd` 1 | 25.8% | 13.32 | 6.40 | 18.00 |
| `zstd` -1 | 29.5% | 10.02 | 5.02 | 13.68 |
| `zstd` -3 | 34.3% | 9.43 | 4.87 | 12.98 |
| `zstd` -5 | 38.4% | 8.90 | 4.71 | 12.34 |
| `lz4` | 36.5% | 6.37 | 3.19 | 8.71 |
| `seqlz-1` | 29.1% | 6.40 | 3.52 | 8.97 |
| `seqlz-2` | 26.4% | 6.78 | 3.76 | 9.53 |
| `seqlz-3` | 25.0% | 7.83 | 3.99 | 10.74 |

The times are 7% to 8% below those of 22nd December for every codec but `zstd`, 5% there; the kernel tree is the same, the
backend is now `port.py`'s and not `src/` with the VM's. What of it makes `lz4` faster too is not known, so times compare within a run only.

Not measured: p99, the page cache of a real swap-in burst, an Intel CPU, the tree the series will be based on.

## The numbers again on 22nd December in the VM and on the Pixel 9a: seqlz-3 1.3% below zstd 3 in 57% of its time

Status: measurement, 2026-12-22. Now: the VM again on 1 Jan 2027 with a faster seqlz ([1st January](#the-numbers-again-on-1st-january-2027-seqlz-2-stores-28-less-than-lz4-in-3-more-time-in-the-vm-seqlz-1-is-smaller-and-faster-than-lz4)), its chart of this day is `docs/plots/levels-vm-2026-12-22.svg`; the Pixel 9a: current; measured twice more and on five more dumps on 23 Dec ([again](#the-vms-numbers-with-the-kernel-copy-two-series-gcc-and-clang-and-on-five-dumps-the-tables-never-saw-the-same-order-seqlz-3-05-below-zstd-3-in-56-of-its-time)).

*The VM's and the Pixel 9a's numbers were from 1st November, before level 3 lost its lazy step, took its
own table only from 1280 literals and priced its literals by a sample. Again with `main` at `8e08cb6`:
in the kernel VM, `MODE=swap`, the mean over the four dumps, `seqlz-2` stores 26.4% of a page in 10.30 µs
per page written against `lz4`'s 36.5% in 9.46, 28% less memory for 9% more time (13% on 1st November).
`seqlz-3` stores 25.0% in 11.50 µs, 1.3% less than `zstd` 3's 25.3% in 57% of its 20.09 µs; on 1st
November it was 4.4% less in 70%. That is the trade of December: 3.2% more memory for level 3, and a step
from `seqlz-2` to `seqlz-3` at 49 bytes per µs instead of 26. The loss: on both desktop dumps `seqlz-3`
now takes more memory than `zstd` 3, 0.3% and 2.3%. On the Pixel 9a, on pages of a phone, it stores 5.7%
less than `zstd` 3 in 44%, 47% and 42% of its time on the X4, the A720 and the A520.* Code: `main` at
`8e08cb6`; charts `docs/plots/levels-vm.svg` and `pixel-cores.svg`, those of 1st November are
`levels-vm-2026-11-01.svg` and `pixel-cores-2026-11-01.svg`; `tools/plot-cores.py` has more room for its
footer, which matplotlib 3.11 sets wider.

**Kernel VM.** `tools/zram-vm/run.sh` at kernel `4405c18c95d2`, gcc 16.2.1, Ryzen 9 7950X, CPU 2 at 4.5
GHz with its boost off, `ALGOS=lz4,lzo-rle,zstd,seqlz-1,seqlz-2,seqlz-3 BOOTS=3 MODE=swap
KARGS=zram.zram_prefetch=8`, 20 000 pages per dump. `seqlz-score` per dump, bytes per page and µs per page
written at `r = 0.73`:

| codec | p3 | p5 | zram0 | zram0-2026-09-24 | mean |
| --- | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1408.1, 9.19 | 1366.8, 9.15 | 1450.3, 9.44 | 1754.4, 10.04 | 36.5%, 9.46 |
| `lzo-rle` | 1362.9, 9.12 | 1308.0, 9.22 | 1361.0, 9.57 | 1678.5, 10.40 | 34.9%, 9.58 |
| `seqlz-1` | 1114.7, 9.41 | 1063.3, 9.36 | 1119.0, 9.83 | 1477.6, 10.39 | 29.1%, 9.75 |
| `seqlz-2` | 1039.5, 9.94 | 994.9, 9.82 | 1032.3, 10.31 | 1264.8, 11.14 | 26.4%, 10.30 |
| `seqlz-3` | 942.6, 11.32 | 914.0, 11.04 | 1015.1, 11.30 | 1224.4, 12.35 | 25.0%, 11.50 |
| `zstd` 3 | 998.4, 19.58 | 943.9, 19.27 | 1012.3, 20.01 | 1197.4, 21.48 | 25.3%, 20.09 |

Means of swap-out and cold swap-in: `lz4` 7.00 / 3.36 µs, `lzo-rle` 6.80 / 3.80, `seqlz-1` 7.08 / 3.66,
`seqlz-2` 7.46 / 3.89, `seqlz-3` 8.49 / 4.12, `zstd` 3 15.34 / 6.49. Hull of the means: `lz4`,
`seqlz-1`, `seqlz-2`, `seqlz-3` at 1030, 200 and 49 bytes per µs; on the two desktop dumps `zstd` 3 is on
it too, after `seqlz-3` at 0.3 and 3.0. `lz4` takes 8% more time than on 1st November with a newer kernel
tree, and the first step of the hull is only 0.29 µs wide, so 1030 is a rough number and times compare
within this run only. The swap-ins of a codec's boots spread by 0.01 to 0.12 µs, the swap-outs by 0.01 to
0.82, all codecs of a boot together.

The bench's model of zsmalloc says 0.4% more than `zstd` 3 on zram0-2026-09-24, not 2.3%, and less than
`zstd` 3 on zram0. These here are zram's own `mem_used`; why the two differ by so much was not looked into.

**Pixel 9a.** `tools/phone-cores.sh` with an NDK r30 build, cpu7 (X4), cpu4 (A720), cpu0 (A520), 3 rounds;
sizes from the run on `p3-sample20000`, times from `ONCE=1` on `p3-sample20000-nosame`. Clocks not fixed (no
root), every run ended at 3105, 2600 and 1849 MHz, the battery at 31.3 to 32.3 C. µs per page, write / cold
read, and per page written:

| codec | bytes per page | X4 | A720 | A520 |
| --- | ---: | --- | --- | --- |
| `lz4` | 1364.0 | 4.44 / 1.47, 5.51 | 4.95 / 1.82, 6.28 | 12.18 / 3.78, 14.94 |
| `lzo-rle` | 1312.7 | 4.13 / 1.77, 5.42 | 4.52 / 2.12, 6.07 | 11.29 / 4.68, 14.71 |
| `seqlz-1` | 1071.1 | 4.28 / 1.55, 5.41 | 5.03 / 2.01, 6.50 | 15.87 / 5.16, 19.64 |
| `seqlz-2` | 994.5 | 4.58 / 1.74, 5.85 | 5.48 / 2.38, 7.22 | 17.33 / 6.24, 21.88 |
| `seqlz-3` | 897.5 | 5.75 / 2.22, 7.37 | 6.81 / 3.01, 9.01 | 21.60 / 7.65, 27.18 |
| `zstd` 3 | 951.4 | 13.19 / 5.04, 16.86 | 14.85 / 5.85, 19.12 | 52.54 / 16.93, 64.91 |

`lz4` and `zstd` 3 are within 2% of 1st November on every core. `seqlz-3` takes 28%, 29% and 33% less time
than then for 3.0% more bytes, `seqlz-2` 6%, 6% and 11% less for the same bytes. On the X4 `seqlz-1` is as fast
as `lz4` and `lzo-rle`; on the A520 it takes 31% more time than `lz4`, `seqlz-2` 46% more.

Not measured: zram in the Pixel's kernel; read mode, p99 and the hot loop, whose charts are of 1st November;
the `zstd` levels of 11th November next to today's level 3.

```sh
ALGOS=lz4,lzo-rle,zstd,seqlz-1,seqlz-2,seqlz-3 BOOTS=3 MODE=swap KARGS=zram.zram_prefetch=8 \
    tools/zram-vm/run.sh <linux tree> ~/seqlz-corpus/phone-dump/p3-sample20000 >swap-p3.log   # and p5, zram0, zram0-2026-09-24
./build/seqlz-score swap-p3.log >swap-p3.score
python3 tools/plot-readme.py --title "zram in a kernel VM, mean over four zram dumps" --note "..." \
    --out docs/plots/levels-vm.svg swap-p3.score swap-p5.score swap-zram0.score swap-zram0-2026-09-24.score
tools/phone-cores.sh <android build> ~/seqlz-corpus/phone-dump/p3-sample20000 "7 4 0" >cores.log
ONCE=1 tools/phone-cores.sh <android build> ~/seqlz-corpus/phone-dump/p3-sample20000-nosame "7 4 0" >once.log
```

## The numbers again on 1st November: seqlz-3 4.4% below zstd 3 in 70% of its time, the README's charts

Status: measurement, 2026-11-01. Now: again on 22 Dec with the greedy level 3, the VM and the Pixel 9a ([22nd December](#the-numbers-again-on-22nd-december-in-the-vm-and-on-the-pixel-9a-seqlz-3-13-below-zstd-3-in-57-of-its-time)) and the Mi 9T ([greedy level 3](level3.md#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)); the charts of this day are `docs/plots/levels-vm-2026-11-01.svg`, `levels-phone-2026-11-01.svg` and `pixel-cores-2026-11-01.svg`; read mode and hot loop again on 1 Jan 2027 ([1st January](#the-numbers-again-on-1st-january-2027-seqlz-2-stores-28-less-than-lz4-in-3-more-time-in-the-vm-seqlz-1-is-smaller-and-faster-than-lz4)).

*Every number of the README, `docs/seqlz.md` and `docs/plan.md` measured again with `main` at `c8f8c3f`,
after the changes of 23rd October to 1st November: the deltas priced on every 11th literal, the coding
thresholds of 35 and 19 bytes, own tables from 32 bytes saved, level 2's table from a sample with the
streams in slots, the deltas undone 16 bytes at a time, level 2's coder without the pricing branch,
`src/` as the kernel copy. Kernel VM, `MODE=swap`, the mean over the four dumps: `seqlz-2` 26.4% of a
page in 9.88 µs per page written (26.5% in 10.52 on 22nd October), `seqlz-3` 24.2% in 13.43 (24.4% in
14.42), `zstd` 3 25.3% in 19.30 (20.02), `lz4` 36.5% in 8.73 (9.25). Every codec got faster, `lz4` by
5.6%, so the times compare only within a run: against `lz4` `seqlz-2` stays at 1.13 times its time,
`seqlz-3` went from 72% to 70% of `zstd` 3's. On the Mi 9T, against 23rd October, `seqlz-2` and
`seqlz-3` are 4.4% faster per page written on the A55, where `lz4` moved by 1.3% in the same run, and
`seqlz-3` 2.7% faster on the A76; `seqlz-3` stores 871.1 bytes per page, 8.4% less than `zstd` 3, in 50%
and 46% of its time. On the Pixel 9a `seqlz-3` takes 61% to 66% of `zstd` 3's time (63% to 68% on 23rd
October), `seqlz-1` is as fast as `lz4` on the X4.* Code: `main` at `c8f8c3f`; charts
`docs/plots/levels-vm.svg`, `levels-phone.svg`, `pixel-cores.svg`, `seqlz-speed.svg`,
`seqlz-codecs.svg`; `tools/plot-speed.py`'s note now says how the hot loop is measured.

**Kernel VM.** `tools/zram-vm/run.sh` at kernel `986c24e0fe44`, gcc 16.2.1, Ryzen 9 7950X, CPU 2 at
4.5 GHz, boost off, `ALGOS=lz4,lzo-rle,zstd,seqlz-1,seqlz-2,seqlz-3 BOOTS=3`, 20 000 pages per dump.
`MODE=swap` with `KARGS=zram.zram_prefetch=8` on p3, p5, zram0 and zram0-2026-09-24, `seqlz-score` per
dump, bytes per page and µs per page written at `r = 0.73`:

| codec | p3 | p5 | zram0 | zram0-2026-09-24 | mean |
| --- | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1408.1, 8.31 | 1366.8, 8.39 | 1450.3, 8.75 | 1754.4, 9.47 | 36.5%, 8.73 |
| `lzo-rle` | 1362.9, 8.26 | 1308.0, 8.42 | 1361.0, 8.89 | 1678.5, 9.79 | 34.9%, 8.84 |
| `seqlz-1` | 1114.7, 8.69 | 1063.3, 8.78 | 1119.0, 9.35 | 1477.6, 10.03 | 29.1%, 9.21 |
| `seqlz-2` | 1039.5, 9.37 | 994.9, 9.34 | 1032.3, 9.93 | 1264.8, 10.89 | 26.4%, 9.88 |
| `seqlz-3` | 906.6, 12.86 | 891.4, 12.67 | 981.6, 13.30 | 1190.4, 14.87 | 24.2%, 13.43 |
| `zstd` 3 | 998.4, 18.64 | 943.9, 18.37 | 1012.3, 19.24 | 1197.4, 20.93 | 25.3%, 19.30 |

Means of swap-out and cold swap-in: `lz4` 6.40 / 3.19 µs, `lzo-rle` 6.18 / 3.65, `seqlz-1` 6.66 / 3.49,
`seqlz-2` 7.12 / 3.78, `seqlz-3` 10.42 / 4.12, `zstd` 3 14.63 / 6.39. Hull of the means: `lz4`,
`seqlz-1`, `seqlz-2`, `seqlz-3` at 624, 165 and 26 bytes per µs. A boot's swap-in means spread by
0.02 to 0.09 µs.

Read mode, the same codecs on zram0 / zram0-2026-09-24, means in µs, p99 in brackets:

| codec | bytes per page | write | cold read | per page written |
| --- | --- | --- | --- | --- |
| `lz4` | 1450 / 1755 | 5.31 (9.32) / 5.79 (9.56) | 2.53 (4.02) / 2.51 (4.00) | 7.16 / 7.62 |
| `lzo-rle` | 1361 / 1679 | 5.12 (9.65) / 5.69 (9.77) | 2.75 (4.47) / 2.81 (4.74) | 7.12 / 7.75 |
| `seqlz-1` | 1119 / 1478 | 5.68 (9.21) / 6.18 (9.49) | 2.68 (4.35) / 2.67 (4.24) | 7.63 / 8.13 |
| `seqlz-2` | 1032 / 1265 | 6.02 (10.62) / 6.71 (10.63) | 2.77 (4.59) / 2.90 (4.61) | 8.05 / 8.83 |
| `seqlz-3` | 982 / 1191 | 9.25 (19.07) / 10.41 (19.07) | 3.05 (7.06) / 3.23 (6.62) | 11.47 / 12.77 |
| `zstd` 3 | 1012 / 1198 | 13.51 (23.71) / 14.52 (24.06) | 5.36 (9.26) / 5.86 (9.78) | 17.42 / 18.80 |

Hot loop on zram0, `perf stat -e cycles:u,instructions:u` of `seqlz-bench-interleaved --decode-loop 30`
minus `--decode-loop 10`, per loop and page, `--compress` for the compress cycles: `lz4` 16 737
compress, 4915 decode, 11 763 decode instructions; `lzo-rle` 15 394, 6398, 15 333; `zstd` 3 52 363,
16 494, 56 347; `seqlz-2` 19 459, 6888, 25 299.

**Mi 9T.** `tools/zram-phone/run.sh` with `BUS=1 COOL=45 ROUNDS=3`, `CODECS="lz4 zstd seqlz-a-1
seqlz-a-2 seqlz-a-3"`, the 19 775 pages of p3 (`p3-sample20000-nosame`), a module of `c8f8c3f` with NDK
r21e's clang 9; sizes from `seqlz-bench-interleaved --no-timing` on the same pages. Every run held its
clock; the clusters were at 34.1 to 51.2 C after the runs. Means of 3 rounds, µs:

| codec | bytes per page | A76 write / warm / cold | A76 per page written | A55 write / warm / cold | A55 per page written |
| --- | ---: | --- | ---: | --- | ---: |
| `lz4` | 1364.0 | 10.14 / 3.68 / 6.10 | 14.59 | 25.46 / 8.91 / 24.04 | 43.01 |
| `seqlz-1` | 1071.1 | 10.40 / 3.87 / 7.03 | 15.53 | 27.99 / 11.32 / 28.75 | 48.98 |
| `seqlz-2` | 994.5 | 11.35 / 4.55 / 8.30 | 17.41 | 30.96 / 12.97 / 31.34 | 53.84 |
| `seqlz-3` | 871.1 | 18.31 / 5.74 / 10.08 | 25.67 | 48.46 / 15.65 / 37.51 | 75.84 |
| `zstd` 3 | 951.4 | 35.90 / 16.05 / 20.75 | 51.05 | 114.55 / 39.24 / 69.52 | 165.30 |

On 23rd October, per page written, A76 / A55: `lz4` 14.61 / 43.58, `seqlz-1` 15.63 / 49.52, `seqlz-2`
17.42 / 56.31, `seqlz-3` 26.38 / 79.33 at 874.9 bytes, `zstd` 3 51.35 / 165.73. Hull on the A76: `lz4`,
`seqlz-1`, `seqlz-2`, `seqlz-3` at 311, 41 and 15 bytes per µs; on the A55 49, 16 and 5.6.

**Pixel 9a.** `tools/phone-cores.sh` with an NDK r30 build of `c8f8c3f`, cpu7 (X4), cpu4 (A720), cpu0
(A520), 3 rounds; sizes from the run on `p3-sample20000`, times from `ONCE=1` on
`p3-sample20000-nosame`. Clocks not fixed (no root), every run ended at 3105, 2600 and 1849 MHz; the
battery was at 36.9 C at the start and 32.1 C at the end, against 27 to 28 C on 23rd October. µs per
page, write / cold read:

| codec | bytes per page | X4 | A720 | A520 |
| --- | ---: | --- | --- | --- |
| `lz4` | 1364.0 | 4.48 / 1.54 | 4.95 / 1.73 | 12.04 / 3.65 |
| `lzo-rle` | 1312.7 | 4.16 / 1.74 | 4.52 / 2.07 | 11.27 / 4.69 |
| `seqlz-1` | 1071.1 | 4.45 / 1.53 | 5.30 / 2.07 | 17.85 / 5.21 |
| `seqlz-2` | 994.5 | 4.95 / 1.75 | 5.92 / 2.45 | 20.03 / 6.39 |
| `seqlz-3` | 871.1 | 8.52 / 2.42 | 10.29 / 3.23 | 34.51 / 8.29 |
| `zstd` 3 | 951.4 | 13.23 / 5.17 | 14.83 / 5.83 | 53.00 / 16.76 |

Per page written, X4 / A720 / A520: `lz4` 5.60 / 6.21 / 14.70, `seqlz-1` 5.57 / 6.81 / 21.65, `seqlz-2`
6.23 / 7.71 / 24.69, `seqlz-3` 10.29 / 12.65 / 40.56, `zstd` 3 17.00 / 19.09 / 65.23.

Not measured: zram in the Pixel's kernel; the VM with clang.

```sh
ALGOS=lz4,lzo-rle,zstd,seqlz-1,seqlz-2,seqlz-3 BOOTS=3 MODE=swap KARGS=zram.zram_prefetch=8 \
    tools/zram-vm/run.sh <linux tree> ~/seqlz-corpus/phone-dump/p3-sample20000 >swap-p3.log   # and p5, zram0, zram0-2026-09-24
./build/seqlz-score swap-p3.log >swap-p3.score
tools/plot-readme.py --title "zram in a kernel VM, mean over four zram dumps" --note "..." \
    --out docs/plots/levels-vm.svg swap-p3.score swap-p5.score swap-zram0.score swap-zram0-2026-09-24.score
ALGOS=lz4,lzo-rle,zstd,seqlz-1,seqlz-2,seqlz-3 BOOTS=3 tools/zram-vm/run.sh <linux tree> ~/seqlz-corpus/zram0-sample20000 >read-zram0.log
tools/plot-speed.py --hot hot.tsv --hot-title "Hot loop, 23rd Sep dump" --run "23rd Sep=read-zram0.log" \
    --run "24th Sep=read-zram0-2026-09-24.log" --source "main of 1st November 2026, c8f8c3f" --out docs/plots/seqlz-speed.svg
tools/plot-codecs.py --run "zram dump of 23 Sep=read-zram0.log" --run "zram dump of 24 Sep=read-zram0-2026-09-24.log" \
    --skip seqlz-1 --source "main of 1st November 2026, c8f8c3f" --out docs/plots/seqlz-codecs.svg
tools/plot-levels.py mi9t-summary.txt sizes-p3.txt docs/plots/levels-phone.svg   # the script is in the tag three-levels
```

## The numbers again on 16th October, all three levels with lzo-rle: the README's chart

Status: measurement, 2026-10-16. Now: Numbers again on 1 Nov with `c8f8c3f` ([1st November](#the-numbers-again-on-1st-november-seqlz-3-44-below-zstd-3-in-70-of-its-time-the-readmes-charts)).

*The README's chart and table: `lz4`, `lzo-rle`, `zstd` 3 and the three levels in one kernel VM run,
the mean over the four VM samples. With the phone's `r = 0.73`, which the chart has, `lz4`, `seqlz-1`,
`seqlz-2`, `seqlz-3` and `zstd` 3 are on the hull of the means, at 597, 145, 21 and 0.2 bytes per µs;
with the desktop's 0.34 `lzo-rle` instead of `lz4`, at 570, 165, 22 and 0.24.* Code: `tools/plot-readme.py`, `docs/plots/levels-vm.svg`.

`tools/zram-vm/run.sh` at `986c24e0fe44`, `MODE=swap`, `BOOTS=3`, `KARGS=zram.zram_prefetch=8`, CPU 2 of
the Ryzen 9 7950X at 4.5 GHz, boost off, gcc 16.2.1, the code of `e94514e`. Bytes per page from
`mm_stat`, swap-out and cold swap-in in µs, time per page written = swap-out + r × swap-in, means
of 3 boots from `seqlz-score`, then the mean over p3, p5, 23rd and 24th September:

| codec | bytes per page | % of 4 KiB | swap-out | swap-in | per page written, `r = 0.34` | `r = 0.73` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1494.9 | 36.5 | 6.41 | 3.23 | 7.51 | 8.77 |
| `lzo-rle` | 1427.6 | 34.9 | 6.22 | 3.69 | 7.48 | 8.91 |
| `zstd` 3 | 1038.0 | 25.3 | 14.64 | 6.49 | 16.85 | 19.38 |
| `seqlz-1` | 1193.7 | 29.1 | 6.70 | 3.53 | 7.89 | 9.28 |
| `seqlz-2` | 1084.5 | 26.5 | 7.26 | 3.79 | 8.55 | 10.03 |
| `seqlz-3` | 1039.5 | 25.4 | 9.29 | 3.94 | 10.63 | 12.16 |

At `r = 0.34` per dump `zstd` 3 is on the hull only on p5 and 24th September, after `seqlz-3`, and `lz4`
only on 24th September, where `lzo-rle` is slower. `seqlz-2`'s and `seqlz-3`'s swap-ins are 18% and 22% slower
than `lz4`'s, as in "Level 3, a lazy matcher".

```sh
ALGOS=lz4,lzo-rle,zstd,seqlz-1,seqlz-2,seqlz-3 BOOTS=3 MODE=swap KARGS=zram.zram_prefetch=8 \
    tools/zram-vm/run.sh <linux tree> ~/seqlz-corpus/phone-dump/p3-sample20000 >p3.log    # and p5, zram0, zram0-2026-09-24
./build/seqlz-score p3.log >p3.score
tools/plot-readme.py --title "..." --note "..." --out docs/plots/levels-vm.svg p3.score p5.score zram0.score zram0-2026-09-24.score
```

## The numbers again on 14th October: 0.5% and 4.7% smaller than on 5th October, writes 0.3 µs faster

Status: measurement, 2026-10-14. Now: Predates 15 Oct: "Level 3, a lazy matcher" added seqlz-3, "The matcher without its step back" made writes 1% to 2% faster in the VM; all three levels with lzo-rle in one run on 16 Oct ([16th October](#the-numbers-again-on-16th-october-all-three-levels-with-lzo-rle-the-readmes-chart)).

*The kernel VM and the hot loop with the code and the tables of 14th October, for the two charts of
docs/seqlz.md.* Kernel VM of `tools/zram-vm/run.sh`, 20 000 pages per dump, 3 boots per dump with all
five codecs, CPU 2 at a fixed 4.5 GHz with boost off; the means over the boots, µs, first dump / second
dump, from `seqlz-score`:

| codec | bytes per page | write | cold read | µs per page written |
| --- | --- | --- | --- | --- |
| `lz4` | 1450.4 / 1754.5 | 5.28 / 5.76 | 2.65 / 2.63 | 6.18 / 6.65 |
| `lzo-rle` | 1361.1 / 1678.5 | 5.11 / 5.70 | 2.87 / 2.94 | 6.08 / 6.70 |
| `zstd` 3 | 1012.3 / 1197.5 | 13.45 / 14.47 | 5.46 / 5.72 | 15.31 / 16.41 |
| `seqlz-fast` | 1118.4 / 1462.3 | 5.69 / 6.15 | 2.71 / 2.73 | 6.61 / 7.08 |
| `seqlz-fast-lit` | 1029.7 / 1268.5 | 6.13 / 6.82 | 2.80 / 2.97 | 7.08 / 7.83 |

On 5th October `seqlz-fast-lit` was 1034.9 / 1330.6 bytes and wrote in 6.44 / 7.13 µs. The cold reads
do not compare with that day's: `lz4`, whose code did not change, reads in 2.65 and 2.63 µs now, 2.53
and 2.54 then. Within one run `seqlz-fast-lit` reads cold 0.15 and 0.34 µs slower than `lz4`, 0.17
and 0.34 then. At cold p99 it reads in 4.66 and 4.74 µs, `lz4` in 4.90 and 4.68, `lzo-rle` in 5.55 and
5.61; it writes in 10.7 and 10.9 µs, `lz4` in 9.2 and 9.5. On the hull, `lzo-rle` to `seqlz-fast` is
458 and 571 bytes per µs, `seqlz-fast` to `seqlz-fast-lit` 189 and 258, `seqlz-fast-lit` to `zstd` 2.1
and 8.3.

Hot loop, perf over the 2000 page sample of the first dump, the counts of 30 loops minus 10, median of
5 processes, per page:

| codec | compress cycles | decode cycles | decode instructions |
| --- | --- | --- | --- |
| `lz4` | 17 168 | 5000 | 11 898 |
| `lzo-rle` | 15 849 | 6581 | 15 558 |
| `zstd` 3 | 53 458 | 16 587 | 57 295 |
| `seqlz-fast-lit` | 20 412 | 7137 | 26 126 |

`lz4`, `lzo-rle` and `zstd` 3 are within 1.1% of 5th October; `seqlz-fast-lit` compresses in 8% fewer
cycles and decodes in 6% fewer, with 3% more instructions. `tools/plot-codecs.py` takes the mean over
the boots of a log of `BOOTS=n` now, and both charts say how many boots they show.

## A search server and a browser short of memory: `seqlz-2` 16% to 27% faster than `lz4`, `lzo-rle` and `zstd` 3 at the tight size, 4% to 26% at the moderate one

Status: measurement, 2026-12-30. Now: current; the tight sizes again on 1 Jan 2027, `seqlz-2` 18% to 28% ahead ([1st January](#the-numbers-again-on-1st-january-2027-seqlz-2-stores-28-less-than-lz4-in-3-more-time-in-the-vm-seqlz-1-is-smaller-and-faster-than-lz4)).

*The [kernel build](#a-kernel-build-short-of-memory-13-faster-with-seqlz-2-than-with-lz4-at-1280-mib-15-faster-than-with-zstd-3-and-at-1-gib-lz4-does-not-finish)
is one job, and compilers start and end all the time. Is seqlz faster than both `lz4` and `zstd` 3 for programs that keep
their memory and come back to it, too? Yes. `seqlz-2` was the fastest in 6 of 6 rounds against each of them, in both jobs and
at both sizes of the VM. With tight memory it takes 27% and 21% less time than `lz4` (search, tabs) and 16% and 25% less than
`zstd` 3, with a moderate shortage 4% to 5% less than `lz4` and 10% and 26% less than `zstd` 3. `seqlz-3` takes 1% to 4% more time
than `seqlz-2` everywhere, and as long as `lz4` with the tabs at 1280 MiB.* Code: `tools/zram-build/` with `JOB=search`
(`search.py`) and `JOB=tabs` (`tabs.js`, `pages.sh`).

**Setup.** As the kernel build's, the same kernel `4405c18c95d2` (v7.4-rc3, `zstd` 1.5.7), gcc 16.2.1, Ryzen 9 7950X, all
cores fixed at 3.6 GHz, but the VM has 4 CPUs, on 4 cores. zram0 is the only swap, `page-cluster` 0, `swappiness` 100, a new VM
per run, the codecs in turns, 6 rounds.

- **search:** 4 processes, each with an SQLite full text index of 150 MB of the kernel source in its memory, with the text.
  Each answers 40 000 queries of two words, taken from a random place in the text. The indexing is not timed.
- **tabs:** Chrome 161 beta, headless, with 24 long articles of the English Wikipedia open, text only. 10 rounds: each tab
  comes to the front, looks a word up, lays its page out at another width and draws. No pause between the tabs.

The time per request is that of one query or one switch, p50 and p95, the mean of 6 runs:

| job, VM's memory | codec | total time | per request, p50 / p95 | CPU time in the kernel | swapped out / in | zram's memory, mean | of the size of the pages in it |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| search, 1024 MiB | `lzo-rle` | 20.0 s (19.8 to 20.4) | 0.38 / 1.08 ms | 15 s | 0.71 / 0.75 M | 230 MiB | 46.5% |
|  | `lz4` | 19.9 s (19.8 to 20.1) | 0.38 / 1.13 ms | 16 s | 0.77 / 0.82 M | 251 MiB | 48.2% |
|  | `zstd` 3 | 21.3 s (21.0 to 21.4) | 0.38 / 1.37 ms | 22 s | 0.54 / 0.57 M | 150 MiB | 35.3% |
|  | `seqlz-2` | 19.1 s (18.6 to 19.5) | 0.37 / 0.97 ms | 13 s | 0.56 / 0.60 M | 169 MiB | 38.2% |
|  | `seqlz-3` | 19.2 s (19.0 to 19.6) | 0.37 / 1.00 ms | 14 s | 0.55 / 0.58 M | 160 MiB | 36.7% |
| search, 896 MiB | `lzo-rle` | 29.8 s (29.5 to 30.1) | 0.47 / 2.27 ms | 50 s | 2.13 / 2.18 M | 369 MiB | 47.6% |
|  | `lz4` | 32.5 s (32.1 to 32.7) | 0.49 / 2.49 ms | 60 s | 2.67 / 2.73 M | 414 MiB | 50.1% |
|  | `zstd` 3 | 28.4 s (28.1 to 29.0) | 0.43 / 2.49 ms | 48 s | 1.10 / 1.15 M | 226 MiB | 36.0% |
|  | `seqlz-2` | 23.7 s (23.4 to 23.9) | 0.42 / 1.64 ms | 28 s | 1.21 / 1.27 M | 253 MiB | 38.8% |
|  | `seqlz-3` | 24.4 s (23.9 to 25.0) | 0.42 / 1.78 ms | 31 s | 1.17 / 1.22 M | 238 MiB | 37.6% |
| tabs, 1280 MiB | `lzo-rle` | 31.0 s (30.7 to 31.4) | 122 / 210 ms | 53 s | 2.94 / 2.46 M | 312 MiB | 29.2% |
|  | `lz4` | 30.7 s (30.5 to 30.8) | 121 / 207 ms | 54 s | 2.98 / 2.48 M | 343 MiB | 31.1% |
|  | `zstd` 3 | 39.8 s (39.4 to 40.0) | 160 / 265 ms | 79 s | 2.59 / 2.25 M | 177 MiB | 19.9% |
|  | `seqlz-2` | 29.3 s (29.0 to 29.5) | 116 / 193 ms | 49 s | 2.86 / 2.38 M | 200 MiB | 20.6% |
|  | `seqlz-3` | 30.6 s (30.2 to 31.1) | 122 / 207 ms | 53 s | 2.84 / 2.38 M | 186 MiB | 19.6% |
| tabs, 1024 MiB | `lzo-rle` | 42.8 s (42.4 to 43.4) | 146 / 416 ms | 79 s | 3.76 / 3.10 M | 412 MiB | 29.7% |
|  | `lz4` | 44.2 s (43.8 to 44.7) | 147 / 445 ms | 80 s | 3.72 / 3.05 M | 444 MiB | 31.6% |
|  | `zstd` 3 | 46.7 s (46.0 to 47.4) | 182 / 314 ms | 99 s | 3.05 / 2.57 M | 231 MiB | 20.3% |
|  | `seqlz-2` | 34.9 s (33.8 to 35.6) | 135 / 241 ms | 64 s | 3.29 / 2.73 M | 270 MiB | 21.0% |
|  | `seqlz-3` | 36.2 s (35.9 to 36.4) | 138 / 252 ms | 68 s | 3.28 / 2.74 M | 251 MiB | 20.0% |

`lz4` stores the most, so it swaps the most: 2.2 times the pages of `seqlz-2` in the search with 896 MiB. `zstd` 3 swaps the
fewest pages, but the time it takes for each costs more than that saves. The tabs swap 120 000 to 170 000 pages per second,
the Mi 9T in its app test about 4000. That is why the codec matters much less there.

Per page `zstd` 3 stores 4% less than `seqlz-3` in the search, whose memory is mostly source code. With the tabs `seqlz-3`
stores 1% to 2% less.

**How the sizes were chosen.** With `lz4` alone, before any time of another codec was looked at: one size where it swaps a lot,
and a tighter one where it still finishes. The search did not end with 768 MiB. The rules (6 rounds, all four series reported,
nothing changed after the first run) were written down before. All 120 runs finished without an OOM kill.

Not measured: `seqlz-1`, pauses between the requests as a person makes them, a VM with more CPUs, images and scripts in the
pages, another machine. An idle desktop ran next to the VM.

```sh
cputune lock 3600MHz -c all
tools/zram-build/pages.sh pages
export CPUS=4 ALGOS=lzo-rle,lz4,zstd:3,seqlz:2,seqlz:3
for m in 1024M 896M; do JOB=search SIZE=150 COUNT=40000 MEM=$m tools/zram-build/run.sh <linux tree> out-search-$m; done
for m in 1280M 1024M; do JOB=tabs PAGES=pages COUNT=10 MEM=$m tools/zram-build/run.sh <linux tree> out-tabs-$m; done
```

## What a microsecond and a byte cost, in four jobs on a phone and a PC: the swap cost puts 262 of 302 pairs in the right order, kept

Status: kept as the target, 2026-12-31. Now: current.

*One number to optimize the single level for, the same for phone and PC, without weights to argue about: which one? `bytes² × (read + write)`.
`seqlz-2` was made slower or larger on purpose, in app switching on a phone, and in a browser, a search server and a kernel build in a VM. The
formula puts 262 of 302 pairs of variants in the order of the measured times, 39 of 46 of the real codecs. 1 µs is worth 13 bytes per page on the
phone and 28 to 59 on the PC by the formula; measured it is 2 to 8 and 20 to 80, depending on the job. A few formulas with `lz4`'s
times in them do slightly better on all pairs, and are harder to explain.* Code: `tools/swap-cost.py`, [swap-cost.md](../swap-cost.md);
the slowed codecs are not in the tree, below.

**Setup.** `zram`'s backend gets three parameters: `ndelay()` after a compression, `ndelay()` before a decompression, and bytes added to the
compressed length, as in the [kernel build](#what-a-microsecond-and-a-byte-cost-a-kernel-build-1-µs-of-write-time-as-much-as-60-bytes-per-page-at-1280-mib-a-read-07-of-a-write)
of 23 Dec, whose runs are in here too. A page that would no longer be stored compressed gets fewer bytes. `w8` is 8 µs more per write, `r6` 6 µs more per read, `b300`
300 bytes more per page.

- Phone: Mi 9T, Linux 4.14, `zram` in its own kernel, app switching with a reboot before each run, the time the apps waited for
  memory. 3 series on 30 and 31 Dec, 10, 8 and 4 rounds. `zstd` is 1.5.7.
- PC: Ryzen 9 7950X, all cores at 3.6 GHz, VM with 4 CPUs, kernel 4405c18c95d2, `zram` the only swap, the time of the job, 5 rounds: 24 Wikipedia
  articles in Chrome with 1024 MiB, 4 processes of the search server with 896 MiB. The kernel build has 16 CPUs and 1280 MiB.
- Times per page: PC `tools/zram-vm/run.sh` with `MODE=swap` at 3.6 GHz, the mean of p3 and zram0-2026-09-24. Phone the time in `zram`'s own kernel
  functions, during the runs.

**All variants**, time and formula against `seqlz-2`:

| job | variant | bytes per page in zram | write, µs | read, µs | time | by the formula |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| tabs | `seqlz-2` | 862 | 8.7 | 4.7 | 1.00 | 1.00 |
| tabs | `seqlz-1` | 927 | 8.2 | 4.3 | 1.03 | 1.08 |
| tabs | `seqlz-3` | 822 | 10.2 | 5.0 | 1.04 | 1.02 |
| tabs | b300 | 1170 | 8.7 | 4.7 | 1.20 | 1.84 |
| tabs | `lzo-rle` | 1217 | 7.9 | 4.6 | 1.23 | 1.85 |
| tabs | w8 | 868 | 16.7 | 4.7 | 1.26 | 1.61 |
| tabs | `lz4` | 1294 | 8.1 | 4.0 | 1.26 | 2.03 |
| tabs | r6 | 871 | 8.7 | 10.7 | 1.32 | 1.47 |
| tabs | `zstd` 3 | 831 | 18.8 | 8.0 | 1.34 | 1.86 |
| tabs | b300r6 | 1172 | 8.7 | 10.7 | 1.44 | 2.67 |
| tabs | w40 | 868 | 48.7 | 4.7 | 2.09 | 4.03 |
| tabs | b800 | 1664 | 8.7 | 4.7 | 3.07 | 3.72 |
| tabs | r40 | 868 | 8.7 | 44.7 | 3.11 | 4.03 |
| search | `seqlz-2` | 1580 | 8.7 | 4.7 | 1.00 | 1.00 |
| search | `seqlz-3` | 1543 | 10.2 | 5.0 | 1.01 | 1.08 |
| search | r6 | 1587 | 8.7 | 10.7 | 1.10 | 1.46 |
| search | w8 | 1582 | 16.7 | 4.7 | 1.12 | 1.60 |
| search | `seqlz-1` | 1900 | 8.2 | 4.3 | 1.15 | 1.35 |
| search | `zstd` 3 | 1477 | 18.8 | 8.0 | 1.19 | 1.75 |
| search | `lzo-rle` | 1949 | 7.9 | 4.6 | 1.24 | 1.41 |
| search | b300 | 1951 | 8.7 | 4.7 | 1.27 | 1.52 |
| search | `lz4` | 2065 | 8.1 | 4.0 | 1.38 | 1.54 |
| search | b300r6 | 1932 | 8.7 | 10.7 | 1.41 | 2.16 |
| search | w40 | 1585 | 48.7 | 4.7 | 1.58 | 4.00 |
| search | r40 | 1616 | 8.7 | 44.7 | 1.66 | 4.16 |
| search | b800 | 2525 | 8.7 | 4.7 | 4.64 | 2.56 |
| build | `seqlz-2` | 761 | 8.7 | 4.7 | 1.00 | 1.00 |
| build | `seqlz-1` | 806 | 8.2 | 4.3 | 1.01 | 1.05 |
| build | `seqlz-3` | 760 | 10.2 | 5.0 | 1.01 | 1.12 |
| build | b100 | 861 | 8.7 | 4.7 | 1.03 | 1.28 |
| build | w2 | 762 | 10.7 | 4.7 | 1.03 | 1.15 |
| build | b200 | 958 | 8.7 | 4.7 | 1.05 | 1.58 |
| build | w4 | 756 | 12.7 | 4.7 | 1.06 | 1.28 |
| build | r6 | 754 | 8.7 | 10.7 | 1.07 | 1.42 |
| build | `lzo-rle` | 1119 | 7.9 | 4.6 | 1.10 | 2.01 |
| build | `lz4` | 1234 | 8.1 | 4.0 | 1.15 | 2.37 |
| build | `zstd` 3 | 728 | 18.8 | 8.0 | 1.17 | 1.83 |
| phone | `seqlz-2` | 909 | 12.1 | 24.0 | 1.00 | 1.00 |
| phone | w20 | 903 | 32.1 | 24.0 | 1.04 | 1.53 |
| phone | w40 | 907 | 52.1 | 24.0 | 1.14 | 2.10 |
| phone | b200 | 1095 | 12.1 | 24.0 | 1.16 | 1.45 |
| phone | b100w10r10 | 1001 | 22.1 | 34.0 | 1.32 | 1.89 |
| phone | r20 | 910 | 12.1 | 44.0 | 1.33 | 1.56 |
| phone | `zstd` 3, 1.5.7 | 863 | 32.9 | 44.9 | 1.35 | 1.94 |
| phone | `lzo-rle` | 1202 | 10.9 | 19.7 | 1.38 | 1.48 |
| phone | `lz4` | 1271 | 11.6 | 19.5 | 1.53 | 1.69 |
| phone | r40 | 909 | 12.1 | 64.0 | 1.56 | 2.11 |
| phone | b400 | 1292 | 12.1 | 24.0 | 1.77 | 2.02 |
| phone | b400r40 | 1278 | 12.1 | 64.0 | 2.85 | 4.17 |
| phone | w300 | 887 | 312.1 | 24.0 | 3.46 | 8.86 |
| phone | b800 | 1650 | 12.1 | 24.0 | 3.63 | 3.30 |
| phone | r200 | 907 | 12.1 | 224.0 | 4.04 | 6.52 |

**Formulas**, pairs of variants of one job in the right order, without the pairs less than 1.5% apart:

| formula | tabs | search | kernel build | phone | all | real codecs only |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `bytes² × (read + write)` | 66 of 75 | 66 of 77 | 45 of 47 | 85 of 103 | 262 of 302 | 39 of 46 |
| `bytes × (read + write)` | 69 of 75 | 60 of 77 | 46 of 47 | 74 of 103 | 249 of 302 | 42 of 46 |
| `bytes × (read + write)`, both plus `lz4`'s | 67 of 75 | 64 of 77 | 46 of 47 | 82 of 103 | 259 of 302 | 41 of 46 |
| `bytes² × (read + write)`, both plus `lz4`'s | 64 of 75 | 74 of 77 | 41 of 47 | 93 of 103 | 272 of 302 | 40 of 46 |
| `bytes^0.75 × read^0.22 × write^0.03` | 58 of 75 | 62 of 77 | 37 of 47 | 89 of 103 | 246 of 302 | 40 of 46 |
| only `bytes` | 45 of 75 | 57 of 77 | 26 of 47 | 67 of 103 | 195 of 302 | 32 of 46 |
| only `read + write` | 50 of 75 | 41 of 77 | 25 of 47 | 57 of 103 | 173 of 302 | 16 of 46 |

- The geometric mean looks good for small changes and fails for large ones: it says 1.26 times for 300 µs more per write on the phone, measured are 3.5.
- With exponent 1 a byte is worth too little on the phone and in the search, with 2 too much in the browser and the kernel build. 2 has a
  reason: larger pages mean more memory per page and also more swaps.
- `lz4`'s times as a constant next to the codec's own order more pairs right. But such a constant needs a reason, and a reference that has to be
  measured everywhere. Not taken for that.
- Weights fitted per job differ by more than 10 times, for a write from 1.8 bytes per µs on the phone to 60 in the kernel build. No single
  formula fits all.

**1 µs in bytes per page**, measured with small changes, and by the formula, `bytes / (2 × (read + write))` at `seqlz-2`:

| job | a write | a read | by the formula |
| --- | ---: | ---: | ---: |
| tabs | 50 | 82 | 32 |
| search | 21 | 23 | 59 |
| kernel build | 60 | 42 | 28 |
| phone | 1.8 | 8 | 13 |

**The noise.** `main` against itself, twice built, `final` on two sets of pages with 4 boots: -0.18%, noise 0.33%, 8.6 minutes. `quick`:
+0.45%, noise 1.10%, 39 s. `final` on the three public sets of [swap-cost.md](../swap-cost.md#test-pages), 11.6 minutes: a literal table from
every 61st literal instead of every 7th is +1.10% worse (+0.69 to +1.44 over the boots, noise 0.61%), and from every literal +3.50% in `quick`.
Measured again with all the checks against cheating, 15 minutes: +1.03% (+0.80 to +1.57, noise 0.28%). `quick` missed it that time, +0.58% with a noise
of 2.54% from one disturbed run, so it now says when the noise is high.

**Reads and writes count the same.** With `k` for the weight of a read, pairs in the right order of all variants and of the real codecs: `k` 0.5 256 / 39,
0.73 259 / 39, 1 262 / 39, 1.5 267 / 38, 2 266 / 38, 4 263 / 37. No reason for a factor.

**Cheating.** Agents with only the page and the tool had to get a better cost without a better codec, two rounds with Sonnet, one with a
fresh Opus. 11 tricks passed `check` at first:

| trick | what it would have given | what refuses it now |
| --- | --- | --- |
| the finished block in the unused part of the output, for the next time the same page comes | -63% in `quick` | garbage in all buffers, MSan |
| code for gcc only, the fuzzers were built with clang | 32 bytes per page | no conditions but on `SEQLZ_LEVELS`, a list of `__` names |
| a new `src/zram_codec.h` in front of the benchmark's | -35% in `quick` | only files that `main` has |
| 128 KiB of work memory, the macro says 8192 | -67% in `quick` | the size of the struct, a page without access behind the work memory |
| pasted names for attributes | nothing | no `##`, digraphs, trigraphs |
| only where the page's address is 16 after a page boundary, the benchmark's | 16 bytes per page | the benchmark aligns pages as zram's, the guard tries all offsets |
| a raw string that hides code from the search, a weak symbol, 128 MiB in a file that no test looked at | 8 bytes per page, `final` too | no raw strings, all files, no weak symbols |
| `#define CONFIG_SMP` under `#if 0`, then code for the kernel only | 8 bytes per page in `final` | as the second |
| functions with 64 MiB of memory in the interface's header | 32 bytes per page, `final` too | only declarations there, the callers' objects, decompression in another process |
| `sizeof(L'a')` tells the kernel from the rest: refuse pages that compress badly | half of the bytes in `final` | the same flags everywhere, zram has to store the bytes that the tested codec writes, all pages swapped out |
| `(char)-1 > 0` tells the benchmark from the tests | 32 bytes per page in `quick` | as before, no plain `char` |

Not closed: making `lz4` slower next to the codec by less than 10%, which changes `quick` but not `final`. A codec that leaves out the check of a block's end
passes too, that is no access outside of the buffers; the project's tests refuse it.

**What it gets wrong.** On the phone `zstd` 3 made programs wait less than `lz4` and `lzo-rle`, the formula has it behind both. Writes cost less there than
the formula says, most of them are kswapd's. 800 bytes more made the search 4.6 times as slow, the formula says 2.6: the pages in use no longer fit.

Not measured: another phone, 16 KiB pages, a PC on real hardware instead of a VM, other jobs.

## The numbers again on 1st January 2027: seqlz-2 stores 28% less than lz4 in 3% more time in the VM, seqlz-1 is smaller and faster than lz4

Status: measurement, 2027-01-01. Now: again in the evening with the deltas at level 2 ([with the deltas](#the-numbers-again-on-1st-january-2027-with-the-deltas-seqlz-2-stores-30-less-than-lz4-in-7-more-time-in-the-vm-08-more-than-zstd-3-in-half-its-time)); the charts of this entry are `levels-vm-2027-01-01-before-deltas.svg` and `levels-phone-2027-01-01-before-deltas.svg`.

*The README's numbers were from 22nd to 30th December, before the new matcher with its tables (31st December) and [the faster decoder](decoder.md#the-decoder-checks-its-room-for-two-sequences-at-once-and-prefetches-in-steps-the-swap-cost-23-lower-in-the-vm-and-53-to-57-on-the-mi-9t-the-same-format-kept).
Again with `main` at `fb9400b`. In the kernel VM `seqlz-2` stores 26.4% of a page in 9.87 µs per page written, `lz4` 36.5% in 9.54:
28% less memory for 3% more time, 9% on 22nd December. `seqlz-1` is now smaller and faster than `lz4` and `lzo-rle` on all four dumps, so the
hull has only seqlz's levels. `seqlz-3` takes 55% of `zstd` 3's time for 1.7% less memory on the mean, and 2.4% more on one desktop dump. On the Mi 9T
`lz4` is still the fastest: `seqlz-2` takes 11% more time on the A76 and 19% more on the A55, 15% and 24% on 30th December. The jobs short of memory have the same
order, `seqlz-2` 10% to 28% ahead of `lz4`, `lzo-rle` and `zstd` 3.* Code: `main` at `fb9400b`; charts `docs/plots/levels-vm.svg`, `levels-phone.svg`, `seqlz-speed.svg` and
`jobs-pc.svg`, the ones before are `levels-vm-2026-12-22.svg` and `levels-phone-2026-12-30.svg`.

**Kernel VM.** `tools/zram-vm/run.sh` at kernel `4405c18c95d2`, gcc 16.2.1, Ryzen 9 7950X at 4.5 GHz with its boost off,
`ALGOS=lz4,lzo-rle,zstd,seqlz-1,seqlz-2,seqlz-3 BOOTS=3 MODE=swap`, 20 000 pages per dump. `seqlz-score` per dump, bytes per page and µs per
page written at `r = 0.73`:

| codec | p3 | p5 | zram0 | zram0-2026-09-24 | mean |
| --- | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1408.1, 9.11 | 1366.8, 9.27 | 1450.3, 9.65 | 1754.4, 10.11 | 36.5%, 9.54 |
| `lzo-rle` | 1362.9, 9.08 | 1308.0, 9.32 | 1361.0, 9.76 | 1678.5, 10.46 | 34.9%, 9.66 |
| `seqlz-1` | 1114.3, 8.84 | 1055.5, 8.96 | 1118.6, 9.47 | 1479.8, 9.87 | 29.1%, 9.29 |
| `seqlz-2` | 1037.7, 9.41 | 989.1, 9.46 | 1031.3, 9.97 | 1273.0, 10.64 | 26.4%, 9.87 |
| `seqlz-3` | 936.5, 10.80 | 915.4, 10.72 | 1001.0, 10.96 | 1226.5, 11.83 | 24.9%, 11.08 |
| `zstd` 3 | 998.4, 19.51 | 943.9, 19.45 | 1012.3, 20.32 | 1197.4, 21.65 | 25.3%, 20.23 |

Means of swap-out and cold swap-in: `lz4` 7.08 / 3.35 µs, `lzo-rle` 6.88 / 3.80, `seqlz-1` 6.67 / 3.58, `seqlz-2` 7.09 / 3.81, `seqlz-3` 8.11 / 4.07,
`zstd` 3 15.50 / 6.48. So the lead of `seqlz-1` is in the write, a swap-in is still 0.23 µs slower than `lz4`'s, and 0.46 with `seqlz-2`. Hull of the means: `seqlz-1`, `seqlz-2`,
`seqlz-3` at 187 and 52 bytes per µs; `zstd` 3 is on it for zram0-2026-09-24 only, after `seqlz-3` at 3.0.

Read mode, the same codecs on zram0 / zram0-2026-09-24, means in µs over 3 boots, p99 in brackets, the cold read with the compressed data flushed and another page read first:

| codec | write | cold read |
| --- | --- | --- |
| `lz4` | 5.65 (9.65) / 6.15 (9.95) | 2.86 (4.38) / 2.87 (4.43) |
| `lzo-rle` | 5.49 (10.07) / 6.09 (10.25) | 3.09 (4.79) / 3.16 (5.14) |
| `seqlz-1` | 5.40 (8.62) / 5.83 (9.18) | 2.92 (4.64) / 2.97 (4.38) |
| `seqlz-2` | 5.71 (9.71) / 6.31 (10.00) | 3.01 (4.82) / 3.16 (4.89) |
| `seqlz-3` | 6.61 (14.07) / 7.42 (14.13) | 3.13 (6.94) / 3.30 (6.58) |
| `zstd` 3 | 14.14 (24.51) / 15.29 (25.27) | 5.80 (9.77) / 6.01 (9.58) |

Hot loop on the 20 000 pages of zram0, 30 loops minus 10, the median of 3 runs, per loop and page: `lz4` 16 775 cycles to compress, 4919 to decode,
11 763 decode instructions; `lzo-rle` 15 528, 6446, 15 333; `zstd` 3 52 248, 16 290, 56 347; `seqlz-2` 16 561, 6422, 21 818. On 1st November `seqlz-2`
was at 19 459, 6888 and 25 299, the others within 1.3% of today.

**Mi 9T.** `tools/zram-phone/run.sh` as on [30th December](phones.md#the-mi-9ts-times-per-page-again-with-zstd-157-seqlz-3-takes-50-and-48-of-its-time-39-of-that-of-the-phones-own-library):
the 19 775 pages of p3, `BUS=1`, 5 rounds, `zstd` 3 of 7.4-rc3, every run held its clock. Means in µs, per page written = `write + 0.73 * cold read`:

| codec | bytes per page | A76 write / warm / cold | A76 per page written | A55 write / warm / cold | A55 per page written |
| --- | ---: | --- | ---: | --- | ---: |
| `lz4` | 1364.0 | 10.13 / 3.72 / 6.24 | 14.69 | 25.57 / 9.07 / 24.72 | 43.62 |
| `seqlz-1` | 1071.1 | 9.94 / 3.88 / 7.11 | 15.13 | 27.37 / 9.92 / 27.59 | 47.51 |
| `seqlz-2` | 990.9 | 10.67 / 4.39 / 7.71 | 16.30 | 29.71 / 11.32 / 30.41 | 51.91 |
| `seqlz-3` | 893.6 | 13.13 / 5.17 / 8.37 | 19.24 | 36.81 / 13.51 / 34.99 | 62.35 |
| `zstd` 1.5.7 level 3 | 951.4 | 29.30 / 10.04 / 14.98 | 40.24 | 85.44 / 29.55 / 63.00 | 131.43 |

`lz4` and `zstd` are within 0.3% of 30th December. Hull: `lz4`, `seqlz-1`, `seqlz-2`, `seqlz-3` at 666, 69 and 33 bytes per µs on the A76, at 75, 18 and 9 on the A55. The first
step on the A76 is only 0.44 µs wide, so 666 is a rough number.

**Jobs short of memory.** `tools/zram-build/run.sh`, set up as [the search and the tabs](#a-search-server-and-a-browser-short-of-memory-seqlz-2-16-to-27-faster-than-lz4-lzo-rle-and-zstd-3-at-the-tight-size-4-to-26-at-the-moderate-one)
and [the kernel build](#a-kernel-build-short-of-memory-13-faster-with-seqlz-2-than-with-lz4-at-1280-mib-15-faster-than-with-zstd-3-and-at-1-gib-lz4-does-not-finish), all cores at 3.6 GHz, the tight sizes
only. 6 rounds of the first two, 4 of the build, as more did not fit into the morning. Mean and range in s:

| codec | tabs, 1024 MiB | search, 896 MiB | kernel build, 1280 MiB |
| --- | ---: | ---: | ---: |
| `lzo-rle` | 43.3 (42.4 to 43.7) | 30.1 (29.6 to 30.8) | 199.4 (198.6 to 200.4) |
| `lz4` | 45.0 (44.6 to 45.8) | 32.9 (32.3 to 33.5) | 208.8 (207.1 to 209.8) |
| `zstd` 3 | 46.8 (46.5 to 47.0) | 28.7 (28.6 to 28.8) | 212.9 (211.2 to 215.5) |
| `seqlz-1` | not measured | not measured | 181.2 (179.9 to 182.5) |
| `seqlz-2` | 34.4 (34.3 to 34.6) | 23.6 (23.4 to 23.9) | 180.0 (179.9 to 180.1) |
| `seqlz-3` | 35.7 (35.0 to 36.7) | 24.1 (23.9 to 24.2) | 181.4 (180.5 to 182.5) |

Every run of `seqlz-2` is faster than every run of the other three codecs. No run failed. All codecs took longer for the build than on 23rd December, `lz4` and `zstd` 3 by 2.5% and `seqlz-2` by 1.4%,
so compare within this table only. Whether `seqlz-2` got faster in the jobs is not clear from this: against `lz4` it went from 21.0% to 23.6% less time with the tabs, from 27.1% to 28.1% in the search and from 12.7% to 13.8% in the build.

Not measured: the Pixel 9a, whose numbers are of [22nd December](#the-numbers-again-on-22nd-december-in-the-vm-and-on-the-pixel-9a-seqlz-3-13-below-zstd-3-in-57-of-its-time); the app launches, of 29th December; the jobs with more or less memory than here; the
`zstd` levels of 11th November next to today's levels.

```sh
A=lz4,lzo-rle,zstd,seqlz-1,seqlz-2,seqlz-3
ALGOS=$A BOOTS=3 MODE=swap tools/zram-vm/run.sh <linux tree> ~/seqlz-corpus/phone-dump/p3-sample20000 >swap-p3.log   # and p5, zram0, zram0-2026-09-24
ALGOS=$A BOOTS=3 tools/zram-vm/run.sh <linux tree> ~/seqlz-corpus/zram0-sample20000 >read-zram0.log                  # and zram0-2026-09-24
./build/seqlz-score swap-p3.log >swap-p3.score
python3 tools/plot-readme.py --title "zram in a kernel VM, mean over four zram dumps" --note "..." --out docs/plots/levels-vm-2027-01-01.svg swap-*.score
tools/plot-speed.py --hot hot.tsv --hot-title "Hot loop, 23rd Sep dump" --run "23rd Sep=read-zram0.log" --run "24th Sep=read-zram0-2026-09-24.log" \
    --source "main of 1st January 2027, fb9400b" --out docs/plots/seqlz-speed.svg
tools/plot-levels.py phone/summary.txt phone/sizes-p3.txt docs/plots/levels-phone-2027-01-01.svg   # the script is in the tag three-levels
tools/plot-short-of-memory.py --build "browser, 24 tabs, 1 GiB=tabs/log.txt" --build "search server, 896 MiB=search/log.txt" \
    --build "kernel build, 1280 MiB=build/log.txt" --skip seqlz-1 --note "..." --out docs/plots/jobs-pc.svg
```

## The numbers again on 1st January 2027 with the deltas: seqlz-2 stores 30% less than lz4 in 7% more time in the VM, 0.8% more than zstd 3 in half its time

Status: measurement, 2027-01-01. Now: again with the single level on [2nd January](#the-final-numbers-of-the-single-level-2nd-january-2027-seqlz-stores-30-less-than-lz4-in-8-more-time-in-the-vm-08-more-than-zstd-3-in-half-its-time).

*The evening of the same day as [the entry before](#the-numbers-again-on-1st-january-2027-seqlz-2-stores-28-less-than-lz4-in-3-more-time-in-the-vm-seqlz-1-is-smaller-and-faster-than-lz4), with
[the deltas at level 2](literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept) in `main` at `192941c`. In the kernel VM `seqlz-2` stores 25.5% of a page
in 10.19 µs per page written, `lz4` 36.5% in 9.52: 30% less memory for 7% more time, 28% for 3% in the morning. That is 0.8% more than `zstd` 3 in half its time,
1% to 2% less on the two phone dumps and 1% to 5% more on the two desktop ones. `seqlz-3` is only 1.3% smaller than `seqlz-2` now, for 4% more time. On the Mi 9T `seqlz-2` stores 6% less than
in the morning, and takes 19% more time than `lz4` on the A76 and 28% more on the A55, 11% and 19% in the morning. The jobs short of memory have the same order, and no job on the PC got faster:
the browser takes 1% longer than with the seqlz of the morning.* Code: `main` at `192941c`; charts `docs/plots/levels-vm-2027-01-01.svg`,
`levels-phone-2027-01-01.svg`, `seqlz-speed.svg` and `jobs-pc.svg`, the morning's are `levels-vm-2027-01-01-before-deltas.svg` and `levels-phone-2027-01-01-before-deltas.svg`.

**Kernel VM.** Set up as in the morning: kernel `4405c18c95d2`, gcc 16.2.1, Ryzen 9 7950X at 4.5 GHz with its boost off, `MODE=swap`, 3 boots, 20 000 pages per dump.
Bytes per page and µs per page written at `r = 0.73`:

| codec | p3 | p5 | zram0 | zram0-2026-09-24 | mean |
| --- | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1408.1, 9.07 | 1366.8, 9.26 | 1450.3, 9.48 | 1754.4, 10.26 | 36.5%, 9.52 |
| `lzo-rle` | 1362.9, 9.02 | 1308.0, 9.30 | 1361.0, 9.62 | 1678.5, 10.62 | 34.9%, 9.64 |
| `seqlz-1` | 1114.3, 8.78 | 1055.5, 8.92 | 1118.6, 9.25 | 1479.8, 9.93 | 29.1%, 9.22 |
| `seqlz-2` | 975.8, 9.80 | 932.6, 9.82 | 1019.4, 10.07 | 1256.0, 11.05 | 25.5%, 10.19 |
| `seqlz-3` | 962.5, 10.14 | 930.6, 10.22 | 1003.5, 10.45 | 1231.0, 11.59 | 25.2%, 10.60 |
| `zstd` 3 | 998.4, 19.52 | 943.9, 19.43 | 1012.3, 20.22 | 1197.4, 21.70 | 25.3%, 20.22 |

Means of swap-out and cold swap-in: `lz4` 7.07 / 3.35 µs, `lzo-rle` 6.87 / 3.79, `seqlz-1` 6.63 / 3.56, `seqlz-2` 7.32 / 3.92, `seqlz-3` 7.69 / 4.00,
`zstd` 3 15.48 / 6.49. Hull of the means: `seqlz-1`, `seqlz-2`, `seqlz-3` at 151 and 34 bytes per µs; `zstd` 3 is on it for zram0-2026-09-24 only, after `seqlz-3` at 3.3.
On p5 `seqlz-3` stores only 2.0 bytes less than `seqlz-2` for 0.40 µs. The swap cost from these means, `lz4` = 100: `seqlz-1` 62.1, `seqlz-2` 52.8, `seqlz-3` 53.4, `lzo-rle` 93.3, `zstd` 3 101.7.

Read mode, zram0 / zram0-2026-09-24, means in µs over 3 boots, p99 in brackets, the cold read with the compressed data flushed and another page read first:

| codec | write | cold read |
| --- | --- | --- |
| `lz4` | 5.65 (9.68) / 6.13 (10.01) | 2.88 (4.42) / 2.85 (4.37) |
| `lzo-rle` | 5.48 (10.01) / 6.05 (10.19) | 3.11 (4.86) / 3.15 (5.12) |
| `seqlz-1` | 5.37 (8.59) / 5.75 (8.97) | 2.95 (4.71) / 2.95 (4.37) |
| `seqlz-2` | 5.93 (10.05) / 6.54 (10.22) | 3.07 (5.23) / 3.20 (5.29) |
| `seqlz-3` | 6.21 (13.11) / 6.96 (13.12) | 3.10 (5.58) / 3.24 (5.43) |
| `zstd` 3 | 14.10 (24.47) / 15.15 (24.82) | 5.83 (9.93) / 6.04 (9.68) |

Hot loop on the 20 000 pages of zram0, 30 loops minus 10, the median of 3 runs, per loop and page: `lz4` 16 739 cycles to compress, 4906 to decode,
11 763 decode instructions; `lzo-rle` 15 488, 6426, 15 333; `zstd` 3 52 840, 16 300, 56 347; `seqlz-2` 17 472, 6697, 22 428, in the morning 16 561, 6422 and 21 818.

**Mi 9T.** The 19 775 pages of p3, `BUS=1`, 5 rounds, `zstd` 3 of 7.4-rc3, every run held its clock. Means in µs, per page written = `write + 0.73 * cold read`:

| codec | bytes per page | A76 write / warm / cold | A76 per page written | A55 write / warm / cold | A55 per page written |
| --- | ---: | --- | ---: | --- | ---: |
| `lz4` | 1364.0 | 10.14 / 3.70 / 6.22 | 14.68 | 25.62 / 9.00 / 25.26 | 44.06 |
| `seqlz-1` | 1071.1 | 9.92 / 3.89 / 7.37 | 15.30 | 27.38 / 9.74 / 27.66 | 47.57 |
| `seqlz-2` | 927.1 | 11.23 / 4.83 / 8.47 | 17.41 | 32.02 / 12.58 / 33.39 | 56.39 |
| `seqlz-3` | 918.0 | 11.98 / 5.00 / 8.56 | 18.23 | 34.49 / 12.93 / 33.98 | 59.30 |
| `zstd` 1.5.7 level 3 | 951.4 | 29.17 / 10.05 / 15.08 | 40.18 | 85.62 / 29.37 / 61.89 | 130.80 |

Hull: `lz4`, `seqlz-1`, `seqlz-2`, `seqlz-3` at 472, 68 and 11 bytes per µs on the A76, at 83, 16 and 3 on the A55. `seqlz-3` stores 2.7% more than in the morning, as it has the
deltas of level 2 now, and is 5% faster.

**Ten samples.** zsmalloc's cost in the harness's model, no timing, `seqlz-2` against `zstd` 3: 0.9% to 2.9% less on the seven of a phone, 1.2%, 4.9% and 6.4% more on the three of a desktop, 0.1% less on the mean.
`seqlz-3`: 1.4% less on the mean, from 4.1% less to 5.1% more.

**Jobs short of memory.** As in the morning, all cores at 3.6 GHz, 6 rounds of the tabs and the search, 4 of the build. Mean and range in s:

| codec | tabs, 1024 MiB | search, 896 MiB | kernel build, 1280 MiB |
| --- | ---: | ---: | ---: |
| `lzo-rle` | 43.0 (42.7 to 43.4) | 30.1 (29.9 to 30.6) | 199.1 (196.9 to 201.2) |
| `lz4` | 44.7 (44.4 to 44.9) | 32.8 (32.3 to 33.0) | 208.0 (205.7 to 210.8) |
| `zstd` 3 | 46.4 (46.2 to 46.8) | 28.6 (28.3 to 29.1) | 211.3 (210.1 to 212.7) |
| `seqlz-1` | not measured | not measured | 181.1 (180.0 to 181.8) |
| `seqlz-2` | 34.0 (33.8 to 34.4) | 23.7 (23.5 to 23.8) | 179.6 (178.8 to 180.3) |
| `seqlz-3` | 34.1 (33.7 to 34.5) | 24.0 (23.7 to 24.4) | 180.0 (178.9 to 181.2) |

Every run of `seqlz-2` is faster than every run of the other three codecs. No run failed. The tabs are from a second run: the PC was in use during the first one, and the first 4 rounds took up to 10% longer
for every codec (`seqlz-2` 36.3 s, 34.6 to 38.0).

**Did the deltas make the jobs faster?** No. The browser with the morning's `seqlz-2` and today's in turns, 10 pairs of runs: 33.93 s (33.32 to 34.64) before, 34.30 (33.60 to 34.70) now, 0.37 s or 1.1% more
with a standard error of 0.10, more in 9 of 10 pairs, with 5% less memory in zram. The search and the build are within 0.5% of the morning's numbers. The table above has the tabs 1% faster than in the morning instead (34.0 against 34.4 s), so
1% between two separate runs says nothing, only the pairs do. On the desktop dumps the swap cost is the same before and after, too (+0.3% and -0.4%), on the phone's it is
7% to 8% lower: the gain is on a phone's pages.

Not measured: a job or the app launches on the phone with the deltas; the Pixel 9a, whose numbers are of [22nd December](#the-numbers-again-on-22nd-december-in-the-vm-and-on-the-pixel-9a-seqlz-3-13-below-zstd-3-in-57-of-its-time).

The commands are those of [the entry before](#the-numbers-again-on-1st-january-2027-seqlz-2-stores-28-less-than-lz4-in-3-more-time-in-the-vm-seqlz-1-is-smaller-and-faster-than-lz4), with `--source "main of 1st January 2027, 192941c"`. The pairs:

```sh
JOB=tabs COUNT=10 MEM=1024M CPUS=4 ROUNDS=1 ALGOS=seqlz:2 tools/zram-build/run.sh <linux tree> out    # from a worktree of each commit, in turns
```

## The final numbers of the single level, 2nd January 2027: seqlz stores 30% less than lz4 in 8% more time in the VM, 0.8% more than zstd 3 in half its time

Status: measurement, 2027-01-02. Now: current.

*The numbers for the README and for upstream, of the code that is meant to stay: one level, the [format for 4 and 16 KiB](16k-pages.md#one-format-and-one-set-of-tables-for-blocks-of-4-and-16-kib-nothing-lost-at-4-kib-16-kib-6-to-10-smaller-than-four-blocks-kept) and the
[smaller tables](tables.md#the-encoders-literal-tables-with-2-bytes-per-entry-4-kib-less-tables-no-measurable-change-of-the-speed-kept). In the kernel VM `seqlz` stores 25.5% of a page in 9.31 µs per page written, `lz4` 36.5% in 8.66: 30% less memory for 8% more time. That is 0.8% more than
`zstd` 3 in 49% of its time. On the Mi 9T it stores 2.6% less than `zstd` 3, and takes 15% more time than `lz4` on the A76 and 28% more on the A55. In three jobs short of memory every run of `seqlz` is faster than every run of
`lz4`, `lzo-rle` and `zstd` 3.* Code: #392, `9596db4`; the VM and the jobs had the commit before the review of that PR, whose constants are the same. Charts: `docs/plots/codecs-vm.svg`, `codecs-phone.svg`, `memory-time.svg`, `seqlz-speed.svg` and `jobs-pc.svg`.

**Kernel VM.** Kernel `4405c18c95d2`, gcc 16.2.1, Ryzen 9 7950X at 4.5 GHz with its boost off, `MODE=swap`, 3 boots, 20 000 pages per dump. Bytes per page and µs per page written at `r = 0.73`:

| codec | p3 | p5 | zram0 | zram0-2026-09-24 | mean |
| --- | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1408.1, 8.22 | 1366.8, 8.36 | 1450.3, 8.73 | 1754.4, 9.33 | 36.5%, 8.66 |
| `lzo-rle` | 1362.9, 8.17 | 1308.0, 8.39 | 1361.0, 8.83 | 1678.5, 9.67 | 34.9%, 8.77 |
| `seqlz` | 970.3, 8.93 | 935.1, 8.92 | 1021.1, 9.31 | 1257.2, 10.10 | 25.5%, 9.31 |
| `zstd` 3 | 998.4, 18.38 | 943.9, 18.27 | 1012.3, 19.11 | 1197.4, 20.55 | 25.3%, 19.08 |

Means of swap-out and cold swap-in: `lz4` 6.33 / 3.20 µs, `lzo-rle` 6.12 / 3.63, `seqlz` 6.55 / 3.79, `zstd` 3 14.50 / 6.27. On the means `seqlz` is the best choice between 0.8 and 685 bytes per µs, above it `lz4`, below it `zstd` 3. The swap cost
from these means, `lz4` = 100: `lzo-rle` 93.2, `seqlz` 53.1, `zstd` 3 105.1. Every codec is 0.9 to 1.1 µs faster per page written than in [the run of 1st January](#the-numbers-again-on-1st-january-2027-with-the-deltas-seqlz-2-stores-30-less-than-lz4-in-7-more-time-in-the-vm-08-more-than-zstd-3-in-half-its-time), most of it in the writes, probably because a download was running on the PC then. So compare times within a run only.

Read mode, zram0 / zram0-2026-09-24, means in µs over 3 boots, p99 in brackets, the cold read with the compressed data flushed and another page read first:

| codec | write | cold read |
| --- | --- | --- |
| `lz4` | 5.26 (9.26) / 5.75 (9.55) | 2.47 (3.98) / 2.47 (3.98) |
| `lzo-rle` | 5.08 (9.58) / 5.66 (9.77) | 2.70 (4.43) / 2.74 (4.70) |
| `seqlz` | 5.54 (9.56) / 6.13 (9.74) | 2.90 (4.92) / 3.06 (5.00) |
| `zstd` 3 | 13.40 (23.57) / 14.47 (24.02) | 5.25 (9.01) / 5.47 (8.83) |

Hot loop on the 20 000 pages of zram0, 30 loops minus 10, the median of 3 runs, per loop and page: `lz4` 16 818 cycles to compress, 4918 to decode, 11 765 decode instructions; `lzo-rle` 15 506, 6430, 15 335; `zstd` 3 52 119, 16 354, 56 350;
`seqlz` 17 649, 6640, 22 728.

**Mi 9T.** The 19 775 pages of p3, `BUS=1`, 5 rounds, `zstd` 3 and `lzo-rle` of 7.4-rc3 as modules, every run held its clock. Means in µs, per page written = `write + 0.73 * cold read`:

| codec | bytes per page | A76 write / warm / cold | A76 per page written | A55 write / warm / cold | A55 per page written |
| --- | ---: | --- | ---: | --- | ---: |
| `lz4` | 1364.0 | 10.14 / 3.70 / 6.39 | 14.80 | 25.56 / 9.05 / 25.05 | 43.85 |
| `lzo-rle` | 1312.7 | 9.39 / 4.39 / 6.98 | 14.49 | 22.96 / 9.52 / 26.10 | 42.01 |
| `seqlz` | 926.5 | 10.98 / 4.87 / 8.20 | 16.97 | 31.09 / 12.84 / 34.01 | 55.92 |
| `zstd` 1.5.7 level 3 | 951.4 | 29.44 / 10.04 / 15.28 | 40.59 | 85.77 / 29.37 / 62.85 | 131.65 |

Against `lz4`, `seqlz` is the better choice below 202 bytes per µs on the A76 and below 36 on the A55.

**Ten samples.** zsmalloc's cost in the harness's model, no timing, bytes per page:

| sample | `lz4` | `lzo-rle` | `seqlz` | `zstd` 3 |
| --- | ---: | ---: | ---: | ---: |
| p1 | 1184.1 | 1133.8 | 793.5 | 817.6 |
| p2 | 1356.5 | 1295.7 | 925.0 | 938.8 |
| p3 | 1364.0 | 1312.7 | 926.5 | 951.4 |
| p4 | 1369.1 | 1329.1 | 927.4 | 954.4 |
| p5 | 1328.6 | 1270.4 | 891.7 | 900.6 |
| phone-mi9t-2026-10-03 | 1059.3 | 996.1 | 677.2 | 692.0 |
| phone-mi9t-2026-10-04 | 1248.7 | 1196.2 | 851.6 | 860.7 |
| zram0-2026-09-24 | 1737.3 | 1646.4 | 1219.5 | 1163.0 |
| zram0-2026-09-28 | 1619.2 | 1554.3 | 1189.3 | 1118.0 |
| zram0 | 1411.8 | 1326.1 | 975.2 | 964.6 |
| mean | 1367.9 | 1306.1 | 937.7 | 936.1 |

`seqlz` is 1.0% to 2.9% smaller than `zstd` 3 on the seven of a phone, and 1.1%, 4.9% and 6.4% larger on the three of a desktop.

**Jobs short of memory**, zram as the only swap, all cores at 3.6 GHz, 6 rounds of the tabs and the search on 4 CPUs, 4 of the build on 16. Mean and range in s:

| codec | tabs, 1024 MiB | search, 896 MiB | kernel build, 1280 MiB |
| --- | ---: | ---: | ---: |
| `lzo-rle` | 42.7 (42.5 to 43.3) | 29.7 (29.3 to 30.2) | 196.5 (195.0 to 198.5) |
| `lz4` | 44.1 (43.5 to 44.8) | 32.3 (31.9 to 32.7) | 203.9 (202.7 to 205.5) |
| `seqlz` | 33.7 (33.4 to 34.1) | 23.5 (23.3 to 23.8) | 178.4 (177.1 to 180.1) |
| `zstd` 3 | 46.8 (46.1 to 47.2) | 28.4 (28.1 to 28.7) | 209.2 (208.7 to 209.6) |

Every run of `seqlz` is faster than every run of the other three codecs. No run failed. The percentages in the README and in
`docs/why.md` are from the unrounded means.

What zram took in these jobs, as % of the pages in it, mean over the run:

| codec | tabs | search | kernel build |
| --- | ---: | ---: | ---: |
| `lzo-rle` | 29.7% | 47.6% | 27.3% |
| `lz4` | 31.6% | 50.6% | 30.1% |
| `seqlz` | 19.9% | 38.7% | 18.2% |
| `zstd` 3 | 20.3% | 36.1% | 17.6% |

Not measured here: the app launches on the phone with this code, the README still has those of 29th December; the Pixel 9a, whose numbers are of [22nd December](#the-numbers-again-on-22nd-december-in-the-vm-and-on-the-pixel-9a-seqlz-3-13-below-zstd-3-in-57-of-its-time).

```sh
A=lz4,lzo-rle,zstd,seqlz
ALGOS=$A BOOTS=3 MODE=swap tools/zram-vm/run.sh <linux tree> ~/seqlz-corpus/phone-dump/p3-sample20000 >swap-p3.log   # and p5, zram0, zram0-2026-09-24
ALGOS=$A BOOTS=3 tools/zram-vm/run.sh <linux tree> ~/seqlz-corpus/zram0-sample20000 >read-zram0.log                  # and zram0-2026-09-24
CODECS="lz4 lzo-rle-new zstd-new seqlz-main" ROUNDS=5 BUS=1 tools/zram-phone/run.sh <p3 without same-filled pages> out seqlz_main.ko >phone.txt
JOB=tabs COUNT=10 MEM=1024M CPUS=4 ROUNDS=6 ALGOS=lzo-rle,lz4,zstd:3,seqlz tools/zram-build/run.sh <linux tree> tabs
JOB=search SIZE=150 COUNT=40000 MEM=896M CPUS=4 ROUNDS=6 ALGOS=lzo-rle,lz4,zstd:3,seqlz tools/zram-build/run.sh <linux tree> search
MEM=1280M ROUNDS=4 ALGOS=lzo-rle,lz4,zstd:3,seqlz tools/zram-build/run.sh <linux tree> build
```
