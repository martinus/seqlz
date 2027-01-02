# Explored designs: tables

The entries of one area of the [catalog](../explored-designs.md#catalog). How to read and add them:
[explored-designs.md](../explored-designs.md).

## The tables trained again: 4% less on one desktop dump, the phone the same

Status: kept, 2026-10-07. Now: Retrained in "The tables trained again without the last sequences" and "The tables trained on phone sessions" (train-mix-1012, current).

*Can the static tables be trained better (#57)?* Nobody uses the format of 6 October yet, so new tables
cost nothing but a new set of hashes in format.md. The tables were trained with k-means over the pages'
literal histograms, 4 starts of 15 rounds, on the desktop's resident pages and the first phone dump,
142 320 pages. `seqlz-fast-lit`'s zsmalloc bytes per page without the same-filled pages, from
`seqlz-bench-interleaved --no-timing`.

**Which start k-means takes moves the second desktop dump by 5%.** The same training with one start each,
seeds 1 to 6, the 20 000-page samples of the first and second desktop dump and of the second phone
dump:

| training | first desktop | second desktop | phone |
| --- | --- | --- | --- |
| the tables of 6 October | 1002.4 | 1308.1 | 898.7 |
| six single starts | 996.6 to 1006.0 | 1304.4 to 1367.2 | 897.4 to 900.2 |
| 32 starts, the best on the training pages | 998.2 | 1289.3 | 898.3 |
| 64 starts | 998.9 | 1307.4 | 897.9 |
| 32 k-means++ starts | 999.3 | 1307.2 | 897.8 |

k-means stops after 9 to 17 rounds, so 15 were about enough. The start with the fewest bits on the
training pages is not the one with the fewest on other pages: 32 starts helped the second desktop by
luck, 64 did not, k-means++ neither. A better optimum on the training pages is not what is missing. The
same training as on 6 October does not give the same tables either, 996.6, 1304.4 and 899.1: the
matcher changed since.

**The pages trained on are what matters.** The third desktop zram dump, of 28 September, is in none of
the measurements of this file. 60 132 pages drawn from it, as many as there are resident pages, with the
first phone dump; the full dumps from here on, 461 000, 312 000 and 267 000 pages:

| trained on | first desktop | second desktop | phone |
| --- | --- | --- | --- |
| resident pages, first phone dump (6 October) | 1002.8 | 1312.3 | 896.3 |
| resident and swapped desktop pages, first phone dump | 995.9 | 1242.0 | 900.1 |
| the same, the phone dump twice | 996.4 | 1246.2 | 898.3 |
| the same, the phone dump 3 times | 996.9 | 1247.9 | 897.7 |
| the same, the phone dump 5 times | 999.8 | 1259.9 | 896.9 |
| the token tables of 6 October's pages, the literal tables of the phone dump 3 times | 998.1 | 1256.2 | 897.3 |
| the other way around | 997.6 | 1286.2 | 896.3 |

Swapped desktop pages make the second desktop dump 5% smaller, more from the literal tables than from the
token tables, and the phone 0.4% larger. Each copy more of the phone dump gives some of the desktop's
gain back for the phone; with 5 the phone is within 0.07% of 6 October and the desktop dumps 0.3% and
4.0% smaller. The phone does not get smaller from any of these; its tables are as good as this
training gets.

**Kept: the phone dump 5 times.** One corpus, `train-rz-phone5`, 524 912 pages: the resident pages,
60 132 swapped pages of the desktop, 5 times the first phone dump; `seqlz-train` takes 32
starts and up to 60 rounds by default now, k-means++ is not kept. The desktop's gain comes from pages of
the same desktop, so on another machine it may be smaller. With 16 KiB pages, which use the same literal
tables, the resident pages are 1.0% larger, 3922.4 instead of 3882.7 bytes per page; the 16 KiB format
is not fixed and gets its own tables with a real 16 KiB corpus.

The decoder is as fast with them. Kernel VM, `MODE=swap`, the backend's prefetch, `lz4` and
`seqlz-lit` in each boot, a boot with the tables of 6 October and one with the new ones, means in µs:

| 20 000 pages of | tables | zsmalloc `mem_used` | `lz4` swap-in, flushed | `seqlz-fast-lit` swap-in, flushed | its `zcomp_decompress()` |
| --- | --- | --- | --- | --- | --- |
| the first desktop dump | 6 October | 21 106 688 | 3.23 | 3.83 | 2.04 |
| | new | 20 750 336 | 3.28 | 3.85 | 2.02 |
| the second phone dump | 6 October | 18 874 368 | 3.16 | 3.60 | 1.76 |
| | new | 18 890 752 | 3.16 | 3.59 | 1.74 |

The whole page fault with the new tables, measured as in "The whole page fault" above: the kernel VM on
both desktop dumps, and the Mi 9T on the phone's pages with a module of the new tables. `seqlz-fast-lit`
stores 28.5% and 26.8% less than `lz4` on the desktop dumps and 28% less on the phone, and swaps in 18%
and 24% slower on the PC, 13% warm and 25% cold on the A76, 11% warm and 17% cold on the A55:

![The whole page fault with the tables of 7 October](../plots/swap-fault-2026-10-07.svg)

**How much room is left: 0.7% on the phone.** Trained on the dump that is measured, 32 starts, which no
real table can be:

| | first desktop | second desktop | phone |
| --- | --- | --- | --- |
| the new tables | 999.8 | 1259.9 | 896.9 |
| trained on the dump itself | 984.6 | 1228.2 | 890.9 |

That bounds what any training of these tables gets: 1.5% and 2.5% on the desktop dumps, 0.7% on the
phone. More than that needs a change of what the tables are, not of how they are trained.

Not done from #57: splitting and merging tables, and training for zsmalloc's size classes instead of
bits. With the training objective that weakly tied to other pages, a better optimum on the training
pages is unlikely to be the lever, and the bound above leaves little for it.

## Length values in 5 plain bits instead of their tables: 3 bytes per page more, not kept

Status: not kept, 2026-10-05. Now: Timed in "Length values in 5 plain bits again": 0.2% to 0.3% more memory, no read faster, not kept.

*A length value's symbol, 0 to 24, has a Huffman code from the `ll` or `ml` table. 5 plain bits instead
would take two tables out of the format.* The codes of both tables average 3.7 to 4.1 bits. zsmalloc
cost in bytes per page, all pages of both dumps:

| length value symbols | `seqlz-fast-lit` | `seqlz-fast` |
| --- | --- | --- |
| Huffman coded, the tables | 996.9 / 1311.7 | 1085.1 / 1455.8 |
| 5 plain bits | 1000.1 / 1314.5 | 1088.3 / 1458.4 |

3.2 and 2.8 bytes per page, 0.07 to 0.08 points. Decoding a length value is one lookup either way, on the
path for sequences that have one; not timed. Kept: the tables cost the format two tables once, the 5
bits cost every page 3 bytes.

## The token's table by the offset before it: 3 and 12 bytes per page, not kept

Status: not kept, 2026-09-30. Now: Token tables and offset classes changed since ("The tables trained on phone sessions", "Offset 2 in 1 bit"). Tried again 2 Jan 2027 with one bit per token: 1.0% to 1.2% fewer bytes on PC pages, the phone gains nothing ([two token tables](#two-token-tables-each-token-names-the-table-of-the-next-the-swap-cost-12-to-17-lower-on-the-pcs-pages-about-the-same-on-the-mi-9t-16-kib-more-tables-not-kept)).

*Built on the branch `feat/token-context`, not merged: by the score it pays, but not enough for 3
token tables, 20 KiB more per device and a slower decoder.* The token got 3 Huffman tables instead
of 1, and the offset class of the token before picked the table: after the last offset again (class
0), after an aligned offset (classes 4 and 5), after any other (classes 1 to 3, and the page's first
token). Pages have runs of sequences of the same shape, arrays of structs, where the offset of the
sequence before says a lot about the next token. In the kernel VM the pages got 3.3 and 12.5 bytes
smaller, for 0.11 and 0.24 us more per page written in the boot against `main`, about 45 bytes per
us over both dumps. The step from `seqlz-fast-lit` to `zstd` 3 is 10, so by the score it pays. But
it is 0.3% and 0.9% of the memory, for three times the token tables in encoder and decoder, a
trainer that counts per context, and cold reads 0.13 to 0.21 us slower in every boot.

**Priced first**, with ideal code lengths of the tokens of `seqlz-fast`'s matcher, tables trained on
the resident pages, bytes per page on the 20 000 pages of the first dump and of the dump of 28th
September:

| context of the token | first dump | 28th September |
| --- | --- | --- |
| none | 192.0 | 239.5 |
| last offset or not | -3.4 | -4.3 |
| the class of the last offset in 3 groups (built) | -6.4 | -11.8 |
| the class of the last offset, 6 of them and the first token | -9.8 | -19.4 |
| ll of the sequence before 0 or not | -1.9 | -1.6 |
| 3 groups and ll 0 or not | -7.8 | -12.1 |

All 6 classes would need 6 decode tables of 4 KiB, 24 KiB, where the second decoder round found that
the tables have to stay in L1. 3 groups need 12 KiB. The trainer (`seqlz-train`) counts the
tokens per context and limits each table as before, so each gets its own escape. With the same
table in all 3 contexts the pages are byte for byte those of `main`, and `main`'s trainer gives
exactly `main`'s tables, so the difference below is the contexts alone.

**Sizes**, zsmalloc cost in the model, 20 000 pages per dump, bytes per page:

| codec | first dump | 24th September | 28th September |
| --- | --- | --- | --- |
| `seqlz-fast-lit` | 995.0 to 988.7 | 1291.7 to 1282.3 | 1279.8 to 1266.0 |
| `seqlz-hc-lit` 3 | 959.9 to 952.1 | 1226.2 to 1214.5 | 1188.1 to 1173.3 |

With 16 KiB pages (`resident-16k`, trained on the same pages, so optimistic) `seqlz-fast-lit` goes
from 23.7% to 23.5%, `seqlz-hc-lit` from 22.2% to 22.0%. Fewer tokens are escaped than with one table,
12.1 instead of 14.4 per page on the first dump and 21.4 instead of 26.6 on the second. Per device the
tables need 59 664 bytes instead of 39 184; per CPU nothing changes.

**Kernel VM**, 20 000 pages per dump, CPU 2 at a fixed 4.5 GHz, one boot per row, `r = 0.34`, times
in us, first dump / second dump (24th September). The three rows of this change are the same code
for writes and differ only in how much of the token tables the decoder prefetches, 12 KiB, only the
4 KiB of the first token's table, or nothing:

| | bytes per page | write | cold read | us per page written |
| --- | --- | --- | --- | --- |
| `lzo-rle`, all boots | 1361.1 / 1678.5 | 4.99 to 5.04 / 5.58 to 5.60 | 2.78 to 2.79 / 2.91 | |
| `seqlz-fast-lit`, `main` | 1035.5 / 1324.0 | 6.68 / 7.42 | 2.97 / 3.18 | 7.69 / 8.50 |
| contexts, 12 KiB prefetched | 1032.2 / 1311.5 | 6.73 / 7.62 | 3.12 / 3.31 | 7.80 / 8.74 |
| contexts, 4 KiB prefetched | 1032.2 / 1311.5 | 6.77 / 7.50 | 3.18 / 3.33 | 7.85 / 8.63 |
| contexts, no token table prefetched | 1032.2 / 1311.5 | 6.72 / 7.49 | 3.15 / 3.34 | 7.79 / 8.62 |

In the kernel the first dump saves less than in the model, 3.3 instead of 6.3 bytes: the whole
difference is 16 pages of zsmalloc memory, 20 709 376 against 20 643 840 bytes. The reads are 0.13 to
0.21 us slower in every boot, the writes 0.04 to 0.20 us, and the writes of the same code already
differ by 0.13 us between boots. Cold reads at p99 (the score's row, zram's prefetch on) went from
4871 to 5020 ns and from 5090 to 5200 ns, still below `lzo-rle`'s 5331 and 5739.

**Where the time goes.** Loops over 2000 pages with `perf stat`, first dump: decoding needs 30 030
instead of 28 718 instructions per page and about 500 cycles more, with 130 instead of 135
mispredictions; compressing 70 892 instead of 70 080 instructions and about 550 cycles more, 2.3%.
In the decoder 480 of the instructions are the prefetch of 8 KiB more table, the rest is the table
of the context: gcc keeps the class across the copies of the sequence and spills it. Tried and
slower:

* **A pointer to the context's table**, computed from the class: 30 212 instructions per page. With
  an empty `asm` so that gcc computes it where the class is known: 31 096.
* **The index of the table from the class's shift**, `TOKEN_CTX_INDEX >> 4 * cls`, the same shift by
  4 * class that `SEQLZ_RAW_BITS()` needs: 30 030, the best of them. Pinned with an empty `asm` as
  well: 31 070.
* **The encoder's codes as `[token][context]`**, so that the context goes into the address as it is:
  71 903 instead of 70 892 instructions to compress, and more cycles. The encoder keeps a pointer to
  the context's row.

**Priced alongside, not built:**

* **A second, stronger attempt for pages at or above `huge_class_size`**, zram's cliff at 3625
  bytes: `seqlz-hc-lit` 3 stores 355 pages of the first dump raw where `seqlz-fast-lit` stores 372,
  and 637 of the dump of 28th September instead of 650, less than 0.5 bytes per page.
* **Offsets in steps of 4**, the multiples of 4 that are not multiples of 8, from 16 on: 9.5 and
  16.8 per page, at most 2.4 and 4.2 bytes per page before the larger token.

**The literals coded in the matcher's loop, measured, dropped.** `seqlz-fast-lit` codes the literals
in a pass after the matcher. With the literal table chosen from the first 128 literals, they could be
coded while the matcher runs, in the cycles it waits for its loads. The table from the first 128
literals costs 4.5 and 4.3 bytes per page against the best table (from 16 literals 12.4 and 16.6,
from 256 2.6 and 2.0), on the first dump and the dump of 28th September. The coding in the matcher's
loop, measured without the rest of the idea: each run's literals coded with literal table 0 into the
8 streams, `encode_emit()` of `seqlz-fast`, the streams thrown away, their bits checked against the
literals on every page. Compress loop over 2000 pages, `perf stat`, the difference of 22 and 11 loops,
the median of 5 processes, per page, first dump / second dump:

| | cycles | instructions | mispredictions |
| --- | --- | --- | --- |
| `seqlz-fast`, no coded literals | 21 353 / 23 341 | 58 607 / 64 046 | 277 / 300 |
| `seqlz-fast-lit`, the pass after the matcher | 24 298 / 26 945 | 70 074 / 79 935 | 292 / 315 |
| coded in the matcher's loop | 26 375 / 29 604 | 78 302 / 89 693 | 348 / 380 |
| ... runs up to 4 literals without a branch | 28 699 / 32 168 | 90 713 / 103 482 | 341 / 375 |

In the matcher's loop the coding costs 5022 and 6263 cycles more than `seqlz-fast`, the pass after it
2945 and 3604, and that still lacks the choice of the table, the literals that stay raw and moving
the streams together. The 8 streams do not fit into the registers of the matcher's loop, so each
literal loads and stores its stream's state: 28 instructions per literal instead of 16. Coding runs
of up to 4 literals without a branch, the codes past the run with 0 bits and the streams flushed at
the end of the run, needs even more instructions and saves only 7 mispredictions per page.

## The tables trained again without the last sequences, and one length symbol less: 0.2 bytes per page less

Status: kept, 2026-10-11. Now: 4 KiB tables retrained on train-mix-1012 ("The tables trained on phone sessions"); token tables again in "Offset 2 in 1 bit".

*The tables of 7th October counted a token for every page's last sequence, and an `ll` value for 15
literals or more, which the last sequence has not had since
[The last sequence without a token](format.md#the-last-sequence-without-a-token-12-bytes-per-page-less-kept).
And both length tables had a last symbol, 4096 to 8191 on 4 KiB pages, that no page needs: the largest
length value is `ll - 15` of 4092 literals before a page's only match, 4077 (#182). The symbol is gone,
`SEQLZ_LEN_SYMBOLS` is `12 + SEQLZ_PAGE_BITS`, and the tables are trained again on the pages and
with the seeds of 7th October: `train-rz-phone5`, 524 912 pages, k-means seeds 1 to 32, and for 16 KiB
pages `emu-a17-16k-a-train`. Pages get 0.1 to 0.2 bytes smaller, in the same time.* Code: `src/seqlz.h`,
`bench/seqlz_counts_*.txt`, `src/seqlz_default_tables_*.inc`, the hashes in docs/format.md, both
reference decoders.

**What changed in the tables.** The literal counts are the ones of 7th October to the byte, so are the
8 literal tables: the matcher did not change. The tokens lost 524 912 counts, one per training page,
343 924 of them token 0, the last sequence of a page whose last match fills it. As a sequence of its
own, no literals and a match of 4 at the repeat offset, token 0 is rare and has no code any more; it
is sent escaped. Four other tokens move by one bit, token 2227 gets an 11-bit code, and 124 of the
577 codes change their bits, since canonical codes follow from all the lengths. In the `ll` table symbols 2, 6, 19 and 20 move by one or
two bits, in the `ml` table symbol 10 gets 7 bits instead of 8.

**Memory**, the harness's zsmalloc cost in bytes per page on whole dumps, `seqlz-fast` /
`seqlz-fast-lit`. Only the third desktop dump has pages in the training set, 60 132 of them:

| dump | tables of 7th October | trained again |
| --- | ---: | ---: |
| first desktop dump | 1083.2 / 998.6 | 1083.0 / 998.4 |
| second desktop dump, 24th September | 1448.7 / 1258.6 | 1448.5 / 1258.5 |
| third desktop dump, 28th September | 1402.2 / 1238.4 | 1402.0 / 1238.2 |
| Mi 9T, 4th October | 949.2 / 895.7 | 949.0 / 895.6 |

Less than a byte per page, as #182 guessed: the length tables get the 1/256 of their code space that
the unused symbol had, and the token table the codes the last sequences no longer need.

**Time.** `tools/quick-bench.sh` on the first desktop dump, both builds with
`SEQLZ_ALIGN_FUNCTIONS`, twice each: `seqlz-fast` writes in 2634 and 2637 ns against 2629 and 2634,
cold p99 3030 and 3010 ns against 3010 and 3010, `seqlz-fast-lit` 3110 ns cold p99 in all four runs.
`perf stat` on `--decode-loop`: 45 725 659 instructions per loop over 2000 pages against 45 723 551,
one more per page, for the escaped token 0. Not measured in the kernel VM or on the phone: the code is
the same, and so are the sizes of the decode tables, 256 entries for each length table.

## The tables trained on phone sessions: up to 1.7% smaller on them, an old phone dump 1.8% larger

Status: kept, 2026-10-13. Now: trained again on the same pages on 31 Dec for the matcher's new parse ([the repeated offset one byte further on](matcher.md#the-repeated-offset-tried-one-byte-further-on-and-tables-trained-for-it-the-swap-cost-39-lower-in-the-vm-and-06-to-20-on-the-mi-9t-kept)). Before that: token tables retrained for new offset classes in "Offset 2 in 1 bit"; literal and length tables kept; checked on five new page populations 16 Oct, tables of their own 1.2% smaller at level 2 ([five new populations](#the-tables-on-five-new-page-populations-tables-of-their-own-12-smaller-at-level-2-07-at-level-3-kept-as-they-are)).

*All tables for 4 KiB pages trained again, on zram dumps of the Mi 9T that are closer to real use than the
ones before, next to the desktop's pages. On two test sessions of the phone, with web sites none of the
training sessions loaded, `seqlz-fast-lit` stores 0.6% and 1.7% less, on the desktop dumps 0.3% and
1.2% less. The phone dump of 3rd October, taken an hour after boot, gets 1.8% larger. In the kernel VM
the phone pages read 2.2% to 2.7% slower with coded literals.* Code: `bench/seqlz_counts_4k.txt`,
`src/seqlz_default_tables_4k.inc`, `src/seqlz_lit_sets_4k.inc`, and `tools/phone-dump/` for the dumps.

**The dumps.** Five sessions of 95 minutes on the Mi 9T, each after a reboot, with the apps on the phone:
web pages in Chrome and Mi Browser (random Wikipedia articles in several languages, news, shops,
searches), YouTube, Maps at random places, the camera, documents in WPS Office, and `monkey` in the
apps with content, while `hog` held 1 to 2 GiB. With MIUI's minfree the kernel's lowmemorykiller killed
every app before its pages reached zram, so the first dump has system services only; the other four
have lmkd killing by pressure, as current phones do, and hold 310 000 to 476 000 pages from 215 to 245
processes. A tool reads every process's `pagemap` before and after the `dd` of the zram device and
gives 87% to 95% of the pages their process and mapping. Two sessions are for testing, with a list of
web sites the training sessions do not have.

**The training pages.** The three training sessions without the pages that are also in the test
sessions (95 000, mostly system memory that is the same after every reboot), the resident desktop pages
of before, and 200 000 swapped desktop pages of 28th September: 1 091 983 pages, `train-mix-1012` in the
counts' head. The trainer sorts the literal tables by how many pages use them; here they are in the order
that fits the tables before them best, so that table 0 is still the one for text. The order means
nothing to the format.

**Bytes per page,** zram's pages, same-filled ones left out, `seqlz-fast` and `seqlz-fast-lit`:

| pages | `seqlz-fast`, before | after | | `seqlz-fast-lit`, before | after | |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| phone test session p3 | 1050.2 | 1049.3 | -0.08% | 997.5 | 980.6 | -1.69% |
| phone test session p5 | 994.9 | 993.7 | -0.12% | 940.4 | 934.5 | -0.63% |
| phone, 3rd October | 721.5 | 725.0 | +0.48% | 681.6 | 693.8 | +1.79% |
| phone, 4th October | 923.9 | 923.8 | -0.01% | 871.2 | 873.5 | +0.27% |
| desktop, 23rd September, sample | 1054.1 | 1054.1 | -0.01% | 972.3 | 969.2 | -0.32% |
| desktop, 24th September, sample | 1411.5 | 1406.5 | -0.36% | 1224.2 | 1209.8 | -1.18% |
| resident desktop pages, test | 837.1 | 838.7 | +0.19% | 795.4 | 796.1 | +0.09% |
| Android 17 emulator, second dump | 1082.3 | 1082.1 | -0.02% | 1025.7 | 1024.3 | -0.14% |

Nearly all of it is in the literal tables: `seqlz-fast`, which uses only the token and length tables,
moves by less than 0.4%. The dump of 3rd October is the one the tables before were trained on, five
times over; that it gets worse is expected, by how much is the price of the new sessions.

**The speed.** Kernel VM, `MODE=swap`, 3 boots, the tables before as a variant and a second copy of the
new ones as control, µs, the new tables against the ones before:

| | swap-out | swap-in warm | swap-in flushed |
| --- | ---: | ---: | ---: |
| desktop sample, `seqlz-fast-lit` | +0.01 | -0.02 | -0.03 |
| phone sample p3, `seqlz-fast-lit` | +0.06 | +0.08, +2.2% | +0.10, +2.7% |
| phone sample p3, `seqlz-fast` | +0.02 | -0.01 | -0.02 |
| control, largest difference | 0.05 | 0.01 | 0.01 |

On the phone's pages the literals cost 0.1 µs per read more; the guess is that more of those pages get
coded literals now, which decode slower than raw ones, not measured. The 17 bytes less per page on p3
for 0.09 µs more time per page written are 180 bytes per µs, a trade at the end of where
`seqlz-fast-lit` is on the hull. Not measured: the Mi 9T itself with these tables, and real use of a
phone rather than a scripted session.

## The tables on five new page populations: tables of their own 1.2% smaller at level 2, 0.7% at level 3, kept as they are

Status: measurement, 2026-10-16. Now: current.

*The tables are part of the format and were trained on one phone, one desktop and the Android 17
emulator. Do they fit pages they never saw? Five new populations: Chrome and Firefox on 40 and 20 web
sites on the desktop, the Mi 9T's zram twelve days after its last dump, and the Android 13 and Android
15 emulators. On each, tables trained on half of its pages make the other half 0.2% to 0.8% smaller at
level 1, 0.6% to 2.0% at level 2 (mean 1.2%) and 0.3% to 1.1% at level 3 (mean 0.7%). On the dumps
before, tables trained on the measured pages themselves, an upper bound, gave 1.5%, 2.5% and 0.7% at
level 2 ([The tables trained again](#the-tables-trained-again-4-less-on-one-desktop-dump-the-phone-the-same)),
and on Android 17 tables trained on its first dump 0.6% on its second.
And `seqlz-3` stores 0.4% to 1.6% less than `zstd` 3 on all five, 0.8% on average, where the ten
samples had it 0.30% above. Kept as they are.* Code: none in the repository, the steps below.

**The pages.** All 4 KiB, all taken on 16th October 2026, kept in `~/seqlz-corpus/exp-1016/`:

| population | how | pages |
| --- | --- | ---: |
| Chrome | `google-chrome --headless=new`, a new profile, 40 web sites opened one every 6 s through the DevTools port, in a user scope with `MemoryMax=1200M`, `MemorySwapMax=900M`; then the scope frozen and every page that `/proc/<pid>/pagemap` shows swapped out read through `/proc/<pid>/mem` | 329 307 |
| Firefox | `firefox --headless`, a new profile, 20 web sites at once, `MemoryMax=1200M`, `MemorySwapMax=800M`, the same | 322 792 |
| Mi 9T | `dd` of its zram, as before, after the app tests of the days before | 144 183 |
| Android 13, Android 15 | the `google_apis` x86_64 images of API 33 and 35 as `tools/android-emu/README.md` does with Android 17: `hog` holding 2 GB, `emuapps.sh 3`, a `dd`, then a second run with `-wipe-data` and `emuapps.sh 3 b` | 247 239 and 254 358, 267 640 and 267 277 |

The desktop pages are what the kernel swapped out of the browsers, to the desktop's own zram, the
same pages a zram dump would have. A kernel build in a scope was tried too: its compilers were killed
for memory before enough of it was swapped, left out. For Chrome, Firefox and the phone the test side
is the second half of the pages in the order read, the training side the first half without the pages
that are also in the second (`seqlz-split-corpus --exclude`); for the emulators the second run is
the test side and the first the training side. Tables trained with `tools/retrain-tables.py` on the
training side (token, length and literal tables, then `OWN` counted again), sizes of a 20 000-page sample
of the test side, zsmalloc bytes per page from `seqlz-bench-interleaved --no-timing`, the code of
`25317e6`:

| population | `lz4` | `zstd` 3 | `seqlz-1` | `seqlz-2` | `seqlz-3` | `seqlz-1`, own tables | `seqlz-2`, own tables | `seqlz-3`, own tables |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Chrome | 1442.8 | 947.6 | 1032.0 | 978.7 | 940.0 | 1030.0, -0.2% | 966.9, -1.2% | 936.1, -0.4% |
| Firefox | 1368.3 | 902.0 | 979.2 | 916.3 | 887.6 | 977.6, -0.2% | 910.0, -0.7% | 884.8, -0.3% |
| Mi 9T, 16th October | 1066.7 | 713.9 | 774.0 | 741.2 | 710.5 | 772.1, -0.2% | 736.7, -0.6% | 708.2, -0.3% |
| Android 13 | 1364.9 | 919.5 | 1005.5 | 947.5 | 913.6 | 997.9, -0.8% | 934.4, -1.4% | 903.2, -1.1% |
| Android 15 | 1405.7 | 959.7 | 1055.1 | 996.4 | 955.7 | 1049.6, -0.5% | 976.4, -2.0% | 945.0, -1.1% |

* **The fixed tables hold.** A device or a browser with tables of its own would gain about 1% at level
  2, and level 3, whose literal table is already the page's own, half of that.
* **Level 3 against `zstd` 3:** -0.8%, -1.6%, -0.5%, -0.6% and -0.4%. On these pages it is the smaller
  of the two every time.
* **Level 2 against `zstd` 3:** +1.6% to +3.8%, the 2.5% to 4.7% of the dumps before.

Not measured: a phone other than the Mi 9T, an Android emulator with other apps than the image's own,
desktop workloads other than browsers, 16 KiB pages, and how the halves of a population differ from
two days of the same device.

```sh
systemd-run --user --scope --unit=qc-chrome -p OOMPolicy=continue -p MemoryMax=1200M -p MemorySwapMax=900M \
    google-chrome --headless=new --user-data-dir=<new dir> --remote-debugging-port=9333 about:blank &
curl -s -X PUT "http://127.0.0.1:9333/json/new?<url>"      # one site every 6 s
# freeze the scope (cgroup.freeze), read the pages with pagemap bit 62 through /proc/<pid>/mem
seqlz-import-raw --in chrome.raw --out desk-chrome --name chrome
seqlz-split-corpus --corpus <first half> --train <train> --exclude <second half>
tools/retrain-tables.py --page-bits 12 --train <Release build of a copy of the tree> --corpus <train> --name <name>
```

## The token table in 10 bits again: the A55's cold reads 1.3 µs faster, x86-64 2% to 4% slower, not kept

Status: not kept, 2026-10-11. Now: Revisits "Six choices made on the PC" item 1 (5 Oct: cold reads 2 to 3 µs faster). Verdict current.

*[Six choices](phones.md#six-choices-made-on-the-pc-measured-on-the-phone-the-token-table-and-the-prefetches-matter-the-rest-does-not),
item 1, again on the decoder of 11th October (#181): the token table with codes of at most 10 bits
instead of 11, 4 KiB instead of 8, trained from the same counts. Since #152 every core prefetches the
token table, so 10 bits is 64 lines less to load on every core. The pages are 1.6 to 5.4 bytes larger,
0.2% to 0.4%. On the Mi 9T's A55 the cold reads of coded pages are 1.3 µs faster, about 0.4 µs per page
written; on the A76 they are within two copies of `main`, where on 5th October they were 2.0 to 2.7 µs
faster: the bit order of "The sequences' bitstream most significant bit first" put a code's entries in
one range since then. In the kernel VM on x86-64 swap-ins are 2% to 4% slower. Not kept, 11 bits stay.*
Code: not merged, `SEQLZ_TOKEN_BITS` 10 and `TOKEN_BITS = 10` in `gen-seqlz-tables.py`.

zsmalloc cost in bytes per page, `seqlz-fast-lit` / `seqlz-fast`, all pages:

| dump | 11 bits | 10 bits |
| --- | --- | --- |
| first desktop dump | 1259.9 / 1449.9 | 1264.5 / 1454.5 |
| second desktop dump | 1239.6 / 1403.4 | 1245.0 / 1408.7 |
| first phone dump | 705.4 / 746.5 | 707.0 / 748.1 |
| second phone dump | 896.9 / 950.3 | 899.3 / 952.8 |

**Kernel VM**, `tools/zram-vm/run.sh` at `ee383e8` with `VARIANTS`, `MODE=swap`, the backend's
prefetch, gcc 16.2.1, CPU 2 at a fixed 4.5 GHz, boost off, 3 boots, 20 000 pages per dump; `t10` the
variant, `same` the same source as `seqlz` again. The mean over the boots minus `seqlz`'s or
`seqlz-lit`'s, in µs, swap-out / warm swap-in / flushed swap-in, from `tools/zram-vm/variants.py`:

| | first desktop dump | second phone dump |
| --- | --- | --- |
| `t10`, raw | +0.100 / +0.154 / +0.164 | +0.081 / +0.065 / +0.074 |
| `t10`, coded | +0.121 / +0.149 / +0.165 | +0.069 / +0.076 / +0.083 |
| `same`, raw | +0.017 / -0.010 / +0.010 | +0.004 / +0.016 / +0.015 |
| `same`, coded | +0.016 / +0.004 / -0.001 | +0.019 / +0.009 / +0.013 |

More tokens take the escape, a second lookup, and the out-of-order core gets nothing from the 64
prefetches less.

**The Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, 3 rounds, 20 000 pages of the second
phone dump, NDK r21e's clang 9; `ma` and `mb` two modules of `main`, `tb` 10 bits. Means in µs, write /
warm read / cold read:

| module | A55, raw | A55, coded | A76, raw | A76, coded |
| --- | --- | --- | --- | --- |
| `ma`, `main` | 28.72 / 11.22 / 28.83 | 31.70 / 12.16 / 31.38 | 10.99 / 3.87 / 7.27 | 12.01 / 4.28 / 7.93 |
| `mb`, `main` again | 28.61 / 11.35 / 29.82 | 31.72 / 12.32 / 31.21 | 10.96 / 3.88 / 7.21 | 11.99 / 4.27 / 7.43 |
| `tb`, 10 bits | 28.85 / 11.34 / 27.86 | 31.77 / 12.26 / 29.95 | 11.05 / 4.04 / 6.86 | 12.09 / 4.44 / 7.61 |

On the A55 the coded pages read cold in 29.39 to 30.31 µs over the rounds, `ma` and `mb` in 30.49 to
32.03: write + 0.34 × cold read is 41.95 against 42.37 and 42.33 µs, 0.4 µs for 2.4 bytes more on this
dump. On the A76 the warm reads are 0.16 µs slower, the cold reads between the two copies of `main`.
So 10 bits pays only on the in-order core, and costs bytes on every page and time on the others; a
format change for that is not worth it.

## The ideas of #29 and #31, measured

Status: not built, 2026-09-25. Now: Level 3 (15 Oct) codes literals with a page's own table: "Level 3, a lazy matcher and a literal table of the page's own". seqlz-hc-lit gone from src/ and bench/. Delta against a similar page on the Mi 9T, 17 and 19 Oct: [reference pages per device](other-codecs.md#reference-pages-per-device-on-the-mi-9t-1024-of-them-save-zstd-3-95-with-their-own-memory-any-earlier-page-34-not-built).

What was still open in the lists of ideas of issues #29 and #31, each with its first check. The budget
for the literals and the parser for recompression have their own sections. Unless noted, 20 000 pages
per dump, zsmalloc cost in the model, first dump / second dump.

**The device's own literal tables: 0.3 and 1.7 points.** The dumps store the pages in the order of
their swap slots, which the kernel hands out about in the order of time. Literal tables trained on the
first half of each dump, measured on a sample of the second half, `seqlz-fast-lit`:

| tables | first dump, second half | second dump, second half |
| --- | --- | --- |
| trained on the resident pages | 25.8% | 36.1% |
| trained on the first dump's first half | 25.5% | 36.5% |
| trained on the second dump's first half | 25.7% | 34.4% |

The other dump's history helps little or not at all, the device's own a lot on the second dump, so it
is the device, not only more training data. Decoding stays as fast. It needs tables in generations,
one byte per page for the generation, and the trainer running on the device (38 s on one CPU for
56 559 pages now, a sample would do). Combined with the parser for recompression: 32.06% and 23.42%
against `zstd` 3's 31.74% and 24.18% on the second halves. Not built.

**A choice per page, after Apple's memory compressor: the word model no, the shuffle yes, but at a
price.** The smaller of `seqlz-fast-lit` and another codec per page, from the per-page lengths:

| other codec | first dump | second dump | pages where it is smaller |
| --- | --- | --- | --- |
| none | 24.81% | 31.89% | |
| word model (`spike-branchless`) | 24.81% | 31.89% | 16 / 14 |
| `lz4` | 24.80% | 31.87% | 21 / 38 |
| BΔI (`bdelta`) | 24.77% | 31.71% | 29 / 97 |
| byte shuffle, then `lz4` | 24.46% | 31.39% | 817 / 566 |
| byte shuffle, then `seqlz-fast-lit` | 23.95% | 30.61% | 1899 / 1464 |

The last row comes from another tool, where `seqlz-fast-lit` alone is 24.55% and 31.33%. The shuffle gives 0.6 and 0.7 points if the compressor knows which pages to shuffle, and nothing
cheap tells it: the best rule of one or two features (words whose high halves repeat, bytes equal to
the one 8 back against the one before, ...) found on the resident pages makes the first dump worse,
24.60%, and the second hardly better, 31.29%. Compressing both ways where a filter says maybe, on 35%
to 39% of the pages, gets 24.10% and 30.71%: a second compression for a third of the pages, which C3
does not allow, recompression would. The decoder pays for undoing the shuffle, 3300 ticks per shuffled
page with the kernel's flags, 0.75 us. Not built.

**Two, four neighbouring swap slots together: 5% to 8%.** 80 000 pages in slot order from the second
halves, compressed alone and in blocks, bytes per page before zsmalloc:

| block | `seqlz-fast-lit` | `zstd` -1 | `zstd` 3 |
| --- | --- | --- | --- |
| 4 KiB | 1060 / 1686 | 1163 / 1884 | 1003 / 1437 |
| 8 KiB | | 1097 / 1759 | 953 / 1371 |
| 16 KiB | 1010 / 1559 | 1048 / 1645 | 920 / 1314 |

`seqlz`'s tables do not fit an 8 KiB build. A fault on one page decodes the whole block. That fits
the swap-out of large folios in recent kernels, where zram gets 16 KiB and more at once, better than
collecting single pages; `seqlz` has a 16 KiB build already.

**A delta against a similar page: 2.3 to 3.9 points, the largest outside the codec.** Per page the page
with the most of 16 min-hashes of its 8-byte windows in common, as a `zstd` 3 dictionary. Against any
other page of the 20 000: 23.31% to 17.69% and 27.90% to 24.98%. Causal and one level deep, as zram
could do it, against an earlier page that is stored whole, where it saves 10% at least, on the first
20 000 slots of the second halves: 25.03% to 21.12% (8465 pages as deltas) and 46.31% to 43.97% (3801).
The full dumps, 16 and 23 times the sample, would have more candidates. It needs an index over all
pages, reference counts on the base pages, and a fault on a delta page decodes its base page too.
Not built, it is zram's work more than the codec's.

**BPC** (bit-plane compression, Kim et al., ISCA 2016): per 128-byte block of 32-bit words the
differences of neighbours as 33 bit planes, each plane XOR the next, then `zstd` 3, per page the
smaller: 23.31% to 23.15% (156 pages) and 27.90% to 27.63% (239). Made for cache lines in hardware.
Dropped.

**The literal coder in AVX2**: 8 streams in 64-bit lanes, the codes gathered, the whole bytes out every
4 rounds, the same bits as the scalar coder. 3.16 against 3.34 ticks per literal for 512 literals, 2.53
against 3.09 for 4096: the gather and the flush per lane eat most of it, and the kernel would need
`kernel_fpu_begin()` and arm64 a NEON version. Dropped; the budget of #33 gets the writes within C3.

**Xpress**, the format of Windows' memory compression, with the open
[ms-compress](https://github.com/coderforlife/ms-compress), 2000 pages per dump, ticks per page:
Xpress Huffman 29.63% / 34.00%, compress 139 095 / 145 305, decompress 18 000 / 20 565; Xpress 29.47%
/ 35.07%, compress 51 795 / 56 880, decompress 4680 / 5040. `seqlz-fast-lit` 25.87% / 32.78%, 4770 /
5130. Windows' own compressor may parse better.

**Two positions per step in the matcher**, as `zstd`'s fast mode: one 8-byte load gives the 5-byte
windows of `pos` and `pos + 1`, both table entries and both last-offset checks are read before any
store, one branch for all four. Compress cycles per page in the loop over 2000 pages, second dump /
first dump, `seqlz-fast` 22 713 / 20 861 before:

| variant | cycles | mispredictions per page |
| --- | --- | --- |
| pairs while fewer than 64 literals, the old loop after | 24 390 / 22 157 | 346 / 307 (296 / 275) |
| always pairs, acceleration in steps of 2 | 22 569 / 21 752 | 338 / 301 |

The sizes stay within 0.1 points. Whether one of two positions hits is less predictable than whether
one does, and the loop waits for its branches and its chain of loads, not for instructions. Dropped;
SWAR is already where it pays (the prices of all literal tables in one word, the bits of a stream from
the low byte of the sum of its entries, 16 bytes compared per step, the pattern of short offsets from
one multiply).

**Answered by other results, not built:**

* **Coding the literals later, without matching again**: the coding is about 4000 cycles per page of the
  compressor's time, 1 us, where recompression with the parser takes 234 us. It needs its own zram
  hook, recompression decompresses and compresses again, and it would get `seqlz-fast-lit`'s memory,
  where the parser through zram's recompression gets `zstd`'s.
* **A table of short matches per page**, the most frequent pairs of bytes in its header: Huffman on
  FSST's codes is no better than on the bytes, the literals have no structure of more than one byte
  left.
* **A delta against the page's own last swap-out**: the dumps have each page once, it needs a trace
  of pages that go out, come in and go out again.
* **Oodle's Selkie and Mermaid**: closed, not measured.

## Two token tables, each token names the table of the next: the swap cost 1.2% to 1.7% lower on the PC's pages, about the same on the Mi 9T, 16 KiB more tables, not kept

Status: not kept, 2027-01-02. Now: current; its `enc[]` in 2 bytes is in the codec.

*The deltas cost the PC's pages about 0.6% of the swap cost. Can a second token table get that back? What comes after a token depends on where the sequence ends: data has fields of 8 bytes, so a match that ends at a multiple of 8 is followed by
other tokens. Two tables of 11 bits store 1.0% to 1.2% less on a PC's pages and 0.5% less on a phone's. In the VM the swap cost is 1.2% and 1.7% lower on two PC sets and 0.3% and 0.6% on two phone sets. On the Mi 9T it is the same within
the noise, writes take 1% to 2% more. Not kept: nothing for the phone, for 16 KiB more tables and a change of the format.* Code: not in the tree. In `src/` of 259770a: `token[]` in both parts of `struct seqlz_tables` twice, one bit in each entry for
the next table, which `token_at()` and `encode_seq()` use.

**How it works.** A decode entry has one bit that says which table decodes the next token. It sits at bit 13, so that `tok & 8192` is already the distance in bytes between the tables: one `and`, and no step more on the chain from one token to the next. At
the start of a block and after an escape it is table 0. Trained like a k-means: count the tokens per table, make new codes, then for every token pick the next table that makes the rest of the page cheapest.

**Contexts, counted offline.** Token bits only, bytes per page, tables of 11 bits trained on p1, p2, p4, phone-mi9t-2026-10-03, zram0-2026-09-28, resident, tabs and search, tested on other pages: phone is the mean of p3, p5 and phone-mi9t-2026-10-04, PC that of
zram0, zram0-2026-09-24, zram0-2026-10-22 and make.

| the table depends on | tables | phone | PC |
| --- | ---: | ---: | ---: |
| nothing, trained on the same pages | 1 | 159.3 | 202.2 |
| last offset a multiple of 8 | 2 | 155.6 | 193.8 |
| position a multiple of 8 | 2 | 154.2 | 192.6 |
| both of them and the offset class, grouped into 2 tables | 2 | 153.7 | 190.2 |
| the same, 2 tables of 10 bits | 2 | 155.6 | 192.6 |
| the same, 4 tables of 9 bits | 4 | 155.7 | 192.9 |
| position modulo 8 and last offset a multiple of 8 | 16 | 148.0 | 186.1 |

The position is a good context, but the decoder has to add it up before it can look up the next token. The bit in the entry learns nearly the same: table 1 is mostly used where the position and the last offset are multiples of 8.

**A rule instead of the trained bits.** Table 1 comes next if `min(ll, 15) + min(ml, 35)` is a multiple of 8 and the offset class is not 2 or 3. It depends on the token alone and needs no trained bits in the format. It is as small on phone pages, and has 0.82% to 0.98% instead of
1.04% to 1.21% fewer bytes on the PC's.

**In the VM**, `MODE=swap`, Linux 4405c18c95d2, gcc 16, Ryzen 9 7950X at 3.6 GHz, 20 000 pages per set, two runs of 3 boots, the rule in one of them. Bytes of the zsmalloc model per page, against `main`, which was built twice:

| set | trained bits: bytes | read + write | swap cost | rule: bytes | read + write | swap cost |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| p3 | -0.52% | +0.8% | -0.3% | -0.56% | +1.1% | 0.0% |
| phone-mi9t-2026-10-04 | -0.56% | +0.5% | -0.6% | -0.57% | +0.8% | -0.4% |
| zram0 | -1.04% | +0.9% | **-1.2%** | -0.82% | +0.9% | -0.8% |
| zram0-2026-09-24 | -1.14% | +0.6% | **-1.7%** | -0.92% | +0.6% | -1.2% |

**On the Mi 9T**, zram in its own Linux 4.14, `BUS=1`, 5 rounds, against the mean of two builds of `main`:

| | A55 write | A55 cold read | A76 write | A76 cold read | swap cost, mean of both sets and cores |
| --- | ---: | ---: | ---: | ---: | ---: |
| trained bits, two runs, p3 and phone-mi9t-2026-10-04 | +1.5% to +1.9% | -2.1% to +0.4% | +1.0% to +1.6% | -2.1% to +5.2% | -0.1% |
| the rule, one run, the same sets | +1.4%, +2.0% | +2.3%, +2.7% | +1.4%, +0.7% | +7.3%, -1.9% | +0.8% |

The cold reads are noisy, two builds of `main` are up to 7% apart there. So a gain or a loss below about 1% can't be seen on the phone.

**Codes of 10 bits**, which keep the decoder's table at 8 KiB: a read of a page in the cache takes 5% to 6% more in userspace, as more tokens need the escape (14 instead of 10 per page on p3), and the bytes saved are fewer. In the VM the swap cost is higher on phone pages.

**Size.** The tables grow from 47 840 to 68 324 bytes. With the literals' `enc[]` in 2 bytes per entry instead of 4 it is 64 228, below the limit of 64 KiB, with the same speed in the VM. That alone is in the codec now ([entry](#the-encoders-literal-tables-with-2-bytes-per-entry-4-kib-less-tables-no-measurable-change-of-the-speed-kept)).

Not measured: clang in the VM; the phone on a PC's pages; the literal tables trained again together with it.

## Text and source code in the training pages: at most 1.2% smaller there, up to 0.6% larger elsewhere, not kept

Status: not kept, 2027-01-02. Now: current.

*The tables are trained on one phone and one desktop, without a job that is mostly text or source code. Is the format worse there than it has to be? Hardly. Pages of a kernel build, a search server and a browser with Wikipedia articles, added to the training pages, make such
pages up to 1.2% smaller and eleven other samples up to 0.6% larger. Even tables made for nothing else save only 1.5% to 1.8% there, and cost up to 6.8% elsewhere. So the tables stay.* Code: none, the steps below.

**Setup.** The jobs' zram dumps of 31st December (`docs/swap-cost.md`, public data in a VM). The first half of each dump is for training, without the pages that are also in the second half: 71 491, 69 239 and 120 981 pages. 20 000 pages
of the second half are for the test. Added to `train-mix-1012`, all of them or a random third, `seqlz-train` with 128 starts as for today's tables. The code of `cbdcdb3`. Compressed bytes per page, a page above 3264 bytes counted as 4096:

| sample | today's tables | with a third | with all | trained on them alone |
| --- | ---: | ---: | ---: | ---: |
| kernel build | 582.8 | -0.49% | +0.13% | -1.83% |
| search server | 1469.6 | -0.50% | -1.15% | -1.63% |
| browser | 817.1 | -0.29% | -0.74% | -1.49% |
| p3 | 895.3 | +0.06% | +0.01% | +1.58% |
| p5 | 860.0 | +0.13% | 0.00% | +1.36% |
| phone-mi9t-2026-10-04 | 822.8 | +0.09% | 0.00% | +0.94% |
| Mi 9T, 16th October | 670.3 | 0.00% | +0.14% | +1.09% |
| Android 13 emulator | 880.2 | 0.00% | +0.17% | +0.95% |
| Android 15 emulator | 920.7 | +0.07% | +0.20% | +1.18% |
| zram0 | 941.8 | +0.28% | +0.34% | +0.34% |
| zram0-2026-09-24 | 1172.5 | +0.22% | +0.15% | +5.29% |
| zram0-2026-10-22 | 1217.8 | 0.00% | +0.58% | +6.75% |
| Chrome | 926.9 | +0.14% | +0.33% | +0.09% |
| Firefox | 879.1 | +0.09% | +0.21% | +0.06% |

Not measured: times, as the tables' sizes stay the same; text other than English and C; program files; a server's pages.

## The encoder's literal tables with 2 bytes per entry: 4 KiB less tables, no measurable change of the speed, kept

Status: kept, 2027-01-02. Now: current.

*The encoder has a code and a length for each of the 256 literals, 8 times, in 4 bytes each. Is there a cheaper layout? Yes, 2 bytes are enough: 10 bits of code and 6 bits of length. The tables shrink from 47 752 to 43 656 bytes, the
compressed blocks stay the same. It costs about 120 instructions more per page on x86-64, but neither the VM nor the Mi 9T shows a difference above the noise. Kept for the 4 KiB and not for the swap cost, which does not count the tables and did not get better: a kernel with zram carries the tables also where nobody uses it.* Code: `lit_put()` and `lit_flush()` in
`src/seqlz_compress_literals.c`, `build_lit()` in `src/seqlz_codes.c`, `LIT_CODE_AT` in `src/seqlz_tables.h`.

**How it works.** The encoder adds the entries of a stream up, and the low bits of the sum are the number of bits waiting to be written. At most 57 wait, so 6 bits are enough for the sum, and the code begins at bit 6 instead of 8. The code of 10 bits just fits above it.

**In the VM**, `MODE=swap`, Linux 4405c18c95d2, gcc 16.2.1, Ryzen 9 7950X at 3.6 GHz, 20 000 pages per set, 3 boots. The swap cost with `lz4` = 100. Each of the two sources was built twice:

| set | 4 bytes | 4 bytes, second build | 2 bytes | 2 bytes, second build |
| --- | ---: | ---: | ---: | ---: |
| p3 | 50.54 | 50.50 | 50.62 | 50.43 |
| phone-mi9t-2026-10-04 | 49.78 | 49.85 | 49.96 | 49.93 |
| zram0 | 51.15 | 51.27 | 51.41 | 51.22 |
| zram0-2026-09-24 | 53.96 | 53.78 | 54.06 | 53.92 |
| geometric mean | 51.33 | 51.33 | 51.49 | 51.35 |

Writes take 0.1% to 0.3% longer with the one build of the 2 bytes, and -0.2% to 0.0% with the other.

**On the Mi 9T**, zram in its own Linux 4.14, `BUS=1`, 6 rounds, mean µs per page:

| | 4 bytes | 4 bytes, second build | 2 bytes |
| --- | ---: | ---: | ---: |
| p3, A55 write | 31.19 | 31.26 | 31.20 |
| p3, A55 cold read | 33.02 | 33.45 | 33.53 |
| p3, A76 write | 10.89 | 10.91 | 10.89 |
| p3, A76 cold read | 8.07 | 7.96 | 8.33 |
| phone-mi9t-2026-10-04, A55 write | 29.26 | 29.31 | 29.28 |
| phone-mi9t-2026-10-04, A55 cold read | 33.61 | 32.70 | 32.81 |
| phone-mi9t-2026-10-04, A76 write | 10.36 | 10.41 | 10.45 |
| phone-mi9t-2026-10-04, A76 cold read | 8.29 | 7.89 | 8.06 |

The decoder is the same code, so the differences of the reads are noise only. The largest difference of a write is the A76 on the second set, 0.4% to 0.9% slower.

Not measured: clang in the VM; whether the 4 KiB help a CPU with a smaller cache than these. Not tried: a rotate instead of the shift by `64 - n` in the flushes inside the loop. By a count on paper it saves 1 to 2 instructions per flush, which is about what the change costs.
