# Explored designs: literals

The entries of one area of the [catalog](../explored-designs.md#catalog). How to read and add them:
[explored-designs.md](../explored-designs.md).

## Coded literals only where they save 51 bytes: 2.7 µs per page written less on the A55, kept

Status: kept, 2026-10-05. Now: "Six choices" item 9 (6 Oct), with the new prefetches: 51 saves only 0.4 µs (A76) and 0.8 µs (A55), within noise; 51 stays. Since 31 Oct 35 at level 2 and 19 at level 3 ([thresholds per level](#the-literal-coding-thresholds-per-level-35-bytes-at-level-2-19-at-level-3-own-tables-from-32-33-and-49-bytes-per-page-less-kept)).

*The encoder codes a page's literals where that saves 1/16 of them and 19 bytes. On the phone's
little core, `seqlz-fast-lit` was the best choice only up to 15 bytes per µs: decoding the literals
costs time on every read.* Two ways to code fewer pages, a larger part of the literals or a larger
minimum, the rule `coded + min < n - n * k / 16`. zsmalloc cost in bytes per page, all pages:

| rule | desktop 1 | desktop 2 | phone 10-03 | phone 10-04 |
| --- | --- | --- | --- | --- |
| 1/16 and 19, before | 991.7 | 1306.3 | 699.5 | 888.5 |
| 1/16 and 51, kept | 1002.8 | 1312.3 | 705.3 | 896.3 |
| 1/16 and 115 | 1019.1 | 1323.3 | 719.8 | 913.3 |
| 2/16 and 19 | 1005.5 | 1316.7 | 708.4 | 901.2 |
| 2/16 and 51 | 1015.7 | 1324.6 | 716.6 | 911.3 |
| 3/16 and 19 | 1021.1 | 1352.2 | 720.1 | 920.5 |
| 4/16 and 19 | 1044.6 | 1411.5 | 730.0 | 934.3 |

The minimum in finer steps, 1/16 each, and the pages coded in the 20 000 pages timed below:

| minimum | desktop 1 | desktop 2 | phone 10-03 | phone 10-04 | pages coded |
| --- | --- | --- | --- | --- | --- |
| 19 | 991.7 | 1306.3 | 699.5 | 888.5 | 38.8% |
| 27 | 994.4 | 1308.1 | 701.0 | 890.5 | 33.9% |
| 35 | 997.4 | 1309.7 | 702.4 | 892.4 | 30.2% |
| 43 | 1000.2 | 1311.1 | 703.8 | 894.3 | 27.5% |
| 51 | 1002.8 | 1312.3 | 705.3 | 896.3 | 24.9% |
| 59 | 1004.9 | 1313.6 | 707.1 | 898.5 | 22.5% |
| 67 | 1007.3 | 1314.8 | 708.9 | 900.7 | 20.3% |
| 83 | 1010.8 | 1317.3 | 713.1 | 905.2 | 16.3% |
| 115 | 1019.1 | 1323.3 | 719.8 | 913.3 | 10.9% |

The bytes grow evenly with the minimum, 0.25 to 0.37 bytes per page for each byte of it, without a
bend. Where the time stops falling is only measured at 19, 51 and 115, so 51 is the best of three, not
a measured optimum; 43 would cost 2 bytes less if it saved as much time.

The times in the phone's own kernel, each rule its own module next to `lz4`, `lzo` and `zstd`, the
`seqlz` ones never next to each other, 20 000 pages of the second phone dump, clocks fixed, means of the
time per page written, write + 0.34 × cold read, in µs, two runs with the rule before in each:

| rule | bytes per page | pages coded | A55 | A76 |
| --- | --- | --- | --- | --- |
| 1/16 and 19, before | 929.0 | 38.8% | 59.41 / 59.32 | 16.91 / 17.12 |
| 2/16 and 19 | 941.3 | 24.3% | 57.25 | 16.33 |
| 4/16 and 19 | 976.5 | 6.0% | 55.53 | 16.02 |
| 1/16 and 51 | 936.9 | 24.9% | 56.61 | 16.02 |
| 1/16 and 115 | 955.4 | 10.9% | 56.16 | 16.44 |

The pages that 2/16 no longer codes saved 85 bytes each and cost 15 µs per page written on the A55, far
more than their literals' decoding: a page with coded literals costs a fixed time, its literal table
and the 4 KiB it decodes them into, with the little core's few misses in flight. A minimum takes out
the pages with few literals first, so 51 bytes codes as few pages as 2/16 for 7.9 instead of 12.3
bytes, and saves more time: 2.7 µs per page written on the A55, 2.9 bytes per µs, and 1.1 µs on the A76,
7.2 bytes per µs. From 51 to 115 bytes is another 18.5 bytes for 0.45 µs on the A55.

On the PC it does not pay. Kernel VM, 20 000 pages of the first desktop dump, two boots each taking
turns, `lz4` in each: 1034.9 and 1055.3 bytes per page, `seqlz-fast-lit` 7.32 / 7.51 and 7.18 / 7.41 µs
per page written, 1.21 / 1.42 and 1.11 / 1.32 µs more than `lz4`; 0.1 µs, less than two boots of the
same build differ, for 20 bytes on this sample and 11 on the whole dump, about 200 bytes per µs, where
`seqlz-fast-lit` is the best choice up to 153. Kept for the phone, the target: `SEQLZ_LIT_CODED_MIN`
is 51. zram's level parameter could set it per device instead, which `seqlz` ignores so far; not done.

## Where the bytes of a phone page go: literals are two thirds of `seqlz-2`'s, a context-modelling coder 14% under `zstd` 3, measured offline

Status: measurement, 2026-10-19. Now: current; the literals' lane and context models measured 21 Oct ([literals by byte lane](#literals-by-byte-lane-formats-1-to-4-40-to-61-fewer-bytes-than-seqlz-3-on-phone-pages-reads-27-to-77-slower-on-the-a76-not-kept)).

*Which parts of a compressed phone page hold its bytes, and how far is each from what a better model
could reach? `seqlz-2`'s parse with the tables of `main`, on the p3 sample: 906.6 bytes per page, of
them literals 626 (69%; coded 316, raw 310), token codes 164 (18%), offset bits 102 (11%), length
values 15, header and fill 6. Over the ten samples, zsmalloc cost per page: `lz4` 1368, `seqlz-1`
1074, `seqlz-2` 984, `seqlz-3` 940, `zstd` 3 936, `zstd` 19 851, LZMA with a 4 KiB dictionary 807.
Per page a context-modelling coder stores 14% less than `zstd` 3, `zstd` 19's better parse alone 9%.
`seqlz-3` has `zstd` 3's memory already; of the goal the time is left, and of the bytes the literals.
They code at about 6 bits per byte (ideal order 0 per page) in short gaps and long runs alike, so a
per-page order-0 model leaves at most about 90 bytes per page over the fixed tables, before its
description; level 3's own table takes 25.5 of them (mean of ten samples).* Code: not committed; `bound.c`,
`ladder.c`, `litstat.c`, `litent.c`, `fw.c` in `~/seqlz-corpus/research/2026-10-17-tools/research/`,
log `~/seqlz-corpus/research/2026-10-19-page-codec.md` (R1 to R5).

Setup: the code of `d1f68b3`, tables of 13 and 14 Oct, pages zram keeps compressed (not zero, not
same-filled). The parts come from `seqlz_find()`'s sequences and the tables' code lengths, as
`seqlz_compress()` would write them.

| sample | bytes per page | literals | share | tokens | offset bits |
| --- | ---: | ---: | ---: | ---: | ---: |
| p3 | 906.6 | 626 | 69% | 164 | 102 |
| p5 | 863 | 564 | 65% | | |
| `phone-mi9t-2026-10-04` | 792 | 517 | 65% | | |
| `zram0-2026-09-24` | 1107 | 670 | 61% | | |

Raw literals (pages where coding them saves less than 51 bytes) are a third of p3's bytes. Fixed
tables lose 4 to 22 bytes per page against tables fitted to the dump, ANS instead of Huffman 0.6 to
2.3, as in [How tight the bits are](format.md#how-tight-the-bits-are-ans-would-give-03-at-most-the-offsets-have-2-16-literal-tables-01-to-2).

The ladder, ten samples, mean zsmalloc cost per page: `lz4` 1368, `seqlz-1` 1074, `seqlz-2` 984,
`seqlz-3` 940, `zstd` 3 936, `zstd` 19 851, `zstd` 22 851, LZMA `lc3 lp0 pb2` with a 4 KiB dictionary,
raw stream, 807, LZMA `lc0 lp2` 811. The 138 bytes from `seqlz-1` to `zstd` 3 come from coded literals
(90 bytes, A55 3.9 µs more per write and 2.6 µs per cold read) and level 3's lazy step and own table
(44 bytes, 2 µs per write).

The literals of `seqlz-2`'s parse, p3, 765 per page (the same picture on 10-04 and 24th September):

- 32% at a page offset of 0 mod 4; 11.3% zero bytes.
- 18% equal the byte 4, 8, 16, 24 or 32 before (each), 6% the byte 1 or 2 before; 18% equal the
  byte at the last offset, 38.5% share its high nibble.
- 54% of the literal bytes are in runs of 16 and more, 22% in runs of 256 and more; runs of 1 to 3
  bytes hold 17% of the bytes and 52% of the runs.
- Ideal order 0 per page: 6.14 bits per literal on p3, short runs 5.91, long runs 6.08 (10-04 6.16,
  24th September 5.53). Long runs are not incompressible; coding short and long runs apart saves
  14 bytes per page. Best of the 8 fixed tables 675 bytes per page (7.06 bits), ideal order 0 588
  (6.14) without a description.

Fixed-width codes from a palette of the page's own (`fw.c`), p3 / 10-04 / 24th September, bytes per
page: tokens 173.3 / 168.9 / 246.8 against the Huffman tables' 162.9 / 160.3 / 235.5 (+5% to +6%; the
palette adapts per page, the static tables cannot); literals 692 / 598 / 790 against the best fixed
table's 675 / 583 / 768 (+2.5% to +2.9%), raw 765 / 656 / 985. A mask of zero literals plus the table
737 / 631 / 854, worse than the table alone. The page's 7 most common offsets cover 45 / 46 / 30% of
the offsets with bits; 19.6 / 19.9 / 11.9% of the sequences repeat (ll, ml, offset) of one of the 4
before; 26 / 27 / 19% have 1 to 4 literals and the repeat offset.

Gap table, p3, `seqlz-2`, bytes per page:

| part | now | bound | gap | what could close it |
| --- | ---: | --- | ---: | --- |
| literals | 626 | about 560, order 0 per page with its description | 60 to 150 | own tables (level 3), contexts, fewer literals by the parse |
| tokens | 164 | 159 fitted, about 156 entropy | 5 to 8 | tables |
| offsets | 102 | about 85 fitted | about 15 | classes, repeat offsets |
| lengths, header | 21 | | small | |
| parse | | `zstd` 19 9% under `zstd` 3, LZMA 14% | 80 to 130 | optimal parse, context modelling |

Not measured: order 1 and lane models of the literals beyond the counts above; pointer models; the
16 KiB pages.

## Literals by byte lane, formats 1 to 4: 4.0% to 6.1% fewer bytes than `seqlz-3` on phone pages, reads 27% to 77% slower on the A76, not kept

Status: not kept, 2026-10-21. Now: its XORs without the lanes became level 3's XOR on 21 Oct
([the XOR](level3.md#level-3-xors-its-literals-with-an-earlier-byte-of-the-page-38-fewer-bytes-than-seqlz-3-of-15-october-kept)),
then the same day subtractions ([deltas](level3.md#level-3-stores-its-literals-as-deltas-not-xors-084-fewer-bytes-than-the-xor-kept)).

*How many of a page's literal bytes could a model with context predict, and why did the byte-lane tables
of September not catch it? With level 3's parse, one trained table set by the byte 8 before (`word8`)
saves 74 bytes per page on the phone samples against the literals as `seqlz-3` stores them, 8.9% of
`seqlz-3`'s bytes, mixes of models 121 to 157 bytes (14.7% to 18.9%), past the kill line of 5%. Most of it
is the high bytes of 4-byte fields: ART's compressed references, sign bytes of 32-bit integers, floats,
the alpha byte of pixels. A distribution per page and per byte lane (page offset mod 4) carries it, a
table trained once per lane does not, which is September's result again. Four formats coded the literals
by lane with the 8 fixed tables, up to 3 swapped bytes and a XOR per lane: 4.0% to 6.1% fewer bytes than
`seqlz-3` on phone pages, 1.2% to 2.0% on desktop pages, for reads 27% to 77% slower on the A76 and
34% to 100% on the A55.
Not kept: a simplification ladder showed the XORs carried all of it, and the XOR without lanes in front
of today's coding is smaller still, see the entry linked above.* Code: not committed; prototypes
`proto/lane_enc.c`, `lane3_enc.c`, `lane_dec*.c`, `l3v2.c`, `recomp.c`, the offline models in
`lit/` and `ladder*.c`, all in `~/seqlz-corpus/research/2026-10-21-tools/`; the log is
`~/seqlz-corpus/research/2026-10-21-literal-structure.md`.

**The bound**, level 3's parse, bytes per page saved against `seqlz-3`'s literals, the mean of p3, p5
and the 3 and 4 Oct dumps, tables trained on p1, p2, p4 and zram0-2026-09-28 (static) or learned per page
(adaptive): lane by offset mod 4 +19 / -32, the byte before +6 / -25, the byte 4 before -28 / -47, the
byte 8 before -33 / -56, the byte at the last offset -43 / -63, the 4-byte word -71 / -83, the 8-byte
word -74 / -89, mixes -121 to -157. On the two desktop dumps the static table of the byte 8 before
loses 1.1% of `seqlz-3`'s bytes on one and saves 3.2% on the other, the mix of static and adaptive models
saves 9.8% and 12.7%.

**The formats**, real bytes, every page decoded and compared, 4 KiB pages:

* format 1: literals in 4 lanes, two streams each, gathered by the copy; format 2: the sequences
  decoded first, the literals in page order with a table per literal;
* format 3: literals of runs of 4 or more in page order, 0 to 3 pad symbols before each run so that
  stream k holds lane k mod 4, a fixed table, a XOR (none, 4 before, 8 before, last offset) and up to
  3 swapped bytes per lane, the shorter runs after them with one table; a block of 7 bytes;
* format 4: the same without pads, the long runs decoded in the sequence loop from 4 lane streams.

| sample | `seqlz-3` | format 3 | format 4 | `zstd` 3 |
| --- | ---: | ---: | ---: | ---: |
| p3 | 926.6 | 882.0 (-4.81%) | 870.6 (-6.05%) | 924 |
| p5 | 882.2 | 844.4 (-4.29%) | 833.5 (-5.53%) | 874 |
| phone-mi9t-2026-10-03 | 659.3 | 633.0 (-4.00%) | 624.9 (-5.23%) | 669 |
| phone-mi9t-2026-10-04 | 836.5 | 803.3 (-3.97%) | 793.6 (-5.13%) | 835 |
| zram0 | 931.9 | 918.6 (-1.42%) | 913.7 (-1.95%) | 939 |
| zram0-2026-09-24 | 1150.1 | 1136.2 (-1.21%) | 1131.5 (-1.62%) | |

Reads, Mi 9T, p3, every page, userspace with the kernel's flags, the page prefetched as zram does,
against `seqlz-3` (A55 / A76): format 3 +34% / +27%, format 4 +56% to +64% / +52% to +56%, format 2
+79% / +65%, format 1 +100% / +77%. Format 3's encoder took 7.6 µs per page on the A76 after two
rewrites, too much for the write path; as zram's second codec it was measured further.

**As zram's second codec**, recompressing pages that `seqlz-1` wrote, the way zram calls it (decode,
compress the page), Mi 9T, p3 / 4 Oct, A76: the lazy matcher with format 3 and the 51-byte rule stored
896.3 / 816.9 bytes per page against `zstd` 3's 911.4 / 820.9 and `seqlz-3`'s 926.1 / 836.1,
recompressed in 24.5 / 22.0 µs (`zstd` 3 25.8 / 24.5, `seqlz-3` 16.3 / 15.0) and read in 4.25 / 3.76 µs
(`zstd` 3 7.63 / 7.08). Reusing `seqlz-1`'s parse instead of matching again would save 7 to 9 µs per
recompressed page for 12.6 bytes more, but zram's `recompress_slot()` gives the second codec only the
decoded page: a change to zram, not pursued.

**The ladder**, ten samples, bytes per page as stored after recompression from `seqlz-1`: `seqlz-3`
915.2; format 3 896.5; without the XOR of the last offset 901.3; with the XOR of 4 only 903.6; without
XORs 915.1, so the lane tables alone gave nothing; without the 51-byte rule 889.9. One XOR for the whole
page in front of today's coding, no lanes: 879.9. That became [the XOR](level3.md#level-3-xors-its-literals-with-an-earlier-byte-of-the-page-38-fewer-bytes-than-seqlz-3-of-15-october-kept).

Killed on the way: gathering the literals by lane after decoding the streams (+0.7 µs per page on
x86-64); tables by stream instead of by page position (no gain); symbols for "equal to the byte 4 or 8
before" on top of lane tables (nothing); a model of 64-bit pointers (the lanes 4 to 6 carry about 1 bit
per literal).

Not measured: 16 KiB pages; the kernel.

## A literal table per half or quarter of the literals: 0.02 to 0.05 points, not built

Status: not built, 2026-09-30. Now: A page's own literal table kept as level 3 ("Level 3, a lazy matcher and a literal table of the page's own"); #57 handled in "The tables trained again: 4% less on one desktop dump".

*Measured offline, not built.* Today a page codes all its literals with one of the 8 tables. The
idea: the first half of the literals with one table, the second half with another, in case a page
mixes, e.g. text and pointers. Model of the encoder, `seqlz-fast-lit`'s matcher, the 8 streams as
now, so a change of table adds no bits at the end of a stream, one byte of header per extra table,
the 1/16 rule on the whole; with one table the model gives exactly the real sizes, 967.3 and 1257.9
bytes per page. 20 000 pages of each dump, zsmalloc estimated as steps of 16 bytes:

| tables per page | first dump | second dump |
| --- | --- | --- |
| 1, now | 967.3 | 1257.9 |
| 2, one per half | 966.8, -0.05% | 1257.8, -0.01% |
| 4, one per quarter | 966.6, -0.07% | 1258.3, +0.03% |
| 2, both numbers in the table's byte, which has 5 bits free | 966.0, -0.13% | 1257.1, -0.07% |
| 4, 12 bits of table numbers, one byte more | 965.2, -0.22% | 1256.8, -0.09% |

The zsmalloc estimate moves the same. Even with the table numbers packed it is 0.8 to 2.1 bytes per
page, 0.02 to 0.05 points, where 16 tables for 0.1 to 0.3 points were not kept either. The literals
of a page mostly fit the same table from the start to the end, and without the packing a half has
too few literals to pay for its byte of table number. Where the literal tables have room is in the
tables themselves, see #57; tables trained on half pages might split better, not measured.

*The table number in the first `u16` instead of its own byte*, measured the same way: the count of
literals as `n % 4096`, 0 for 4096, since every page has at least one literal, leaves bits 12 to 14
free for it. 966.5 instead of 967.3 and 1257.1 instead of 1257.9 bytes per page, 0.08% and 0.06%,
55.0% and 61.7% of the pages coded instead of 54.1% and 61.1%. Cheap in the decoder, a few
instructions per page, but it does not fit 16 KiB pages, where the count needs 14 bits, and it takes
the free bits of the coded pages. Not built on its own; it could come along with a format change of
#57.

Not a bound: every literal with the shortest of its 8 codes gives 12.4% and 10.7% fewer bits, but
those lengths do not satisfy the Kraft inequality, no code has them.

## Literal codes of up to 11 bits: 0.03% to 0.06% smaller on the phone, not kept

Status: not kept, 2026-10-14. Now: current.

*Measured, not timed.* The literal tables with codes of at most 11 bits instead of 10, trained again on
the pages of the tables of 13th October. `seqlz-fast-lit`, bytes per page, every page decoded again:

| dump | 10 bits | 11 bits |
| --- | ---: | ---: |
| phone, test session p3 | 980.6 | 980.3, -0.03% |
| phone, test session p5 | 934.5 | 933.9, -0.06% |
| phone, 4th October | 873.5 | 873.2, -0.03% |
| desktop, 23rd September | 969.2 | 967.4, -0.19% |
| desktop, 24th September | 1209.8 | 1201.3, -0.70% |
| Android 17 emulator | 1024.3 | 1024.7, +0.04% |

Only the desktop dump with the most different literals gains something. A literal table's decode table
doubles from 2 to 4 KiB, 32 KiB for the 8 of them, and a cold read touches up to 64 cache lines of it
instead of 32. Not worth a format change for 0.3 to 0.6 bytes per page on the phone, so it was not
timed.

## Coded literals from the matcher's table: a buffer of one page costs 0.1% to 0.5% instead of 1.6% to 2.9%, kept

Status: kept, 2026-10-09. Now: Code in src/seqlz_compress.c since "seqlz.c split in three". Verdict current. Since 31 Oct the copy is gone below level 3 for 4 KiB blocks: the streams go into slots in the state first ([the slots](#the-literal-table-from-a-sample-the-streams-into-slots-level-2-writes-14-to-18-faster-on-the-mi-9t-for-05-bytes-per-page-kept-the-sample-before-the-pass-level-3-from-the-counts-and-four-counts-not-kept)).

*`code_literals()` moved the raw literals and the bitstream to the end of the buffer and wrote the coded
literals from its front, so all three had to fit at once: into exactly one page, as zswap gives, that
cost 1.6% to 2.9% more memory. Now the raw literals are copied into the matcher's table, which is free
once the matcher is done, and the coded ones are written over their old place in the buffer; the
bitstream stays where it is until it moves down behind them. A page that fits with raw literals gets
the same coded page in any buffer. In zram's two pages the bytes are the same as before, and writes in
the kernel VM got 0.08 to 0.18 µs faster.* Code: `code_literals()` and `seqlz_compress()` in
`src/seqlz.c`. #142, after
[The compressor into a buffer of any size](kernel.md#the-compressor-into-a-buffer-of-any-size-the-bitstream-from-the-back-the-same-bytes-in-zram-writes-2-faster-in-the-vm-kept).

The table is 8192 bytes with 4 KiB pages and 16 384 with 16 KiB pages, a page of literals either way,
and `match_page()` clears it at the start of every page, so nothing in it carries over. The coded
streams end before the bitstream: literals are coded only where that saves `SEQLZ_LIT_CODED_MIN`, 51
bytes, and the header with the stream sizes is at most 15, which a `static_assert` checks.
`seqlz_encode()` has no state and reads the literals from its caller's array instead, so its interface
stays the same. The literals are copied only once it is clear that they get coded; before, the raw
literals and the bitstream were moved, now only the literals.

**The same bytes in two pages.** `main` and the change, each page of four dumps compressed into two
pages with raw and with coded literals, a hash over all outputs: the same on all 80 000 pages, the
first desktop dump, the dumps of 24th and 28th September and the phone's second dump. The same-bytes
program of CI writes the same output, on x86-64 and with `-m32`.

**A buffer of exactly one page**, `seqlz-fast-lit`, memory per page as zram would store it: 4096 bytes
for a page of 3625 bytes or more or one that does not fit, else its length. The first two columns are
the table of #129 again:

| dump | two pages | one page, before | one page, now | pages coded, two pages / before / now |
| --- | ---: | ---: | ---: | --- |
| first desktop dump | 19 248 989 | 19 570 416, +1.67% | 19 263 553, +0.08% | 6261 / 5729 / 6233 |
| dump of 24th September | 24 052 027 | 24 744 250, +2.88% | 24 108 838, +0.24% | 9349 / 8100 / 9226 |
| dump of 28th September | 24 104 240 | 24 482 443, +1.57% | 24 124 629, +0.08% | 10 547 / 10 058 / 10 514 |
| phone, second dump | 17 303 908 | 17 649 745, +2.00% | 17 391 127, +0.50% | 4811 / 4197 / 4698 |

What is left is the second cost of #129: the page is written with raw literals first, so a page whose
raw form does not fit fails, also where its coded form would. 28, 123, 33 and 113 pages per 20 000 are
coded in two pages and not in one. To get those, the matcher would have to write the literals
somewhere other than the buffer, and its table is in use while it runs.

**Kernel VM**, `tools/zram-vm/run.sh` at `986c24e0fe44`, gcc 16.2.1, `MODE=swap`, the backend's
prefetch, 20 000 pages per dump, CPU 2 at a fixed 4.5 GHz, boost off, tables of 7 October. Per dump a
kernel of `main` with 3 boots, then one of the change with 3 boots. Means of the boots, µs, `main` /
this, the range over the boots in brackets:

| dump | `lz4` swap-out | `seqlz-fast-lit` swap-out | `seqlz-fast-lit` swap-in |
| --- | --- | --- | --- |
| first desktop dump | 6.548 / 6.528 | 7.541 (7.51 to 7.58) / 7.427 (7.41 to 7.45) | 3.815 / 3.799 |
| dump of 24th September | 7.143 / 7.086 | 8.432 (8.35 to 8.53) / 8.251 (8.19 to 8.33) | 4.108 / 4.034 |
| phone, second dump | 5.920 / 5.903 | 6.656 (6.63 to 6.69) / 6.577 (6.55 to 6.59) | 3.551 / 3.513 |

`seqlz-fast-lit` writes 0.08 to 0.18 µs faster, and the ranges of the boots do not overlap on any
dump. `lz4`, whose code did not change, is 0.02 to 0.06 µs faster too, so part of that is the order:
the change always ran after `main`. `mm_stat` has the same bytes for every codec. The decoder did not
change, and the swap-ins move by 0.02 to 0.07 µs.

**The Mi 9T: the same time.** `tools/zram-phone/run.sh` with `BUS=1`, the phone's second dump, 19 752
pages, the A55 at 1.80 GHz and the A76 at 2.21 GHz, modules built with NDK r21e and functions aligned
to 64 bytes: two copies of `main`, `ma` and `mb`, and this change, `nb`, each codec alone in its own
zramphone process, 3 rounds, write means in µs and the range over the rounds:

| `seqlz-fast-lit` | `ma` | `mb` | `nb` |
| --- | --- | --- | --- |
| A55 | 32.43 (32.32 to 32.57) | 32.48 (32.37 to 32.59) | 32.46 (32.44 to 32.48) |
| A76 | 12.36 (12.29 to 12.45) | 12.39 (12.33 to 12.45) | 12.29 (12.25 to 12.32) |

On the A55 all three are within 0.05 µs. On the A76 the change is 0.07 to 0.10 µs faster than the two
copies of `main`, which differ by 0.03 among themselves; docs/measuring.md has 0.16 to 0.22 µs as the
noise of code placement there, so that does not count. The reads move as much as the two copies of
`main` do among themselves, up to 1 µs cold on the A55.

Tests: in a buffer of its raw length and 32 bytes, and in exactly one page, a page that fits with raw
literals gets the same coded page as in two pages. That fails with `main`'s `code_literals()`, which
writes 4101 bytes instead of 3244, and with the coder reading the raw literals from the buffer it writes
into, which breaks 10 test cases. The doctest of #129, every buffer size from 0 to a page and 64 bytes
under ASan, and the roundtrip fuzz target, which compresses into one page, pass as they are.
The book draws dst at every step of chapter 16's page, with both ends and the room check
([chapter 10, "Literals from the front, bits from the back"](https://martin.ankerl.com/seqlz/#ch-encoder--layout)).

## Level 2's literals coded without their copy into the matcher's table: at most 0.3% of a write, not built

Status: not built, 2026-10-31. Now: the copy is gone the same day, by the slots ([the slots](#the-literal-table-from-a-sample-the-streams-into-slots-level-2-writes-14-to-18-faster-on-the-mi-9t-for-05-bytes-per-page-kept-the-sample-before-the-pass-level-3-from-the-counts-and-four-counts-not-kept)): the streams are written into the state and moved over the raw literals.

*At level 2 `code_literals()` copies the raw literals into the matcher's table, `spare`, once it is
clear they get coded, and writes the coded ones from there over the raw ones in dst. Could the copy go?
It is small: on x86-64 the calls to `memcpy()` and `memmove()`, this copy and the bitstream's move down
behind the coded literals, are 0.15% of level 2's compression; on the Mi 9T every `memcpy()` of the
kernel is 1.07% of the A55's cycles and 2.02% of the A76's at level 2, with zram's copy of each
compressed page into zsmalloc in it, so this copy of a few hundred bytes on the pages with coded
literals is a part of that, by estimate 0.3% of a write at most. And it is needed: the 8 streams start
at their offsets in dst, stream 7 at about 7/8 of the coded literals' size, which is ahead of raw
literals not read yet, so coding in place overwrites them. Coding into the matcher's table and copying
the coded literals back, shorter than the raw ones, would save about a third of the copy. Not built.*
Code: `code_literals()` in `src/seqlz_compress_literals.c`; issue #293.

**Measured**: `perf record -e cycles:u` of `seqlz-bench-seqlz-2 --decode-loop 5 --compress` on p3,
gcc 16.2.1 with the kernel's flags, Ryzen 9 7950X at 4.5 GHz: `compress_block` 82.0%, `seqlz_code_literals`
13.2%, `__memmove_avx512_unaligned_erms`, which both calls reach, 0.15%. Mi 9T, `simpleperf record -e
cpu-cycles:k` around one `zramphone` run at level 2, 20 000 pages of p2, each written 3 times and read 6
times: `memcpy` 1.07% (A55) and 2.02% (A76) of the kernel's cycles, `seqlz_code_literals` 2.34% and
2.92%; the other functions of the codec show as `$x`.

## The literal table from a sample, the streams into slots: level 2 writes 1.4% to 1.8% faster on the Mi 9T for 0.5 bytes per page, kept; the sample before the pass, level 3 from the counts and four counts not kept

Status: kept, 2026-10-31. Now: level 2's copy without the branch that prices every literal since 1 Nov ([level 2's coder](kernel.md#level-2s-coder-without-the-pricing-of-every-literal-the-stream-sizes-without-memcpy-half-the-coders-text-level-2-writes-13-faster-on-the-a76-the-same-in-the-vm-kept)). Level 3 too since 22 Dec, its table from every 11th literal ([greedy level 3](level3.md#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)).

*`code_literals()` added every literal's code length in all 8 fixed tables, `lit_cost`, one `u64` per
literal, and at level 3 counts the bytes in the same loop. On x86-64 that pass is 34% of
`code_literals()`' instructions at level 2 and `code_literals()` 15% of the compression: 5% of level 2's
compress instructions is all a cheaper pricing can win. Three forms, from #301. A sample of every k-th
literal before the pass, with an early exit where it says raw: the exact pass still runs on every coded
block, since the header needs each stream's size, so k 2 to 3 add 1.7% to 3.4% instructions and k 4
costs 5.3 bytes per page (every 4th literal is the same byte of each 4-byte field, as `pick_delta()`
learned). The sample alone picks the table well: 0.06 to 0.14 bytes per page worse. So the kept form
takes the table from a sample of the literals, writes the 8 streams into slots in the matcher's state
and takes the sizes from where they end, with no pass over every literal; a block the sample says
stays raw by 8 bytes or more is left raw without writing them. With every 5th literal that saves 1.6%
of level 2's compress instructions for 0.51 bytes per page (a margin of 16: 0.6% for 0.30; without the
exit it costs 6.8%, the streams of two thirds of the blocks written for nothing); the kept step is 7,
2.0% for 0.67 bytes, and 11 or 13 cost more bytes per instruction saved. On the Mi 9T, two copies
each, measured with every 5th, level 2
writes 0.46 µs faster on the A55 (1.4%) and 0.21 µs on the A76 (1.8%), where two copies of `main`
differ by 0.08 and 0.06; in the kernel VM 0.07 to 0.12 µs per page (1% to 1.6%) for 2.0 bytes of zram's
memory, swap-ins the same. By the hull's slopes to the right of `seqlz-2`, 6.1 and 17.9 bytes per µs on
the phone's cores and 26 in the VM, that pays on the phone and is at the line in the VM. Level 3's
fixed-table bits from the counts, the exact stream sizes only where a fixed table is taken: +3.3%
instructions, the exact sizes are the same pass again. Four counts instead of two, as zstd's
`HIST_count_parallel`: the same bytes, +0.75% instructions, and level 3 writes 0.15 µs slower on the
A76 and 0.17 on the A55, reads the same. Kept: the slots, for 4 KiB blocks below level 3; the slots do
not fit the state for 16 KiB blocks, and level 3 counts the bytes in the pass anyway.* The phone cannot tell 5 from 7: 0.4% of the instructions is about 0.05 µs on the A76. Code:
`LIT_SLOTS`, `LIT_SLOT()`, `LIT_SAMPLE_STEP`, `LIT_SAMPLE_MARGIN`, `code_literals()` and `lit_streams()`
in `src/seqlz_compress_literals.c`, branch `lit-slots`; the forms not kept as `LIT_PRE_STEP`,
`LIT_PRE_CHOICE`, `LIT_HIST_COST`, `LIT_HIST4` at `47b0a78` and the slots as a knob at `110fa61` on
branch `lit-pricing`, not merged; #301.

**Offline**, the ten samples of 20 000 pages, zsmalloc bytes per page from `seqlz-bench-seqlz-N
--no-timing`, instructions per page from `seqlz-worst --level N count`, gcc 16.2.1, x86-64, user space,
`main` at `635ba8a`. The sample before the exact pass, with the exit where the sample says raw and
no margin (`LIT_PRE_STEP`); the table from the sample with the exact pass kept (`LIT_PRE_CHOICE`):

| | level 2 bytes | level 2 compress | level 3 bytes | level 3 compress |
| --- | ---: | ---: | ---: | ---: |
| `main` | 981.22 | 62 128 | 889.93 | 96 542 |
| sample every 2nd, exit | +1.21 | +3.4% | +0.13 | +0.4% |
| every 3rd, exit | +0.42 | +1.7% | +0.10 | +0.2% |
| every 4th, exit | +5.33 | -0.1% | +0.38 | +0.1% |
| every 5th, exit | +0.87 | +0.0% | +0.26 | +0.0% |
| every 7th, exit | +1.10 | -0.5% | +0.33 | -0.0% |
| table from every 3rd, pass kept | +0.06 | | +0.04 | |
| table from every 5th, pass kept | +0.12 | | +0.04 | |
| table from every 7th, pass kept | +0.14 | | +0.08 | |

The streams into slots (`LIT_SLOTS`, the table from every 5th literal), against the same source with
the slots off, whose `lit_streams()` reports its ends and so is not the same code as `main` (61 745
instructions for the same bytes); level 3 only on blocks below 512 literals without deltas, within 0.06
bytes and 0.3%. The cleaned-up code with every 5th and the margin of 8: 981.73 bytes, 61 133 instructions
at level 2, 889.99 and 96 434 at level 3:

| | level 2 bytes | level 2 compress |
| --- | ---: | ---: |
| slots off | 981.22 | 61 745 |
| slots, no exit | +0.12 | +6.8% |
| slots, exit at a margin of 8 bytes | +0.51 | -1.0% |
| margin 16 | +0.30 | -0.6% |
| margin 32 | +0.19 | +0.5% |
| margin 64 | +0.15 | +2.3% |

The step, with the margin, on the cleaned-up code, against `main`:

| step, margin | level 2 bytes | level 2 compress |
| --- | ---: | ---: |
| 5, 8 | +0.51 | -1.6% |
| 7, 8, kept | +0.67 | -2.0% |
| 11, 16 | +0.80 | -2.4% |
| 11, 8 | +1.24 | -2.8% |
| 11, 4 | +1.56 | -3.0% |
| 13, 8 | +1.62 | -3.0% |

From 5 to 7 and to 11 with the margin of 16, each step costs 0.13 to 0.16 bytes for 0.4% of the
instructions, about 0.05 µs on the A76, worth 0.8 to 0.9 bytes by the hull's slopes; beyond that the
coarser sample misjudges more blocks at the raw exit. 11 and 13 also leave fewer of the test suite's
pages raw at level 3 than two tests expect; 7 passes them as they are.

Level 3 from the counts (`LIT_HIST_COST`): 889.87 bytes, 99 747 instructions (+3.3%). Four counts
(`LIT_HIST4`): 889.93 bytes, 97 269 (+0.75%).

Where `code_literals()`' instructions go at level 2, perf on x86-64 with `-g`, by source line:
`lit_sums()` 34%, `lit_put()` 36%, `lit_flush()` 13%; `code_literals()` is 15% of the compression,
`compress_block()` 83%.

**Kernel VM**, `tools/zram-vm/run.sh` on `5b0764a53235` with `LLVM=1`, clang 22.1.8, `MODE=swap`, 3 boots
per sample, Ryzen 9 7950X, the VM's CPU at a fixed 4.5 GHz, boost off; `VARIANTS="main=<635ba8a>
slots=.:-DLIT_SLOTS=1 slots2=.:-DLIT_SLOTS=1"` from `110fa61` with the margin at 8, `seqlz-N` that
source with the slots off (`lit_streams()` reporting its ends, not `main`'s code), `slots2` a second copy
of the slots. zram's `mem_used` per page / swap-out, one call per page / swap-in with the compressed data
flushed, µs, the mean over the boots; the last column the means over the samples and `write + 0.73 *
read`. The spread of a swap-out mean over the 3 boots is 0.10 to 0.15 µs at level 2:

| | p3 | p5 | zram0 | zram0-2026-09-24 | mean, and per page written |
| --- | --- | --- | --- | --- | --- |
| `main`, level 2 | 1035.6 / 7.370 / 3.950 | 994.7 / 7.240 / 3.830 | 1030.1 / 7.730 / 3.950 | 1261.5 / 8.500 / 4.200 | 1080.5 / 7.710 / 3.982 / 10.620 |
| slots off, level 2 | 1035.6 / 7.460 / 3.950 | 994.7 / 7.290 / 3.840 | 1030.1 / 7.770 / 3.970 | 1261.5 / 8.530 / 4.240 | 1080.5 / 7.762 / 4.000 / 10.685 |
| slots, level 2 | 1037.5 / 7.330 / 3.990 | 993.2 / 7.180 / 3.840 | 1034.2 / 7.650 / 3.960 | 1265.0 / 8.390 / 4.240 | 1082.5 / 7.638 / 4.008 / 10.560 |
| slots, second copy | 1037.5 / 7.290 / 3.980 | 993.2 / 7.140 / 3.820 | 1034.2 / 7.600 / 4.000 | 1265.0 / 8.320 / 4.230 | 1082.5 / 7.588 / 4.008 / 10.515 |
| `main`, level 3 | 906.6 / 10.610 / 4.470 | 891.9 / 10.330 / 4.290 | 982.8 / 10.890 / 4.170 | 1191.5 / 12.190 / 4.460 | 993.2 / 11.005 / 4.348 / 14.183 |
| slots, level 3 | 906.6 / 10.610 / 4.470 | 891.9 / 10.320 / 4.270 | 984.0 / 10.850 / 4.180 | 1191.9 / 12.170 / 4.460 | 993.6 / 10.988 / 4.345 / 14.160 |

**The Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, 4 rounds, the 19 775 pages of p3, NDK
r21e's clang 9, the A55 at 1.80 GHz and the A76 at 2.21 GHz, two copies of each module, `main` from
`635ba8a`. Write / warm read / cold read in µs, the mean of the two copies:

| | A55 | A76 |
| --- | --- | --- |
| `main`, level 3 | 48.68 / 16.04 / 38.54 | 18.37 / 5.98 / 9.78 |
| four counts, level 3 | 48.85 / 15.98 / 38.22 | 18.52 / 5.90 / 9.62 |
| `main`, level 2 | 32.28 / 13.26 / 32.21 | 11.82 / 4.72 / 8.21 |
| slots, margin 8, level 2 | 31.82 / 13.12 / 31.38 | 11.61 / 4.63 / 7.89 |
| slots, margin 16, level 2 | 31.86 / 13.17 / 31.15 | 11.67 / 4.68 / 8.01 |

The decoder is the same code in all three rows; its reads move by 0.1 to 0.8 µs with the module's layout.

The two copies of the same code differ by up to 0.18 µs in writes and 0.6 in the A55's cold reads.

Not measured: the slots on 16 KiB blocks, where they do not fit the state and are not built; gcc in the VM.

```sh
cmake -S . -B b -G Ninja -DSEQLZ_KERNEL_TREE=<tree> -DCMAKE_C_FLAGS="-DLIT_SLOTS=1 -DLIT_SLOTS_MARGIN=8U"
b/seqlz-bench-seqlz-2 --no-timing --corpus ~/seqlz-corpus/phone-dump/p1-sample20000   # the ten samples
b/seqlz-worst --level 2 count ~/seqlz-corpus/phone-dump/p1-sample20000.pages
tools/zram-phone/build.sh m8 <src with the defines set> out/m8; ...
BUS=1 COOL=45 ROUNDS=4 CODECS="seqlz-ma-2 seqlz-mb-2 seqlz-m8-2 seqlz-m8b-2 seqlz-m16-2 seqlz-m16b-2" \
    tools/zram-phone/run.sh ~/seqlz-corpus/phone-dump/p3-sample20000.pages out/run out/ma/seqlz_ma.ko ...
```

## A page's most frequent literals moved to a fixed table's shortest codes: 1.15% fewer bytes at level 2, writes 1.9 µs slower on the A76, not kept

Status: not kept, 2026-10-31. Now: current.

*The literal study of 21 October found that most of what a page's own literal table saves over a fixed
one is in its 1 to 3 most frequent bytes. So a new literal code, 9: one of the 8 fixed tables, with up to
3 of the page's most frequent bytes moved to its shortest codes, for 2 to 4 bytes in the header of the
pages that use it. Counted offline on the ten samples with today's tables and levels, level 2 stores
11.32 bytes per page less (1.15%, the issue's kill line was 1%), 4.6 to 6.9 on the desktop samples and
11.7 to 15.2 on the phone ones; level 3, where only pages without a table of their own take it, 2.84
(0.32%). Built, the encoder gets the same bytes: 11.28 and 2.78. But it counts every literal, finds the
3 most frequent of 256 counts, prices them and counts the stream sizes again, 11.5% more instructions
per write at level 2. In the kernel VM that is 0.69 µs per page written for 9.7 bytes, 14 bytes per µs;
on the Mi 9T 2.19 µs on the A76 and 7.54 µs on the A55 for 15.1 bytes on p3, 6.9 and 2.0 bytes per µs.
The hull to the right of `seqlz-2` has 26, 17.9 and 6.1 bytes per µs
([levels between 2 and 3](level3.md#levels-between-2-and-3-with-the-deltas-greedy-with-an-own-table-on-the-hull-in-the-vm-and-on-the-mi-9t-greedy-with-fixed-tables-2-to-8-bytes-above-it-not-built)):
the encoder would have to cost about a third of this. Not kept, and the format stays as it is.
Level 3 is worse, 2.5 bytes of zram's memory for 0.34 µs in the VM.* Code: `swap_try()`, `swap_codes()`,
`swap_sizes()` and `code_literals()` in `src/seqlz_compress_literals.c`, `read_swaps()` in
`src/seqlz_decompress_literals.c`, `SEQLZ_LIT_SWAP` in `src/seqlz_format.h`, the rule in `docs/format.md`,
both reference decoders and their tests; commit `12b40bb` on branch `hot-swap`, not merged; the offline
count `hotswap.cpp` in `~/seqlz-corpus/research/2026-10-31-tools/`; #299.

**The form.** After the stream sizes a byte `u`: the table in bits 0 to 2, `h - 1` in bits 3 and 4,
then `h` different bytes. For `i` from 0 to `h - 1`, byte `i` takes the table's `i`-th code in canonical
order and the byte that had it takes byte `i`'s code. The decoder copies the fixed table's 2 KiB decode
table into the block, as for a table of the page's own, and writes the entries of at most 6 codes again;
its loop is the same. The encoder picks `h` from 0 to 3 for the table it picks today, by the bits the moves
change, and takes it where the coded literals get smaller with it.

**Offline**, the ten samples of 20 000 pages, zsmalloc bytes per page. `hotswap.cpp` replicates
`code_literals()` and `pick_delta()` from the sequences of `seqlz_find()` and checks every page's
length against `seqlz_compress_block()`, 0 different. A: the table of today, the best `h`; B: the best
table and `h` together:

| | level 2 | level 3 |
| --- | ---: | ---: |
| today | 981.22 | 889.94 |
| A | -11.32 (-1.15%) | -2.84 (-0.32%) |
| B | -12.50 (-1.27%) | -3.06 (-0.34%) |
| pages that move bytes, A | 20.6% | 13.9% |

**Built**, gcc 16.2.1, x86-64, user space, `seqlz-worst --level N count` for instructions per page, against
`main` at `635ba8a`:

| | level 2 bytes | compress / decode | level 3 bytes | compress / decode |
| --- | ---: | ---: | ---: | ---: |
| `main` | 981.22 | 62 128 / 22 322 | 889.93 | 96 542 / 27 360 |
| moved bytes | 969.94 | 69 268 / 23 065 | 887.15 | 100 341 / 27 781 |

Of level 2's 7 140 instructions more, counting the literals and clearing the counts take 1 661, the
search for the 3 most frequent of the 256 counts 2 420, pricing, the codes and the exact stream sizes of
the pages that move bytes 3 059. Tried and not better: counting only every 8th literal, the first stream,
973.74 bytes for 67 522 instructions (a third of the gain is gone: in records of 8 bytes the first stream
sees one byte of each); every 8th literal on a diagonal, one per 8 from a stream that changes, 970.95
bytes for 70 631; the search 4 counts at a time with a test of all 4 against the third largest, the
same instructions.

**Kernel VM**, `tools/zram-vm/run.sh` on `5b0764a53235` with `LLVM=1`, clang 22.1.8, `MODE=swap`, 3 boots
per sample, Ryzen 9 7950X, the VM's CPU at a fixed 4.5 GHz, boost off; `VARIANTS="main=<635ba8a> same=."`
from `12b40bb`, `same` the control. zram's `mem_used` per page / µs per page written, `swap-out + 0.73 *
swap-in` with the compressed data flushed; the last column the means of the swap-out and swap-in:

| | p3 | p5 | zram0 | zram0-2026-09-24 | mean | swap-out / swap-in |
| --- | --- | --- | --- | --- | --- | --- |
| `main`, level 2 | 1035.6 / 9.34 | 994.7 / 9.38 | 1030.1 / 10.13 | 1261.5 / 11.62 | 1080.5 / 10.117 | 7.270 / 3.903 |
| moved bytes, level 2 | 1028.0 / 10.07 | 978.5 / 10.06 | 1020.3 / 10.73 | 1256.4 / 12.38 | 1070.8 / 10.810 | 7.925 / 3.950 |
| `same`, level 2 | 1028.0 / 10.14 | 978.5 / 10.05 | 1020.3 / 10.72 | 1256.4 / 12.39 | 1070.8 / 10.825 | 7.928 / 3.967 |
| `main`, level 3 | 906.6 / 12.83 | 891.9 / 12.72 | 982.8 / 13.33 | 1191.5 / 15.46 | 993.2 / 13.585 | 10.482 / 4.248 |
| moved bytes, level 3 | 910.5 / 13.13 | 884.7 / 13.03 | 978.5 / 13.73 | 1189.0 / 15.80 | 990.7 / 13.922 | 10.782 / 4.300 |
| `same`, level 3 | 910.5 / 13.17 | 884.7 / 13.07 | 978.5 / 13.77 | 1189.0 / 15.82 | 990.7 / 13.957 | 10.810 / 4.312 |

**The Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, `COUNTS=1`, 4 rounds, the 19 775 pages of
p3, NDK r21e's clang 9, the A55 at 1.80 GHz and the A76 at 2.21 GHz, two copies of each module, `main` from
`635ba8a`. Write / warm read / cold read in µs, the mean of the copies, and `write + 0.73 * cold read`;
bytes are the zsmalloc cost of the same pages offline:

| | bytes | A55 | A55, per page written | A76 | A76, per page written |
| --- | ---: | --- | ---: | --- | ---: |
| `main`, level 2 | 993.8 | 32.00 / 13.13 / 33.06 | 56.13 | 11.71 / 4.67 / 8.10 | 17.62 |
| moved bytes, level 2 | 978.7 | 38.40 / 13.79 / 34.62 | 63.67 | 13.63 / 4.81 / 8.47 | 19.81 |
| `main`, level 3 | 871.0 | 48.56 / 15.95 / 38.72 | 76.82 | 18.29 / 5.93 / 10.07 | 25.64 |
| moved bytes, level 3 | 868.3 | 50.90 / 16.19 / 39.89 | 80.02 | 19.07 / 5.92 / 10.15 | 26.48 |

The two copies of each differ by at most 0.18 µs in writes and 0.58 in the A55's cold reads. The
kernel's instructions per run, from `COUNTS=1`: level 2 +11.3% on both cores, level 3 +2.9%.

Not measured: the step of the issue that trains the tables with the moves in the loop, which can add bytes
but not take back the encoder's time.

```sh
# offline, the ten samples
g++ -std=c++20 -O2 -Isrc -Ibench -o hotswap ~/seqlz-corpus/research/2026-10-31-tools/hotswap.cpp \
    bench/zsmalloc_cost.cpp build/libseqlz.a
./hotswap ~/seqlz-corpus/phone-dump/p1-sample20000 ...
# the kernel VM, from a checkout of hot-swap
VARIANTS="main=<635ba8a> same=." LLVM=1 BOOTS=3 MODE=swap \
    ALGOS=lz4,seqlz-1,seqlz-2,seqlz-3,main-2,main-3,same-2,same-3 \
    tools/zram-vm/run.sh <linux tree> ~/seqlz-corpus/phone-dump/p3-sample20000 >p3.log
# the Mi 9T
tools/zram-phone/build.sh s <hot-swap's src/> out/s; ...
COUNTS=1 BUS=1 COOL=45 ROUNDS=4 CODECS="seqlz-ma-2 seqlz-mb-2 seqlz-s-2 seqlz-ss-2 seqlz-ma-3 seqlz-mb-3 \
    seqlz-s-3 seqlz-ss-3" tools/zram-phone/run.sh ~/seqlz-corpus/phone-dump/p3-sample20000.pages out/run \
    out/ma/seqlz_ma.ko out/mb/seqlz_mb.ko out/s/seqlz_s.ko out/ss/seqlz_ss.ko
```

## The bitstream copied once, behind the literals raw or coded: writes up to 0.3 µs slower in the VM and 0.8 µs on the A55, not kept

Status: not kept, 2026-10-09. Now: copied once since 1 Jan 2027, as the literals are coded before the bitstream moves ([XOR deltas at level 2](#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).

*On a page with coded literals the bitstream is copied twice: from the back of the buffer to right
behind the raw literals, the right way round, and then down behind the coded ones. Built: the coded
literals first, then the bitstream copied once, to where they end. The same bytes, and by estimate
0.01 to 0.02 µs less per page on the PC. Measured, the writes got slower instead, `seqlz-fast` too,
which codes no literals: gcc gave the matcher in `seqlz_compress()` other registers and other padding
before its loops.* Code: the branch `seqlz-bitstream-once`, after
[Coded literals from the matcher's table](#coded-literals-from-the-matchers-table-a-buffer-of-one-page-costs-01-to-05-instead-of-16-to-29-kept).

**What it would save.** `encoder_finish()` split in two: `encoder_end()` writes the last bits and the
u16, `encoder_place()` copies the bitstream from the back of the buffer to a given place. In between,
`code_literals()` codes the literals and returns where they end, and `compress_page()` went into
`seqlz_compress()`. The bitstream on the pages with coded literals, 20 000-page samples:

| dump | pages with coded literals | bitstream on those |
| --- | ---: | ---: |
| first desktop dump | 31% | 441 B |
| dump of 24th September | 47% | 575 B |
| phone, second dump | 24% | 377 B |

That is one copy of 400 to 600 bytes on a third of the pages, a few tens of ns each on the PC.

**Kernel VM**, `tools/zram-vm/run.sh` at `986c24e0fe44`, gcc 16.2.1, `MODE=swap`, the backend's
prefetch, 20 000 pages per dump, CPU 2 at a fixed 4.5 GHz, boost off. Per dump `main`, this, this,
`main`, each a kernel with 3 boots, so 6 boots per side. Swap-out means in µs, `main` / this:

| dump | `seqlz-fast-lit` | `seqlz-fast` | `lz4` |
| --- | --- | --- | --- |
| first desktop dump | 7.477 / 7.643 | 6.908 / 7.057 | 6.499 / 6.535 |
| dump of 24th September | 8.251 / 8.571 | 7.512 / 7.720 | 7.167 / 7.139 |
| phone, second dump | 6.702 / 6.704 | 6.220 / 6.331 | 5.967 / 5.902 |

`mm_stat` has the same bytes, and the swap-ins move by 0.05 µs at most. A small program of mine ran on
another core for a few seconds during one of the change's kernels on the first dump; `lz4` there is
0.04 µs slower, on the other two dumps it is faster.

**The Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, the second phone dump, 19 752 pages, functions
aligned to 64 bytes, two copies of `main` and the change, 3 rounds, write means in µs:

| | `main`, copy A | `main`, copy B | this |
| --- | ---: | ---: | ---: |
| A55, `seqlz-fast` | 29.36 | 29.29 | 30.12 |
| A55, `seqlz-fast-lit` | 32.20 | 32.23 | 32.98 |
| A76, `seqlz-fast` | 11.26 | 11.27 | 11.45 |
| A76, `seqlz-fast-lit` | 12.23 | 12.26 | 12.43 |

The two copies of `main` are within 0.07 µs, the change is 0.8 µs slower on the A55 and 0.2 µs on the
A76, in both codecs. With gcc and the kernel's flags, `seqlz_compress()` of the change has about 10
instructions fewer around the matcher's loop, with other registers and other nops before the loops;
which of that costs the time is not measured. A copy that saves 0.01 to 0.02 µs does not pay for any
of it, so the order stays: the raw page first, then the coded literals over it.

Not built, for the same reason: coding the literals into the matcher's table and copying them back,
instead of copying the raw literals there. That copies the coded literals instead of the raw ones,
215 to 392 bytes less on the pages with coded literals, about half of what the single copy of the
bitstream saves.

## Pages without matches but with literals that code well: coded now

Status: fixed, 2026-09-25. Now: since 1 Jan 2027 a page with more than 3824 literals is coded as one run of literals ([XOR deltas at level 2](#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)). Literal placement rewritten by "The compressor into a buffer of any size" and "Coded literals from the matcher's table".

`seqlz_compress_coded()` coded the literals only if the page with raw literals fitted into the first page
of dst next to the bitstream parked behind it; pages of about a page of raw literals stayed raw, also
where their literals code well, and zram stored them raw, 4096 bytes. Now such a page moves its literals
and bitstream to the end of dst in one piece, the coded literals are written from the front, and where
the literals stay raw the piece moves back. The compressor now writes the same bytes as
`seqlz_encode_coded()` for every page of both dumps; before, it differed on 50 and 192 of 20 000.

Zsmalloc cost in the model, 20 000 pages per dump: 24.09% to 24.04% and 31.15% to 30.98%, 2.1 and 6.9
bytes per page, 826 and 715 bytes per page that changes, 0.25% and 0.96% of the pages. In the kernel VM,
one boot per dump: 46 and 170 fewer pages stored raw (418 to 372, 737 to 567), the compressed data 43
and 147 KB smaller; the memory zsmalloc uses 1331.8 to 1324.0 bytes per page on the second dump, on the
first the same within one zspage (1035.3 against 1035.5). In loops over 2000 pages the compressor needs
220 to 370 cycles more per page, 1%, the decoder the same within the noise.

Tests: pages drawn as table 0 codes them, almost without repeats, are coded and below
`huge_class_size`; random pages stay raw and whole. Mutations, each caught: the old limit (all 50 pages
raw, above 3625 bytes), no move back where the literals stay raw (the random page does not decode).

## The literal coding thresholds per level, 35 bytes at level 2, 19 at level 3, own tables from 32: 3.3 and 4.9 bytes per page less, kept

Status: kept, 2026-10-31. Now: one threshold, 35 bytes, and the sample alone decides, since 1 Jan 2027 ([one level](format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)). Before: current; 1/32 instead of 1/16 of the literals measured on 1 Jan 2027, not kept ([the decoder](decoder.md#the-decoder-checks-its-room-for-two-sequences-at-once-and-prefetches-in-steps-the-swap-cost-23-lower-in-the-vm-and-53-to-57-on-the-mi-9t-the-same-format-kept)); level 3's estimate before the own table asks for 80 bytes since 20 Dec ([own table from 1280 literals](level3.md#level-3s-own-table-from-1280-literals-its-deltas-priced-on-every-29th-59-less-time-per-page-in-the-vm-for-11-more-memory-kept)); level 2 from 19 measured in the VM and on the Mi 9T on 31 October, [levels between 2 and 3](level3.md#levels-between-2-and-3-with-the-deltas-greedy-with-an-own-table-on-the-hull-in-the-vm-and-on-the-mi-9t-greedy-with-fixed-tables-2-to-8-bytes-above-it-not-built): 2.93 bytes per page against 35, for 0.04 to 0.72 µs, not taken.

*The encoder codes a block's literals only where that saves 1/16 of them plus `SEQLZ_LIT_CODED_MIN`
bytes, 51 since 5 October, chosen for level 2's reads on the A55 from 19, 51 and 115, and level 3 took it
as it was; level 3's own table had to save 16 bytes, from before level 3. Now level 2 takes 35, level 3
19 (`SEQLZ_LIT_CODED_MIN_OWN`), and an own table has to save 32 (`OWN_SAVES_MIN`). On the ten samples
level 2 stores 3.27 bytes per page less (-0.33%), level 3 4.92 less (-0.55%). On the Mi 9T, two copies
each against two of `main`: level 2 the same time on the A76, writes 0.12 µs slower on the A55; level 3
writes 0.07 to 0.14 µs faster, warm reads 0.13 µs slower on the A76 and 0.25 µs on the A55. That is
about 9 bytes per µs on the A55 with cold reads, more on the A76, where earlier choices for level 3 bought bytes at 22
and gave them up at 1.2 to 1.8 bytes per µs. The own table's 32 alone gives up 1.07 bytes per page and
makes level 3's writes 0.19 µs faster on the A76 and 0.47 µs on the A55, 5.8 bytes per µs: with one rate
between those, both changes pay.* Code: `SEQLZ_LIT_CODED_MIN`, `SEQLZ_LIT_CODED_MIN_OWN` in
`src/seqlz_internal.h`, `OWN_SAVES_MIN`, `code_literals()` and `own_code()` in
`src/seqlz_compress_literals.c`, which take the minimum as an argument; the rule in `docs/format.md`;
branch `coding-thresholds`.

**Offline**, the ten samples of 20 000 pages, zsmalloc memory per page from `seqlz-bench-seqlz-N
--no-timing`, instructions per page from `seqlz-worst --level N count`, gcc 16.2.1, x86-64, user space,
against `7cf4faa` (`DELTA_STEP` 11); each change alone, then all three. The other changes of this round,
none kept, are in [six more encoder changes](level3.md#six-more-encoder-changes-for-level-3-a-gate-before-the-pricing-more-inserts-a-second-lazy-step-seqlz_lazy_len-the-own-tables-estimate-8192-hash-slots-none-kept):

| change | level 2 bytes | level 2 compress / decode | level 3 bytes | level 3 compress / decode |
| --- | ---: | ---: | ---: | ---: |
| `7cf4faa` | 984.48 | 61 752 / 22 019 | 894.86 | 96 444 / 26 570 |
| level 2 from 43 | -1.73 | +0.30% / +0.68% | | |
| level 2 from 35 | -3.27 | +0.61% / +1.37% | | |
| level 2 from 19 | -6.20 * | | | |
| level 3 from 35 | | | -3.18 | +0.44% / +1.91% |
| level 3 from 19 | | | -5.96 | +0.90% / +4.08% |
| own table from 8 | | | -0.29 | +0.36% / +0.59% |
| own table from 32 | | | +1.07 | -0.75% / -1.10% |
| 35, 19 and 32, kept | -3.27 | +0.61% / +1.37% | -4.92 | +0.10% / +2.96% |

\* on `main` before `DELTA_STEP` 11, level 2 is the same there. The kept change saves 3.28 bytes per page
on the phone samples and 3.24 on the desktop ones at level 2, 5.36 and 3.90 at level 3.

**The Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, 4 rounds, 20 000 pages of the second
phone dump, NDK r21e's clang 9, the A55 at 1.80 GHz and the A76 at 2.21 GHz, each codec alone in its
process, in turns. First the choices, `main` (`7cf4faa`) as `a` and `a2`, `x` level 2 from 35 and level 3
from 19, `y` 43 and 35, `z` the own table from 32; write / warm read / cold read in µs:

| | A55, level 2 | A76, level 2 | A55, level 3 | A76, level 3 |
| --- | --- | --- | --- | --- |
| `a` | 31.59 / 13.00 / 32.13 | 11.75 / 4.57 / 8.24 | 48.51 / 15.25 / 37.08 | 18.45 / 5.53 / 9.88 |
| `a2` | 31.66 / 13.10 / 32.84 | 11.68 / 4.59 / 8.40 | 48.38 / 15.35 / 37.50 | 18.40 / 5.56 / 9.39 |
| `x` | 31.84 / 13.10 / 32.76 | 11.75 / 4.62 / 8.06 | 48.87 / 15.66 / 38.42 | 18.60 / 5.76 / 9.63 |
| `y` | 31.66 / 13.07 / 32.20 | 11.75 / 4.63 / 8.16 | 48.81 / 15.44 / 37.67 | 18.55 / 5.65 / 9.68 |
| `z` | | | 47.98 / 15.26 / 38.16 | 18.24 / 5.54 / 9.74 |

Then the kept change twice, `f` and `f2`, against `main` twice, a new session of the same setup:

| | A55, level 2 | A76, level 2 | A55, level 3 | A76, level 3 |
| --- | --- | --- | --- | --- |
| `a` | 31.64 / 13.07 / 32.04 | 11.78 / 4.60 / 8.47 | 48.37 / 15.37 / 37.53 | 18.48 / 5.61 / 9.78 |
| `a2` | 31.58 / 13.04 / 31.74 | 11.79 / 4.61 / 8.16 | 48.56 / 15.17 / 36.78 | 18.47 / 5.59 / 9.71 |
| `f` | 31.78 / 13.08 / 32.21 | 11.69 / 4.65 / 8.40 | 48.33 / 15.57 / 38.29 | 18.34 / 5.75 / 9.87 |
| `f2` | 31.67 / 13.11 / 32.71 | 11.75 / 4.62 / 8.19 | 48.32 / 15.47 / 37.84 | 18.48 / 5.71 / 9.67 |

The means of `f` and `f2` against those of `a` and `a2`: level 2 +0.12 / +0.04 / +0.57 µs on the A55,
-0.07 / +0.03 / -0.02 on the A76; level 3 -0.14 / +0.25 / +0.91 on the A55, -0.07 / +0.13 / +0.02 on
the A76. Two copies of the same code differ by up to 0.19 µs in writes, 0.20 in warm reads and 0.75 in the
A55's cold reads, so of these only level 3's warm reads are clearly outside, the A55's level 2 writes at the edge.

Not measured: the kernel VM; level 2 from 19 on the phone; a minimum per device through zram's level
parameter.

```sh
tools/zram-phone/build.sh a <main's src/> out/a; ...   # x, y, z: the constants changed in a copy
BUS=1 COOL=45 ROUNDS=4 CODECS="seqlz-a-2 seqlz-a2-2 seqlz-x-2 seqlz-y-2 seqlz-a-3 seqlz-a2-3 seqlz-x-3 \
    seqlz-y-3 seqlz-z-3 seqlz-w-3" tools/zram-phone/run.sh ~/seqlz-corpus/phone-dump/p2-sample20000.pages \
    out/run out/a/seqlz_a.ko out/a2/seqlz_a2.ko out/x/seqlz_x.ko out/y/seqlz_y.ko out/z/seqlz_z.ko out/w/seqlz_w.ko
```

## Level 2's streams without the test for room, one bit count per stream, 5 literals per flush: level 2 writes 0.7% and 1.1% faster on the Mi 9T, level 3 0.6% and 1.0%, kept; the bit reader's refill inlined and a matcher on a pointer not kept

Status: kept, 2026-11-10. Now: current.

*Does the compiler's arm64 code of level 2's hot loops still hold instructions that the source can
drop? In `lit_streams()` yes: clang 9 ran 195 instructions per 16 literals, with stack spills, the
table's address built again in every pass, and in `lit_flush()` a test for 8 bytes of room that never
fails for `code_sampled()`, whose slots always have it (`LIT_SLOT`). Three changes: a constant `slots`
drops the test there, `cnt` and `sum` are one count, `bits`, and a stream is flushed after 5 literals,
not 4 (`LIT_FLUSH_RUN`, 7 + 50 bits fit the accumulator). The same bytes. On the Mi 9T level 2 writes
0.08 µs faster on the A76 (0.7%) and 0.33 µs on the A55 (1.1%), level 3 0.11 and 0.47 µs (0.6% and
1.0%), with about 3400 and 2600 kernel instructions per page fewer; the reads move within the copies.
Kept. Two more candidates were not: the bit reader's refill kept in line, which clang 21 and 22 leave
out of line in `seqlz_decompress()`, takes 3.6% to 4.5% of level 2's decode instructions with clang 22
on x86-64 and reads slower on the phone with both compilers; a matcher loop on a moving pointer
compiles to worse code with clang 22.* Code: `lit_put()`, `lit_flush()`, `lit_streams()`,
`LIT_FLUSH_RUN` in `src/seqlz_compress_literals.c`; branch `lit-streams-slots`. Not kept, not
committed: `seqlz_br_refill()` as `__always_inline`, and its byte loop as a `noinline` function that
takes and returns the reader by value; `seqlz_match_block()` with `ip` in place of `pos`.

**Setup.** Base: `main` at `42cc072`. Mi 9T: `tools/zram-phone/run.sh` with `BUS=1 COOL=45 ROUNDS=4
COUNTS=1`, p3, modules of NDK r21e's clang 9 at -O3, two copies of each build. User space on the Mi
9T: `seqlz-bench-interleaved --decode-loop 3` of NDK r30's clang 21 with `SEQLZ_ALIGN_FUNCTIONS`, as
root, cpu7 at 2208 MHz and cpu2 at 1805 MHz, each build in its own process, 4 rounds, p3; these runs
are from before #340, base `6f33d12`, with the same change. Instructions on x86-64: `seqlz-worst
--level N count`, p3, gcc 16.2.1 and clang 22.1.8, Ryzen 9 7950X. The kernel copy's code:
`tools/samecode/samecode.sh`.

Mi 9T, zram in its kernel, µs per page written, the two copies of each build:

| | A76 level 2 | A55 level 2 | A76 level 3 | A55 level 3 |
| --- | ---: | ---: | ---: | ---: |
| `main` | 11.32 / 11.33 | 31.12 / 31.05 | 18.28 / 18.22 | 48.60 / 48.53 |
| kept | 11.22 / 11.26 | 30.72 / 30.78 | 18.08 / 18.19 | 48.03 / 48.16 |

Kernel instructions per page, level 2: A76 402 146 / 402 153 to 398 738 / 398 727, A55 403 767 /
403 899 to 400 352 / 400 348. Level 3: A76 588 123 / 588 100 to 585 524 / 585 538. Warm reads, level
2, A76 4.55 / 4.63 against 4.58 / 4.61, A55 13.18 / 13.15 against 13.16 / 13.18. On the A76 level 3's
two copies of the change differ by 0.11 µs, as much as its gain.

The three parts, on the base of before #340, one module each but for `main` and the first: `slots`
and `bits` with 4 literals per flush A76 11.25 / 11.23 against `main`'s 11.35 / 11.37 and A55 30.96 /
30.96 against 30.99 / 31.08, 2700 instructions fewer; with 5 per flush 11.24 and 30.79, 3500 fewer.
clang 9's loop: 195 instructions per 16 literals, 138 with `slots` and `bits`.

User space on the Mi 9T, clang 21, level 2, ns per page, mean of 4 rounds:

| | A76 compress | A55 compress | A76 decode | A55 decode |
| --- | ---: | ---: | ---: | ---: |
| base | 9079 | 25 292 | 3308 | 9184 |
| kept | 8912 | 24 539 | 3305 | 9189 |
| `seqlz_br_refill()` `__always_inline` | 9070 | 25 296 | 3353 | 9442 |

The rounds of base and kept do not overlap for the compression, nor those of base and the inlined
refill for the decode; level 1 decodes in 2756 against 2794 ns on the A76 and 7492 against 7721 on the
A55. The refill's byte loop as a function by value, in a run of 3 rounds with the kept change: A76
decode 3296 to 3369 ns, A55 9184 to 9323. In the phone's kernel, clang 9, which has the refill in line
already, that function made warm reads slower at every level: level 2 A55 13.21 / 13.07 to 13.35 /
13.36, A76 4.58 / 4.53 to 4.61 / 4.63, with 7800 instructions per page more.

x86-64, instructions per page, p3:

| | gcc level 2 | gcc level 3 | clang level 2 | clang level 3 |
| --- | ---: | ---: | ---: | ---: |
| compress, `main` | 59 795.4 | 97 368.1 | 51 430.7 | 94 964.9 |
| compress, kept | 58 974.3 | 97 030.9 | 50 993.2 | 94 147.5 |
| decode, base | 21 458.5 | 29 045.7 | 22 355.2 | 28 638.1 |
| decode, refill `__always_inline` | 21 817.2 | 29 339.6 | 21 555.2 | 28 387.4 |
| decode, refill's loop by value | 21 297.0 | 29 213.4 | 21 343.7 | 28 447.3 |

The decode rows are on base `6f33d12`. samecode there, the refill `__always_inline`: clang's
`seqlz_br_refill` is in the old kernel copy only, on x86-64 and arm64, and gcc's `seqlz_decompress`
differs too. So fewer instructions with clang on x86-64 and slower reads on both cores of the phone:
the refill out of line is what the A55 and the A76 read faster with.

The matcher: clang 9 runs 18 instructions per position without a match and clang 22 17, 3 of them
moves and adds between registers and 1 an `and` of the hash that an index register would not need. With `ip` for
`src + pos` and the loop over the positions as an inner loop, the same bytes, clang 22 keeps `pos` and
adds a `cset` and a `csel` for the loop's two ends. Not timed. Also seen and left: clang 9 decodes a
literal in 7 instructions where clang 22 takes 5 (the same `and`, and an index for the output), a
matter of that compiler only.

Not measured: the kernel VM; the kept change in user space on the base of today; the parts apart with
clang 21; the pointer `l` in `lit_streams()` apart from `slots` and `bits`.

## Six encoder and decoder changes with the same bytes, found by arm64 instruction counts: 1.5% less time per page at level 2 in the VM, 0.8% at level 1, kept; ten more not kept

Status: kept, 2026-12-20. Now: current; `pos` as `unsigned long` measured again 21 Dec, clang -1058 at level 3, gcc levels 1 and 2 +9.4%, not kept ([level 3 faster](level3.md#level-3-faster-its-deltas-priced-per-record-one-load-less-after-a-match-level-3-writes-23-faster-on-the-mi-9ts-a55-kept-4-positions-from-two-loads-and-ten-more-not-kept)).

*Where do the levels still run instructions that the source can drop, on arm64 with clang, the
phones' compiler? Counted per page under `qemu-aarch64`, six changes keep the bytes of every level
and drop instructions: the literal decoder's 8 streams in variables instead of arrays (decode -1.3% at
level 2), `code_sampled()` over whole runs of `LIT_COST_RUN` (compress -2.7% at level 2), level 3's
lazy step testing the byte at `best` first, its step back testing the first byte before the loop,
`lit_sums()` adding the last literals to their lanes directly (together -3.3% at level 3), and the
token's encode table with the escape's code in the entry of a token without a code, so that
`token_code()` is one load (-3.5% at level 1, -3.1% at level 2, +6 KiB of rodata). Kernel VM, four
samples: level 1 0.07 µs less per page written (-0.8%), level 2 0.16 µs (-1.5%), every sample faster,
a control copy of `main` within 0.02. In the Mi 9T's kernel, NDK r21e's clang 9, the A76 writes 0.17
and 0.21 µs faster at levels 1 and 2 but reads 0.09 and 0.11 µs slower warm, beyond its control copy,
so 0.7% and 0.9% less in all; on the A55 both levels stay within the control copy. Kept: the VM's gain
at the same bytes, with an open question on the A76's reads. Ten more candidates were not, among them two that
were in the first measurements: `encode_seq()` flushing only between two length values (no fewer
instructions on arm64 at levels 1 and 2, 1.0% at level 3, for an invariant on the accumulator's bits
that only a comment keeps), and the literal decoder's full rounds without the end check where none can
fail (decode -0.9% at level 2 for a second, unchecked path in the decoder).* Code: `p0` to `p7` in
`seqlz_decode_literals()` (`src/seqlz_decompress_literals.c`); `code_sampled()`, `lit_sums()`
(`src/seqlz_compress_literals.c`); `seqlz_lazy()`, the step back in `seqlz_match_block()`
(`src/seqlz_match.h`); `build_token()` (`src/seqlz_codes.c`), `token_code()` (`src/seqlz_encoder.h`),
`TOK_ENC_LEN_AT` (`src/seqlz_tables.h`); branch `swarm-combined`. Not kept, not committed: patches in
the research tools of 20 Dec.

**Setup.** Base: `main` at `6f8855c`. Instructions on arm64: clang, the codec freestanding with the
kernel's flags, `qemu-aarch64 -one-insn-per-tb -d exec,nochain`, 500 pages, 50 of each of the ten
samples. x86-64: `seqlz-worst count`, gcc 16.2.1, the ten samples. Kernel VM and Mi 9T as in [level
3's own table from 1280 literals](level3.md#level-3s-own-table-from-1280-literals-its-deltas-priced-on-every-29th-59-less-time-per-page-in-the-vm-for-11-more-memory-kept),
the branch with all seven commits against `main` and a control copy of `main`, in the same boots.
User space on the Mi 9T: a freestanding harness, the counter `cntvct_el0`, the compressed page
prefetched before each decode, 20 000 pages, cpu7 at 2208 MHz and cpu2 at 1805 MHz, 5 rounds, the
order of the builds turned per round.

Instructions per page, compress / decode, the commits in order:

| | arm64 level 1 | arm64 level 2 | arm64 level 3 | x86-64 level 1 | x86-64 level 2 | x86-64 level 3 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `main` | 39 624 / 16 036 | 45 691 / 20 254 | 79 317 / 24 532 | 53 061 / 17 612 | 59 874 / 22 247 | 90 393 / 27 571 |
| decoder's streams in variables | | 45 691 / 19 999 | 79 317 / 24 204 | | 59 874 / 21 222 | 90 393 / 26 188 |
| `code_sampled()` in runs | | 44 443 | 79 243 | | 59 329 | 90 354 |
| lazy step, byte at `best` | | | 78 366 | | | 89 613 |
| step back, first byte | | | 77 855 | | | 88 943 |
| `lit_sums()` tail | | | 76 604 | | | 88 474 |
| token table, escape in the entry | 38 242 | 43 061 | 75 302 | 51 659 | 57 928 | 87 146 |

Kernel VM, mean of the four samples, µs per page:

| | level 1 | level 2 | level 3 |
| --- | ---: | ---: | ---: |
| `main`, `write + 0.73 * flushed read` | 9.50 | 10.14 | 13.51 |
| kept, the same | 9.43 | 9.98 | 12.49 |
| swap-out | -0.10 | -0.14 | -0.94 |
| flushed swap-in | +0.03 | -0.03 | -0.12 |
| the four samples | -0.04, -0.04, -0.12, -0.09 | -0.13, -0.11, -0.18, -0.20 | -0.89, -0.93, -1.03, -1.24 |
| control copy of `main` | -0.02 to +0.02 | -0.01 to +0.03 | -0.02 to +0.01 |

Level 3's column has the own-table change too, 1.08% more zsmalloc memory; levels 1 and 2 the same
bytes. Level 1's flushed swap-in +0.03 µs is inside the control's +0.02.

Mi 9T, zram in its kernel, µs per page, the branch with all seven commits against `main`:

| | A76 write | A76 warm read | A55 write | A55 warm read |
| --- | ---: | ---: | ---: | ---: |
| level 1, `main` / kept | 10.88 / 10.71 | 4.07 / 4.16 | 28.40 / 28.64 | 11.91 / 12.00 |
| level 2, `main` / kept | 11.71 / 11.50 | 4.75 / 4.86 | 31.13 / 31.18 | 13.44 / 13.49 |
| level 3, `main` / kept | 17.70 / 16.05 | 5.55 / 5.54 | 47.03 / 41.99 | 15.27 / 15.10 |
| control copy of `main`, levels 1 to 3 | +0.04 / +0.05 / +0.06 | +0.04 / -0.01 / +0.09 | +0.23 / +0.12 / -0.08 | -0.03 / -0.01 / -0.02 |

The A76's warm reads at level 1 were 0.09 µs slower in a run before too, where the branch had two more
commits; level 1's decoder is the same code in both. Cold reads spread by up to 0.6 µs between `main`
and its copy and are not used.

Not kept, with what they did:

- `encode_seq()`: one 16-byte literal copy where `ll` fits, a flush only between two length values,
  `encoder_finish()` in line. x86-64 level 1 -2.6%; arm64 level 1 and 2 the same, level 3 -1.0%.
  In the kernel VM with it and the next one: level 1 -0.02, level 2 -0.08 µs, less than without both.
- The literal decoder's full rounds without the end check where the input has room for all of them:
  decode -0.9% at level 2, -0.9% at level 3 on arm64. A second path in the decoder without the check.
- The offset class from a table: +4 KiB of rodata, on the Mi 9T in user space 0.15 to 0.18 µs per
  page less on the A76; not measured in a kernel.
- `pos` as `size_t` in the matcher: on the Mi 9T 0.09 to 0.19 µs less on the A76, x86-64 level 1 +1600
  instructions.
- The matcher's loop without a match as a do/while: x86-64 -6600, arm64 +2200 instructions per page.
- An unconditional 32-byte match copy in the decoder: 16 fewer branch misses per page on x86-64,
  A55 reads 0.4 µs slower, the A76 the same.
- Two ways per hash bucket at level 3: -1.5 bytes per page for +23 000 compress instructions.
- `SEQLZ_LAZY_LEN` 12 with the byte test: fewer instructions on x86-64, more on arm64.
- Offset-class rules for 4-byte matches at levels 1 and 2: +3300 compress instructions for a branch
  that rarely fires.
- `pick_delta()` with its guards split: +700 to +1170 arm64 instructions; a sample before the own
  table: +1900, no block skipped.

x86-64 counts were a poor guide for arm64 here: the matcher's do/while and `SEQLZ_LAZY_LEN` 12 were
faster on one and slower on the other.

Not measured: the six apart in the VM or in the phone's kernel; why the A76 reads slower at levels 1
and 2 in its kernel; the offset class table in a kernel.

## Level 2's literals coded where they save 1/6, sampled on every 13th: 2.7% less time per page in the VM for 2.9% more memory, not kept

Status: not kept, 2026-12-20. Now: current.

*Level 2 codes a block's literals with a fixed table where the sample of every 7th literal says that
saves 1/16 of them and `SEQLZ_LIT_CODED_MIN` more. With 1/6 instead, a sample of every 13th and no
margin, fewer blocks get coded literals and fewer pay for the pricing. Ten samples: level 2 976.6
instead of 945.8 bytes per page (+3.3%), 5.3% fewer compress and 8.2% fewer decode instructions on
x86-64. Kernel VM, four samples: 0.27 µs less per page written (-2.7%) for 2.9% more zsmalloc memory,
20.6 bytes per page below the line between levels 1 and 2. In the Mi 9T's kernel 4.2% less on the A76
and 4.1% on the A55. Not kept: level 2 is zram's default, and 2.9% more memory there moves it away
from `zstd` 3's ratio, the other half of the goal. On the hull it is a point of its own, a decision
for a level between 1 and 2, not for level 2.* Code: `LIT2_GATE_DIV`, `LIT2_SAMPLE_STEP`,
`LIT2_SAMPLE_MARGIN`, `code_sampled_l2()` in a copy of `src/seqlz_compress_literals.c`, not committed.

**Setup.** As in [level 3's own table from 1280 literals](level3.md#level-3s-own-table-from-1280-literals-its-deltas-priced-on-every-29th-59-less-time-per-page-in-the-vm-for-11-more-memory-kept), the
same boots and phone runs; the base had the encoder changes of the branch below it.

| level 2 | ten samples, bytes per page | x86-64 compress / decode | VM `write + 0.73 * flushed read` | VM zsmalloc |
| --- | ---: | ---: | ---: | ---: |
| before | 945.80 | 56 521 / 20 994 | 10.07 µs | 1082.9 |
| 1/6, every 13th | 976.58 | 53 497 / 19 270 | 9.80 µs | 1114.5 |

The VM's four samples: -0.38, -0.28, -0.18, -0.26 µs; a control copy of `main` in the same boots moved
by 0.00 to +0.06. Mi 9T, zram in its kernel, level 2: A76 write -0.37 µs, warm read -0.35; A55 write
-1.15, warm read -0.68.

Not measured: 1/6 alone and the step alone; other divisors with the step of 13.

## Per page: its own literal table and one of 4 token tables, measured, not kept

Status: not kept, 2026-09-25. Now: Own table kept at level 3, 15 Oct: "Level 3, a lazy matcher"; earlier "A literal table of the page's own at levels 3 and 4" (9 Oct) not kept. C5 priced since #203.

*Built in #43, cut down in #44 (closed without merging), reverted in #45.* Both ways make the writes too
slow for what they save: with both ideas 43% slower for 2.6% and 6.6% less memory, with the own table and
a check only 13% and 15% slower, but for 0.3% on the first dump and 4.6% on the second, and a machine
cannot tell in advance which kind of pages it has. The score of `plan.md` §1.1 has both on its hull for
some exchange rate; writes also stall programs in direct reclaim, which the score does not see, and
weighted that way neither pays. `seqlz-fast-lit` stays with one of 8 fixed literal tables per page and
one token table.

In #44, without the token tables and with the check below, in the kernel VM, one boot per dump,
against the same code without own tables:

| | bytes per page | write | cold read | us per page written |
| --- | --- | --- | --- | --- |
| `lzo-rle` | 1361.1 / 1678.5 | 5.13 / 5.69 | 2.74 / 2.86 | 6.06 / 6.66 |
| `seqlz-fast-lit`, fixed tables only | 1035.3 / 1331.8 | 6.82 / 7.54 | 2.88 / 3.06 | 7.80 / 8.58 |
| `seqlz-fast-lit`, own tables with the check (#44) | 1032.6 / 1271.2 | 7.70 / 8.65 | 2.84 / 3.13 | 8.66 / 9.72 |
| `zstd` 3 | 1012.3 / 1197.5 | 13.45 / 14.27 | 5.27 / 5.58 | 15.24 / 16.17 |

The writes are 13% and 15% slower, the pages 2.7 and 60.6 bytes smaller, 0.3% and 4.6%: 53 bytes per us
on the second dump, 3 on the first. The own table is for pages like the second dump's.

**The check of #44.** In #43 every page with 256 literals and more built the whole table, and most did
not use it. In #44 bank 0 of the histogram, every 4th literal, comes first, and Shannon's lengths of that sample
with 64 bytes for the lengths, about what they take, give an estimate of the page with its own table.
Only if that is in a smaller class of 16 bytes, zsmalloc's step at these sizes, than the page with the
fixed table, the rest of the histogram and the table follow; the final choice is the same rule with the
exact sizes. Compress cycles per page in the loop over 2000 pages, second dump / first dump, and
what the model loses against no check:

| | cycles more than without own tables | bytes per page more |
| --- | --- | --- |
| no check | 7500 / 6700 | |
| saves 16 bytes with 40 bytes for the lengths | 6500 / 5300 | 2.2 / 2.0 |
| ... with 64 bytes | 4800 / 3800 | 3.7 / 3.8 |
| ... with 96 bytes | 4200 / 3000 | 5.4 / 6.5 |
| smaller class with 64 bytes (#44) | 5500 / 3800 | 3.2 / 3.2 |
| ... with 80 bytes | 4400 / 3600 | 4.1 / 4.7 |

The token tables would need a stream of their own to be chosen without a second pass, which changes the
format and gives the decoder a second bit reader; not tried.

**Before #44**, in #43, `seqlz-fast-lit` gave a page its own literal table where that saves 16 bytes, and coded its tokens with
the one of 4 token tables that codes them in the fewest bits. Both were rejected before for the old
bars: the own table for its cold read p99 (#37), the token tables because the encoder has to know all
tokens first, which cost the p99 of the writes. By the score of `plan.md` §1.1 both pay. In the kernel
the page gets 2.6% and 6.6% smaller, 26.7 and 87.4 bytes, for 3.0 and 3.4 us more per page written;
on the first dump that is less memory than `zstd` 3.

Kernel VM, 20 000 pages per dump, one boot per dump, means over the pages, first dump / second dump:

| | bytes per page | write | cold read | us per page written |
| --- | --- | --- | --- | --- |
| `lzo-rle` | 1361.1 / 1678.5 | 5.17 / 5.79 | 2.80 / 2.84 | 6.12 / 6.75 |
| `seqlz-fast-lit` before | 1035.3 / 1331.8 | 6.89 / 7.65 | 2.87 / 3.03 | 7.86 / 8.68 |
| own literal tables | 1031.8 / 1274.5 | 8.08 / 8.99 | 2.89 / 3.14 | 9.06 / 10.06 |
| 4 token tables | 1027.5 / 1299.3 | 8.61 / 9.62 | 2.77 / 2.93 | 9.55 / 10.62 |
| both (#43) | 1008.6 / 1244.4 | 9.87 / 11.02 | 2.85 / 3.09 | 10.84 / 12.08 |
| `zstd` 3 | 1012.3 / 1197.5 | 13.64 / 14.57 | 5.34 / 5.65 | 15.45 / 16.49 |

Over both dumps: the own tables 30.4 bytes for 1.29 us, 24 bytes per us; the token tables on top of them
26.7 bytes for 1.9 us, 14; from there to `zstd` 3 21.6 bytes for 4.5 us, 4.8. On the first dump the own
tables alone save 3.5 bytes in the kernel against 14.3 in the model: most savings stay within their
zsmalloc class, both together push more pages into a smaller one, 26.7 against 3.5 + 7.8. The cold
reads stay as they were. Per-CPU memory does not grow: the encoder's work for the own table, and before
that the sequences for the choice of the token table, live in the decoder's scratch, which zram's stream
uses only for decompression; `seqlz-fast-lit`'s context stays 15 664 bytes, below C5's 16 416.

**The own table** is the format of #37: the lengths of all 256 bytes behind the header, coded by the
length the page's fixed table gives the byte, in 4 streams. The encoder with #37's heap Huffman cost
37 000 cycles more per page. Now: a histogram in 4 banks; Shannon's lengths, ceil(log2(n / count)) from
`clz` and one compare; then as many codes of each length made longer or shorter as the code needs to be
complete, decided per length and applied in one pass (10 000 cycles when made byte by byte); the
lengths per stream summed in 8 registers; the encoder's half of the table only. 6200 to 6600 cycles
more per page, and 3 and 5.5 bytes per page more than with Huffman's lengths. Pages below 256
literals do not try.

**The token tables**: bits 13 and 14 of the page's first u16 name the table, on 4 KiB pages where the
literal count needs 13 bits (16 KiB pages keep one table). Table 0 is the table of all pages, which
`seqlz-fast` and `seqlz-hc` use; tables 1 to 3 are `explore/seqlz_token_sets.c`, from `seqlz-train
--codec seqlz --token-sets`: k-means over the pages' tokens with table 0 fixed, 8 rounds, 6 seconds. The
compressor first collects the matcher's sequences into the scratch, prices them with all 4 tables and
then encodes with the cheapest: 7900 to 9100 cycles more per page, 5700 to 6400 of them for the two
passes, because in one pass the encoding runs while the matcher waits for its loads. Estimated with
ideal code lengths: 13 and 24 bytes per page with 4 tables, 18 and 29 with 8; measured in the model 14.7
and 25.7. 8 tables would be 32 KiB of decode tables, not tried.

**Found on the way**: the compressor codes the literals only if the page with raw literals fits into a
page. A page that the matcher cannot shrink but whose literals have few different bytes stays raw; in
the test of the own tables that was 28 of 100 pages of 24 different bytes with few copies.

Tests: pages of 24 bytes as likely as each other get their own table and are under 5 bits per byte,
pages drawn as a fixed table codes them do not; pages from random sequences are never larger than with
token table 0 only and not all take table 0; the fuzz test decodes damaged pages of both kinds.
Mutations, each caught: never an own table, the most expensive token table, the decoder always with
token table 0.

## seqlz-fast-lit within C3: a budget for coding the literals

Status: not kept, 2026-09-24. Now: Removed by "seqlz-fast-lit by the score: no budget, offsets in steps of 8" (25 Sep). C2/C3 are guards now, not gates.

*Gone since the score: see [seqlz-fast-lit by the score](format.md#seqlz-fast-lit-by-the-score-no-budget-offsets-in-steps-of-8).*

With a budget for the work per page, `seqlz-fast-lit` writes 1.16 and 1.17 times as long as `lz4` at
p99, within C3, and needs 16.7% and 20.7% less memory than `lzo-rle` on the two dumps. Without the
budget it needed 20.5% and 22.2% less, but wrote 1.29 and 1.31 times as long. `seqlz-fast` needs
11.4% and 15.7% less.

**The idea.** The p99 of the writes is a few pages, those with many sequences or many literals: they
take long to match, and then long to code. The encoder knows both counts when the matcher is done. If
14 * sequences + literals is more than `SEQLZ_LIT_BUDGET`, 5300, the literals stay raw. The weights
come from a fit of the compress time per page in the quick benchmark: 14.8 ns per sequence, 1.05 ns
per literal. `seqlz_encode_coded()`, which `seqlz-hc-lit` uses for recompression, has no budget.

**Simulated first**, with the per-page times of the quick benchmark on the second dump, write time
plus 2800 ns of zram as an estimate of the kernel's, p99 against `lz4`'s: `seqlz-fast` 35.70% and
1.182, `seqlz-fast-lit` 31.89% and 1.216. With the measured compress time of the coded page as the
rule, the best any predictor can do: at 8000 ns 32.16% and 1.187. With the matcher's own time plus
0.43 ns per literal: at 7000 ns 33.09% and 1.190. With the counts, fitted on half the pages and judged
on the other half: 33.57% and 1.190. With the literals and the bytes of the sequences' bitstream
instead of the sequences, which `code_literals()` knows without a counter: 34.36% and 1.190, worse.
The counts need no clock and give the same output on every machine.

**The budget in the kernel**, 20 000 pages per dump, p99 of the writes against `lz4`'s in the same boot:

| budget | first dump: used by zsmalloc, write p99 | second dump |
| --- | --- | --- |
| none | 21 184 512, 1.31 | 26 673 152, 1.29 |
| 6500 | 21 274 624, 1.28 | 26 755 072, 1.26 |
| 5800 | 21 487 616, 1.22 | 27 316 224, 1.23 |
| 5300 | 21 598 208, 1.17 | 27 971 584, 1.15 |
| `seqlz-fast` | 22 953 984, 1.12 | 29 757 440, 1.11 |

All candidates with the budget of 5300, one boot per dump, other page first, p50 / p99 in ns:

| second dump | used by zsmalloc | vs `lzo-rle` | read, cold | read, warm | write |
| --- | --- | --- | --- | --- | --- |
| `lz4` | 35 090 432 | +4.5% | 2510 / 4800 | 1920 / 3569 | 5991 / 9510 |
| `lzo-rle` | 33 570 816 | | 2680 / 5580 | 2049 / 3591 | 5859 / 9790 |
| `seqlz-fast` | 29 757 440 | -11.4% | 2659 / 4371 | 2230 / 3791 | 6899 / 10 501 |
| `seqlz-fast-lit` | 27 971 584 | -16.7% | 2800 / 4330 | 2400 / 3729 | 7580 / 11 000 |
| `zstd` | 23 949 312 | -28.7% | 5741 / 9591 | 4930 / 7491 | 14 730 / 23 931 |

| first dump | used by zsmalloc | vs `lzo-rle` | read, cold | read, warm | write |
| --- | --- | --- | --- | --- | --- |
| `lz4` | 29 007 872 | +6.6% | 2480 / 4649 | 1951 / 3560 | 5450 / 9240 |
| `lzo-rle` | 27 222 016 | | 2660 / 5261 | 2050 / 3580 | 5180 / 9560 |
| `seqlz-fast` | 22 953 984 | -15.7% | 2580 / 4331 | 2171 / 3891 | 6229 / 10 280 |
| `seqlz-fast-lit` | 21 598 208 | -20.7% | 2659 / 4310 | 2310 / 3870 | 6820 / 10 819 |
| `zstd` | 20 246 528 | -25.6% | 5471 / 9570 | 4630 / 7689 | 13 771 / 23 240 |

The reads get a bit faster at p99 too, the pages with the most literals to decode are the ones that
stay raw: cold p99 4330 and 4310 ns against 4551 and 4390 without the budget, and 7% to 10% below
`lz4`'s. At p50 `seqlz-fast-lit` reads 7% and 12% slower than `lz4`. The budget keeps 58% and 77% of
the memory that coding all pages saves. It was chosen with some room to C3's 1.2, because the writes
of the same code differ by about 100 ns at p99 from boot to boot.

Tests: a page with the same skewed literals once in a long run with a few matches and once as 512
records of 4 literals and 4 bytes that repeat, one sequence each, 14 * 512 + 2048 over the budget:
the first is coded, the second not, and `seqlz_encode_coded()` without a budget codes the second.
Mutation, caught: a weight of 1 instead of 14 per sequence.
## seqlz-opt with a literal table per page: less memory than `zstd`, slower reads, not kept

Status: not kept, 2026-09-25. Now: Own table kept at level 3, 15 Oct: "Level 3, a lazy matcher and a literal table of the page's own" and "A page's own literal table in the order of the bytes".

Built on the branch `feat/page-tables` (#37), not merged: `seqlz-opt` codes the literals of a page with
a table of its own when that saves at least 16 bytes, otherwise with one of the 8 fixed tables as
before. After zram's recompression that is 1.4% and 4.1% less memory than before, and 3.8% and 1.8%
less than `zstd` 3. The price is the reads: 17% and 34% of the pages get their own table, the mean
decode goes up by 10% and 13%, most of it for building the table. In the kernel p99 of a cold read goes
from 4809 to 5849 ns and from 5180 to 6020 ns, `lz4` has 4870 and 5080, `zstd` 9360 and 9630. Only
`seqlz-opt` writes such pages: `seqlz-fast-lit` decodes in 8193 and 7752 cycles per page, 8203 and 7740
before.

Not kept because the gain is small for what it costs: 1.4% and 4.1%, only on the pages recompression
reaches, for cold reads above `lz4`'s at p99, about 300 more lines in `seqlz.c`, a Huffman header the
decoder parses from untrusted input, and 3.3 KB more scratch per CPU on every seqlz device. The
recompressed pages are idle and rarely read, which speaks for it. The device's own literal tables
(see the ideas of #29 and #31) gained 1.7 points on the second dump without a slower decoder.

Kernel VM, 20 000 pages per dump, one boot per dump, written with `seqlz-fast-lit`, all pages
recompressed as idle with `seqlz-opt`, compacted, then read; p50 / p99 in ns, cold is the compressed
data flushed with another page read before:

| | used by zsmalloc | read, cold | read, warm | recompress per page |
| --- | --- | --- | --- | --- |
| first dump: `lz4` | 29 007 872 | 2510 / 4870 | 1951 / 3539 | |
| recompressed, fixed tables (before) | 19 742 720 | 2770 / 4809 | 2290 / 4100 | about 234 us |
| recompressed, own tables | 19 472 384 | 2870 / 5849 | 2339 / 4790 | 246 us |
| `zstd` 3 | 20 246 528 | 5440 / 9360 | 4600 / 7530 | |
| second dump: `lz4` | 35 090 432 | 2560 / 5080 | 1930 / 3540 | |
| recompressed, fixed tables (before) | 24 518 656 | 3020 / 5180 | 2480 / 4030 | about 234 us |
| recompressed, own tables | 23 511 040 | 3259 / 6020 | 2609 / 4710 | 243 us |
| `zstd` 3 | 23 949 312 | 5749 / 9630 | 4930 / 7430 | |

The rows "before" are from the chart run of the budget and the parser. In the model, 20 000 pages per
dump, zsmalloc cost: `seqlz-opt` 18 568 409 to 18 291 496 bytes (23.0% to 22.6%) and 23 467 675 to
22 446 498 (29.3% to 28.0%), `zstd` 3 19 038 669 (23.5%) and 22 775 569 (28.4%). With a histogram and
Huffman lengths per page, no bytes for the lengths, a first estimate had 22.73% to 22.29% and 28.75%
to 27.33%: the lengths cost about a third of the gain.

**The format.** Bit 0x40 of the table number (`SEQLZ_LIT_OWN`) says that the page has its own table.
Behind the header come the code lengths of all 256 bytes, 0 for a byte without a code, then the
streams as before. The length of byte `b` is coded with a small Huffman code chosen by the length the
page's fixed table gives `b`: a byte that is short in the fixed table is mostly short in the page's own
too. The 11 codes for the 11 possible lengths (`seqlz_lit_hdr`) are trained on the resident pages. The
lengths take 64 bytes per page on average. They are in 4 streams, byte `b`'s in stream `b % 4`, so that
the decoder has 4 chains of lookups instead of one; the sizes of the first 3 take 3 bytes. The encoder
builds the code with a heap, limits it to 10 bits and prices the page with it. The decoder builds a
canonical table from the lengths in its scratch, which grows by 3.3 KB to 7472 bytes; that makes
`seqlz-fast-lit`'s per-CPU context 15 664 bytes instead of 12 336, still below C5's 16 416.

**The decoder.** Cycles per page decoding, 2000 pages per dump in a loop, the compressed data in the
L3, one CPU at a fixed 4.5 GHz, median of 5 runs, second dump / first dump:

| variant | cycles per page | memory in the model |
| --- | --- | --- |
| before, fixed tables only | 8468 / 7702 | 29.3% / 23.0% |
| own tables, the lengths in one stream, the table filled symbol by symbol | 11 628 / 9905 | 27.9% / 22.6% |
| the table filled in canonical order, 64-bit stores for the short codes | 10 805 / 9316 | |
| the lengths in 4 streams | 10 163 / 8788 | 28.0% / 22.6% |
| the table counted and sorted in 4 banks of 64 bytes | 9810 / 8625 | 22 436 300 / 18 284 375 bytes |
| only if it saves 16 bytes | 9585 / 8505 | 22 446 498 / 18 291 496 |
| 48 bytes | 9382 / 8183 | 22 494 867 / 18 340 748 |
| 96 bytes | 9164 / 7973 | 22 575 216 / 18 415 240 |

With one stream the lengths were a chain of 256 lookups, each waiting for the length of the one
before. The banks split the other chain, in the counting sort: neighbours with the same length
incremented the same counter. zsmalloc's size classes are 16 bytes apart, so a smaller saving mostly
buys nothing; above 16 bytes every byte saved costs time. Tried and not kept: 8 banks of 32 (9501 /
8527, within the noise on the first dump and 1.1 KB on the stack of the read), filling the table length
by length so that the branches predict (9649 / 8444), refilling the short streams of the lengths from
the rest of the page and checking at the end (9502 / 8401). Measured alone on the pages with their own
table, the build takes 2917 of 14 836 ticks per page.

Tests on the branch: pages of 24 bytes as likely as each other all get their own table and come back, under 5 bits
per byte; pages drawn as a fixed table codes them never get one. Mutations, each caught: never an own
table (0 of 100 pages, 374 180 bytes against the bound of 256 000), the lengths of stream 2 read for
stream 1 (the decoder rejects the page). The fuzz test decodes the parser's pages with bytes replaced
and random headers with the bit set; with short headers it found that the decoder read the 3 sizes
before checking that the lengths have 3 bytes.

## seqlz-fast-lit: one of 8 literal tables per page

Status: kept, 2026-09-24. Now: Tables retrained 7 Oct ("The tables trained again") and 11 Oct; rule "Coded literals only where they save 51 bytes" (5 Oct); 4 streams: "Six choices" item 3; 16 tables: "How tight the bits are".

`seqlz-fast-lit` now picks one of 8 static literal tables per page, and decodes the literals in 8
streams instead of 4. In the kernel it needs 22% less memory than `lzo-rle` on the first dump and 20%
less on the second, where `seqlz-fast` needs 16% and 11% less. That is 89% and 76% of the way from
`lz4` to `zstd`. It reads cold data 6% to 8% faster than `lz4` at p99 and 6% to 13% slower at p50. It
writes 1.27 to 1.31 times as long as `lz4` at p99, and C3 allows 1.2.

**Where the gap to `zstd` is.** The second dump (24th September 2026, after a forced reclaim, 1.3 GB)
compresses worse than the first, and `seqlz-fast` got only 48% of the way from `lz4` to `zstd` on it.
Sizes on 20 000 sampled pages of each dump:

| | first dump | second dump |
| --- | --- | --- |
| `seqlz-fast` | 27.0% | 35.7% |
| `zstd -1`, literals not coded | 26.9% | 35.4% |
| `zstd-nolit` 3 | 25.8% | 33.1% |
| `zstd` 3 | 23.5% | 28.4% |
| `seqlz-hc`, `lz4hc` 3's matches | 25.6% | 33.0% |

Coding the literals is worth 2.3 points to `zstd` 3 on the first dump and 4.7 on the second, better
matches 1.1 and 2.6. The literals are 66% and 69% of `seqlz-fast`'s output. With its matcher, the
order-0 entropy of each page's literals, plus a header estimate for a table per page, would save 10.7%
and 17.6% of the output. The one static table of `seqlz-fast-lit` saved 6.1% and 5.2%.

**K tables, the cheapest per page choice.** k-means over the literal histograms: each page goes to the
table that codes its literals in the fewest bits, each table is the Huffman code of its pages'
literals. Trained on the resident pages, priced on the dumps, share of `seqlz-fast`'s output saved:

| tables, code bits | first dump | second dump |
| --- | --- | --- |
| 1, 11 | 7.3% | 6.3% |
| 4, 11 | 9.2% | 9.1% |
| 8, 10 | 10.2% | 12.5% |
| 8, 11 | 10.3% | 12.5% |
| 16, 11 | 10.6% | 13.1% |
| 64, 11 | 11.4% | 14.4% |

The tables are not tied to the pages they are trained on. Trained on either dump and priced on the
other, they save within 1 point of tables trained on the pages they are priced on: 8 tables of 10
bits trained on the first dump save 12.9% on the second, trained on the second 13.3%, trained on the
resident pages 12.5%.

**Built:** 8 tables of at most 10 bits (`src/seqlz_lit_sets.c`, from `seqlz-train
--corpus resident --codec seqlz --lit-sets`), the table number in one byte of the coded page's
header. The trainer runs k-means from 4 starts and keeps the one that saves the most on the training
pages. Two things in it matter, each found with a table that no page chose:

* A page whose literals no table codes in 1/16 fewer bytes stays raw and counts for no table.
  Otherwise the pages with the flattest literals get a table of their own, and it never pays.
* A table without pages starts again from the page whose literals cost most per byte.

Share of `seqlz-fast`'s output saved, on the resident pages, the first and the second dump: plain
k-means 6.91%, 8.68%, 10.10%, one table unused; with raw pages left out 6.87%, 8.41%, 9.98%, still
one unused; with both 6.97%, 8.48%, 11.29%. The last one saves the most on the training pages and is
in `src/seqlz_lit_sets.c`. The start matters too: the prototype of the trainer found a set with
6.914 bits per literal on the resident pages against 6.889 for plain k-means, and 6.566 against 6.676
on the second dump, 610 KB of the 81.9 MB in the kernel. Training on the pages that are measured flatters: tables
trained on the resident pages save 8.49% and 11.03% of `seqlz-fast`'s output on the two dumps, with
the second dump added to the training 12.62% on it. Trained on the resident pages and the first dump,
they save 11.33% on the second, trained on the resident pages and the second 8.31% on the first. So
the tables stay trained on the resident pages only. Measured sizes: 24.6% and 31.8% with 4 streams. 16 tables 24.5% and 31.5%,
8 of 11 bits 24.6% and 31.7%, 8 of 9 bits 24.9% and 32.4%, 4 of 10 bits 24.9% and 33.1%. Coding
the literals of a page when it saves anything instead of 1/16 saves less than 0.1 points.

**The encoder prices all 8 tables at once.** Per byte, its code lengths in all 8 tables are the 8
lanes of a `u64` (2 KiB); adding one per literal gives the bits in all tables, widened to 16-bit
lanes every 25 literals of a stream, before a lane could overflow. One lane per stream, so the exact
size of each stream is known before it is written. The first version, a histogram and 8 * 256
products, cost 1400 ns on pages with few literals.

*Pricing a sample, not kept.* Choosing the table from every 4th literal cannot save much: the sizes of
the streams must be exact before they are written, which is a pass over all literals with the chosen
table, and that costs about as much as pricing all 8 at once. Measured by replacing the pricing with
that pass for table 0, compress cycles per page in the loop over 2000 pages: 26 560 against 26 880 on
the second dump, 24 310 to 24 510 against 24 150 to 24 230 on the first, where table 0 codes other pages.
The pricing is at most 400 cycles, 1.5% of a write; coding the literals all together is 2700 to 3200
cycles more than `seqlz-fast`'s 23 660 and 21 430, most of it writing the streams.

**Writing the streams is what costs.** In the kernel, pricing alone costs 30 to 40 ns per write: a
build that prices and then stores the page with raw literals wrote in 6920 / 10 529 ns, `seqlz-fast`
in 6890 / 10 490. A build that encoded the streams into a scratch buffer and threw them away wrote as
slow as the real thing. Steps, second dump, kernel, p50 / p99 in ns, `lz4` at about 5870 / 9370:

| literal encoder | write |
| --- | --- |
| histogram, 8 * 256 products, one stream after the other | 7820 / 12 880 |
| packed prices, accumulator shifted left, marker bit | 7680 / 12 619 |
| 4 streams in one loop, sizes from the prices | 7530 / 12 030 |
| bit count from the sum of the table entries, no marker | 7560 / 12 101 |
| code and length in two tables | 7690 / 12 410 |
| 8 streams, 4 in one loop, twice | 7590 / 12 030 |

One stream after the other waited on its accumulator, a shift and an or per literal, about 3.5
cycles per literal. The kernel still pays about 0.6 ns per coded literal, and the slowest pages to
write have about 2600 literals. Coding only pages with fewer literals does not help: with at most 2048
literals the saving drops from 8.8% to 7.3% of the output on the first dump and from 11.3% to 8.3% on
the second, and even a threshold of 1/4 leaves the 99th percentile of coded literals per page at about
2200.

**8 streams decode faster.** With 4 streams the literals took about 2.9 cycles each: four chains of
a shift, a table load and a shift. With 8 the containers stay in registers and the stream pointers go
to the stack, they are only needed for a refill. Decode loop, 2000 pages in the cache: 9070 to
8676 cycles (median of 5, `seqlz-fast` 7316). Kernel, cold, p50 / p99: 2940 / 4810 to 2860 / 4531 ns
(two boots, same numbers). The header grows by 8 bytes, 0.1 to 0.2 points.

**The literal decoder's place in memory matters by 250 ns.** Two kernels with byte for byte the same
pages and the same decoder source, only the encoder built differently, read in 2860 / 2870 and in
3100 / 3120 ns at p50 (two boots each). The kernel builds with `-falign-loops=1`. With
`decode_literals()` aligned to 64 bytes: 2920 ns. In userspace the difference does not show. Kept the
alignment, so that a change elsewhere in the file does not move this number.

All candidates, kernel, one boot per dump, other page first, backend prefetch, p50 / p99 in ns:

| second dump | used by zsmalloc | vs `lzo-rle` | read, cold | read, warm | write |
| --- | --- | --- | --- | --- | --- |
| `lz4` | 35 090 432 | +4.5% | 2519 / 4840 | 1920 / 3529 | 6010 / 9600 |
| `lzo-rle` | 33 570 816 | | 2700 / 5580 | 2049 / 3600 | 5849 / 9800 |
| `seqlz-fast` | 29 757 440 | -11.4% | 2640 / 4369 | 2200 / 3789 | 6940 / 10 570 |
| `seqlz-fast-lit` | 26 673 152 | -20.5% | 2840 / 4551 | 2450 / 3960 | 7670 / 12 170 |
| `zstd` | 23 949 312 | -28.7% | 5770 / 9730 | 4929 / 7560 | 14 779 / 23 940 |

| first dump | used by zsmalloc | vs `lzo-rle` | read, cold | read, warm | write |
| --- | --- | --- | --- | --- | --- |
| `lz4` | 29 007 872 | +6.6% | 2500 / 4770 | 1950 / 3510 | 5450 / 9240 |
| `lzo-rle` | 27 222 016 | | 2680 / 5520 | 2040 / 3541 | 5190 / 9609 |
| `seqlz-fast` | 22 953 984 | -15.7% | 2550 / 4300 | 2140 / 3830 | 6250 / 10 379 |
| `seqlz-fast-lit` | 21 184 512 | -22.2% | 2640 / 4390 | 2280 / 3950 | 6810 / 12 100 |
| `zstd` | 20 246 528 | -25.6% | 5460 / 9870 | 4630 / 7720 | 13 840 / 23 660 |

Against `lz4`, `seqlz-fast-lit` reads cold data 13% and 6% slower at p50, 6% and 8% faster at p99,
and writes 1.27 and 1.31 times as long at p99. Userspace sizes on the 20 000 pages: 24.8% and 31.9%,
`seqlz-fast` 27.0% and 35.7%. Quick benchmark with the tables of the prototype: cold p50 / p99 1400 /
3100 and 1640 / 3040 ns, `lz4` 1210 / 2880 and 1210 / 2780 ns.

Tests: the encoder's choice against the bits of every table computed in the test, on pages whose
literals are drawn as one table expects them and in every other page the first stream's as another
does; a decoder in the test, written from `seqlz.h`, for the header, the 8 streams, the canonical
codes and the sequences' bitstream behind them; 20 000 random or damaged coded pages for the decoder.
Mutations, each caught: the choice from the first stream's bits only, the canonical codes of one
length in the other order (encoder and decoder still agree, only the format test sees it), no check
of the table number (with the sanitizers).

Tried and dropped, all on 20 000 pages of each dump with `seqlz-fast-lit`, compress cycles per page
in the loop over 2000 pages of the second dump (`seqlz-fast` about 22 500):

* **A 4-byte hash** again: 25.0% and 32.6% instead of 24.6% and 31.8%. With coded literals a 4-byte
  match costs about as much as its 4 literals. **A 6-byte hash**: 25.1% and 32.3%.
* **A hash table of 13 bits**: 24.4% and 31.6%, collisions are not what the matcher misses.
* **A second table on 8 bytes** (`zstd`'s double fast), checked after the last offset: 24.5% and
  31.6%. Checked before the last offset: 24.8% and 31.9%.
* **A hash chain**, up to 3 older positions with the same hash, the longest match wins: 24.2% and
  31.4% for 28 400 cycles. With 1 step 24.4% and 31.5% for 26 400.
* **The chain plus one step of lazy matching**: 24.0% and 31.0%, 39 500 cycles and 2.3 times the
  mispredictions. Lazy only after matches shorter than 12 bytes: 24.6% and 31.6% for 30 600.
  `lz4hc`'s matches have 834 literal bytes per page against 976 with the same number of sequences,
  but this matcher cannot afford to find them.
* **Slower acceleration** (`>> 8`): 24.5% and 31.6%. **Faster** (`>> 5`): 24.8% and 32.1% for 3%
  fewer cycles.
* **The sequences into an array first, then encoded**, so that each loop has its registers:
  25 100 cycles instead of 22 800, more mispredictions.
* **Two literals per lookup**, priced from the chosen table and each page's histogram: 10 bits give
  a pair in 20% and 29% of the lookups, 12 bits 39% and 43%, 14% to 27% fewer lookups. Not built
  again, see the last try above.
* **Coded literals only on pages with at most 1536 literals**, in the kernel on the second dump:
  28 127 232 bytes instead of 26 791 936 (`seqlz-fast` 29 757 440), write p99 11 510 ns, 1.22 times
  `lz4`. Most of the gain is on the pages with many literals, and C3 still fails.
* **16 tables instead of 8**, priced in two words: 24.7% and 31.7% instead of 24.8% and 32.0%, 4% more
  compress cycles, and twice the decode tables in use.
* **One branch for both candidates of the matcher**, as the product of the two differences, because
  gcc turns `!(rep_hit | cand_hit)` into two branches: 23 900 cycles instead of 22 500.
* **`lz4hc`'s matches at higher levels** for `seqlz-hc-lit`: levels 3, 6, 9 and 12 all give 23.8% to
  23.9% and 30.1% to 30.2%, `zstd` 1 23.9% and 29.1%. `lz4hc`'s parse optimizes `lz4`'s costs, not
  these.
* **8 token tables per page, as for the literals**, priced from each page's token histogram: the
  tokens are 16.8% and 15.5% of the output, 8 tables would make them 15.6% and 14.1%, about 0.3 to 0.4
  points of memory. The encoder would have to know all tokens before it writes the first, and
  matching first and encoding after cost 2300 cycles per page.

**Three more ideas for the literals, priced, not built.** Per page of the resident pages and the two
dumps: `seqlz-fast`'s and `seqlz-fast-lit`'s lengths, the literal histogram, the histogram of each
literal XOR the byte at the last offset, and the literal histograms by page offset mod 8. For each
variant 8 tables are trained on the resident pages the way the trainer does it (raw pages left out,
tables without pages started again), then priced on the dumps with the zsmalloc model, the streams
estimated at 2 bytes above the whole bits. The model's baseline is 24.52% and 31.15%, the real
`seqlz-fast-lit` 24.8% and 31.9%, so only the differences count:

| variant | first dump | second dump |
| --- | --- | --- |
| today, a table per page | 24.52% | 31.15% |
| a flag per page: literals raw or XOR the byte at the last offset | 24.37% | 30.78% |
| XOR for every page | 25.03% | 31.64% |
| a table per byte lane (page offset mod 8), 3 more header bytes | 24.12% | 31.29% |
| per page: a table, or a table per lane | 24.08% | 31.23% |
| per page: a table, the XOR, or a table per lane | 23.99% | 30.81% |

* **XOR with the byte at the last offset**, as `lzma` codes the literal after a match: 0.15 and 0.37
  points, on both dumps. Built, and dropped, see below.
* **A table per byte lane**: 0.4 points on the first dump, 0.1 points worse on the second, where the
  pages have less structure in 8-byte words. The decoder would have to gather each literal from the
  lane of its page offset instead of copying 16 bytes. Dropped for now.
* **Coding the literals only when the page moves to a smaller zsmalloc class**: of the coded pages
  only 0.5% and 0.2% stay at the same cost, with 0.4% and 0.1% of the coded literals. The classes are
  too fine for this to save work. Dropped.

**The XOR with the byte at the last offset, built** (branch `feat/lit-xor`, not merged). In every run of
literals but the page's first, the first min(ll, last, 16) literals are coded XOR the byte `last`
bytes before them, `last` the offset of the match before the run; bit 7 of the table byte says so.
The encoder writes the XOR literals next to the raw ones while it matches, prices both with all 8
tables and takes the cheaper. The decoder XORs after the literal copy, with 16 bytes and two masks,
without a loop; the bytes it XORs with are before the run, so nothing waits for the run's own bytes.
Without the cap of 16 the size is the same, 0.03% of the bytes.

Kernel VM, 20 000 pages per dump, p50 / p99 in ns:

| | used by zsmalloc | read, cold | read, warm | write |
| --- | --- | --- | --- | --- |
| first dump, without the XOR | 21 184 512 | 2640 / 4390 | 2280 / 3950 | 6810 / 12 100 |
| first dump, with | 21 090 304 | 2671 / 5381 | 2310 / 4720 | 7330 / 13 631 |
| second dump, without | 26 673 152 | 2840 / 4551 | 2450 / 3960 | 7670 / 12 170 |
| second dump, with | 26 484 736 | 2981 / 5240 | 2600 / 4600 | 8250 / 13 460 |

0.1 and 0.25 points less memory, for 700 to 1000 ns more at read p99, which is then slower than
`lz4`'s (4910 and 5110 ns in the same boots), and 1.3 µs more at write p99. The same build with the
XOR never chosen reads as before (2830 / 4620 ns on the second dump), so it is the pages with the XOR:
the XOR loads the bytes just before `d`, which the match before has often just stored, and with
`last` = 8, as in arrays of words, an 8-byte load spans stores that cannot be forwarded to it. In
the loop over 2000 pages with the data in the cache it is only 3% slower (8964 against 8678 cycles).
The writes pay for the XOR literals and their prices on every page, whether the XOR wins or not: 12%
more compress cycles. Dropped.

**FSST for the literals, priced and measured, dropped.** FSST (Fast Static Symbol Table, Boncz et al.,
VLDB 2020, [cwida/fsst](https://github.com/cwida/fsst)) codes up to 255 symbols of 1 to 8 bytes as
one byte each: the encoder writes one byte per symbol without packing bits, the decoder copies 8 bytes
per code without a bit reader. That could have helped the writes and the literal decoding at the same
time. With the reference library, compiled without AVX-512, on the literals of `seqlz-fast`'s matcher,
tables trained on the resident pages, priced with the zsmalloc model:

| | first dump | second dump |
| --- | --- | --- |
| literals raw (`seqlz-fast`) | 26.74% | 35.08% |
| 8 Huffman tables (`seqlz-fast-lit`) | 24.55% | 31.33% |
| 1 FSST table, library's sample of 32 KB | 26.50% | 34.62% |
| 8 FSST tables, one per group of pages with the same Huffman table | 25.64% | 32.99% |
| the same, trained on samples of 4 MB | 25.46% | 32.97% |

FSST gets about 40% of what the Huffman tables get. With ideal static code lengths, Huffman on the
bytes needs 6.708 and 6.466 bits per literal, FSST alone 7.421 and 7.247, and Huffman on FSST's codes
6.729 and 6.506: no better than on the bytes. What is left of a page after the matcher has no
multi-byte structure worth a symbol, the gain is all in how uneven the single bytes are, and a code
of 8 bits cannot use that. It is not faster either: 7.7 to 8.0 TSC ticks per literal to encode and
2.9 to 3.1 to decode with the library, where the 8 Huffman streams decode in about 1.1 cycles per
literal. The symbols are short, about 1.1 bytes, and many bytes need the escape.

**Tunstall codes** (fixed length codes for strings of bytes, the other byte aligned choice), bounded
from the byte distribution of each group of resident pages: with codes of 12 bits 7.6 to 9.3 bits per
byte, with 16 bits (a table of 64K entries) 7.1 to 7.9, where the entropy is 6.1 to 6.7. Dropped
without building.

## Literals as XOR deltas to the last offset or 8 bytes back, at level 2 too: the swap cost 3.1% lower in the VM and 3.2% to 5.9% on the Mi 9T, 5% to 9% more time there, kept

Status: kept, 2027-01-01. Now: seqlz has only this level since 1 Jan 2027, `seqlz_code_page()` and `encoder_finish_refs()` are merged into `seqlz_code_literals()` and `encoder_finish()` ([one level](format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)). Before: current.

*Level 3's deltas at level 2 cost more time than their bytes were worth, by the swap cost ([the single
level](level3.md#the-single-level-none-of-level-3s-parts-makes-seqlz-2-better-by-the-swap-cost-06-to-21-over-eight-sets-of-4-kib-pages-not-kept)).
Most of that time was not the coding but the bookkeeping: a record per sequence, three deltas to choose from,
and a byte-wise subtraction. Built here: one delta, the exclusive or with the byte at the last offset if that is a multiple of 8, else with the byte
8 before. Level 2 stores 4.5% to 6.4% fewer bytes on phone pages and 1.1% to 1.5% fewer on a PC's. It takes more time: 3% to 4% more for a write in the VM and about 14% on the Mi 9T's small cores. By the swap cost it is 3.1% better in the VM over two phone and two PC sets, and 3.2% to 5.9% better on the Mi 9T. The PC's pages alone get 0.6% to 0.7% worse, about the noise. Kept, as the phone counts most and the PC stays about equal. Level 3 takes the same deltas and gets 0.1% to 2.7% larger, as it had a choice of three. It is a change of the format.*
Code: `seqlz_delta_dist()` in `src/seqlz_format.h`; `encode_seq()` with `with_deltas`, `encoder_finish_refs()` in
`src/seqlz_encoder.h`; `pick_table()`, `write_deltas()`, `seqlz_code_page()` in `src/seqlz_compress_literals.c`;
`undelta_literals()`, `copy_undelta_fast()` in `src/seqlz_decompress.c`; branch `xor-deltas`. With three levels the codec has 141 lines of code less than before, without
comments, as level 3's records are gone. With levels 1 and 2 alone it has 133 more, 1328 instead of 1195.

**How the encoder does it.** While it copies a sequence's literals it also copies the 16 bytes that their deltas are to, to a fixed
distance behind them in `dst`. That is one more load and store per sequence and no branch. The choice of the table prices the literals
and the deltas on the same sample, and only if the deltas win by 12 bytes the two copies are XORed, 8 bytes at a time. The distance is always at least 8, so the decoder
undoes 16 bytes with two loads and two stores. The first 16 literals of a sequence that starts in the block's first 8 bytes are as they are, so that no delta is to a
byte before the block.

**Bytes per page**, 20 000 pages per set, a page stored raw = 4096:

| level | | p1 | p3 | p5 | phone-mi9t-2026-10-04 | zram0 | zram0-2026-09-24 | zram0-2026-10-22 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | before | 842.2 | 990.9 | 944.2 | 892.1 | 987.1 | 1238.9 | 1259.4 |
| 2 | with the deltas | 794.0 | 927.1 | 892.2 | 852.1 | 976.1 | 1219.7 | 1242.9 |
| 3 | before | 770.5 | 893.6 | 866.0 | 834.0 | 958.7 | 1188.6 | 1227.4 |
| 3 | with the deltas | 784.9 | 918.0 | 881.0 | 841.6 | 963.7 | 1196.5 | 1229.1 |

**In the VM**, `swap-cost.py final`: `MODE=swap`, Linux 4405c18c95d2, gcc 16.2.1, Ryzen 9 7950X fixed at 3.6 GHz, 4 runs, base 6c0c228, zsmalloc's bytes, µs per page:

| set | bytes | read | write | cost, `lz4` = 100 | |
| --- | --- | --- | --- | --- | ---: |
| p3 | 1037.7 → 975.8 | 4.58 → 4.86 | 8.40 → 8.77 | 56.36 → 52.56 | -6.7% |
| p5 | 989.1 → 932.6 | 4.60 → 4.83 | 8.39 → 8.76 | 54.03 → 50.23 | -7.0% |
| zram0 | 1031.3 → 1019.4 | 4.73 → 4.80 | 8.90 → 9.21 | 52.62 → 52.93 | +0.6% |
| zram0-2026-09-24 | 1273.0 → 1256.0 | 5.02 → 5.11 | 9.64 → 10.04 | 55.45 → 55.80 | +0.6% |
| mean | | | | 54.60 → 52.84 | **-3.12%** |

The runs are from -3.47% to -2.80%, a second build of the base is at +0.18%, from -0.11% to +0.57%. An earlier run with 3 boots and three PC sets and one phone set (zram0, zram0-2026-09-24, zram0-2026-10-22, phone-mi9t-2026-10-04) gave -0.59%, -0.84% to -0.31%, with
+0.6%, +0.2%, +0.6% and -3.7% for the sets.

**On the Mi 9T**, zram in its own Linux 4.14, 3 rounds, each variant's module loaded again in every round, warm writes and cold reads in µs per page, the change against the base in the same run:

| set | bytes | A55 write | A55 read | A76 write | A76 read | read + write | swap cost |
| --- | ---: | --- | --- | --- | --- | ---: | ---: |
| phone-mi9t-2026-10-04 | -4.7% | 27.8 → 31.6 | 30.7 → 32.0 | 10.2 → 11.1 | 7.9 → 8.0 | +5.2% | **-4.7%** |
| p3 | -7.3% | 29.6 → 33.7 | 31.6 → 33.7 | 10.7 → 11.8 | 7.9 → 8.7 | +7.8% | **-5.9%** |
| p5 | -5.9% | 29.1 → 33.0 | 31.1 → 33.9 | 10.7 → 11.7 | 8.1 → 8.5 | +8.7% | **-3.2%** |

The same variant moved by up to 6 points between two such runs, e.g. an earlier build on phone-mi9t-2026-10-04, so compare only within a run.

**What the steps were worth.** Each one against level 2 before, swap cost estimated from instruction and cache miss counts, phone / PC:

| step | phone | PC |
| --- | ---: | ---: |
| level 3's own way: records, a sum per record, three subtractions | -4.6% | +9.1% |
| the deltas written next to the literals, subtraction | -1.0% | +10.7% |
| the same with XOR, which keeps 92% to 99% of the bytes saved on phone pages | -2.2% | +7.1% |
| the bytes that the deltas are to copied instead, XORed only where it pays | -5.3% | +2.7% |
| the 8 literal tables trained with the deltas | -6.5% | +2.1% |
| the distance at the last offset only if that is a multiple of 8, not of 4; one loop for both prices | -6.8% | +1.0% |

The estimate is too kind to a change that codes the literals of more pages: 12% more pages have coded literals now, and a cold read of one of those
also loads the decoder's loop and a literal table. That is why the time in the tables above rises more than the instructions do.

**Three things the first version had wrong.** It had no check for the room between the literals and the bytes the deltas are to, as "the bitstream is never longer
than the matches". That is false: 31 literals and a match of 4 bytes take 3 bits more than the match. The distance is 3840 bytes now, which is enough for any tables, and two `static_assert()` and a test say so.
A block with more than 3824 literals has no room for them. 0.1% to 1.3% of the phone's pages are such blocks, about 1000 bytes each
could have been saved. They are written without their matches now, as one run of literals with deltas, 0.7% to 1.3% of the phone's bytes. And the trainer
found worse tables than the prototype's: the best of 32 starts was 0.1% to 0.7% larger, the best of 128 is as good. It runs them in parallel, 82 s instead of 16 min.

**Not kept**, against level 2 before:

- A second delta, each literal to the 4th literal before it in the order they are stored, undone in the decoder's scratch: 5.6 to 8 bytes per page less on phone pages. Swap cost on the
  Mi 9T -5.8% on p3, where the one delta has -7.2%, in the VM +1.4% instead of +0.1%.
- Literals or deltas chosen per sequence instead of per page. Counted only, on 10 000 pages each of p3, p5, phone-mi9t-2026-10-04, zram0 and zram0-2026-09-24, without pages stored raw: with 1 bit per sequence 0.5% fewer
  bytes on the phone's pages and 0.2% on the PC's, 0.6% and 0.1% to 0.2% with tables trained for it. If the choice took no bits it would be 1.5% to 1.7% and 0.9% to 1.2%, so the bit takes most of it. The choice of the sequence before instead of a bit
  saves 0.1%, a third kind of page with deltas only where the last offset is a multiple of 8 0.1% to 0.3%. The encoder would have to price every literal twice instead of every 7th, and the decoder would
  need a mask per sequence.
- Literals coded only where that saves 96, 150 or 220 bytes instead of 35, to have fewer pages with a cold table: in the VM +1.9%, +3.3% and +4.6%, on the Mi 9T (phone-mi9t-2026-10-04) -5.5%, -2.7% and -4.3%, where 35 has -6.3%. Without
  the deltas, 80 and 130 bytes: +1.6% and +1.9%, -1.7% and -2.2%.
- By the estimate, against the version with deltas, 1.000 = the same: backward extension of a match 1.007, one more position into the hash table 1.005, the longer one of both candidates 1.015,
  short far matches left out 1.025, two positions per bucket 1.057 (0.8% to 1.2% fewer bytes), a hash of 4 or 6 bytes 1.012 to 1.027, a last offset that starts at 8 or 4 1.011, the stream sizes as the smallest one and differences 1.022, one decoder loop for blocks with and
  without deltas 1.007. Counted only: more offset classes, 2 bytes per page; a table or a delta per byte of a field, at most 1%.

**Instructions per page**, level 2: arm64, clang 9, on phone pages 38041 → 41496 to compress and 13597 → 15499 to decompress; x86-64, gcc 16, 48407 → 53989 to compress on phone pages and 59981 → 65462 on a PC's.

**After the measurements above, the same blocks.** With deltas the encoder does not check the room in `dst` before each sequence any more: two
blocks are always enough, as the static asserts in `seqlz_encoder.h` show, and nobody read the result. Level 2 compresses with 40283 instructions on arm64 and with 53412 and 64849 on x86-64, phone and PC pages. On the
Mi 9T, 3 rounds, against the version above:

| set | A55 write | A76 write | read + write | swap cost |
| --- | --- | --- | ---: | ---: |
| p3 | 33.7 → 31.9 | 11.7 → 11.2 | -1.8% | -1.8% |
| phone-mi9t-2026-10-04 | 31.5 → 30.0 | 11.0 → 10.6 | -1.1% | -1.1% |

Tried with it and not kept, read + write in the same runs: the bytes of the literals and of their deltas loaded before either is stored, 3% fewer instructions to compress on x86-64, -1.3% and -2.3%, but slower A55 writes than
without; the slow path's deltas undone 16 at a time and the test for byte 8 in `fast_room()`, 6% fewer branch misses on phone pages, -2.9% and -2.0%. Both differ from the kept one by about the noise, 0.3 to 0.9 points, and need more code.
By instructions alone: one function that copies the literals and the references, 5% more to compress; `write_deltas()` 16 bytes at a time, 0.2% fewer.

**Checks.** Two reviews of the finished change, one on the code and one on tests and texts. The first decoded about 1.6 million made-up and damaged blocks with guard pages around every buffer, against `seqlz_ref.c`, without a difference.
It found that a block with more than 3824 literals can get larger where the sample is wrong. On 220 000 real pages that is 10 pages and 197 bytes at level 2, for 1.37 MB saved. At level 3, where such a block could also have a table of its own, 313 pages get larger by 55 KB, for 684 KB saved. The second planted errors that no test found, e.g. a delta from
byte 7 of the block on; the tests find them now.

Not measured: app switching on the phone with this version, other architectures than x86-64 and arm64, 16 KiB blocks.

## Every block with coded literals, no raw ones: 0.3% to 0.7% fewer bytes, 6% to 8% more cycles on the Mi 9T, not kept

Status: not kept, 2027-01-01. Now: current.

*A block has its literals raw or coded. Would one layout be simpler, with codes of 8 bits that store each byte as it is where coding does not pay? No: the raw layout is
the fast path. Half of the pages use it, and their literals need no work in the decoder, it copies them from the block. With codes they all go through the streams, the
table and the buffer. Such a page costs the same time as any other with coded literals and gets 6 to 7 bytes larger. If everything is coded, one of the 8 tables is the better choice, as it saves bytes.
That is what was measured: 0.3% to 0.7% fewer bytes, 4% to 5% more cycles to write and 11% to 17% more to read on the Mi 9T, and a swap cost about 5% to 6% higher.* Code: one
line in `seqlz_code_literals()`, `if (n >= 24U)` instead of the test whether coding saves enough, not committed.

Blocks with fewer than 24 literals stay raw in this test, 1% to 8% of the pages: a block with coded literals has at least 16 bytes, so one layout would need a rule for short ones as well.
Six samples of 20 000 pages, compressed bytes per page (a page that does not compress counts 4096). The last column is codes of 8 bits for the raw pages, counted from their
headers and not built: byte 2 and the 8 stream sizes.

| sample | raw pages | now | all coded | | 8-bit codes, counted |
| --- | ---: | ---: | ---: | ---: | ---: |
| p3 | 50.1% | 891.19 | 885.56 | -0.63% | +0.33% |
| p5 | 51.8% | 856.52 | 850.17 | -0.74% | +0.36% |
| phone-mi9t-2026-10-04 | 54.4% | 817.87 | 812.13 | -0.70% | +0.39% |
| zram0 | 55.5% | 938.20 | 931.60 | -0.70% | +0.40% |
| zram0-2026-09-24 | 44.6% | 1167.52 | 1163.67 | -0.33% | +0.26% |
| zram0-2026-09-28 | 25.8% | 1156.83 | 1153.53 | -0.29% | +0.16% |

Cycles per page on the Mi 9T in user space, NDK clang 9 `-O3`, 6000 pages, each seen once per run, mean of 4 runs:

| | compress, now | all coded | | decompress, now | all coded | | both |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| p3, A55 | 40 176 | 41 899 | +4.3% | 14 512 | 16 418 | +13.1% | +6.6% |
| p3, A76 | 17 334 | 18 041 | +4.1% | 6 676 | 7 429 | +11.3% | +6.1% |
| phone-mi9t-2026-10-04, A55 | 40 427 | 42 225 | +4.4% | 13 808 | 16 113 | +16.7% | +7.6% |
| phone-mi9t-2026-10-04, A76 | 17 085 | 17 930 | +4.9% | 6 444 | 7 412 | +15.0% | +7.7% |

On x86-64 with gcc it is 5% more instructions to compress and 14% to 15% more to decompress (p3 and zram0-2026-09-24).

What it would simplify is small: about 10 lines of the decoder and 5 of the compressor. The coded layout is the complicated one, and it stays. The same header for both, with a value of byte 2 that
means raw, keeps the branch and adds a byte to each raw page, so it gains nothing either.

Not measured: zram in the phone's own kernel, and the kernel VM. The swap cost above is from the cycles of the codec alone.

## Deltas only where they save more than 12 bytes: no better at 20 to 100 bytes, not kept

Status: not kept, 2027-01-02. Now: current.

*The literals are coded as deltas where that saves 12 bytes more than coding them as they are (`LIT_DELTA_SAVES`). Undoing them takes time, so would a higher threshold be better for the PC? No: only 4% to 8% of the PC's pages have deltas, so there is almost
nothing to save, and on phone pages the bytes lost cost more than the time. 12 stays.* Code: `LIT_DELTA_SAVES` in `src/seqlz_compress_literals.c`.

20 000 pages per set for the sizes, zsmalloc's rounding to 16 bytes included. Times in userspace with the kernel's flags, gcc 16, Ryzen 9 7950X, 4000 pages, the best of 9 rounds in one process, as a share of the 13.5 µs that a read and a write take in the VM:

| threshold | p3: bytes | read + write | swap cost | zram0: bytes | read + write | swap cost |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 28 | +0.12% | -0.15% | +0.1% | +0.09% | -0.1% | +0.1% |
| 60 | +0.46% | -0.5% | +0.4% | +0.23% | -0.2% | +0.3% |
| 100 | +1.02% | -1.1% | +0.9% | +0.31% | -0.4% | +0.3% |
| no deltas at all | +10.7% | -2.6% | +19% | +1.15% | -0.6% | +1.7% |

Not measured: the kernel VM, the phone, thresholds below 12. Cold reads are not in these times.
