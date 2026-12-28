# Explored designs: recompression

The entries of one area of the [catalog](../explored-designs.md#catalog). How to read and add them:
[explored-designs.md](../explored-designs.md).

## Recompression, measured, not pursued

Status: not pursued, 2026-09-25. Now: current; level 3 (15 Oct) stores about zstd 3's memory on every write: "Level 3, a lazy matcher and a literal table of the page's own"; recompression with level 3, 16 Oct: 7.8 to 10.1 µs per page, on the hull where it weighs less than 0.3 ([recompression with level 3](#recompression-with-level-3-78-to-101-µs-per-page-level-3s-memory-at-level-1s-write-time-on-the-hull-where-idle-time-weighs-less-than-03)).

*`seqlz-opt` is removed. The project focuses on `seqlz-fast-lit` (#42).* With zram's recompression the
pages are written with `seqlz-fast-lit`, and idle pages are compressed again with a second algorithm
later. By the score of `plan.md` §1.1 recompression with `seqlz-opt` takes 237 us per page for 59 and
106 bytes: 0.3 and 0.4 bytes per us, where the step from `seqlz-fast-lit` to `zstd` 3 for every write
is 3 and 17. At 237 us it would have to save 700 to 4000 bytes per page to compete, more than the
page. A better ratio does not fix that, only a much cheaper recompression.

Kernel VM, 20 000 pages per dump, one boot per dump, written with `seqlz-fast-lit`, all pages
recompressed as idle, compacted, then read, means over the pages, first dump / second dump:

| | bytes per page | recompression | cold read |
| --- | --- | --- | --- |
| `seqlz-fast-lit` | 1035.3 / 1331.8 | | 2.90 / 3.13 us |
| recompressed with `seqlz-opt` | 975.9 / 1225.7 | 237 / 237 us | 2.89 / 3.12 us |
| recompressed with `seqlz-hc-lit` | 1001.1 / 1254.2 | 20 / 23 us | 2.86 / 3.09 us |
| recompressed with `zstd` 3 | 983.9 / 1184.2 | 14 / 16 us | 3.94 / 4.68 us |
| `zstd` 3 for every write | 1012.3 / 1197.5 | | 5.18 / 5.36 us |

`zstd` recompresses 16 times as fast as `seqlz-opt`, and gets less memory than `zstd` for every write:
zram keeps the recompressed page only if it is smaller, so each page gets the smaller of the two. With
the time of recompression at full weight it is the next step after `seqlz-fast-lit` on the first dump,
3.5 bytes per us, on the second writing with `zstd` is better (17); at a tenth of the weight it is 30
and 72 bytes per us. But each read of a recompressed page is about 2.3 us slower, twice as long, and
recompressed pages are the idle ones: they come back when a program that was not used for a while is
used again, all at once, while someone waits. The score counts every read the same and cannot see
that. `seqlz-hc-lit` keeps the reads at `seqlz`'s speed, but saves less than `zstd` on both dumps for
more time. In loops over 2000 pages the recompressors need, compared with `seqlz-fast-lit`:

| | saved per page | compress cycles | bytes per us |
| --- | --- | --- | --- |
| `seqlz-hc-lit` 3 | 37 / 73 | 71 000 / 89 000 | 2.4 / 3.7 |
| `seqlz-hc-lit` 9 | 41 / 77 | 179 000 / 157 000 | 1.0 / 2.2 |
| `seqlz-opt` | 67 / 102 | 1 074 000 / 1 058 000 | 0.3 / 0.4 |
| `zstd` 3 | 33 / 136 | 54 000 / 58 000 | 2.7 / 10.5 |
| `zstd` 9 | 66 / 179 | 302 000 / 323 000 | 1.0 / 2.5 |
| `zstd` 19 | 107 / 230 | 3 260 000 / 3 158 000 | 0.15 / 0.3 |

A much better ratio for idle pages would come from outside the codec: neighbouring pages together, 8%
to 9% with `zstd` in blocks of 16 KiB, or deltas against a similar page, 2.3 to 3.9 points (see the
ideas of #29 and #31). Both are zram's work.

## An optimal parse in today's format, the bound for a level for recompression only: 56 bytes per page under level 3, half of it matches level 3's matcher does not find, not built

Status: not built, 2026-10-31. Now: current.

*Could a level with no write-time budget, for zram's recompression only, take enough of what level 3
leaves (#302)? The bound: `seqlz-opt`'s parser of 24th September, a forward DP priced by the code
lengths, rebuilt on today's tokens, offset classes and length values, with a literal cost per byte value
from the page's own literals in each of the 4 delta modes, every parse coded by `seqlz_encode()` at
level 3 with the page, which picks the table and the delta itself. On the ten samples it stores 834.1
zsmalloc bytes per page against `seqlz-3`'s 890.0, 56 less (6.3%), 43 to 76 per sample; #302's kill
line was 17. I expected 12 to 25. Half of it is the pricing: with only the newest position of a hash
and the last offset as candidates, which is what a one-slot matcher sees, the parse saves 2.9%. The
other half is matches that a hash chain of 4 to 16 finds and level 3's matcher does not, 2.4% to 3.1%
more. A second round of literal costs adds 0.1%, the best delta mode per page 6 to 9 bytes over one
mode. The price is the time and the work memory: one parse 380 µs on the Ryzen at a chain of 16, 4
modes 4 parses, and about 50 KB per CPU for the DP, which on 8 CPUs and 64 MiB of zram is 25 bytes per
page, most of the gain. 56 bytes for about 1 ms is 0.05 bytes per µs, on the hull only where idle time
costs next to nothing. Not built, by Martin.* Code: `opt_parse.c` and `opt302.cpp` in
`~/seqlz-corpus/research/2026-10-31-tools/`, on `src/` at `bb24ac4`; the 24th September parser in git
before #42 (`seqlz_parse_opt()` in `explore/seqlz.c`); #302.

**Setup.** gcc 16.2.1 -O2, Ryzen 9 7950X. Per page that is not same-filled: `seqlz_compress_block()` at
level 3, then per delta mode (plain, 4, 8, the last offset's) the DP: one state per position, the
cheapest, with its literals since the last match and its last offset; candidates the last offset and a
hash chain of 4 bytes; every length from 4 to the token's cap and above it only the longest; a match of
256 bytes or more taken as it is. Prices in 1/16 bits: the token's code (escape and 12 bits without
one), the offset's raw bits, length values, literals at -log2 of their count in the parse before
(`seqlz-3`'s first) with 0.5 added, at most 12 bits. Every coded parse is decoded and compared with the
page. zsmalloc cost by `bench/zsmalloc_cost.cpp`, the mean over the rows.

| ten samples, chain 64, 2 rounds | zsmalloc bytes | compressed bytes |
| --- | ---: | ---: |
| `seqlz-3` | 890.03 | 866.25 |
| the parse, best of the 4 modes | 834.12 | 811.18 |
| the smaller of both | 833.95 | |

Per sample, `seqlz-3` to the parse: p1 751.2 to 706.3, p2 876.6 to 822.4, p3 871.1 to 820.5, p4 865.2
to 813.7, p5 843.2 to 783.4, `zram0` 939.7 to 882.3, `zram0-2026-09-24` 1157.3 to 1087.1,
`zram0-2026-09-28` 1143.0 to 1066.6, `phone-mi9t-2026-10-03` 640.1 to 597.1, `phone-mi9t-2026-10-04`
813.0 to 761.7.

Every 10th page of the ten samples (`seqlz-3` 891.68 there):

| chain | rounds | best mode | | plain only | the last offset's deltas only |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 2 | 865.48 | -2.94% | 875.40 | 874.16 |
| 4 | 2 | 844.50 | -5.29% | 853.79 | 851.64 |
| 16 | 2 | 838.15 | -6.00% | 847.29 | 844.80 |
| 64 | 1 | 836.71 | -6.16% | 846.05 | 843.92 |
| 64 | 3 | 835.59 | -6.29% | 844.66 | 842.01 |
| 256 | 2 | 834.71 | -6.39% | 843.78 | 841.18 |

p3, every 10th page, chain 16: 152.3 to 148.6 sequences per page against `seqlz-3`'s 159.3; 758 to
793 literals against 755, the most with the last offset's deltas, which make literals cheap. One parse:
95 µs at chain 1, 380 at 16, 895 at 64, `seqlz_encode()` not counted.

Not measured: the phone's time, the oracles of #302 on top (the transforms, the third repeat offset),
level 3's lazy matcher with a hash chain at write time, which could take a part of the chain's half.

```sh
tools/gen-tables/gen-tables.sh t.c
for f in src/seqlz_*.c t.c opt_parse.c; do gcc -O2 -std=gnu11 -Isrc -c $f; done
g++ -O2 -std=c++20 -Isrc -Ibench -c opt302.cpp bench/zsmalloc_cost.cpp && g++ -o opt302 *.o
opt302 ~/seqlz-corpus/<sample>-sample20000.pages <chain> <rounds> <stride>
```

## Recompression with level 3: 7.8 to 10.1 µs per page, level 3's memory at level 1's write time, on the hull where idle time weighs less than 0.3

Status: measurement, 2026-10-16. Now: current.

*zram can write every page with one codec and compress idle pages again later with a second one. With
`seqlz-1` for the writes and `seqlz-3` for recompression, the pages end at the size of `seqlz-3`, 0 to
1.9 bytes smaller as zram keeps the smaller of the two, read at `seqlz-3`'s speed, and are written at
`seqlz-1`'s speed. Recompression takes 7.8 to 10.1 µs per page, against 13.3 to 15.9 for `zstd` 3 and 237
for `seqlz-opt` on 25th September. By the score of `plan.md` §1.1 it replaces level 3 on the hull where
a µs of recompression weighs less than 0.29 to 0.32 of a µs of writing; at full weight writing with
level 3 is cheaper. A zram setting, no change to seqlz.* Code: `tools/zram-vm/init.c`, `primary+secondary`
in `ALGOS`.

Kernel VM of `tools/zram-vm/run.sh` at `986c24e0fe44`, read mode, `KARGS=zram.zram_prefetch=8`, `BOOTS=3`,
the four VM samples, CPU 2 at 4.5 GHz, boost off, gcc 16.2.1, the code of `25317e6`. Every page is
written, then all of them marked idle and recompressed, zram compacted, then read cold. The means of
the 3 boots from `seqlz-score`, bytes per page / write / cold read / recompression in µs:

| codec | p3 | p5 | 23rd September | 24th September |
| --- | --- | --- | --- | --- |
| `lz4` | 1408.2 / 4.86 / 2.59 | 1366.8 / 4.94 / 2.63 | 1450.4 / 5.30 / 2.67 | 1754.5 / 5.80 / 2.73 |
| `zstd` 3 | 998.4 / 12.95 / 5.23 | 943.9 / 12.81 / 5.19 | 1012.3 / 13.62 / 5.50 | 1197.5 / 14.70 / 5.56 |
| `seqlz-1` | 1114.7 / 5.19 / 2.53 | 1063.3 / 5.23 / 2.58 | 1119.0 / 5.72 / 2.69 | 1477.6 / 6.30 / 2.75 |
| `seqlz-2` | 1037.5 / 5.58 / 2.69 | 998.8 / 5.62 / 2.67 | 1033.0 / 6.20 / 2.79 | 1268.5 / 6.91 / 2.98 |
| `seqlz-3` | 993.5 / 7.57 / 2.87 | 957.0 / 7.56 / 2.86 | 995.7 / 8.08 / 2.94 | 1211.8 / 9.28 / 3.16 |
| `seqlz-1`, recompressed with `seqlz-3` | 991.6 / 5.08 / 2.81 / 7.76 | 957.0 / 5.17 / 2.80 / 7.84 | 995.5 / 5.67 / 2.86 / 8.51 | 1211.0 / 6.19 / 3.09 / 10.11 |
| `seqlz-2`, recompressed with `seqlz-3` | 990.8 / 5.56 / 2.79 / 7.97 | 956.6 / 5.59 / 2.77 / 8.02 | 997.2 / 6.13 / 2.84 / 8.68 | 1210.4 / 6.89 / 3.06 / 10.48 |
| `seqlz-2`, recompressed with `zstd` 3 | 978.9 / 5.57 / 4.21 / 13.40 | 935.3 / 5.61 / 4.34 / 13.30 | 988.4 / 6.14 / 4.06 / 14.30 | 1180.9 / 6.90 / 4.86 / 15.86 |

The hull at the weight `b` of recompression, from `seqlz-2` on, bytes per µs:

| `b` | p3 | p5 | 23rd September | 24th September |
| --- | --- | --- | --- | --- |
| 1 | `seqlz-3` 21.4, `seqlz-2`+`zstd` 1.2 | `seqlz-3` 20.8, `zstd` 3 2.2, `seqlz-2`+`zstd` 1.5 | `seqlz-3` 19.3, `seqlz-2`+`zstd` 0.6 | `seqlz-3` 23.3, `zstd` 3 2.3, `seqlz-2`+`zstd` 2.1 |
| 0.3 | `seqlz-1`+`seqlz-3` 24.6, `seqlz-2`+`zstd` 4.8 | `seqlz-1`+`seqlz-3` 21.5, `seqlz-2`+`zstd` 8.3 | `seqlz-3` 19.3, `seqlz-2`+`zstd` 2.7 | `seqlz-1`+`seqlz-3` 24.4, `seqlz-2`+`zstd` 9.9 |
| 0.1 | `seqlz-1`+`seqlz-3` 144.9, `seqlz-2`+`zstd` 8.3 | `seqlz-1`+`seqlz-3` 110.8, `seqlz-2`+`zstd` 14.4 | `seqlz-1`+`seqlz-3` 107.6, `seqlz-2`+`zstd` 4.9 | `seqlz-1`+`seqlz-3` 172.8, `seqlz-2`+`zstd` 16.0 |

* **Where recompression pays.** Writing with `seqlz-1` and recompressing with `seqlz-3` costs 7.8 to 10.1
  µs per page once, writing with `seqlz-3` 2.3 to 3.0 µs more on every write. That is 3.3 to 3.6 times
  the time for the same bytes, so it is the better choice where idle CPU time is worth less than about a
  third of the time a page waits to be written: a phone that recompresses while it charges, not a
  server that is busy all day.
* **What the score does not see:** the write that reclaim waits for stays at `seqlz-1`'s 5.1 to 6.2
  µs, where `seqlz-3` takes 7.6 to 9.3.
* **`zstd` 3 for recompression** saves 7.1 to 30.1 bytes more per page than `seqlz-3`, for 1.2 to 1.8 µs
  more per read of each recompressed page, and recompressed pages are the idle ones, read when a
  program that was not used for a while comes back.
* Recompressing pages written with `seqlz-2` instead of `seqlz-1` gives the same bytes for more time:
  the writes are slower, and recompression is too.

Only a share of the pages is idle and recompressed in a real system; savings and time scale with that
share alike, the exchange rates stay. The read times are of the read benchmark, which reads every page
6 times in a row (see "The decoder in a fault, found"); `MODE=swap` has no recompression. Not measured:
the phone, and zram's `recomp_algorithm` with the kernel copy's single backend `seqlz` and its level
from `algorithm_params` with `priority=1`, which this kernel's VM backends `seqlz-1` to `seqlz-3` do not
need.

```sh
ALGOS=lz4,zstd,seqlz-1,seqlz-2,seqlz-3,seqlz-1+seqlz-3,seqlz-2+seqlz-3,seqlz-2+zstd BOOTS=3 \
    KARGS=zram.zram_prefetch=8 tools/zram-vm/run.sh <linux tree> ~/seqlz-corpus/phone-dump/p3-sample20000 >p3.log
./build/seqlz-score --recompress-weight 0.3 p3.log
```

## seqlz-opt: a parser that knows seqlz's costs, zstd's memory at lz4's read speed

Status: not kept, 2026-09-24. Now: Removed in #42, see "Recompression, measured, not pursued". Level 3 (15 Oct) gets near zstd 3's memory at write speed: "Level 3, a lazy matcher"; the parser rebuilt on today's format as a bound, 31 Oct: 56 bytes per page under level 3, "An optimal parse in today's format".

*Removed in #42, see [Recompression, measured, not pursued](#recompression-measured-not-pursued).*

`seqlz-opt` writes the same format as `seqlz-fast-lit`, with the same decoder, but finds the sequences
with a parser that prices every choice by the code lengths of the tables. In the kernel it needs 2.6%
less memory than `zstd` 3 on the first dump and 2.5% more on the second, and reads cold data twice as
fast as `zstd`, at `lz4`'s speed: p50 / p99 2720 / 4670 and 2910 / 4900 ns, `lz4` 2491 / 4730 and 2510 /
4781, `zstd` 5440 / 9560 and 5730 / 9480. It needs about 0.25 ms per page to compress, 0.47 and 0.54 ms
at p99: not for zram's writes, for recompression of idle pages.

**Why.** Codecs we had not looked at, 2000 pages per dump, one binary, `-O2` for x86-64 without
SIMD, ticks per page in a loop with the data in the cache, the old dump / the new one:

| codec | memory | compress p50 | decompress p50 / p99 |
| --- | --- | --- | --- |
| `lz4` | 35.02% / 41.61% | 11 025 | 2970 / 10 215 |
| `seqlz-fast-lit` | 25.87% / 32.78% | 17 820 | 5130 / 10 305 |
| `zstd` 3 | 23.81% / 27.75% | 39 735 | 13 860 / 22 635 |
| LZSA2, matches from 2 bytes | 24.34% / 29.52% | 158 million | 6255 / 24 795 |
| LZSA1 | 27.45% / 33.21% | 4 million | 3915 / 24 705 |
| lzfse | 26.48% / 30.38% | 171 540 | 24 570 / 36 585 |
| lzav, lzav hi | 35.00% / 41.37%, 32.58% / 39.42% | 12 735, 50 175 | 3060, 2745 |
| Lizard 10 to 47 | 32.0% to 44.8% / 34.4% to 47.8% | up to 10 million | 2000 to 3500 |

LZSA2 has no entropy coding, only nibbles, a repeat offset and matches from 2 bytes, and is still
smaller than `seqlz-fast-lit`: its compressor parses optimally, with a suffix array. LZSA1, a byte
format like `lz4`'s, gets `seqlz-fast-lit`'s size the same way. The parse is worth more here than the
coding. Nothing in the table decodes as fast as `lz4` for less memory than `seqlz-fast-lit`.
[lzav](https://github.com/avaneev/lzav), [Lizard](https://github.com/inikep/lizard),
[LZSA](https://github.com/emmanuel-marty/lzsa), [lzfse](https://github.com/lzfse/lzfse).

**The parser** (`seqlz_parse_opt()`): forward over the page, at each position the literal, priced by
the literal table that codes the whole page in the fewest bits, and the matches from a hash chain of
4 bytes, 16 steps, and the last offset. Each length from 4 to the token's cap of 35, above that only
the longest, priced with the token for the literals since the last match, the raw offset bits and
the length values. One state per position, the cheapest, with its literal count and last offset. The
token tables are trained on its own parses of the resident pages (`--codec opt`,
`seqlz_default_opt`); the sequences go through `seqlz_encode_coded()`. A match of 256 bytes and more is
taken as it is, the positions inside it only go into the chains: without that a run cost every
position a count of the run per candidate, and the p99 of the writes was 7.7 and 9 ms in the kernel.

2000 pages per dump, userspace, ticks per page:

| variant | first dump | second dump | ticks p50 / p99 |
| --- | --- | --- | --- |
| `seqlz-fast-lit` | 25.13% | 31.20% | |
| `lz4hc` level 3's matches (`seqlz-hc-lit`) | 23.9% | 30.2% | |
| parser, `seqlz-fast`'s tables, chain 64 | 23.39% | 28.79% | 14.6 / 9.3 million mean |
| `lz4hc`'s tables | 23.36% | 28.52% | |
| its own tables | 23.22% | 28.50% | |
| its own tables, chain 16 | 23.28% | 28.57% | 4.8 / 3.4 million mean |
| chain 4 | 23.43% | 28.78% | 2.3 / 1.7 million mean |
| chain 16, matches of 256 taken as they are | 23.28% | 28.57% | 1.1 to 1.3 million / 2.9 to 3.1 million |
| the same, 64 | 23.34% | 28.61% | 0.8 / 1.8 million |
| 256, prices from a table per parse | 23.28% | 28.57% | 0.94 to 1.05 million / 2.0 to 2.1 million |
| `zstd` 3 | 23.81% | 27.75% | |

A second pass with the literal table of the first gains 0.01 points. On the second halves of the dumps,
with literal tables trained on the first halves (the device's own tables, see the device tables below):
`zstd` 3 31.74% and 24.18%, `seqlz-opt` with the resident tables 33.17% and 23.66%, with the device's
own 32.06% and 23.42%.

Kernel VM, 20 000 pages per dump, one boot per dump, p50 / p99 in ns:

| | used by zsmalloc | read, cold | read, warm | write |
| --- | --- | --- | --- | --- |
| second dump: `lz4` | 35 090 432 | 2510 / 4781 | 1920 / 3550 | 6221 / 9901 |
| `seqlz-fast-lit` | 26 673 152 | 3020 / 4890 | 2490 / 4080 | 8000 / 12 700 |
| `seqlz-opt` | 24 539 136 | 2910 / 4900 | 2410 / 3960 | 238 259 / 536 538 |
| `zstd` 3 | 23 949 312 | 5730 / 9480 | 4910 / 7470 | 16 170 / 26 180 |
| first dump: `lz4` | 29 007 872 | 2491 / 4730 | 1940 / 3530 | 5710 / 9580 |
| `seqlz-fast-lit` | 21 184 512 | 2840 / 4690 | 2310 / 3989 | 7200 / 12 540 |
| `seqlz-opt` | 19 714 048 | 2720 / 4670 | 2240 / 4050 | 264 419 / 468 008 |
| `zstd` 3 | 20 246 528 | 5440 / 9560 | 4600 / 7661 | 15 520 / 26 510 |

The parser's pages read a bit faster than `seqlz-fast-lit`'s, fewer and longer sequences. In the
kernel the cut at 256 costs 0.13 points on the first dump (19 607 552 without it), in userspace
nothing. The work memory is 110 KB per stream, the price table in it and not on the kernel's stack.

**With zram's recompression**, the way it would be used: the pages written with `seqlz-fast-lit`,
then all marked idle and recompressed with `seqlz-opt` as the secondary algorithm (`recomp_algorithm`,
`idle`, `recompress`, then `compact`, `run.sh` enables `ZRAM_MULTI_COMP`), then the reads. The writes
are `seqlz-fast-lit`'s, the recompression takes 233 and 235 us per page, about 17 MB/s on one CPU:

| | before | after recompression | `zstd` 3 | read after, cold | `lz4` |
| --- | --- | --- | --- | --- | --- |
| second dump | 26 673 152 | 24 498 176 | 23 949 312 | 2920 / 4980 | 2491 / 4710 |
| first dump | 21 184 512 | 19 742 720 | 20 246 528 | 2720 / 4730 | 2509 / 4770 |

Without `compact` zsmalloc keeps the holes of the old objects: in a first try with 200 pages the memory
went up after recompression.

Tests: the parser's pages from four kinds of page come back; on pages of words from a vocabulary of
60, where the first match found is often not the cheapest, they are 8.5% smaller than the greedy
matcher's with the same tables, the bound is 7%. Mutations, each caught: only the longest length of
each match (5.4%), a chain of 1 (5.6%).
