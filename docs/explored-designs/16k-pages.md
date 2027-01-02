# Explored designs: 16 KiB pages

The entries of one area of the [catalog](../explored-designs.md#catalog). How to read and add them:
[explored-designs.md](../explored-designs.md).

## 16 KiB pages

Status: measurement, 2026-09-24. Now: 16 KiB blocks and their tables removed from `src/` 1 Nov 2026, last in `9ce7148`. Tables retrained on Android 17 emulator dumps: "Android 17 in the emulator" (7 Oct), again 11 Oct. Tuning in "16 KiB pages, tuned". Offset classes changed 14 Oct.

*`seqlz-fast` keeps its lead over `lzo-rle` with 16 KiB pages, `bytelz` falls below C1's 8%.* The page
size of `explore/` is now `SEQLZ_PAGE_BITS` (12 or 14, CMake), with its own tables for 16 KiB
(`src/seqlz_default_tables_16k.inc`): class 3 of seqlz's offsets has as many raw bits as the page,
the length values one bucket more, the escape at most 6 bits so that 31 bits per 4 bytes still fit into
two pages, the hash table 16 KiB like `lz4`'s. There is no zram dump of 16 KiB pages: the corpus is
2088 groups of four adjacent resident pages of the same mapping, 16 KiB aligned
(`resident-16k`), against the same 8352 pages as 4 KiB pages. Our tables are trained on the resident
pages, so they have seen these pages: optimistic for `seqlz`, by about a point on the zram dump.

| codec | 4 KiB | 16 KiB |
| --- | --- | --- |
| `lz4` | 39.2% | 34.6% |
| `lzo-rle` | 36.7% | 32.1% |
| `zstd` (level 3) | 27.8% | 23.5% |
| `bytelz` | 33.2% | 29.8% |
| `seqlz-fast` | 29.4% | 26.1% |
| `seqlz-hc` | 28.0% | 24.2% |
| `seqlz-hc-lit` | 26.6% | 23.2% |

Against `lzo-rle`, `seqlz-fast` needs 20% less at 4 KiB and 19% less at 16 KiB; `bytelz` 9.5% and
7.2%. Every codec gains about 4 points from the larger pages.

Timing with the harness on the 2088 pages (so p99 is about 20 pages), p50 / p99 in ns:

| codec | compress | decompress cold |
| --- | --- | --- |
| `lz4` | 10 210 / 14 540 | 5100 / 12 790 |
| `lzo-rle` | 12 090 / 20 500 | 4570 / 10 120 |
| `zstd` | 35 690 / 55 610 | 11 390 / 16 830 |
| `bytelz` | 17 890 / 29 280 | 5880 / 10 940 |
| `seqlz-fast` | 18 670 / 31 140 | 7600 / 13 130 |
| `seqlz-hc-lit` | 61 470 / 98 430 | 7550 / 13 140 |

Decoding keeps the proportions of 4 KiB pages. Compressing takes 1.8 to 2.1 times `lz4`'s time in the
harness, but in the loop (`perf stat`) 1.32 times its cycles (95 419 against 72 400 per page), `bytelz`
1.24; there `seqlz-fast` mispredicted 1608 times per page against `lz4`'s 1192, a gap it does not
have on 4 KiB pages. The branch stack showed why: for 16 KiB, gcc turned the encoder's offset class
into branches, because of the extra bits of class 3. With the raw bits from a packed constant: 1176
mispredictions, 92 362 cycles, 1.28 times `lz4`. The page, the output and the 16 KiB hash table share
a 32 KiB L1 in the harness, and the matcher's step was tuned on 4 KiB pages: both looked into in
[16 KiB pages, tuned](#16-kib-pages-tuned-c5-does-not-hold-the-literals-in-the-page-would-fix-it-not-kept).

## 16 KiB pages, tuned: C5 does not hold, the literals in the page would fix it, not kept

Status: not kept, 2026-09-30. Now: C5 no longer a hard limit since #203, priced in the score: "Work memory per CPU in the score" (14 Oct). zram's own buffer idea in "Not evaluated yet".

*Built, measured, reverted; the code is in the history of `feat/codec-ideas` (`bfb8e19`).* With 16
KiB pages `seqlz-fast-lit` needs 32 816 bytes per CPU, twice `lz4`'s 16 440: C5, a hard limit, does
not hold. Half of it is the scratch the decoder decodes the coded literals into, a page and 48
bytes. Decoding them into the end of the output page instead removes the scratch: 16 384 bytes per
CPU with 16 KiB pages, 8192 instead of 12 336 with 4 KiB pages. It is not kept, because on 4 KiB
pages it made cold reads 0.08 to 0.22 us slower in the kernel, for memory that C5 does not need
there; decoding into the page only with 16 KiB pages would mean two ways of decoding in the code,
and 16 KiB pages cannot be measured in a kernel on x86-64. The two open questions of the section
above cost nothing to answer: at 16 KiB the matcher without its step is as fast as with it, and a
smaller hash table is not faster.

![16 KiB pages](../plots/pages-16k.svg)

**Into the page.** The output reaches the literals only with its last byte: between the output and
the unread literals there are always exactly the match bytes still to come. So the copies of 16 and
more bytes are safe while that gap has 64 bytes, and only the last few sequences of a page copy
exactly. `decode_literals()` writes its last block of 40 literals through a buffer on the stack, so
that nothing is written behind them. The first version chose the limit of the output, the page or
the unread literals, in every sequence: 5% and 6% more decode cycles on 4 KiB pages. The loop over
the sequences is now an inline function with that choice as a constant, called once for pages with
coded literals and once for the others, so each gets its own loop without the choice.

Decode cycles per page, loops over all pages, the median of 5 processes:

| | 4 KiB, first dump | 4 KiB, second dump | 16 KiB |
| --- | --- | --- | --- |
| scratch | 8669 | 9525 | 34 515 |
| in the page, one loop | 9163 | 10 113 | 35 512 |
| in the page, two loops | 8612 | 9503 | 33 536 |

**In the kernel it is not free.** Kernel VM, 4 KiB pages, 2 boots each against the 2 boots of the
matcher without its step, `r = 0.34`, first dump / second dump: cold reads 2.95, 2.94 / 3.12, 3.14
us before, 3.03, 3.02 / 3.25, 3.22 us after, 0.08 and 0.10 us slower; cold read p99 4860, 4850 /
5050, 5080 ns before, 4970, 4960 / 5280, 5240 after, still below `lzo-rle`'s 5331 and 5739. Writes
and memory are the same. Per page written that is 0.04 and 0.06 us more. In a boot with `lz4`,
`lzo-rle` and `zstd` 3 as well it was 0.14 and 0.22 us per cold read, see "The matcher without its
step against the other codecs". Prefetching the lines the literals go to did not change the cycles
of the cold loop. What makes the kernel slower is not known: in the kernel the output page is cold,
where the scratch was warm, and the decoder has two loops instead of one. With 4 KiB pages the
scratch fit into C5 anyway, so keeping it there and decoding into the page only with 16 KiB pages
would be faster, for two ways of decoding in the code. The literals in the page were built this way
and then reverted, see the top of this section.

**At 16 KiB nothing else is left to tune.** `resident-16k`, 2088 pages of 16 KiB, the tables trained
on them, so the sizes are optimistic; cycles as above, one run:

| | bytes per page | compress cycles | decode cycles |
| --- | --- | --- | --- |
| `lz4` | 5675.6 | 72 196 | 21 610 |
| `seqlz-fast-lit`, `main` | 3877.7 | 99 220 | 34 186 |
| without the step | 3873.8 | 97 931 | 34 374 |
| ... and a 12-bit hash table, 8 KiB | 3882.9 | 97 938 | 34 255 |
| ... and the literals in the page | 3873.8 | 97 931 | 33 608 |
| `zstd` 3 | 3846.3 | | |

Compressing takes 1.36 times `lz4`'s cycles and decoding 1.56 times, about the proportions of 4 KiB
pages. The 12-bit table is 9 bytes per page larger and no faster, the 16 KiB table stays. A 14-bit
table, 32 KiB, would break C5 again. There is no 16 KiB kernel on x86-64, so none of this is
measured in the kernel with 16 KiB pages.

Tests on the branch, gone with the revert: every page with coded literals of the random pages
decodes into an output of exactly a page, filled with other bytes first, so that ASan sees any write
behind it. Mutations, each caught: the fast path with 16 bytes of room to the literals instead of 64
(a crash), the copies of the literals and of the matches bounded by the page and not by the literals
(3 tests each), the last block of literals written straight into the page (ASan, a write behind the
page).
## 16 KiB pages as four blocks of 4 KiB: 7.0% to 8.6% more memory than one block of 16 KiB, measured

Status: measurement, 2026-10-23. Now: again with the single level on 2 Jan 2027 ([one format](#one-format-and-one-set-of-tables-for-blocks-of-4-and-16-kib-nothing-lost-at-4-kib-16-kib-6-to-10-smaller-than-four-blocks-kept)); the emulator's 16 KiB pages are four swap slots of 4 KiB, 28 Dec ([entry](#the-emulators-16-kib-pages-are-four-swap-slots-of-4-kib-on-real-neighbours-four-blocks-cost-11-to-12-not-7-to-9-measured)): on four adjacent pages of a mapping four blocks cost 10.9% to 11.7%; one block of 16 KiB with the 4 KiB tables, 29 Nov: 0.5% to 2.2% more than with the 16 KiB tables ([4 KiB tables on 16 KiB blocks](#16-kib-blocks-with-the-4-kib-tables-05-to-22-more-memory-than-tables-trained-for-them-measured)).

*The question of [plan.md §3.5](../plan.md#35-page-size-is-not-always-4-kib) for a second
series: on a kernel with 16 KiB pages, does zram's backend cut each page into four blocks of 4 KiB,
with the format and tables Linux would already have, or does the library get the format's 16 KiB block
size with its own tables? On the Android 17 emulator's 16 KiB pages, four blocks take 7.7%, 8.6% and
7.0% more zsmalloc memory at levels 1, 2 and 3. Level 3 then stores 2775 bytes per page instead of
2593, 2.4% more than `zstd` 3 instead of 4.3% less. Four blocks compress with 4.8%, 3.2% and 8.0% more
instructions, and decompress with 3.6% more, 1.4% and 4.0% fewer. Their work memory is 16 KiB per CPU
against 48 KiB, which pays only when zram holds little: with 32 CPUs and 64 MiB in zram four blocks
are 74 bytes per page smaller in all, with 8 CPUs or 1 GiB one block is, by 118 to 182 bytes. Not
decided here: one block costs a second block size in the kernel's library, with tables trained on
one emulator, and no phone with 16 KiB pages was measured.*

Code: not committed, the programs are described below; `src/` at `00073f1` (main of 23rd October).

**Setup.** `emu-a17-16k-b`, the measured dump of the Android 17 emulator with 16 KiB pages: 38 396
pages, of which 8 same-filled ones are left out, as zram stores them without zsmalloc. The 16 KiB
tables are trained on `emu-a17-16k-a-train`, the 4 KiB tables on `train-mix-1012`, phones and a
desktop; on the emulator's 4 KiB pages these were within 0.6% of tables trained there
([Android 17 in the emulator](#android-17-in-the-emulator-the-4-kib-tables-fit-the-16-kib-ones-trained-again-26-smaller)).
One block: `src/` built with `SEQLZ_PAGE_BITS=14`. Four blocks: each 4 KiB part compressed alone, a
part that does not compress counted as its 4096 raw bytes, plus 6 bytes for the lengths of three
parts, which the backend has to store with them. Every block decoded back and compared. Memory is
the zsmalloc cost of `bench/zsmalloc_cost.cpp` with 16 KiB pages: `huge_class_size` 14 553, a page at
or above it stored raw. `lz4` and `zstd` 3 on the whole 16 KiB page: Python's `lz4.block.compress()`
in its default mode, as `LZ4_compress_default()`, and `zstandard` at level 3 without a checksum.

| codec | bytes per page | zsmalloc cost | % of a page |
| --- | ---: | ---: | ---: |
| `lz4` | 3952.6 | 4036.0 | 24.63% |
| level 1, one block | 2934.0 | 2999.0 | 18.30% |
| level 1, four blocks | 3160.2 | 3229.5 | 19.71% |
| level 2, one block | 2758.2 | 2819.8 | 17.21% |
| level 2, four blocks | 2997.3 | 3062.9 | 18.69% |
| level 3, one block | 2535.4 | 2593.3 | 15.83% |
| level 3, four blocks | 2714.5 | 2775.0 | 16.94% |
| `zstd` 3 | 2650.2 | 2710.1 | 16.54% |

**Instructions** per 16 KiB page on x86-64, `src/` built with the kernel's flags (`-O3`, no SSE, gcc
16.2.1), `perf stat -e instructions:u` over 3 passes of the first 8000 pages, minus a run that only
loads and compresses them once. The clock of the machine was not fixed, so no times:

| level | one block: compress / decompress | four blocks: compress / decompress | four against one |
| --- | ---: | ---: | ---: |
| 1 | 166 906 / 64 234 | 174 882 / 66 538 | +4.8% / +3.6% |
| 2 | 190 725 / 77 157 | 196 923 / 76 072 | +3.2% / -1.4% |
| 3 | 300 692 / 94 462 | 324 772 / 90 684 | +8.0% / -4.0% |

**Work memory per CPU**, zram's split contexts, as `kmalloc()` hands them out on a kernel with 16 KiB
pages, where its largest cache is 32 KiB: one block needs the 16 384-byte state and the 16 400-byte
scratch, 16 + 32 KiB, four blocks the 4 KiB ones, 8 + 8 KiB. Level 1 has no decompression context, so
16 and 8 KiB. Level 3 with this added as in [plan.md §1.1](../plan.md#11-the-score-memory-against-time-not-bars),
work memory times CPUs divided by the pages in zram, 4096 pages of 16 KiB in 64 MiB, bytes per page:

| | 8 CPUs, 64 MiB | 8 CPUs, 1 GiB | 32 CPUs, 64 MiB | 32 CPUs, 1 GiB |
| --- | ---: | ---: | ---: | ---: |
| level 3, one block | 2689 | 2599 | 2977 | 2617 |
| level 3, four blocks | 2807 | 2777 | 2903 | 2783 |

**Where the 7% go.** Four blocks lose the matches across the 4 KiB borders, offsets up to 16 KiB, and
each block's coder starts again: its hash table and the offset it repeats. Tables trained on these
pages would take at most the 0.6% the 4 KiB tables lost on the emulator's 4 KiB pages.

Not measured: times, on any core; a phone with 16 KiB pages; `lz4` and `zstd` on four blocks, which
lose the same matches; zram's real `mem_used` instead of the cost model.

Commands: the 16 KiB and 4 KiB tables with `tools/gen-tables/gen-tables.sh t16.c
-DSEQLZ_PAGE_BITS=14` and `t4.c`, a program per block size that compresses each page at levels 1 to
3 as one block or four and prints the lengths, `bench/zsmalloc_cost.cpp` with `page_size = 16384` over
them; the instruction counts with the same files built with the kernel's flags.

## 16 KiB blocks with the 4 KiB tables: 0.5% to 2.2% more memory than tables trained for them, measured

Status: measurement, 2026-11-29. Now: done for the format on 2 Jan 2027, with one table for both lengths ([one format](#one-format-and-one-set-of-tables-for-blocks-of-4-and-16-kib-nothing-lost-at-4-kib-16-kib-6-to-10-smaller-than-four-blocks-kept)); the emulator's 16 KiB pages are four swap slots of 4 KiB, 28 Dec ([entry](#the-emulators-16-kib-pages-are-four-swap-slots-of-4-kib-on-real-neighbours-four-blocks-cost-11-to-12-not-7-to-9-measured)); corrected 22 Dec 2026: level 3 on the emulator with two pages of room for the block, most pages of `resident-16k` are training pages of the 4 KiB tables, the commands.

*Can 16 KiB blocks come back without tables of their own, so that one table set serves every block
size? The format depends on the block size in four places: class 3's raw bits, the 12 + P symbols of
the ll and ml tables, the escape's longest code and the decoder's bounds. Only the length symbols
are in a table. Today's 4 KiB counts with ll and ml widened to 26 symbols give the same token,
literal and own tables as today, and length tables with two more symbols, which cost 0.03 bytes per
4 KiB page. On the Android 17 emulator's 16 KiB pages these tables take 0.5%, 2.2% and 0.8% more
zsmalloc memory at levels 1 to 3 than the 16 KiB tables trained on that emulator. Four blocks of
4 KiB took 7.0% to 8.6%. On the desktop's 16 KiB groups it is 0.5%, 0.8% and 0.5%, but the 4 KiB
tables were trained on 97% of those pages. The token and length tables lose 0.4% to 0.6% on both
sets. The literal tables lose 1.6% at level 2 on the emulator, where the 16 KiB ones were trained. So
16 KiB blocks need no tables of their own; whether they come back at all is not decided here.*
Code: not committed; `src/` and `tools/kernel-port/gen-seqlz-lengths.py` of `9ce7148`, the program
below.

**What depends on the block size**, P = 12 for 4 KiB and 14 for 16 KiB, in `src/seqlz_format.h` of
`9ce7148`:

| | 4 KiB | 16 KiB | for one table set |
| --- | --- | --- | --- |
| class 3's raw bits, P | 12 | 14 | nothing, no table |
| ll and ml symbols, `SEQLZ_LEN_SYMBOLS` = 12 + P | 24 | 26 | 26 for every block size |
| the escape's longest code, 31 - P - 12 | 7 | 5 | nothing, it has 4 bits in every table |
| `n`, 15 bits | up to 4096 | up to 16 384 | nothing |
| a stream's size in `w` bits, at most 12 | up to 640 bytes | up to 2560 bytes | nothing |
| decoder bounds: `BLOCK / 4 + 1` sequences, `BLOCK + 16` scratch | | | follow from P |
| matcher hash `SEQLZ_HASH_BITS`, work memory per CPU | 12, 16 KiB | 13, 48 KiB | encoder, not format |

P is not in the block: the caller knows its page size, as it knows the 4 KiB today.

**Setup.** `src/` of `9ce7148`, the last with 16 KiB blocks, built with `-DSEQLZ_PAGE_BITS=14`, gcc
16.2.1 `-O2`, x86-64 user space. The 16 KiB tables are its `src/seqlz_lengths_16k.h`, trained on
`emu-a17-16k-a-train` (11 Oct). The 4 KiB tables come from `gen-seqlz-lengths.py` of `9ce7148` on
its `bench/seqlz_counts_4k.txt` (`train-mix-1012`, the same counts as in today's
`bench/seqlz_counts.txt`), with `ll 24` and `ml 24` padded with two counts of 0 to 26. The generator adds 1 to
every count, so the two new symbols get 8-bit codes. Every block compressed at levels 1 to 3,
decoded back and compared. The compressor gets two pages of room for the block, as zram gives it, and
pages of one repeated 8-byte word are left out, as zram does. Memory is the zsmalloc cost of
`bench/zsmalloc_cost.cpp` with `page_size = 16384`. `emu-a17-16k-b`: 38 388 pages; `resident-16k`:
2052 pages.

| | level 1 | level 2 | level 3 |
| --- | ---: | ---: | ---: |
| `emu-a17-16k-b`, 16 KiB tables | 2999.0 | 2813.4 | 2587.6 |
| `emu-a17-16k-b`, 4 KiB tables | 3015.3, +0.54% | 2874.8, +2.18% | 2607.3, +0.76% |
| `resident-16k`, 16 KiB tables | 4109.5 | 3899.8 | 3751.3 |
| `resident-16k`, 4 KiB tables | 4128.4, +0.46% | 3929.8, +0.77% | 3770.5, +0.51% |

`resident-16k` is no independent second set. Of its 8047 parts of 4 KiB that are not same-filled, 7789
(97%) are in the training pages of the 4 KiB tables, so its rows are too good for them. The 16 KiB
tables never saw these pages. The conclusion rests on the emulator, and there the 16 KiB tables have
the advantage: they were trained on another dump of the same image.

**Corrected 22 Dec 2026.** The first run gave the compressor 16 384 bytes of room, one page, and left out
only pages of one repeated byte, 38 391 pages. At level 3 the encoder writes 6 bytes per sequence
into this room to pick the literals' delta, see `LIT_REC`, and a block that does not fit with them is
compressed without deltas. So level 3 was 8 bytes too large on the emulator: 2595.7 and 2615.0, +0.74%.
The other emulator numbers move by less than 1 byte (2998.8 and 3015.1 at level 1, 2814.3 and 2875.7
at level 2), `resident-16k` is the same with both.

**Where it goes.** The two parts swapped one at a time, the other from the 16 KiB tables, bytes per
page against the 16 KiB tables:

| | level 1 | level 2 | level 3 |
| --- | ---: | ---: | ---: |
| `emu-a17-16k-b`, 4 KiB token and length tables | +16.3 (0.54%) | +16.5 (0.59%) | +14.1 (0.54%) |
| `emu-a17-16k-b`, 4 KiB literal tables | 0 | +45.0 (1.60%) | +5.7 (0.22%) |
| `resident-16k`, 4 KiB token and length tables | +18.9 (0.46%) | +19.3 (0.49%) | +14.3 (0.38%) |
| `resident-16k`, 4 KiB literal tables | 0 | +10.8 (0.28%) | +5.2 (0.14%) |

The token and length tables lose the same on both sets, so that part comes with the block size,
likely from the far offsets of class 3 that a 16 KiB block has more of (not counted). The literal
tables lose 1.6% on the emulator the 16 KiB ones were trained on, and 0.3% on the desktop pages the
4 KiB ones were trained on, so each number favours one side. Tables of their own were 1.4%
and 2.0% smaller at level 2 on the Android 13 and 15 emulators with 4 KiB pages too ([five new
populations](tables.md#the-tables-on-five-new-page-populations-tables-of-their-own-12-smaller-at-level-2-07-at-level-3-kept-as-they-are)).
At level 3 a block takes its own table where a fixed one fits badly.

**At 4 KiB** the 26 symbols give one ll and one ml symbol a code 1 bit longer: 278 292 bits on the 1
091 983 training pages, 0.03 bytes per page, counted from `bench/seqlz_counts.txt`, not measured on
the samples.

Not measured: times, in user space or the kernel; a phone or a Raspberry Pi 5 with 16 KiB pages; 8
KiB blocks (P = 13); one table set trained on a mix of 4 and 16 KiB pages; a 16 KiB population that
neither table set was trained on.

```sh
# in a copy of 9ce7148; without sed and gen-seqlz-lengths.py it has the 16 KiB tables
sed 's/^\(ll\|ml\) 24 \(.*\)/\1 26 \2 0 0/' bench/seqlz_counts_4k.txt > counts4k-as16.txt
python3 tools/kernel-port/gen-seqlz-lengths.py --extern counts4k-as16.txt > src/seqlz_lengths_16k.h
# after the lengths: the tables are built from them
tools/gen-tables/gen-tables.sh t16.c -DSEQLZ_PAGE_BITS=14
gcc -std=gnu11 -O2 -DSEQLZ_PAGE_BITS=14 -Isrc -c t16.c src/seqlz_*.c
g++ -std=c++20 -O2 -DSEQLZ_PAGE_BITS=14 -Isrc -I. -o own16 own16.cpp bench/zsmalloc_cost.cpp *.o
./own16 emu-a17-16k-b.pages <level>
```

`own16.cpp`:

```cpp
#include "bench/zsmalloc_cost.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
extern "C" {
#include "src/seqlz.h"
}

int main(int argc, char** argv) {
    static unsigned char page[SEQLZ_BLOCK_SIZE], c[2 * SEQLZ_BLOCK_SIZE], out[SEQLZ_BLOCK_SIZE];
    static unsigned char scratch[SEQLZ_MEM_DECOMPRESS];
    static seqlz_state st;
    auto model = bench::zsmalloc_model({.page_size = SEQLZ_BLOCK_SIZE});
    auto* f = argc == 3 ? std::fopen(argv[1], "rb") : nullptr;
    if (!f) return 2;
    double cost = 0;
    long n = 0;
    while (std::fread(page, sizeof(page), 1, f) == 1) {
        if (!std::memcmp(page, page + 8, sizeof(page) - 8)) continue; // same-filled
        unsigned const len = seqlz_compress_block(&st, page, c, sizeof(c), std::atoi(argv[2]));
        if (!len || seqlz_decompress(c, len, out, scratch) || std::memcmp(page, out, sizeof(page))) return 1;
        cost += model.cost(len);
        n++;
    }
    std::printf("%ld pages, %.1f bytes per page\n", n, cost / n);
}
```

## 16 KiB blocks with only a literal table of their own: 0.9% more memory at level 3, the fixed tables stay, not built

Status: not built, 2026-11-29. Now: the emulator's 16 KiB pages are four swap slots of 4 KiB, 28 Dec ([entry](#the-emulators-16-kib-pages-are-four-swap-slots-of-4-kib-on-real-neighbours-four-blocks-cost-11-to-12-not-7-to-9-measured)); corrected 22 Dec 2026: 1.2% more, not 0.9%, and most of it is a limit of the encoder: where every block may take a table of its own it is 0.4%.

*A 16 KiB block has 4 times the literals of a 4 KiB one, so the description of its own table, about
60 bytes, costs a quarter as much per literal. Can 16 KiB blocks do without the 8 fixed literal
tables? No: level 3 with only a table of its own, from 64 literals and priced against raw literals
instead of the best fixed table, stores 1.2% more, 2617.5 against 2587.6 bytes per page on
`emu-a17-16k-b`, with 2.1% more compress and 1.1% more decode instructions. Most of that are the few
blocks with more than 12 288 literals, which the encoder has no room to give a table of their own:
with 4096 bytes more work memory it is 0.4%. 46% of level 3's blocks take a fixed table, with 1611
literals on average, the blocks with their own 3251. Without the fixed tables the blocks with raw literals go from 31% to 43%. Level 2 with a table of its own next to the
fixed ones stores 2.0% less, 2756.7 against 2813.4, for 14% more compress and 8% more decode
instructions; at 4 KiB the nearest step measured, greedy with fixed tables to greedy with an own
table, was 3.0% for 10% more compress instructions, with the deltas on both sides, which level 2 here
does not have ([levels between 2 and
3](level3.md#levels-between-2-and-3-with-the-deltas-greedy-with-an-own-table-on-the-hull-in-the-vm-and-on-the-mi-9t-greedy-with-fixed-tables-2-to-8-bytes-above-it-not-built)).
Not built: `src/` has no 16 KiB blocks.* Code: not committed; in a copy of `9ce7148`, `OWN_ONLY` in
`code_literals()` (`src/seqlz_compress_literals.c`): no fixed table at level 3, `OWN_LITERALS_MIN`
64, `own_code()` priced against the raw literals; `L2OWN` in `seqlz_compress_block()`: level 2 calls
`seqlz_code_own()` without deltas.

**Setup** as in [the 4 KiB tables on 16 KiB
blocks](#16-kib-blocks-with-the-4-kib-tables-05-to-22-more-memory-than-tables-trained-for-them-measured),
the 16 KiB tables of `9ce7148`, `emu-a17-16k-b`. Instructions per page: `perf stat -e
instructions:u` of a run that only compresses, and of one that also decodes and compares, minus the
first; the clock of the machine was not fixed, so no times.

| | zsmalloc bytes per page | blocks: raw / fixed / own | compress | decode and compare |
| --- | ---: | --- | ---: | ---: |
| level 2 | 2813.4 | 47% / 53% / 0 | 216 359 | 82 161 |
| level 2, an own table too | 2756.7, -2.0% | 35% / 44% / 21% | 246 934, +14% | 89 000, +8% |
| level 2, only an own table | 2776.9, -1.3% | 48% / 0 / 52% | | |
| level 3 | 2587.6 | 31% / 46% / 23% | 326 729 | 105 805 |
| level 3, only an own table | 2617.5, +1.2% | 43% / 0 / 57% | 333 641, +2.1% | 107 018, +1.1% |

**The limit of 12 288 literals.** The encoder builds a block's own table in the matcher's state, behind the
copy of the literals, and needs 4096 of its 16 384 bytes for it. So a block with more than 12 288
literals, `OWN_LITERALS_MAX`, gets none (at 4 KiB every block fits). With the fixed tables 128 of the
38 388 blocks at level 3 are above it and take a fixed one, without them such blocks are stored with
raw literals. With 4096 bytes more state, 20 480 per CPU, every block may have its own:

| `emu-a17-16k-b`, 4096 bytes more state | zsmalloc bytes per page | against the same with the fixed tables |
| --- | ---: | ---: |
| level 2, an own table too | 2748.4 | |
| level 2, only an own table | 2763.7 | +0.6% |
| level 3 | 2580.2 | |
| level 3, only an own table | 2591.5 | +0.4% |

On `resident-16k` no block is above the limit, and level 3 with only an own table stores 0.3% more,
3762.1 against 3751.3.

**Corrected 22 Dec 2026.** The first run had one page of room for the compressed block instead of zram's
two, see the entry above, and gave 2595.7 and 2618.2 at level 3, +0.9%, and 2814.3, 2757.6 and 2776.7 at
level 2. The instructions and the literals per block are still from that run.

Not measured: times; the instructions with the larger state; 4 fixed tables instead of 8; the
read-only data of the 8 tables in the kernel; another 16 KiB population; the fixed 16 KiB tables were trained on the same emulator, which favours
them.

## Android 17 in the emulator: the 4 KiB tables fit, the 16 KiB ones trained again, 2.6% smaller

Status: kept, 2026-10-07. Now: the emulator's 16 KiB pages are four swap slots of 4 KiB, 28 Dec ([entry](#the-emulators-16-kib-pages-are-four-swap-slots-of-4-kib-on-real-neighbours-four-blocks-cost-11-to-12-not-7-to-9-measured)), the 4 KiB dumps are not affected; 16 KiB blocks and their tables removed from `src/` 1 Nov 2026, last in `9ce7148`; a 16 KiB page as four blocks of 4 KiB measured 23 Oct, 7.0% to 8.6% more memory ([four blocks](#16-kib-pages-as-four-blocks-of-4-kib-70-to-86-more-memory-than-one-block-of-16-kib-measured)); 16 KiB tables retrained 11 Oct on emu-a17-16k-a-train ("The tables trained again without the last sequences"); offset classes changed 14 Oct ("Offset 2 in 1 bit"); work memory priced since #203; Android 13 and 15 emulators 16 Oct: tables of their own 1.4% and 2.0% smaller at level 2 ([five new populations](tables.md#the-tables-on-five-new-page-populations-tables-of-their-own-12-smaller-at-level-2-07-at-level-3-kept-as-they-are)); the 4 KiB tables on 16 KiB blocks 29 Nov: 0.5% to 2.2% more than these ([4 KiB tables on 16 KiB blocks](#16-kib-blocks-with-the-4-kib-tables-05-to-22-more-memory-than-tables-trained-for-them-measured)).

*The 16 KiB tables were trained on desktop pages, four adjacent 4 KiB pages each, and measured on the
same pages: there was no real 16 KiB page. The Android 17 emulator has an image with 16 KiB pages. Its
zram dumps give tables that make `seqlz-fast-lit` 2.6% smaller on a second dump, half of it from
literal tables of their own, kept. The 4 KiB tables are within 0.6% of tables trained on the 4 KiB
image's pages, so they fit a current Android.* Code: `src/seqlz_default_tables_16k.inc`,
`src/seqlz_lit_sets_16k.inc`, `tools/android-emu/`.

**The corpus.** The images `google_apis_ps16k` and `google_apis` of Android 17 (API 37), x86_64, kernels
6.12.81 and 6.12.58, a Pixel 8 with 4 GB of RAM, `hog` holding 2 GB of it. `tools/android-emu/emuapps.sh`
starts 16 apps of the image in turn, 3 rounds, Chrome on 6 web pages in the first; no account is
signed in. Then a `dd` of `/dev/block/zram0`. A second run per image after a reboot with `-wipe-data`,
the apps in reverse order and other web pages, gives the dump to measure on. The training side is the
first dump without the pages that are also in the second (`seqlz-split-corpus --exclude`). The 16 KiB
image's zram has 734 MiB of swap, the 4 KiB one's 2.9 GiB, so the two dumps are not the same workload:

| dump | pages | of them same-filled | training side |
| --- | ---: | ---: | ---: |
| 16 KiB, first | 27 292 | 7 | 26 933 |
| 16 KiB, second | 38 396 | 8 | |
| 4 KiB, first | 283 566 | 8609 | 246 262 |
| 4 KiB, second | 302 939 | 8828 | |

**On the second dumps**, zsmalloc bytes per page from `seqlz-bench-interleaved --no-timing`, the
same-filled pages left out, the tables as they were:

| codec | 4 KiB | 16 KiB |
| --- | ---: | ---: |
| `lz4` | 1470.7 | 4087.8 |
| `lzo-rle` | 1385.8 | 3815.0 |
| `zstd` 3 | 1005.9 | 2710.1 |
| `seqlz-fast` | 1111.3 | 3054.4 |
| `seqlz-fast-lit` | 1053.4 | 2924.5 |

`seqlz-fast-lit` is 4.7% above `zstd` 3 with 4 KiB pages and 7.9% with 16 KiB pages; on the second phone
dump it is 4%, on the first desktop dump 2.5%.

**4 KiB.** Token and length tables trained on the first dump make the second 0.6% smaller,
`seqlz-fast-lit` 1047.3 and `seqlz-fast` 1105.2 bytes per page. The tables of desktop and phone pages
are that close to the emulator's own. Not changed.

**16 KiB**, on the second dump, the token and length tables and the literal tables each as they were or
trained on the first dump:

| tables | `seqlz-fast` | `seqlz-fast-lit` |
| --- | ---: | ---: |
| as they were | 3054.4 | 2924.5 |
| token and length tables trained | 3022.7, -1.0% | 2893.1, -1.1% |
| literal tables trained | 3054.4 | 2880.9, -1.5% |
| both | 3022.7, -1.0% | 2849.4, -2.6% |

`seqlz-fast-lit` is then 5.1% above `zstd` 3. Do the emulator's tables fit only the emulator? On the
desktop's 16 KiB pages (`resident-16k`), on which the old tables were trained, the new token and length
tables are 0.9% larger, 3958.9 against 3922.4 bytes per page, and the new literal tables make that
3950.9 again. So both are kept. The literal tables are the 16 KiB format's own now, which costs no
memory: a kernel has one page size and compiles one set. The 4 KiB tables and their hashes stay the
same; the four 16 KiB hashes in `docs/format.md` are new.

Not measured: a phone with 16 KiB pages, the times with 16 KiB pages in a kernel, and the work memory
with 16 KiB pages, which is still twice `lz4`'s (next action 4 of `plan.md`).

```sh
seqlz-split-corpus --corpus emu-a17-16k-a --train emu-a17-16k-a-train --exclude emu-a17-16k-b
seqlz-train --corpus emu-a17-16k-a-train             # a build with -DSEQLZ_PAGE_BITS=14
seqlz-train --corpus emu-a17-16k-a-train --lit-sets
seqlz-bench-interleaved --codecs lz4,lzo-rle,zstd:3,seqlz-fast,seqlz-fast-lit --corpus emu-a17-16k-b --no-timing --out sizes
```

## The emulator's 16 KiB pages are four swap slots of 4 KiB: on real neighbours four blocks cost 11% to 12%, not 7% to 9%, measured

Status: measurement, 2026-12-28. Now: current.

*Are the pages of the Android 17 emulator's 16 KiB image pages of 16 KiB? No. x86-64 has no 16 KiB pages,
the image [simulates them](https://source.android.com/docs/core/architecture/16kb-page-size/getting-started-cf-x86-64-pgagnostic),
and its kernel swaps pages of 4 KiB. So a "16 KiB page" of `emu-a17-16k-a` and `-b` is four neighbouring
swap slots. On `resident-16k`, four adjacent pages of the same mapping of a desktop process, a 16 KiB page
as four blocks of 4 KiB takes 11.7%, 10.9% and 11.6% more zsmalloc memory than one block at levels 1 to 3,
where the emulator's dump says 7.7%, 8.5% and 6.5%. Neither is a page of a kernel with 16 KiB pages, and
none was measured so far.* Code: not committed, the program is `own16.cpp` of
[4 KiB tables on 16 KiB blocks](#16-kib-blocks-with-the-4-kib-tables-05-to-22-more-memory-than-tables-trained-for-them-measured)
with four blocks per page as in
[16 KiB pages as four blocks](#16-kib-pages-as-four-blocks-of-4-kib-70-to-86-more-memory-than-one-block-of-16-kib-measured).

**What the raw dumps show**, `emu-a17-16k-a.raw` and `-b.raw`:

- The swap header counts 187 788 slots on a device of 751 156 blocks of 4 KiB. Userspace wrote a quarter,
  it counts in 16 KiB, and the kernel reads it as slots of 4 KiB: the last block in use is number 187 788
  in the first dump and 187 722 in the second. That is why the image had only 734 MiB of swap.
- Groups of four blocks where some are empty and some are not: 11 595 in the second dump when the groups
  start at a multiple of 16 KiB, 11 794 to 11 826 when they start 4, 8 or 12 KiB later. Real pages of
  16 KiB would have none at a multiple of 16 KiB, except for zeros inside a page.
- Two neighbouring blocks have 13.7% to 14.4% of their 8-byte words in common inside a group, and 13.9%
  across the border of two groups (6000 pairs each, second dump). The border makes no difference.

So 11 596 of the 38 388 pages of `emu-a17-16k-b` have at least one empty 4 KiB block, which makes every
size on it too small. Without them, on 26 792 pages, four blocks take 8.1%, 8.8% and 6.7% more.

**Zsmalloc bytes per page** with 16 KiB pages, same-filled pages left out, `src/` of `9ce7148`, one block with its
16 KiB tables, four blocks with its 4 KiB tables; `zstd` 3 and `lz4` from Python (`zstandard` 0.26.0,
`lz4.block`). Four blocks: a block that does not compress counts 4096 bytes, plus 6 bytes for three lengths:

| | `resident-16k`: one / four | | `emu-a17-16k-b`: one / four | |
| --- | ---: | ---: | ---: | ---: |
| `lz4` | 5583.8 / 6209.7 | +11.2% | 4036.0 / 4348.0 | +7.7% |
| level 1 | 4109.5 / 4592.0 | +11.7% | 2999.0 / 3229.5 | +7.7% |
| level 2 | 3899.8 / 4326.0 | +10.9% | 2813.4 / 3052.4 | +8.5% |
| level 3 | 3751.3 / 4185.1 | +11.6% | 2587.6 / 2755.0 | +6.5% |
| `zstd` 3 | 3845.2 / 4441.1 | +15.5% | 2709.1 / 2951.8 | +9.0% |

On `resident-16k` level 3 stores 2.4% less than `zstd` 3 on the whole page as one block, and 8.8% more as four.

What it changes: the 16 KiB tables of `9ce7148` were trained on such groups too, and the comparisons of
tables on the emulator's dump hold for groups of swap slots only. The emulator's dumps of 4 KiB pages are not affected.

Not measured: a page of a kernel with 16 KiB pages. `resident-16k` is small, 2052 pages, from one desktop,
and resident, not swapped out. 97% of its 4 KiB parts are training pages of the 4 KiB tables, which favours
the four blocks. Also no times.

## One format and one set of tables for blocks of 4 and 16 KiB: nothing lost at 4 KiB, 16 KiB 6% to 10% smaller than four blocks, kept

Status: kept, 2027-01-02. Now: current.

*Martin asked, before the format is frozen: can one format serve pages of 4 and of 16 KiB? Yes. Two details were in the way, both only in the format for 4 KiB: the table of the length values ended at 4095,
and a block with coded literals had to have 16 bytes, one less than a decoder needs to load the last stream size of a 16 KiB block. With 26 instead of 24 symbols and 17 bytes, 4 KiB pages take 0.01 to 0.03 bytes more, with the same
instructions and code size. Blocks of 16 KiB with the same tables take 5.9% to 9.6% less memory than four blocks of 4 KiB, and 0.6% to 3.6% more than `zstd` 3. Kept for the format; `src/` does blocks of 4 KiB as before.*
Code: `SEQLZ_MAX_BLOCK_BITS` in `src/seqlz_format.h`, `docs/format.md`, `tools/seqlz-ref/` for both sizes. The prototype of the codec with 16 KiB blocks is not committed.

**What depends on the block size now**: the offset bits of class 3, 12 or 14, and the decoder's bounds. The header fits as it is: the number of literals has 15 bits, so 16 KiB is the largest block it can hold, and the width of the
stream sizes follows from the number of literals, at most 12 bits. A kernel has one page size, so its decode table, which holds class 3's bits, is generated for that one.

**4 KiB**, against `main` at `cbdcdb3`, 20 000 pages each, compressed bytes per page, a page above 3264 bytes counted as 4096:

| sample | before | now |
| --- | ---: | ---: |
| p3 | 895.30 | 895.33 |
| p5 | 859.96 | 859.98 |
| phone-mi9t-2026-10-04 | 822.77 | 822.80 |
| zram0 | 941.79 | 941.80 |
| zram0-2026-09-24 | 1172.47 | 1172.48 |
| zram0-2026-10-22 | 1217.83 | 1217.84 |

Instructions per page with the kernel's flags, gcc 16.2.1, the first 4000 pages: p3 49 555 to compress and 21 040 to decompress, zram0-2026-09-24 52 565 and 20 664, before and now the same. The compressor codes
no fewer than 53 literals, and the shortest block it does that in has 24 bytes, computed from its rule and the shortest codes (`tools/format-check/claims.py`, N3), so the 17 bytes never refuse one of its blocks.

**16 KiB**, zsmalloc cost of `bench/zsmalloc_cost.cpp` with `page_size = 16384`, bytes per page. `phone-16k` is aligned 16 KiB of a program's memory on the Mi 9T whose four pages were all in swap, two days; `emu-a17-16k-b` and `resident-16k` as above.
Four blocks have 2 bytes each for their lengths. The hash table has 8 KiB as at 4 KiB, or 16 KiB:

| sample | pages | four blocks | one block | one block, 16 KiB hash table | `zstd` 3 |
| --- | ---: | ---: | ---: | ---: | ---: |
| phone-16k-2026-12-30-a | 18 474 | 3930.5 | 3596.3, -8.5% | 3587.0 | 3469.7 |
| phone-16k-2026-12-31-b | 17 555 | 3472.9 | 3140.3, -9.6% | 3133.0 | 3069.8 |
| emu-a17-16k-b | 20 000 | 2888.4 | 2717.6, -5.9% | 2713.7 | 2701.9 |
| resident-16k | 2052 | 4280.2 | 3873.3, -9.5% | 3859.0 | 3846.3 |

**Tables of their own for 16 KiB** save little: trained on phone-16k-2026-12-30-a 0.6% on -b, trained on `emu-a17-16k-a-train` 1.6% on emu-a17-16k-b. The token and length tables trained on both block sizes together save 0.1% to 0.3% at 16 KiB and cost up to
0.2% on the desktop's 4 KiB pages. So the tables stay those of 4 KiB.

**Time**, x86-64 userspace with the kernel's flags, Ryzen 9 7950X at up to 3.9 GHz, 2000 pages in turn, the fastest of 11 rounds each, TSC ticks per 16 KiB, two runs:

| | four blocks, write | one block, write | four blocks, read | one block, read |
| --- | ---: | ---: | ---: | ---: |
| phone-16k-2026-12-31-b | 53 345 | 47 665 to 47 720 | 24 550 | 20 893 to 20 918 |
| resident-16k | 94 231 to 94 256 | 88 827 to 89 129 | 33 004 to 33 080 | 29 909 to 30 589 |

**Checked**: 1500 blocks of 16 KiB each of phone-16k-2026-12-31-b, emu-a17-16k-b and resident-16k from the prototype decode to the page with `seqlz_ref.c`, and for 18 000 damaged ones it and the prototype's decoder say the same, with ASan and UBSan.
In the repository, `test/seqlz_ref_test.cpp` has blocks of 16 KiB made by hand for the reference decoder, and `test/seqlz_rules_test.cpp` and KUnit have 4 KiB blocks with the two new symbols, which every decoder refuses.

Not measured: a kernel with 16 KiB pages and real pages of one; any time on a phone; page faults. The prototype needs 20.5 KiB to compress, for the slots of the literal streams, and 16 KiB to decompress, more than the 8 + 8 KiB of today's limit.
