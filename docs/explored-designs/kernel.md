# Explored designs: kernel copy, zram glue, compilers

The entries of one area of the [catalog](../explored-designs.md#catalog). How to read and add them:
[explored-designs.md](../explored-designs.md).

## zram's contexts split into compression and decompression: the same time in the VM, the same memory for seqlz

Status: kept, 2026-10-08. Now: the decoder's context is 6160 B since 22 Dec, with level 3's table [in the work memory](level3.md#level-3s-own-table-in-the-decoders-work-memory-not-in-the-page-a-racing-o_direct-read-made-it-fail-the-same-memory-kept).

*Sergey Senozhatsky's series of 5th October 2026 splits zram's per-CPU stream and the backends'
context into one for compression and one for decompression (#102, patch 09 of
[series 1179613](https://lore.kernel.org/all/20261005122036.718976-10-senozhatsky@chromium.org/)). Its
point is a reader that waits for a writer on the same CPU. Without contention, in the kernel VM, it
changes no codec's time: every mean within 0.04 µs per page. seqlz needs no more memory with it.* Kept:
the harness and the kernel's backend have both contexts.

The series doesn't apply to the tree the project builds from, `986c24e0fe44`, but all 10 patches apply
to `mm-unstable` at `fb0fbeb37` (`tools/kernel-port/zcomp-split.sh`). `mm-unstable` also reads the
compressed data through a scatterlist, without the series too, so `tools/zram-vm/run.sh` applies
`zram-prefetch-sg.patch` there, which maps the data for the experiments only for an object within one
page. Kernel VM, `MODE=swap`, `zram.zram_prefetch=8`, 20 000 pages of the first desktop dump
(`zram0-2026-09-24`), CPU 2 at 4.5 GHz, boost off, gcc 16.2.1. The tree without the series and the one
with it took turns, A B B A, 2 boots per run; the means of each boot in µs per page:

| codec | | without the series | with it | difference |
| --- | --- | --- | --- | ---: |
| `lz4` | swap-out, one call per page | 7.08, 7.15, 7.07, 7.12 | 7.05, 7.07, 7.05, 7.07 | -0.04 |
| | swap-in, flushed | 3.28, 3.28, 3.28, 3.26 | 3.26, 3.25, 3.28, 3.27 | -0.01 |
| `lzo-rle` | swap-out | 7.01, 7.02, 7.02, 7.05 | 6.99, 6.99, 7.04, 6.99 | -0.03 |
| | swap-in | 3.88, 3.87, 3.85, 3.87 | 3.85, 3.85, 3.89, 3.84 | -0.01 |
| `zstd` | swap-out | 16.07, 15.95, 16.13, 16.06 | 16.07, 16.04, 16.18, 16.09 | +0.04 |
| | swap-in | 6.70, 6.70, 6.64, 6.62 | 6.62, 6.64, 6.62, 6.65 | -0.03 |
| `seqlz-fast` | swap-out | 7.53, 7.55, 7.50, 7.51 | 7.52, 7.50, 7.49, 7.46 | -0.03 |
| | swap-in | 3.73, 3.73, 3.72, 3.72 | 3.73, 3.72, 3.74, 3.73 | +0.01 |
| `seqlz-fast-lit` | swap-out | 8.33, 8.33, 8.31, 8.31 | 8.29, 8.30, 8.30, 8.27 | -0.03 |
| | swap-in | 4.02, 4.04, 4.03, 4.02 | 4.02, 4.03, 4.04, 4.03 | +0.00 |

The ranges overlap for every codec. The VM's seqlz backend gives both contexts a whole context of
before, hash table and scratch, so that the decoder finds the scratch where it found it, and the times
compare.

Memory per CPU, harness, 4 KiB pages: `seqlz-fast-lit` has 8192 bytes for compression, the hash table,
and 4112 for decompression, the scratch of the coded literals, 12 304 together as before. `seqlz-fast`
has no decompression context. The kernel's backend (`tools/kernel-port/backend_seqlz.c`, written by
`port.py` in the form of the tree) has the same, and at level 1 no decompression context either,
because `seqlz_decompress()` takes no work memory for pages without coded literals. On `mm-unstable`
with the series, `tools/kernel-port/stress.sh` ran both levels under KASAN and lockdep, 3 minutes
each: 12.7 million pages swapped out, none different, no report. The copied glue of `lz4`, `lzo` and
`zstd` stays at `986c24e0fe44` with one context for both, until the series is in a tree the project
builds from (#103).

Not measured: a reader and a writer on the same CPU, the case the series is for. Patch 09's commit
message has fio numbers for it, with `zstd` at level 12.

## zram: prefetch the compressed data before decompression

Status: kept, 2026-09-23. Now: in the kernel's backend since [27 Dec](phones.md#the-pages-own-prefetch-in-zrams-backend-swap-ins-11-to-21-faster-in-the-vm-and-5-to-8-on-the-mi-9t-kept). Clang kernels dropped the prefetches: "A kernel built with clang dropped the decoder's prefetches", "The kernel's prefetch() on x86-64". Literal codes now 10 bits, 5 per refill (SEQLZ_LIT_ROUNDS), 8 streams. Lazy step is level 3. The next page's data too, and the Mi 9T's A55 and A76: "Swap-in of 16 and 64 KiB in one fault" (24 Dec).

*A zram change for every codec, not a format. In the kernel, with cold compressed data, `lz4`'s p99 read
latency is 30% lower.* Code: `tools/zram-vm/`, `run.sh <linux tree> <corpus>`.

In the userspace harness, prefetching the output page for writing made both `seqlz-fast` and `lz4`
much faster when the compressed page and the output were flushed (seqlz's third decoder round). Does
that hold in the kernel? `tools/zram-vm/run.sh` builds a kernel with `zram-prefetch.patch`: a module
parameter prefetches, in `read_compressed_page()` before `zcomp_decompress()`, the 64 lines of the
destination for writing (1), all lines of the compressed object (2), or both (3), and another one
flushes the compressed object from the cache first, to stand for data that was not read for a long
time. In a VM on CPU 2 at a fixed 4.5 GHz, `/init` writes the 20 000 sample pages to `/dev/zram0`
with `lz4`, and reads each back with `O_DIRECT`, so zram decompresses straight into the program's
page; the prefetch alternates from page to page, the median of 3 runs per page. p50 / p90 / p99 in ns:

| condition | none | destination | compressed data | both |
| --- | --- | --- | --- | --- |
| warm | 1880 / 2460 / 3531 | 1910 / 2490 / 3560 | 1890 / 2470 / 3600 | 1911 / 2491 / 3600 |
| destination flushed | 2061 / 2631 / 3680 | 2080 / 2661 / 3680 | 2060 / 2650 / 3660 | 2080 / 2670 / 3689 |
| compressed data flushed | 2320 / 3849 / 5600 | 2340 / 3770 / 5461 | 2190 / 2811 / 3891 | 2210 / 2840 / 3939 |
| both flushed | 2440 / 3840 / 5470 | 2520 / 3810 / 5480 | 2360 / 2960 / 4040 | 2450 / 3040 / 4070 |

* **In the kernel the compressed data matters, not the destination:** prefetching its lines first
  took p99 from 5600 to 3891 ns when it was cold, and cost nothing when it was warm. `lz4` reads its
  input front to back, and on the pages with the most compressed bytes the hardware prefetcher comes
  too late; all lines at once, their misses overlap.
* **The destination:** flushing it cost only 140 to 180 ns, and prefetching it did not help. In the
  userspace harness it was the other way round, which is not explained; the kernel's numbers are the
  ones that count.
* **Not known yet:** how often the compressed data is really cold at a page fault, and how an arm64
  little core behaves. The flush happens inside the timed part, for all four variants alike. zram
  gives the codec a copy in `local_copy` when an object spans two pages; that copy is warm anyway.

**`seqlz-fast` in the kernel.** `ALGOS=lz4,seqlz tools/zram-vm/run.sh` builds seqlz as a zram backend
(`backend_seqlz.c`, with `lz4`'s `-O3`), one device per algorithm, and reads the pages from both in turn
(the destination prefetch left out, it did not help). zram's own `mm_stat` for the 20 000 pages: `lz4`
27 239 770 bytes compressed, 29 007 872 used by zsmalloc; `seqlz` 20 975 271 and 22 679 552, 22% less
memory. Read latency p50 / p90 / p99 in ns:

| condition | `lz4` | `lz4`, prefetch | `seqlz` | `seqlz`, prefetch |
| --- | --- | --- | --- | --- |
| warm | 1950 / 2510 / 3560 | 1890 / 2469 / 3549 | 2550 / 3291 / 4150 | 2491 / 3211 / 4120 |
| compressed data flushed | 2370 / 3269 / 4490 | 2200 / 2820 / 3900 | 3150 / 4240 / 5450 | 2790 / 3580 / 4410 |
| both flushed | 2480 / 3290 / 4490 | 2379 / 2970 / 3990 | 3269 / 4340 / 5490 | 2950 / 3730 / 4580 |

In the real read path `seqlz` is 550 to 600 ns slower per page than `lz4`, warm or cold, with the
prefetch in both: the difference of the decoders' work, about 0.6 µs, and not of the caches.

**All four in the kernel** (`ALGOS=lz4,lzo-rle,zstd,seqlz`, `zstd` at zram's default level), the
20 000 sample pages, compressed data flushed, p50 / p99 in ns:

| algorithm | used by zsmalloc | read, prefetch of the compressed data | read, no prefetch |
| --- | --- | --- | --- |
| `lz4` | 29 007 872 | 2220 / 3960 | 2480 / 4490 |
| `lzo-rle` | 27 222 016 | 2270 / 3860 | 2651 / 4880 |
| `zstd` | 20 246 528 | 5431 / 9970 | 6141 / 11 309 |
| `seqlz` | 22 679 552 | 2820 / 4470 | 3271 / 5530 |

`seqlz` needs 17% less memory than `lzo-rle`, zram's default, which is C1, and reads about 600 ns
slower than `lz4` and `lzo-rle`, half as long as `zstd`, which needs 11% less memory. The prefetch
helps all four.

Writing each page again, timed, compression and zsmalloc together, p50 / p90 / p99 in ns: `lz4` 5311 /
7360 / 9209, `lzo-rle` 5040 / 7230 / 9520, `zstd` 13 760 / 18 880 / 23 580, `seqlz` 6280 / 9010 /
11 620. So `seqlz` writes 1.26 times as long as `lz4` at p99, C3 allows 1.2; in the harness, which times
the codec alone, it was 1.55: zram's own work on a write makes the difference smaller.

**`bytelz` in the kernel** (`ALGOS=lz4,lzo-rle,bytelz,seqlz`), compressed data flushed, with the
prefetch, p50 / p99 in ns:

| algorithm | used by zsmalloc | read | write |
| --- | --- | --- | --- |
| `lz4` | 29 007 872 | 2210 / 3951 | 5260 / 9090 |
| `lzo-rle` | 27 222 016 | 2260 / 3860 | 4991 / 9560 |
| `bytelz` | 24 813 568 | 2390 / 3910 | 6280 / 11 560 |
| `seqlz` | 22 679 552 | 2810 / 4460 | 6179 / 11 590 |

`bytelz` reads as fast as `lz4` and `lzo-rle` at p99, 180 ns slower at p50, with 14.5% less memory
than `lz4` and 8.8% less than `lzo-rle`: C1 just, C2 not quite, it asks for faster. It writes as slowly
as `seqlz`: the matcher they share is most of it.

**`seqlz-hc` for zram's recompression** (`ALGOS=lz4,zstd,seqlz,seqlz-hc`; `backend_seqlz_hc.c` takes
the kernel's `lz4hc` at level 3 and codes its matches with seqlz). Compressed data flushed, with the
prefetch, p50 / p99 in ns:

| algorithm | used by zsmalloc | read | write |
| --- | --- | --- | --- |
| `lz4` | 29 007 872 | 2210 / 3990 | 5350 / 9260 |
| `zstd` | 20 246 528 | 4689 / 7650 | 13 979 / 23 870 |
| `seqlz` | 22 679 552 | 2790 / 4400 | 6291 / 11 620 |
| `seqlz-hc` | 21 893 120 | 2531 / 4370 | 19 410 / 32 300 |

For pages recompressed in the background, where the write does not wait, `seqlz-hc` needs 8% more
memory than `zstd` and reads 43% faster at p99, 380 ns behind `lz4`.

**`seqlz-hc-lit`: the literals Huffman coded too**, the gap to `zstd`'s ratio (`seqlz_encode_coded()`,
`seqlz_decode_scratch()`, experimental). A page with coded literals has its own header, 256 static code
lengths for bytes trained with the others, and the literals are decoded into a per-CPU scratch buffer
first, then the sequences run as before. `zstd` here at zram's default level. Quick benchmark:

| variant | Σ zsmalloc cost | decode cycles | cold p50 / p99 |
| --- | --- | --- | --- |
| `seqlz-hc` | 25.6% | 7515 | 1320 / 3120 ns |
| literals in one stream, coded if smaller | 24.1% | 11 901 | 2150 / 6210 ns |
| one stream, coded if 1/8 smaller | 24.6% | 9522 | 1530 / 5270 ns |
| four streams, literal k in stream k % 4, 1/8 | 24.9% | 8146 | 1370 / 3840 ns |
| four streams, coded if smaller | 24.3% | | 1760 / 4280 ns |
| four streams, 1/16 | 24.4% | | 1590 / 4010 ns |
| `zstd` | 23.6% | 16 928 | 3350 / 6320 ns |

One stream is one chain of table lookups per literal, and the pages with the most literals made the
p99 as slow as `zstd`'s; four streams are four chains side by side, as `zstd` does it. With 1/16,
`seqlz-hc-lit` needs 3.4% more memory than `zstd` and decodes in 37% less time at p99, 53% at p50.

In the kernel (`ALGOS=lz4,zstd,seqlz-hc,seqlz-hc-lit`), compressed data flushed, with the prefetch,
p50 / p99 in ns:

| algorithm | used by zsmalloc | read | write |
| --- | --- | --- | --- |
| `lz4` | 29 007 872 | 2200 / 3890 | 5460 / 9410 |
| `zstd` | 20 246 528 | 4689 / 7611 | 14 130 / 24 071 |
| `seqlz-hc` | 21 893 120 | 2501 / 4270 | 19 540 / 32 389 |
| `seqlz-hc-lit` | 20 873 216 | 2771 / 5400 | 16 130 / 30 240 |

So for recompression `seqlz-hc-lit` needs 3.1% more memory than `zstd` and reads 41% faster at p50,
29% at p99.

**`seqlz-fast-lit`**: `seqlz-fast` with the literals coded the same way (`seqlz_compress_coded()`: the
raw page first, then the literals moved to the end of dst and coded from there). Quick benchmark, and
compress cycles per page with `perf stat`:

| codec | Σ zsmalloc cost | compress cycles | decompress cold p50 / p99 |
| --- | --- | --- | --- |
| `lz4` | 34.5% | 17 067 | 1030 / 2700 ns (with the prefetch) |
| `seqlz-fast` | 26.6% | 21 059 | 1540 / 3150 ns |
| `seqlz-fast-lit` | 25.4% | 23 300 | 1780 / 4130 ns |
| `zstd` | 23.6% | | 3680 / 6580 ns |

1.2 points less memory for 11% more compress time and 1 µs more at cold p99: another point between
`seqlz-fast` and `zstd`.

**All candidates in the kernel**, one boot, 7 zram devices read in turn (so each read finds less in
the caches than in the runs above), compressed data flushed, with the prefetch, p50 / p99 in ns:

| algorithm | used by zsmalloc | read | write |
| --- | --- | --- | --- |
| `lz4` | 29 007 872 | 2520 / 4310 | 5739 / 9670 |
| `lzo-rle` | 27 222 016 | 2580 / 4180 | 5470 / 9991 |
| `bytelz` | 24 813 568 | 2720 / 4251 | 6770 / 11 939 |
| `seqlz-fast` | 22 679 552 | 3070 / 4640 | 6560 / 11 840 |
| `seqlz-fast-lit` | 21 614 592 | 3280 / 5849 | 5690 / 12 480 |
| `seqlz-hc-lit` | 20 873 216 | 3080 / 5700 | 20 519 / 34 360 |
| `zstd` | 20 246 528 | 5120 / 8130 | 14 509 / 24 350 |

Without the insert of the position 2 bytes before the end of each match into the hash table:
27.1% instead of 26.6% for 1.8% fewer compress cycles, dropped like the other matcher trades. In this
run `seqlz-fast` writes 1.22 times as long as `lz4` at p99, in the run before 1.26: C3's 1.2 is within
the scatter between runs in the kernel, while the harness, which times the codec alone, says 1.55.

Three more runs with only `lz4`, `lzo-rle`, `seqlz-fast` and `bytelz`, write p50 / p99 in ns: `lz4`
5571 to 5610 / 9420 to 9450, `seqlz-fast` 6470 to 6520 / 11 660 to 11 740, `bytelz` 6580 to 6610 /
11 750 to 11 819. So both write 1.24 times as long as `lz4` at p99, 1.16 at p50: C3 missed by about
3% of the write time, 300 ns on the slowest pages.

**Tables trained on the device**, passed as zram's dictionary (2355 bytes of code lengths): trained on
the 20 000 sampled swap pages and measured on the whole dump, `seqlz-fast` needs 495 461 348 bytes
instead of 496 301 529 with the tables from the resident pages, 0.17% less. The static tables carry
over; retraining them per device is not worth it, and for C4 `seqlz` needs no dictionary to beat
`lz4` with one (33.7%).

The Pareto front on this machine, from `lz4`'s speed to `zstd`'s memory: `bytelz`, `seqlz-fast`,
`seqlz-fast-lit`, and for recompression `seqlz-hc-lit`. `seqlz-fast-lit` writes faster than
`seqlz-fast` at p50, not explained; zram's own work per write depends on the size of the object.

**The same prefetch before compression does nothing.** A switch `zram_prefetch_write` asked for all
lines of the page in `zram_write_page()` before `zcomp_compress()`, with the page flushed from the
cache before each timed write. The first run said 1.0 to 1.2 µs less at p50 for every algorithm, and a
prefetch in seqlz's own backend instead said nothing at all, which made no sense: both run a few
instructions apart. A third value, prefetch in the backend, gave it away: `lz4`'s backend ignores it,
and `lz4` was still the fastest with it. The variants of one algorithm followed each other in the
loop, so the write before was the same page to the same device, and zram's slot and the freed
zsmalloc object were still in the cache. With the devices in turn between two writes, p50 / p99 in ns:

| algorithm | no prefetch | prefetch in zram | prefetch in the backend |
| --- | --- | --- | --- |
| `lz4` | 4440 / 9020 | 4381 / 8840 | 4390 / 8970 (ignored) |
| `seqlz-fast` | 5260 / 11 160 | 5449 / 11 219 | 5490 / 11 110 |
| `bytelz` | 5300 / 11 160 | 5460 / 11 230 | 5499 / 11 160 |

All within the scatter. The compressors read the page front to back, and the hardware prefetcher keeps
up with that. The write numbers of the tables above rotate through the devices and are not affected.

**The prefetch before decompression survives the same check, and the codec can do it itself.** The
read loop had the same order, so it got the same treatment: the devices in turn, and a mode 8 that
prefetches the compressed data in seqlz's and bytelz's backend instead of in zram, which `lz4`'s and
`lzo-rle`'s backends ignore. Compressed data flushed, p50 / p99 in ns:

| algorithm | no prefetch | prefetch in zram | prefetch in the backend |
| --- | --- | --- | --- |
| `lz4` | 2350 / 4510 | 2280 / 3939 | 2379 / 4680 (ignored) |
| `lzo-rle` | 2470 / 4660 | 2350 / 3980 | 2480 / 4800 (ignored) |
| `seqlz-fast` | 3020 / 5400 | 2830 / 4419 | 2840 / 4440 |
| `bytelz` | 2541 / 4710 | 2461 / 3960 | 2470 / 3950 |

So the saving is real, and it does not need a change to zram: the backend is the first to read the
compressed data, and it can ask for all of it at once. Against a stock kernel, where `lz4` does not
prefetch, `seqlz-fast` reads cold pages 1.6% faster at p99 and 21% slower at p50, `bytelz` 12% faster
at p99 and 5% slower at p50. That is C2 at p99 for both, but only as long as `lz4` does not do the
same, which is a 4 line change to its backend.

**A fast path in seqlz's decoder, as `lz4` and `bytelz` have one.** `seqlz-fast` decoded at IPC 3.74
with 30 100 instructions per page, `lz4` 12 400: about 133 instructions per sequence against 55, so it
waits for instructions, not for memory. A good part of them checked the room behind each literal and
match copy. Now a sequence without length values, at least 64 bytes before the end of the page and 16
before the end of the literals, copies 16 literal bytes, and 16 or 32 bytes of match for offsets of 8
and more, without those checks; only the literal count and the offset are checked. The format stays
the same.

| | instructions per page | decode cycles, 2000 pages | cold p50 / p99 | kernel read p50 / p99, cold |
| --- | --- | --- | --- | --- |
| before | 30 100 | 8131, 8179 | 1550 / 3150, 1570 / 3160 ns | 2840 / 4440 ns |
| fast path | 26 200 | 7725, 7750 | 1410 / 3140, 1400 / 3120 ns | 2740 / 4461 ns |

13% fewer instructions and 5% fewer cycles: now something else limits the loop. Cold p50 is 10%
lower, p99 does not move, and in the kernel it is 100 ns at p50. The literal count in the fast path
needs its own check, which no test covered: without it, `lit` runs past the literals into the
bitstream, and the careful path, where `lit_end - lit` is then negative and unsigned, reads behind the
input. A test builds such a page now.

Tried and dropped on top of it: no branch on the offset in the fast path, the first 8 bytes as
`(load64(d - off) & mask) * repeat[off]` for every offset and then copies step bytes apart as in
`copy_match`. Three copies and a loop for longer matches: 8264 cycles instead of 7740, the loop exit
mispredicts instead. Five copies: mispredictions 99 to 82 per page, but 8987 cycles. Each copy loads
what a store a few cycles before wrote, and with `u64` copies such a load often spans two stores and
cannot take its bytes from them: `ls_bad_status2.stli_other` counts 359 per page for `seqlz-fast`,
363 for `lz4`, 92 for `bytelz`. More copies, more of those waits.

Kept: for offsets below 8, `copy_match` built the first 8 bytes in a register and then loaded, step
bytes on, what the store before had written. Step is a multiple of the offset, so that is the same 8
bytes again: now the register is stored at each step, without loads. The fast path stores it 5 times
unconditionally (at least 28 bytes) and loops only for longer matches. Decode cycles on 2000 pages
7750 to 7276, mispredictions 99 to 92 per page, cold p50 / p99 1405 / 3130 to 1380 / 3090 ns. In the
kernel it is within the scatter (2970 / 4621 ns, other page first). `bytelz` does not change, its
fast path rarely gets there.

`bytelz`'s fast path now copies matches the same way (and needs 64 bytes of room instead of 32): 16
bytes, 16 more for longer matches, `copy_match` only past 32 bytes, and short offsets with stores
only. Its mispredictions, from the branch stack (`perf record -b`), were 31% the extension of ml,
22% the choice between the 16-byte copy and `copy_match`, 17% the loop in `copy_match`, 13% the
entry to the fast path. 7310 to 7019 cycles per page, mispredictions 149 to 147: the branch on
`len > 16` mispredicts where the loop did.

Tried and dropped: **the extensions of ml in their own stream**, downwards from the end of the page,
so that the fast path reads them without a branch and the position of the next token does not wait
for them. Same size. Mispredictions 147 to 107 per page, but 7862 cycles instead of 7019 and 30 500
instructions instead of 22 200; with a branch on the extension again 7418 cycles. The second pointer
costs a register the loop does not have, and the branchless read of up to 3 bytes costs more than the
misprediction it saves.

Tried and dropped: **no offsets below 8 from the matcher**, a run with a short period taken from a
multiple of its period that is at least 8, when the bytes before repeat too. With such matches only,
the fast path needs no branch on the offset: 6864 cycles instead of 7750, mispredictions 99 to 75,
but 27.9% instead of 26.6%. The short runs, e.g. 4 to 11 zero bytes, have no 8 equal bytes before them
and become literals. Taking the multiple only where it works and the short offset otherwise keeps
26.6% and gains 1.5%: most short offsets are at the start of a run. It would also be a format change
for `seqlz-hc`, whose `lz4hc` matches have short offsets.

**The warm-up read flattered the kernel numbers.** Before each timed read, `/init` read the same page
from the same device, to warm the path. That also lets the branch predictor learn the branches of just
this page, which a page fault does not get. With another page read first (i + n / 2), compressed data
flushed, p50 / p99 in ns, two boots:

| algorithm | same page first | other page first | other page first, again |
| --- | --- | --- | --- |
| `lz4` | 2399 / 4451 | 2530 / 4661 | 2510 / 4740 |
| `lzo-rle` | 2469 / 4890 | 2690 / 5490 | 2680 / 5230 |
| `seqlz-fast`, prefetch in the backend | 2760 / 4490 | 2969 / 4600 | 2950 / 4600 |
| `bytelz`, prefetch in the backend | 2480 / 3980 | 2710 / 4339 | 2750 / 4351 |

`lz4` gets 130 ns slower at p50, the others 180 to 230: the more mispredictions a decoder has, the
more it gained from the page it had just seen. Against stock `lz4` `seqlz-fast` is now 18% slower at
p50 and 3% faster at p99, `bytelz` 9% slower and 8% faster. The other page first is the condition to
compare with from here on. Writes with another page before them: 130 to 180 ns more for all four,
`seqlz-fast` 1.26 times `lz4` at p99 as before (11 640 and 9230 ns).

**All candidates again, with the other page first**, one boot, 7 devices, the decoder changes above,
`seqlz`'s and `bytelz`'s backends with their own prefetch, the others as the kernel has them. p50 /
p99 in ns:

| algorithm | used by zsmalloc | vs `lzo-rle` | read, cold | read, warm | write |
| --- | --- | --- | --- | --- | --- |
| `lz4` | 29 007 872 | +6.6% | 2549 / 4820 | 1990 / 3560 | 5471 / 9299 |
| `lzo-rle` | 27 222 016 | | 2730 / 5609 | 2080 / 3650 | 5260 / 9690 |
| `bytelz` | 24 813 568 | -8.8% | 2780 / 4410 | 2179 / 3701 | 6571 / 11 740 |
| `seqlz-fast` | 22 679 552 | -16.7% | 2941 / 4660 | 2440 / 4190 | 6409 / 11 650 |
| `seqlz-fast-lit` | 21 614 592 | -20.6% | 3019 / 5510 | 2610 / 4819 | 6820 / 13 469 |
| `seqlz-hc-lit` | 20 873 216 | -23.3% | 3000 / 5540 | 2459 / 4760 | 20 190 / 34 349 |
| `zstd` | 20 246 528 | -25.6% | 5560 / 9960 | 4700 / 7900 | 14 171 / 24 040 |

With cold compressed data, `bytelz` and `seqlz-fast` read faster than `lz4` and `lzo-rle` at
p99, and 9% and 15% slower than `lz4` at p50; with warm data they are slower throughout. At p99 they
write 1.26 and 1.25 times as long as `lz4`, C3 wants 1.2. `seqlz-fast-lit` now writes slower than
`seqlz-fast` (6820 against 6409 ns at p50): in the run before, where it came right after
`seqlz-fast` on the same page and was faster, it got the branch history of the same code on the same
bytes.

**A hash of 5 bytes: C3 in the kernel.** The second round of the compressor dropped it, 2.6% faster
for 0.5 points. Measured in the kernel it is worth more than that. The matcher of `seqlz-fast` and
`bytelz`, compress cycles per page with `perf stat`, Σ zsmalloc cost with `tools/quick-bench.sh`:

| matcher | compress cycles | Σ zsmalloc cost |
| --- | --- | --- |
| hash of 4 bytes | 21 440 | 26.6% |
| hash of 5 bytes | 20 425 | 27.2% |
| step growing twice as fast (`>> 5`) | 20 994 | 26.7% |
| both | 20 037 to 20 436 | 27.4% |
| hash of 5 bytes, tables trained on its matches | | 27.0% |

In the kernel, with the other page before each write, the 5-byte hash takes `seqlz-fast`'s write p99
from 11 650 to 10 480 ns, 10%, twice what the cycles say: the slowest pages are the ones with many
short matches, and the hash of 5 bytes finds fewer of them. Both changes together gave 10 380 ns, the
step adds nearly nothing and is left out. Kept: the hash of 5 bytes and `seqlz-fast`'s tables trained
again (only `seqlz_default_own` changes, the tables for `lz4`'s and `lz4hc`'s matches stay). Matches
of 4 bytes still come from the last offset. With 16 KiB pages (`resident-16k`) the hash of 5 bytes
takes `bytelz` from 29.8% to 29.6% (7.8% below `lzo-rle`, still short of C1) and `seqlz-fast` from
26.1% to 26.3%, and 26.1% again with its 16 KiB table trained again. One boot, other page first, p50 /
p99 in ns:

| algorithm | used by zsmalloc | vs `lzo-rle` | read, cold | read, warm | write |
| --- | --- | --- | --- | --- | --- |
| `lz4` | 29 007 872 | +6.6% | 2490 / 4739 | 1950 / 3570 | 5369 / 9099 |
| `lzo-rle` | 27 222 016 | | 2690 / 5399 | 2040 / 3571 | 5100 / 9500 |
| `bytelz` | 25 014 272 | -8.1% | 2600 / 4160 | 2060 / 3609 | 6240 / 10 320 |
| `seqlz-fast` | 22 953 984 | -15.7% | 2860 / 4480 | 2329 / 4071 | 6250 / 10 470 |

`seqlz-fast` now needs 1.2% more memory than with the 4-byte hash and writes 1.15 times as long as
`lz4` at p99, `bytelz` 1.13 times: C3 is met for both. With cold compressed data both read faster than
stock `lz4` at p99, 5% and 12%, and are 15% and 4% slower at p50; with warm data slower throughout.
`bytelz` is 8.1% below `lzo-rle`, C1 wants 8%, so it only just passes.

Fewer sequences also decode faster: 7276 to 6883 cycles per page for `seqlz-fast`, 7019 to 6696 for
`bytelz`. A hash of 6 bytes goes on the same way, 19 487 compress cycles and 6668 decode cycles, but
27.9% (with the tables of the 5-byte hash) and `bytelz` 30.4%, which fails C1. Dropped.

Also dropped: **one step of lazy matching**, after a match the candidate of the next position, taken
if it is longer by 2 bytes or more. 24 808 compress cycles instead of 20 400, 21% more, `seqlz-fast`
stays at 27.0%, `bytelz` 29.7% to 29.4%, decoding within 1%.

**The full benchmark after these changes** (decoder fast path, short offsets with stores, hash of 5
bytes, tables trained again), all 455 239 pages, CPU 2 at 4.5 GHz:

| codec | Σ zsmalloc cost | compress p50 / p99 | decompress cold p50 / p99 | warm p99 |
| --- | --- | --- | --- | --- |
| `lz4-prefetch` | 34.5% | 2260 / 4200 ns | 1040 / 2650 ns | 2360 ns |
| `lz4` | 34.5% | 2260 / 4200 ns | 1060 / 2600 ns | 2350 ns |
| `bytelz` | 29.7% | 3030 / 6270 ns | 1140 / 2690 ns | 2340 ns |
| `seqlz-fast` | 27.0% | 3110 / 6590 ns | 1240 / 2990 ns | 2770 ns |
| `seqlz-hc` | 25.6% | 10 960 / 15 950 ns | 1160 / 3080 ns | 2830 ns |
| `zstd -1` | 26.9% | 5210 / 10 350 ns | 2410 / 4460 ns | 3910 ns |

Against the full run before: `seqlz-fast` decodes cold in 1240 / 2990 instead of 1540 / 3130 ns, for
0.4 points more memory, now 0.1 points more than `zstd -1`, which takes twice as long at p50. `lz4`
without the prefetch also came out faster than in that run (1060 / 2600 instead of 1260 / 2900 ns),
with the same code, so differences of that size between two full runs are not all ours. In the
harness, which compresses with the page in cache, `seqlz-fast`'s compress p99 does not move with the
5-byte hash (6590 ns, 1.57 times `lz4`); in the kernel it went down 10%. The harness is not the place
to judge C3.

**The harness lets the branch predictor learn the page, too.** For each page it first compresses and
decodes once to check the roundtrip, then times 5 runs of each codec, one page after the other: every
timed run comes right after the same code on the same bytes, as the warm-up read in `/init` did.
`--decode-loop --flush` goes through all 20 000 pages of the sample before it sees a page again, with
the page and the output flushed as the harness's cold decode does. `bytelz`'s glue now prefetches like
`seqlz`'s (`explore/zram_bytelz.c`), as its kernel backend does. p50 / p99 in ns:

| codec | harness, cold (full run) | `--decode-loop 11 --flush` |
| --- | --- | --- |
| `lz4-prefetch` | 1040 / 2650 | 1400 / 2740 |
| `lz4` | 1060 / 2600 | 1940 / 3380 |
| `bytelz` | 1140 / 2690 (without prefetch) | 1770 / 2830 |
| `seqlz-fast` | 1240 / 2990 | 1840 / 3180 |

Without the learned page `seqlz-fast` is 31% slower than `lz4-prefetch` at p50 instead of 19%,
`bytelz` 26%. The loop also has TLB misses the harness does not have, each page's data is somewhere
else, while the kernel's direct map uses large pages, so neither is the kernel. The numbers to decide
with are the VM's, with the other page first; the harness is for quick comparisons of the same codec.

**The harness now times each page after other pages** (`bench/harness.cpp`). It checks 16 pages at a
time, then goes through all 16 once per repetition, first the compressions, then the warm and then the
cold decompressions, so no timed run comes right after a run on the same page. The warm decompression
finds its data in the cache by reading it and writing the output page, not by decoding it once before.
The 16 pages keep their compressed data in 1 MiB per codec. Quick benchmark, p50 / p99 in ns, two runs
each within 10 ns:

| codec | Σ zsmalloc cost | before, cold | now, cold | before, warm p99 | now, warm p99 |
| --- | --- | --- | --- | --- | --- |
| `lz4-prefetch` | 34.5% | 1020 / 2690 | 1080 / 2620 | 2380 | 2410 |
| `lz4` | 34.5% | | 1010 / 2560 | | 2380 |
| `lzo-rle` | 32.4% | | 1110 / 2500 | | 2470 |
| `bytelz` | 29.7% | 1190 / 2770 | 1230 / 2640 | 2390 | 2480 |
| `seqlz-fast` | 27.0% | 1270 / 3060 | 1470 / 3040 | 2810 | 2890 |

`seqlz-fast`'s p50 moves the most, 200 ns: 460 ns behind `lz4` instead of 210, close to the 370 ns of
the kernel. p99 hardly moves, the slowest pages were not the ones the predictor could learn. So the
quick benchmark's cold p50 can be trusted more than before, and it was too kind to `seqlz-fast` by
about half its gap to `lz4`.

Tried and dropped, measured with it: **the branch on short offsets decided early.** `off >= 8` depends
on the raw bits, so a misprediction there is found late. With class 1 for offsets 1 to 7 (3 raw bits)
instead of 1 to 15, the class and the last offset say whether an offset is short before the raw bits
are read. Tables trained again: 27.1% instead of 27.0%, cold p50 / p99 1410 / 3280 against 1470 /
3040 ns, 7625 decode cycles against 6883, 2800 more instructions per page and no fewer
mispredictions (95).

**A refill only when the bits might run out.** The decoder refilled its 64-bit buffer once per
sequence, and the next token's lookup waited for the refill's load, which with cold data is a miss.
A sequence on the fast path needs at most 11 + 12 bits, a refill leaves 56: now it refills only below
23 bits, and the escape and the literal length value refill before they read. Same format. The four
measurements do not agree:

| | before | refill below 23 bits |
| --- | --- | --- |
| loop over 2000 pages, cycles / mispredictions | 6883 / 91 | 7115 / 130 |
| quick benchmark, cold p50 / p99 | 1470 / 3040 ns | 1370 / 2970 ns |
| `--decode-loop 11 --flush`, p50 / p99 | 1840 / 3160 ns | 1895 / 3140 ns |
| kernel, cold, other page first | 2811 / 4501 ns | 2610 / 4300 ns |
| kernel, warm | 2290 / 4049 ns | 2129 / 3790 ns |

The branch on the bit count mispredicts, 39 more per page, but the load no longer holds up every
lookup. The kernel decides: 7% less at p50, cold and warm, and with cold data `seqlz-fast` is now 4%
behind `lz4` at p50 (2510 ns in the same boot) and 15% ahead at p99 (5089 ns). Kept.

**All candidates with the refill change**, one boot, 7 devices, other page first, `seqlz`'s and
`bytelz`'s backends with their own prefetch, p50 / p99 in ns:

| algorithm | used by zsmalloc | vs `lzo-rle` | read, cold | read, warm | write |
| --- | --- | --- | --- | --- | --- |
| `lz4` | 29 007 872 | +6.6% | 2510 / 4680 | 1979 / 3530 | 5470 / 9240 |
| `lzo-rle` | 27 222 016 | | 2690 / 5479 | 2060 / 3620 | 5280 / 9750 |
| `bytelz` | 25 014 272 | -8.1% | 2670 / 4190 | 2080 / 3610 | 6440 / 10 551 |
| `seqlz-fast` | 22 953 984 | -15.7% | 2620 / 4340 | 2150 / 3840 | 6360 / 10 690 |
| `seqlz-fast-lit` | 21 848 064 | -19.7% | 2760 / 5301 | 2370 / 4519 | 6850 / 12 720 |
| `seqlz-hc-lit` | 20 873 216 | -23.3% | 2840 / 5511 | 2310 / 4590 | 20 070 / 34 160 |
| `zstd` | 20 246 528 | -25.6% | 5500 / 9700 | 4650 / 7810 | 14 110 / 23 981 |

`seqlz-fast` now reads cold data as fast as `bytelz` at p50 and 150 ns slower at p99, for 8% less
memory: `bytelz` is no longer on the Pareto front. Against `lz4` it is 4% slower at p50 and 7% faster
at p99 with cold data, 9% slower with warm data, and writes 1.16 times as long at p99.
`seqlz-fast-lit` writes 1.38 times as long, which fails C3; it is a candidate for recompression, next
to `seqlz-hc-lit`.

**6 literals per refill instead of 5** in the coded literals: at most 9 bits each, 54 of the 56 bits a
refill leaves. Decode cycles 9258 to 8929 per page, mispredictions 142 to 130, quick benchmark cold
p50 / p99 1490 / 3880 to 1480 / 3740 ns, warm p99 3660 to 3530 ns, both runs alike. The check that no
stream was read too far past its end allows 54 bits now instead of 44; past the end the decoder reads
zeros, which decode as the shortest code, so for tables the trainer writes either bound holds.

Tried and dropped: **the bits to drop in the token's table entry.** Only code length plus raw offset
bits is on the chain from one token's lookup to the next; the raw bits themselves are needed for the
offset only. With `u32` entries (8 KiB) that hold the sum in bits 16 to 20: 7296 cycles instead of
7088, 1760 more instructions per page, quick benchmark cold 1290 / 3090 against 1190 / 2940 ns.

Tried and dropped: **the offsets as bytes in a stream of their own**, now built, with the refill
change in mind: without raw bits a token needs at most 11 bits, so the bit buffer lasts 4 or 5
sequences. Layout: `u16` literal count, `u16` offset bytes, literals, the offsets read downwards,
the bitstream; while encoding, the offsets grow down towards the literals, which they never reach,
because each offset of at most 2 bytes has a match of at least 4 bytes. 28.1% instead of 27.0%.
Mispredictions 130 to 114 per page, but 1500 more instructions, and quick benchmark cold 1220 / 3010
against 1190 / 2940 ns. In the kernel, other page first, cold 2659 / 4370 against 2610 / 4300 ns,
warm 2150 / 3890 against 2129 / 3790 ns, 3.5% more memory. The refill change took most of what the
raw bits cost.

**Where `seqlz-fast`'s decoder still spends its instructions**: 24 800 per page against `lz4`'s 13 750
in the loop above, at about the same mispredictions (90 against 97). Of the about 95 instructions of a
sequence on the fast path, the raw offset bits take about 15 (class to bit count, mask, two shifts, the
choice of the last offset), the checks of the fast path about 20, the refill about 12, six values live
on the stack. Priced, not built: the offsets as whole bytes in a stream of their own, read with a load
instead of taken from the bit buffer. With the raw bits widened to 0 / 8 / 8 / 16 as an estimate:
28.1% instead of 27.0%. That is between `seqlz-fast` and `bytelz` (29.7%), and would pay if it decoded
at `bytelz`'s speed; but it needs one more pointer in a loop that already has none to spare, which is
what sank `bytelz`'s stream of extensions.

Tried and dropped: **two literals per lookup** for `seqlz-fast-lit`, as `zstd`'s Huffman decoder does
(HUF_decompress4X2): a table of 2048 `u32` entries with one or two literals and their bits, the
streams each a quarter of the literals in a row instead of literal k in stream k % 4, and the last
literals of each stream one at a time. Same size, 25.5%. In the loop over 2000 pages with the data in
the cache 12% faster (8967 to 7865 cycles), but with the data cold slower: quick benchmark cold p50 /
p99 1600 / 4210 against 1560 / 3950 ns, `--decode-loop 11 --flush` on 20 000 pages 2120 / 4790
against 2080 / 4540 ns. With a table of 1024 entries (4 KiB) 8620 cycles and no better cold. The
loop exits now depend on the literals, and the short pages decode their literals mostly one stream
after the other.

## seqlz simplified: the same bytes, 800 lines less, compressing 4% faster

Status: kept, 2026-09-30. Now: Split later in "seqlz.c split in three, as lib/lz4 is". Tables trained again in "The tables trained again: 4% less on one desktop dump".

`seqlz-fast` and `seqlz-fast-lit` are the codecs that are left; `seqlz`, `seqlz-hc` and
`seqlz-hc-lit`, which coded the matches of the kernel's `lz4` and `lz4hc` again, are gone with their
backends, their table sets and the trainer's `lz4` paths. Their numbers stay in this file.
`seqlz_encode()`, `seqlz_compress()` and `seqlz_decode()` are one function each: the literals coded
or not is a flag, the scratch for coded literals an argument, 0 for pages without them. Inside, the
tables are built by one function per kind of table, the offset class is one branch-free function,
and the literal coder prices the literals where the encoder wrote them and moves literals and
bitstream to the end of the buffer only if coding pays, once. Before, every coded page copied the
literals and moved the bitstream twice, and pages of about a page of literals had their own way.
1066 lines removed, 259 added.

![seqlz-fast-lit with the matcher without its step and simplified, against the other codecs](../plots/codecs-branch.svg)

The compressed bytes are the same for every page of the three dumps and of the 16 KiB corpus, both
codecs, and so are the tables in memory: checked with a hash of each page's output and of the tables
against the code before. Loops over 2000 pages per dump, the median of 5 processes, cycles per page:

| | first dump | second dump |
| --- | --- | --- |
| compress, `seqlz-fast-lit` | 23 779 to 22 759 | 26 670 to 25 602 |
| compress, `seqlz-fast` | 21 018 to 20 158 | 23 037 to 22 185 |
| decode, `seqlz-fast-lit` | 8607 to 8583 | 9476 to 9351 |

`seqlz-fast` has no coded literals and runs the same instructions (60 054 and 60 077 per page), so
its 4% are the placement of the code. Kernel VM, two boots each with `lz4`, `lzo-rle` and `zstd` 3,
against the two boots of the matcher without its step above, first dump / second dump, us: writes
6.65, 6.63 / 7.39, 7.35 before, 6.56, 6.59 / 7.29, 7.29 after; cold reads 2.98, 2.97 / 3.17, 3.17
before, 2.99, 3.04 / 3.23, 3.23 after; per page written 7.67, 7.64 / 8.47, 8.43 before, 7.58, 7.62 /
8.39, 8.39 after. Write p99 11 720, 11 580 / 11 909, 11 690 ns before, 11 511, 11 630 / 11 650, 11
690 after. The reads are 0.03 to 0.06 us slower although the decoder's code did not change and
decodes in the same cycles in the loop; the placement of the code in the kernel moved reads by 250
ns before, see "A kernel built with clang dropped the decoder's prefetches".

The trainer on the resident pages gives other token and length tables than the compiled-in ones now,
because the matcher without its step finds other sequences; with the old matcher it gives exactly
the compiled-in ones. Retraining changes the bytes and is left for its own measurement.
## The compressor into a buffer of any size: the bitstream from the back, the same bytes in zram, writes 2% faster in the VM, kept

Status: kept, 2026-10-08. Now: One-page cost cut to 0.08% to 0.50% by "Coded literals from the matcher's table"; code in src/seqlz_compress.c since "seqlz.c split in three".

*The encoder wrote the bitstream behind room for a page of literals, so `seqlz_compress()` needed a
buffer of two pages and refused anything smaller (#122). zram gives two pages, zswap one, and `lz4`,
`lzo` and `zstd` take any buffer and fail when the page does not fit. Now the literals go to the front
of the buffer and the bitstream to its back, backwards, and at the end the bitstream is copied the
right way round behind the literals. The page is the same: same format, same bytes. Writes in the
kernel VM got 0.16 to 0.24 µs faster.* Code: `src/seqlz.c`, `enc_flush()`, `encode_emit()`,
`encoder_finish()`.

The flush writes its 8 bytes with a little endian store below the write position and moves it down,
which puts the first byte of the bitstream at the end of the buffer. Before each sequence the encoder
checks that its literals and 32 bytes more are free between the two ends; if not, the page does not
fit, nothing more is written, and `seqlz_compress()` returns 0. In two pages that never happens, by
the same count as before: at most 3972 bytes of bitstream for 4 KiB pages next to a page of literals.
`code_literals()` moves the raw literals and the bitstream to the end of the buffer it is given
instead of the end of two pages, and keeps the literals raw if the coded ones do not fit in front of
them.

**The same bytes in two pages.** `main` and the change, each page of three dumps compressed into two
pages with raw and with coded literals, a hash over all outputs: the same on all 60 000 pages, the
first desktop dump, the second and the phone's second dump.

**Kernel VM**, `tools/zram-vm/run.sh` at `986c24e0fe44`, gcc 16.2.1, `MODE=swap`, the backend's
prefetch, 20 000 pages per dump, CPU 2 at a fixed 4.5 GHz, boost off, tables of 7 October. Two kernels
built first, then 3 boots of each per dump, in turns. Means of the boots, µs, first dump / second dump:

| | swap-out, `main` | swap-out, this | swap-in, `main` | swap-in, this |
| --- | ---: | ---: | ---: | ---: |
| `lz4` | 6.403 / 6.980 | 6.393 / 6.997 | 3.223 / 3.287 | 3.230 / 3.290 |
| `seqlz-fast` | 7.087 / 7.580 | 6.850 / 7.400 | 3.570 / 3.683 | 3.577 / 3.703 |
| `seqlz-fast-lit` | 7.527 / 8.410 | 7.370 / 8.193 | 3.727 / 3.970 | 3.753 / 3.990 |

The boots of one kernel differ by at most 0.07 µs in the swap-out, except one boot of `main`'s
`seqlz-fast` on the first dump, 0.30 µs slower than the other two. `lz4`, whose code did not change,
moves by 0.017 µs at most. The reads move by 0.007 to 0.027 µs, in the noise; the decoder did not
change. Why the writes are faster is not measured. The flush stores without swapping the bytes now,
and the bitstream is written into the end of the second page instead of right behind the first.

**A buffer of exactly one page**, as zswap gives, `seqlz-fast-lit`, memory per page as zram would
store it: 4096 bytes for a page of 3625 bytes or more or one that does not fit, else its length:

| dump | two pages | one page | more |
| --- | ---: | ---: | ---: |
| first desktop dump | 19 248 989 | 19 570 416 | 1.67% |
| second desktop dump | 24 052 027 | 24 744 250 | 2.88% |
| phone, second dump | 17 303 908 | 17 649 745 | 2.00% |

Two things cost it. Coding the literals needs the raw ones, the coded ones and the bitstream in the
buffer at the same time: 504, 1126 and 501 pages keep raw literals. And the raw page is written first:
16, 58 and 92 pages whose coded page would fit fail because their raw page does not. The matcher's
table, 8 KiB, is free once the matcher is done and could hold the raw literals while they are coded,
which would take most of the first cost away. Not built: nobody gives seqlz one page yet. Built later, see
[Coded literals from the matcher's table](literals.md#coded-literals-from-the-matchers-table-a-buffer-of-one-page-costs-01-to-05-instead-of-16-to-29-kept).

**The Mi 9T: the same time, the VM's gain does not show.** zramphone in the phone's 4.14 kernel, 20 000
pages of the second phone dump, the A55 at 1.80 GHz and the A76 at 2.21 GHz, modules built with NDK
r21e and functions aligned to 64 bytes: `main` before this (`ma`) and this change (`nb`), each codec
alone in its own zramphone process, 2 runs, write means in µs; the two runs agree within 0.1 µs:

| | `ma` | `nb` |
| --- | ---: | ---: |
| A76, `seqlz-fast` | 10.97 | 11.00 |
| A76, `seqlz-fast-lit` | 11.88 | 11.92 |
| A55, `seqlz-fast` | 31.46 | 31.45 |
| A55, `seqlz-fast-lit` | 34.53 | 34.75 |

The bytes stored are the same. Within 0.22 µs, under 1%, on both cores. The 0.16 to 0.24 µs that the
VM gained are not there on the phone.

The first runs said something else, and were wrong. With all codecs in one zramphone process, the
devices taking turns per page, `nb` looked 0.6 to 1.0 µs slower than `main` for `seqlz-fast-lit` on
both cores, in 4 runs against 3 copies of `main`, and 0.5 µs faster for `seqlz-fast` on the A76. Its
warm reads moved too, with a decoder that is the same code. The copies of `main` disagreed by up to
0.44 µs among themselves: two under other names, one with `seqlz.o` 512 bytes later. A copy of `nb`
whose `code_literals()` is the same machine code as `main`'s was as slow in that run. Alone in a process
all of it is gone. So in one process a codec's time depends on the codecs whose calls run between its
own, as in "The harness on the PC: a codec's times depend on the other codecs in the run", by up to
1 µs. docs/measuring.md has the rule that follows.

## A kernel built with clang dropped the decoder's prefetches: fixed, p99 back at gcc's

Status: fixed, 2026-09-26. Now: Inline asm replaced by the kernel's prefetch() plus tools/kernel-port/x86-prefetcht0.patch ("The kernel's prefetch() on x86-64", "The kernel copy's choices", #151); PAGE_LZ_PREFETCH no longer in src/.

Android builds its kernels with clang. `tools/zram-vm/run.sh` takes `LLVM=1` for that. Kernel VM, 20 000
pages per dump, one boot per dump and compiler, the same code, gcc 16.2.1 / clang 22.1.8, ns:

| | cold read p50 | cold read p99 | cold read mean | write p50 | write p99 |
| --- | --- | --- | --- | --- | --- |
| first dump: `lz4` | 2520 / 2480 | 4880 / 4629 | 2574 / 2503 | 5440 / 5450 | 9180 / 9330 |
| `lzo-rle` | 2710 / 2729 | 5550 / 5010 | 2832 / 2778 | 5179 / 5430 | 9500 / 10 331 |
| `zstd` 3 | 5460 / 6430 | 9650 / 12 240 | 5302 / 6262 | 14 220 / 13 891 | 23 851 / 23 730 |
| `seqlz-fast-lit` | 2990 / 3300 | 4960 / 6070 | 2999 / 3308 | 7101 / 6899 | 12 540 / 12 049 |
| second dump: `lz4` | 2550 / 2489 | 4890 / 4720 | 2580 / 2526 | 5970 / 5980 | 9461 / 9610 |
| `lzo-rle` | 2740 / 2789 | 5629 / 5451 | 2886 / 2899 | 5820 / 6130 | 9720 / 10 540 |
| `zstd` 3 | 5720 / 5910 | 9449 / 10 000 | 5504 / 5678 | 14 640 / 14 891 | 23 480 / 24 450 |
| `seqlz-fast-lit` | 3230 / 3540 | 5181 / 6539 | 3186 / 3578 | 7970 / 7729 | 12 699 / 12 219 |

With gcc, `seqlz-fast-lit`'s cold p99 was about `lz4`'s; with clang it was 22% and 26% above its gcc
p99 and 1.4 and 1.8 us above `lz4`'s. Its writes got 3% faster.

The logs had the reason: with only the compressed data flushed, the backend's prefetch of it (mode 8)
takes gcc's p99 on the first dump from 5530 ns down to 4520 ns, with clang modes 0, 2 and 8 all gave
5690 to 5701 ns. The clang kernel had no prefetch at all, 0 `prefetcht0` in `seqlz.o` against 36 with
gcc. On x86-64 the kernel's `prefetch()` is `__builtin_prefetch`, only 32-bit x86 has its own inline
assembly, and the kernel builds with `-mno-sse`. Without SSE, clang drops `__builtin_prefetch` without a
warning, gcc still emits `prefetcht0`. That is not only ours: the whole gcc `vmlinux` has 811
`prefetcht0`, the clang one 141, about 100 of them ours after the fix. arm64 has its own `prefetch()`
in inline assembly, so Android phones should not have this; x86-64 kernels built with clang have it,
e.g. ChromeOS.

`PAGE_LZ_PREFETCH` in `src/page_lz.h` is `prefetcht0` in inline assembly on x86-64 without SSE,
and `__builtin_prefetch` everywhere else. The decoder, the backends and `zram-prefetch.patch` use it,
and the `kernel_seqlz_prefetch` test fails when the kernel-flags build of `seqlz.c` has no
`prefetcht0`. With it, ns, gcc / clang, one boot each:

| `seqlz-fast-lit` | warm p50 | cold read p50 | cold read p99 | cold read mean |
| --- | --- | --- | --- | --- |
| first dump, before | 2470 / 2590 | 2990 / 3300 | 4960 / 6070 | 2999 / 3308 |
| first dump, prefetch fixed | 2440 / 2539 | 2960 / 3091 | 4899 / 4990 | 2976 / 3074 |
| second dump, before | 2680 / 2810 | 3230 / 3540 | 5181 / 6539 | 3186 / 3578 |
| second dump, prefetch fixed | 2680 / 2760 | 3230 / 3320 | 5180 / 5220 | 3186 / 3263 |

clang's p99 is within 40 to 91 ns of gcc's now, gcc's own numbers did not move. At cold p50
`seqlz-fast-lit` is still 131 and 90 ns slower with clang, while `lz4` is 39 and 69 ns faster with it.
Three boots with gcc gave 2990, 2960 and 2980 ns for `seqlz-fast-lit`'s cold p50 on the first dump, but
one boot of `zstd` with clang was 18% slower than the next with nothing of `zstd` changed, so a single
boot can be off.

Where the last 90 to 131 ns go: `perf kvm` on the host, `cycles:G` with a fixed period of 50 000,
`nokaslr` for the guest's symbols, one boot per compiler with only `seqlz-fast-lit`, 1.44 million
decodes each, half of them the untimed reads before. `seqlz_decode_scratch` takes 2.6% more cycles with
clang, 93 cycles or 21 ns per decode; `decode_literals` takes the same. The rest is the kernel's own
read path: with clang `lz4`'s decoder is about 100 ns faster in userspace, 5366 against 4897 cycles,
but its reads in the VM only 39 to 69 ns, so the path around the decoder loses 30 to 60 ns with clang,
for every codec.

Tried for the 21 ns: clang keeps the table prefetches of `seqlz_decode_scratch` as loops, where their
samples were its largest extra cost; with a count known at compile time it unrolls all 96. Cold mean
3121 and 3285 ns against 3074 and 3263 ns with the loops: no gain, not kept.

## The kernel's prefetch() on x86-64, fixed in the kernel: a patch gives clang its prefetches back

Status: kept, 2026-10-07. Now: Line 5404 ("inline assembly stays") stale: "The kernel copy's choices" moved the codec to prefetch() with the patch in the series (#151). Other users of prefetch(), 24 Oct: polled io_uring on null_blk 2.25% and getcwd() 1.26% faster with the patch in a clang build, the rest within noise. 25 Oct: the patch also gives x86-64 a working prefetch_range(), empty since ab483570a13b (2007) with any compiler: gcc 16.2.1 adds 16 prefetcht0 to hfi1's receive functions and 8 to scsi_debug's resp_pre_fetch(), none in a defconfig; the changelog has Fixes: ab483570a13b and links Youling Tang's unmerged series of May 2024, which found the empty prefetch_range() too. 3 Nov: sent to tip on its own, commit 9f956feae175 on tip/master 2305edc99ef7 (v7.4-rc1), to the x86 maintainers, Cc LKML and llvm: https://lore.kernel.org/20261103060658.696994-1-martin.ankerl@gmail.com/ 3 Nov: Acked-by Nick Desaulniers. 4 Nov: Andi Kleen asked whether the inline assembly makes gcc's code worse than the builtin; answered in the thread: gcc 16.2.1 x86-64 defconfig vmlinux with and without the patch, same .text size, 62 prefetcht0 in both, 23 of 130 789 functions differ (21 in the order of instructions only), system calls that reach 8 of them -0.7% to 0.0% in a KVM guest with one CPU, 10 boots per kernel, so one prefetch() for both compilers. No answer from the x86 maintainers by 28 Nov.

*"A kernel built with clang dropped the decoder's prefetches" put `prefetcht0` into the codec as inline
assembly, because the kernel's `prefetch()` is nothing in a clang-built x86-64 kernel. A patch for
`arch/x86` makes `prefetch()` a `prefetcht0` on x86-64. With it the codec can use the kernel's
`prefetch()` and swaps in as fast as with its own instruction; without it, 120 to 180 ns slower per
swap-in and 740 to 810 ns at p99.* The patch is commit `d746b5e94690` on the branch `x86-prefetcht0` of the Linux tree,
sent to tip on 3 Nov 2026 and acked by Nick Desaulniers. Since #151 it is `tools/kernel-port/x86-prefetcht0.patch`: `port.py` applies it to the tree
it writes into, unless the tree has it, the codec uses `prefetch()`, and `check.sh` fails when the
kernel copy built for x86-64 has no `prefetcht0`.

x86-64 does not define `ARCH_HAS_PREFETCH`, only 32-bit does, so `<linux/prefetch.h>` makes
`prefetch(x)` `__builtin_prefetch(x)`, and that macro hides the inline function of
`arch/x86/include/asm/processor.h`. With `-mno-sse` gcc 16.2.1 still emits `prefetcht0`, clang 22.1.8
emits nothing. The patch defines `ARCH_HAS_PREFETCH` for both and gives x86-64 a `prefetch()` of
`prefetcht0` in inline assembly. Not the alternative of 32-bit, which patches in `prefetchnta` on every
CPU with SSE and would change gcc's code.

`prefetcht0` in `vmlinux`, x86-64 defconfig with zram, the codec on the kernel's `prefetch()`:

| | without the patch | with it |
| --- | ---: | ---: |
| clang 22.1.8 | 10 | 89 |
| gcc 16.2.1 | 845 | 845 |

The 10 are inline assembly elsewhere; the codec's own instruction adds 33. 716 of gcc's 845 are in
`lib/zstd`, which calls `__builtin_prefetch` through its own macros and has none in clang builds, with
the patch or without.

**In the VM.** `tools/zram-vm/run.sh`'s kernel at `986c24e0fe44`, built with clang 22.1.8, `MODE=swap`,
the backend's prefetch, 20 000 pages of the first desktop dump, CPU 2 at 4.5 GHz, boost off, the three
kernels booted in turns, 3 boots each, ns:

| kernel | `seqlz-fast-lit` `zcomp_decompress()` | its swap-in, mean | its swap-in, p99 | `lz4` swap-in, mean |
| --- | ---: | ---: | ---: | ---: |
| the codec's own `prefetcht0`, as now | 1972 to 1983 | 3768 to 3771 | 5843 to 5868 | 3153 to 3172 |
| the codec on `prefetch()` | 2086 to 2155 | 3887 to 3950 | 6609 to 6653 | 3158 to 3190 |
| the codec on `prefetch()`, the patch | 1978 to 1988 | 3761 to 3775 | 5777 to 5833 | 3170 to 3181 |

The swap-outs are the same in all three, 7523 to 7557 ns for `seqlz-fast-lit`, 6435 to 6525 for `lz4`.
`lz4` itself does not prefetch, and the fault around it did not get faster either, so as far as this
shows none of the kernel's `prefetch()` calls is on the path of a swap-in.

So the codec's inline assembly stays until the patch is in the kernel; with it, `PAGE_LZ_PREFETCH` can be
`prefetch()` in kernel builds. Not measured: `zstd` with prefetches in a clang build.

**The kernel's other users of `prefetch()`, 24 Oct.** On tip/master `ca46e0d235bc`, x86-64 defconfig with
zram, without the codec, `vmlinux` has 8 `prefetcht0` with clang 22.1.8 and 57 with the patch; gcc 16.2.1
has 62 with it or without. The 49 new ones are in 34 functions: `__blk_mq_alloc_requests()`,
`blk_mq_end_request_batch()`, `prepend_path()`, `__dentry_path()`, `task_sched_runtime()`,
`__alloc_skb()`, `net_rx_action()`, `tcp_ack()`, the UDP receive paths, and 22 in the drivers e1000, tg3,
sky2, r8169 and forcedeth, mostly their receive paths. `tools/prefetch-vm/run.sh` builds the tree with
and without the patch and times system calls that reach them in a VM with one CPU, CPU 2 at 4.5 GHz,
boost off, the two kernels booted in turns, 6 boots each, ns per call, median over the boots (range):

| benchmark | clang, without the patch | clang, with it | difference | gcc, same code twice |
| --- | ---: | ---: | ---: | ---: |
| `nullb_iopoll`, polled io_uring on `null_blk` | 680.1 (679.6..684.6) | 664.9 (663.1..668.4) | -2.25% | +0.39% |
| `getcwd`, 40 directories deep | 912.9 (912.0..1019.4) | 901.4 (900.1..907.3) | -1.26% | +0.00% |
| `nullb_pread`, `O_DIRECT` from `null_blk` | 1148.6 (1146.6..1156.5) | 1131.8 (1116.0..1143.3) | -1.46% | +1.73% |
| `udp_rr` | 4641.3 (4636.4..4658.1) | 4621.9 (4598.2..4637.5) | -0.42% | +0.15% |
| `cputime`, `CLOCK_THREAD_CPUTIME_ID` | 489.3 (489.1..494.6) | 490.7 (489.3..493.0) | +0.29% | +0.08% |
| `times` | 498.7 (498.3..501.6) | 498.0 (496.8..500.2) | -0.13% | +0.05% |
| `udp_stream` | 2066.2 (2063.0..2071.0) | 2069.8 (2062.2..2074.3) | +0.18% | +0.09% |
| `tcp_rr` | 5919.6 (5909.1..5936.9) | 5920.6 (5901.8..5979.1) | +0.02% | -0.27% |
| `tcp_stream` | 4132.0 (4128.0..4145.4) | 4139.8 (4132.7..4162.7) | +0.19% | -0.06% |

gcc's two kernels have the same 62 `prefetcht0`, so their difference is the noise. Only `nullb_iopoll`
and `getcwd` are outside it, with the ranges apart; `nullb_pread`'s -1.46% is less than gcc's +1.73%.
This went into the patch's changelog. Not measured: the network card paths, which need hardware, and
`task_sched_runtime()` with many threads on many CPUs, where commit `6075620b0590` measured its gain.

```sh
sudo tools/pc-bench.sh set
TMPDIR=~/.cache/seqlz-tmp BOOTS=6 tools/prefetch-vm/run.sh <linux tree>          # clang
TMPDIR=~/.cache/seqlz-tmp BOOTS=6 CC=gcc tools/prefetch-vm/run.sh <linux tree>   # the control
```

## The macros of seqlz.c as inline functions: the same time in the VM, on the phone no more than where a module lands, kept

Status: kept, 2026-10-07. Now: Literal streams later arrays ("Five simplifications"); file split ("seqlz.c split in three"). Verdict current.

*#108 asks for the macros of `seqlz.c` as `__always_inline` functions, as the kernel's coding style
wants them: `ENC_LIT`, `ENC_FLUSH`, `LIT_REFILL`, `LIT_DECODE`, `LIT_DECODE_MASKED` and `NEXT_TOKEN`
used the caller's local variables. They keep 8 literal streams in registers, so the issue wanted a
measurement on the phone first. In the kernel VM the time is the same with gcc and clang. On the Mi 9T
the module with the functions wrote `seqlz-fast-lit` 0.5 to 0.9 µs slower on the A76, but so did a
module that has exactly `main`'s code for the literals: it is where a module lands, not the functions.*
Kept.

The functions return the stream's new bits and take a pointer only where a macro changed a second
variable, e.g. `lit_flush()` returns the stream's new position and takes the bit count and the sum by
pointer. `LIT_DECODE` and `LIT_DECODE_MASKED` are one function with the mask as argument. The
compressed bytes are the same. The machine code is not: each of the four functions for the literals
alone changed the code gcc writes for `code_literals()` or `decode_literals()`, `lit_decode()` even
changed `code_literals()`, which does not call it. Only `next_token()` gives the same code in a kernel build
with gcc 16.2.1, clang 22.1.8 and the NDK's clang 21 for arm64; with the phone's NDK r21e (clang 9) it
gives `seqlz_decode()` other registers, at the same number of instructions.

Kernel VM of `tools/zram-vm/run.sh` at `986c24e0fe44`, `MODE=swap`, the backend's prefetch, 20 000 pages
of the first desktop dump, CPU 2 at 4.5 GHz, boost off, `main` and the functions booted in turns, 3 boots
each, µs per page written:

| kernel | codec | `main` | functions |
| --- | --- | --- | --- |
| gcc 16.2.1 | `seqlz-fast-lit` | 8.70, 8.73, 8.77 | 8.77, 8.77, 8.74 |
| gcc 16.2.1 | `seqlz-fast` | 8.42, 8.43, 8.18 | 8.20, 8.19, 8.16 |
| clang 22.1.8 | `seqlz-fast-lit` | 8.73, 8.76, 8.76 | 8.72, 8.72, 8.74 |
| clang 22.1.8 | `seqlz-fast` | 8.19, 8.16, 8.21 | 8.17, 8.17, 8.18 |

Two boots of `main` wrote `seqlz-fast` 0.24 µs slower than all the others, which is what a boot can do.

On the Mi 9T, `zramphone` with the 20 000-page sample of the second phone dump, cpu2 (A55) at 1804.8 MHz
and cpu7 (A76) at 2208 MHz, 3 rounds with the order rotated, each version its own module built with
NDK r21e and every function aligned to 64 bytes. To see what a module's place alone does, every run has
`main` twice, as `ma` and under another name as `mc`, and the module measured was loaded between them.
µs per page written, the means of 3 rounds:

| run | core | codec | `ma` | `mc`, the same as `ma` | measured |
| --- | --- | --- | ---: | ---: | ---: |
| the functions | A76 | `seqlz-fast-lit` | 14.12 | 14.40 | 15.05 |
| the functions | A76 | `seqlz-fast` | 14.38 | 13.94 | 13.17 |
| the functions | A55 | `seqlz-fast-lit` | 53.15 | 53.70 | 53.97 |
| the functions | A55 | `seqlz-fast` | 49.78 | 50.17 | 48.56 |
| only `next_token()` | A76 | `seqlz-fast-lit` | 13.83 | 14.39 | 14.96 |
| only `next_token()` | A76 | `seqlz-fast` | 13.94 | 13.91 | 13.28 |
| only `next_token()` | A55 | `seqlz-fast-lit` | 53.25 | 53.83 | 54.24 |
| only `next_token()` | A55 | `seqlz-fast` | 49.91 | 49.80 | 48.91 |

The module with the functions looked 0.6 to 0.9 µs slower for `seqlz-fast-lit` on the A76, more than `ma`
and `mc` differ. Then the same with only `next_token()` a function: its literal coder and decoder and its
whole compressor are `main`'s code, instruction for instruction, and still it wrote `seqlz-fast-lit` 0.5
to 0.9 µs slower than `ma` and `mc`, 11.81 against 10.93 and 11.30. Both measured modules also made
`seqlz-fast` 0.6 to 1.2 µs faster on the A76. That is the module's place, the second module loaded, not
its code: within one module the literal pages pay and the raw ones gain. On the A55 every difference is
within the 2 µs its rounds move. A first run without `mc` gave 14.55 against 14.09 for
`seqlz-fast-lit` on the A76, and 13.15 against 13.29 for `seqlz-fast`.

So the functions cost nothing that these runs can show. The order of the modules was not swapped; a run
with the functions loaded first would show the place directly. With the functions, checkpatch has no
`MACRO_ARG_REUSE` left in `tools/kernel-port/`.

## The kernel copy for review: helpers, named numbers and shorter comments, 58 comment lines fewer for 48 code lines more, the same speed on the Mi 9T, kept

Status: kept, 2026-12-21. Now: current.

*Four reviews of the kernel copy, one per part (compressor, decoder, literal coder, interface), as an
upstream reviewer would read it, named what makes it hard to review: `seqlz_code_own()` with 87 lines
and 4 levels of nesting, numbers without a name (`>> 36`, `16U`, `31U`, `115U`, `889523592379ULL`),
the encoder's top comment of 44 lines on four topics, the decoder's argument that `count` stays at 0 or
more spread over five places, a comment on `lit_refill()` that sat above another function, and
measurement stories in the comments. All of it changed with the same bytes at every level: the kernel
copy has 2301 code lines instead of 2253, 1114 comment lines instead of 1172, 101 functions instead of
95, checkpatch `--strict` 0 findings instead of 1. Only `code_sampled()`, `seqlz_code_own()` and
`seqlz_delta_literals()` get other machine code, with fewer instructions; Mi 9T kernel inside the spread
of two copies of `main`: kept.* Code: PR `readability`, 5 commits, `src/seqlz_*.c`, `src/seqlz_*.h`,
`tools/kernel-port/`.

Changes that gave other machine code on a hot path were not kept: the matcher's backward extension as
one `while` (gcc level 3 compress +489 instructions per page), a `lazy_longer()` helper in
`seqlz_match_block()` (+141), `store_tail()` with `memcpy()` (+138), `read_lit_header()`'s outputs as a
struct, `decode_block()`'s head and escape as helpers. The own table's gain clamp as `if`/`else if`
instead of the ternary: clang 9 arm64 +14 at level 3. Also not kept: `BITS_TO_BYTES()` (other x86 code),
`U8_MAX` as a mask (it is a bound, not a mask), the table generator without `-I tools/include` (then
`seqlz_format.h` and `seqlz_tables.h` use `u8` and `static_assert` without their includes). The
measurement stories that left the comments are in the entries they came from, e.g.
[the decoder's second round](format.md#second-round-branches-tails-and-table-sizes)
for the 5 bits of the match length.

**Instructions per page**, same bytes. gcc 16.2.1 x86-64: `seqlz-worst --level <n> count`, the mean of
the ten samples' means. clang 9 arm64 (NDK r21e, freestanding, `-O3` and the kernel's flags):
qemu-aarch64 `-d exec` on 500 pages, 50 of each sample. `main` (`822d538`) / branch:

| what | gcc `main` | gcc branch | clang 9 `main` | clang 9 branch |
| --- | --- | --- | --- | --- |
| `seqlz-1` compress / decode | 51 100 / 17 612 | 51 100 / 17 612 | 39 166 / 16 733 | 39 166 / 16 732 |
| `seqlz-2` compress / decode | 57 369 / 21 222 | 57 369 / 21 222 | 44 140 / 21 128 | 44 140 / 21 127 |
| `seqlz-3` compress / decode | 79 426 / 25 364 | 79 122 / 25 364 | 66 075 / 24 744 | 66 001 / 24 743 |

**Mi 9T kernel** (Linux 4.14, `tools/zram-phone/`, NDK r21e clang 9 `-O3`), µs per page, mean of 5
rounds, `BUS=1`, `phone-mi9t-2026-10-04-sample20000`, branch at `aae209e`, before the comment trim and
the review's renames, which `samecode.sh` shows give the same code:

| A76, 2208 MHz | write | warm read | cold read |
| --- | --- | --- | --- |
| `main`-3 | 14.49 | 5.13 | 9.21 |
| `main` copy-3 | 14.57 | 5.09 | 9.21 |
| branch-3 | 14.47 | 5.12 | 9.10 |
| `main`-2 | 10.52 | 4.38 | 8.15 |
| `main` copy-2 | 10.56 | 4.34 | 8.12 |
| branch-2 | 10.61 | 4.35 | 8.03 |

| A55, 1804.8 MHz | write | warm read | cold read |
| --- | --- | --- | --- |
| `main`-3 | 38.05 | 14.32 | 36.70 |
| `main` copy-3 | 37.94 | 14.38 | 36.72 |
| branch-3 | 37.93 | 14.31 | 36.66 |
| `main`-1 | 26.50 | 11.55 | 29.97 |
| `main` copy-1 | 26.54 | 11.60 | 29.83 |
| branch-1 | 26.54 | 11.63 | 30.04 |

Not measured: the kernel VM.

## The levels in one block per file, level 2's coder apart from level 3's: 68 guards to 43, the same speed in the VM, the A55's cold reads 1.4 µs slower from where the code lies, kept

Status: kept, 2026-11-04. Now: no levels and none of the guards since 1 Jan 2027 ([one level](format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)). Before: current.

*Can the `#if SEQLZ_LEVELS` guards of #340 shrink without costing time? Level 3's code moved into one
block at the end of `seqlz_compress_literals.c`, the whole-file guards of both literal files went (a
build of one level leaves the files out), the headers got one block per level, and `code_literals()`
became `code_sampled()` for level 2 and the body of `seqlz_code_own()` for level 3, both ending in
`lit_finish()`. Kernel-copy files: 68 guards to 43, the `(void)` stand-ins gone; the rest are hooks in
`decode_block()`, `encode_seq()`, `seqlz_match_block()` and `read_lit_header()`. Machine code
(`tools/samecode/samecode.sh` against `origin/main`): level 1 and the decoder the same with gcc and
clang on x86-64 and clang on arm64, the coders of levels 2 and 3 not. Inlined into `seqlz_code_own()`,
`code_sampled()` made its frame 792 bytes instead of 696, so level 3 calls it, `code_sampled_own()`,
and the frame is 608. Bytes the same on ten samples. Kernel VM, gcc and clang, four samples: every
level within the control copy, and level 1, the same code, moves as much as levels 2 and 3. Mi 9T,
two modules of each: writes and warm reads the same within 0.1 µs, the A76's cold reads 0.1 to 0.16
µs faster, the A55's cold reads 1.4 µs slower at levels 1 and 2 in both copies of the branch, beyond
the 1.0 µs between two copies of `main`. The modules' decoders are the same instructions
(`seqlz_decompress()`, `seqlz_decode_literals()`, `read_own_table()`), the text is 512 bytes larger
in front of them: where the code lies, not what it is. Kept: the decoder is the same, and the A55's
cold reads moved as much as level 1, which did not change.* Code: `code_sampled()`, `lit_finish()`,
`code_sampled_own()`, `seqlz_code_own()` in `src/seqlz_compress_literals.c`, `src/seqlz_internal.h`;
branch `level-split`, PR #340.

**Setup.** Base `origin/main` at `6f33d12`, the worktree with the branch uncommitted on top of
`7763717`. The gcc VM run and the instruction counts of ten samples are of the code before `own` was
set to NULL first, as `main` does; the Mi 9T and the clang VM run of the code as kept. Kernel VM: `tools/zram-vm/run.sh` with `VARIANTS="main=<worktree of main> same=."`,
`ALGOS=seqlz-1,seqlz-2,seqlz-3,main-1,main-2,main-3,same-2,same-3`, `BOOTS=3 MODE=swap`, p3, p5,
zram0, zram0-2026-09-24, kernel `finehill` with gcc 16.2.1 and with clang 22.1.8 (`LLVM=1`); the log
has no line of the host's clocks. Mi 9T: `tools/zram-phone/run.sh` with `BUS=1 COOL=45 ROUNDS=4`, p3,
modules `a`, `a2` of `main` and `c`, `c2` of the branch, NDK r21e's clang 9 at -O3. Instructions:
`seqlz-worst --level N count`, ten samples, gcc 16.2.1, Ryzen 9 7950X.

Kernel VM, the mean of the four samples of `main-N` against `seqlz-N` (negative: `main` faster), and
the control `same-N` against `seqlz-N`:

| | gcc swap-out | warm swap-in | flushed swap-in | clang swap-out | warm swap-in | flushed swap-in |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| level 1 | +0.2% | -0.7% | +0.6% | +1.4% | -0.3% | +0.6% |
| level 2 | -0.2% | -0.7% | +0.4% | +0.9% | +0.3% | +0.2% |
| level 3 | -0.2% | -0.2% | +0.2% | +0.2% | -0.2% | +0.3% |
| control level 2 | +0.7% | +0.1% | +0.7% | +0.4% | +0.6% | -0.3% |
| control level 3 | 0.0% | 0.0% | +0.4% | +0.4% | 0.0% | -0.1% |

Mi 9T, µs per page, the mean of the two copies, `main` to the branch:

| | write | warm | cold |
| --- | ---: | ---: | ---: |
| A55 level 1 | 28.09 to 28.14 | 11.40 to 11.50 | 28.55 to 29.93 |
| A55 level 2 | 30.99 to 30.97 | 13.04 to 13.10 | 31.85 to 33.31 |
| A55 level 3 | 48.61 to 48.59 | 15.76 to 15.78 | 38.17 to 38.25 |
| A76 level 1 | 10.38 to 10.41 | 3.88 to 3.89 | 7.25 to 7.14 |
| A76 level 2 | 11.33 to 11.35 | 4.56 to 4.55 | 8.38 to 8.22 |
| A76 level 3 | 18.24 to 18.23 | 5.77 to 5.74 | 9.97 to 9.96 |

The A55's cold reads of the two copies: `main` 28.24 / 28.86 at level 1, 32.36 / 31.34 at level 2; the
branch 29.89 / 29.97 and 33.03 / 33.58. Two copies are two modules of the same source, loaded at other
addresses, but with the same layout inside: they do not show what moving the decoder within the
module does.

Instructions per page, ten samples: levels 1 and 2 the same to 0.01%, decoding the same at every
level. Level 3 compresses with 0.61% more, 581 instructions per page, all in the loop of `lit_sums()`:
gcc vectorized its 8 sums with SSE in the new `seqlz_code_own()` (`movq`, `movhps`, `paddq`), where
`main` has 8 adds in registers. With `-fno-tree-slp-vectorize` on both, level 3 is +0.04%. The kernel
builds `lib/` without SSE and NEON, so this is userspace only. `code_sampled()` inlined again into
`seqlz_code_own()` changed nothing of it, and `own` set to NULL before the test of `code_sampled()`,
as `main` does and as kept, 8 instructions per page on p3 and 4 on zram0.

**After the review, the code as merged.** `code_sampled()` is one `noinline` copy for both levels, with
`coded_min` an argument, where it was inlined into `seqlz_code_literals()` and into a level-3 copy;
`SEQLZ_LIT_CODED` is in every build again, with one raw-literal path in `decode_block()`. Stack frames
`seqlz_decode_literals()` 648, `seqlz_code_own()` 608, `code_sampled()` 504 bytes. Instructions per
page, ten samples, against `main`: level 1 the same, level 2 compresses with 3.8 more (+0.01%), level 3
+0.60% as above, decoding the same at every level, bytes the same. Kernel VM, gcc, four samples, the
mean of `main-N` against `seqlz-N` (negative: `main` faster):

| | swap-out | warm swap-in | flushed swap-in |
| --- | ---: | ---: | ---: |
| level 1 | +0.5% | -0.7% | -0.4% |
| level 2 | +0.2% | -0.5% | -0.5% |
| level 3 | -0.4% | -0.4% | -0.4% |
| control level 2 | 0.0% | +0.3% | +0.1% |
| control level 3 | -0.2% | -0.1% | 0.0% |

Level 1, the same code, moves by up to 0.7% again; level 3's swap-ins, the same decoder, by 0.4%. The
Mi 9T and clang were not run again.

Not measured: the A55's cold reads with the layout held, e.g. the branch's decoder at `main`'s
address; levels 1 and 2 built alone (`SEQLZ_LEVELS=1`, `2`) in the VM or on the phone.

## Level 2's coder without the pricing of every literal, the stream sizes without memcpy(): half the coder's text, level 2 writes 1.3% faster on the A76, the same in the VM, kept

Status: kept, 2026-11-01. Now: `code_literals()` is `code_sampled()` for level 2 and `seqlz_code_own()` for level 3 since 4 Nov, `sampled` gone with it ([one block per level](#the-levels-in-one-block-per-file-level-2s-coder-apart-from-level-3s-68-guards-to-43-the-same-speed-in-the-vm-the-a55s-cold-reads-14-µs-slower-from-where-the-code-lies-kept)).

*Two leftovers of the kernel copy's review of 1st November. `seqlz_code_literals()`, level 2, always
has slots and no table of the block's own, so it always takes the table from a sample
([the slots](literals.md#the-literal-table-from-a-sample-the-streams-into-slots-level-2-writes-14-to-18-faster-on-the-mi-9t-for-05-bytes-per-page-kept-the-sample-before-the-pass-level-3-from-the-counts-and-four-counts-not-kept)),
but its copy of `code_literals()` kept the branch that prices every literal, as the compiler cannot know
that `spare` is not NULL. A constant argument, `sampled`, drops it: 14 896 to 7 350 bytes of text with
gcc, 7 456 to 3 460 on arm64. Testing `raw` instead of `spare` did the same for level 2 but made gcc's
level 3 run 565 more instructions per page (0.58%), so level 3 keeps its test and its code. And
`lit_stream_sizes()` copied the stream sizes with a `__builtin_memcpy()` of variable length, a call
with clang and a chain of branches with gcc; two loads of a fixed size do it now, 12 to 18 fewer decode
instructions per page. On the Mi 9T level 2 writes 0.15 µs faster on the A76 (1.3%), where two copies
of the base differ by 0.03, and runs about 700 instructions per page fewer on both cores; the A55's
writes and all reads move within the copies, and so does everything in the kernel VM with gcc and
with clang. With gcc in user space level 2 compresses with 155 more instructions per page (0.26%): the
loop of `lit_streams()` holds about 23 values, more than x86-64's 15 registers, and spills 3 more of
them per pass. Kept: half the code, and no time lost where it is measured.* Code: `code_literals()`
and `seqlz_code_literals()` in `src/seqlz_compress_literals.c`, `lit_stream_sizes()` in
`src/seqlz_decompress_literals.c`; branch `level2-coder`. `lit_streams()` as `noinline`, so that it
compiles the same for both levels: level 2 +164 and level 3 +318 instructions per page with gcc, not
kept.

**Setup.** Base: branch `drop-16k` (#318) at `eb87720`. Mi 9T: `tools/zram-phone/run.sh` with `BUS=1
COOL=45 ROUNDS=4 COUNTS=1`, p3, modules of NDK r21e's clang 9 at -O3, two copies of each build (`a`,
`a2` the base, `c`, `c2` the change). Kernel VM: `tools/zram-vm/run.sh` with `VARIANTS="base=<drop-16k>
same=."`, `MODE=swap`, 3 boots, p3, p5, zram0 and zram0-2026-09-24, kernel built with gcc 16.2.1 and
with clang (`LLVM=1`). Instructions in user space: `seqlz-worst --level N count`, p3, gcc 16.2.1, Ryzen
9 7950X; where they go: callgrind on the first 2000 pages of p3. Text: `tools/samecode/samecode.sh`'s
builds of the kernel copy.

Mi 9T, µs per page, the two copies of each build:

| level 2 | A76 write | A76 warm | A76 cold | A55 write | A55 warm | A55 cold |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| base | 11.53 / 11.56 | 4.65 / 4.61 | 8.17 / 8.41 | 31.20 / 31.37 | 13.11 / 13.13 | 33.43 / 33.84 |
| kept | 11.39 / 11.40 | 4.67 / 4.65 | 8.26 / 8.27 | 31.11 / 31.08 | 13.13 / 13.17 | 32.54 / 34.07 |

Kernel instructions per page, level 2: A76 402 826 / 402 840 to 402 190 / 402 139, A55 404 388 /
404 414 to 403 690 / 403 737. Level 3: A76 write 18.36 / 18.33 to 18.29 / 18.30 µs, A55 48.63 /
48.62 to 48.64 / 48.47, instructions within 150. A first run with the `raw` test: level 2 the same
within 0.1 µs, A76 writes 0.06 µs faster.

Kernel VM, level 2 swap-out, µs per page, the change against base and the control copy against the
change:

| | p3 | p5 | zram0 | zram0-2026-09-24 |
| --- | ---: | ---: | ---: | ---: |
| gcc: change | 7.504 | 7.551 | 8.039 | 8.872 |
| gcc: base | +0.012 | -0.011 | +0.028 | +0.003 |
| gcc: control | +0.016 | +0.020 | +0.026 | +0.028 |
| clang: change | 7.124 | 7.165 | 7.637 | 8.363 |
| clang: base | +0.021 | +0.029 | +0.017 | +0.048 |
| clang: control | -0.015 | -0.029 | -0.043 | -0.074 |

Swap-ins and level 3 within the control copy for both compilers. A first run with gcc and the `raw`
test had the base 0.03 to 0.04 µs faster in level 2's swap-outs on all four dumps, the control 0.00 to
0.04; the final code's run does not repeat it.

User space, x86-64 gcc 16.2.1, p3, instructions per page:

| | level 2 compress | level 3 compress | level 2 decode | level 3 decode |
| --- | ---: | ---: | ---: | ---: |
| base | 59 636.9 | 96 770.4 | 21 470.0 | 29 063.9 |
| `raw` test | 59 790.9 | 97 335.5 | 21 458.5 | 29 045.7 |
| `sampled` (kept) | 59 791.7 | 96 770.4 | | |
| and `lit_streams()` `noinline` | 59 801.3 | 97 088.1 | | |

Text of the kernel copy, bytes:

| | x86-64 gcc | x86-64 clang | arm64 clang |
| --- | ---: | ---: | ---: |
| `seqlz_code_literals()` | 14 896 to 7 350 | 10 856 to 5 557 | 7 456 to 3 460 |
| `seqlz_code_own()` | 17 476, the same code | 15 780 to 15 767 | 10 652 to 10 604 |
| `seqlz_decode_literals()` | 5 854 to 5 797 | 5 388 to 5 464 | 5 064 to 5 088 |

Not measured: the Pixel 9a; other dumps on the phone.

## The matcher calls encode_seq() itself, as in the kernel copy: level 3 writes 0.6% faster in the VM with clang, levels 1 and 2 the same, kept

Status: kept, 2026-10-30. Now: current.

*Since #284 `src/seqlz_match.h` calls `encode_seq()` itself, with the kernel copy's signature, instead
of a callback that every caller passed as a constant `__always_inline` function; the encoder moved to
`src/seqlz_encoder.h` and `seqlz_find()` and `seqlz_encode()` to `src/seqlz_harness.c`. The kernel copy
did not change: `port.py` made that direct call before too. But everything built from `src/`, the
benchmarks, the VM's backends and the phone's module, now gets the matcher as the kernel does, and
clang 9 for arm64 allocated registers a little differently in `compress_own()` and
`seqlz_compress_block()`. Does that change the time? In the kernel VM with clang, the mean over the
four VM samples: levels 1 and 2 write as fast as before, within the control's spread; level 3 writes
0.6% faster, in each of the four samples by 0.2% to 0.8%, where the control moves by -0.3% to +0.2%.
Swap-ins are the same, the decoder did not change. Kept: it was done for the reading, not for speed.*
Code: PR #284, commit `16fddb0`; before it `96a63d7`.

**Kernel VM**, `tools/zram-vm/run.sh` on `5b0764a53235` with `LLVM=1`, clang 22.1.8, `MODE=swap`,
3 boots per kernel, the four VM samples of 20 000 pages, Ryzen 9 7950X, the VM's CPU at a fixed
4.5 GHz, boost off. `VARIANTS="pre=<96a63d7> same=."` from `16fddb0`: `seqlz-N` is `16fddb0`, `pre-N`
the code before #284, `same-N` a second copy of `16fddb0`, the control. Swap-out, the mean over the
boots, µs per page:

| | p3 | p5 | zram0 | zram0-2026-09-24 | mean |
| --- | --- | --- | --- | --- | --- |
| `seqlz-1` | 5.983 | 6.046 | 6.484 | 7.011 | 6.381 |
| `pre-1` | 5.972 | 6.047 | 6.470 | 7.007 | -0.1% |
| `seqlz-2` | 6.541 | 6.541 | 7.017 | 7.850 | 6.987 |
| `pre-2` | 6.544 | 6.553 | 7.005 | 7.824 | -0.1% |
| `same-2` | 6.567 | 6.584 | 7.043 | 7.866 | +0.4% |
| `seqlz-3` | 10.029 | 9.908 | 10.448 | 11.954 | 10.585 |
| `pre-3` | 10.053 | 9.965 | 10.533 | 12.021 | +0.6% |
| `same-3` | 10.000 | 9.882 | 10.473 | 11.953 | -0.1% |

Warm and flushed swap-ins, mean over the samples: `pre` against `seqlz` -0.8% to +0.2%, the control -0.1%
to +0.3%.

Not measured: gcc, whose code for `compress_block()` on x86-64 is byte for byte the same as before and
for `compress_own()` differs in the order of one `lea`'s operands; the phone.

```sh
VARIANTS="pre=<a checkout of 96a63d7> same=." LLVM=1 BOOTS=3 MODE=swap \
    ALGOS=seqlz-1,seqlz-2,seqlz-3,pre-1,pre-2,pre-3,same-2,same-3 \
    tools/zram-vm/run.sh <linux tree> ~/seqlz-corpus/phone-dump/p3-sample20000 >p3.log
tools/zram-vm/variants.py p3.log
```

## The matcher's first candidate as a constant instead of a load from the cleared table: levels 1 and 2 write 2% slower with clang, not kept

Status: not kept, 2026-10-30. Now: current.

*`seqlz_match_block()` clears its table and then loads `cand = table[h]` for position 1, which is
always 0. Is `cand = 0` and `get_unaligned_le32(src)` cheaper? In userspace gcc and clang already fold
the load, the code is the same. In the kernel copy they do not: `tools/samecode/samecode.sh` finds
`compress_own()` and `seqlz_compress()` different on x86-64 with gcc and clang and on arm64, and the
phone's module differs too. One load per block less, but the matcher is inlined into both functions and
gets other registers, which reaches its loop. Measured, the same bytes stored: on the Mi 9T levels 1
and 2 write 0.5 to 0.6 µs slower on the A55 and 0.3 to 0.4 µs on the A76 (1.8% to 3.4% of the mean of the two copies of `main`), where two copies
of `main` differ by at most 0.10 µs; in the kernel VM with clang 2.0% to 3.1% slower, with gcc 1.2% to 1.8%
faster. A sign that turns between gcc and clang is where the code lands, and clang is what Android
builds with. Not kept: the load stays, with a comment that says it reads 0 and why it stays.* Code:
`seqlz_match_block()` in `src/seqlz_match.h`; not committed, a one-line change on `f7fa44d`.

**The Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, 4 rounds, 20 000 pages of the second
phone dump (19 844 not same-filled), NDK r21e's clang 9, functions aligned to 64 bytes, the A55 at
1.80 GHz and the A76 at 2.21 GHz. Each codec alone in its process, in turns. `a` and `a2` are `main`
(`f7fa44d`) twice, `b` is `cand = 0`. Write means in µs, the range over the rounds in brackets:

| | `a` | `a2` | `b` |
| --- | --- | --- | --- |
| A55, level 1 | 28.15 (28.04 to 28.26) | 28.07 (27.96 to 28.26) | 28.69 (28.60 to 28.88) |
| A55, level 2 | 31.69 (31.58 to 31.88) | 31.62 (31.51 to 31.88) | 32.21 (32.08 to 32.41) |
| A55, level 3 | 49.61 (49.48 to 49.88) | 49.71 (49.62 to 49.90) | 49.97 (49.88 to 50.22) |
| A76, level 1 | 10.57 (10.53 to 10.63) | 10.49 (10.45 to 10.50) | 10.89 (10.85 to 10.93) |
| A76, level 2 | 11.72 (11.62 to 11.79) | 11.68 (11.62 to 11.77) | 12.07 (12.04 to 12.10) |
| A76, level 3 | 18.92 (18.85 to 18.96) | 19.00 (18.97 to 19.08) | 19.07 (19.00 to 19.11) |

Warm reads within 0.08 µs of `a` or `a2`, the decoder is the same code; cold reads as noisy as always
on the A55.

**Kernel VM**, `tools/zram-vm/run.sh` on `5b0764a53235`, `MODE=swap`, 3 boots per kernel, the four VM
samples of 20 000 pages, Ryzen 9 7950X, the VM's CPU at a fixed 4.5 GHz, boost off.
`VARIANTS="main=<f7fa44d> same=."` from `cand = 0`: `seqlz-N` is `cand = 0`, `main-N` is `main`,
`same-N` a second copy of `cand = 0`, the control. Swap-out, the mean over the boots, µs per page; the
last column is the mean of the four samples for `main`, the mean difference to `main` for the others:

clang 22.1.8 (`LLVM=1`):

| | p3 | p5 | zram0 | zram0-2026-09-24 | mean |
| --- | --- | --- | --- | --- | --- |
| `main-1` | 5.985 | 6.049 | 6.485 | 7.059 | 6.395 |
| `seqlz-1` | 6.163 | 6.191 | 6.687 | 7.233 | +2.7% |
| `main-2` | 6.557 | 6.548 | 7.024 | 7.879 | 7.002 |
| `seqlz-2` | 6.694 | 6.695 | 7.188 | 8.037 | +2.2% |
| `same-2` | 6.748 | 6.716 | 7.227 | 8.083 | +2.7% |
| `main-3` | 10.038 | 9.933 | 10.495 | 11.990 | 10.614 |
| `seqlz-3` | 10.100 | 9.954 | 10.527 | 12.070 | +0.5% |
| `same-3` | 10.104 | 9.973 | 10.541 | 12.134 | +0.7% |

gcc 16.2.1:

| | p3 | p5 | zram0 | zram0-2026-09-24 | mean |
| --- | --- | --- | --- | --- | --- |
| `main-1` | 6.603 | 7.212 | 7.769 | 8.424 | 7.502 |
| `seqlz-1` | 6.502 | 7.120 | 7.675 | 8.277 | -1.4% |
| `main-2` | 7.132 | 7.723 | 8.323 | 9.236 | 8.104 |
| `seqlz-2` | 7.049 | 7.633 | 8.208 | 9.068 | -1.4% |
| `same-2` | 7.008 | 7.601 | 8.174 | 9.065 | -1.7% |
| `main-3` | 10.487 | 11.029 | 11.674 | 13.338 | 11.632 |
| `seqlz-3` | 10.418 | 10.949 | 11.587 | 13.183 | -0.8% |
| `same-3` | 10.394 | 10.930 | 11.626 | 13.187 | -0.8% |

The control differs from `seqlz-N` by 0.0% to +0.8% with clang and -0.6% to +0.3% with gcc, so level 3
is within it with clang and just outside with gcc, levels 1 and 2 outside on both. Swap-ins, warm and flushed, `seqlz` against `main` -1.2%
to +1.5%, the control -1.0% to +1.3%. zram's `mm_stat` is the same for `seqlz-N` and `main-N`.

Not measured: why the kernel build keeps the load where userspace folds it.

```sh
tools/samecode/samecode.sh <linux tree> origin/main      # from the change: which functions differ
tools/zram-phone/build.sh a <main's src/> out/a; tools/zram-phone/build.sh a2 <main's src/> out/a2
tools/zram-phone/build.sh b src out/b
BUS=1 COOL=45 ROUNDS=4 CODECS="seqlz-a-1 ... seqlz-b-3" tools/zram-phone/run.sh \
    ~/seqlz-corpus/phone-dump/p2-sample20000.pages out/run out/a/seqlz_a.ko out/a2/seqlz_a2.ko out/b/seqlz_b.ko
VARIANTS="main=<main> same=." [LLVM=1] BOOTS=3 MODE=swap \
    ALGOS=seqlz-1,seqlz-2,seqlz-3,main-1,main-2,main-3,same-2,same-3 \
    tools/zram-vm/run.sh <linux tree> ~/seqlz-corpus/phone-dump/p3-sample20000 >p3.log
tools/zram-vm/variants.py p3.log
```

## The compressor uses no more of dst than SEQLZ_COMPRESS_BOUND: the same bytes in zram, kept; the internal names keep no prefix

Status: kept, 2026-10-24. Now: current.

*The bitstream is written from the end of dst down: with a dst of 64 KiB it landed 56 KiB past the page.
`seqlz_compress()` and `seqlz_encode()` now take at most `SEQLZ_COMPRESS_BOUND`, two pages, of dst. zram
passes exactly that. Does level 3, whose records can need more than two pages, give other bytes in more
room? On the ten samples, 8 KiB and 64 KiB give the same bytes on every page: the records always fit. The
same instructions. Also asked by the review of 23 October, and not done: a `SEQLZ_`/`seqlz_` prefix on the
41 macros of the kernel copy's own headers (`TOK_*`, `OWN_QUAD_*`, `CODE_LENGTHS`, `PREFETCH_STEP` ...).
None of them is defined in `include/`, `arch/*/include`, `lib/lz4` or `lib/zstd` of the kernel tree, and
`lib/lz4/lz4defs.h` has `ML_BITS`, `RUN_MASK`, `MINMATCH` and `KB` unprefixed in the same place.* Code:
`seqlz_compress()`, `seqlz_encode()` in `src/seqlz_compress.c`, `SEQLZ_COMPRESS_BOUND` in `src/seqlz.h`;
branch `kernel-cleanup-2`.

Instructions per pass over 2000 pages of `zram0-2026-09-24-sample2000`, gcc 16.2.1, x86-64, before /
after: `seqlz-1` 126 429 227 / 126 425 638, `seqlz-2` 153 506 720 / 153 503 404, `seqlz-3`
250 176 528 / 250 180 308.

## The kernel copy on arm, riscv64 and powerpc with gcc and clang: no warning, frames below 1024 bytes, `-Os` no deeper on 32-bit arm

Status: measurement, 2026-10-25. Now: Since 25 Oct `-O3` only with `CONFIG_CC_OPTIMIZE_FOR_PERFORMANCE`, the default and Fedora's; 50 of 287 in-tree defconfigs, small and embedded ones, build for size and keep `-Os`.

*Does the kernel copy of `main` (`52df93e`) build without a warning on architectures that CI does not
build, and how deep are its frames at `-Os`, which the entry of 24 Oct used against `-O3` only for
`CONFIG_CC_OPTIMIZE_FOR_PERFORMANCE`? 15 builds, arm, riscv64, 64-bit little endian and 32-bit big
endian powerpc, with gcc 16.2.0 and clang 22.1.8: no warning with W=1, no libgcc 64-bit division,
every frame below 1024 bytes, the deepest 896 (`seqlz_code_own()`, riscv64, gcc, `FRAME_WARN` 2048).
On 32-bit arm `-Os` is no deeper than `-O3`: gcc 472 against 536 bytes, with KASAN and UBSan 768
against 864; clang 648 against 600, 672 against 584. The 976 bytes of 24 Oct were gcc on x86-64,
where `FRAME_WARN` is 2048, so the stack is no reason to keep `-O3` in a kernel built for size; it
stays for every build for speed, as in lib/lz4, and the Makefile no longer gives the stack as a
reason.* Code: `MAKEFILE` in `tools/kernel-port/port.py`; branch `os-frames`.

**Setup.** Kernel `5b0764a53235` with `x86-prefetcht0.patch` and `port.py` of `52df93e`, `ARCH=<arch>`
and `LLVM=1` or `CROSS_COMPILE` of the kernel.org gcc 16.2.0 toolchains (`nolibc`, checked against
their `sha256sums.asc`), the defconfig plus `ZRAM`, `ZRAM_BACKEND_SEQLZ`, `KUNIT`, `SEQLZ_KUNIT_TEST=m`;
riscv's defconfig also needs `RUNTIME_TESTING_MENU`, without it no KUnit test of `lib/` is built.
`-Os` is `CONFIG_CC_OPTIMIZE_FOR_SIZE` with the Makefile's `-O3` line removed; KASAN is
`KASAN_GENERIC`, `KASAN_INLINE`, UBSan `UBSAN_BOUNDS`, `UBSAN_SHIFT`, as `tools/kernel-port/stress.sh`
sets them. `make W=1 KCFLAGS=-fstack-usage lib/seqlz/ drivers/block/zram/`, frames from the `.su`
files as `check.sh` reads them. Built, not run: KUnit on these architectures is not run.

The three deepest frames in bytes:

| build | defconfig | `FRAME_WARN` | gcc 16.2.0 | clang 22.1.8 |
| --- | --- | --- | --- | --- |
| arm `-O3` | `multi_v7_defconfig` | 1280 | `seqlz_code_literals()` 536, `seqlz_code_own()` 520, `seqlz_decode_literals()` 424 | `seqlz_code_own()` 600, `seqlz_code_literals()` 392, `seqlz_decode_literals()` 296 |
| arm `-Os` | same | 1280 | `seqlz_code_own()` 472, `seqlz_code_literals()` 448, `seqlz_decode_literals()` 256 | `seqlz_code_own()` 648, `seqlz_code_literals()` 440, `seqlz_delta_literals()` 232 |
| arm `-O3`, KASAN, UBSan | same | 1280 | `seqlz_code_literals()` 864, `seqlz_decode_literals()` 832, `seqlz_code_own()` 808 | `seqlz_code_own()` 584, `seqlz_code_literals()` 536, `own_code()` 328 |
| arm `-Os`, KASAN, UBSan | same | 1280 | `seqlz_code_own()` 768, `seqlz_code_literals()` 752, `seqlz_decode_literals()` 512 | `seqlz_code_own()` 672, `seqlz_code_literals()` 480, `seqlz_decode_literals()` 248 |
| riscv64 `-O3` | `defconfig` | 2048 | `seqlz_code_own()` 896, `seqlz_code_literals()` 768, `seqlz_decode_literals()` 432 | `seqlz_code_own()` 720, `seqlz_code_literals()` 496, `seqlz_decode_literals()` 464 |
| powerpc64le `-O3`, 64 KiB pages, no zram backend | `ppc64le_defconfig` | 2048 | `seqlz_code_literals()` 704, `seqlz_decode_literals()` 640, `seqlz_code_own()` 640 | `seqlz_code_own()` 768, `seqlz_code_literals()` 576, `seqlz_decode_literals()` 496 |
| powerpc 32-bit big endian `-O3` | `pmac32_defconfig` | 1280 | `seqlz_code_own()` 496, `seqlz_code_literals()` 496, `seqlz_decode_literals()` 432 | `seqlz_code_own()` 576, `seqlz_code_literals()` 384, `seqlz_decompress()` 352 |

Not measured: speed on these architectures; x86-64 at `-Os` with KASAN.

## The kernel copy against coding-style.rst: shorter functions, the same instructions, kept; decode_block() split, 1.2% slower swap-ins, not kept

Status: kept in part, 2026-10-24. Now: the reason against `-O3` only with `CONFIG_CC_OPTIMIZE_FOR_PERFORMANCE` does not hold on 32-bit: on arm `-Os` gives frames as deep as `-O3` or less, 976 bytes was gcc on x86-64, where `FRAME_WARN` is 2048; `seqlz_code_own()` at `-O3` is 600, not 680; since 25 Oct `-O3` only with `CONFIG_CC_OPTIMIZE_FOR_PERFORMANCE` ([cross builds](#the-kernel-copy-on-arm-riscv64-and-powerpc-with-gcc-and-clang-no-warning-frames-below-1024-bytes--os-no-deeper-on-32-bit-arm)).

*A review of the kernel copy against `Documentation/process/coding-style.rst` named what a maintainer
would ask about: functions of 94 to 186 lines with up to 24 locals (§6), declarations with initialisers
wrapped over several lines (§8), `-O3` also in a kernel built for size, tabs inside the line of
`log2_frac[]`, and a KUnit help text without the KUnit paragraph of `kunit/style.rst`. Split out:
`pick_delta()` from `seqlz_delta_literals()`, `own_describe()` from `own_code()`, `own_fill()` from
`read_own_table()`, `read_lit_header()` from `seqlz_decode_literals()`; one declaration per line where
they wrapped. The same instructions within 0.12%, the VM within its control at level 2: kept.
`decode_block()` split into `start_block()`, `read_escape()` and `bits_end()`, all
`__always_inline`, gave other machine code for every one of them, even for `bits_end()` alone, which
only states the old condition the other way round: 1.6% more instructions at level 1, 1.2% at level 2,
and swap-ins 1.1% to 1.9% slower in the VM at every level, outside the control: not kept, it stays at
186 lines like lib/lz4's `LZ4_decompress_generic()`. `-O3` only with
`CONFIG_CC_OPTIMIZE_FOR_PERFORMANCE`, so that a kernel built for size keeps `-Os`: there
`seqlz_code_own()` takes 976 bytes of stack instead of 680, close to 32-bit `FRAME_WARN`'s 1024, not
kept, `-O3` stays for every build as in lib/lz4, and the Makefile says why. `log2_frac[]` in hex,
which clang-format aligns without tabs.* Code: `src/seqlz_compress_literals.c`,
`src/seqlz_decompress_literals.c`, `MAKEFILE` and the KUnit Kconfig in `tools/kernel-port/port.py`;
branch `kernel-review`; the split of `decode_block()` was not committed.

Unlike the header change of 23 October (+2.8%), `read_lit_header()` keeps the `n_lit` check in
`seqlz_decode_literals()` and parses `src_len > 2` with an `if` instead of the ternaries: the same
instructions.

**Instructions**, userspace harness, `perf stat -e instructions:u` of `--decode-loop 6` minus
`--decode-loop 1`, divided by 5, gcc 16.2.1, `-O3`, x86-64, Ryzen 9 7950X, `taskset -c 2`, 2000 pages of
`zram0-2026-09-24-sample2000`, `main` (`a79b51e`) / branch:

| what | `main` | branch | difference |
| --- | --- | --- | --- |
| `seqlz-2` decode | 58 455 843 | 58 444 410 | -0.02% |
| `seqlz-3` decode | 64 440 478 | 64 365 876 | -0.12% |
| `seqlz-2` compress | 153 504 768 | 153 512 610 | +0.01% |
| `seqlz-3` compress | 246 194 091 | 246 185 646 | -0.00% |
| `seqlz-1` decode, `decode_block()` split | 43 812 880 | 44 522 281 | +1.6%, not kept |
| `seqlz-2` decode, `decode_block()` split | 58 454 320 | 59 156 805 | +1.2%, not kept |

**Stack** at `-Os`: x86-64 defconfig with `CONFIG_CC_OPTIMIZE_FOR_SIZE`, gcc 16.2.1, W=1 without a
warning, `scripts/checkstack.pl`: `seqlz_code_own()` 976, `seqlz_code_literals()` 944,
`seqlz_decode_literals()` 576 bytes; with `-O3` 600, 680 and 640 (`check.sh`).

**Kernel VM**, `MODE=swap`, 3 boots, gcc 16.2.1, kernel `5b0764a53235`, `VARIANTS="main=<main> same=."`,
p3 / p5 / zram0 / zram0-2026-09-24, µs per page, `main` minus branch, the control `same` minus branch in
brackets. With the `decode_block()` split, warm swap-in: `seqlz-1` -0.044 / -0.044 / -0.069 / -0.077
(control not run at level 1), `seqlz-2` -0.044 / -0.053 / -0.049 / -0.041 (+0.012 / +0.010 / +0.028 /
-0.037), `seqlz-3` -0.026 / -0.047 / -0.046 / -0.044 (+0.000 / -0.002 / +0.005 / -0.015); writes within
0.07. Without it, as kept, warm swap-in: `seqlz-2` -0.008 / -0.010 / -0.021 / -0.031 (-0.018 / -0.001 /
+0.002 / -0.024), `seqlz-3` -0.031 / -0.037 / -0.017 / -0.047 (-0.014 / -0.006 / -0.002 / -0.021);
flushed swap-ins and writes within the control. Level 3's warm reads are 0.02 to 0.03 µs past the
control on two dumps with the same instructions: code placement, as far as the VM can tell.
The compressed bytes are the same (`mm_stat`, `test/seqlz_endian.c`).

Not measured: the Mi 9T.

## The kernel copy reviewed again: code_literals() once per level, 2.0% fewer instructions at level 2, kept; two simplifications that cost 1% and 7%, not kept

Status: kept, 2026-10-23. Now: `code_literals()` split into `code_sampled()` and `seqlz_code_own()` on 4 Nov, each still compiled for its caller ([one block per level](#the-levels-in-one-block-per-file-level-2s-coder-apart-from-level-3s-68-guards-to-43-the-same-speed-in-the-vm-the-a55s-cold-reads-14-µs-slower-from-where-the-code-lies-kept)); the header of `seqlz_decode_literals()` is parsed in `read_lit_header()` since 24 Oct, with an `if` and the `n_lit` check kept, the same instructions ([coding-style.rst](#the-kernel-copy-against-coding-stylerst-shorter-functions-the-same-instructions-kept-decode_block-split-12-slower-swap-ins-not-kept)).

*Four reviewers read the kernel copy of `main` (`8a8ba61`) as a maintainer would. No memory-safety
hole. Three findings cost or saved instructions, measured here. `code_literals()` was one out-of-line
function in the kernel copy with gcc and clang, x86-64 and arm64, although its comment said each entry
point gets its own copy: inlined into each, level 2 compresses with 2.0% fewer instructions, kept. Two
simplifications cost instructions on hot loops and went back: the `n_lit` check out of
`seqlz_decode_literals()` with its header parsed after a length check, 7% more to decode `seqlz-2`
pages, and the `dst_cap` check once in `seqlz_compress()` instead of in `compress_block()` and
`compress_own()`, 1% more to compress at levels 1 and 2. The rest of the review changed no machine
code on a hot path: comments, `static_assert`s, a bound on `read_own_table()`, KUnit tests.*
Code: `code_literals()`, `seqlz_code_own()` in `src/seqlz_compress_literals.c`,
`seqlz_decode_literals()`, `read_own_table()` in `src/seqlz_decompress_literals.c`,
`compress_block()`, `compress_own()` in `src/seqlz_compress.c`; branch `kernel-cleanup`.

**Setup.** Userspace harness, `seqlz-bench-interleaved --decode-loop <n> [--compress]`, gcc 16.2.1,
`-O3`, x86-64, Ryzen 9 7950X, pinned with `taskset`, 2000 pages of
`zram0-2026-09-24-sample2000`. Instructions are `perf stat -e instructions:u` of `--decode-loop 6`
minus `--decode-loop 1`, divided by 5: one pass over the 2000 pages, without the harness's setup.
They repeat within a few thousand. The machine ran three `ffmpeg` jobs and its clock was not fixed,
so cycles are the mean of 4 alternating pairs and only a second look.

| change | what | `main` | change | difference |
| --- | --- | --- | --- | --- |
| `code_literals()` `__always_inline`, called once per entry point | `seqlz-2` compress | 156 617 174 | 153 506 720 | -2.0%, kept |
| same | `seqlz-2` compress, cycles | 48.75M | 48.06M | -1.4%, each pair the same way |
| same | `seqlz-3` compress | 250 393 954 | 250 176 528 | -0.1% |
| `n_lit` check only in `decode_block()`, header after a length check | `seqlz-2` decode | 58 460 315 | 62 555 380 | +7.0%, not kept |
| only the header after a length check, `n_lit` checked in both | `seqlz-2` decode | 58 460 315 | 60 122 914 | +2.8%, not kept |
| `b > 256` checked in `read_own_table()`'s run branch | `seqlz-2` decode | 58 460 315 | 58 459 059 | the same, kept |
| `dst_cap` checked once in `seqlz_compress()` | `seqlz-1` compress | 126 425 968 | 127 696 299 | +1.0%, not kept |
| same | `seqlz-3` compress | 250 393 954 | 250 388 234 | the same |

`seqlz_decode_literals()` keeps 8 streams in registers on x86-64's 16, and every change to its
setup moved instructions into its loop; with its own `n_lit` check the compiler knows the bound of
its loops. Its header stays parsed as before, behind the ternaries for `src_len` 2.

The kernel module gets a second copy of `code_literals()`, about 10 KiB of text (x86-64, gcc); the
Mi 9T's module grows from 89 132 to 97 196 bytes of text.

**Mi 9T**, zram in its own kernel, `BUS=1 tools/zram-phone/run.sh`, 19 775 pages of p3, 3 rounds, each
codec alone in its own process, A55 at 1.8 GHz and A76 at 2.2 GHz, NDK r21e's clang 9. `a` and `a2`
are `main` built twice, which shows where the code lands; `b` is the branch with all its changes
(before its KUnit tests, which do not touch `src/`). µs per page, mean of the rounds, `a` / `a2` /
`b`:

| codec | A55 write | A55 warm read | A55 cold read | A76 write | A76 warm read | A76 cold read |
| --- | --- | --- | --- | --- | --- | --- |
| `seqlz-1` | 28.16 / 28.12 / 28.14 | 11.44 / 11.45 / 11.46 | 28.71 / 28.24 / 28.56 | 10.46 / 10.47 / 10.41 | 3.92 / 3.92 / 4.00 | 7.30 / 7.04 / 7.30 |
| `seqlz-2` | 32.19 / 32.09 / 31.84 | 13.09 / 13.07 / 13.06 | 32.33 / 32.18 / 32.59 | 11.83 / 11.73 / 11.80 | 4.56 / 4.57 / 4.55 | 8.40 / 7.94 / 8.13 |
| `seqlz-3` | 51.69 / 51.57 / 51.56 | 15.77 / 15.69 / 15.72 | 37.98 / 37.79 / 37.17 | 19.28 / 19.33 / 19.26 | 5.75 / 5.67 / 5.76 | 9.83 / 9.55 / 9.84 |

`seqlz-2` writes 0.25 to 0.35 µs faster on the A55, about 1%, with ranges that do not overlap
(31.78 to 31.94 against 32.02 to 32.23), where `a` and `a2` differ by 0.10. Everything else is within
`a` against `a2` or within what code placement moves on the A76 (0.16 to 0.22 µs); `seqlz-1`'s warm
reads on the A76, 0.08 µs slower, overlap `main`'s range.

Not measured: the kernel VM; time on x86-64 with a fixed clock. The compressed bytes are the same,
`test/seqlz_endian.c` hash cedc1bd962af0e39.

```sh
perf stat -x, -e instructions:u -- taskset -c 3 build/seqlz-bench-interleaved --codecs seqlz-2 \
    --corpus ~/seqlz-corpus/zram0-2026-09-24-sample2000 --decode-loop 6 --compress
```

## The kernel copy's long functions split into inline helpers: the same time in the VM and on the phone, kept

Status: kept, 2026-10-09. Now: Named streams became arrays ("Five simplifications"); __aligned(64) on decode_literals() dropped ("The kernel copy's choices"); files split ("seqlz.c split in three").

*#127 lists what a reviewer of the kernel copy would stumble over. Most of it was done before: no
reasons of the Mi 9T's 4.14, Fedora or our VM in the kernel copy (`port.py` rewrites them), the
builtins explained, the tables in `.c` files, `Context:` in the kernel-doc, `-EINVAL` for a level the
backend does not have. Now also: no object defined in a header, one helper for a repeated pattern
instead of two ways to build it, and the three long functions shorter, with `__always_inline`
helpers. The same bytes; in the kernel VM and on the Mi 9T the same time within the noise.* Code:
`src/seqlz.c`.

**What changed.**

* `copy_literals()`, `copy_match()` and the table of steps for offsets below 8 moved from `page_lz.h`
  into `seqlz.c`, next to the decoder, their only user. `page_lz.h` is the matcher only, and has no
  `static const` data any more. Alone, this gave the same machine code with gcc, clang and the
  phone's clang 9.
* `repeat_pattern()`: the off bytes before d repeated to 8 bytes, with a multiply. `copy_match()` built
  them with shifts and the fast path with the multiply; both take the helper now.
* `decode_page()`, 266 lines, is 173: the fast path's match copy is `copy_match_fast()`, its next
  token and refill `next_token_fast()`. `code_literals()`, 182 lines, is 62: the cost of each table is
  `lit_cost()`, the stream writer `lit_streams()`, the stream sizes `lit_sizes()`.
  `decode_literals()`, 181 lines, is 151: the stream sizes are `lit_stream_sizes()`, the check that
  each stream ends in its last byte `lit_stream_ends()`. Its 8 streams stay written out, 8 accumulators by
  name: as arrays in a helper, whether the compilers keep them in registers would decide the time of
  the hottest loop.
* `decode_literals()` keeps `__aligned(64)`, and its comment says why: a change in front of it does not
  move its loops.

**The machine code.** gcc and clang for x86-64 with the kernel's flags and NDK r21e's clang 9 for
arm64, disassembled, addresses taken out, compared function by function with `main`: 26 of 37 the
same, the others other registers and stack slots, `seqlz_decode()` 19 instructions fewer with gcc, 66
fewer with clang. Restructuring once cost 0.2 to 0.8 µs that way, see
[The bitstream copied once](literals.md#the-bitstream-copied-once-behind-the-literals-raw-or-coded-writes-up-to-03-µs-slower-in-the-vm-and-08-µs-on-the-a55-not-kept),
so it was measured.

**Kernel VM**, `tools/zram-vm/run.sh` at `986c24e0fe44`, gcc 16.2.1, `MODE=swap`, the backend's
prefetch, 20 000 pages per dump, CPU 2 at a fixed 4.5 GHz, boost off. Per dump `main`, this, this,
`main`, each a kernel with 3 boots, so 6 boots per side. Means in µs, `main` / this:

| dump | `seqlz-fast-lit` swap-out | `seqlz-fast` swap-out | `seqlz-fast-lit` swap-in | `seqlz-fast` swap-in |
| --- | --- | --- | --- | --- |
| first desktop dump | 7.471 / 7.444 | 6.913 / 6.912 | 3.780 / 3.776 | 3.598 / 3.606 |
| dump of 24th September | 8.304 / 8.267 | 7.502 / 7.517 | 4.034 / 4.041 | 3.738 / 3.740 |
| phone, second dump | 6.609 / 6.657 | 6.181 / 6.203 | 3.531 / 3.538 | 3.386 / 3.399 |

Within 0.05 µs everywhere, and the ranges over the boots overlap; `lz4` moves by 0.01 µs at most.
`mm_stat` has the same bytes for every codec.

**The Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, the second phone dump, 19 752 pages, functions
aligned to 64 bytes: two copies of `main`, `ma` and `mb`, and this change, `nc`, 3 rounds, means in µs:

| | `ma` | `mb` | `nc` |
| --- | ---: | ---: | ---: |
| A55, `seqlz-fast` write / warm read | 29.24 / 11.38 | 29.24 / 11.33 | 29.25 / 11.22 |
| A55, `seqlz-fast-lit` write / warm read | 32.27 / 12.35 | 32.26 / 12.35 | 32.23 / 12.27 |
| A76, `seqlz-fast` write / warm read | 11.32 / 4.01 | 11.34 / 3.97 | 11.31 / 4.01 |
| A76, `seqlz-fast-lit` write / warm read | 12.23 / 4.43 | 12.31 / 4.36 | 12.24 / 4.43 |

The writes are within 0.04 µs of the copies of `main`, which differ by up to 0.08 µs among
themselves. The warm reads on the A55 are 0.08 to 0.16 µs faster, where the copies differ by up to
0.05 µs: maybe a small gain, too close to the noise to claim. The cold reads spread by up to 3 µs
between the rounds of one module there.

Tests: the same output as `main` from the same-bytes program, also with `-m32` and the in-order path;
all tests also with 16 KiB pages and under ASan and UBSan; a wrong `repeat[3]` fails 9 test cases, a
wrong pattern in `copy_match()` 14. `tools/kernel-port/check.sh` on x86-64 and arm without warnings,
KUnit 10 of 10.

## seqlz.c split in three, as lib/lz4 is: the kernel copy the same speed, measured on the kernel copy itself

Status: kept, 2026-10-10. Now: current.

*#157 asked for one file of 1754 lines to be split as `lib/lz4` is. `src/seqlz.c` is now
`seqlz_compress.c` (with the matcher of `page_lz.h`), `seqlz_decompress.c`, `seqlz_codes.c` (the codes
built from the lengths) and `seqlz_internal.h`. In the kernel copy the functions only one file calls
are `static`, the code that builds the tables runs once and is `__init`, the matcher calls
`encode_emit()` itself, and neither `code_literals()`'s `raw` nor the check of `all_symbols` per page
are left. With `seqlz_decode()` static and the tables a global, gcc builds `decode_literals()` with
the tables' address as a constant. The kernel copy is as fast as before, within 0.03 µs, with clang
0.02 to 0.03 µs faster.* Code: `src/`, `tools/kernel-port/port.py`; `tools/zram-vm/run.sh` with
`PORT=1`.

Until now the VM measured `src/` with its own backend, which builds the tables per device; the kernel
copy has them in one global. `PORT=1` builds the kernel copy as `port.py` writes it, with its backend
`seqlz` and the level as zram's parameter. So this is the first measurement of the code the kernel
would get.

**Kernel VM**, `tools/zram-vm/run.sh` with `PORT=1` at `986c24e0fe44`, `MODE=swap`, the first desktop
dump, 20 000 pages, CPU 2 at a fixed 4.5 GHz, boost off. The kernel copy before the split (`bad6224`)
and after it, in the order before, after, after, before, 3 boots each. Means over the 6 boots of each
side in µs, swap-out / warm swap-in / flushed swap-in:

| | gcc 16.2.1, before | gcc, after | clang 22.1.8, before | clang, after |
| --- | --- | --- | --- | --- |
| `lz4` | 6.45 / 3.19 / 3.27 | 6.46 / 3.18 / 3.27 | 6.48 / 3.13 / 3.19 | 6.49 / 3.13 / 3.19 |
| `seqlz`, level 2 | 7.43 / 3.75 / 3.91 | 7.44 / 3.75 / 3.93 | 7.60 / 3.81 / 3.94 | 7.57 / 3.78 / 3.92 |
| `seqlz`, level 1 | 6.93 / 3.59 / 3.76 | 6.90 / 3.58 / 3.76 | 7.10 / 3.63 / 3.79 | 7.07 / 3.62 / 3.78 |

gcc's level 2 flushed swap-in is 0.02 µs slower, from one boot of the second run after the split
(4.02 µs, the others 3.87 to 3.95). Everything else is within 0.03 µs, and clang is faster in every
column. The leftovers of #157 that cost clang's swap-out 0.11 to 0.12 µs in `src/`
([The kernel copy's choices](#the-kernel-copys-choices-measured-in-one-boot-and-on-the-phone--o3-kept-one-decode-loop-prefetch-no-__aligned64-no-load16))
are in this too, and do not show in the kernel copy.

Before the measurement the machine code, function by function: the same except where `static`
changes the calls, `seqlz_decode()` and `seqlz_compress_page()` inlined into the interface's
functions, `decode_literals()` with the constant tables, and the code that builds the tables.

## The kernel copy's choices measured in one boot and on the phone: -O3 kept, one decode loop, prefetch(), no __aligned(64), no load16()

Status: kept, 2026-10-10. Now: Leftovers of #157 done in "seqlz.c split in three". Verdict current.

*The review of the kernel copy (#151, #152, #157) asked for the kernel's `prefetch()` instead of inline
assembly, one decode loop instead of a list of in-order cores in `lib/`, and a reason for `-O3`,
`__aligned(64)` and `load16()`. Each changed the machine code of a hot function, so each was measured,
in the kernel VM and on the Mi 9T. `-O3` writes 0.1 to 0.19 µs faster on x86-64 and 0.93 µs on the
A55: kept. The others are within the noise or close to it, and are taken for the simpler code: one
decode loop costs the A55 up to 0.3 µs per warm read, `prefetch()` up to 0.2.* Code: the variants
in `tools/zram-vm/run.sh` (`VARIANTS`) and `tools/zram-phone/build.sh` (`OPT`, `ALIGN`).

**Kernel VM**, `tools/zram-vm/run.sh` at `986c24e0fe44` with `x86-prefetcht0.patch`, `MODE=swap`, the
backend's prefetch, CPU 2 at a fixed 4.5 GHz, boost off, 3 boots per kernel, 20 000 pages per dump.
All variants are backends of their own in one kernel, so they take turns in every boot. `main` is
`9ae946f`. The mean over the boots, in µs, swap-out / warm swap-in / flushed swap-in, and the
difference of each variant to `main`:

| | gcc 16.2.1, first desktop dump | gcc, second phone dump | clang 22.1.8, first desktop dump | clang, second phone dump |
| --- | --- | --- | --- | --- |
| `lz4` | 6.47 / 3.18 / 3.27 | 5.89 / 3.06 / 3.14 | 6.46 / 3.12 / 3.18 | 5.88 / 3.01 / 3.08 |
| `main` | 7.42 / 3.71 / 3.77 | 6.58 / 3.46 / 3.53 | 7.46 / 3.74 / 3.79 | 6.67 / 3.51 / 3.54 |
| `-O2` | +0.13 / +0.03 / +0.02 | +0.19 / +0.02 / +0.03 | +0.12 / +0.01 / 0.00 | +0.10 / 0.00 / 0.00 |
| without `__aligned(64)` | +0.02 / 0.00 / 0.00 | +0.04 / -0.01 / -0.01 | +0.09 / -0.01 / -0.02 | +0.07 / -0.02 / -0.02 |
| `get_unaligned_le16()` | -0.03 / -0.02 / -0.01 | +0.01 / -0.03 / -0.01 | +0.04 / -0.02 / -0.02 | +0.04 / -0.01 / -0.01 |
| `prefetch()` | 0.00 / -0.02 / -0.01 | +0.04 / -0.01 / -0.01 | +0.01 / 0.00 / -0.02 | 0.00 / -0.01 / 0.00 |
| the leftovers of #157 | -0.03 / -0.01 / 0.00 | -0.01 / -0.01 / -0.01 | +0.12 / -0.01 / -0.02 | +0.11 / -0.02 / 0.00 |

The boots of one kernel are within 0.10 µs of each other for swap-out and 0.07 for swap-in, mostly
within 0.03. clang's swap-out moves by 0.04 to 0.12 µs with every change that does not touch the
compressor at all (`__aligned(64)` is on a decoder function), which says how much where the code lands
is worth there. With clang, `prefetch()` gives the same machine code as the inline assembly, with the
patch. The leftovers are `code_literals()` without its `raw`, `decode_literals()` without its bare blocks
and the width's `__builtin_clz()` on a line of its own; `seqlz_encode()` with a buffer of a page on the
stack did not build in the kernel, `-Werror=frame-larger-than=`, so it got a static one for the run.
During gcc's run on the desktop dump, the module of the second phone run was built, a few seconds; that
run's boots give `main`'s swap-out as 7.38, 7.48 and 7.40 µs, no wider than the other runs.

**The Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, the second phone dump, NDK r21e's clang
9, every function aligned to 64 bytes but in the variants `an` and `nan`, the A55 at 1.80 GHz and the A76
at 2.21 GHz. Each codec alone in its process, in turns; 3 rounds in the first run, 4 in the second.
Means in µs, write / warm read / cold read:

| module | A55, run 1 | A55, run 2 | A76, run 1 | A76, run 2 |
| --- | --- | --- | --- | --- |
| `a`, `main` | 31.49 / 11.89 / 30.75 | 31.36 / 12.09 / 32.18 | 11.95 / 4.26 / 8.07 | 11.94 / 4.30 / 7.60 |
| `a2`, the same source again | | 31.42 / 11.96 / 29.95 | | 11.89 / 4.29 / 7.36 |
| one loop, out of order, token prefetch for all | 31.53 / 12.39 / 32.23 | 31.42 / 12.33 / 31.20 | 11.98 / 4.30 / 7.44 | 11.92 / 4.33 / 7.65 |
| one loop, in order, token prefetch for all | 31.53 / 12.23 / 32.92 | 31.44 / 12.25 / 30.40 | 11.95 / 4.40 / 7.82 | 11.89 / 4.43 / 7.80 |
| `prefetch()` | 31.59 / 12.11 / 30.60 | 31.41 / 12.23 / 32.05 | 11.94 / 4.29 / 7.39 | 11.92 / 4.27 / 7.48 |
| `an`, `main`, functions not aligned | 31.54 / 12.02 / 31.39 | 31.48 / 11.97 / 31.08 | 11.90 / 4.28 / 7.30 | 11.88 / 4.34 / 7.36 |
| `nan`, without `__aligned(64)`, not aligned | 31.55 / 11.85 / 30.32 | 31.37 / 12.02 / 31.18 | 11.97 / 4.24 / 7.42 | 11.89 / 4.33 / 7.53 |
| `get_unaligned_le16()` | 31.63 / 11.91 / 30.13 | | 12.00 / 4.29 / 7.39 | |
| `-O2` | 32.42 / 12.07 / 31.68 | | 12.16 / 4.28 / 7.65 | |

Two copies of the same source, `a` and `a2`, differ by 0.13 µs in the A55's warm reads and by 2.2 µs in
its cold ones, which are no use here. The in-order loop for every core runs the same code on the A55 as
`main`, only placed elsewhere, and reads 0.2 to 0.3 µs slower there; the out-of-order loop 0.3 to 0.5.
So the out-of-order loop costs the A55 at most about 0.3 µs per warm read, 3%, and nothing that shows on
the A76. The token prefetch on the A76, 1.3 to 2.6 µs of cold reads slower in
[The sequences' bitstream most significant bit first](format.md#the-sequences-bitstream-most-significant-bit-first-the-token-tables-codes-in-one-range-on-every-cpu-kept),
did not show: with it 7.44 and 7.65 µs, without it 8.07 and 7.60. The in-order loop is 0.1 µs slower
on the A76's warm reads, as [The refill without its branch](decoder.md#the-refill-without-its-branch-every-second-fast-sequence-63-ns-less-per-swap-in-on-x86-64-and-the-a76-kept)
says. `prefetch()` is arm64's inline assembly with a `"p"` operand, so clang computes each line's
address with an add instead of an offset in the `prfm`: 0.1 to 0.3 µs on the A55's warm reads, nothing
on the A76.

Taken: one out-of-order decode loop with the token prefetch on every core (#152), `prefetch()` with the
x86 patch in the series (#151), no `__aligned(64)` and the kernel's `get_unaligned_le16()` (#157), all
for less code and nothing on the list of a `lib/` reviewer. `-O3` stays, with these numbers as its
reason. The leftovers wait for the split of `seqlz.c`, which moves their code anyway.

## Numbers that were only in the codec's comments, until 10th October 2026

Status: measurement, 2026-10-10. Now: Numbers hold only for the commits named; none re-measured (line 6141).

The comments in `src/` said why a choice was made with the number of the measurement behind it, e.g.
"With 9 bits a cold read took 80 ns longer". In the kernel copy a reviewer reads that as changelog
material, and nobody can check it (#156). So the comments keep one line of why, and the numbers stay
here. Most of them have an entry of their own already; these were only in a comment, with the commit
that wrote them:

| Choice | The number in the comment | Commit |
| --- | --- | --- |
| `copy_match()` copies 8 bytes at a time up to the last 7 bytes of the page | byte by byte up to the end made the slowest pages 10 times slower than `lz4` | `cf5dedb` |
| `lit_streams()` writes 4 streams side by side | one stream after the other: 3.5 cycles per literal | `34080eb` |
| `code_literals()` codes only where that saves more than 1/16 plus 51 bytes | coding wherever it saves anything saved less than 0.1% more memory | `34080eb` |
| widths of 3 and 4 bits for the stream sizes are left out | only 0.1% to 3% of the pages would use them | `21b71c9` |
| sizes of 2 bytes each instead of `w` bits | pages 5.2 and 5.5 bytes larger on two dumps | `0cc300e` |
| `copy_match()` copies 16 bytes without a loop, not 32 | 79% of the matches are at most 16 bytes, 32 bytes cover 91% | `21b71c9` |
| `__builtin_ctzll()` instead of `__ffs64()` | with `__ffs64()`, gcc compiled the literal coder and decoder in another shape | `61299db` |
| `token_entry()` holds what the decoder needs | taking the token apart took 18 instructions per sequence | `5c769f5` |

None of them was measured again; they hold for the code of the commit named.

## A BMI2 build of the codec on x86-64: 2 to 5% fewer instructions, at most 2% fewer cycles, not built

Status: not built, 2026-12-29. Now: current.

*`zstd` in the kernel has a second copy of its hot functions for CPUs with BMI2. Would seqlz gain from one? Hardly: 2.4% to 2.9% fewer instructions to compress and 3.6% to 5.0% to decode, but 0 to 2.3% fewer cycles to compress and nothing clear for the decoder. That is not worth a copy of
the code that is picked at run time.* Code: not in the tree.

The codec at `d4a396c`, gcc 16.2.1 `-O3 -mgeneral-regs-only`, with and without `-mbmi -mbmi2`, 6000 pages each of p3 and `zram0`, Ryzen 9 7950X, best of 5, 3 turns, the same bytes out. Boost was on and other programs ran, so the cycles are good to about 1%.

Of the optimizations in `zstd` that the kernel's build switches on, this was the one that seqlz does not have. Its assembly (`ZSTD_ENABLE_ASM_X86_64_BMI2`) and its vector code (`ZSTD_ARCH_*`) are off in the kernel. Not measured: clang, Intel, the kernel VM.
