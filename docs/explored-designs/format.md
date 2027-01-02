# Explored designs: format

The entries of one area of the [catalog](../explored-designs.md#catalog). How to read and add them:
[explored-designs.md](../explored-designs.md).

## The format written down: one set of tables, and stream sizes that hold

Status: kept, 2026-10-05. Now: Tables retrained since ("The tables trained again", "The tables trained on phone sessions"); 16 KiB tables now from emulator pages ("Android 17 in the emulator").

*format.md describes the format; writing it showed two things the code had decided, not the format.*

**Tables per device are not worth it.** zram's dictionary parameter could carry other token and length
tables, so the question was if a phone should get tables of its own. Tables trained on one zram dump
of the Mi 9T, measured on the other one and on the first desktop dump, with the literal tables trained
on the same pages and built in, zsmalloc cost in bytes per page of `seqlz-fast-lit`:

| tables trained on | phone 10-03 | phone 10-04 | desktop zram0 |
| --- | --- | --- | --- |
| desktop resident pages, the tables until now | 714.0 | 896.1 | 993.1 |
| phone 10-03 | 701.6, its own pages | 893.5 | 1001.9 |
| phone 10-04 | 706.8 | 886.3, its own pages | 1003.5 |
| for comparison: `lz4`, `zstd` | 1055.3, 688.9 | 1247.5, 857.8 | 1412.4, 964.9 |

On the other dump of the same phone the phone's tables save 0.3% and 1.0%, on the desktop they cost
0.9% and 1.0%; even on their own pages they save only 1.1% to 1.7%. For `seqlz-fast`, without coded
literals, all of it is 0 to 0.4%. So the tables are now part of the format and the dictionary
parameter is ignored, like `lzo` ignores it: one set for all, trained on the desktop's resident pages
and the first phone dump together, 138 268 pages. Against the tables before, on pages they have not
seen: phone 10-04 896.1 to 892.2, desktop zram0 993.1 to 996.9; on the phone dump they were trained
on 714.0 to 702.8. `seqlz-fast` moved by 0.1% at most on the unseen dumps.

**A literal stream's codes now have to fit into its size.** The decoder decodes the coded literals in
rounds of 40, 5 per stream, without a check per literal, and decoded the last round in full, also the
literals behind the last one. Their bits came from the bytes after the stream, so it accepted up to
50 bits more than the stream's size, and a stream one byte too short decoded with the bits of the next
one. Now the last round decodes each stream's own literals only, and a stream's codes must fit into
its size. Decode cycles per page of `seqlz-fast-lit` on the Mi 9T, 20 000 pages of the second phone
dump, clock fixed, median of 7 runs taking turns:

| core | before | now |
| --- | --- | --- |
| Cortex-A55, little | 16 357 [15 924 .. 16 610] | 16 540 [16 449 .. 16 826] |
| Cortex-A76, big | 7699 [7643 .. 7719] | 7691 [7629 .. 7736] |

1.1% more on the little core, 45 instructions per page more, nothing on the big one; the pages with raw
literals in the sample did not change, so per coded page it is a bit more. That last round was a loop
per stream, each ending after another number of literals on every page. Now it is the same steps for
all 8 streams, and in the last one the streams without a literal decode one and do not move on, so the
check stays exact. All three with the new tables, the same 20 000 pages, median of 7 runs taking turns:

| decoder | Cortex-A55 | Cortex-A76 | instructions |
| --- | --- | --- | --- |
| as before, 50 bits more allowed | 16 399 [16 282 .. 16 897] | 7414 [7397 .. 7480] | 15 299 |
| a loop per stream | 16 531 [14 742 .. 16 730] | 7480 [7435 .. 7494] | 15 349 |
| the same steps for all streams, kept | 16 620 [16 387 .. 16 792] | 7420 [7374 .. 7474] | 15 288 |

On the little core the three are within their spread, so the 1.1% above was about as much noise as
cost; on the big core the kept one is as fast as before. The decoder's scratch is 32 bytes smaller,
`SEQLZ_PAGE + 16`: what is decoded behind the last literal now is at most 7 bytes.

**format.md, checked with a second decoder.** `tools/seqlz-ref/seqlz_ref.py` decodes bit by bit from format.md
alone. On 13 279 inputs, the inputs AFL++ kept for the decode target, the pages of the roundtrip target
compressed with raw and with coded literals, and those pages with one literal stream one byte
shorter, it agreed with `seqlz_decode()` on every one: 5216 valid with the same page, the rest invalid
in both. With the old rule of the stream sizes, 50 bits more, the reference accepted all 5704
shortened pages, so the comparison sees a difference when there is one. A second reader then wrote
its own encoder from format.md and found no page on which the two decoders differ, on edge cases and
600 damaged pages of both page sizes; the four places where two careful decoders could have differed
are each a rule now. The 16 KiB tables are still trained on desktop pages only, 16 KiB pages made of 4
adjacent 4 KiB pages: there is no zram dump with 16 KiB pages yet.

## Stream sizes in as many bits as the largest needs, kept

Status: kept, 2026-10-05. Now: since 1 Jan 2027 the width follows from the number of literals and is not in the block ([one level](format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)). Before: Minimum now 51 bytes ("Coded literals only where they save 51 bytes"); byte 2 now has a 4-bit code, 8 = own table ("Level 3, a lazy matcher"); differences not pursued ("Stream sizes as differences").

*A page with coded literals stored the size of each of its 8 literal streams in 2 bytes. Most streams
are below 128 bytes.* Largest stream per page with coded literals, all pages of both dumps:

| largest stream | first dump | second dump |
| --- | --- | --- |
| 0 to 63 bytes | 46.8% | 30.0% |
| 64 to 127 bytes | 38.4% | 38.6% |
| 128 to 255 bytes | 12.8% | 25.6% |
| 256 bytes or more | 2.0% | 5.8% |

So byte 2, which used 3 bits for the literal table, now has the width `w` of the sizes in its other 5
bits, and the 8 sizes follow in `w` bits each, lowest bit first, which is exactly `w` bytes. The header
is `3 + w` bytes instead of 19, mostly 9 to 11. zsmalloc cost of `seqlz-fast-lit` in bytes per page,
all pages of both dumps:

| stream sizes | first dump | second dump |
| --- | --- | --- |
| 2 bytes each, before | 996.9 | 1311.7 |
| 1 byte each where all fit, a flag in byte 2 | 990.6 | 1305.9 |
| 4, 8 or 16 bits each, two bits of byte 2 | 990.5 | 1305.8 |
| any width from 1 to 16, 5 bits of byte 2 | 989.0 | 1304.5 |
| any width, the 1/16 rule as before | 991.7 | 1306.2 |
| widths 5 to 12, the 1/16 rule as before, kept | 991.7 | 1306.3 |

4 bits pay only when all streams are below 16 bytes, and pages with so few literals rarely pass the
1/16 rule, so the two bit mode adds 0.1 bytes to the one byte flag. Any width adds 1.6 and 1.4.

**Widths 5 to 12.** A stream holds at most every 8th literal of at most 10 bits, 640 bytes in a 4 KiB
page and 2560 in a 16 KiB page, so no page needs more than 10 and 12 bits. On the pages with coded
literals of the two desktop dumps and the second phone dump, 3 bits were 0.09%, 0.03% and 0.07%, 4
bits 0.7%, 1.4% and 3.2%, 10 bits 0.15%, 0.45% and 0.9%. So byte 2 has `w - 5` in 3 bits, 5 to 12 for
both page sizes, and its top 2 bits must be 0, kept for later. The pages that needed 3 or 4 bits cost
0.005 to 0.013 bytes per page more before size classes; zsmalloc cost 1306.3 instead of 1306.2 on the
second dump, and 888.5 instead of 892.2 before this change on the second phone dump.

**The 1/16 rule decides on the old header.** The rule counts the header, so with a smaller one more
pages pass it: on the samples of 20 000 pages, 64.2% instead of 53.6% of the pages on the first dump
got coded literals, 65.2% instead of 59.0% on the second. They are worth 2.7 and 1.7 bytes per page,
and every read of them decodes literals. Means in ns against `main`, 5 runs of each taking turns,
Ryzen 9 7950X on the samples of both dumps, the Mi 9T with the clock fixed on 20 000 pages of the
first phone dump:

| | stored, desktop | time per page written, desktop | stored, phone | little: write / cold read / time per page written | big: time per page written |
| --- | --- | --- | --- | --- | --- |
| the rule counts the header | -7.9 / -7.2 | +26 / +16 | -5.4 | +178 / +120 / +218 | +88 |
| the rule counts 19 bytes, kept | -5.2 / -5.5 | -4 / -8 | -3.4 | -35 / +8 / -33 | +27 |

Write and cold read p99 moved by less than 40 ns on the desktop for both. The extra coded pages are
2 bytes for 251 ns on the little core, 8 bytes per µs, below the 16 from which `seqlz-fast-lit` beats
`zstd` on both dumps (docs/seqlz.md); on the desktop they are 70 to 90 bytes per µs. So the encoder codes literals only where
that saves 1/16 of them and 19 bytes, as before, `SEQLZ_LIT_CODED_MIN`, and then writes the smaller
header: the same pages as before get coded literals, 0.13 points smaller.

**Code layout first.** The first A/B on the desktop showed writes 130 to 200 ns slower at p50, also
with the old rule, which codes the same pages. Per page, `lz4` took 200 to 220 ns less in the new
binaries than in `main`'s, although its code did not change. With `SEQLZ_ALIGN_FUNCTIONS`, every
codec function aligned to 64 bytes, `lz4` took 2111, 2111 and 2108 ns per write in the three binaries,
and the difference was gone; all numbers above are from those builds.

`tools/seqlz-ref/seqlz_ref.py` agreed with `seqlz_decode()` on 12 690 inputs, 9803 valid with the same page, the
pages of the roundtrip target and damaged copies with bytes replaced, cut short, another width and a
header bit flipped, and on 3200 inputs with 16 KiB pages.

## Stream sizes as differences to the first: 0.5 bytes per page, counted offline, not pursued

Status: not pursued, 2026-10-15. Now: current.

*The 8 streams' sizes are `w` bits each, `w` the width of the largest. The streams get every 8th
literal and one table, so their sizes are close, and the idea was to send one size and the other 7 as
differences, the way a run of a page's own table is sent: a width, then the bits. It saves 0.5 bytes
per page at level 3, about 0.05% of a page. Not pursued: a second variable-length structure in the
header, read before the decoder knows where streams 1 to 7 start, for that.*
Code: none in `src/`; the count was a tool on the codec of `613b86a`, not committed.

Offline, on the ten 20 000-page samples, at level 3, bytes per page over all pages, the mean over the
samples. The first size stays in `w` bits; the 7 differences are zigzag numbers, as in the column, the
whole rounded up to bytes per page; the last row is the entropy of the differences, a code trained on
the same pages, without the rounding:

| the sizes | bytes per page | saved |
| --- | ---: | ---: |
| `w` bits each, now | 2.52 | |
| differences to the first, Exp-Golomb order 0 | 2.23 | 0.29 |
| differences to the first, Exp-Golomb order 1 | 2.09 | 0.43 |
| differences to the first, Exp-Golomb order 2 | 2.03 | 0.49 |
| differences to the size before, Exp-Golomb order 2 | 2.06 | 0.46 |
| differences to the first, their entropy | 1.80 | 0.72 |

The mean difference to the first size is 2.4 to 14.3 bytes on the samples, the largest 519 to 569.
Order 2 saves 0.18 bytes per page on the phone dump of 3rd October and 1.33 on the desktop dump of
28th September, where 62% of the pages have coded literals. At level 2 it is 0.47 of 2.22 bytes, the
entropy 0.68. All the sizes together are 2.52 bytes of level 3's 940.5 per page, 0.27%.

## The sequences' bitstream most significant bit first: the token table's codes in one range on every CPU, kept

Status: kept, 2026-10-06. Now: docs/format.md still reads MSB first. The read_cpuid_id() per-core prefetch was replaced by token prefetch on every core (#152, "The kernel copy's choices measured in one boot").

*In "Six choices made on the PC" the token table indexed by the reversed bits, one `rbit` on arm64,
made the A76's cold reads faster without the table's prefetch, and cost 19% on x86-64, which has no
instruction for it. The same layout comes without any reversal when the bitstream is read most
significant bit first, as the literals' streams already are: the next token is the top 11 bits.* A
format change: the same bits, in the other order. The encoder writes the canonical codes as they are,
the decoder takes each field from the top and shifts left, the refill loads 8 bytes big endian. Code on
the branch `seqlz-msb-first`. The bytes are exactly the same on all four dumps.

On the PC it costs nothing. Hot loop, perf over the 2000 page sample of the first dump, gcc, median of
3: decoding 7370 against 7410 cycles per page, compressing 21 609 against 21 910. Kernel VM, 20 000
pages of the first desktop dump, two boots each, cold reads 2.82 against 2.84 µs, writes 6.21 against 6.21,
and the same without the token table's prefetch: there the tables stay in the cache when the VM reads
cold, so the VM cannot say what the layout gives on x86-64.

On the phone, four decoders, each built twice under two names, all with the compressed data prefetched
as in item 7: as now, the token table prefetched only on in-order cores with today's spread layout,
the same with the reversed index, and the same read most significant bit first. Four runs of three of
them, 3 rounds each, so that every two met twice; µs, the means over all rounds of a build:

| decoder | build | A76 warm / cold / cold p99 | A55 warm / cold / cold p99 | per page written, A76 / A55 |
| --- | --- | --- | --- | --- |
| as now | 1 | 4.94 / 11.79 / 21.93 | 13.03 / 60.36 / 84.26 | 16.70 / 56.97 |
| as now | 2 | 4.93 / 11.95 / 21.63 | 13.09 / 61.43 / 85.62 | 16.69 / 57.35 |
| per core, spread | 1 | 4.93 / 9.39 / 16.08 | 13.18 / 60.17 / 84.18 | 15.81 / 57.05 |
| per core, spread | 2 | 4.89 / 10.50 / 19.32 | 13.16 / 61.95 / 86.24 | 16.23 / 57.22 |
| per core, `rbit` | 1 | 5.02 / 9.73 / 16.36 | 13.38 / 60.61 / 84.67 | 15.92 / 56.94 |
| per core, `rbit` | 2 | 4.89 / 9.57 / 15.75 | 13.33 / 61.64 / 85.87 | 15.91 / 57.29 |
| per core, most significant bit first | 1 | 4.97 / 9.60 / 16.31 | 13.28 / 61.22 / 85.43 | 15.98 / 57.23 |
| per core, most significant bit first | 2 | 4.88 / 9.60 / 16.04 | 13.21 / 60.73 / 84.93 | 15.91 / 56.65 |

The token table's prefetch only on in-order cores is what makes the A76 faster, 1.3 to 2.6 µs of cold
reads. The layout decides whether that holds: with the codes in one range both builds read cold in 9.57
to 9.73 µs and at p99 in 15.75 to 16.36, in every run; with today's spread layout one build read in 9.39
and 16.08, the other in 10.50 and 19.32, twice. The spread layout touches 55 of the 128 lines, the
codes in one range 42.5, and for some reason the spread one depends on where the module's tables
land. Most significant bit first and the reversed index are the same on the phone, 9.60 against 9.57
and 9.73. On the A55 all four are within its noise, cold 60.2 to 62.0 µs; the warm reads with the
reversed index are 0.2 µs slower than without, most significant bit first 0.1.

So the order of the bits gives the layout that holds without `rbit`, on every CPU and with one
decoder, at no cost on the PC. Kept, with the token table prefetched only on in-order cores, decided by
`read_cpuid_id()` in arm64 kernels, and the token table at 11 bits: with this, 10 bits gave the A76
nothing and the A55 2 to 2.6 µs of cold reads for 4.8 bytes per page. format.md, `tools/seqlz-ref/seqlz_ref.py`,
the tests and the bit by bit page read most significant bit first now; `seqlz_ref.py` agreed with
`seqlz_decode()` on 1800 pages from two dumps, 1040 valid and the others with a flipped bit or cut
short.

## How tight the bits are: ANS would give 0.3% at most, the offsets have 2%, 16 literal tables 0.1% to 2%

Status: not built, 2026-10-06. Now: "Offset 2 in 1 bit, multiples of 8 below 2048 in 8" (14 Oct) kept a changed class layout; "Offset classes without bits" (13 Oct) not kept. Tables retrained since.

*`seqlz-fast-lit` is about 4% above `zstd` 3 in bytes. Is there room in how tightly it packs the bits,
without a slower parse?* `tools/seqlz-bound/bound.c` compresses every page of a dump, counts the bits of
each kind of field, and checks per page that they add up to the compressed size; `bound.py` puts next to
each kind the bits of Huffman codes fitted to that same dump, without a length limit, and the entropy of
the dump's own counts. Fitted codes minus the entropy is what a coder with fractional bits, ANS as in
`zstd`'s FSE, could take off with the same model. `seqlz`'s codes minus the fitted ones is what the
tables lose by being fixed, trained on other pages and limited to 11 and 10 bits. Bytes per page, of the
pages zram keeps compressed:

| | desktop 1 | desktop 2 | phone 10-03 | phone 10-04 |
| --- | --- | --- | --- | --- |
| all | 911.5 | 1174.2 | 648.4 | 792.2 |
| tokens | 200.2 | 252.7 | 144.7 | 164.5 |
| of them the escaped ones | 29.9 | 60.2 | 16.5 | 27.0 |
| coded literals | 264.4 | 493.1 | 145.4 | 215.0 |
| raw literals | 284.1 | 227.5 | 254.3 | 296.8 |
| offset bits | 138.0 | 175.6 | 86.7 | 95.6 |
| length values, codes and extra bits | 18.3 | 17.0 | 12.4 | 15.0 |
| headers and fill bits | 6.4 | 8.3 | 4.8 | 5.3 |
| ANS could take off, tokens, length values and coded literals | 2.4 | 3.5 | 1.4 | 1.9 |
| the fixed tables lose, the same | 14.4 | 75.7 | 4.6 | 6.4 |
| the entropy of the offsets, by class | 118.1 | 156.4 | 70.5 | 80.5 |

* **ANS: 0.2% to 0.3%.** Huffman codes fitted to a dump are 1.4 to 3.5 bytes per page above its
  entropy. Not worth a coder whose decoder is a state machine on every symbol.
* **The tables: little on three dumps, 76 bytes on desktop 2,** 22 in the tokens and 54 in the coded
  literals, against tables fitted to desktop 2 itself, so an upper bound. Its literals fit the 8 tables
  badly, which more literal tables fix, see below. Its tokens fit badly too: 30 escaped tokens per page,
  16 bits each.
* **The offsets: 15 to 20 bytes per page, 2%,** stored as plain bits where their entropy is less.
  Class 1, the offsets 1 to 15 in 4 bits, carries about 2 bits: offset 2 is 39% to 48% of it and offset
  8 30% to 45%. Classes 3 and 5 give 2 to 7 bytes each. Getting that needs a code for the offset, a
  second lookup per sequence on the decoder's chain, or classes for the frequent offsets in the token,
  which grows the token's alphabet; "Offset classes from a histogram" found two more classes worth 0.1
  points at most. Classes for the offsets 2 and 8 alone are worth more, 5.8 to 9.2 bytes per page,
  but not a format change, see below.
* **Raw literals:** one Huffman table fitted to all of them would take 12 to 17 bytes per page off,
  6%, but per page they do not save 1/16 and 51 bytes, which is why they are raw.

**16 literal tables instead of 8.** Byte 2 holds the table in 4 bits, the width of the stream sizes in
bits 4 to 6, bit 7 stays zero. Trained on the same pages, with the same k-means, zsmalloc bytes per page
of all pages:

| literal tables | desktop 1 | desktop 2 | phone 10-03 | phone 10-04 | compress cycles, hot loop | decode cycles |
| --- | --- | --- | --- | --- | --- | --- |
| 8, as now | 1002.8 | 1312.3 | 705.3 | 896.3 | 21 609 | 7350 |
| 8, trained again | 997.1 | 1308.8 | 707.3 | 896.9 | | |
| 16 | 994.1 | 1283.8 | 704.9 | 893.0 | 23 137 | 7343 |
| 32 | 990.3 | 1279.5 | 699.1 | 889.0 | 26 453 | 7451 |

16 tables store 8.7, 28.5, 0.4 and 3.3 bytes per page less than now, 3.0, 25.0, 2.4 and 3.9 less than 8
tables trained the same way. The decoder is as fast, it still looks up one table per page, and needs 26
KiB more for the tables, once, not per CPU. The encoder counts the literals in 16 tables, 2 adds per
literal instead of 1: 7.1% more compress cycles on the PC, perf over the 2000 page sample of the first
dump, CPU 2 at 4.5 GHz, median of 3. 32 tables save about 4 bytes more on every dump, for 22% more
compress cycles, and take the last 2 free bits of byte 2.

On the phone 16 tables cost more than they save. The Mi 9T, 20 000 pages of phone 10-04 in zram, 5
rounds with the order of the codecs rotated, both codecs in modules built the same way:

| Mi 9T, means of 5 rounds | bytes per page | write A76 | write A55 | time per page written A76 | A55 |
| --- | --- | --- | --- | --- | --- |
| 8 literal tables, as now | 936.9 | 12.75 µs | 36.52 µs | 15.93 µs | 57.22 µs |
| 16 literal tables | 935.0 | 13.18 µs | 38.53 µs | 16.51 µs | 59.24 µs |

1.9 bytes per page for 2.0 µs more per write on the A55, 5.5%, and 0.43 µs on the A76: about 1 byte
per µs, where the A55 trades at 6 to 12. The writes of each codec stay within 1.4 µs of each other over
the 5 rounds on the A55, within 0.3 µs on the A76. Not built.

**Offsets 2 and 8 as classes of their own: 0.6% to 0.9% smaller, the decoder 1% to 3% slower, not
built.** Class 1 spends 4 raw bits on offsets of which 2 and 8 are 70% to 85%. With a class each,
without raw bits, the token says the offset, and the other offsets below 16 go to the class of 8 raw
bits, which they share with 16 to 255. 7 classes instead of 6, 3584 tokens instead of 3072, the
escape still sends 12 bits. `tools/seqlz-bound/seqs.c` writes the sequences of every page,
`offsets.py` prices layouts of the classes on them: the token with an 11-bit Huffman code and an
escape, trained on the other three dumps, plus the raw bits. Bytes per page against today's layout:

| layout, model | desktop 1 | desktop 2 | phone 10-03 | phone 10-04 |
| --- | --- | --- | --- | --- |
| offsets 2 and 8 as classes, 8 classes | -9.1 | -4.8 | -7.7 | -6.3 |
| 2 and 8 in one class with 1 raw bit, 7 classes | -7.5 | -3.7 | -6.3 | -5.1 |
| 2 and 8 as classes, the rest of 1 to 15 in 8 bits, 7 classes | -9.1 | -5.5 | -7.3 | -5.6 |
| ... and multiples of 8 from 256 to 2047 in 8 bits, 8 classes | -11.2 | -6.6 | -8.7 | -7.1 |
| multiples of 4 as classes of their own, 8 classes | +0.5 | +2.0 | -0.8 | -1.0 |

Built, the 7 classes in that order: the last offset, 2, 8, below 256, below 4096, multiples of 8 below
256 and below 4096. Tables trained the same way as the ones of today, on
`train-resident-phone1003`, which gives the tables of today again for 6 classes. zsmalloc bytes per
page of all pages, and the hot loops on the PC as above, median of 5:

| | desktop 1 | desktop 2 | phone 10-03 | phone 10-04 | compress cycles | decode cycles |
| --- | --- | --- | --- | --- | --- | --- |
| 6 classes, as now | 1002.8 | 1312.3 | 705.3 | 896.3 | 21 755 | 7414 |
| 7 classes | 993.6 | 1306.5 | 698.1 | 890.4 | 21 793 | 7620 |
| 8 classes, the multiples of 8 from 256 to 2047 in 8 bits | 991.6 | 1305.2 | 696.7 | 889.0 | 22 191 | 7690 |

The model was right within 0.3 bytes. The decoder's entry for the classes 2 and 8 has no raw bits and the
offset's log2 in the field of the shift, so the offset is `shift ? 1 << shift : last` where it was
`last`: 3 more instructions per sequence on the A55 and the A76, `tst`, `lsl` and `csel`. The first
try nested that into the existing select, and gcc made it a branch: 8392 decode cycles, 13% more. The
encoder's class went through `off == 2` and `off == 8` first, which made gcc branch on `off >= 256`,
since those two only exist below it: 5.9% more compress cycles. The two offsets as 2-bit fields of
the constant `0x10020`, shifted by the offset up to 15, give the same class without the branch.

On the Mi 9T, as for the literal tables above, 6 rounds of the three, the order rotated:

| Mi 9T, means of 6 rounds | bytes per page | write A76 | warm read A76 | cold read A76 | time per page written A76 | write A55 | warm read A55 | time per page written A55 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 6 classes, as now | 936.9 | 12.61 µs | 4.89 µs | 9.49 µs | 15.84 µs | 36.55 µs | 13.31 µs | 57.83 µs |
| 7 classes | 931.3 | 12.73 µs | 4.96 µs | 9.54 µs | 15.98 µs | 36.90 µs | 13.50 µs | 57.78 µs |
| 8 classes | 931.3 | 12.81 µs | 5.01 µs | 10.18 µs | 16.27 µs | 37.33 µs | 13.63 µs | 58.49 µs |

7 classes store 5.6 bytes per page less. The warm read is 1.4% slower on both cores, 0.07 and 0.19 µs,
the write 0.12 and 0.35 µs. A run of 5 rounds before, 6 against 7 classes only, gave 0.06 and 0.17 µs
on the write. With the warm read's difference in place of the cold one, that is 0.1 to 0.2 µs per page
written on the A76 and 0.2 to 0.4 µs on the A55, for 5.6 bytes: 28 to 56 bytes per µs and 14 to 28,
the A55's above the 6 to 12 it trades at. That assumes the cold read loses what the warm one does,
which is not measured: the cold read of the A55 moves by up to 4 µs between rounds and does not tell
the two apart, and the time per page written of the A76 is within the 0.66 µs that the placement of a
module moves it. The 8 classes compress 1.4 bytes per page less than 7 on the PC, but in zsmalloc on
the phone they took the same memory, and the encoder needs more work for the extra class, 2% more
compress cycles on the PC, 0.4 µs per write on the A55: not worth it.

Not built: 0.6% is too little for a format change and a 1.4% slower read. The read is slower for sure,
any gain in time per page written is within the noise, and the change would touch `format.md`, the
reference decoder, the tests, both sets of tables and the visualisation pages, for 3 more instructions
per sequence in the decoder and a class rule written around gcc. Should the token's alphabet change for
another reason, the two classes cost little on top.

## seqlz: `lz4`'s matches, Huffman coded sequences with static tables

Status: kept, 2026-09-23. Now: Codecs `seqlz`/`seqlz-hc` (lz4/lz4hc matches coded again) removed in "seqlz simplified". Own matcher: "The compressor: seqlz-fast". Format since: one repeat offset, class in token ("seqlz, third decoder round"), coded literals.

*Kept, the most promising format so far: less memory than `zstd -1` and faster to decode than it. Still
1.4 µs slower than `lz4` at cold p99.* Code: `src/seqlz.{h,c}`, `src/zram_seqlz.c`,
`bench/seqlz_train_main.cpp`.

The estimate above, built. The matches come from the kernel's `lz4` (`seqlz`) or `lz4hc` level 3
(`seqlz-hc`); the prototype takes their output apart and codes it again, so its compression time
says nothing about a real encoder yet. Like `lz4`'s token, literal length and match length share one
symbol, capped at 15 and 31, Huffman coded with at most 11 bits; longer lengths add a value from a
second table, offsets are symbols with extra bits and three repeat offsets like `zstd`'s. Everything
goes into one bitstream, read least significant bit first. Literals stay raw. The tables are compiled
in, 577 bytes of code lengths, trained on the resident pages and not on the zram dump.

Full run on all pages, CPU 2 at 4.5 GHz, one process:

| codec | Σ zsmalloc cost | cold p50 / p99 | Δ cold p99 | warm p99 | compress p50 / p99 |
| --- | --- | --- | --- | --- | --- |
| `lz4` | 34.5% | 1160 / 2740 ns | | 2350 ns | 2.3 / 4.2 µs |
| `lzo-rle` | 32.4% | 1160 / 2790 ns | +50 [+30, +60] | 2290 ns | 2.0 / 4.6 µs |
| `zstd -1` | 26.9% | 2680 / 4790 ns | +2050 [+2030, +2070] | 3910 ns | 5.2 / 10.4 µs |
| `seqlz` | 27.0% | 2230 / 4290 ns | +1550 [+1540, +1570] | 3090 ns | 4.5 / 8.1 µs |
| `seqlz-hc` | 25.2% | 1970 / 4110 ns | +1370 [+1360, +1390] | 3020 ns | 11.0 / 16.0 µs |

* **Memory better than estimated.** The estimate with separate symbols said 27.3% and 25.4%; with the
  token, which also sees how the two lengths go together, it is 27.0% and 25.2%.
* **The tables carry over.** Tables trained on the zram dump itself gave the same sizes as the ones
  trained on resident pages (measured with the earlier three-symbol format).
* **Decoding.** Per page, decoding only (`--decode-loop`, `perf stat`): `lz4` 4760 cycles and 11 700
  instructions, `zstd -1` 11 500 and 39 600, `seqlz-hc` 9800 and 32 200. `seqlz` decodes at 3.3 to 3.7
  instructions per cycle, `lz4` at 2.5; it is bound by the chain of dependent steps per sequence
  (lookup, shift, next lookup) and by 156 mispredicted branches per page, `lz4` has 94.

How the decoder got there. The first rows are warm p99 of the quick benchmark, the later ones cycles per
page of the decode loop, measured with `perf stat` and AMD's IBS sampling per source line:

| change | warm p99 | cycles per page (`seqlz`) |
| --- | --- | --- |
| first version: a symbol, then its extra bits; byte loops for matches, `memcpy` for literals | 5590 ns | |
| 8 and 16 byte copies, with a pattern step for offsets below 8 | 5550 ns | |
| one table entry gives code length, extra bits and base; repeat offsets with conditional moves | 5570 ns | |
| fast copies up to 8 or 16 bytes before the page end, not only where the whole run fits | 4780 ns | |
| the first 16 bytes of literals and matches copied without a loop, like `lz4` | 4560 ns | 14 160 |
| decoding 32 sequences, then copying them (dropped) | 6110 ns | |
| one bitstream instead of three | | 15 610 |
| a signed bit count, no clamping and no flag per value | | 14 010 |
| one token for both lengths, like `lz4`'s; 321 instead of 65 bytes of tables | 3420 ns | 10 930 |
| one refill per sequence, invalid codes checked after the loop | 3110 ns | 10 880 |

* A run to the end of the page went byte by byte, and with offset 1 every byte waited for the store
  before it. The slowest 1% of pages took 5700 ns there, where `lz4` took 500.
* Decoding in batches made it worse; the stack arrays and the second loop cost more than the overlap
  gains.
* The kernel flags have `-fsanitize=shift` and `-fsanitize=bounds-strict`; the decoder had 65 of these
  checks, `lz4`'s 18. Without them the instruction count was the same, they are not in the hot path.
* One stream instead of three was meant to take load off the registers: three bit readers are 15
  values, and the profile showed them loaded and stored on the stack. It did not change the
  instruction count and cost 10% of cycles, so the three streams apparently overlapped. It stays for
  the token, which needs the lengths and the offset in one order anyway.
* The token was the step that mattered: two table lookups per sequence instead of three, 22% fewer
  cycles, and it saved memory.
* The kernel flags compile for the x86-64 baseline without BMI2, so every variable shift has to go
  through register `cl`.

### Second round: branches, tails and table sizes

Status: kept, 2026-09-23. Now: Three repeat offsets replaced by one in "seqlz, third decoder round". "zram: prefetch the compressed data" found the harness let the branch predictor learn each page and changed bench/harness.cpp. Token table still 11 bits (SEQLZ_TOKEN_BITS).

`seqlz-hc` after the second round, against the state above. First the decode loop
(`--decode-loop 11`, 20 000 sampled pages, median per page over the loops), warm, and cold with 2 MiB of
other data read and the page and output flushed before each decode:

| `seqlz-hc` | warm p50 | warm p99 | cold p50 | cold p99 |
| --- | --- | --- | --- | --- |
| first round | 2230 ns | 4150 ns | 3080 ns | 4960 to 5070 ns |
| second round | 1880 ns | 3350 ns | 2670 to 2740 ns | 4160 to 4290 ns |
| `lz4` | 1130 ns | 2420 ns | 1500 ns | 2690 ns |
| `zstd -1` | 2730 ns | 4600 ns | 3380 ns | 5340 ns |

The full run of the harness sees less: cold p50 1830 against 1970 ns, cold p99 4090 against 4110 ns,
warm p99 3240 against 3020 ns, Δ cold p99 against `lz4` +1380 ns [+1360, +1400] as before. The two
measurements differ in what runs between two decodes: in the harness the other codecs, in the loop
the same decoder. This is not resolved. Σ zsmalloc cost is 25.2% and 27.0% as before.

What was tried, in the order it was measured, with the branch stack of Zen 4 (`perf record -j any,u`)
for the mispredicted branches per source line, and the decode loop for p99:

* **The compiler turns `?:` into branches.** The match length value "without a branch" and the
  selection of the repeat offset were both compiled to branches, 30% and 28% of all mispredictions.
* **Masks instead cost more than they saved.** They halved the mispredictions, 155 to 68 per page, and
  added 15 000 instructions per page: 9400 to 12 000 cycles. At 3.4 to 3.9 instructions per cycle,
  instructions are as expensive as mispredictions here.
* **Rarer escapes: a token of 512 symbols**, 4 bits literal length and 5 bits match length, so a
  match length value follows 8.5% of the matches instead of 18.7%. Same memory, 9400 to 9180 cycles.
* **The repeat offsets in an array of four**, the offset and the move to front as lookups: no
  branch, few instructions. 89 mispredictions per page, fewer than `lz4`'s 94, and p99 4230 to 3570 ns.
* **Only complete prefix codes** (Kraft sum exactly 1): every bit pattern starts a code, and the
  decoder does not need to check for one that does not. The checks were 6% of the instructions.
* **The mean is not the tail.** Copying 32 bytes of every match without a loop made the mean faster
  and p99 slower, 3570 to 4150 ns: the slowest pages have many short matches. Back to 16 bytes. That
  is why the decode loop reports percentiles per page, not only cycles per page from `perf stat`.
* **Tables have to stay in L1.** The 512-symbol token with codes up to 12 bits needs a decode table
  of 8 KiB; with the three value tables that was 20 KiB, and the cold p99 was 650 ns worse than with
  256 symbols. With codes up to 11 bits, 4 KiB, cold p99 went from 5070 to 4350 ns, without costing
  memory. Codes of lengths and offsets are limited to 9 bits now, 2 KiB per table; that did not change
  the time, but it is 6 KiB less per device.
* **Short offsets** with lz4's trick, four bytes one by one and four from a position in a table: fewer
  mispredictions, but more cycles, the load after four single-byte stores waits for them. Building
  the first 8 bytes in a register and storing them once is a little faster, and kept.

Next for the decoder: find out why the harness and the decode loop disagree on cold p99.

### The compressor: seqlz-fast

Status: kept, 2026-09-23. Now: Hash of 5 bytes since "zram: prefetch the compressed data"; growing step removed in "The matcher without its step: writes 1% to 3% faster". C3 now a guard, not a gate (CLAUDE.md).

*Kept, but still 1.3 to 1.5 times as slow as `lz4`; `plan.md` C3 allows 1.2.* Code: `seqlz_find` and
`seqlz_compress` in `src/seqlz.c`, codec `seqlz-fast`.

Until here the prototype took `lz4`'s or `lz4hc`'s output apart and coded it again. `seqlz-fast` has
its own matcher, greedy like `lz4`'s fast mode: at every position the last offset and one candidate
from a hash of 4 bytes, the step growing with the distance to the last match. The hash table has
16-bit positions and is cleared for each page. Each sequence is coded as soon as it is found; literals
go to the front of the buffer, the bitstream behind the room of a page of literals and is moved in at
the end. zram's buffer has two pages, and that is always enough: at most 31 bits per 4 bytes of page,
so at most 3972 bytes of bitstream, and 4076 fit behind the literals, for any tables. Its own tables
are trained on its own matches. Per CPU: an 8 KiB hash table, `lz4` has 16 KiB.

| codec | Σ zsmalloc cost | compress p50 / p99, page in cache | compress p50 / p99, page cold |
| --- | --- | --- | --- |
| `lz4` | 34.5% | 2260 / 4190 ns | 3930 / 7540 ns |
| `seqlz-fast` | 26.4% | 3070 / 6390 ns | 4950 / 10 030 ns |
| `zstd -1` | 26.9% | 5300 / 10 380 ns | 7590 / 12 370 ns |
| `seqlz` (`lz4`'s matches, coded again) | 27.0% | 4850 / 9150 ns | 7550 / 13 810 ns |
| `seqlz-hc` (`lz4hc` 3's matches) | 25.2% | 11 290 / 16 770 ns | 17 490 / 29 950 ns |

"Page in cache" is the full benchmark on the whole corpus, which compresses right after reading the
page; "page cold" is the compress loop (`--decode-loop 11 --compress`), 20 000 pages one after the
other, so each page comes from memory. For zram, reclaim swaps out pages nobody used for a while, so
the cold column is probably closer, but that is not measured. The first round got `seqlz-fast` to
3790 / 8090 and 6010 / 11 590 ns, the second round (next section) to the numbers in the table.

* **Memory:** 26.4%, less than `zstd -1`. Checking the last offset first is worth 0.5 points, tables
  trained on its own matches 0.1.
* **The matcher alone cost more than all of `lz4`:** 22 000 cycles per page without the encoding,
  before the change below, `lz4` 17 200 with everything. After it, the encoding is about 40% of the
  time.
* **Three branches per position mispredicted almost twice as often as `lz4`'s one.** Reading both
  candidates and deciding with one branch (the last offset and a table entry always point into the
  page, so both may be read): mispredictions 539 to 329 per page, p99 of the cold loop 15.4 to 12.6 µs.
  With the page in cache the extra reads cost 7%.
* **One pass instead of three** (matcher, literals, bits): 27 700 to 26 300 cycles per page.
* **Tried and dropped:** looking only at every 2nd, 4th or 8th position, aligned or not: 28.2% to
  41.1% memory, the unaligned matches matter. A faster growing step: 4% faster at 0.7 points more
  memory. Without the last-offset check or without extending matches backwards: no faster, more
  memory.
* The slowest pages are not the incompressible ones, those go by at 670 ns. They are pages of 1.5 to 3
  KiB output with many sequences: `seqlz-fast` needed about 118 cycles per sequence, `lz4` 73.

### The compressor, second round: fewer instructions

Status: kept, 2026-09-23. Now: Hash of 5 bytes kept later for kernel write p99 -10% ("zram: prefetch the compressed data"); second and third repeat offsets dropped in "seqlz, third decoder round".

Measured with `perf stat` on CPU 2 at a fixed 4.5 GHz, as the difference of 22 and 11 loops of
`--decode-loop --compress` over the 20 000 pages, so per page and without the setup. At the start
`seqlz-fast` needed 25 594 cycles and 70 135 instructions per page, `lz4` 17 203 and 30 266. The IPC
was 2.74 against 1.76, so it is the number of instructions, not stalls. Now it is 21 300 to 21 450
cycles and 61 500 instructions, 1.24 times `lz4`. Each step, in the order it was done:

* **Repeat offsets in three variables instead of an array:** 25 594 to 25 225. With computed indices
  the array has to live in memory.
* **Encoder arrays of a power of 2 entries, indices and shifts masked:** 25 225 to 25 064, 4.7% fewer
  instructions. The kernel builds with `-fsanitize=bounds-strict` and `-fsanitize=shift`, and each
  check the compiler cannot prove away is a compare and a branch.
* **The hash table cleared for each page:** 25 064 to 23 327, 7%. An 8 KiB `memset` is cheaper than
  checking at every position whether the entry is before it; `lz4` in the kernel clears its 16 KiB for
  each page too. The output got a bit smaller, 491 809 373 bytes instead of 491 913 153.
* **Code and length in one `u32` per symbol, one flush per sequence:** 23 327 to 22 848. After a flush
  the accumulator holds at most 7 bits, token, match length value and offset add at most 51.
* **The first 16 bytes of a match compared without a branch:** 22 848 to 21 916, mispredictions 293
  to 280 per page. Of the mispredictions, 66% were the decision whether a position matches, which is
  the nature of the method, and 29% the loop in `count`: 76% of the matches are shorter than 12 bytes,
  13% are 20 bytes or longer. Now only those take a branch.
* **Positions instead of pointers in the matcher:** 21 916 to 21 786. The end is a constant.
* **Token and offset in one put, unless there are length values between them:** 21 786 to 21 233.

The matcher alone, with the encoder replaced by a sum, needs 17 300 to 17 900 cycles, as much as all
of `lz4`. It finds 226 matches per page in 763 positions, `lz4` writes 232 sequences. The encoder adds
about 4000 cycles, even though matcher and encoder in one loop leave the encoder no registers: all its
state lives on the stack.

Tried and dropped:

* **Two passes**, the matcher into an array and then the encoder: 24 257 instead of 22 848 cycles.
  Mispredictions went from 293 to 319 per page: the branches of the encoder lose the history of the
  matcher's branches, which predicted them.
* **Second and third repeat offset packed into one register, the first from the matcher:** 21 757
  instead of 21 300, more instructions than the spills it saves.
* **A hash of 5 bytes:** 20 746 cycles, 2.6% faster, but 26.9% instead of 26.4%.
* **Hash table of 11 bits:** the same speed and 0.2% more bytes. 13 bits: 1.2% slower, 0.1% fewer
  bytes.
* **8 bytes of literals copied without a check** (in the page they never reach the end): fewer
  instructions, but 21 644 cycles, the branch for longer literals mispredicts.
* **Telling the compiler that a match has at least 4 bytes**, so the checks for the last sequence drop
  out: 2% fewer instructions, 3.7% more cycles. `__builtin_expect` on the length values: no change.
  Small changes like these move the register allocation, and with it the result by 2 to 3%, which
  makes small steps hard to measure.
* **Not tried:** dropping the second and third repeat offset. They are 11% of the matches, which would
  cost about 30 bytes per page, 0.7 points. Checking the last offset only right after a match: 41.6 of
  its 50.2 hits per page are 1 or 2 bytes behind a match, but it would save 1.5% at most.

Next for the compressor: with the page in cache p99 is still 1.53 times `lz4`, cold 1.33. The matcher
alone is as expensive as all of `lz4`, so that is where the rest has to come from.

### The compressor, third round: ideas from the literature

Status: not kept, 2026-09-23. Now: Only the last offset as repeat entered the format in "seqlz, third decoder round"; the byte format was built as "bytelz: `seqlz-fast`'s matcher". Recompression: "Recompression, measured, not pursued".

*Nothing kept yet. The encoder is no longer the problem, the matcher is: alone it costs as much as all
of `lz4`.* Three searches through papers, blogs and codecs (fast LZ match finding, memory page
compression, cheap entropy encoding) gave a short list, measured here the same way as the second round.
Cycles per page, `seqlz-fast` at 21 450 to 21 600 before, `lz4` 17 100.

**Which pages make the p99.** `--decode-loop --compress --out` now writes the time and length per page,
and the full benchmark writes them anyway. With the page in cache, 70% of `seqlz-fast`'s p99 pages
have 2 to 3 KiB of output, where it is 1.49 to 1.50 times `lz4`; pages of 1 to 2 KiB are 1.42 to 1.46.
Pages that zram stores raw (3625 bytes and more) take 1952 ns and are 0.2% of the p99 pages, so
stopping early on them, as Google's far memory does, would not change the p99. The cost is per
sequence.

| idea | source | cycles per page | Σ zsmalloc cost |
| --- | --- | --- | --- |
| before | | 21 599 | 26.4% |
| hash of the next position before this one is decided | [zstd #2749](https://github.com/facebook/zstd/pull/2749), +16% at level -1 there | 21 481 | the same bytes |
| two positions per round, one branch for both | the same | 21 653 | 26.4% |
| byte oriented format, lz4-like encoder | Bloom's LZNib, Oodle Selkie | 20 289 | 29.4% |
| only the last offset as a repeat, tables retrained | zstd's fast mode | 20 557 | 26.6% |
| ... plus a 20-bit tag in each table entry, 4096 × `u32` | Bloom's cache tables, lzav | 21 468 | 26.6% |
| ... tag, 2048 × `u32` | | 21 347 | 26.7% |
| ... plus the offset code as `(offset << length) + base[symbol]` | libdeflate | 20 492 | the same bytes |

* **Pipelining the hash** does nothing on Zen 4: the core already computes ahead, the loads of the
  next position do not wait for the branch of this one. Two positions per round save branches but
  need more instructions. On an in-order Cortex-A55 both could look different; not measured.
* **Byte oriented formats** are costed exactly by `seqlz-lz-analysis --codec seqlz` on
  `seqlz-fast`'s matches: a token byte with 3 bits of literal length, 3 of match length and 2 for the
  offset (the last, the one before, 1 byte, 2 bytes) is the best at 29.4%, tied with 2 / 4 / 2, with a Huffman coded token
  byte 28.0%, `lz4`'s own layout 34.2%. The encoder of the 29.4% format has 43 300 instructions per page
  instead of 55 000, but 356 mispredictions instead of 279, from the offset mode and the varints. It is
  1% faster for 3 points more memory.
* **Only the last offset as a repeat** needs no format change, the decoder still has three. The
  encoder keeps one offset instead of three and does not compare or move them: 4.8% fewer cycles,
  5600 fewer instructions. The second and third repeat offsets were 11% of the matches; with tables
  trained for it the output grows by 0.9%, 496 209 760 instead of 491 809 373 bytes. With the additive
  offset code, p99 of the cold loop is 9590 ns instead of 9990, `lz4` 7550: 1.27 times.
* **A tag in the table**, so that a miss needs no load from the page: more mispredictions (312 and 317
  instead of 277), a second branch for tags that match but bytes that do not, and 16 KiB of table miss
  L1 more often.
* **The additive offset code** writes the same bytes with 1100 fewer instructions, but the cycles are
  within the noise.
* **Not tried:** zram's recompression (`lz4` at swap-out, `seqlz` later for idle pages from user
  space) changes what the project is, not the codec. A dictionary table shared read-only by all CPUs
  is for C4. Offsets relative to a running base, so that the table is not cleared: the second round
  measured the check for stale entries as 7% slower than the `memset`.

The matcher alone needs 17 300 cycles and 32 400 instructions per page at IPC 1.81, `lz4` all
together 17 100 and 30 300 at 1.77. `lz4`'s encoding hides in the cycles its matcher waits, ours does
not quite, but even a free encoder would leave `seqlz-fast` at `lz4`'s speed and not below.

### seqlz, third decoder round: one repeat offset, offset class in the token, and why cold is slow

Status: kept, 2026-09-23. Now: Status "not merged yet" is stale: both are the current format. Classes now 0 to 5 ("Offset 2 in 1 bit, multiples of 8"); 10-bit token retried in "The token table in 10 bits again".

*Kept on the branch, not merged yet.* Decode cycles per page with `perf stat` (`--decode-loop`), cold
with `tools/quick-bench.sh`.

| step | Σ zsmalloc cost | decode cycles | cold p50 / p99 | warm p99 |
| --- | --- | --- | --- | --- |
| `seqlz-fast` before | 26.4% | 10 479 | 2840 / 5720 ns | 3310 ns |
| one repeat offset instead of three | 26.6% | 8758 | | |
| the offset's class in the token, raw offset bits | 27.0% | 8168 | 2830 / 5560 ns | 3050 ns |
| ... and the page and the output prefetched | 27.0% | 6306 | 1640 / 3270 ns | 3030 ns |
| `lz4` | 34.5% | 5100 | 1640 / 3540 ns | 2370 ns |
| `lz4` with the same prefetches | 34.5% | | 1030 / 2710 ns | 2380 ns |

* **One repeat offset:** the move to front of three cost the decoder 17% of its cycles, and the
  other two were only 11% of `seqlz-fast`'s matches. Mispredictions 124 to 89 per page, `lz4` has 94.
* **The offset's class in the token:** class 0 the last offset, 1 below 256 in 8 raw bits, 2 below
  4096 in 12, right after the token. So one table lookup per sequence and not two on the chain from
  token to token. The token has 1536 symbols then, and with 11 bits each of them needs at least
  1/2048 of the code space, 75% of it together: 27.5% instead of the estimated 26.6%. Package-merge,
  the optimal length limit, gave the same token bits as halving the counts (106.6 against 106.7
  million, 90.6 without a limit), so it is the limit, not the method. A 12-bit token table (8 KiB)
  gives 27.0%. Fewer symbols with 11 bits: 3 / 5 bits for ll / ml 26.9% at 8599 cycles, 4 / 4 27.0%
  at 8482.
* **The bitstream before the literals**, so that the first token is in the header's cache line: no
  change of the cold latency, reverted.
* **Why cold is slow:** with only the compressed page and the output flushed, as the harness does, a
  page costs `lz4` 10 913 cycles and `seqlz-fast` 15 173, with the same cache misses (97 and 101 per
  page) and mispredictions. Prefetching the compressed page first did nothing. Prefetching the 64 lines
  of the output for writing first: 11 567. The writes into cold lines were the wait, and with 2.4
  times the instructions of `lz4` fewer of them overlapped.
* **But `lz4` gets the same from the prefetches:** 1030 / 2710 ns. Against that, `seqlz-fast` is 560
  ns slower at cold p99, in all 5 runs. The prefetch belongs into zram, before any decompression, not
  into the format. Whether the destination page is cold in a real page fault is not measured: the page
  allocator may hand out a page that was just freed and is still in the cache.

**More decoder experiments**, against `lz4-prefetch`, the kernel's `lz4` with the same prefetches
before it (a codec of the benchmark for this comparison). Cycles on 2000 pages whose compressed data
fits into L3 (`zram0-sample2000`): with 20 000 pages the loop reads from memory, and the result moved by
up to 20% between processes. With 200 pages the branch predictor learns the pages: `lz4` then
mispredicts 1.6 times per page instead of 98.

* **Where the time goes**, by leaving parts out (wrong output, but the loop does not check it): the
  match copies are 7100 instructions, about 2700 cycles and 63 of the 91 mispredictions per page, the
  literal copies 4600 instructions and 500 cycles. The rest, bit reader, tokens and checks, is 113
  instructions per sequence; `lz4` needs 55 for everything. Sampling instructions had put half of them
  into the match copy, wrongly: the samples pile up behind its loads.
* **Tables cold**, 2 MiB of other data read before each page (`--decode-loop --cold`), 3 runs each:
  the 12-bit token table 2670 to 2830 / 3920 to 4070 ns, the 11-bit one 2460 to 2530 / 3690 to 3780,
  `lz4` 1520 / 2720. Prefetching the tables at the start: about 100 ns less, within the scatter.
* **Tried and slower:** the match copy with a bound computed once, 16 bytes per step for offsets of 16
  and more, the pattern stored without loads for offsets 1, 2 and 4: 9193 cycles instead of 8410,
  mispredictions 91 to 115. 32 bytes without a loop for offsets of 32 and more: 9223, 108. Decoding in
  batches, 32 sequences into an array, then their copies: 10 667, 136 mispredictions, cold p99 1820 ns
  behind `lz4-prefetch`. Every branch split mispredicts, and the copies' branches lose the history of
  the decoding branches that predicted them.

**Rare tokens escaped, and smaller tables.** With an escape, only the frequent tokens get a code, a
rare one is the escape's code and 11 raw bits; the escape has at most 8 bits, so the encoder's bound of
31 bits per 4 bytes holds. The trainer tries how many tokens get a code and keeps the fewest bits.
Decode cycles as the median of 5 processes on `zram0-sample2000`, cold as `--decode-loop 5 --cold`:

| change | Σ zsmalloc cost | decode cycles | cold p50 / p99 |
| --- | --- | --- | --- |
| 1536 tokens, 12-bit table | 27.0% | 8168 | 2670 to 2830 / 3920 to 4070 ns |
| 1536 tokens, 11-bit table and the escape | 26.8% | 8480 | 2490 to 2500 / 3690 ns |
| four offset classes, 4 × class raw bits: below 16, 256, 4096 | 26.7% | 8237 | |
| the encoder's token table with 16-bit entries (4 KiB) | 26.7% | | |
| length values with codes of at most 8 bits (1 KiB tables) | 26.7% | | 2400 to 2420 / 3600 to 3620 ns |
| no count of the sequences, the last one fills the page | 26.6% | 8107 | 2380 to 2410 / 3560 to 3600 ns |

A 10-bit token table: 0.16% more bytes, cold 40 ns faster, within the scatter, 6 more mispredictions:
dropped. The full benchmark on the whole corpus after these changes:

| codec | Σ zsmalloc cost | compress p50 / p99 | decompress cold p50 / p99 | warm p99 |
| --- | --- | --- | --- | --- |
| `lz4-prefetch` | 34.5% | 2260 / 4190 ns | 1040 / 2650 ns | 2360 ns |
| `lz4` | 34.5% | 2260 / 4190 ns | 1260 / 2900 ns | 2360 ns |
| `seqlz-fast` | 26.6% | 3110 / 6490 ns | 1540 / 3130 ns | 2880 ns |
| `seqlz-hc` | 25.6% | 10 950 / 15 920 ns | 1390 / 3270 ns | 3030 ns |
| `zstd -1` | 26.9% | 5180 / 10 270 ns | 2580 / 4640 ns | 3890 ns |

`seqlz-fast` has less memory than `zstd -1` and decodes 33% faster than it at cold p99, 8% slower than
the kernel's `lz4` and 18% slower than `lz4` with the prefetches.

**With clang**, which builds Android's kernels, and the same kernel flags: decoding `lz4` 5107
cycles per page (gcc 5268), `seqlz-fast` 8449 (8192), `bytelz` 7808 (7276); `seqlz-fast` needs 34 108
instructions instead of 31 176, `bytelz` 25 137 instead of 23 467, with the same mispredictions.
Compressing, `lz4` 16 860 (17 105), `seqlz-fast` 20 687 (21 025). So with clang the decoders are 4 to
8% further behind `lz4` than with gcc; the kernel numbers above are gcc's.

## bytelz: `seqlz-fast`'s matcher, a byte oriented format

Status: not kept, 2026-09-23. Now: Removed 7 Oct 2026 (57fb8fb); "Not evaluated yet" (line 7656) still says it stays for arm64. Off the Pareto front after the refill change in "zram: prefetch the compressed data". Trained byte tokens in lz4's decoder, 19 Oct: [the decoder with the page prefetched](decoder.md#the-decoder-with-the-page-prefetched-on-the-mi-9t-seqlz-1-075-µs-slower-than-lz4-on-the-a55-not-41-byte-tokens-from-a-trained-table-not-kept), not kept.

*Kept for arm64, out of the default comparison.* In the kernel VM of 25 September no exchange rate makes
`bytelz` the best choice on either dump (see [The designs by the score](score.md#the-designs-by-the-score)); the
same holds for `seqlz-fast` on the second dump, and on the first only from 172 to 211 bytes per us. Both
stay for the little cores of arm64, where a byte format or raw literals may beat the Huffman coded ones
of `seqlz-fast-lit`; if they are not the best choice there either, `bytelz` goes. `tools/plot-codecs.py`
and its run in the README leave both out.

*Earlier: close to `lz4` warm, but 1.33 times as slow at cold p99 in both directions.* Code:
`explore/bytelz.c`, format in `explore/bytelz.h`, codec `bytelz`. The matcher and the literal and match
copies are shared with `seqlz` in `src/page_lz.h`.

The question: `plan.md`'s goal is `lz4`'s speed in both directions at `zstd`'s ratio. `seqlz` has the
ratio, but its Huffman codes cost in both directions. The third compressor round costed byte oriented
formats on `seqlz-fast`'s matches, and the best one gets 29.4%: a token byte with 3 bits of literal
length, 3 bits of match length and 2 bits for the offset (the last one, the one before, 1 byte, 2
bytes), extensions as 7-bit varints, literals inline, no header. Does it decode like `lz4`? C1 asks for
8% less than the better of `lz4` and `lzo-rle` (32.4%), so at most 29.8%: `bytelz` just makes it.

| codec | Σ zsmalloc cost | decompress cold p50 / p99 | warm p99 | compress p99, cold loop |
| --- | --- | --- | --- | --- |
| `lz4` | 34.5% | 1770 / 3430 ns | 2370 ns | 7540 ns |
| `seqlz-fast` | 26.4% | 2840 / 5720 ns | 3310 ns | 10 010 ns |
| `bytelz`, first version | 29.4% | 2330 / 4870 ns | 2490 ns | 10 630 ns |
| `bytelz` | 29.4% | 2160 / 4560 ns | 2430 ns | 9560 ns |

Decompression with `tools/quick-bench.sh`, compression with `--decode-loop 11 --compress`. Per page
with `perf stat`, decoding: `lz4` 5135 cycles, 12 400 instructions, 94 mispredictions; `bytelz` first
7671, 28 400, 141; now 7155, 23 100, 145. Compressing: `lz4` 17 200 cycles and 30 300 instructions,
`bytelz` first 22 200 and 61 400, now 21 000 and 51 200 at 307 mispredictions, `seqlz-fast` 21 600.

**Why decoding is slower than `lz4`:**

* **Mispredictions, 145 against 94 per page.** From the branch stack: 29% whether the match length
  has an extension, 26% the branch into the general match copy, 16% the end of its loop, 10% whether
  the literal length has one. With 3 bits for ml - 4, 25% of the matches have an extension, with
  `lz4`'s 4 bits 13% would: of `seqlz-fast`'s matches 59% are 4 to 7 bytes, 16% 8 to 10, 12% 11 to 18
  and 13% longer. Of the literal runs 82% are shorter than 3, 11% 3 to 6.
* **Instructions, 23 100 against 12 400**: two repeat offsets, offsets of 0, 1 or 2 bytes, extensions
  of 1 to 3 bytes, and the checks for the end of input and page.
* **Not the code size:** in the loop with 2 MiB of other data between the pages, both miss the
  instruction cache 5 times per page. The harness's cold decode only flushes the compressed page and the
  output, with a warm decoder, and there the gap is 380 ns larger than warm: not explained yet.

**What helped the decoder:** far from the end of input and page, the same steps without bounds checks,
16 bytes of literals copied without a loop, and matches of up to 16 bytes with an offset of at least 8
in two 8-byte copies (the second after the first is stored, it may read what the first wrote): 7671 to
7155 cycles. **What did not:**

* an `lz4`-like short path only for sequences without extensions: 8935 cycles, its entry branch
  mispredicts for a quarter of the sequences;
* extensions read without a branch: 17 409 cycles with both, 8844 with only the one of ml, although
  mispredictions fell to 97 and 118. The position of the next token then waits for the loads of the
  extension, where a predicted branch does not wait;
* the offset selected with masks instead of a small array: 8192.

**Why compressing is slower than `lz4`:** the matcher alone costs as much as all of `lz4`, and the
encoder adds 84 instructions per sequence where `lz4` needs about 25. Written without branches, the
extensions cost 20 instructions each, with branches 22 200 became 21 000 cycles. The rest is the
compiler: the encoder's state lives on the stack, the last sequence's path is merged into the loop, and
the rarely used byte loop for literals became a vectorized one with alignment checks.

**Token layouts, costed** (`seqlz-lz-analysis --codec seqlz`, token classes, on the 20 000 page
sample): the 256 token values split into classes, each with fields for literal length and match length
- 4, with or without an extension, and one kind of offset: the last one, the one before, 1 byte, near
(k bits in the token and 1 byte, as `lzo`'s M2) or 2 bytes. A search from `bytelz`'s layout changes one
field at a time and keeps what gets smaller, with each extension counted as w bytes more, because each
is a branch in the decoder:

| w | Σ zsmalloc cost | ll extensions | ml extensions | layout (ll / ml bits, e: with extension) |
| --- | --- | --- | --- | --- |
| `bytelz` | 29.33% | 8.0% | 25.0% | last, before, byte, word, each 3e / 3e |
| 0 | 28.93% | 15.1% | 18.9% | last 2e/3e, before 2e/4e, byte 2e/4e, word 3e/3e, near3 1e/1e |
| 0.5 | 28.96% | 8.4% | 19.4% | last 2/3e, before 2e/4e, byte 2/4e, word 3e/3e, near2 1e/2e |
| 1 | 29.02% | 8.5% | 17.3% | last 3e/2, before 2e/4e, byte 2/4e, word 3e/3e, near2 1e/2e |
| 2 | 29.07% | 8.0% | 16.2% | last 3e/2, before 1/5e, byte 2/4e, word 3e/3e, near2 1e/2e |

So a better layout is worth at most 0.4 points of memory, and cuts the sequences with an extension from
33% to about 24%; with `lz4`'s 4 bits 13% of the matches would still need one. `lzo`'s near matches
help little here, because 49% of the offsets already fit into 1 byte.

**One class per offset kind**, every field with an extension, so that the class follows from the
offset and the encoder stays free of branches: the best of four is 28.76% (last 3e/3e, before 2e/3e,
byte 2e/4e, near2 1e/3e, word 2e/3e), but 21% of the sequences need an extension of ll and 20% one of
ml, 41% together against `bytelz`'s 33%. A token byte cannot make both rarer: 82% of the literal runs
are shorter than 3, but 59% of the matches 4 to 7 bytes and 13% 19 or longer. `bytelz`'s layout stays.

**Next, from `lzo`:** `lzo` (31.9%) beats `lz4` with its format, not its matcher: a match with an offset
up to 2048, 3 to 8 bytes and up to 3 literals after it costs 2 bytes. 26% of `seqlz-fast`'s offsets are
between 257 and 2048 and cost `bytelz` 2 bytes of offset. A token layout with fewer extensions and such
near matches, decoded through a 256-entry table from token to lengths and offset bytes, should cut
both the mispredictions and the memory; `seqlz-lz-analysis` can cost the layouts exactly before
any of it is written.

## Offset classes from a histogram: today's are close, two more give 0.1 points at most

Status: not built, 2026-09-30. Now: Classes changed later in "Offset 2 in 1 bit, multiples of 8 below 2048 in 8" (kept; docs/format.md has classes 0 to 5) and "Offset classes without bits" (not kept).

*Searched offline, not built.* Class 3, offsets from 256 to 4095 that are no multiple of 8, is not
rare: 10.9%, 22.6% and 30.4% of the matches on the three dumps, and 24%, 42% and 50% of the offset
bits. Its offsets are small more often than evenly spread ones: 56% to 61% are below 1024, where an
even spread would give 20%. So a search over layouts: the repeat class stays, the other classes have
boundaries at powers of two, optionally a second family for multiples of 4 or 8, the raw bits as now
or with the class's start subtracted. Cost per sequence: the cross-entropy of the token, `ll`, `ml -
4` and the class, with probabilities from the 12.2 million sequences of the resident pages, plus the
raw bits, priced on 20 000 pages of each dump. 29 539 layouts, 9 seconds. For today's layout the
model gives 12.875 and 15.268 bits per sequence, the encoder spends 13.1 and 15.5: about 0.2 bits
optimistic, it knows no 11-bit limit and no escapes.

| layout | bits per sequence | against today |
| --- | --- | --- |
| today: 1-15, 16-255, 256-4095, multiples of 8 16-255, 256-4095 | 12.875 / 15.268 | |
| best of 6 classes: the same with 511 instead of 255 | 12.862 / 15.227 | -0.03 |
| best of 8 classes, raw bits as today | 12.770 / 15.158 | -0.11 |
| best of 8 classes, the class's start subtracted: 1-15, 16-255, 256-2047, 2048-4095, multiples of 8 16-255, 256-2047, 2048-4095 | 12.737 / 15.106 | -0.15 |

With 6 classes the token pays for nearly everything narrower classes save in raw bits: 0.7 bytes per
page. Splitting class 3 alone is in the search and is not worth it either. Two more classes give 3.5
and 4.4 bytes per page, about 0.1 points, and that is an upper bound: 4096 tokens instead of 3072
for the same 2048 codes of the 11-bit table means more escapes, which the model does not count. The
subtracted start costs the decoder one addition per sequence. Multiples of 4 are in none of the best
layouts. Not built on its own; a change of the classes needs new tables anyway, so it belongs to
#57.

## Offsets as a bucket code and raw bits: 8 bytes per page less at levels 2 and 3, level 3's reads 19% slower on the Mi 9T's A76, not kept

Status: not kept, 2026-12-20. Now: current.

*An offset of classes 2 to 5 is 5 to 12 raw bits today. Coded as a bucket symbol from a table per
class (its top bits, a log2 bucket with 2 more bits) plus the rest raw, and offset 2 (class 1) without
its bit, the model saved 6.6 to 7.9 bytes per page on every held-out sample. Built for all levels on
20 Dec (`B2c`, a format change, tables trained on the same pages as the others): level 3 857.48 bytes
per page instead of 865.46 (-7.98), level 2 937.61 instead of 945.80 (-8.19), every sample smaller,
for +4600 to +4900 arm64 W, of it +1900 in the decoder. By instructions that is 1.7 bytes per 1000 W,
cheap for a decoder change. In user space on the Mi 9T it is not: level 3's reads on the A76 went from 4.54
to 5.40 µs per page (+19%), `write + 0.73 * read` +1.37 µs (+7.8%) on the A76 and +2.45 µs on the
A55; level 2 +1.60 and +3.48 µs. 8 bytes for 1.37 µs is 5.8 bytes per µs, where level 3
gains about 14 per µs against level 2 on the A76. Not kept. The decoder needs a second table lookup
per non-repeat match, after the token's, which the next sequence waits for: instruction counts do not
see that, and x86-64 decode branch misses went from 117 to 158 per page.* Code: the swarm's
`b2c.diff`, not committed.

**Setup.** As the [four kept changes](level3.md#four-level-3-changes-from-arm64-instruction-counts-054-bytes-per-page-less-09-less-time-per-page-on-the-mi-9ts-a76-and-20-on-its-a55-kept),
against `main` at `101ed6c` with the first of them (`lit_sums()` in two copies), 4 rounds on the
Mi 9T. Model numbers (agent): class 3 alone as a bucket code -5.3 and -4.6 bytes per page on the
desktop dumps, -0.5 to -0.9 on the phone's, one 1 KiB table; class 3 split in the token loses, more
tokens escape.

Compressed bytes per page:

| sample | level 3 before | level 3 `B2c` | level 2 `B2c` |
| --- | ---: | ---: | ---: |
| p1 | 723.01 | 715.53 | 799.85 |
| p2 | 857.66 | 849.93 | 942.80 |
| p3 | 849.03 | 841.15 | 950.96 |
| p4 | 841.13 | 833.06 | 955.81 |
| p5 | 819.99 | 811.81 | 904.17 |
| `zram0` | 911.84 | 902.88 | 942.76 |
| `zram0-2026-09-24` | 1120.32 | 1111.57 | 1176.54 |
| `zram0-2026-09-28` | 1119.50 | 1112.82 | 1169.08 |
| `phone-mi9t-2026-10-03` | 622.40 | 614.19 | 679.85 |
| `phone-mi9t-2026-10-04` | 789.70 | 781.83 | 854.29 |
| mean | 865.46 | 857.48 | 937.61 (945.80 before) |

Mi 9T, user space, µs per page, mean of 4 rounds; difference of W to the base per round, paired:

| core | level | build | bytes (p3) | write | read | W | W - base |
| --- | --- | --- | ---: | ---: | ---: | ---: | --- |
| A76 | 3 | base | 866.89 | 14.333 | 4.537 | 17.645 | |
| A76 | 3 | `B2c` | 858.90 | 15.073 | 5.404 | 19.018 | +1.373 (+1.319 to +1.426) |
| A76 | 3 | copy of base | 866.89 | 14.301 | 4.468 | 17.563 | -0.082 |
| A76 | 2 | base | 946.18 | 9.345 | 3.871 | 12.171 | |
| A76 | 2 | `B2c` | 938.00 | 10.332 | 4.713 | 13.773 | +1.602 (+1.555 to +1.658) |
| A55 | 3 | base | 866.89 | 35.834 | 10.269 | 43.330 | |
| A55 | 3 | `B2c` | 858.90 | 37.058 | 11.946 | 45.779 | +2.448 (+2.204 to +2.621) |
| A55 | 3 | copy of base | 866.89 | 36.304 | 10.304 | 43.826 | +0.496 |
| A55 | 2 | base | 946.18 | 25.531 | 8.486 | 31.726 | |
| A55 | 2 | `B2c` | 938.00 | 27.779 | 10.167 | 35.201 | +3.475 (+3.183 to +3.730) |

The writes are slower too (+0.74 µs at level 3 on the A76): the encoder looks up the bucket symbol and
writes two codes per offset.

Not measured: a kernel; class 3 alone built.

## Four token tables, one per block: level 3 9.8 bytes per page less, the same time on the Mi 9T's A76, 4.4% more on its A55, not pursued

Status: not pursued, 2026-12-20. Now: current; a format change, waits for Martin's decision.

*`zstd` adapts its sequence codes per block; seqlz has one token table. With four, and the block's
choice in two bits, does level 3 get closer to `zstd` 3 on the desktop dumps? Table 0 is today's,
tables 1 to 3 come from a hard EM on level 3's sequences of p1, p2, p4, `zram0` and
`zram0-2026-09-24`. The choice takes bits 13 and 14 of the block's first 16-bit word, which the
literal count (13 bits) leaves free, so it costs no byte; levels 1 and 2 write 0 and keep their
bytes. Level 3 picks the table from its first 16 sequences: 855.08 compressed bytes per page instead
of 864.92 (-9.84; phone pages -6.4 to -9.4, desktop pages -11.3 to -20.1); priced on every sequence of
the block, 852.10. In zsmalloc bytes level 3 is then below `zstd` 3 on 9 of 11 samples and below
`zstd` 9 on the mean of the ten (888.8 against 904.0); on `zram0-2026-09-28` and `zram0-2026-10-22`
(no table saw it) it stays 1.4% and 0.8% above `zstd` 3, from 2.9% and 2.3%. In user space on the
Mi 9T the A76 takes the same time (-0.08 µs per page), the A55 +1.90 µs (+4.4%): 5 bytes per µs where
level 3 gains about 7 per µs against level 2 on the A55. Not pursued for now: a format change, +86 KB
of rodata, and the A55's cost.* Code: the swarm's `05-ktok-vB16-src.diff` (first 16 sequences) and
`05-ktok-vB64-full-tree.diff`, not committed: `seqlz_codes.c`, `seqlz_compress.c`,
`seqlz_decompress.c`, `seqlz_encoder.h`, `seqlz_format.h`, `seqlz_tables.h`, `seqlz_lengths.h`,
`tools/gen-tables/`, `tools/seqlz-ref/seqlz_ref.c`, `docs/format.md`.

**Setup.** As the [four kept changes](level3.md#four-level-3-changes-from-arm64-instruction-counts-054-bytes-per-page-less-09-less-time-per-page-on-the-mi-9ts-a76-and-20-on-its-a55-kept),
against them (`best3`). The decoder takes the table from the selector, `seqlz_tables.token[sel]`, and
prefetches that one only. Rodata +86 KB: 3 more token tables of 20.5 KB with their encode tables, and
the encoder's token costs, 24.6 KB. zsmalloc bytes: the bench's model, the ten samples and
`zram0-2026-10-22`.

Compressed bytes per page, level 3 (a raw page 4096); first N = the table from the block's first N
sequences, all = priced on every sequence:

| sample | kept | first 16 | first 32 | first 64 | all |
| --- | ---: | ---: | ---: | ---: | ---: |
| p1 | 722.23 | 714.75 | 713.43 | 712.61 | 711.85 |
| p2 | 857.08 | 850.05 | 848.66 | 847.68 | 846.77 |
| p3 | 848.36 | 841.28 | 839.83 | 838.96 | 838.04 |
| p4 | 840.72 | 833.49 | 832.09 | 831.26 | 830.51 |
| p5 | 819.25 | 812.88 | 811.44 | 810.50 | 809.56 |
| `zram0` | 911.22 | 899.89 | 898.66 | 897.64 | 896.41 |
| `zram0-2026-09-24` | 1120.10 | 1099.98 | 1098.85 | 1098.06 | 1097.28 |
| `zram0-2026-09-28` | 1119.64 | 1103.76 | 1102.82 | 1102.26 | 1101.84 |
| `phone-mi9t-2026-10-03` | 621.65 | 612.27 | 611.18 | 610.37 | 609.62 |
| `phone-mi9t-2026-10-04` | 788.98 | 782.44 | 781.01 | 780.08 | 779.17 |
| mean | 864.92 | 855.08 | 853.80 | 852.94 | 852.10 |
| `zram0-2026-10-22` | 1181.59 | | | | 1161.97 |

zsmalloc bytes per page:

| sample | `zstd` 3 | `zstd` 9 | `zstd` 19 | `main` | kept | first 16 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| p1 | 817.6 | 790.8 | 738.6 | 759.4 | 758.5 | 750.9 |
| p2 | 938.8 | 909.7 | 850.7 | 887.9 | 887.4 | 880.1 |
| p3 | 951.4 | 923.5 | 862.8 | 882.1 | 881.4 | 874.3 |
| p4 | 954.4 | 927.1 | 867.9 | 876.2 | 875.8 | 868.4 |
| p5 | 900.6 | 871.2 | 810.4 | 852.9 | 852.1 | 845.9 |
| `zram0` | 964.6 | 931.1 | 890.6 | 947.7 | 947.1 | 935.4 |
| `zram0-2026-09-24` | 1163.0 | 1119.7 | 1068.6 | 1170.0 | 1169.8 | 1148.7 |
| `zram0-2026-09-28` | 1118.0 | 1070.7 | 1033.5 | 1150.0 | 1150.1 | 1133.8 |
| `phone-mi9t-2026-10-03` | 692.0 | 663.7 | 614.4 | 646.6 | 645.9 | 636.2 |
| `phone-mi9t-2026-10-04` | 860.7 | 832.8 | 776.9 | 821.6 | 820.9 | 814.0 |
| mean of the ten | 936.1 | 904.0 | 851.4 | 899.4 | 898.9 | 888.8 |
| `zram0-2026-10-22` | 1181.3 | | | 1208.6 | 1208.5 | 1190.5 |

arm64 W (agent's counts, as the kept changes): kept 85 108; first 16 85 849 (+741), first 32 86 154,
first 64 86 725, all 87 660 (+2552); levels 1 and 2 decode +34 for the table pointer.

Mi 9T, user space, level 3, µs per page, mean of 4 rounds; difference of W to the kept changes per
round, paired. Two runs: the first with the choice from the first N, the second with three variants
of the first 16 to find where the A55's time goes:

| core | build | bytes (p3) | write | read | W | W - kept |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| A76 | kept | 866.32 | 14.130 | 4.440 | 17.372 | |
| A76 | first 16 | 856.44 | 14.104 | 4.391 | 17.310 | -0.062 (-0.108 to -0.011) |
| A76 | first 32 | 855.10 | 14.209 | 4.414 | 17.431 | +0.059 |
| A76 | first 64 | 854.20 | 14.342 | 4.422 | 17.571 | +0.199 |
| A76 | all | 853.44 | 14.547 | 4.347 | 17.720 | +0.348 |
| A76 | copy of kept | 866.32 | 14.156 | 4.486 | 17.430 | +0.059 |
| A55 | kept | 866.32 | 35.634 | 10.373 | 43.207 | |
| A55 | first 16 | 856.44 | 37.482 | 10.460 | 45.118 | +1.911 (+1.665 to +2.300) |
| A55 | first 32 | 855.10 | 37.717 | 10.522 | 45.398 | +2.192 |
| A55 | first 64 | 854.20 | 38.024 | 10.474 | 45.670 | +2.464 |
| A55 | all | 853.44 | 38.459 | 10.519 | 46.137 | +2.931 |
| A55 | copy of kept | 866.32 | 35.644 | 10.319 | 43.177 | -0.030 |

| core | build, all first 16 | W - kept |
| --- | --- | --- |
| A76 | as above | -0.080 |
| A76 | table 0 always, the same code path | -0.052 |
| A76 | token costs in 32 bits | -0.069 |
| A76 | 2-byte encode tables and 32-bit costs | +0.347 |
| A55 | as above | +1.896 |
| A55 | table 0 always, the same code path | +0.992 |
| A55 | token costs in 32 bits | +2.072 |
| A55 | 2-byte encode tables and 32-bit costs | +1.731 |

About 1.0 µs of the A55's cost is the code path (the first sequences held in a buffer, the table
through a pointer), about 0.9 µs the switch between tables. Half the tables' size gives back 0.17 µs
on the A55 and costs the A76 0.35.

Model (agent, on level 3's sequences, held-out samples): 4 tables -9.2 to -19.7 bytes per page with
table 0 frozen; 5 random training splits -11.3 on the mean (-8.8 to -19.0); 8 tables -12.3 to -27.7,
+28 KiB of decode tables at 2-byte entries; 2 tables 2 to 5 bytes, and unstable between splits. Level 2
with the same tables would save 8.7 to 20.5 bytes per page (with tables trained on level 2's
sequences 9.7 to 21.3). The choice from the first 64 sequences gets 91% to 96% of the gain of the
best table per block.

Would still need: the clean-room decoders and `seqlz_ref.py` (the fuzzers' `diff` and `gen` targets
stop on the selector bits, which those reject; `decode`, `roundtrip` and `encode` ran clean under ASan
and UBSan), the KUnit table pins, `gen-seqlz-lengths.py`, the kernel copy, tables trained on more than
five samples.

Not measured: a kernel; level 2 with the four tables built; 8 tables built.

## The last sequence without a token: 1.2 bytes per page less, kept

Status: kept, 2026-10-11. Now: Tables retrained without last-sequence tokens in "The tables trained again without the last sequences" (#182). Verdict current.

*The last sequence of a page had a token: its `ll`, `mlf = 0` and class 0, and an `ll` value for 15
literals or more. It told the decoder nothing new. Every match has at least 4 bytes, so once the
literals left are as many as the bytes the page still needs, no match can follow, and the literals left
are the last sequence. The decoder now stops there and copies them, and the encoder writes nothing for
the last sequence. Pages are 1.2 to 1.3 bytes smaller, 0.12% of zsmalloc memory; reads and writes take
the same time in the kernel VM and on the phone. The tables are not trained again.* Code:
`seqlz_decode()` (`end_gap`, the copy after the loop), `encode_emit()`, `seqlz_token()`, both
reference decoders, `bench/seqlz_train_main.cpp`, which counts no token for the last sequence any more;
docs/format.md, the book.

**What the token cost.** The encoder without the last token, the pages only compressed, 20 000 pages of
each dump, the zsmalloc column from a simple model (16-byte classes, pages from 3264 bytes on stored
whole):

| dump | last match fills the page | last token | bytes per page less | zsmalloc |
| --- | ---: | ---: | ---: | ---: |
| first desktop dump | 55% | 9.0 bits | 1.22 | -0.13% |
| desktop, 28th September | 51% | 9.3 bits | 1.28 | -0.10% |
| Mi 9T, 4th October | 64% | 8.7 bits | 1.20 | -0.12% |

On the whole first desktop dump, 455 239 pages, the harness's zsmalloc cost goes from 1084.5 to 1083.2
bytes per page for `seqlz-fast` and from 999.8 to 998.6 for `seqlz-fast-lit`; 35 and 18 pages fewer are
stored as they are. In the kernel VM, 20 000 pages of that dump, zram's `compr_data_size` is 1.17 and 1.18 bytes
per stored page less, and `mem_used_total` 56 KiB less for `seqlz-fast` and 12 KiB more for
`seqlz-fast-lit`: zsmalloc's zspages, a few pages either way.

**Kernel VM**, `tools/zram-vm/run.sh` at `986c24e0fe44`, `MODE=swap`, `BOOTS=3`, CPU 2 at a fixed 4.5
GHz, boost off, gcc 16.2.1, 20 000 pages of the first desktop dump. `main` and three variants of the
change in one boot, the codecs taking turns; they differ only in how the last literals are copied:
with `copy_literals()`, as the slow path does (kept), with `memcpy()`, or one byte at a time. µs, the
range over the 3 boots:

| | swap-out | swap-in, warm | swap-in, flushed |
| --- | ---: | ---: | ---: |
| `lz4` | 6.43 to 6.45 | 3.16 to 3.19 | 3.25 to 3.27 |
| `seqlz-fast`, `main` | 6.84 to 6.86 | 3.56 to 3.59 | 3.74 to 3.77 |
| `copy_literals()` | 6.80 to 6.88 | 3.55 to 3.59 | 3.74 to 3.77 |
| `memcpy()` | 6.82 to 6.83 | 3.59 to 3.60 | 3.76 to 3.80 |
| byte loop | 6.79 | 3.58 to 3.61 | 3.75 to 3.78 |
| `seqlz-fast-lit`, `main` | 7.32 to 7.38 | 3.78 to 3.83 | 3.94 to 3.95 |
| `copy_literals()` | 7.29 to 7.33 | 3.76 to 3.77 | 3.93 to 3.96 |
| `memcpy()` | 7.33 to 7.36 | 3.80 to 3.81 | 3.96 to 3.98 |

`copy_literals()` is `main`'s time. `memcpy()`, a call where `copy_literals()` is inlined a second
time, reads 0.02 µs slower, at the edge of what the boots differ by.

**Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, `COUNTS=1`, `COOL=45`, 3 rounds, 20 000 pages of the
first phone dump, each codec in its own process; µs, and the kernel's instructions per page from
`simpleperf`:

| | A55 warm | A55 cold | A55 instructions | A76 warm | A76 cold | A76 instructions |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `seqlz-fast`, `main` | 11.49 | 29.82 | 344 352 | 4.06 | 7.24 | 342 691 |
| `copy_literals()` | 11.65 | 28.97 | 343 730 | 4.03 | 7.13 | 342 192 |
| `memcpy()` | 11.53 | 28.56 | 343 673 | 3.96 | 7.26 | 341 951 |
| byte loop | 11.39 | 29.65 | 343 833 | 3.96 | 6.98 | 342 291 |
| `seqlz-fast-lit`, `main` | 12.44 | 32.38 | 397 291 | 4.43 | 7.55 | 395 652 |
| `copy_literals()` | 12.53 | 31.94 | 396 813 | 4.38 | 7.92 | 395 179 |

The writes are the same, 28.73 to 28.85 µs on the A55 and 11.06 to 11.14 on the A76. Every variant
runs 400 to 740 instructions per page fewer than `main`. The times move by more than that between
the variants, in both directions. An earlier run with `main` and `memcpy()` alone had `memcpy()`'s cold
reads 0.9 and 1.2 µs slower on the A55 and 0.6 and 0.7 µs on the A76, outside the ranges of the
rounds; in the run above, with the same two modules, `main`'s cold read on the A55 was 1.6 µs slower
than in that one and `memcpy()`'s 1.3 µs faster than `main`'s. One run's cold reads on the phone do not
tell a change of this size, as [Less noise on the phone](measuring.md#less-noise-on-the-phone-one-codec-per-process-and-the-memorys-clocks-fixed)
found for the placement of the code.

**On the PC, userspace**, `tools/quick-bench.sh` on the first desktop dump, both builds with
`SEQLZ_ALIGN_FUNCTIONS`, twice each: the writes 8% faster, 2862 to 2628 ns for `seqlz-fast`, which
the VM's swap-out does not show, and the reads 10 to 50 ns slower at p99. `perf stat` on
`--decode-loop` showed why: the first version of the decoder ran 2.0% more instructions, because gcc
kept `nl` in a second register in the fast path, two `mov`s more per sequence. Comparing `d - lit` with
`end_gap`, computed once, instead of `lit_end - lit` with `d_end - d`, and the copy of the last literals
after the loop, brought that to 0.8% with `copy_literals()` and 0.5% with `memcpy()`; on arm64 every
variant has fewer instructions than `main`.

The 4 KiB tables still count a token for every last sequence, one count per page too many for the
tokens `(ll, 0, 0)`. They change with the next training, together with #182.

## Offset 2 in 1 bit, multiples of 8 below 2048 in 8: 0.3% to 0.8% smaller at the same speed, kept

Status: kept, 2026-10-14. Now: current; on the A55 the encoder's classes 1, 4 and 5 cost 0.26 µs per page for about 5.6 bytes, 19 Oct ([write time on the Mi 9T](phones.md#write-time-on-the-mi-9t-by-part-and-where-zram-runs-there-level-1s-gap-to-lz4-is-the-encoders-arithmetic-96-of-the-writes-on-the-a76)).

*Two of the six offset classes changed: class 1 is offset 2, sent divided by 2 in 1 bit, instead of
the offsets below 16 in 4 bits, and class 5 the multiples of 8 below 2048 in 8 bits instead of all
multiples of 8 from 256 on in 9. The decoder is the same code, only the class constants and the token
tables are new. `seqlz-fast-lit` stores 0.4% to 0.8% less on every 4 KiB dump and 1.3% and 1.6% less
on the 16 KiB ones, and it reads and writes as fast as before on the Mi 9T and in the kernel VM.*
Code: `src/seqlz.h`, the search `tools/seqlz-bound/space.py`.

**Searched.** `space.py` prices a layout as `offsets.py` does, on the 20 000 pages of each of the seven
dumps of [Offset classes without
bits](#offset-classes-without-bits-1-smaller-the-phone-reads-5-to-7-slower-not-kept), the token codes of
each dump trained on the other six. A layout has classes of `b` bits that send the offset divided by
`2^s`, `b` from 1 and `s` from 0 to 3, e.g. 5b<<3 for 5 bits of the offset divided by 8, and, for a
decoder that can send them, offsets without bits from 1, 2, 4 and 8. For each number of classes and each
set of offsets without bits, a greedy search swaps one class for another as long as that saves more than
0.02 bytes per page: 48 searches, about 4 s per layout, 7 hours on 30 cores. Bytes per page of tokens
and offset bits, the mean of the seven dumps, against the classes before, 300.33 bytes:

| classes | only classes with bits | bytes | with offsets without bits | bytes |
| ---: | --- | ---: | --- | ---: |
| 6 | 1b<<1, 8b, 12b, 5b<<3, 8b<<3, kept | -5.15 | 2 and 8b, 12b, 5b<<3, 8b<<3 | -6.34 |
| 7 | 1b<<1, 3b<<2, 8b, 12b, 5b<<3, 8b<<3 | -6.24 | 2, 8 and the same | -7.78 |
| 8 | 2b<<1, 7b, 10b, 12b, 4b<<3, 7b<<3, 9b<<3 | -5.93 | 2, 8 and 6b, 9b, 12b, 5b<<3, 8b<<3 | -8.46 |

The search before found -0.9 bytes for 6 classes with bits. With classes from 2 bits on this one finds
-4.65, with a class of 1 bit for offset 2 -5.15: offset 2 is 7.8% to 8.5% of the offsets that are not
the repeat offset on the phone and desktop dumps, the most frequent one. 8b<<3 instead of 9b<<3 is the
other part of the gain. Each of the 148 single swaps of the kept layout costs 0.30 bytes per page or
more. The 8 classes with bits only were searched from 2 bits on, so that number is not the best there
is.

Offsets without bits need a choice of three in the decoder. With one select, `off = back ? raw : (z ?
1 << f : last)` and `z` and `f` from the token's entry (branch `rep2-offsets`, commit `429ce20`), the
Mi 9T, 20 000 pages of p3, `BUS=1`, against the decoder before: A55 writes 1.0% and warm reads 1.7%
slower, A76 warm reads 2.2% slower; in the kernel VM on x86-64 not slower. That is too much for the
0.3% more that 8 classes would save, not kept.

**Built.** The token tables trained again on the pages of the tables of 13th October; the length and
the literal tables came out the same. Bytes per page as the compressor writes them, every page decoded
again, same-filled pages left out:

| dump | `seqlz-fast` before | after | `seqlz-fast-lit` before | after |
| --- | ---: | ---: | ---: | ---: |
| phone, test session p3 | 1049.3 | 1044.6, -0.45% | 980.6 | 975.9, -0.48% |
| phone, test session p5 | 993.7 | 989.0, -0.47% | 934.5 | 929.8, -0.50% |
| phone, 4th October | 923.8 | 919.1, -0.51% | 873.5 | 868.8, -0.54% |
| desktop, 23rd September | 1054.1 | 1046.6, -0.71% | 969.2 | 961.7, -0.77% |
| desktop, 24th September | 1406.5 | 1401.7, -0.34% | 1209.8 | 1204.9, -0.41% |
| Android 17 emulator | 1082.1 | 1075.2, -0.64% | 1024.3 | 1017.3, -0.68% |
| Android 17 emulator, 16 KiB pages | 2956.0 | 2919.9, -1.22% | 2785.9 | 2749.9, -1.29% |
| resident pages, 16 KiB | 4071.6 | 4011.4, -1.48% | 3882.7 | 3822.4, -1.55% |

zsmalloc's memory, `quick-bench.sh`, is 0.42% and 0.47% less on all of p3 and 0.68% and 0.76% on the
desktop sample of 23rd September. On 16 KiB pages class 5 could reach 8 KiB back with 10 bits; that
stores 0.2% more on the emulator's pages and 0.2% less on the 2052 resident pages, so both page sizes
keep the same classes.

**The speed.** The kernel VM, `MODE=swap`, 3 boots, gcc 16.2.1, against the classes before, and a copy
of the code before as control:

| | swap-out | swap-in, warm | swap-in, flushed |
| --- | ---: | ---: | ---: |
| desktop sample, `seqlz-fast` | -0.9% | -0.2% | 0.0% |
| desktop sample, `seqlz-fast-lit` | -1.0% | -0.3% | -0.4% |
| desktop sample, control | -0.2% | +0.9% | +0.9% |
| p3 sample, `seqlz-fast` | -1.5% | +0.1% | +0.3% |
| p3 sample, `seqlz-fast-lit` | -0.7% | -0.3% | -0.1% |
| p3 sample, control | -0.9% | +0.3% | +0.2% |

The Mi 9T's own kernel, modules with NDK r21e's clang 9, `BUS=1`, 20 000 pages of p3, µs per page:

| | write | warm read | cold read |
| --- | ---: | ---: | ---: |
| A55, `seqlz-fast-lit` before | 34.06 | 12.97 | 32.13 |
| A55, control | 33.94 | 12.99 | 32.17 |
| A55, `seqlz-fast-lit` after | 34.06 | 12.90 | 32.12 |
| A76, `seqlz-fast-lit` before | 12.83 | 4.54 | 7.97 |
| A76, control | 12.80 | 4.53 | 7.77 |
| A76, `seqlz-fast-lit` after | 12.78 | 4.59 | 7.57 |

`seqlz-fast` the same: A55 30.47 against 30.41 and 30.59 for writes, 11.33 against 11.36 and 11.41 for
warm reads. Every difference is within the one between the code before and its copy.

**Shorter offsets instead, not built.** Class 3 in 11 bits, offsets up to 2047, saves 1 bit on about
10 of the 15 offsets per page that go to class 3 on the phone dumps, 1.3 bytes. It loses the 4.5 to 4.9
matches per page that start 2048 bytes or more back, with 92 to 99 bytes of match per page, and the
matcher only takes such a match when there is no closer one. The hash table holds `u16` positions
either way.

## Length values in 5 plain bits again: 0.2 to 0.3% more memory, no read faster, not kept

Status: not kept, 2026-10-10. Now: Revisits "Length values in 5 plain bits instead of their tables" (5 Oct). Verdict current.

*["Length values in 5 plain bits"](tables.md#length-values-in-5-plain-bits-instead-of-their-tables-3-bytes-per-page-more-not-kept)
again, on the decoder of 10th October and timed this time: a length value's symbol in 5 plain bits
instead of a code of the `ll` or `ml` table. The two tables would leave the format, the trainer and the
counts, and the decoder would not prefetch their 32 lines per page. The pages are 1.6 to 2.8 bytes
larger, 0.2 to 0.3%, as before. No read got faster: in the VM within the copy of the same source, on
the Mi 9T within or above `main`; gcc's writes in the kernel 1.8 to 3.0% slower. Not kept.* Code: not
merged.

zsmalloc cost in bytes per page, `seqlz-fast-lit` / `seqlz-fast`, all pages:

| dump | the tables | 5 plain bits |
| --- | --- | --- |
| first desktop dump | 1259.9 / 1449.9 | 1262.4 / 1452.4 |
| second desktop dump | 1239.6 / 1403.4 | 1242.4 / 1406.2 |
| first phone dump | 705.4 / 746.5 | 707.0 / 748.1 |
| second phone dump | 896.9 / 950.3 | 899.0 / 952.3 |

**Kernel VM**, `tools/zram-vm/run.sh` at `e83fe2a` with `VARIANTS`, `MODE=swap`, the backend's
prefetch, CPU 2 at a fixed 4.5 GHz, boost off, 3 boots per kernel, 20 000 pages per dump; `pl` the
variant, `same` the same source as `seqlz` again. The mean over the boots minus `seqlz`'s or
`seqlz-lit`'s, in µs, swap-out / warm swap-in / flushed swap-in, from `tools/zram-vm/variants.py`:

| | gcc 16.2.1, first desktop dump | gcc, second phone dump | clang 22.1.8, first desktop dump | clang, second phone dump |
| --- | --- | --- | --- | --- |
| `pl`, raw | +0.207 / +0.023 / +0.030 | +0.112 / +0.006 / +0.022 | -0.013 / -0.014 / -0.014 | -0.039 / +0.003 / -0.012 |
| `pl`, coded | +0.170 / +0.019 / +0.021 | +0.149 / +0.027 / +0.034 | -0.041 / -0.005 / -0.015 | -0.035 / -0.005 / +0.003 |
| `same`, raw | +0.015 / +0.003 / +0.012 | -0.017 / +0.000 / +0.013 | -0.023 / +0.010 / +0.005 | -0.007 / +0.013 / +0.014 |
| `same`, coded | +0.027 / -0.005 / +0.004 | +0.033 / +0.005 / +0.022 | -0.048 / -0.003 / -0.010 | -0.023 / +0.017 / +0.013 |

gcc's writes are 0.11 to 0.21 µs slower in the kernel only: in userspace, `seqlz-bench-seqlz-fast-lit
--compress` with gcc took 0.8% fewer instructions and 1.5% fewer cycles for the variant, so it is how
gcc lays out `seqlz_compress()` with the kernel's flags, not more work. Not looked into further.

**The Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, 4 rounds, the second phone dump,
NDK r21e's clang 9; `a` and `a2` two modules of `main`. Means in µs, write / warm read / cold read:

| module | A55, raw | A55, coded | A76, raw | A76, coded |
| --- | --- | --- | --- | --- |
| `a`, `main` | 28.58 / 11.28 / 29.69 | 31.66 / 12.30 / 31.35 | 10.96 / 3.93 / 6.88 | 11.96 / 4.30 / 7.51 |
| `a2`, `main` again | 28.72 / 11.27 / 27.76 | 31.61 / 12.21 / 29.45 | 10.93 / 3.84 / 6.86 | 11.86 / 4.36 / 7.50 |
| 5 plain bits | 28.68 / 11.33 / 28.68 | 31.70 / 12.33 / 30.39 | 10.95 / 3.93 / 6.97 | 11.92 / 4.35 / 7.78 |

Within `a` and `a2` but for the A76's cold reads of coded pages, 7.72 to 7.92 µs over the rounds
against 7.21 to 7.84. The 32 lines no longer prefetched did not make the A55's cold reads faster: they
spread by 1 to 2 µs over the rounds and decide nothing. So 0.2 to 0.3% more memory on every page buys
two tables fewer in the format, and no time.

## seqlz-fast-lit by the score: no budget, offsets in steps of 8

Status: partly kept, 2026-09-25. Now: Offset classes changed 14 Oct: "Offset 2 in 1 bit". Coding rule: "Coded literals only where they save 51 bytes" (5 Oct). 16 tables again: "How tight the bits are" (not kept on phone).

By the score of `plan.md` §1.1, `seqlz-fast-lit` now codes the literals of every page where that pays,
and has two more offset classes for offsets that are multiples of 8. In the kernel that is 4.1% and
4.8% less memory than before, 44.6 and 66.8 bytes per page, for 0.19 and 0.41 us more per page
written, 235 and 163 bytes per us. `zstd` 3 is still 3.1 and 17.2 bytes per us further. Four ideas
were measured, two are kept. Where the dumps disagree, the decision is over both together: the mean
bytes and time of the two.

Kernel VM, 20 000 pages per dump, one CPU at a fixed 4.5 GHz, means over the pages, first dump /
second dump, times in us; the first three rows are from one boot per dump, the others from two more,
where `lzo-rle` came out within 0.03 us of the first:

| | bytes per page | write | cold read | us per page written |
| --- | --- | --- | --- | --- |
| `lzo-rle` | 1361.1 / 1678.5 | 5.10 / 5.69 | 2.76 / 2.88 | 6.04 / 6.66 |
| `zstd` 3 | 1012.3 / 1197.5 | 13.39 / 14.39 | 5.31 / 5.56 | 15.20 / 16.28 |
| `seqlz-fast-lit` before | 1079.9 / 1398.6 | 6.55 / 7.08 | 2.84 / 2.90 | 7.52 / 8.07 |
| without the budget | 1059.2 / 1333.7 | 6.60 / 7.30 | 2.72 / 2.82 | 7.53 / 8.26 |
| and offsets in steps of 8, kept | 1035.3 / 1331.8 | 6.78 / 7.50 | 2.72 / 2.87 | 7.71 / 8.48 |
| and 16 literal tables | 1033.2 / 1323.8 | 7.06 / 7.81 | 2.98 / 3.15 | 8.07 / 8.88 |

**Without the budget: 21 and 65 bytes per page, kept.** The budget of #33 kept the literals of pages
with many sequences raw, for C3's p99 of the writes. By the score it cost memory for nothing: on the
first dump the time is the same within the noise, on the second 0.19 us more for 65 bytes, 340 bytes
per us. The reads get faster, 2.72 against 2.84 and 2.82 against 2.90 us, the pages are smaller.
`SEQLZ_LIT_BUDGET` is gone.

**Offsets in steps of 8: 24 and 2 bytes per page, kept.** Memory pages are full of 8-byte aligned
data: of the offsets from 16 to 255 that are not the last one, 72% and 56% are multiples of 8, of those
from 256 on 62% and 41%. The low 3 bits of an offset carry 1.8 and 2.4 of their 3 bits. The two new
classes send such offsets divided by 8, in 5 and 9 bits instead of 8 and 12, which is what LZX's
aligned offset blocks and LZMA's align bits do with a model; here the class is in the token, so the
decoder still has one table lookup per sequence and one more shift. The token has 3072 symbols instead
of 2048, the escape needs 12 bits, and its code got shorter, 4 bits instead of 5: 7 more mispredictions
per page from escaped tokens. Estimated from the offsets alone 17 and 8 bytes per page, measured with
the zsmalloc model 19.0 and 7.4 (the tables retrained, which alone changes nothing: the trainer gives
exactly today's tables for today's format), in the kernel 24 and 1.9. In loops over 2000 pages the
compressor needs 450 to 650 cycles more per page, the decoder 330 to 440: 57 and 110 bytes per us in
userspace. On the second dump in the kernel it is little, 1.9 bytes for 0.22 us, 8.6 bytes per us,
below the step to `zstd` 3 there (17). Over both dumps: 13 bytes for 0.20 us, 65 per us, against 10
for the step from it to `zstd` 3.

**Contexts for the literals, as Brotli's context modeling: 5 to 18 bytes per page, dropped.** Priced
with ideal code lengths, tables per fixed table and context trained on the resident pages, measured on
the dumps, on top of the 8 tables per page. 4 classes of context (0, below 32, below 128, the rest):
the byte before in the page 17.6 and 11.9 bytes per page, the literal before 12.6 and 9.4, the literal
8 before 8.7 and 9.5. Only the last fits the decoder, which decodes the literals in 8 streams before
the sequences and so knows neither the byte before in the page nor the literal before in another
stream. It needs 4 times the decode tables, 64 KiB, and a table choice in each stream's chain. With 2
classes, zero or not: 10.7 and 9.8, 5.0 and 5.5, 4.8 and 6.1. 16 tables get as much without changing
the decoder, see below.

**16 literal tables instead of 8: 2 and 8 bytes per page, dropped, at the edge.** In the model 7.3 and
8.5 bytes, in loops 1300 to 1640 compress cycles more; in the kernel twice the decode tables make the
cold reads 0.26 and 0.28 us slower: 5.6 and 20 bytes per us, over both dumps 13 against 10 for the step
from it to `zstd` 3. On the hull only for lambda from 10 to 13, within the noise of one boot, for twice
the decode tables in the cache of every CPU that reads.

**The 2 newest positions per hash, the longer match wins: 11 bytes per page, dropped.** The same 8 KiB
table as 2 x 2048 entries, so C5 does not change. In the model 10.9 and 11.1 bytes per page, 4400 to
4700 compress cycles more, 1 us, the decoder 80 to 140 cycles faster: about 11 bytes per us, better than
the step to `zstd` 3 on the first dump (3.1), worse on the second (17.2), at the edge over both (10).
Not measured in the kernel.

**The interleaved harness times compression by position.** `seqlz-bench-interleaved` measured
`seqlz-fast-lit` without the budget 1.1 us faster than with it, which is impossible, it does more.
The codec first in `--codecs` compresses up to 1.5 us slower than it does later in the list, also with
the input flushed before each timed compression, so it is not the input in the cache but where each
codec's buffers are. The userspace table in "The designs by the score" has this error in its
compression times, and it explains `seqlz-fast-lit` compressing faster than `seqlz-fast` there. The
decisions here use `perf stat` over loops of one codec per process, and the kernel VM.

Tests: a page of 512 records of 4 literals and 4 equal bytes, one sequence each, which the budget kept
raw, now has its literals coded and is byte for byte what `seqlz_encode_coded()` writes for the same
sequences; the classes of offsets 8, 16, 248, 256, 4088; the reference encoder of the format test
writes the new classes. Mutations, each caught: raw literals for pages of more than 1500 literals (the
new test), the encoder without the new classes (the format test and the parser's bound on words), the
decoder without the shift (every roundtrip).

## Offset classes without bits: 1% smaller, the phone reads 5% to 7% slower, not kept

Status: not kept, 2026-10-13. Now: "Offset 2 in 1 bit, multiples of 8 below 2048 in 8" (14 Oct) kept a change of classes with bits, 0.3% to 0.8% smaller, priced on the same seven dumps; a third repeat offset counted 16 Oct: 1.4 to 1.5 bytes per page more, not built ([third repeat offset](#a-third-repeat-offset-counted-offline-14-to-15-bytes-per-page-more-than-a-second-not-built)); a 2nd and 3rd repeat offset as level 3's matcher candidate, 20 Dec: -1.9 bytes per page for +10 233 arm64 instructions, the format change's bound -2.2 / -3.1 ([twelve parse ideas](matcher.md#level-3-toward-zstd-3-on-the-desktop-dumps-a-second-hash-table-hash-chains-more-repeat-offsets-rules-for-the-candidates-at-most-09-bytes-per-page-per-1000-instructions-not-kept)).

*Eight offset classes instead of six, three of them with no bits after the token: the offset before the
last one (a second repeat offset, as `zstd` has), or the offsets 2, 4 and 8. Tables trained on the same
pages for both, the new classes store 0.6% to 1.2% less than today's on every dump, the emulator's too.
On x86-64 that costs nothing measurable. On the Mi 9T the decoder needs about 8% more instructions,
and reads are 5% to 7% slower: today's offset is a choice of two, the last one or the bits, which
both compilers make one conditional select, and three or more choices need either a branch, which
misses, or masks, 6 to 8 instructions more per sequence.* Code: the branch `rep2-offsets`, commit
`872f122` with the second repeat offset, `e6417e2` with 2, 4 and 8 instead.

**Priced first.** `seqs.c` with the real ll and ml, and a script that prices a layout on them: token
codes of at most 11 bits with the escape, length codes, raw offset bits, each dump priced with codes
trained on the other six (the phone dumps p2 to p5 and of 4th October, the desktop dumps of 23rd and
24th September), 20 000 pages each. Bytes per page against today, the mean of the seven:

| layout | classes | bytes per page |
| --- | ---: | ---: |
| today | 6 | 0 |
| ll and ml with other bits than 4 and 5, today's classes | 6 | +0.2 to +2.2 |
| only classes with bits, the best found | 6 | -0.9 |
| only classes with bits, the best found | 7 | -1.6 |
| 2 and 8 without bits | 7 | -6.0 |
| 2, 4 and 8 without bits, multiples of 8 below 256 and 2048 | 8 | -8.4 |
| a second repeat offset, 2 and 8, multiples of 8 below 128 and 1024 | 8 | -9.7 |

The last two came from a greedy search over 22 candidate classes. Today's 6 classes are within a byte
of the best that has bits in every class but the first; the gain is all in the classes without bits.

**Built.** Tables trained for both layouts on the same pages, the new phone train set, the resident
pages and 200 000 desktop pages of 28th September. `seqlz-fast-lit`, bytes per page:

| | today's classes | second repeat offset | 2, 4 and 8 |
| --- | ---: | ---: | ---: |
| phone, test session p3 | 980.6 | 971.6, -0.9% | 972.7, -0.8% |
| phone, test session p5 | 934.5 | 925.1, -1.0% | 926.7, -0.8% |
| phone, 4th October | 873.5 | 863.9, -1.1% | 865.6, -0.9% |
| desktop, 23rd September | 969.2 | 957.3, -1.2% | 957.9, -1.2% |
| desktop, 24th September | 1209.8 | 1200.6, -0.8% | 1203.1, -0.6% |
| Android 17 emulator | 1024.3 | 1013.6, -1.0% | 1014.2, -1.0% |

**The speed.** The first build was 13% to 15% slower in the kernel VM: gcc 16.2.1 made branches of the
selects, also of selects written as masks, and they missed. Written as arithmetic, with the class from a
table of 2048 bytes in the encoder and the offsets without bits in an array of 8 in the decoder, the
second repeat offset in the VM, `MODE=swap`, 3 boots, against today's classes: desktop dump writes
0.8% faster, reads up to 0.9% slower; phone sample writes 0.8% faster, reads 1.2% slower. On the
Mi 9T's own kernel, module with NDK r21e's clang 9, `BUS=1`, 3 rounds, 20 000 pages of p3:

| µs | write | warm read | cold read |
| --- | ---: | ---: | ---: |
| A55, today's classes | 33.70 | 12.94 | 32.26 |
| A55, second repeat offset | 34.51, +2.4% | 13.81, +6.7% | 33.34, noisy |
| A76, today's classes | 12.71 | 4.48 | 8.15 |
| A76, second repeat offset | 13.02, +2.4% | 4.74, +5.8% | 8.94, noisy |

The offset as one formula for every class, its bits ORed with a value from the array, read as fast.
`simpleperf` on the hot loop, the same 5000 pages decoded 20 times with each: 7.8% more instructions on
both cores, 5 more branch misses per page. 6 instructions more per sequence: `n` needs an `and` now that
its field has 4 bits and not 6, the update of the second offset takes 4, and both offsets go to the
stack for the array. 2, 4 and 8 instead of the second offset, taken from the token's entry: with a
condition clang branched, 2% more instructions and the A76 20% slower; with masks 8% more instructions,
the A55 3.4% and the A76 6.5% more cycles in the hot loop. That one was not timed in the phone's
kernel.

**Longer lengths in the token instead, not kept either.** Where does the decoder's time go, if not into
the offsets? Each page of p3 decoded 7 times alone on the Mi 9T, the fastest time fitted against the
counts of the page (R² 0.86 and 0.88): an escape costs 67 ns on the A55 and 19 on the A76, a length
value for ll 80 and 24, for ml 54 and 12. With 10.6, 6.1 and 11.3 of them per page that is a quarter of
the A55's 7.3 µs. A table of the escaped tokens' entries, built once, made no difference: the cost is
the missed branch, not the entry. Priced with that model, ml with 6 bits in the token and 7 classes that
all have bits was the one layout smaller and faster, -1.0 bytes per page and -173 ns on the A55. Built,
with tables trained the same way: 0.06% to 0.14% smaller, one desktop dump 0.02% larger. In the hot
loop on the Mi 9T the decoder takes 1% fewer instructions but 6% and 10% more branch misses, the A76
1.2% more cycles, the A55 too noisy to tell; compressing takes 6% more instructions. The matches of 35
to 66 bytes stay on the fast path now, and its copy loop of varying length misses where the slow path
did before; 15 escapes per page instead of 12 with 7168 tokens. Code: the branch `ml6-classes7`,
commit `5b967f0`.

**Why not kept.** On x86-64 the classes are free, on the phones, which are what zram runs on, they cost
8 to 24 bytes per µs of time per page written, near where `zstd` takes over. The tables trained again
with today's classes are the cheap part of this: 0.3% to 1.9% smaller than today's tables at the same
speed, and today's six classes are close to the best this decoder gives. Not measured: a branch over the classes without bits on a core that predicts it better, and
whether the 16 KiB tables change any of it.

## A third repeat offset, counted offline: 1.4 to 1.5 bytes per page more than a second, not built

Status: not built, 2026-10-16. Now: current; a 2nd and 3rd repeat offset as level 3's matcher candidate, 20 Dec: -1.9 bytes per page for +10 233 arm64 instructions, the format change's bound -2.2 / -3.1 ([twelve parse ideas](matcher.md#level-3-toward-zstd-3-on-the-desktop-dumps-a-second-hash-table-hash-chains-more-repeat-offsets-rules-for-the-candidates-at-most-09-bytes-per-page-per-1000-instructions-not-kept)).

*`zstd` has three repeat offsets, seqlz one, and a second one was built on 13th October: 0.8% to 1.2%
smaller, 5.8% to 6.7% slower warm reads on the phone, not kept ([Offset classes without
bits](#offset-classes-without-bits-1-smaller-the-phone-reads-5-to-7-slower-not-kept)). What would a
third add? Counted on the sequences of today's matcher, priced as the classes were: a second repeat
offset saves 3.83 bytes per page at level 2 and 3.05 at level 3, a third 1.52 and 1.40 more, about
0.15% of a page. A third makes the offset a choice of four, where three already cost the phone its 6%.
Not built.* Code: `tools/seqlz-bound/seqsrep.c`, `tools/seqlz-bound/reps.py`.

`seqsrep` writes each sequence's token, its offset and the three different offsets before it, the most
recent first, moved to the front when a match takes one, as `zstd` does; `reps.py` gives each repeat
offset after the first a class without bits in front of today's classes and prices the token with codes
trained on the other dumps, plus the offsets' bits, as `offsets.py`. The seven dumps of "Offset classes
without bits", 20 000 pages each, the code of `25317e6`. How often a match takes which offset, and
bytes per page against today, p2 / p3 / p4 / p5 / phone 4th October / 23rd and 24th September:

| | level 2 | level 3 |
| --- | --- | --- |
| matches at the repeat offset | 22.2% to 33.3% | 25.0% to 37.0% |
| at the one before it | 4.9% to 7.1% | 4.0% to 6.3% |
| at the third | 3.3% to 4.7% | 2.8% to 4.0% |
| a second repeat offset | -3.36 -3.55 -3.75 -4.07 -4.14 -3.30 -4.61, mean -3.83 | -3.07 -3.26 -3.65 -3.60 -3.93 -2.26 -1.59, mean -3.05 |
| a second and a third | -4.78 -5.03 -5.46 -5.73 -5.70 -5.13 -5.62, mean -5.35 | -4.38 -4.60 -5.08 -4.92 -5.21 -4.08 -2.87, mean -4.45 |

The matcher looks for a match only at the repeat offset and at the hash table's entry, so these are the
matches it finds anyway that happen to have one of the older offsets. A matcher that also tried the
second and third offsets at every position would find more of them, as `zstd`'s does; not counted, it
is also more time per position.

```sh
cc -O2 -Isrc -o seqsrep tools/seqlz-bound/seqsrep.c src/seqlz_{codes,compress,decompress,default_tables,lit_sets}.c
./seqsrep ~/seqlz-corpus/phone-dump/p3-sample20000.pages p3.L3.seq 3      # and the other six dumps
cd tools/seqlz-bound && python3 reps.py <the seven .seq files>
```

## One level: the codec with level 2 only and a simpler format, 0.06% smaller to 0.02% larger, writes 3% to 4% faster on the Mi 9T, kept

Status: kept, 2027-01-01. Now: current.

*seqlz had three levels, and by the swap cost level 2 is the best of them for the phone and the PC ([level 3's parts](level3.md#the-single-level-none-of-level-3s-parts-makes-seqlz-2-better-by-the-swap-cost-06-to-21-over-eight-sets-of-4-kib-pages-not-kept)). Martin decided
on 1st January 2027 that it gets one level. What can go from code and format when levels 1 and 3 are gone, without a worse swap cost? The literal table of a page's own, the second
table for length values, the field with the width of the stream sizes, and the compressor's second check whether coded literals are smaller. Pages are 0.06% smaller
to 0.02% larger than at level 2 before, a page takes 17% fewer instructions to compress and about the same to decompress. On the Mi 9T, in its own kernel, writes take 3% to 4% less time, and reads from the cache about 1% more. On the PC, in the kernel VM, the swap cost is the same, 52.8 against 53.0. The kernel's copy has 1308 lines
of code instead of 2033, 2478 instead of 3679 with comments.* Code: `src/`, `docs/format.md`; the commit before is the tag `three-levels` (`184d9a8`).

**What changed in the format**, for blocks with coded literals only:

| | with three levels | now |
| --- | --- | --- |
| byte 2, `t` | `code` 0 to 8 in 4 bits, width of the stream sizes in 3, deltas in 1 | table 0 to 7 in 3 bits, deltas in 1, above 15 invalid |
| literal table of the block's own | `code` 8, its 19-symbol table `OWN`, 40 to 100 bytes per table | gone |
| width of a stream's size | in the block | from the number of literals: the bits of the largest size 10 bits per literal can give |
| length values | `LL` and `ML`, one table each | one table, `VAL` |
| shortest block with coded literals | 3 + `w` | 16 bytes, so that the decoder has one check for the header |

**What changed in the code.** `seqlz_compress()` has no level, no size of the destination and cannot fail: it takes `SEQLZ_COMPRESS_BOUND`, 8192 bytes, which
zram's buffer has. `seqlz_decompress()` always gets its work memory, 4112 instead of 6160 bytes; `kmalloc()` hands out 8 KiB for either. `SEQLZ_LEVELS` and its
`#if`s are gone, and with them the builds with 1 and 2 levels in CI. zram refuses a level for seqlz with `-EOPNOTSUPP`, as it does for `lzo`. The series has one patch for the library instead of three.

**Each step**, over the same six samples, bytes per page and instructions per page (x86-64, gcc 16.2.1, `perf stat`, userspace):

| step | bytes | compress | decompress | |
| --- | ---: | ---: | ---: | --- |
| one table for both length values, trained on their summed counts | +0.03% | 0 | 0 | kept |
| the width of the sizes from the number of literals | +0.03% to +0.04% | fewer | 0 | kept |
| coded or raw decided by the sample alone, not checked again on the real sizes | -0.12% | -0.35% | +0.75% | kept |
| the same with a margin of 8 bytes instead of 35 | -0.2% to -0.3% | | +1.4% to +1.9% | not kept: twice the time for what it saves |
| all tables trained again with the final code, same 1 091 983 pages, 128 starts | 0.00% | | | not kept, nothing to gain: eight samples, at most 0.02 bytes per page |
| without offset class 1, offset 2 in 1 bit | +0.5% | | | not kept |
| without offset class 4, multiples of 8 in 5 bits | +0.6% | | | not kept |

Before, the sample only said which pages are worth a try, those with 8 bytes to gain. They were coded, and then checked again with their real sizes, which include the header and the padding of 8 streams, and 35 bytes on top.
Now the sample decides with the 35 bytes, so nothing is coded in vain, and a few more pages have coded literals: raw ones are in 50.1% instead of 52.7% of the pages on p3 and in 44.6% instead of 46.5% on zram0-2026-09-24. Those cost the
decoder 0.3% to 0.5% more instructions, which a cleanup of its code took back.

**All together**, 20 000 pages each, compressed bytes per page (a page that does not compress counts 4096):

| sample | level 2 before | now | |
| --- | ---: | ---: | ---: |
| p3 | 891.51 | 891.19 | -0.04% |
| p5 | 856.92 | 856.52 | -0.05% |
| phone-mi9t-2026-10-04 | 818.27 | 817.87 | -0.05% |
| zram0 | 938.77 | 938.20 | -0.06% |
| zram0-2026-09-24 | 1167.44 | 1167.52 | +0.01% |
| zram0-2026-09-28 | 1156.59 | 1156.83 | +0.02% |

| instructions per page | level 2 before | now | |
| --- | ---: | ---: | ---: |
| compress, p3 | 62 836 | 52 221 | -16.9% |
| compress, zram0-2026-09-24 | 79 274 | 65 604 | -17.2% |
| decompress, p3 | 21 509 | 21 308 | -0.9% |
| decompress, zram0-2026-09-24 | 25 019 | 25 005 | -0.1% |

**On the Mi 9T**, zram in its own kernel (4.14, NDK clang 9, `-O3`), 20 000 pages each, 6 rounds, cores and memory at a fixed clock, µs per page, mean and range.
`control` is the code before, loaded a second time under another name. The A55 runs at 1.80 GHz, the A76 at 2.21 GHz.

| | | write | read, in the cache | read, not in the cache |
| --- | --- | ---: | ---: | ---: |
| p3, A55 | before | 32.01 (31.92 to 32.12) | 12.50 (12.44 to 12.53) | 33.82 (32.97 to 34.53) |
| | control | 32.10 (31.96 to 32.30) | 12.62 (12.54 to 12.71) | 33.58 (32.44 to 34.99) |
| | now | 31.01 (30.92 to 31.28) | 12.76 (12.73 to 12.81) | 34.54 (33.49 to 35.01) |
| p3, A76 | before | 11.27 (11.19 to 11.29) | 4.81 (4.74 to 4.88) | 8.65 (8.26 to 9.13) |
| | control | 11.25 (11.23 to 11.29) | 4.81 (4.75 to 4.87) | 8.26 (7.93 to 8.44) |
| | now | 10.78 (10.74 to 10.80) | 4.84 (4.76 to 4.88) | 8.74 (8.38 to 9.09) |
| phone-mi9t-2026-10-04, A55 | before | 30.15 (30.01 to 30.40) | 11.77 (11.67 to 11.83) | 31.98 (31.03 to 33.03) |
| | control | 30.14 (30.00 to 30.33) | 11.85 (11.79 to 11.90) | 32.88 (31.65 to 34.67) |
| | now | 29.20 (29.07 to 29.46) | 11.92 (11.86 to 11.98) | 32.76 (31.82 to 33.44) |
| phone-mi9t-2026-10-04, A76 | before | 10.65 (10.59 to 10.73) | 4.49 (4.39 to 4.59) | 8.01 (7.70 to 8.26) |
| | control | 10.67 (10.61 to 10.77) | 4.42 (4.39 to 4.45) | 8.08 (7.87 to 8.46) |
| | now | 10.32 (10.27 to 10.42) | 4.50 (4.40 to 4.56) | 8.04 (7.80 to 8.21) |

Against the mean of the two before, writes take 3.1% to 4.3% less time. Reads in the cache take 0.6% to 1.6% more, from the pages that have coded literals now and had raw ones before.
Reads that are not in the cache can't be told apart: the same code loaded twice differs by up to 4.5%.

**In the kernel VM on the PC**, zram as swap, gcc 16.2.1, Ryzen 9 7950X at 3.6 GHz, 3 boots, µs per page and the [swap cost](../swap-cost.md) with `lz4` = 100, lower is better:

| | read, before | read, now | write, before | write, now | swap cost, before | swap cost, now |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| p3 | 4.62 | 4.62 | 7.75 | 7.74 | 52.52 | 51.87 |
| p5 | 4.60 | 4.61 | 7.73 | 7.72 | 50.29 | 50.02 |
| zram0 | 4.57 | 4.59 | 8.21 | 8.26 | 52.90 | 53.33 |
| zram0-2026-09-24 | 4.88 | 4.89 | 9.05 | 9.04 | 56.29 | 56.18 |
| geometric mean | | | | | 52.96 | 52.80 |

So nothing is lost there, 0.3% is about the noise: the same code built twice differs by 0.2%. `zstd` 3 has 105.9 in this run.

**The first version wrote 1% slower on the phone**, on both cores and both samples, although the same source needed 0.9% fewer instructions when built for user space. The kernel's flags made the difference:
without position-independent code clang 9 knows the address of the literal tables as a constant, and with `lit_streams()` inlined it added the table's number to it again for every literal, 4125 instead of 3443
instructions per page for the streams. Before, the table came through a pointer in a struct, which hid that. `lit_streams()` is `noinline` now and gets the table as an argument: 4981 instructions per page for the
literals, 5219 before all of this. So count instructions for the phone with the kernel's flags, `-fno-pic -fno-PIE -mcmodel=large -fno-builtin`, not only with its compiler. x86-64 with gcc has the same count either way.

**`__builtin_memset()` for the 16 bytes that stand for the reference bytes at the start of a page** is what makes the writes faster. The phone's kernel is built with `-fno-builtin`, so a plain `memset()` of 16 bytes is a call there. It runs only for a
sequence that starts in the first 8 bytes of the page, but a call in the encoder's loop takes registers from all of them.
With the builtin a page takes 42 563 instead of 44 027 instructions to compress on arm64 (clang 9, the kernel's flags, p3), on x86-64 the same as before. The same blocks. In the Mi 9T's kernel, same setup, a run of its own:

| write, µs per page | `memset()` | control, the same again | `__builtin_memset()` | |
| --- | ---: | ---: | ---: | ---: |
| p3, A55 | 31.67 (31.41 to 31.85) | 31.88 (31.81 to 31.97) | 30.81 (30.77 to 30.87) | -3.0% |
| p3, A76 | 11.19 (11.16 to 11.20) | 11.23 (11.15 to 11.28) | 10.83 (10.80 to 10.85) | -3.4% |
| phone-mi9t-2026-10-04, A55 | 30.02 (29.94 to 30.15) | 30.17 (30.04 to 30.30) | 29.07 (28.99 to 29.20) | -3.4% |
| phone-mi9t-2026-10-04, A76 | 10.65 (10.57 to 10.72) | 10.71 (10.68 to 10.76) | 10.41 (10.33 to 10.49) | -2.5% |

The last column is against the mean of the two before it. Reads are the same. A kernel without `-fno-builtin` has nothing to gain here.

The charts of the README and of `docs/why.md` are those of [1st January with the deltas](score.md#the-numbers-again-on-1st-january-2027-with-the-deltas-seqlz-2-stores-30-less-than-lz4-in-7-more-time-in-the-vm-08-more-than-zstd-3-in-half-its-time),
drawn again with level 2 only: `docs/plots/codecs-vm.svg`, `codecs-phone.svg`, `seqlz-speed.svg`, `jobs-pc.svg`, `apps-phone.svg`, and `alternatives.svg` from the logs of
[11th November](score.md#all-alternatives-in-one-run-11th-november-no-zstd-level-stores-less-than-seqlz-2-in-less-time-wkdm-on-the-hull-at-the-fast-end). The ones with all levels are `levels-vm-2027-01-01.svg` and `levels-phone-2027-01-01.svg`.

How the writes on the PC got as fast as before, and the cleanup of the code: [the entry on the matcher's loop](matcher.md#the-positions-without-a-match-in-a-loop-of-their-own-the-swap-cost-29-lower-in-the-vm-writes-15-faster-on-the-mi-9ts-a76-the-same-blocks-kept).

Not measured: 16 KiB pages. The book explains the code of the commit before.

```sh
tools/quick-bench.sh build ~/seqlz-corpus/phone-dump/p3-sample20000 out lz4,seqlz
ROUNDS=3 BUS=1 tools/zram-phone/run.sh ...    # the modules seqlz-old (level 2 of three-levels), seqlz-ctl (the same again) and seqlz-end
```
