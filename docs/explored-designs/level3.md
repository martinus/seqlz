# Explored designs: Level 3 and a literal table of the page's own

The entries of one area of the [catalog](../explored-designs.md#catalog). How to read and add them:
[explored-designs.md](../explored-designs.md).

seqlz has no level 3 since 1 January 2027 ([one level](format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)). Its deltas are what stayed, as an exclusive or with one
byte ([XOR deltas](literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).

## Levels 3 and 4: a hash chain priced by the tables, as small as `zstd` 3 on two of four dumps and faster to write and read, not kept

Status: not kept, 2026-10-09. Now: Today's seqlz-3 (kept 15 Oct) is another design: lazy step on the level 1-2 matcher plus own literal table, no hash chain; see 'Level 3, a lazy matcher'. Tables changed since.

*`seqlz_compress_hc()`, the same format and decoder as `seqlz-fast-lit`, finds the sequences with a
hash chain and takes the match that saves the most bits by the fixed tables, with one lazy step. On
the full dumps, level 3 stores 2.7% to 4.3% less than level 2, as much as `zstd` 3 on the first
desktop dump and 0.6% less on the first phone dump. It writes a page in 1.8 to 1.9 times the time of
level 2 and in 23% to 31% less time than `zstd` 3, and reads it 0.08 to 0.14 µs faster than level 2,
in less than half of `zstd`'s time. Level 4 searches deeper, 1.2% to 1.7% less than level 3, for 1.5
to 1.8 times its write time. With the swap times of the kernel VM level 3 follows level 2 on the hull
at 4.2 and 8.3 bytes per µs on two of four dumps, and `zstd` 3 drops off one of them; on the other two
`zstd` 3 is 3.5% and 5.5% smaller, because it codes the literals with a table of the page's own. Not
kept: level 3 pays only where a µs of writing is worth less than 4 to 8 bytes, and that is
`zstd`'s place, not the one of a codec that has to stay close to `lz4`.* Code: the branch `seqlz-hc`,
#143, closed without merging: `seqlz_compress_hc()` and `hc_match_page()` in its `src/seqlz.c`,
`seqlz-hc` in its harness (`src/zram_seqlz.c`), levels 3 and 4 in its `tools/kernel-port/`,
`tools/zram-vm/` and `tools/zram-phone/`. Issue #139.

**The matcher.** Every position of the page goes into a hash chain: `head[]` has the newest position
for each hash of 5 bytes, 2048 of them, `chain[]` for each position the one before with the same hash.
At a position where the repeated offset or the newest position of the chain has the same 4 bytes, the
search goes 4 steps down the chain, 16 at level 4. A match saves its length in literals at 6.5 bits
each and costs its token, its offset's bits and its length value, by the code lengths of the tables.
The one with the most bits saved wins, so the repeated offset beats a match one byte longer 300 bytes
back. Then one lazy step, two at level 4: a match one position on that saves more bits is taken
instead. Level 3 puts the last 2 positions of a match into the chain, level 4 all of them. The work
memory is 2048 heads and one link per position, 12 288 bytes; with the decoder's scratch 16 400 bytes
per CPU, below `lz4`'s 16 416 (C5), whichever context C5 limits (plan.md §3.3).

**How it got there.** `seqlz-hc` as a prototype in the harness, every parameter at run time, sizes on
the 20 000-page samples of four dumps (bytes per page in the zsmalloc model): desktop 1 is the first
desktop dump, of 23rd September, desktop 2 the one of 28th September, phone 1 and 2 the Mi 9T's dumps
of 3rd and 4th October; the time in TSC ticks per page from a loop over the 2000 pages of
the first desktop dump's small sample, without the kernel's flags:

| variant | desktop 1 | desktop 2 | phone 1 | phone 2 | ticks per page |
| --- | ---: | ---: | ---: | ---: | ---: |
| level 2 | 999.5 | 1237.2 | 708.4 | 899.0 | 21 100 |
| first prototype: depth 8, one lazy step, 4096 heads | 954.2 | | | | |
| depth 4, no lazy step | 972.7 | 1193.3 | 692.0 | 878.7 | |
| depth 4, one lazy step | 960.3 | 1172.6 | 682.0 | 867.8 | |
| depth 8, one lazy step | 957.9 | 1168.3 | 680.3 | 865.5 | |
| depth 8, two lazy steps | 957.2 | 1167.4 | 679.7 | 865.0 | |
| level 3: depth 4, one lazy step, 2048 heads, the last 2 positions of a match | 967.1 | 1186.1 | 684.9 | 872.7 | 39 500 |
| level 4: depth 16, two lazy steps, every position | 954.2 | 1163.5 | 677.8 | 862.9 | 68 300 |

The rows without ticks put every position of a match into the chain and have 4096 heads. The first
prototype compressed a page in 24.5 µs in the harness, level 2 in 5.0 and `zstd` 3 in 12.1. What
mattered for the time, in the order it was found:

* **The candidates' matches counted in full.** The first prototype called `count()` 1855 times per page
  and compared 19 700 bytes, on pages this repetitive most positions of a chain match. Counting a
  candidate only where its first 4 bytes and the 4 up to the best length so far match, as `lz4hc`
  does, cut that to 479 calls for 0.1% of memory. A match one byte longer with a dearer offset can
  still win, a shorter one with a cheaper offset is lost.
* **The positions without a match.** The search ran at every position: the base loop at depth 1, no
  lazy step, took 2.6 times level 2's cycles for the same matches. Now a loop like `match_page()`'s
  puts each position into the chain and searches only where the repeated offset or the newest position
  with the same hash have the same 4 bytes, 0.2% more memory.
* **The lazy step for longer matches.** The lazy step counts a match one position on only if it is
  longer than the current one less 1: 0.8 to 1 µs per page less, the same bytes. Without the lazy step
  for matches of 24 bytes and more, pages were 0.1% to 0.3% larger; it stops at 64.
* **The positions inside a match.** All of them into the chain: 0.2% to 0.9% smaller than only the
  last 2; the first 8 of them got most of it, for 8% more time. Level 3 has the last 2, level 4 all.
* **2048 heads instead of 4096**, so that compression and decompression fit C5 together: 0.1% to 0.2%
  more memory. With 2048 heads the newest position of a hash is often one of other bytes, and the
  search did not start. Level 4 also starts where the second position of the chain matches, 0.25% to
  0.3% less memory for 3% to 4% more time; at level 3 the same bytes cost 7% more time. Searching at
  every position at level 4: 0.1% less for 29% more time.
* **No gain:** literal prices from 6 to 7.5 bits, within 0.1% of each other; hashing 4 positions of a
  match from one load; the price of the literal length value out of the loop over candidates; a
  literal price per page, from what the best literal table costs the page's bytes, within 0.1% of the
  constant one.

**PC, userspace.** `tools/quick-bench.sh`, sizes on the whole dumps, times on their 20 000-page
samples, CPU 2 at 4.5 GHz, boost off, gcc 16.2.1 with the kernel's flags, the tables of 7 October.
Σ zsmalloc cost against the pages' size:

| codec | desktop 1 | desktop 2 | phone 1 | phone 2 |
| --- | ---: | ---: | ---: | ---: |
| `lz4` | 34.5% | 39.6% | 25.8% | 30.5% |
| `seqlz-fast-lit`, level 2 | 24.4% | 30.3% | 17.2% | 21.9% |
| level 3 | 23.6% | 29.0% | 16.7% | 21.3% |
| level 4 | 23.3% | 28.5% | 16.5% | 21.0% |
| `zstd` 3 | 23.6% | 27.3% | 16.8% | 20.9% |

Means and p99 per page on the samples, µs, the median of 5 processes for the cold read:

| codec | write, mean / p99 | cold read, mean / p99 | µs per page written |
| --- | --- | --- | --- |
| desktop 1: level 2 | 4.89 / 9.62 | 1.64 / 3.14 | 5.45 |
| level 3 | 9.10 / 18.90 | 1.51 / 3.08 | 9.61 |
| level 4 | 15.44 / 35.47 | 1.46 / 3.04 | 15.94 |
| `zstd` 3 | 11.92 / 22.45 | 3.60 / 6.80 | 13.14 |
| desktop 2: level 2 | 5.52 / 9.57 | 1.80 / 3.04 | 6.13 |
| level 3 | 9.78 / 18.26 | 1.66 / 2.95 | 10.34 |
| level 4 | 15.09 / 29.30 | 1.60 / 2.84 | 15.64 |
| `zstd` 3 | 12.65 / 22.36 | 3.77 / 6.38 | 13.93 |
| phone 1: level 2 | 3.50 / 8.33 | 1.31 / 2.87 | 3.95 |
| level 3 | 6.51 / 16.93 | 1.23 / 2.84 | 6.93 |
| level 4 | 11.92 / 30.99 | 1.23 / 2.78 | 12.33 |
| `zstd` 3 | 9.38 / 21.12 | 2.87 / 6.22 | 10.36 |
| phone 2: level 2 | 4.00 / 8.91 | 1.41 / 2.98 | 4.48 |
| level 3 | 7.25 / 17.41 | 1.31 / 2.92 | 7.69 |
| level 4 | 12.65 / 30.45 | 1.28 / 2.90 | 13.08 |
| `zstd` 3 | 10.43 / 21.04 | 3.19 / 6.40 | 11.51 |

The hull of `seqlz-score`, `r = 0.34`, bytes per µs: level 2 to level 3 at 7.8, 7.9 and 8.2 on
desktop 1 and both phone dumps, then level 4 at 2.0 and 1.3, or `zstd` 3 at 3.1 on the second phone
dump. On the second desktop dump level 3 is not on it: `zstd` 3 is 119 bytes per page below level 2
for 7.8 µs, 15.3 bytes per µs, and level 3 gets 51 bytes for 4.2 µs.

**Where `zstd` 3 is smaller: the literals.** On the second desktop dump's sample, level 3 needs 68
bytes per page more than `zstd` 3, most of it on pages that level 3 stores in 1.5 to 3.5 KiB: 120 to 500
bytes more each. Their literals have an order-0 entropy of about 2300 bytes per page, and the best of
the 8 fixed literal tables needs 3400 to 4400; `zstd` codes them with a table of the page's own. A table
per page, priced at the literals' entropy and 64 bytes for its lengths, would save 47 bytes per page
there, 43 on the second phone dump, 31 and 28 on the first ones. That is a change of the format, and
it was measured with `seqlz-opt` before:
[seqlz-opt with a literal table per page](literals.md#seqlz-opt-with-a-literal-table-per-page-less-memory-than-zstd-slower-reads-not-kept),
and for level 3 after it: [A literal table of the page's own at levels 3 and 4](#a-literal-table-of-the-pages-own-at-levels-3-and-4-25-to-34-less-a-second-literal-path-in-the-format-not-kept). The other thing `zstd` has
and seqlz has not, three repeated offsets instead of one, is worth less: of level 3's matches 3.5% to
7.4% have the offset before the last one, and 2.1% to 4.0% the one before that, and their offset bits
are 4.8 to 7.3 and 2.9 to 4.6 bytes per page on the samples of desktop 1, desktop 2 and phone 2, before
what more token symbols would cost.

**The writes' p99 (C2).** Level 3's p99 is about twice level 2's, 16.9 to 18.9 µs against 8.3 to
9.6, below `zstd` 3's 21.0 to 22.5, and its slowest page took 23 to 25 µs, `zstd` 3's 25 to 27. The
slowest 1% of the first desktop dump's sample are no outliers of the matcher: 20.2 µs on average, 2.5
times level 2 on the same pages and as long as `zstd` 3 on them, pages of 1.8 KiB on average with many
matches. The time per page against level 2 is highest for pages of 0.5 to 2 KiB, 1.9 times, and 1.0
for pages stored raw.

**In the kernel.** VM of `tools/zram-vm/run.sh` at `986c24e0fe44`, gcc 16.2.1, `MODE=swap`, the
backend's prefetch, 20 000 pages per dump, CPU 2 at 4.5 GHz, boost off, 3 boots per dump with the
order rotated, the means over the boots; bytes per page of zram's `mem_used_total`, the swap-out with
one call per page and the swap-in with the compressed data flushed, µs, `r = 0.34`:

| codec | bytes per page | swap-out | swap-in | µs per page written |
| --- | ---: | ---: | ---: | ---: |
| first desktop dump: `lz4` | 1450.3 | 6.41 | 3.24 | 7.52 |
| level 2 | 1037.5 | 7.37 | 3.74 | 8.64 |
| level 3 | 1019.0 | 11.79 | 3.71 | 13.06 |
| level 4 | 992.4 | 18.23 | 3.69 | 19.48 |
| `zstd` 3 | 1012.3 | 14.63 | 6.44 | 16.82 |
| dump of 24th September: `lz4` | 1754.4 | 6.99 | 3.29 | 8.10 |
| level 2 | 1284.4 | 8.20 | 3.98 | 9.55 |
| level 3 | 1240.8 | 13.09 | 3.97 | 14.44 |
| level 4 | 1227.7 | 19.13 | 3.94 | 20.47 |
| `zstd` 3 | 1197.4 | 15.78 | 6.72 | 18.06 |
| dump of 28th September: `lz4` | 1667.6 | 6.85 | 3.22 | 7.95 |
| level 2 | 1291.6 | 8.02 | 4.04 | 9.39 |
| level 3 | 1237.3 | 12.61 | 4.05 | 13.99 |
| level 4 | 1215.2 | 17.95 | 4.00 | 19.31 |
| `zstd` 3 | 1168.9 | 15.26 | 6.61 | 17.51 |
| second phone dump: `lz4` | 1291.2 | 5.84 | 3.12 | 6.90 |
| level 2 | 944.5 | 6.58 | 3.51 | 7.77 |
| level 3 | 915.4 | 10.11 | 3.48 | 11.29 |
| level 4 | 909.5 | 15.63 | 3.47 | 16.81 |
| `zstd` 3 | 906.8 | 13.43 | 6.04 | 15.48 |

Each mean moved by at most 0.51 µs between the boots, `zstd` 3's swap-out, the others' by 0.41 or
less. In the kernel level 3 writes a page 3.5 to 4.9 µs slower than level 2, 2.7 to 3.3 µs faster than
`zstd` 3, and swaps it in as fast as level 2, 2.6 to 2.8 µs faster than `zstd` 3. The hull of
`seqlz-score`: on the first desktop dump level 2, level 3 at 4.2 bytes per µs, level 4 at 4.1, and
`zstd` 3 off it, larger than level 4 and only 6.7 bytes smaller than level 3 for 3.8 µs more; on the
phone dump level 2, level 3 at 8.3, `zstd` 3 at 2.1. On the dumps of 24th and 28th September `zstd` 3
follows level 2 directly, at 10.2 and 15.1 bytes per µs, where level 3 has 8.9 and 11.8.

**On the phone, in its own kernel.** Mi 9T, `tools/zram-phone/run.sh`, each codec alone in its own
process, 3 rounds, the A55 at 1804.8 MHz and the A76 at 2208 MHz, `COOL=45`, the memory's clocks not
fixed, 19 752 pages of the second phone dump without the same-filled ones; zram's `mem_used_total` per
page, and the means over the rounds in µs, the cold read after 2 MiB of other data:

| codec | bytes per page | A55 write | A55 warm / cold read | A76 write | A76 warm / cold read |
| --- | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1304.8 | 26.84 | 9.72 / 45.69 | 9.95 | 3.75 / 6.35 |
| level 2 | 937.3 | 35.39 | 13.59 / 57.19 | 12.16 | 4.35 / 8.04 |
| level 3 | 911.6 | 65.09 | 13.23 / 57.80 | 22.59 | 4.28 / 7.85 |
| level 4 | 902.7 | 114.99 | 13.18 / 57.52 | 40.22 | 4.22 / 7.76 |
| `zstd` | 899.0 | 124.31 | 41.18 / 97.86 | 33.90 | 15.50 / 21.60 |

The rounds of a write differ by at most 0.5 µs, `zstd`'s by 4.4. Level 3 writes in 1.84 times level
2's time on the A55 and 1.86 times on the A76, half of `zstd`'s on the A55 and two thirds on the A76,
and reads as fast as level 2, 3.1 and 3.6 times as fast as `zstd` warm, 1.7 and 2.8 times cold. The
phone's `zstd` module, at its default level, stores 1.4% less than level 3, level 4 0.4% more than `zstd`. The score with `r = 0.34`, from level 2 on: on the
A76 level 3 at 2.5 bytes per µs, then `zstd` at 0.8, and level 4 off the hull; on the A55 level 3 at
0.86, level 4 at 0.18, then `zstd` at 0.16. On the little core every step after level 2 is dear,
because its writes take 3 times as long as on the big core.

Tests: pages of all kinds come back at both levels, with a state shared over pages, and are the bytes
`seqlz_encode()` writes for `seqlz_find_hc()`'s sequences; the spec decoder decodes them; a page of
another page's bytes has no match; nothing is read behind the page; any `dst` size. Three tests of the
choices, each failing under its mutation: an older position of the chain with a longer match (depth 1),
a longer match one position on (no lazy step), the repeated offset against a match one byte longer at a
dearer offset (prices by length). Pages of words: level 3 at least 2% smaller than level 2, level 4 at
least 0.5% smaller than level 3, failing with level 4's parameters set to level 3's. The roundtrip fuzz
target compresses at levels 3 and 4 too, 30 s per target without a finding, and the same-bytes test of
CI has them. KUnit runs all four levels and checks that each is smaller than the one before, which
fails with level 3 written as level 2. `tools/kernel-port/stress.sh` with levels 3 and 4, 3 minutes
each under KASAN, lockdep and UBSan: 11.2 million pages swapped out, none different, no report, the zram
selftests passed, and `mm_stat` of 20 000 pages of the first desktop dump the model's to the byte.

Not measured: level 3 with 16 KiB pages, where the chain needs 48 KiB per CPU.

**Why not kept.** Level 2 gets 300 to 400 bytes per µs against `lz4` on the hull, level 3 another 4 to
8 against level 2, and on two of four dumps in the VM it is not on the hull at all. Level 4 is on it on
one dump. Who values memory that much more than time uses `zstd` 3, which is smaller on two of the dumps
and slower on all of them. The levels need no change of the format or the decoder, but 850 lines in the
codec, its tests and the kernel port, 12 KiB of work memory per CPU, and two more levels for the patch
to explain and to test. `seqlz-fast-lit` stays at levels 1 and 2. The measurements hold for the branch
as long as the format and the tables do not change.

## A literal table of the page's own at levels 3 and 4: 2.5% to 3.4% less, a second literal path in the format, not kept

Status: not kept, 2026-10-09. Now: Taken on 15 Oct for seqlz-3 in 'Level 3, a lazy matcher and a literal table'; description now in byte order ('A page's own literal table in the order of the bytes').

*Levels 3 and 4 coded a page's literals with a Huffman table of the page's own where that and its
description saved at least 16 bytes against the best of the 8 fixed tables. In the kernel VM level 3
stored 2.5% to 3.4% less than with the fixed tables alone: less than `zstd` 3 on the first desktop
dump and the second phone dump, as much on the dump of 24th September and 2.3% more on the one of
28th September. It took 2.4 to 2.6 µs more per swap-out and 0.11 to 0.19 µs more per swap-in, and a
faster encoder got about half of the write time back on the PC later. Not kept, because it is a second
way to code the literals: a table description with its own rules for an invalid one, a parser of untrusted
input in the decoder and in both reference decoders, about 900 lines with the tests, for one level.*
Code: the branch `seqlz-own-lit`, `own_code()`, `own_lengths()`, `code_literals()` and `own_table()`
in its `src/seqlz.c`, the format in its `docs/format.md`, "A table of the page's own". Issue #139,
after [levels 3 and 4](#levels-3-and-4-a-hash-chain-priced-by-the-tables-as-small-as-zstd-3-on-two-of-four-dumps-and-faster-to-write-and-read-not-kept).

**Why it was measured again.** Where `zstd` 3 was still smaller than level 3, the literals were the
difference: on the pages it won by most, their order-0 entropy was about 2300 bytes and the best fixed
table needed 3400 to 4400. [seqlz-opt with a literal table per page](literals.md#seqlz-opt-with-a-literal-table-per-page-less-memory-than-zstd-slower-reads-not-kept)
had not kept a table per page, because its decoder built the table in a scratch 3.3 KB larger, which
does not fit C5 next to level 3's hash chain, and cold reads got 0.8 to 1 µs slower at p99. This time
the decoder needs no memory of its own.

**The format.** Byte 2 of coded literals got a flag, bit 6; with it, a description of the table follows
the stream sizes. It lists the bytes by code length from 1 to 10, within a length by value, each as its
distance to the byte before, with a fixed code of 10 symbols of at most 6 bits, and it ends where the
code is complete. That is the order of the canonical codes, so a decoder writes each byte's entries of
the decode table of 1024 entries while it reads the description, and it writes them into the page it
decodes into, which is free until the literals are decoded. Offline, on the code lengths of the pages
that gain, 20 000-page samples of three dumps, bytes saved per page after the description, every way
coded with codes of at most 6 bits:

| how the 256 lengths are sent | desktop 1 | desktop 2 | phone 2 |
| --- | ---: | ---: | ---: |
| each byte's length, by the length the best fixed table gives it | 24.4 | 43.0 | 32.9 |
| in the order of the fixed table's lengths, runs of absent bytes, one code per fixed length | 30.4 | 58.7 | 37.1 |
| byte order, runs of absent bytes, one code | 28.0 | 52.7 | 35.3 |
| by length, within a length by byte, as distances, one code (built) | 26.6 | 51.1 | 34.2 |

The one built costs 1 to 2.4 bytes per page more than byte order with runs, and is the one a decoder
turns into a table without a second pass. It took 2450 TSC ticks per table on the second phone dump's
pages, 163 symbols each on average, after 2773 in the first version. On the PC, cold decodes of the
pages that went from a fixed table to their own were between 0.8% faster and 6.5% slower on three
dumps.

**The encoder.** Level 3 in TSC ticks per page on the PC, the 20 000-page samples of the first desktop
dump and the second phone dump, the best of 5 loops over all pages, CPU 2 at 4.5 GHz, boost off, gcc
16.2.1 with the kernel's flags; compressed bytes per page, not the zsmalloc model:

| variant | desktop 1 ticks | phone 2 ticks | desktop 1 bytes | phone 2 bytes |
| --- | ---: | ---: | ---: | ---: |
| fixed tables only | 38 500 | 31 100 | 929.7 | 838.4 |
| own table, a Huffman code of at most 10 bits | 47 800 | 40 400 | 910.2 | 817.5 |
| lengths without sorting | 46 800 | 39 400 | 910.4 | 817.7 |
| and an entropy check first | 43 000 | 35 600 | 910.4 | 817.7 |

* **The Huffman code** was Moffat and Katajainen's in-place algorithm on the bytes sorted by
  frequency, halving the weights where a code got longer than 10 bits. With the histogram, the
  canonical codes, the description and the streams' sizes it was 9300 ticks per page; `perf stat`
  showed about 23 000 instructions more per page than the fixed tables, and 47 more mispredictions.
* **Lengths without sorting.** Each byte gets the shortest length `l` with `freq * 2^l >= literals`,
  at most 10 bits, then the code is made complete in the order of how much a byte gains from a code one
  bit shorter, from 16 buckets. Offline that costs 0.02% of the literals' bits against the Huffman
  code, 0.2 bytes per page. It saved only 1000 ticks: the loops over the bytes cost about as much as the
  sort did.
* **The entropy check.** The code was built on 95% of the pages and won on 25%. The literals' entropy,
  from a table of 32 logarithms, and 0.45 bytes of description per byte with a code say before the code
  is built whether it can save 16 bytes against the fixed table and stay below the bytes where the
  literals stay raw. Offline that builds the code on 21% to 27% of the pages it was built on before, for 0.01
  to 0.02 bytes per page; measured the same bytes, 3800 ticks less.
* **No gain:** the histogram counted by the matcher, while it copies the literals, 1270 and 250 ticks
  more; counted in the fixed tables' pass over the literals, 350 to 450 more; four histograms instead
  of two, within the noise. The fixed tables' cost cannot replace the histogram either: pages gain
  from their own table where the fixed ones fit badly, and building the histogram only where they fit
  well loses 2.7 and 5.1 bytes per page. The streams' sizes from the bits written instead of a pass of
  their own would save 370 ticks at most.

That leaves 4500 ticks per page more than the fixed tables, 12% and 15% more per write: the histogram
alone costs 1600, the fixed tables' cost pass 800.

**Kernel VM.** `tools/zram-vm/run.sh MODE=swap BOOTS=3`, the 20 000-page samples, the means of 3 boots
in µs; an encoder like the second row's above. `zstd` 3 is zram's default:

| dump | fixed: bytes / swap-out / swap-in | own: bytes / swap-out / swap-in | `zstd` 3: bytes / swap-out / swap-in |
| --- | --- | --- | --- |
| desktop 1 | 1019.0 / 11.85 / 3.70 | 987.3 / 14.28 / 3.81 | 1012.3 / 14.63 / 6.43 |
| 24th September | 1240.8 / 13.15 / 3.95 | 1200.3 / 15.78 / 4.11 | 1197.4 / 15.84 / 6.72 |
| 28th September | 1237.3 / 12.62 / 4.04 | 1195.6 / 15.08 / 4.23 | 1168.9 / 15.27 / 6.63 |
| phone 2 | 915.4 / 10.13 / 3.46 | 892.1 / 12.58 / 3.58 | 906.8 / 13.32 / 6.03 |

The boots of a codec differ by at most 0.27 µs. With the score's `r = 0.34`, level 3 with its own tables
follows `seqlz-fast-lit` on the hull of three dumps, at 7.3, 11.1 and 8.7 bytes per µs, and level 3 with
the fixed tables is on none of them; on the dump of 28th September `zstd` 3 stays next.

**Phone.** The Mi 9T, zram in its own kernel, `tools/zram-phone/run.sh`, the second phone dump, 19 752
pages, means in µs, the cold read after 2 MiB of other data; "own or fixed" is what was built, "own
only" every coded page with its own table:

| level 3 | bytes per page | A55 write | A55 warm / cold read | A76 write | A76 warm / cold read |
| --- | ---: | ---: | ---: | ---: | ---: |
| fixed tables | 911.6 | 65.0 | 13.31 / 57.2 | 22.6 | 4.20 / 7.91 |
| own or fixed | 889.4 | 83.9 | 14.15 / 56.3 | 29.2 | 4.58 / 8.25 |
| own only | 894.8 | 84.7 | 14.46 / 59.1 | 29.6 | 4.65 / 8.51 |
| `zstd` | 899.0 | 123.7 | 41.1 / 103.9 | 34.2 | 15.4 / 21.3 |

On the A55 the writes took 29% more, before the entropy check; cold reads are the same, the fixed
table also has to come from memory. "Own only" is 5.4 bytes per page larger and slower to read, so the
fixed tables cannot go: they are also what decides fastest whether coding the literals pays at all.

**Level 2 with its own tables**, on the PC only, with the entropy check: 2.0% and 2.4% fewer bytes for
21% and 25% more time per write, 961.1 to 941.4 and 863.9 to 843.1 bytes per page for 20 400 to 24 800
and 16 900 to 21 200 ticks. Level 2 has to stay close to `lz4`, so this was not tried in the VM.

**Why not kept.** 2.5% to 3.4% at level 3 bring it to `zstd` 3's size on three of four dumps, which is
what level 3 is for. The price is the format: a flag, a description with its own code and its rules for
an invalid one, a decoder path that builds a table from untrusted input, and the same in both reference
decoders, for a level that is not kept either. `seqlz-fast-lit` stays with one of 8 fixed literal
tables per page. If the format ever gets a second way to code the literals anyway, the branch is the
place to start, but only the PC measured the encoder with the entropy check.

## Level 3, a lazy matcher and a literal table of the page's own: zstd 3's memory in less than half its time on the phone, kept

Status: kept, 2026-10-15. Now: removed with level 3 on 1 Jan 2027 ([one level](format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)). Before: current, its literals XORed since 21 Oct ([the XOR](#level-3-xors-its-literals-with-an-earlier-byte-of-the-page-38-fewer-bytes-than-seqlz-3-of-15-october-kept)); three small changes to its matcher 16 Oct, none faster ([level 3 matcher](#level-3s-matcher-three-small-changes-none-faster-at-the-same-bytes-not-kept)); recompression with it ([recompression with level 3](recompression.md#recompression-with-level-3-78-to-101-µs-per-page-level-3s-memory-at-level-1s-write-time-on-the-hull-where-idle-time-weighs-less-than-03)); its chart levels-phone.svg is drawn with r = 0.73 since 16 Oct, the table below has the times for either; its own table has to save 32 bytes, not 16, and its literals are coded from 19 bytes since 31 Oct ([thresholds per level](literals.md#the-literal-coding-thresholds-per-level-35-bytes-at-level-2-19-at-level-3-own-tables-from-32-33-and-49-bytes-per-page-less-kept)); its own table from 1280 literals, not 512, and an estimate of 80 bytes saved since 20 Dec ([own table from 1280 literals](#level-3s-own-table-from-1280-literals-its-deltas-priced-on-every-29th-59-less-time-per-page-in-the-vm-for-11-more-memory-kept)). No lazy step and no step back since 22 Dec ([greedy level 3](#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)).

*`seqlz_compress()` at level 3, `seqlz-3` in the harness: the matcher of levels 1 and 2 with one lazy
step and the step back, and the literals coded with a table of the page's own where that saves 16 bytes
against the best fixed table. On ten 20 000-page samples it stores 0.30% more than `zstd` 3 on average,
from 1.56% less to 3.45% more, less on four of them, and 4.5% less than level 2. On the Mi 9T's
Cortex-A76, zram in its own kernel, a page written takes 19.0 µs against 43.7 for `zstd` 3 and
14.6 for level 2, by the score of [plan.md §1.1](../plan.md#11-the-score-memory-against-time-not-bars);
54.1, 137.7 and 43.6 on the A55. Kept: Martin asked for it on 15th October 2026, with the
levels named by number, `seqlz-1` to `seqlz-3`, so that what a level does can change without a new
name.*
Code: `seqlz_lazy()` and the `lazy` branch of `seqlz_match_page()` in `src/page_lz.h`; `struct
own_work`, `own_code()`, `own_lengths()` and `code_literals()` in `src/seqlz_compress.c`; `own_table()`
in `src/seqlz_decompress.c`; `build_own()` in `src/seqlz_codes.c`; the format in
[format.md, "A page's own literal table"](https://github.com/martinus/seqlz/blob/three-levels/docs/format.md#a-blocks-own-literal-table).

**What changed since 9th October.** [A literal table of the page's own at levels 3 and 4](#a-literal-table-of-the-pages-own-at-levels-3-and-4-25-to-34-less-a-second-literal-path-in-the-format-not-kept)
had the same idea on top of [a hash chain](#levels-3-and-4-a-hash-chain-priced-by-the-tables-as-small-as-zstd-3-on-two-of-four-dumps-and-faster-to-write-and-read-not-kept)
and was not kept: 1.8 to 1.9 times level 2's write time, and a second way to code the literals in the
format. This level 3 replaces the hash chain with one lazy step, from the unmerged branch
`explored-night-1014` ("The matcher lazy by one position"), and makes the table's part cheaper. The
second way to code the literals is still there: byte 2's code 8, a description with its own rules for an
invalid one, its parser in the decoder and in both reference decoders.

**The parts**, each measured on 14th and 15th October:

* **The lazy step.** A match shorter than 20 bytes is taken only where the next position has no longer
  one, at the repeated offset or at the hash table's entry; else the byte becomes a literal. Bytes per
  page on the first 20 000 pages of p3 and the samples of 23rd and 24th September, with the step below
  a length of 4 + n bytes: n = 0 (no step) 894.9 / 961.7 / 1204.9, 4: 888.6 / 955.0 / 1193.9, 8: 886.0 /
  952.0 / 1190.8, 16: 884.7 / 950.2 / 1189.2, 32: 884.0 / 949.4 / 1188.4, always 883.1 / 948.9 / 1187.9.
  16 keeps most of it. On its own it was a point on no hull once the own table was there (VM below).
* **The step back.** Levels 1 and 2 lost it in [PR #213](matcher.md#the-matcher-without-its-step-back-writes-66-faster-on-the-a76-and-1-to-2-in-the-vm-kept);
  level 3 keeps it: without it level 3 is 0.69% larger on ten dumps, 4.2 to 12.0 bytes per page, and
  on the A76 in userspace writes 2.1% faster and reads 3.5% slower, about 22 bytes per µs.
* **The histogram counted in `lit_cost()`**, the pass over the literals that prices the fixed tables,
  two histograms for even and odd literals: the same bytes, and the own table makes writes 20.2% instead
  of 23.9% slower in userspace on the A76; in the phone's kernel, together with the step back gone,
  15.24 instead of 14.13 µs on the A76 and 42.21 instead of 39.93 on the A55. On the PC on 9th October
  this had saved nothing.
* **Only from 512 literals.** Pages with fewer gain little, from the offline count on p3 on 15th
  October: 0.00, 0.20 and 1.15 bytes per page for pages below 128, 256 and 512 literals, 3.19 below 1024
  and 24.43 above. Userspace on the A76, nobx with the fused histogram, against no own table:

  | own table from | bytes per page, p3 | write | read |
  | ---: | ---: | ---: | ---: |
  | 512 literals | 828.6 | +21.4% | +7.7% |
  | 768 | 829.6 | +17.7% | +5.5% |
  | 1024 | 831.1 | +11.8% to +13.1% | +5.2% to +5.9% |
  | 1536 | 834.7 | +7.2% | +7.7% |
  | 2048 | 837.6 | +4.5% | +4.2% |

  In the kernel VM, 3 boots, both 512 and 2048 were on the hull on p3, p5 and the dump of 24th
  September. Level 3 takes 512, where it saves most. An own table in level 2 from 2048 literals was not
  built: it saved little on the desktop dumps.
* **The description in the order of the bytes**, see the entry below: 0.5% smaller pages than the one by
  code length of 9th October.
* **16 KiB pages.** The work of the own table, 4096 bytes, sits at the end of the matcher's state, behind
  the copy of the literals, so a page gets one only with at most 12 288 literals; every page of 4 KiB
  does. The state stays 8 KiB and 16 KiB.

**Sizes**, the bench's zsmalloc model, bytes per page, the 20 000-page samples, the code of this PR. p1,
p2 and p4 are among the pages the tables were trained on, the others are not:

| dump | `lz4` | `zstd` 3 | level 1 | level 2 | level 3 | level 3 against `zstd` 3 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| p1 | 1184.1 | 817.6 | 899.9 | 849.1 | 812.8 | -0.59% |
| p2 | 1356.5 | 938.8 | 1052.3 | 985.6 | 939.8 | +0.11% |
| p3 | 1364.0 | 951.4 | 1071.1 | 997.0 | 952.0 | +0.06% |
| p4 | 1369.1 | 954.4 | 1078.4 | 1004.8 | 959.6 | +0.54% |
| p5 | 1328.6 | 900.6 | 1013.8 | 951.2 | 906.8 | +0.69% |
| desktop, 23rd September | 1411.8 | 964.6 | 1079.9 | 991.2 | 956.8 | -0.81% |
| desktop, 24th September | 1737.3 | 1163.0 | 1445.6 | 1239.4 | 1176.8 | +1.19% |
| desktop, 28th September | 1622.2 | 1120.3 | 1405.4 | 1214.0 | 1158.9 | +3.45% |
| phone, 3rd October | 1059.3 | 692.0 | 749.6 | 716.3 | 681.2 | -1.56% |
| phone, 4th October | 1248.7 | 860.7 | 951.0 | 898.4 | 860.0 | -0.08% |

Level 3 gives 18% to 20% of the pages a table of their own (p3 and the 23rd September sample), and its
description takes 73 and 52 bytes per page on average there, 0.41 and 0.49 bytes per byte with a code.

**Phone**, the Mi 9T, zram in its own kernel, `tools/zram-phone/run.sh` with `BUS=1`, the 19 775 pages
of p3, NDK r21e's clang 9 with the module's flags, `lz4` and `zstd` 3 as the phone kernel's modules,
means of 3 rounds in µs, and the score `write + 0.34 * cold read`:

| codec | bytes per page | A76 write | A76 warm / cold read | A76 score | A55 write | A55 warm / cold read | A55 score |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1364.0 | 10.16 | 3.65 / 6.06 | 12.22 | 25.48 | 8.85 / 23.68 | 33.53 |
| `zstd` 3 | 951.4 | 36.41 | 16.10 / 21.39 | 43.68 | 114.23 | 39.38 / 69.03 | 137.70 |
| level 1 | 1071.1 | 10.70 | 3.84 / 6.97 | 13.07 | 29.06 | 11.35 / 29.07 | 38.94 |
| level 2 | 997.0 | 11.94 | 4.50 / 7.77 | 14.58 | 32.78 | 12.91 / 31.68 | 43.55 |
| level 3 | 952.0 | 16.18 | 4.88 / 8.30 | 19.00 | 42.38 | 14.00 / 34.59 | 54.14 |

From level 2 to level 3 a µs saves 10.2 bytes per page on the A76 and 4.2 on the A55, from level 3 to
`zstd` 3 0.02 and 0.01: `zstd` 3 is the better choice only where a µs is worth less than that.

![seqlz's levels against lz4 and zstd 3 on the Mi 9T, memory against time](../plots/levels-phone-2026-10-15.svg)

The chart is `tools/plot-levels.py` (in the tag `three-levels`) on this run.

Against the code of the experiments, the same level 3 in the old byte 2 and with the description's code
counted on p3 and two desktop dumps, the code of this PR writes 1.7% slower on the A76 and 4.3% faster on the
A55, 16.18 against 15.91 and 42.38 against 44.27 µs, and reads within the noise, 4.88 / 8.30 against
4.92 / 8.24 µs on the A76. The table fill of the own table's
decoder costs reads: with one loop over all lengths and a branch per byte on how many entries it has,
level 3 read 1.5% slower warm than the experiment in userspace on the A76; with a loop per length,
2.7% faster, as fast as the experiment's stores of 4 entries for codes of 9 and 10 bits, which give
another table on a big-endian CPU. Cold reads on the A76 moved by ±5% between runs of the same binary.

**Kernel VM**, `tools/zram-vm/run.sh MODE=swap BOOTS=3`, Ryzen 9 7950X, the samples, bytes per page /
swap-out / cold swap-in in µs, means of 3 boots, on 15th October; `own` with the description by code
length, `own+lazy` the combination without the fused histogram, so slower to write than this PR:

| dump | `lz4` | `seqlz-fast-lit` | lazy | own | own+lazy | `zstd` 3 |
| --- | --- | --- | --- | --- | --- | --- |
| p3 | 1408.1 / 5.96 / 3.14 | 1039.1 / 6.68 / 3.84 | 1032.8 / 7.52 / 3.82 | 1003.5 / 7.72 / 3.93 | 998.8 / 8.53 / 3.92 | 998.4 / 14.00 / 6.28 |
| p5 | 1366.8 / 6.05 / 3.21 | 995.1 / 6.71 / 3.80 | 989.3 / 7.58 / 3.78 | 972.3 / 7.61 / 3.90 | 960.5 / 8.50 / 3.90 | 943.9 / 13.83 / 6.26 |
| 23rd September | 1450.3 / 6.40 / 3.24 | 1029.7 / 7.24 / 3.91 | 1016.8 / 8.20 / 3.93 | 1016.2 / 8.04 / 3.99 | 998.6 / 8.96 / 3.98 | 1012.3 / 14.62 / 6.41 |
| 24th September | 1754.4 / 6.97 / 3.30 | 1268.5 / 7.99 / 4.21 | 1252.3 / 9.17 / 4.20 | 1227.9 / 9.12 / 4.30 | 1217.9 / 10.24 / 4.30 | 1197.4 / 15.89 / 6.68 |

The hull by `seqlz-score`: `seqlz-fast-lit`, then own, then own+lazy, then `zstd` 3 on p3, p5 and
the 24th September; on the 23rd own+lazy right after `seqlz-fast-lit`, and `zstd` 3 off the hull. From
own+lazy to `zstd` 3 a µs saves 0.1 to 3.2 bytes per page. The lazy step alone is on no hull.

**Kernel VM, the level 3 of this PR**, measured after the merge: `tools/zram-vm/run.sh` at `613b86a`,
`MODE=swap`, `BOOTS=3`, the same samples, CPU 2 at 4.5 GHz, boost off, gcc 16.2.1, bytes per page /
swap-out / cold swap-in in µs, means of 3 boots, on 15th October:

| dump | `lz4` | level 1 | level 2 | level 3 | `zstd` 3 |
| --- | --- | --- | --- | --- | --- |
| p3 | 1408.1 / 5.99 / 3.13 | 1114.7 / 6.24 / 3.53 | 1037.5 / 6.73 / 3.84 | 993.4 / 8.74 / 4.02 | 998.4 / 13.97 / 6.32 |
| p5 | 1366.8 / 6.61 / 3.31 | 1063.3 / 6.82 / 3.70 | 998.8 / 7.33 / 3.93 | 957.0 / 9.26 / 4.09 | 943.9 / 14.60 / 6.47 |
| 23rd September | 1450.3 / 6.50 / 3.27 | 1119.0 / 6.88 / 3.76 | 1033.0 / 7.36 / 3.97 | 995.7 / 9.25 / 4.07 | 1012.3 / 14.62 / 6.48 |
| 24th September | 1754.4 / 7.07 / 3.30 | 1477.6 / 7.34 / 3.88 | 1268.5 / 8.11 / 4.25 | 1211.7 / 10.54 / 4.39 | 1197.4 / 15.97 / 6.78 |

The hull by `seqlz-score` is `lz4`, level 1, level 2, level 3 on all four. From level 2 to level 3 a
µs saves 19.4 to 22.9 bytes per page. Level 3 stores 0.5% and 1.6% less than `zstd` 3 on p3 and the
23rd September, which puts `zstd` 3 off the hull there, and 1.4% and 1.2% more on p5 and the 24th
September, where `zstd` 3 follows at 2.1 and 2.3 bytes per µs. Its time per page written is 34% to 37%
less than `zstd` 3's, and 1.9 to 2.5 µs more than level 2's. The p5 run had one slow boot: `lz4`'s
swap-out was 6.14 to 6.91 µs over the 3 boots, its same-filled pages 2.53 to 3.18.

**Not kept.** The own table's gate on every 4th literal, slower, and wrong on pages of 32-bit values,
where every 4th byte is one lane of them; one pass for the histograms' sum and the entropy, no gain; the
description in Exp-Golomb codes, see below; the lazy step as a level of its own.

## A page's own literal table in the order of the bytes, decoded two lengths at a time: 0.5% smaller than by code length, reads 2.9% slower on the A76, kept

Status: kept, 2026-10-15. Now: removed with level 3 on 1 Jan 2027 ([one level](format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)). Before: the table is built [in the work memory](#level-3s-own-table-in-the-decoders-work-memory-not-in-the-page-a-racing-o_direct-read-made-it-fail-the-same-memory-kept) since 22 Dec, not in the page. A code chosen by the symbol before would save 5.4 bytes per description, 1.1 per page, counted offline, not built ([OWN chosen by the symbol before](#own-chosen-by-the-symbol-before-54-bytes-per-description-11-bytes-per-page-counted-offline-not-built)).

*The description of a page's own table in [format.md](https://github.com/martinus/seqlz/blob/three-levels/docs/format.md#a-blocks-own-literal-table): the code
length of every byte with a code, in the order of the bytes, with runs of the bytes without one, as
symbols of a fixed prefix code of 19 symbols of at most 8 bits, `OWN`. On 9th October it was the bytes
by code length, each as its distance to the one before. In byte order the bytes take no bits of their
own: pages get 0.5% smaller. The decoder then has to sort the bytes by length; with a bucket per length
and a lookup that decodes two lengths at a time it builds a table in 1.7 µs on the A76, 36% less than
the first version, and level 3 reads 2.9% slower than with the description by length, 1.0% on the A55.
Kept, at about 34 bytes per µs on the A76.*
Code: `own_code()` in `src/seqlz_compress.c`, `own_table()` in `src/seqlz_decompress.c`, `build_own()`
and `struct own_table` for the code; the code's counts are the `own` line of `bench/seqlz_counts_4k.txt`.

**The description.** Bytes per own table, offline on the tables level 3 made on p3 and the samples of
23rd and 24th September, each way with a code built for it:

| how the lengths are sent | p3 | 23rd September | 24th September |
| --- | ---: | ---: | ---: |
| by length, distances, Exp-Golomb order 0 | 94.6 | 65.4 | 46.5 |
| by length, distances, Exp-Golomb order 1 | 83.4 | 58.8 | 41.7 |
| by length, distances, Exp-Golomb order 2 | 86.0 | 59.4 | 42.6 |
| by length, a prefix code for the distance's class and its bits | 80.5 | 56.9 | 40.4 |
| byte order, lengths and runs, a prefix code (built) | 70.0 | 50.8 | 38.5 |
| byte order, changes of the length and runs | 70.6 | 51.5 | 36.8 |

Exp-Golomb order 1 had replaced the code of 9th October first: tables built 12% faster on the PC, pages
0.3 to 0.6 bytes larger. Byte order with lengths and runs then saved 4.9, 2.6 and 2.7 bytes per page
against it on p3 and the two desktop samples, 0.56% and 0.52% in userspace on the A76 and the A55.

**The code** `OWN` is counted on the descriptions of the pages the tables were trained on,
`seqlz-train --corpus train-mix --own-counts`: 209 923 of the 1 091 983 pages get an own table
at level 3, 210 160 after a second round with the code of the first, which gave the same lengths. The
code of the experiments, counted on p3 and two desktop dumps, had two lengths that differ; p3 got 0.1
bytes per page smaller with the trained one. For 16 KiB pages it is counted on the emulator's training
pages, 4410 with an own table.

**The decoder.** The table is built in the page the decoder writes to, before any byte of the page is
written. Building alone, the 3657 own tables of p3, 20 repetitions, ns per table, every variant checked
against the first entry by entry under ASan and UBSan on the PC:

| variant | A76 | A55 |
| --- | ---: | ---: |
| V1: a lookup per symbol, the bytes sorted by length, then the canonical fill | 2543 to 2677 | 6949 to 7027 |
| V3: no branch on run or length, a run as a length of 11 | 3026 to 3059 | |
| V4: V3 with a wide entry per code | 2808 to 2835 | |
| V2: V4 with each byte's rank taken while reading, no sort | 3306 to 3449 | |
| V6: each byte into a bucket of its length while reading, no sort | 2082 to 2121 | 5209 to 5218 |
| V7: V6 and two lengths per lookup where the 8 bits hold both | 1995 to 2039 | 4694 to 4712 |
| V8: V7 and stores of 4 entries for codes of 9 and 10 bits | 1931 | 4261 to 4320 |
| V9: V8, each length with the run before it, the checks after the loop (built) | 1689 to 1740 | 3807 to 3832 |
| V10: V9 with the counts per length in two registers | 1943 | 4527 |
| V11: V9 with a lookup of 10 bits, a table of 4 KiB | 1585 to 1647 | 3613 to 3663 |

Reading the description is about 60% of V1's time (`simpleperf`, V1 against V1 stopped after reading).
V11 is 5% to 6% faster than V9 when its table is warm; it is not kept, because its 4 KiB table is 64 more
cache lines for a cold read, not measured. The fill in this PR is V9's with a loop per length instead of
the stores of 4 entries for 9 and 10 bits, which wrote another table on big-endian CPUs; it reads as fast,
see the entry above.

Level 3 with V9 in userspace, p3, ns per page, the description by length against byte order:

| | bytes | A76 write | A76 read | A55 write | A55 read |
| --- | ---: | ---: | ---: | ---: | ---: |
| by length | 816.4 | 12 529 | 3539 | 33 630 | 10 573 |
| byte order | 811.8 | 12 628 | 3643 | 33 907 | 10 680 |

4.6 bytes for 0.13 µs on the A76, 34 bytes per µs, and 4.3 bytes for 0.31 µs on the A55, 14 bytes per
µs; with V1 it was 18 and 8.

## OWN chosen by the symbol before: 5.4 bytes per description, 1.1 bytes per page, counted offline, not built

Status: not built, 2026-10-16. Now: current.

*`OWN` codes each length and run of a page's own literal table with one fixed code. Neighbouring byte
values tend to have similar lengths, so a code chosen by the symbol before should be shorter. It is:
with 12 codes, one per symbol before (start, length 1 to 10, a run), a description takes 58.67 instead
of 64.08 bytes, 9.1% less; with 6 codes (the length before 6 or less, 7, 8, 9, 10, or a run or the
start) 59.46, 7.7% less. Per page that is 1.11 and 0.94 bytes, 0.12% and 0.10% of the compressed
bytes, as only 20.2% of the pages have a table of their own. Not built: 12 code tables in the format
and a context in `own_table()` for 0.12%.* Code: `tools/seqlz-bound/owndump.c`,
`tools/seqlz-bound/own_context.py`.

Counted offline on the code of `25317e6`. `owndump` compresses every page at level 3 with the real
encoder and keeps the pages with a table of their own; `own_context.py` parses each description with
`OWN` (its length checked against the reference decoder's), then prices the same symbols with codes
trained on `train-mix` (210 160 descriptions, the pages `OWN` was counted on), at most 8 bits per code
like `OWN`. A code trained the same way without a context gives `OWN`'s lengths exactly, so the
pricing matches the format. A run never follows a run, and a run of 256 to 511 is never valid, so the
context codes give neither a code. Bytes per description, the byte padding included, on the
20 000-page samples (p1, p2, p4 and some pages of the 28th September are in `train-mix`):

| model | p1 | p2 | p3 | p4 | p5 | 23rd Sep | 24th Sep | 28th Sep | phone 3rd Oct | phone 4th Oct | mean |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `OWN` as it is | 70.58 | 72.55 | 72.72 | 70.95 | 72.89 | 51.77 | 40.50 | 38.64 | 76.57 | 73.63 | 64.08 |
| after a run or not, 2 codes | 69.92 | 71.97 | 72.21 | 70.43 | 72.23 | 51.02 | 39.73 | 37.88 | 75.81 | 72.97 | 63.42 |
| the length before, 6 codes | 66.27 | 67.65 | 67.08 | 65.76 | 68.61 | 47.08 | 35.89 | 34.04 | 72.73 | 69.53 | 59.46 |
| the symbol before, 12 codes | 65.49 | 67.02 | 66.50 | 65.07 | 67.86 | 46.36 | 34.55 | 33.05 | 72.00 | 68.85 | 58.67 |
| descriptions | 2571 | 3861 | 3675 | 3542 | 3533 | 3954 | 7640 | 6552 | 2230 | 2781 | |

* **The gain holds on pages not trained on.** On the six samples outside `train-mix` the 12 codes save
  5.33 bytes per description, on all ten 5.41.
* **Per page it is small.** 11.2% to 38.2% of the pages have a table of their own, so the 12 codes save
  0.51 to 2.27 bytes per page, 1.11 on average, 0.078% to 0.202% of the compressed bytes (a page stored
  raw counted as 4096), 0.118% on average. The 6 codes 0.94 bytes, 0.10%. A cheaper description would
  also give a few more pages a table of their own (it needs to save 16 bytes); not counted.
* **"After a run" alone is 0.66 bytes per description**: after a run only a length can come, and `OWN`
  keeps code space for runs there.
* **A context does what a delta did not.** Sending the changes of the length in one code saved 0.1
  bytes per description on average ("A page's own literal table in the order of the bytes"): the correlation is
  there, a single code cannot use it.

What it would cost, not built: 12 (or 6) code tables of 19 lengths in the format, their SHA-256 rows,
both reference decoders; the encoder picks the code by the symbol before; `own_table()` decodes two
lengths per lookup today, which needs a table per context or one symbol per lookup. At the score's
exchange rate from level 2 to level 3 in the kernel VM, 19.4 to 22.9 bytes per µs, 1.11 bytes per page
is worth about 0.05 µs per page written, so the whole change, writes and reads, would have to cost less
than that. Not measured: any time.

```sh
gcc -O2 -Isrc -o owndump tools/seqlz-bound/owndump.c src/seqlz_{codes,compress,decompress,default_tables,lit_sets}.c
./owndump ~/seqlz-corpus/phone-dump/train-mix.pages train.bin       # 8 s
./owndump ~/seqlz-corpus/phone-dump/p3-sample20000.pages p3.bin    # and the other samples
python3 tools/seqlz-bound/own_context.py train.bin p3.bin ...          # 2 min
```

## Level 3's matcher, three small changes: none faster at the same bytes, not kept

Status: not kept, 2026-10-16. Now: no lazy step and no step back since 22 Dec ([greedy level 3](#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)).

*Level 3 writes 35% slower than level 2 on the A76. Where its time goes, perf on x86-64: 26 459
cycles per page against 18 498 for level 2 on p3, about 3700 more in the matcher (the lazy step and the
step back), 3200 in `own_code()` and `own_lengths()`, 700 more in `code_literals()`. Three changes to
the matcher: the step back 8 bytes at a time with one compare, 0.4% to 0.8% more cycles; the lazy step's
two candidates tested with one branch, 0.1% to 0.5% more; the lazy step only below 12 bytes instead of
20, 1.3% to 1.4% fewer cycles for 1.5 to 1.8 bytes per page more, 20 bytes per µs, the exchange rate
of the step from level 2 to level 3 itself. None below the hull, not kept.* Code: not committed;
`seqlz_lazy()` and the step back in `seqlz_match_page()`, `src/page_lz.h`; `SEQLZ_LAZY_LEN`.

A loop compressing the first 2000 pages of a sample 20 times at level 3, `src/seqlz_compress.c` built with
the kernel's flags, `perf stat` on CPU 2 at 4.5 GHz, boost off, 5 runs each, the variants in turns,
cycles per page, mean and range:

| variant | p3 | 24th September | bytes, 2000 pages of p3 / 24th September |
| --- | --- | --- | --- |
| `main` | 26 227, 26 140 to 26 337 | 28 026, 27 931 to 28 187 | 1 715 129 / 1 917 778 |
| step back 8 bytes at a time | 26 445, 26 283 to 26 783 | 28 127, 28 021 to 28 216 | the same |
| one branch for both lazy candidates | 26 251, 26 182 to 26 362 | 28 162, 28 048 to 28 406 | the same |
| `main`, again | 26 288, 26 171 to 26 444 | 28 010, 27 913 to 28 135 | |
| `SEQLZ_LAZY_LEN` 16 | 26 280, 26 168 to 26 550 | 28 070, 28 024 to 28 130 | 1 716 158 / 1 918 802 |
| `SEQLZ_LAZY_LEN` 12 | 25 934, 25 880 to 26 041 | 27 620, 27 499 to 27 767 | 1 718 149 / 1 921 449 |

How far the step back extends a match was not counted. The own
table's part is already the entropy first and the code only where it pays ([Level
3](#level-3-a-lazy-matcher-and-a-literal-table-of-the-pages-own-zstd-3s-memory-in-less-than-half-its-time-on-the-phone-kept)),
and from how many literals on it is built was measured there. Not measured: the phone, where the A55's
write is the one that matters most.

## Level 3 with its deltas in the Mi 9T's kernel: 8.1% less memory than on 15th October, 4.1 and 11.7 µs more per page written

Status: measurement, 2026-10-23. Now: Numbers again on 1 Nov with `c8f8c3f` ([1st November](score.md#the-numbers-again-on-1st-november-seqlz-3-44-below-zstd-3-in-70-of-its-time-the-readmes-charts)).

*The phone's numbers of the README were from 15th October, before level 3 stored its literals as
deltas. Again in the Mi 9T's own kernel, with the code of 23rd October: level 3 stores 874.9 bytes per
page instead of 952.0, 8.1% less and 8.0% less than `zstd` 3, and a page written takes 26.4 instead of
22.2 µs on the A76 and 79.3 instead of 67.6 µs on the A55, `write + 0.73 * cold read`. That is about half
of `zstd` 3's time, 51% and 48%. The other codecs are within 1.1 µs of 15th October on both cores. In
userspace the deltas had cost about 3.5 µs per write on the A76 and 7.6 on the A55; in the kernel the
writes take 3.1 and 9.4 µs more and the cold reads 1.4 and 3.2.*

Code: `main` at `00073f1` with `d8937df`, which only moves the harness's `seqlz_encode()` and does not
change what zram calls. The chart is `docs/plots/levels-phone.svg`, the one of 15th October
`docs/plots/levels-phone-2026-10-15.svg`.

**Setup.** As on 15th October
([level 3](#level-3-a-lazy-matcher-and-a-literal-table-of-the-pages-own-zstd-3s-memory-in-less-than-half-its-time-on-the-phone-kept)):
`tools/zram-phone/run.sh` with `BUS=1`, 3 rounds, `CODECS="lz4 zstd seqlz-a-1 seqlz-a-2 seqlz-a-3"`,
the A55 (cpu2) at 1804.8 MHz and the A76 (cpu7) at 2208 MHz, the 19 775 pages of p3, NDK r21e's clang 9
with the module's flags, `lz4` and `zstd` 3 as the phone kernel's modules. Every run held its core's
clock; the clusters were at 35.4 to 53.2 C after the runs. Bytes per page are the zsmalloc cost of
`seqlz-bench-interleaved --no-timing` on the same pages, which gives the same numbers as on 15th
October for every codec but level 3. Means of 3 rounds in µs, the range in the run's log:

| codec | bytes per page | A76 write | A76 warm / cold read | A76 score | A55 write | A55 warm / cold read | A55 score |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1364.0 | 10.16 | 3.72 / 6.09 | 14.61 | 25.64 | 9.00 / 24.57 | 43.58 |
| `zstd` 3 | 951.4 | 36.16 | 16.04 / 20.81 | 51.35 | 114.64 | 39.17 / 69.99 | 165.73 |
| level 1 | 1071.1 | 10.44 | 3.93 / 7.11 | 15.63 | 28.17 | 11.35 / 29.24 | 49.52 |
| level 2 | 997.0 | 11.70 | 4.59 / 7.84 | 17.42 | 32.23 | 12.95 / 32.99 | 56.31 |
| level 3 | 874.9 | 19.31 | 5.77 / 9.69 | 26.38 | 51.77 | 15.69 / 37.76 | 79.33 |

The score is `write + 0.73 * cold read`. The table of 15th October has 0.34; with 0.73 its level 3 is
22.24 and 67.63 ([level 3](#level-3-a-lazy-matcher-and-a-literal-table-of-the-pages-own-zstd-3s-memory-in-less-than-half-its-time-on-the-phone-kept)). zram's `mem_used` per page in these
runs: `lz4` 1424.6, `zstd` 3 998.6, levels 1 to 3 1118.9, 1043.5 and 913.7.

From level 2 to level 3 a µs now saves 13.6 bytes per page on the A76 and 5.3 on the A55; `zstd` 3
stores more than level 3 and takes longer, so it is off the hull on both cores.

Not measured: `COUNTS=1`'s instructions; another phone; the app test.

## One rule for which literals are deltas: 0.45% fewer bytes, a simpler spec, kept

Status: kept, 2026-10-22. Now: since 1 Jan 2027 the deltas are the exclusive or with one byte, the one at the last offset or 8 before, and a block's first 16 literals have none ([XOR deltas at level 2](literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)). Before that in the Mi 9T's kernel 23 Oct, level 3 8.1% smaller than on 15 Oct for 4.1 and 11.7 µs more per page written ([in the Mi 9T's kernel](#level-3-with-its-deltas-in-the-mi-9ts-kernel-81-less-memory-than-on-15th-october-41-and-117-µs-more-per-page-written)).

*Level 3's [deltas](#level-3-stores-its-literals-as-deltas-not-xors-084-fewer-bytes-than-the-xor-kept)
had two rules for the literals that stay as they are: the deltas to the byte 4 or 8 before started at the
5th or 9th literal of a sequence, the delta at the last offset at every literal `x` or more bytes into the
page. Now all three use the second: a literal at page byte `p` is stored minus the byte `x` before it when
`p >= x`, `x` = 4, 8, or the smallest multiple of the last offset that is 4 or more. The first literals of
a sequence then refer to the field before them, which the match wrote. On the ten 20 000-page samples
level 3 stores 869.7 bytes per page instead of 873.6, 0.45% less: 5.4 bytes on the phone samples, 0.5 on
the desktop dumps. On the Mi 9T writes got 0.2 µs faster, reads 0.05 to 0.16 µs slower, inside the noise of
the levels whose code did not change. Kept on Martin's request for a simpler format: the spec says it in one
sentence, the decoder lost its special cases for the byte 4 and 8 before, the encoder finds the first delta
one way.*
Code: `delta_literals()` in `src/seqlz_compress.c`, `undelta_literals()` and `undelta_fast()` in
`src/seqlz_decompress.c`, the comment of `SEQLZ_DELTA_LAST` in `src/seqlz.h`; the format in
[format.md, "Literals as deltas"](../format.md#literals-as-deltas); commit `689dad5`, PR #229.

**Why it was not so from the start.** The lane prototype of 21st October counted references inside the run
only as about 1 byte per page worse ([lane formats](literals.md#literals-by-byte-lane-formats-1-to-4-40-to-61-fewer-bytes-than-seqlz-3-on-phone-pages-reads-27-to-77-slower-on-the-a76-not-kept),
format 2), with XORs and lane tables. With subtractions and today's coding the references before the run
gain 4 bytes. A first count on the first 300 pages of p3 had it 0.75 bytes worse; the ten samples did not.

**Ten samples**, compressed bytes per page, level 3, priced as the encoder does (`xh.c`, `tx2`), then with
`src/` (`sizes.c`, every page decoded and compared): in the run 873.62, `p >= x` for all three 869.67
(`src/`: 869.68), only the byte 4 before as `p >= x` 870.29. Pages with deltas: 15 619 to the byte 4 before,
6058 to the byte 8 before, 19 921 at the last offset, of 197 531.

**Mi 9T**, `lvbench` as for the deltas: NDK r30 clang with the kernel's flags, A76 (cpu7) at 2208 MHz, A55
(cpu2) at 1805 MHz, best of 7, both builds in turns, two rounds; level 3, µs per page:

| core | sample | bytes in the run | bytes `p >= x` | write in the run | write `p >= x` | read in the run | read `p >= x` |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| A76 | p3 | 861.2 | 850.9 | 17.28 | 17.09 | 4.18 | 4.34 |
| A76 | 4 Oct | 796.1 | 795.0 | 15.97 | 15.73 | 3.78 | 3.83 |
| A55 | p3 | | | 46.98 | 46.61 | 11.65 | 11.80 |
| A55 | 4 Oct | | | 42.89 | 42.64 | 10.43 | 10.59 |

Levels 1 and 2, the same code in both builds, moved by up to 0.08 µs on the A76 and 0.75 µs on the A55
between them. With the phone's mix, 0.08 and 0.17 µs less per page written.

**Kernel VM**, 22nd October: `tools/zram-vm/run.sh` with `MODE=swap`, `BOOTS=3`,
`KARGS=zram.zram_prefetch=8`, `VARIANTS="inrun=<src of 5e02c88>"`, CPU 2 of the Ryzen 9 7950X at 4.5
GHz, boost off, gcc 16.2.1; `inrun-3` is level 3 with the rule before, in the same boots. Bytes per page
from `mm_stat` (zsmalloc), swap-out and cold swap-in in µs, time per page written = swap-out + 0.73 ×
swap-in, means of 3 boots from `seqlz-score`:

| sample | codec | bytes | swap-out | swap-in | per page written |
| --- | --- | ---: | ---: | ---: | ---: |
| p3 | `seqlz-3` | 922.4 | 10.59 | 4.38 | 13.78 |
| p3 | `inrun-3` | 929.7 | 10.72 | 4.32 | 13.87 |
| p5 | `seqlz-3` | 890.2 | 10.48 | 4.35 | 13.65 |
| p5 | `inrun-3` | 900.1 | 10.72 | 4.37 | 13.91 |
| zram0 | `seqlz-3` | 987.7 | 11.10 | 4.22 | 14.18 |
| zram0 | `inrun-3` | 984.4 | 11.17 | 4.25 | 14.27 |
| zram0-2026-09-24 | `seqlz-3` | 1194.9 | 12.71 | 4.60 | 16.07 |
| zram0-2026-09-24 | `inrun-3` | 1197.4 | 12.79 | 4.57 | 16.12 |

The mean over the four: `lz4` 36.5% of a page, 9.25 µs per page written; `lzo-rle` 34.9%, 9.38;
`seqlz-1` 29.1%, 9.68; `seqlz-2` 26.5%, 10.52; `seqlz-3` 24.4%, 14.42; `inrun-3` 24.5%, 14.54; `zstd` 3
25.3%, 20.02. One rule saves 4.1 bytes per page of zsmalloc memory (0.4%) and 0.12 µs per page written;
on zram0 it stores 3.3 bytes more. The hull of the means is `lz4`, `seqlz-1`, `seqlz-2`, `seqlz-3` at
689, 131 and 22 bytes per µs; `seqlz-3` stores 3.8% less than `zstd` 3 in 72% of its time. The README's
chart and table are this run.

Commands: `xh.c tx2` with kind 32 in `~/seqlz-corpus/research/2026-10-21-tools/r15/`, `srccheck/sizes.c`
and `srccheck/lvbench.c`; research log `~/seqlz-corpus/research/2026-10-21-literal-structure.md`, R44 and
R45.

## Level 3 stores its literals as deltas, not XORs: 0.84% fewer bytes than the XOR, kept

Status: kept, 2026-10-21. Now: a XOR again since 1 Jan 2027, at level 2 too, as it costs a sixth of the instructions ([XOR deltas at level 2](literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)). Since 22 Oct one rule decides which literals are deltas, `p >= x` for all
three, 0.45% fewer bytes ([one rule](#one-rule-for-which-literals-are-deltas-045-fewer-bytes-a-simpler-spec-kept)); the delta byte is byte 3 since 22 Oct, literal tables for deltas
[measured 22 Oct](#literal-tables-trained-for-deltas-at-most-30-bytes-per-page-at-level-3-with-12-tables-not-kept), not kept.

*Level 3's [XOR](#level-3-xors-its-literals-with-an-earlier-byte-of-the-page-38-fewer-bytes-than-seqlz-3-of-15-october-kept)
of the same day, with a subtraction in its place: each literal minus the byte 4 before, the byte 8
before or the byte at the last offset, modulo 256, with the same three choices, the same byte after the
stream sizes (since 22 Oct byte 3, before them) and the same pricing. On the ten 20 000-page samples level 3 stores 873.6 bytes per page
instead of 881.0 with the XOR, 0.84% less: 1.15% on the seven phone samples, 0.30% on the three desktop
dumps. On the Mi 9T a level 3 read takes 0.13 to 0.24 µs more on the A76 and 0.34 to 0.46 µs more on
the A55, a write 0.12 to 0.27 µs more on the A76; with the phone's mix that is about 22 bytes per µs,
the XOR itself bought its bytes at 9 to 12. Kept on Martin's request on 21st October 2026, before the
XOR was merged, so `main` only ever has one meaning for that byte.*
Code: `sub_bytes()` and `delta_literals()` in `src/seqlz_compress.c`; `add4()`, `add8()`,
`undelta_literals()` and `undelta_fast()` in `src/seqlz_decompress.c`; `SEQLZ_LIT_DELTA_AT`,
`SEQLZ_DELTA_4`, `SEQLZ_DELTA_8`, `SEQLZ_DELTA_LAST` in `src/seqlz.h`; the format in
[format.md, "Literals as deltas"](../format.md#literals-as-deltas); branch `seqlz-literal-xor`, PR #229.

**Where it comes from.** A size count of what else level 3 could do with its literals
([more transforms](#more-transforms-for-level-3s-literals-a-parse-that-knows-them-huffmans-floor-near-matches-at-most-06-on-phone-pages-not-kept))
encoded every page with each of 131 transforms. Other distances and choices gave little; the
subtraction at the last offset gave most of what there was, and the same three choices as
subtractions got 7.4 of the 7.6 bytes per page that all 131 got with the same pricing. A field of a
record next to the same field of the record before differs by a little when it is a counter, a size or
the address of the next object, and a small difference is a small delta, while a XOR spreads it over
every bit a carry flips.

**The decoder** adds 4 or 8 bytes at a time with the top bit of each byte added apart, so that no carry
goes into the next byte: `((a & low) + (b & low)) ^ ((a ^ b) & ~low)`, 6 instructions where the XOR had 1.
The encoder subtracts the same way (`sub_bytes()`). The pricing looks up `lit_cost` of the delta, as
cheap as of the XOR.

**Ten samples, compressed bytes per page, level 3** (every page of every level decoded and compared;
levels 1 and 2 the same sizes as before):

| sample | XOR | delta | difference |
| --- | ---: | ---: | ---: |
| p1 | 745.6 | 738.0 | -1.02% |
| p2 | 870.6 | 860.7 | -1.14% |
| p3 | 873.1 | 861.2 | -1.36% |
| p4 | 869.1 | 855.4 | -1.58% |
| p5 | 836.8 | 827.9 | -1.07% |
| zram0 | 922.6 | 919.1 | -0.38% |
| zram0-2026-09-24 | 1135.9 | 1132.2 | -0.32% |
| zram0-2026-09-28 | 1124.2 | 1121.8 | -0.21% |
| phone-mi9t-2026-10-03 | 630.2 | 623.7 | -1.04% |
| phone-mi9t-2026-10-04 | 802.4 | 796.1 | -0.78% |
| mean | 881.05 | 873.61 | -0.84% |

Of all 197 531 pages 21.0% carry a delta: 13.2% to the byte at the last offset, 5.9% to the byte 4
before, 1.9% to the byte 8 before (the XOR: 20.5%). More pages get a table of their own (p3: 13.6% of the
pages with deltas and their own table, 11.3% with the XOR), fewer keep raw literals (55.6% against 56.6%).

**Mi 9T**, `seqlz_compress()` and `seqlz_decode()` of the XOR and of the deltas in their own binaries,
NDK r30 clang with the kernel's flags, A76 (cpu7) at 2208 MHz and A55 (cpu2) at 1805 MHz, governor
`performance`, the compressed page and the output prefetched before each read as zram does, best of 7
reps, the builds in turns, two rounds each; two runs, level 3, µs per page:

| run | core | sample | write XOR | write delta | read XOR | read delta |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| 1 | A76 | p3 | 17.34 | 17.55 | 4.10 | 4.29 |
| 1 | A76 | 4 Oct | 15.93 | 16.09 | 3.65 | 3.75 |
| 1 | A55 | p3 | 46.66 | 47.25 | 11.19 | 11.69 |
| 1 | A55 | 4 Oct | 42.71 | 43.40 | 10.19 | 10.50 |
| 2 | A76 | p3 | 17.22 | 17.57 | 4.03 | 4.32 |
| 2 | A76 | 4 Oct | 15.90 | 15.97 | 3.62 | 3.79 |
| 2 | A55 | p3 | 46.44 | 47.21 | 11.25 | 11.68 |
| 2 | A55 | 4 Oct | 42.54 | 43.22 | 10.10 | 10.47 |

Levels 1 and 2, the same code in both binaries, differed by up to 0.08 µs on the A76 and 0.16 µs on the
A55 between the builds. With the phone's mix (writes 96% on the A76, reads two thirds on it) and
r = 0.73: 0.52 µs more per page written for 11.9 bytes on p3, 0.29 µs for 6.3 bytes on the 4 Oct dump.

The read costs 3 to 5 times what counting literals gave (0.02 to 0.04 µs on the A76): the decoder's fast
path adds back all 16 bytes it copies for every sequence, whatever the number of literals, and with the
byte 4 before, or a last offset below 8, those are 3 to 4 dependent steps through memory, each now 3
instructions longer. Also more pages decode a table of their own.

* **The fast path in registers**, not kept: the 16 bytes loaded once and the 3 steps of `SEQLZ_DELTA_4`
  done with shifts, `SEQLZ_DELTA_8` in a register, both bytes of a last offset of 16 or more loaded
  before either store. Reads 0.01 to 0.03 µs faster on the A76 and 0.13 to 0.16 µs on the A55, within
  the 0.16 µs between the builds' identical level 2. Not worth the code.

**Kernel VM**, 21st October: `tools/zram-vm/run.sh` with `MODE=swap`, `BOOTS=3`,
`KARGS=zram.zram_prefetch=8`, `VARIANTS="xor=<src of d615e7a>"`, CPU 2 of the Ryzen 9 7950X at 4.5 GHz,
boost off, gcc 16.2.1; `xor-3` is level 3 with the XOR in the same boots. Bytes per page from `mm_stat`
(zsmalloc), swap-out and cold swap-in in µs, time per page written = swap-out + 0.73 × swap-in, means of
3 boots from `seqlz-score`:

| sample | codec | bytes | swap-out | swap-in | per page written |
| --- | --- | ---: | ---: | ---: | ---: |
| p3 | `seqlz-3` | 929.7 | 11.10 | 4.45 | 14.35 |
| p3 | `xor-3` | 947.6 | 10.87 | 4.50 | 14.15 |
| p3 | `zstd` 3 | 998.4 | 14.78 | 6.89 | 19.81 |
| p5 | `seqlz-3` | 900.1 | 11.06 | 4.40 | 14.28 |
| p5 | `xor-3` | 908.9 | 10.93 | 4.46 | 14.18 |
| p5 | `zstd` 3 | 943.9 | 14.71 | 6.85 | 19.71 |
| zram0 | `seqlz-3` | 984.4 | 11.31 | 4.35 | 14.49 |
| zram0 | `xor-3` | 991.4 | 11.26 | 4.25 | 14.36 |
| zram0 | `zstd` 3 | 1012.3 | 15.22 | 6.99 | 20.33 |
| zram0-2026-09-24 | `seqlz-3` | 1197.4 | 12.86 | 4.71 | 16.30 |
| zram0-2026-09-24 | `xor-3` | 1202.9 | 12.74 | 4.73 | 16.19 |
| zram0-2026-09-24 | `zstd` 3 | 1197.4 | 16.43 | 7.39 | 21.83 |

The mean over the four: `lz4` 36.5% of a page, 9.45 µs per page written; `lzo-rle` 34.9%, 9.63;
`seqlz-1` 29.1%, 9.93; `seqlz-2` 26.5%, 10.70; `seqlz-3` 24.5%, 14.86; `xor-3` 24.7%, 14.72; `zstd` 3
25.3%, 20.42. In zsmalloc's memory the deltas save 1.0% against the XOR, 1002.9 against 1012.7 bytes per
page, for 0.13 µs more per page written: 73 bytes per µs, more than the 0.84% of the compressed bytes, as
pages fall into size classes. The hull of the means is `lz4`, `seqlz-1`, `seqlz-2`, `seqlz-3` at 618,
143 and 20 bytes per µs, `lzo-rle` and `zstd` 3 above it; the README's chart and table are this run, the
chart since then with the hull drawn (`tools/plot-readme.py`).

Not measured: zram in the Mi 9T's kernel; 16 KiB pages for size and time (the tests pass with them).
Literal tables trained for deltas were measured the next day: at most 0.35%
([tables for deltas](#literal-tables-trained-for-deltas-at-most-30-bytes-per-page-at-level-3-with-12-tables-not-kept)).

Commands: `sub/ssrc` (the first copy of `src/` with deltas), `srccheck/sizes.c` and `srccheck/lvbench.c`
in the session's scratchpad, copied to `~/seqlz-corpus/research/2026-10-21-tools/`; the research log
is `~/seqlz-corpus/research/2026-10-21-literal-structure.md`, round 15 (R40 to R42).

## More transforms for level 3's literals, a parse that knows them, Huffman's floor, near matches: at most 0.6% on phone pages, not kept

Status: not kept, 2026-10-21. Now: the subtraction at the last offset is level 3's
[deltas](#level-3-stores-its-literals-as-deltas-not-xors-084-fewer-bytes-than-the-xor-kept).

*After level 3 got its XOR, did it XOR with the right bytes, and what else is close to it? Four
questions, all size counts on the ten 20 000-page samples, level 3 with the XOR at 881.05 compressed
bytes per page. Other distances, XOR or subtraction at any of 64 distances, or whole 16-, 32- and
64-bit words subtracted with carries: nothing beyond the subtraction with today's three bytes, which
gives 7.4 bytes (0.84%) and became level 3's deltas. Two-byte predictors as in PNG as a fourth choice
(Paeth, the gradient a + b - c, the average): 3.5 bytes more over the ten, 4.9 on the phone samples
(0.6%), a byte at a time in the decoder. A XOR or a subtraction per page: 0.7 bytes even with each
page's best known. A parse that knows the XOR: 2.1 bytes on the phone samples. Huffman's 1-bit floor:
0.5 to 1.2 bytes. Literals equal to the byte at the last offset as near matches: at most 3.2 to 7.4
bytes before a format for them pays its own bits. Not kept: each below 1% of level 3's bytes, the kill
line set before measuring.*
Code: not committed; the harness `xh.c` with a copy of `src/` whose transform is any XOR, subtraction
or predictor, forced per page, in `~/seqlz-corpus/research/2026-10-21-tools/r15/`.

**Setup.** `seqlz_find()` at level 3 gives each page's sequences; the harness writes the transformed
literals for every candidate and lets `seqlz_encode()` code them, so every candidate is a real page,
decoded again by a generic decoder and compared. "Priced" picks per page as level 3 does (the fixed
tables' `lit_cost` sums of every 5th literal, 8 bits for the choice's byte); "best" is the smallest of
the encoded pages, which no encoder gets cheaply. The control, today's XOR choices priced, gives exactly
level 3's bytes on all 197 531 pages. Phone = the seven phone samples, desktop = the three desktop dumps,
both as the difference to the XOR.

| choices per page | priced | best | phone | desktop |
| --- | ---: | ---: | ---: | ---: |
| XOR with the byte 4 or 8 before or at the last offset (the XOR) | 881.05 | 879.75 | | |
| the same three, subtracted | 873.62 | 872.50 | -9.26 | -3.17 |
| XOR 4 and 8, subtraction at the last offset | 875.95 | 873.82 | -6.07 | -2.84 |
| the XOR's three and the three subtractions | 875.15 | 871.76 | -7.12 | -3.04 |
| the XOR's three and XOR 2, 12 and 16 | 880.04 | 878.66 | -1.18 | -0.60 |
| XOR at every distance from 1 to 64 and at the last offset | 879.41 | 877.72 | -1.97 | -0.87 |
| XOR and subtraction at 1 to 64 and at the last offset (131) | 873.48 | 869.57 | -9.09 | -4.03 |
| subtractions, the last offset's as 16-bit words with carries | 874.36 | 873.08 | -8.06 | -3.47 |
| subtractions, the last offset's as 32-bit words | 876.28 | 874.80 | -5.59 | -2.84 |
| subtractions, the last offset's as 64-bit words | 875.18 | 873.95 | -7.16 | -2.85 |
| the three subtractions and Paeth | 870.11 | 869.01 | -14.13 | -3.50 |
| the three subtractions and the gradient | 870.78 | 869.47 | -13.16 | -3.52 |
| the three subtractions and the average | 872.38 | 871.30 | -11.01 | -3.19 |
| the three subtractions, Paeth, gradient, average | 869.60 | 868.08 | -14.79 | -3.66 |

Words are aligned to the page, bytes at a sequence's edges subtracted alone. The predictors take a =
the byte 4 before (inside the sequence), b = the byte at the last offset and c = the byte 4 before b,
and store the literal minus the prediction. More choices make the priced pick worse: the sums of every
5th literal pick a wrong choice more often, and each choice costs its byte.

**A parse that knows the XOR.** The lazy matcher prices literals as they are. Each page's best of five
parses, with the matches of up to 0, 4, 5, 6 or 8 bytes turned into literals, takes 6.7 bytes per page
less with the XOR, and 5.0 less without it on the same pages: the XOR's own share is 2.1 bytes on the
phone samples and 0.9 on desktop dumps. The rest is a gap of the lazy parse itself, for five encodes per
page.

**Huffman's 1-bit floor.** Of the pages with XORed coded literals 8% to 23% have a byte value with
p > 0.5 (0.6% to 3.6% of all pages), where a Huffman code spends at least 1 bit: 0.5 to 1.2 bytes per
page. Run symbols for the most frequent byte save 1.1 to 3.6 bytes per page in a count with Huffman codes
of at most 10 bits and 4 bits per run symbol, and they would break the rule that literal k goes to stream
k mod 8.

**Near matches at the last offset.** Literals equal to the byte at the last offset, 78 to 152 per page,
cost 28 to 54 bytes per page as coded now; an adaptive flag per literal that says which are equal costs
29 to 56. Per page at most 3.2 to 7.4 bytes are left for a format that marks them. Most are single bytes
(19 to 68 per page), runs of 2 and 3 are 7 to 19 each, of 4 and more 0.2.

Not measured: times, except for the subtraction; 16 KiB pages; the predictors' decode cost (a byte at a
time, three compares for Paeth).

Commands: `xh.c tx|tx2|parse|ana <pages>`, `run.sh`, `agg.py`; research log
`~/seqlz-corpus/research/2026-10-21-literal-structure.md`, round 15 (R35 to R40).

## Level 3 XORs its literals with an earlier byte of the page: 3.8% fewer bytes than `seqlz-3` of 15 October, kept

Status: kept, 2026-10-21. Now: the XOR is back since 1 Jan 2027, with one distance instead of three choices ([XOR deltas at level 2](literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)). The same day, before it was merged, the XOR became a subtraction,
0.84% fewer bytes ([deltas](#level-3-stores-its-literals-as-deltas-not-xors-084-fewer-bytes-than-the-xor-kept)); the names below are the XOR's. The pricing's every 5th literal is every 11th since 31 October ([every 11th](#the-deltas-priced-on-every-11th-literal-instead-of-every-5th-008-more-bytes-level-3-writes-25-and-31-faster-on-the-mi-9t-kept)). Level 2 with the deltas measured again on 31 October, [levels between 2 and 3](#levels-between-2-and-3-with-the-deltas-greedy-with-an-own-table-on-the-hull-in-the-vm-and-on-the-mi-9t-greedy-with-fixed-tables-2-to-8-bytes-above-it-not-built).

*Level 3 now XORs each literal with an earlier byte of the page before the literal tables code it, one
of three choices per page: the byte 4 before, the byte 8 before (both only inside the sequence's
literals), or the byte as far back as the last match's offset. On the ten 20 000-page samples level 3
stores 881.0 bytes per page instead of 915.6, 3.8% less: 4.1% to 6.9% on the seven phone samples,
0.7% to 1.2% on the three desktop dumps. On the Mi 9T, userspace with the kernel's flags, a level 3 write
takes 3.5 to 3.8 µs more on the A76 (+28%) and 7.3 to 7.5 µs more on the A55 (+20%), a read 0.34 to 0.40
µs more on the A76 (+11%) and 0.9 to 1.1 µs on the A55. Levels 1 and 2 write the same bytes in the same
time as before. Kept on Martin's request on 21st October 2026: he said yes to the format change for
level 3, then asked for the simpler of the measured forms; the XOR adds 84 lines of code to the
decoder and 205 to the encoder, where format 3 of the [lane formats](literals.md#literals-by-byte-lane-formats-1-to-4-40-to-61-fewer-bytes-than-seqlz-3-on-phone-pages-reads-27-to-77-slower-on-the-a76-not-kept)
added about 260 to the decoder.*
Code: `xor_literals()`, `xor_spill()`, `xor_bits()`, `compress_own()`, `code_own()`, `encode_seq()` with
its records (`LIT_REC`), the `xor` argument of `code_literals()` in `src/seqlz_compress.c`; the XOR byte
in `decode_literals()`, `unxor_literals()`, `unxor_fast()`, `xor4()`, `xor8()` and `decode_page()` in
`src/seqlz_decompress.c`; `SEQLZ_LIT_XOR_AT`, `SEQLZ_XOR_4`, `SEQLZ_XOR_8`, `SEQLZ_XOR_LAST` in
`src/seqlz.h`, `seqlz_xor_last()` in `src/seqlz_internal.h`; the format in
[format.md, "XORed literals"](../format.md#literals-as-deltas); branch `seqlz-literal-xor`.

**Where it comes from.** The literal research of 21st October (the lane entry linked above) found most
predictable literals in the high bytes of 4-byte fields and next to matches. Its lane formats coded
the literals by page offset mod 4 with a fixed table per lane and a XOR per lane. A ladder of
simplifications on ten samples showed that the lanes gave nothing once the XOR was there: format 3
without its XORs stored 915.1 bytes per page, `seqlz-3` 915.2, format 3 with them 896.5 (all three as
stored after recompression from `seqlz-1`). The XOR alone in front of today's coding, one choice for
the whole page, stored 879.9 in an offline count. Then encoder and decoder were written for that.

**The format.** Bit 7 of byte 2, zero before, says the literals are XORed, and one byte after the stream
sizes says with what: 1 the byte 4 before, from the 5th literal of a sequence on; 2 the byte 8 before,
from the 9th; 3 the byte at the offset of the sequence before, an offset of 1 or 2 counting as 4 and 3
as 6, so that a decoder can XOR 4 bytes at a time; other values are invalid. The decoder undoes the XOR
as it copies a sequence's literals into the page, in page order, so every byte it refers to is already
the page's own.

**The encoder.** At level 3 the encoder writes 6 bytes in front of each sequence's literals in `dst`:
where they start in the page, how many there are, the offset before them. That costs no work memory: the
matcher's state is its hash table until the page is matched. A page that does not fit with the records
is matched again without them: in zram's two pages that takes hundreds of 1-byte literal runs between
4-byte matches, and none of the 197 531 pages of the ten samples needed it. Then `xor_literals()` prices the
four choices (none and the three XORs) with the sums of `lit_cost`, every 5th literal, the best fixed
table each, 8 bits more for a XOR's byte, and moves the literals down over the records while it writes
the XORed copy into the matcher's state. `code_literals()` codes that copy; if the XORed literals would
stay raw, the plain ones are coded instead.

**Ten samples, compressed bytes per page, level 3** (`main` = `src/` of `38d74f1`; every page of every
level decoded and compared):

| sample | `main` | XOR | difference |
| --- | ---: | ---: | ---: |
| p1 | 789.5 | 745.6 | -5.56% |
| p2 | 914.4 | 870.6 | -4.79% |
| p3 | 926.6 | 873.1 | -5.77% |
| p4 | 933.7 | 869.1 | -6.92% |
| p5 | 882.2 | 836.8 | -5.15% |
| zram0 | 931.9 | 922.6 | -1.00% |
| zram0-2026-09-24 | 1150.1 | 1135.9 | -1.23% |
| zram0-2026-09-28 | 1131.5 | 1124.1 | -0.65% |
| phone-mi9t-2026-10-03 | 659.3 | 630.2 | -4.41% |
| phone-mi9t-2026-10-04 | 836.5 | 802.4 | -4.08% |
| mean | 915.6 | 881.0 | -3.77% |

Levels 1 and 2 write the same bytes as `main` (byte comparison on p3, zram0-2026-09-24 and the 4 Oct
dump; same sizes on all ten). Of all 197 531 pages, 20.5% carry a XOR: 12.4% the last offset's, 5.8% the
byte 4 before, 2.2% the byte 8 before.

**Mi 9T**, `seqlz_compress()` and `seqlz_decode()` of `main` and of the branch in two binaries, NDK r30
clang with the kernel's flags, A76 (cpu7) at 2208 MHz and A55 (cpu2) at 1805 MHz, governor
`performance`, the compressed page and the output prefetched before each read as zram does, best of 5
reps, `main` and the branch in turns, two rounds each; ns per page:

| core | sample | level | write `main` | write XOR | read `main` | read XOR |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| A76 | p3 | 1 | 8140 | 8112 | 2765 | 2781 |
| A76 | p3 | 2 | 9388 | 9142 | 3269 | 3340 |
| A76 | p3 | 3 | 13564 | 17322 | 3695 | 4094 |
| A76 | 4 Oct | 1 | 7772 | 7752 | 2658 | 2688 |
| A76 | 4 Oct | 2 | 8754 | 8720 | 3029 | 3048 |
| A76 | 4 Oct | 3 | 12443 | 15896 | 3309 | 3653 |
| A55 | p3 | 1 | 23901 | 23412 | 7570 | 7789 |
| A55 | p3 | 2 | 27608 | 26933 | 9404 | 8860 |
| A55 | p3 | 3 | 38981 | 46473 | 10116 | 11196 |
| A55 | 4 Oct | 1 | 22524 | 22071 | 7614 | 7531 |
| A55 | 4 Oct | 2 | 25310 | 24773 | 8622 | 8630 |
| A55 | 4 Oct | 3 | 35219 | 42495 | 9181 | 10064 |

With the phone's mix (writes 96% on the A76, reads two thirds on it) and r = 0.73, a level 3 page costs
4.4 µs more on p3 for 53.5 bytes less, 4.0 µs on the 4 Oct dump for 34.2 bytes: 12.3 and 8.6 bytes per
µs, about as steep as the step from level 2 to level 3 itself in the same run, 9.1 and 8.9. As zram's second codec, recompressing pages written by `seqlz-1` the way
zram calls it (decode, then compress the page), a prototype of the same design took 20.2 and 18.6 µs per
page on the A76 against `zstd` 3's 25.9 and 24.6, stored 873.6 and 802.7 bytes against 911.4 and
820.9, and read in 4.22 and 3.78 µs against 7.66 and 7.19 (p3 and 4 Oct).

**What was measured on the way:**

* **Two copies of the hot loops.** With a check of the records in the matcher's emit function and of the
  XOR for every sequence in the decoder's loop, levels 1 and 2 wrote 0.35 to 0.73 µs slower on the A76
  (+4% to +9%) and read up to 0.17 µs slower. Now the lazy matcher, which only level 3 uses, has the
  records (`encode_emit_rec()`), `compress_own()` is a function of its own, and the decoder's loop
  has a second copy for XORed pages (`decode_page()` with `xored` a constant).
* **How to pick the XOR.** The order-0 entropy of each choice, from four histograms, was as good (879.9
  bytes per page in the offline count) and cost 10 µs per page on the A76, most of it in a branch per
  histogram bin and in the counting. The number of zeros each XOR makes was cheap and picked XORs that
  made the desktop pages larger (24 Sep: 1239 bytes per page at level 2 against 1211 without). The
  fixed tables' sums are loads and adds only, and exact at level 2.
* **Every 5th literal, not every 4th.** In fields of 4 or 8 bytes every 4th literal of a sequence is
  the same byte of each field: every 4th made pages 1.0 byte larger than every 5th (882.0 against 881.0)
  and missed the XOR on test pages built from 4-byte fields. Every 3rd: 880.9. Every literal: 2 bytes
  per page less than every 4th on p3, for 2.7 µs more per write on the A76 (prototype, level 2).
* **Word-wise pricing**, 8 bytes per step with masks at the sequences' edges: slower than byte by byte,
  most sequences are short.
* **Word copies past each sequence's end** in `xor_literals()`: 0.8 µs per write less on the A76 than
  `memcpy()` per sequence and a loop over the last bytes.
* **Level 2 with the XOR**, priced the same way: 916.8 bytes per page (ten samples, as stored after
  recompression from `seqlz-1`) against 958.8, 4.4% less, for 3.4 µs more per write on the A76 in the
  prototype. Not built: level 2 is zram's default, and its write time is what that change would cost.

**Kernel VM**, 21st October: `tools/zram-vm/run.sh` with `MODE=swap`, `BOOTS=3`,
`KARGS=zram.zram_prefetch=8`, `VARIANTS="main=<src of 38d74f1>"`, CPU 2 of the Ryzen 9 7950X at 4.5 GHz,
boost off, gcc 16.2.1; `main-3` is level 3 of `main` in the same boots. Bytes per page from `mm_stat`
(zsmalloc), swap-out and cold swap-in in µs, time per page written = swap-out + 0.73 × swap-in, means of
3 boots from `seqlz-score`:

| sample | codec | bytes | swap-out | swap-in | per page written |
| --- | --- | ---: | ---: | ---: | ---: |
| p3 | `seqlz-3` | 947.6 | 10.54 | 4.33 | 13.70 |
| p3 | `main-3` | 993.4 | 9.02 | 4.18 | 12.07 |
| p3 | `zstd` 3 | 998.4 | 14.45 | 6.94 | 19.51 |
| p5 | `seqlz-3` | 909 | 10.41 | 4.26 | 13.53 |
| p5 | `main-3` | 957 | 8.95 | 4.17 | 12.00 |
| p5 | `zstd` 3 | 944 | 14.34 | 6.74 | 19.26 |
| zram0 | `seqlz-3` | 991 | 11.40 | 4.31 | 14.55 |
| zram0 | `main-3` | 996 | 9.91 | 4.35 | 13.09 |
| zram0 | `zstd` 3 | 1012 | 15.44 | 7.16 | 20.67 |
| zram0-2026-09-24 | `seqlz-3` | 1203 | 12.96 | 4.71 | 16.40 |
| zram0-2026-09-24 | `main-3` | 1212 | 11.26 | 4.71 | 14.70 |
| zram0-2026-09-24 | `zstd` 3 | 1197 | 16.46 | 7.54 | 21.96 |

The mean over the four: `lz4` 36.5% of a page, 9.48 µs per page written; `lzo-rle` 34.9%, 9.62;
`seqlz-1` 29.1%, 9.84; `seqlz-2` 26.5%, 10.69; `seqlz-3` 24.7%, 14.54; `main-3` 25.4%, 12.96; `zstd` 3
25.3%, 20.35. In zsmalloc's memory the XOR saves 2.6%, less than the 3.8% of the compressed bytes, as
pages fall into size classes. The hull of the means is `lz4`, `seqlz-1`, `seqlz-2`, `seqlz-3` at 837,
128 and 19 bytes per µs; `main-3` sits 2.7 bytes per page under the line from `seqlz-2` to `seqlz-3`,
at 17 bytes per µs to the XOR; `zstd` 3 is off the hull, larger and slower than `seqlz-3`. The times of
all codecs are about 8% above those of 16th October (`lz4` 9.48 against 8.77): within one run they
compare, across runs a boot can be off by 18%. The README's chart and table are this run.

Not measured: zram in the Mi 9T's kernel; 16 KiB pages for size and time (the tests pass with them); the
A55's reads of pages that a decode before did not warm.

Commands: sizes `srccheck/sizes.c` and the phone benchmark `srccheck/lvbench.c` in the session's
scratchpad, both copied to `~/seqlz-corpus/research/2026-10-21-tools/`; the research log is
`~/seqlz-corpus/research/2026-10-21-literal-structure.md`, rounds 10 to 12.

## Literal tables trained for deltas: at most 3.0 bytes per page at level 3 with 12 tables, not kept

Status: not kept, 2026-10-22. Now: since 1 Jan 2027 the 8 fixed tables are trained with the deltas of the pages that take them ([XOR deltas at level 2](literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).

*The [tables for XORed literals](#literal-tables-trained-for-xored-literals-at-most-28-bytes-per-page-at-level-3-with-12-tables-not-kept) again, now that level 3 stores
[deltas](#level-3-stores-its-literals-as-deltas-not-xors-084-fewer-bytes-than-the-xor-kept): 98% of the pages whose deltas a fixed table codes take table 1 (p3:
3470 of 3544). The same nine table sets, trained on the deltas instead of the XORed literals, save as
little: today's 8 tables and 1, 2 or 4 more trained on deltas take 1.0, 2.2 and 3.0 bytes per page less at
level 3 on the ten samples (0.1% to 0.35%), 0.2 bytes more than for the XOR; 8 tables trained on plain
literals and deltas together take 2.4 less at level 3 and 4.2 more at level 2, zram's default. Not
kept, for the same reasons: 3 KiB per table, a format change for the new table codes, and from 9 tables on a
second word of `lit_cost` that level 2 pays for on every literal, for at most 0.35%.*
Code: not committed; `xtrain.cpp`, `eval.sh` and a copy of `src/` of `e6fb0c9` with any number of tables
in `~/seqlz-corpus/research/2026-10-21-tools/xt2/`.

Setup as for the XOR: `train-mix-1012`, 1 091 983 pages, 966 108 plain histograms from level 2's parse
and 481 412 of deltas from the pages level 3 gives deltas, k-means as in `lit_sets()` with 8 starts.
The control, today's tables in the patched copy, gives today's 958.78 and 873.61 exactly; `p8`, today's
training again, is within 0.3 bytes. `seqlz_compress()` with the trained tables, compressed bytes per
page, mean of the ten 20 000-page samples; p1, p2 and p4 are in the training set, the mean of the other
seven in brackets:

| tables | level 2 | level 3 |
| --- | ---: | ---: |
| today's 8 | 958.78 (974.96) | 873.61 (897.43) |
| 8 trained on plain literals (`p8`, the control) | 959.08 (976.07) | 873.60 (897.40) |
| 8 trained on plain literals and deltas (`u8`) | 962.99 (980.37) | 871.24 (895.66) |
| 7 plain + 1 for deltas (`p7x1`) | 959.82 (977.21) | 872.83 (896.83) |
| 6 plain + 2 for deltas (`p6x2`) | 960.34 (977.37) | 871.71 (895.89) |
| today's 8 + 1 for deltas (`c8x1`, 9 tables) | 958.25 (974.56) | 872.59 (896.50) |
| today's 8 + 2 for deltas (`c8x2`, 10 tables) | 958.05 (974.40) | 871.46 (895.59) |
| today's 8 + 4 for deltas (`c8x4`, 12 tables) | 957.80 (974.16) | 870.60 (894.83) |
| 9 trained on both (`u9`) | 962.53 (979.94) | 870.97 (895.43) |
| 10 trained on both (`u10`) | 961.71 (979.39) | 871.36 (895.79) |

Not measured: times; tables trained for deltas at level 2, which does not store deltas.

## Literal tables trained for XORed literals: at most 2.8 bytes per page at level 3 with 12 tables, not kept

Status: not kept, 2026-10-21. Now: measured with the XOR; again for level 3's deltas on 22 Oct, at
most 3.0 bytes ([tables for deltas](#literal-tables-trained-for-deltas-at-most-30-bytes-per-page-at-level-3-with-12-tables-not-kept)).

*After level 3 got its XOR ([the XOR](#level-3-xors-its-literals-with-an-earlier-byte-of-the-page-38-fewer-bytes-than-seqlz-3-of-15-october-kept)),
99% of the XORed pages that a fixed table codes take table 1: none of the 8 was trained on XORed
literals. Literal tables trained for them save little: with today's 8 tables and 1, 2 or 4 more trained
on XORed literals, level 3 stores 0.9, 1.6 and 2.8 bytes per page less on the ten samples (0.1% to
0.3%); trained together with the plain literals into 8, 9 or 10 tables it gains at most 1.5 bytes and
level 2 loses up to 3.5. 7 plain tables and 1 for XORed literals: level 3 0.4 bytes less, level 2 1.4
more. Not kept: more tables cost 3 KiB each, a format change, and a second word of `lit_cost` that
level 2 would pay for on every literal, for less than 0.3%.* Code: not committed; `xtrain.cpp`, `eval.sh` and the copy of `src/` with any
number of tables in `~/seqlz-corpus/research/2026-10-21-tools/xt/`.

Training: `train-mix-1012`, 1 091 983 pages, 966 108 with more than 64 literals in level 2's parse
(the plain histograms, as `seqlz-train` counts them) and 478 293 whose level 3 picked a XOR
(their XORed literals, with today's tables). k-means as in `lit_sets()`, 8 starts instead of 32; the
control `p8`, today's training with 8 starts, is within 0.3 bytes of today's tables. Evaluation:
`seqlz_compress()` with the trained tables (fixed tables 0 to n-1, the own table on code 15), compressed
bytes per page, the mean of the ten 20 000-page samples; p1, p2 and p4 are in the training set, the mean
of the other seven in brackets:

| tables | level 2 | level 3 |
| --- | ---: | ---: |
| today's 8 | 958.8 (975.0) | 881.0 (903.6) |
| 8, today's training with 8 starts | 959.1 (976.1) | 881.2 (903.7) |
| 8, plain and XORed together | 962.3 (979.1) | 881.7 (904.7) |
| 7 plain + 1 XORed | 960.2 (977.4) | 880.6 (903.3) |
| 6 plain + 2 XORed | 960.7 (977.5) | 879.8 (902.6) |
| today's 8 + 1 XORed | 958.4 (974.6) | 880.2 (902.8) |
| today's 8 + 2 XORed | 958.2 (974.4) | 879.5 (902.2) |
| today's 8 + 4 XORed | 957.6 (973.9) | 878.3 (901.3) |
| 9, plain and XORed together | 959.1 (975.3) | 879.5 (902.3) |
| 10, plain and XORed together | 960.9 (977.8) | 880.6 (903.5) |

Level 2 also takes the XORed literals' tables where they code its plain literals in fewer bits, hence
its 1.2 bytes less with 12 tables. Not measured: the time of more tables; 16 KiB pages.

## Level 3 without its second try of the plain literals: 0.71 bytes per page more, writes 1.8% and 2.0% faster on the Mi 9T, kept

Status: kept, 2026-10-24. Now: removed with level 3 on 1 Jan 2027 ([one level](format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)). Before: current.

*Where the delta `seqlz_delta_literals()` picks from every 5th literal does not code, `seqlz_code_own()`
priced the plain literals once more, with the fixed tables and a table of the page's own. How often did
that pay? On the ten samples the second try ran on 13% to 34% of the pages and coded 0.8% to 3.4% of
them, 39 to 179 of each 20 000. Without it level 3 stores 0.71 bytes per page more, +0.079% of zsmalloc
memory, and writes 0.93 µs faster on the A55 and 0.39 µs on the A76: about 2 bytes per µs on the A76 and
0.8 on the A55, where the deltas themselves gave about 22. Kept without it.* Code: `seqlz_code_own()` in
`src/seqlz_compress_literals.c`; branch `kernel-cleanup-2`.

**How often it coded.** A copy of `src/` with counters in `seqlz_code_own()`, level 3, each 20 000-page
sample once, gcc 16.2.1, x86-64. "tried" are the pages whose deltas stayed raw, "coded" those of them the
second try coded, "saved" its compressed bytes:

| sample | deltas coded | tried | coded | saved bytes |
| --- | --- | --- | --- | --- |
| p1 | 5071 | 5864 | 45 | 8841 |
| p2 | 5354 | 5307 | 179 | 32 870 |
| p3 | 6236 | 4986 | 88 | 14 178 |
| p4 | 6214 | 5142 | 47 | 9080 |
| p5 | 5497 | 5665 | 97 | 16 909 |
| zram0 | 1342 | 5478 | 63 | 10 889 |
| zram0-2026-09-24 | 1606 | 4869 | 59 | 14 350 |
| zram0-2026-09-28 | 654 | 2575 | 39 | 9216 |
| phone-mi9t-2026-10-03 | 4649 | 6816 | 46 | 8907 |
| phone-mi9t-2026-10-04 | 4975 | 5475 | 66 | 11 648 |

**Memory.** `seqlz-bench-interleaved --no-timing`, column `cost` of the sizes, mean per page, with / without
the second try: p1 754.28 / 754.73, p2 880.25 / 881.94, p3 874.93 / 875.72, p4 868.53 / 869.01, p5
847.36 / 848.18, phone-mi9t-2026-10-03 642.91 / 643.40, phone-mi9t-2026-10-04 817.51 / 818.10, zram0
943.20 / 943.77, zram0-2026-09-24 1158.08 / 1158.83, zram0-2026-09-28 1147.54 / 1148.01; mean of the ten
893.46 / 894.17 (+0.71, +0.079%).

**Instructions**, 2000 pages of `zram0-2026-09-24-sample2000`, `--decode-loop 6` minus `1`, divided by 5:
`seqlz-3` compress 250 174 766 with, 246 182 743 without (-1.6%).

**Mi 9T**, zram in its own kernel, `BUS=1 tools/zram-phone/run.sh`, 19 775 pages of p3, 3 rounds, NDK r21e's
clang 9, only `lz4` and level 3. `a` and `a2` are the branch with the second try built twice, `b` without
it. µs per page, mean of the rounds (range):

| codec | A55 write | A55 warm read | A55 cold read | A76 write | A76 warm read | A76 cold read |
| --- | --- | --- | --- | --- | --- | --- |
| `seqlz-a-3` | 51.33 (51.32 to 51.35) | 15.72 | 37.40 | 19.41 (19.35 to 19.48) | 5.65 | 10.11 |
| `seqlz-a2-3` | 51.25 (51.24 to 51.27) | 15.70 | 37.67 | 19.33 (19.30 to 19.35) | 5.68 | 9.93 |
| `seqlz-b-3` | 50.36 (50.35 to 50.37) | 15.64 | 37.51 | 18.98 (18.93 to 19.05) | 5.79 | 9.85 |

The writes are outside the spread of `a` against `a2`, 0.08 µs. The A76's warm reads are 0.11 to 0.14 µs
slower without the second try, where its decoder changes only for the 0.4% of pages whose literals now
stay raw, which read faster: where the code lands. The cold reads are within their noise.

**The test page.** No random page of the test file gives the case. A near tie does: a page of records for
`SEQLZ_DELTA_LAST`, from a split on literals as table 1 codes them, 2 of 640 such pages with the 4 KiB
tables of 13th October, none for 16 KiB. With the second try back, the test fails.

Not measured: the kernel VM.

## The deltas priced on every 11th literal instead of every 5th: 0.08% more bytes, level 3 writes 2.5% and 3.1% faster on the Mi 9T, kept

Status: kept, 2026-10-31. Now: priced on the same literals as the table's choice since 1 Jan 2027 ([XOR deltas at level 2](literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)). Every 29th since 20 Dec ([own table from 1280 literals](#level-3s-own-table-from-1280-literals-its-deltas-priced-on-every-29th-59-less-time-per-page-in-the-vm-for-11-more-memory-kept)).

*`seqlz_delta_literals()` picks the delta of level 3's literals from the sums of every `DELTA_STEP`-th
literal, 5 since the XOR of 21 October, where only steps 1, 3, 4 and 5 were compared. Larger steps were
never tried, and the pricing is at least 40% of `seqlz_delta_literals()`. On the ten samples every 11th
literal stores 0.69 bytes per page more (+0.08%) and takes 3.5% fewer instructions per level-3 write; on
the Mi 9T level 3 writes 1.26 µs faster on the A55 (2.5%) and 0.59 µs on the A76 (3.1%), reads the same.
That is about 1.2 bytes per µs on the A76, where the second try's removal of 24 October was kept at
about 2. Kept with 11, a prime: a sequence whose literals are a multiple of the step gets its delta
priced on the same literal every time, and 11 has that at 11, 22, 33 literals, 5 at 5, 10, 15, 20.
Every 13th saves 0.3 µs more on the A55 and nothing on the A76, for 0.23 bytes more.* Code:
`DELTA_STEP`, `DELTA_HDR_BITS` and `pick_delta()` in `src/seqlz_compress_literals.c`, the pick in
`docs/format.md`; branch `delta-step`.

**Bytes and instructions**, level 3, the ten samples of 20 000 pages: zsmalloc memory per page from
`seqlz-bench-seqlz-3 --no-timing`, column `cost`, which also decodes every page; instructions per
level-3 compression from `seqlz-worst --level 3 count`, gcc 16.2.1, x86-64, user space. Means of the
ten samples. From step 9 on `8U / DELTA_STEP`, the price of the delta's byte in the header, is 0;
`DELTA_HDR_BITS` keeps it at 1, which gives step 5 the same bytes and instructions as `main`:

| `DELTA_STEP` | bytes per page | against `main` | instructions per page | against `main` |
| --- | ---: | ---: | ---: | ---: |
| 1 * | 893.69 | -0.48 | 121 440 | +21.5% |
| 3 * | 893.95 | -0.22 | 104 576 | +4.6% |
| 5, `main` | 894.17 | | 99 940 | |
| 7 | 894.36 | +0.19 | 98 076 | -1.9% |
| 9 | 894.75 | +0.58 | 97 105 | -2.8% |
| 11 | 894.86 | +0.69 | 96 444 | -3.5% |
| 13 | 895.08 | +0.92 | 95 969 | -4.0% |

\* with the header byte priced exactly, the sums times the step plus 8 bits: at step 5 the same bytes
as `main` and 488 instructions more, so the rows 1 and 3 have about 500 instructions too many. Step 11
on the phone samples +0.87 bytes per page, on the desktop ones +0.26; p2 +0.72.

**The Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, 4 rounds, 20 000 pages of the second
phone dump (19 844 not same-filled), NDK r21e's clang 9, functions aligned to 64 bytes, the A55 at 1.80
GHz and the A76 at 2.21 GHz, level 3 only. Each codec alone in its process, in turns. `a` and `a2` are
`main` (`5aa4194`) twice. Means in µs, the range over the rounds in brackets:

| | write | warm read | cold read |
| --- | --- | --- | --- |
| A55, `a` | 49.85 (49.80 to 49.91) | 15.19 | 37.12 |
| A55, `a2` | 49.71 (49.59 to 49.83) | 15.41 | 37.38 |
| A55, step 11 | 48.52 (48.34 to 48.67) | 15.34 | 37.19 |
| A55, step 13 | 48.22 (48.03 to 48.33) | 15.39 | 37.92 |
| A76, `a` | 19.06 (18.98 to 19.15) | 5.64 | 9.44 |
| A76, `a2` | 18.98 (18.95 to 19.05) | 5.64 | 9.25 |
| A76, step 11 | 18.43 (18.23 to 18.53) | 5.55 | 9.49 |
| A76, step 13 | 18.39 (18.35 to 18.43) | 5.59 | 9.40 |

`a` and `a2` differ by 0.14 µs in the A55's writes and 0.08 in the A76's. The reads are within their
noise, the decoder did not change.

**A test found the weak spot.** `seqlz_ref_test.cpp`'s pages for `SEQLZ_DELTA_LAST` after an offset of
3 had 11 literals per sequence, 8 bytes that take the delta and 3 random ones of the next pattern. With
every 11th literal the pricing saw the same literal of every sequence, in 10 of 13 pages a random one,
and those pages stayed without the delta: 2663 bytes instead of 1669. Steps 7 and 13 pass. The test
now has 9 bytes, 12 literals per sequence, and checks the decoders again, not the sampling; with step
12 it fails. Pages like that are in the ten samples' numbers above, whatever their share.

Not measured: the kernel VM; a step that changes from sequence to sequence, which no fixed literal count
would hit, for more code in the pricing loop.

```sh
# a copy of src/ per step, -DDELTA_STEP=<n>U with #ifndef around the define
seqlz-bench-seqlz-3 --corpus ~/seqlz-corpus/phone-dump/p3-sample20000 --no-timing
seqlz-worst --level 3 count ~/seqlz-corpus/phone-dump/p3-sample20000.pages
BUS=1 COOL=45 ROUNDS=4 CODECS="seqlz-a-3 seqlz-a2-3 seqlz-s11-3 seqlz-s13-3" tools/zram-phone/run.sh \
    ~/seqlz-corpus/phone-dump/p2-sample20000.pages out/run out/a/seqlz_a.ko out/a2/seqlz_a2.ko \
    out/s11/seqlz_s11.ko out/s13/seqlz_s13.ko
```

## Six more encoder changes for level 3: a gate before the pricing, more inserts, a second lazy step, SEQLZ_LAZY_LEN, the own table's estimate, 8192 hash slots, none kept

Status: not kept, 2026-10-31. Now: no lazy step for a match at the repeated offset since 20 Dec, -0.54 bytes per page ([four level 3 changes](#four-level-3-changes-from-arm64-instruction-counts-054-bytes-per-page-less-09-less-time-per-page-on-the-mi-9ts-a76-and-20-on-its-a55-kept)).

*A round through the encoder's constants after `DELTA_STEP` 11, offline on the ten samples, the second
lazy step also on the Mi 9T. None pays. A gate that skips the pricing where no table can code the
literals saves nothing: those pages are cheap already. More positions inserted into the hash table after
a match make level 3 larger, up to 4.89 bytes per page: with one slot per hash, each insert pushes out
an older position that would have matched. A second lazy step saves 0.40 bytes and 0.25% of the
instructions, but on the phone writes 0.15 µs slower on the A76 and 0.36 µs on the A55, where the matcher
got other registers. `SEQLZ_LAZY_LEN` and the own table's estimate trade about 0.8 to 1.7 bytes per 1%
of level 3's instructions, worse than `DELTA_STEP`'s 0.2. 8192 hash slots save 1.22 bytes per page at
level 2 for 8 KiB more work memory per CPU, which with 8 CPUs and 64 MiB in zram costs 4 bytes per
page.* Code: the variants are patches of `src/` of `7cf4faa`, not committed: `seqlz_match_block()`,
`seqlz_lazy()`, `SEQLZ_LAZY_LEN` in `src/seqlz_match.h`; `code_literals()`, `seqlz_delta_literals()`,
`own_code()` in `src/seqlz_compress_literals.c`; `SEQLZ_HASH_BITS` in `src/seqlz_internal.h`.

**Offline**, the ten samples of 20 000 pages: zsmalloc memory per page from `seqlz-bench-seqlz-N
--no-timing`, which also decodes every page; instructions per page from `seqlz-worst --level N count`,
gcc 16.2.1, x86-64, user space; means of the ten samples, against `7cf4faa` (level 2 984.48 bytes, 61 752
compress instructions; level 3 894.86 bytes, 96 444 compress, 26 570 decode instructions):

| change | level 2 bytes | level 3 bytes | level 3 compress | level 3 decode |
| --- | ---: | ---: | ---: | ---: |
| no pricing where 1 bit per literal cannot save the minimum, in `code_literals()` and before `pick_delta()` | 0 (-0.08% instructions) | 0 | +0.32% | 0 |
| also insert the match's start + 1 | | +0.25 | +1.69% | +0.43% |
| also insert the position 1 before the match's end | | +4.89 | +1.20% | 0 |
| insert every position of the match | | +2.53 | +23.0% | +1.02% |
| a second lazy step, from the new position where the first moved | | -0.40 | -0.25% | -0.04% |
| `SEQLZ_LAZY_LEN` 12 | | +1.75 | -1.33% | +0.23% |
| `SEQLZ_LAZY_LEN` 16 | | +0.69 | -0.40% | +0.11% |
| `SEQLZ_LAZY_LEN` 28 | | -0.62 | +0.47% | -0.08% |
| own table's estimate with 64 / 256 bytes per byte of description instead of 115 | | -0.11 | +1.80% | +0.13% |
| the same with 160 / 256 | | +0.83 | -1.07% | -0.76% |
| no estimate before the own table is built | | -0.03 | +1.57% | +0.04% |
| 8192 hash slots, 16 KiB of work memory | -1.22 (+0.23% instructions) | -0.38 | +0.15% | -0.12% |

The gate is exact, the same bytes: a literal takes at least 1 bit in every table, so a block with 62
literals or fewer cannot save 1/16 of them plus 51 bytes. Level 3 still takes 0.32% more instructions
with it; why was not looked into.

**The Mi 9T**, the second lazy step, with the session of [the coding thresholds per
level](literals.md#the-literal-coding-thresholds-per-level-35-bytes-at-level-2-19-at-level-3-own-tables-from-32-33-and-49-bytes-per-page-less-kept):
`tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, 4 rounds, 20 000 pages of the second phone dump, NDK
r21e's clang 9, level 3, write / warm read / cold read in µs, `main` (`7cf4faa`) twice:

| | A55 | A76 |
| --- | --- | --- |
| `a` | 48.51 / 15.25 / 37.08 | 18.45 / 5.53 / 9.88 |
| `a2` | 48.38 / 15.35 / 37.50 | 18.40 / 5.56 / 9.39 |
| a second lazy step | 48.80 / 15.17 / 36.66 | 18.57 / 5.55 / 9.32 |

The writes are outside the spread of `a` against `a2`, 0.13 and 0.05 µs; the cold reads within theirs,
0.42 and 0.49 µs.

## Levels between 2 and 3 with the deltas: greedy with an own table on the hull in the VM and on the Mi 9T, greedy with fixed tables 2 to 8 bytes above it, not built

Status: not built, 2026-10-31. Now: `gf`, level 2 with deltas, is level 2 since 1 Jan 2027, with a cheaper delta and judged by the swap cost ([XOR deltas at level 2](literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).

*Level 3 is the lazy matcher with its step back, a table of the page's own and the deltas. Taken apart,
all with the deltas: the greedy matcher of levels 1 and 2 with the fixed tables only (`gf`), the lazy
matcher with the fixed tables only (`lf`), the greedy matcher with the own table (`go`); and level 2
coding its literals from 19 bytes instead of 35 (`m19`). On the ten samples `gf` stores 933.1 bytes per
page, 4.9% less than `seqlz-2`, for 27% more compress instructions; `lf` 917.3, `go` 905.5, `seqlz-3`
889.9. In the kernel VM, the mean of the four VM samples, and on the Mi 9T with p3 on both cores, `go`
is on the hull between `seqlz-2` and `seqlz-3`: from `seqlz-2` 26 bytes per µs in the VM, 17.9 on the
A76 and 6.1 on the A55, then 21, 7.4 and 4.9 to `seqlz-3`. `gf` is 6 bytes per page above that hull in
the VM, 8 on the A76 and 2 on the A55, on it only on p5 in the VM. `lf` is off the hull everywhere: in
the VM and on the A76 about as fast as `go` with 11 to 26 bytes more, on the A55 3.4 µs faster than `go`
but 5 bytes above the line from `seqlz-2` to `go`. `m19` saves 2.9 bytes per page for 0.04 µs in the VM, 0.19 on the A76 and
0.72 on the A55, inside or at the edge of what two copies of the same code differ by. Not built: a
level more is a change of `SEQLZ_LEVEL_MAX` in the kernel's interface, and `go` in place of level 3 gives
up 12.5 bytes per page on p3 for 1.7 µs on the A76; both wait for a decision (#300). Level 2 stays at
35.* Code: `SEQLZ_X` in `src/seqlz_internal.h`, a bit mask passed as a cflag, in `seqlz_match_block()`
(`src/seqlz_match.h`) and `seqlz_code_own()` (`src/seqlz_compress_literals.c`); commit `542cda2` on
branch `level-ladder-x`, not merged; #300.

**Offline**, the ten samples of 20 000 pages, zsmalloc memory per page from `seqlz-bench-seqlz-N
--no-timing`, instructions per page from `seqlz-worst --level N count`, gcc 16.2.1, x86-64, user space,
`main` at `635ba8a`:

| | bytes per page | compress / decode instructions |
| --- | ---: | ---: |
| `seqlz-1` | 1074.28 | 53 417 / 17 611 |
| `seqlz-2` | 981.22 | 62 128 / 22 322 |
| `m19`, level 2 from 19 | 978.29 | 62 551 / 22 660 |
| `gf`, greedy, fixed tables | 933.08 | 79 184 / 26 810 |
| `lf`, lazy, fixed tables | 917.28 | 88 658 / 26 073 |
| `go`, greedy, own table | 905.47 | 87 116 / 28 113 |
| `seqlz-3` | 889.93 | 96 542 / 27 360 |

The 6.20 bytes per page of [the thresholds](literals.md#the-literal-coding-thresholds-per-level-35-bytes-at-level-2-19-at-level-3-own-tables-from-32-33-and-49-bytes-per-page-less-kept)
for level 2 from 19 were against 51; against today's 35 it is 2.93.

**Kernel VM**, `tools/zram-vm/run.sh` on `5b0764a53235` with `LLVM=1`, clang 22.1.8, `MODE=swap`, 3 boots
per sample, Ryzen 9 7950X, the VM's CPU at a fixed 4.5 GHz, boost off. `seqlz-N` is `main` (`SEQLZ_X` 0),
the others `VARIANTS` of the same tree with `-DSEQLZ_X=1` to `4`. Memory is zram's `mem_used` per page,
time the swap-out with one call per page plus 0.73 times the swap-in with the compressed data flushed,
µs, the mean over the boots; the spread of a mean over the 3 boots is at most 0.12 µs:

| | p3 | p5 | zram0 | zram0-2026-09-24 | mean bytes | swap-out | swap-in | µs per page written |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 1408.1 | 1366.8 | 1450.3 | 1754.4 | 1494.9 | 6.41 | 3.08 | 8.66 |
| `seqlz-1` | 1114.7 | 1063.3 | 1119.0 | 1477.6 | 1193.7 | 6.32 | 3.54 | 8.90 |
| `seqlz-2` | 1035.6 | 994.7 | 1030.1 | 1261.5 | 1080.5 | 6.94 | 3.81 | 9.72 |
| `m19` | 1036.2 | 991.8 | 1021.9 | 1261.1 | 1077.8 | 6.98 | 3.80 | 9.76 |
| `gf` | 973.6 | 931.8 | 1013.5 | 1242.3 | 1040.3 | 8.46 | 4.05 | 11.42 |
| `lf` | 953.1 | 916.2 | 993.6 | 1228.1 | 1022.8 | 9.46 | 4.03 | 12.40 |
| `go` | 933.6 | 907.6 | 1000.0 | 1205.6 | 1011.7 | 9.25 | 4.19 | 12.30 |
| `seqlz-3` | 906.6 | 891.9 | 982.8 | 1191.5 | 993.2 | 10.16 | 4.17 | 13.20 |

The hull of the means: `lz4`, `seqlz-1` at 1255 bytes per µs, `seqlz-2` at 138, `m19` at 73 (2.7 bytes for
0.04 µs), `go` at 26, `seqlz-3` at 21. Per sample `seqlz-score` has `go` on it on p3, p5 and
zram0-2026-09-24, `gf` on p5 only, and on zram0 `m19` straight to `seqlz-3`. All seqlz codecs ask
16 384 bytes per CPU but `seqlz-1`, 8192, so the work memory moves no point against another.

**The Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, 4 rounds, the 19 775 pages of p3, NDK
r21e's clang 9, the A55 at 1.80 GHz and the A76 at 2.21 GHz, each codec alone in its process, in turns,
two copies of each module, `main` as `a` and `b`. Write / warm read / cold read in µs, the mean of the two
copies, and `write + 0.73 * cold read`; bytes per page are the zsmalloc cost of the same pages offline:

| | bytes | A55 | A55, per page written | A76 | A76, per page written |
| --- | ---: | --- | ---: | --- | ---: |
| `seqlz-2` | 993.8 | 31.93 / 13.09 / 32.71 | 55.81 | 11.69 / 4.67 / 8.04 | 17.56 |
| `m19` | 990.8 | 32.07 / 13.12 / 33.51 | 56.53 | 11.77 / 4.69 / 8.20 | 17.75 |
| `gf` | 922.1 | 40.45 / 15.60 / 37.67 | 67.95 | 14.99 / 5.67 / 9.64 | 22.02 |
| `lf` | 909.3 | 43.08 / 15.35 / 37.72 | 70.62 | 16.66 / 5.67 / 9.59 | 23.66 |
| `go` | 883.5 | 45.76 / 16.07 / 38.66 | 73.98 | 16.67 / 5.87 / 9.70 | 23.74 |
| `seqlz-3` | 871.0 | 48.56 / 15.89 / 38.31 | 76.52 | 18.25 / 5.87 / 9.86 | 25.44 |

The two copies of `main` differ by up to 0.19 µs in warm reads and 0.81 in the A55's cold reads; per page
written by 0.57 µs on the A55 and 0.17 on the A76. Without the lazy step and the step back (`go` against
`seqlz-3`) level 3 writes 2.8 µs faster on the A55 and 1.6 on the A76; without the own table (`lf`) 5.5 and
1.6; without both (`gf`) 8.1 and 3.3, for 51 bytes per page.

Not measured: the phone with other pages than p3, the VM with gcc, the Pixel 9a, `COUNTS=1`.

```sh
git switch level-ladder-x                       # SEQLZ_X, commit 542cda2
VARIANTS="go=.:-DSEQLZ_X=1 lf=.:-DSEQLZ_X=2 gf=.:-DSEQLZ_X=3 m19=.:-DSEQLZ_X=4" LLVM=1 BOOTS=3 MODE=swap \
    ALGOS=lz4,seqlz-1,seqlz-2,seqlz-3,gf-3,go-3,lf-3,m19-2 \
    tools/zram-vm/run.sh <linux tree> ~/seqlz-corpus/phone-dump/p3-sample20000 >p3.log
build/seqlz-score --per-cpu lz4:20512 --per-cpu seqlz-1:8192 --per-cpu seqlz-2:16384 ... p3.log
# the phone: copies of src/ with "#define SEQLZ_X <n>", each built as a module
tools/zram-phone/build.sh gf <copy>/src out/gf; ...
BUS=1 COOL=45 ROUNDS=4 CODECS="seqlz-a-2 seqlz-b-2 seqlz-m-2 seqlz-mm-2 seqlz-a-3 seqlz-b-3 seqlz-gf-3 \
    seqlz-gff-3 seqlz-go-3 seqlz-goo-3 seqlz-lf-3 seqlz-lff-3" tools/zram-phone/run.sh \
    ~/seqlz-corpus/phone-dump/p3-sample20000.pages out/run out/a/seqlz_a.ko ...
```

## Level 3's records behind the literals, not between them: level 3 writes 4.2% faster on the Mi 9T's A76 and 2.0% on its A55, 0.02 bytes per page more, kept

Status: kept, 2026-11-10. Now: no records since 1 Jan 2027, the encoder copies the bytes that the deltas are to ([XOR deltas at level 2](literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).

*Where does level 3's compression go, and is one part of it not needed? By instructions on x86-64 half
of it is levels 1 and 2's code, the matcher's scan 30% and `encode_seq()` 20%; the delta pass is 13%,
`seqlz_delta_literals()` 8% and `pick_delta()` 5%. Most of `seqlz_delta_literals()` was not about
deltas: the encoder wrote each sequence's record of 6 bytes before its literals, so after the match
every sequence's literals were moved down over the records, about 14 instructions per sequence on a
page without deltas and 50 on one with. Now the records start at `ENC_REC_AT`, 16 bytes behind where
the literals of any block end, and go up toward the bitstream: the literals are in one piece, and the
pass that moved them is gone. On the Mi 9T level 3 writes 0.77 µs faster on the A76 (4.2%) and 0.98 µs
on the A55 (2.0%), with 9900 kernel instructions per page fewer; reads and level 2 within the copies.
A page whose records and bitstream do not both fit behind `ENC_REC_AT` is matched again without
records and gets no deltas, as before one that did not fit with them: 0 to 9 of 20 000 pages a sample,
0.02 bytes per page over the ten. Kept.* Code: `ENC_REC_AT`, `encode_seq()` and `struct seqlz_encoder`
in `src/seqlz_encoder.h`, `compress_own()`, `seqlz_delta_literals()`, `pick_delta()`; test "level 3
with more records than fit below the bitstream"; branch `level3-records`.

**Setup.** Base: `main` at `d0f0a71`; the phone's base is the same code before its merge, `b8d598d`. Mi
9T: `tools/zram-phone/run.sh` with `BUS=1 COOL=45 ROUNDS=4 COUNTS=1`, p3, modules of NDK r21e's clang
9 at -O3, two copies of each build at level 3, one at level 2. Instructions on x86-64: `seqlz-worst
--level 3 count`, p3, gcc 16.2.1 and clang 22.1.8, Ryzen 9 7950X; their split with `perf record -e
instructions:u` and the parts `noinline`, which adds 4.5% to the sum, on the base. Sizes: compressed bytes per page
of the ten samples, every page decoded again.

Level 3's compress instructions by part, x86-64, p3, gcc / clang, in % of the compression:

| part | gcc | clang |
| --- | ---: | ---: |
| `compress_own()`, the matcher's scan | 30 | 26 |
| `encode_seq()` with its records | 20 | 21 |
| `seqlz_delta_literals()` | 8 | 9 |
| `lit_streams()` | 8 | 8 |
| `seqlz_match_len()` | 7 | 8 |
| `seqlz_lazy()` | 7 | 9 |
| `own_code()`, `own_lengths()`, `own_describe()` | 6 | 6 |
| `pick_delta()` | 5 | 5 |
| `lit_sums()` | 4 | 4 |
| `own_sizes()` | 1 | 1 |

Mi 9T, zram in its kernel, µs per page written, the two copies of each build:

| | A76 level 3 | A55 level 3 | A76 level 2 | A55 level 2 |
| --- | ---: | ---: | ---: | ---: |
| base | 18.19 / 18.20 | 48.17 / 48.20 | 11.29 | 30.90 |
| kept | 17.39 / 17.46 | 47.23 / 47.18 | 11.28 | 30.78 |

Kernel instructions per page, level 3: A76 585 472 / 585 472 to 575 583 / 575 589, A55 587 187 /
587 318 to 577 332 / 577 314. Warm reads, level 3: A76 5.87 / 5.83 against 5.80 / 5.86, A55 15.91 /
15.93 against 16.00 / 15.94.

x86-64, compress instructions per page, p3: gcc 97 030.9 to 91 595.1 (-5.6%), clang 94 147.5 to
88 965.7 (-5.5%); level 2 58 974.3 to 58 975.3 and 50 993.2 to 50 993.2.

Compressed bytes per page at level 3, and the pages of 20 000 with deltas:

| sample | base | kept | with deltas |
| --- | ---: | ---: | ---: |
| p1 | 714.50 | 714.50 | 6154, 6154 |
| p2 | 845.67 | 845.67 | 6531, 6531 |
| p3 | 837.61 | 837.63 | 7441, 7439 |
| p4 | 829.78 | 829.78 | 7276, 7276 |
| p5 | 809.82 | 809.83 | 6773, 6772 |
| zram0 | 903.14 | 903.27 | 2096, 2087 |
| zram0-2026-09-24 | 1107.72 | 1107.76 | 2076, 2074 |
| zram0-2026-09-28 | 1111.95 | 1111.96 | 1256, 1255 |
| phone-mi9t-2026-10-03 | 615.36 | 615.37 | 5767, 5766 |
| phone-mi9t-2026-10-04 | 780.88 | 780.88 | 6205, 6205 |

The pages that lose their deltas have many sequences with literals: behind `ENC_REC_AT` two pages of
`dst` leave 4046 bytes for 6 bytes of record and the bitstream of each. Before, the records shared
all of `dst` with the literals and the bitstream. A `dst` of less than 4146 bytes has no room for
records and gets no deltas; zram gives two pages. Such a page is matched twice, as before.

A first version left the failed block's mark, `p` at `lit`, with an unsigned compare against the
records, which are above `lit`: the encoder then wrote on, 2 pages of p3 did not decode, and the test
"compress into a dst of any size" failed. The compare is signed now.

Not measured: the kernel VM; zsmalloc's bytes; the Mi 9T with clang 21 in user space; a start of the
records that follows the literals, for the pages that lose their deltas.

## Four level 3 changes from arm64 instruction counts: 0.54 bytes per page less, 0.9% less time per page on the Mi 9T's A76 and 2.0% on its A55, kept

Status: kept, 2026-12-20. Now: `lit_sums()` and the lazy step are gone since 22 Dec ([greedy level 3](#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)); the decoder part current.

*Where does level 3 still run instructions the source can drop, on arm64 with clang? A swarm of
agents on 20 Dec, each result counted again under `qemu-aarch64`, found four. `seqlz_code_own()`
called `lit_sums()` with the histogram or `NULL` and the loop tested it per literal: two calls give
two copies of the loop without the test. Its table choice added each of the 8 sets' bits from 8
streams, 64 extractions of a 16-bit lane; the streams' sums now add up in the lanes first, one
extraction per set. Compress -0.65% at level 3. The decoder's fast path copied 16 literal bytes with
`copy16()` and `undelta16()` loaded them again; now `copy_undelta_fast()` reads the deltas from the
literal stream and writes the sums once, and `own_fill()` writes 16 bytes a step for codes of up to 7
bits: decode -0.34%. Level 3 takes no lazy step for a match at the repeated offset: such a match costs
few bits, and the lazy step rarely finds one after it that saves more. That one changes the bytes:
864.92 instead of 865.46 per page (-0.54, 9 of 10 samples smaller, `zram0-2026-09-28` +0.14), compress
-0.43%. Levels 1 and 2 keep their bytes and their instruction counts. In user space on the Mi 9T, 4
rounds, `write + 0.73 * read` at level 3 is 0.164 µs less on the A76 (-0.9%) and 0.897 µs on the A55
(-2.0%), a control copy within 0.02 and 0.16. Kept: fewer bytes in less time. With gcc on x86-64 level 3
compresses with 1.0% more instructions (80 500 to 81 342); arm64 is the target.* Code: `seqlz_code_own()`, `lit_sums()`
(`src/seqlz_compress_literals.c`); `undelta16()`, `add4()`, `add8()`, `copy_undelta_fast()` (was
`undelta_fast()`) in `src/seqlz_decompress.c`, `own_fill()` (`src/seqlz_decompress_literals.c`); the
lazy branch of `seqlz_match_block()` (`src/seqlz_match.h`); commits `7ae18d3`, `9276b32`, `8affca4`,
branch `level3-four-patches`.

**Setup.** Base: `main` at `101ed6c`. Instructions on arm64: clang 23.1.6, the codec freestanding with
the kernel's flags, `qemu-aarch64 -one-insn-per-tb -d exec,nochain`, 500 pages, 50 of each of the ten
samples. x86-64: `seqlz-worst count`, gcc 16.2.1, the ten samples. Mi 9T, user space: a freestanding
harness built with the same clang and flags, compress every page timed with `cntvct_el0`, then decode
every page with its compressed bytes prefetched first, 20 000 pages of p3, cpu7 (A76) at 2208 MHz and
cpu2 (A55) at 1804.8 MHz, governor `performance`, 4 rounds, the order of the builds turned per round.
`same` is a second build of `main`.

Instructions per page, compress / decode:

| | arm64 level 1 | arm64 level 2 | arm64 level 3 |
| --- | ---: | ---: | ---: |
| `main` | 38 242 / 16 036 | 43 061 / 19 999 | 68 491 / 23 756 |
| `lit_sums()` in two copies, the table choice by lane sums | | | 68 046 / 23 756 |
| the decoder's copy with the deltas, `own_fill()` 16 bytes | | | 68 046 / 23 676 |
| no lazy step at the repeated offset | 38 242 / 16 036 | 43 061 / 19 999 | 67 753 / 23 775 |

x86-64, level 3, ten samples: `main` 865.46 bytes, 80 500 / 25 432 instructions; all four 864.92,
81 342 / 25 364. Levels 1 and 2 on x86-64: 1036.00 and 945.80 bytes, 51 659 / 17 612 and 57 928 /
21 222 instructions, as `main`.

Level 3, compressed bytes per page (a raw page 4096):

| sample | `main` | kept |
| --- | ---: | ---: |
| p1 | 723.01 | 722.23 |
| p2 | 857.66 | 857.08 |
| p3 | 849.03 | 848.36 |
| p4 | 841.13 | 840.72 |
| p5 | 819.99 | 819.25 |
| `zram0` | 911.84 | 911.22 |
| `zram0-2026-09-24` | 1120.32 | 1120.10 |
| `zram0-2026-09-28` | 1119.50 | 1119.64 |
| `phone-mi9t-2026-10-03` | 622.40 | 621.65 |
| `phone-mi9t-2026-10-04` | 789.70 | 788.98 |
| mean | 865.46 | 864.92 |

Mi 9T, user space, level 3, µs per page, mean of 4 rounds; the difference of `write + 0.73 * read` to
`main` per round, paired, min to max:

| core | build | bytes (p3) | write | read | W | W - `main` |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| A76 | `main` | 866.89 | 14.307 | 4.441 | 17.550 | |
| A76 | first two commits | 866.89 | 14.348 | 4.436 | 17.586 | +0.037 (-0.070 to +0.147) |
| A76 | all three | 866.32 | 14.139 | 4.448 | 17.386 | -0.164 (-0.241 to -0.068) |
| A76 | `same` | 866.89 | 14.334 | 4.433 | 17.570 | +0.021 (-0.044 to +0.103) |
| A55 | `main` | 866.89 | 36.311 | 10.327 | 43.850 | |
| A55 | first two commits | 866.89 | 35.758 | 10.341 | 43.306 | -0.543 (-0.797 to -0.165) |
| A55 | all three | 866.32 | 35.472 | 10.247 | 42.953 | -0.897 (-1.092 to -0.751) |
| A55 | `same` | 866.89 | 36.219 | 10.240 | 43.694 | -0.155 (-0.227 to -0.053) |

The A55's reads do not move with the decoder change (10.341 against 10.327); the A76's reads neither.
The gain is in the writes. `fuzz/smoke.sh` with ASan and UBSan, 5 targets for 120 s each on the first
two commits: no finding. A [decode in registers](decoder.md#the-worst-case-at-every-level-real-pages-cost-most-at-level-3-115-times-p99-to-compress-and-162-to-decode-a-decode-in-registers-not-kept)
on 24 Oct went further (the bytes before `d` in registers too) and was inside the noise; this one only
moves the first load from `d` to `lit`.

In the Mi 9T's own kernel on 21 Dec (`tools/zram-phone`, NDK r21e's clang 9, `BUS=1`, 3 rounds, 20 000
pages of p3), level 3, µs per page, `main` against a control copy of `main` and the four:

| | A76 write | A76 warm read | A55 write | A55 warm read |
| --- | ---: | ---: | ---: | ---: |
| `main` | 16.06 | 5.47 | 41.87 | 15.03 |
| control copy of `main` | 16.14 | 5.48 | 41.99 | 15.10 |
| the four | 15.87 | 5.46 | 41.59 | 15.00 |

Writes 1.2% faster on the A76 and 0.7% on the A55, reads the same, the control within 0.08 and 0.12.

Not measured: the kernel VM; the four apart on the phone.

## Level 3's own table in the decoder's work memory, not in the page: a racing O_DIRECT read made it fail, the same memory, kept

Status: kept, 2026-12-22. Now: removed with level 3 on 1 Jan 2027 ([one level](format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)). Before: current.

*The decoder built a block's own literal table in the page it decodes into, to need no memory for it. In a
read with `O_DIRECT` that page is the reader's own, and another thread of the reader can write to it. How
often does that hurt, and what does a table in the work memory cost? 29 975 of 30 000 raced reads of level
3 blocks came back as damaged, though the stored block was fine; with the table in the work memory none
did. In the VM its cost is at most 0.04 µs per read and on the Mi 9T's A76 at most 0.17 µs per cold read, both
below the noise, and it takes no memory with 4 KiB pages.* Kept.

Code: `read_own_table()` in `src/seqlz_decompress_literals.c`, `SEQLZ_MEM_DECOMPRESS` in `src/linux/seqlz.h`,
branch `before-the-series`.

**The race.** The table has the byte and code length for the next 11 bits. A changed entry gives a wrong
length, a stream then ends at the wrong place, and the read fails with `-EINVAL`, in zram `-EIO` and a
line in the log. It never read or wrote outside its buffers: that does not depend on the table's entries.
UBSan found two shifts by too many bits. A racing reader gets a page it can't trust in any case, but a
read must not fail because of what the reader does with its own memory. The compressor has no such case:
it counts and codes a copy of the literals, 30 000 raced writes all gave a valid block.

| | `main` at `6dc6d6a` | table in the work memory |
| --- | ---: | ---: |
| reads that failed, user space, one thread writing to the page, of 30 000 | 29 975 | 0 |

In a kernel VM, zram with level 3 and `O_DIRECT` reads into a shared page: 200 of 200 reads failed at
`6f8855c`, 0 of 612 800 with the change.

**Memory.** The decoder asks for 6160 B instead of 4112 B: a block and 16 bytes for the literals, 2048 for
the table. `kmalloc()` gives 8192 B for either. zram without Senozhatsky's split has one allocation for
both directions, the 8192 B of the hash table, which did not change. Level 2 alone (`SEQLZ_LEVELS=2`)
still asks for 4112 B.

**Also changed: 16 zero bytes behind the literals.** The decoder copies 16 bytes at a time, so up to 16
bytes of what an earlier page left in the work memory reached the page, and were overwritten there by the
rest of the block before the read ended. A thread racing on its own `O_DIRECT` page could see them. At
`6f8855c` this was so on 70% and 85% of the level 2 pages of two samples. Now two stores put zeros there.

A damaged block got more: its sequences could take literals up to the end of the work memory, so up to about 3
KB of an earlier page went into the page before the read failed. The fast path now ends at the block's own
literals and those zeros, a valid block never goes further. `fuzz/seqlz_decode_fuzz.c` decodes each input
with two fillings of the work memory and compares the pages, also after an error.

**Time.** Kernel VM, `MODE=swap`, 3 boots, 20 000 pages each, 7.4.0-rc3 `4405c18c95d2`, gcc 16.2.1, µs per
page, mean over the boots. `main` and a control copy of the new code, as difference to the new code in the
same boots. The clock was not fixed and boost was on, so only the differences count:

| pages | | new | `main` | control |
| --- | --- | ---: | ---: | ---: |
| p3 | level 2, swap-in, flushed | 4.169 | -0.008 | +0.034 |
| | level 3, swap-in, flushed | 4.573 | -0.011 | +0.004 |
| | level 3, swap-in, warm | 4.556 | +0.003 | +0.013 |
| `zram0-2026-09-24` | level 2, swap-in, flushed | 4.688 | -0.023 | -0.004 |
| | level 3, swap-in, flushed | 4.867 | -0.018 | -0.004 |
| | level 3, swap-in, warm | 4.916 | -0.057 | -0.028 |

The control is the same code as "new", and is up to 0.034 µs away from it. `main` is 0.01 to 0.04 µs, at most
1%, faster than the control in all six rows: the boots' ranges overlap, but a cost of that size can't be
excluded.

**Phone**, the Mi 9T, zram in its own kernel, `tools/zram-phone/run.sh` with `BUS=1`, clocks fixed at 1804.8
and 2208 MHz, the 19 775 pages of p3, NDK r21e's clang 9, 4 rounds. Two modules of `main` and two of the new
code, the mean of the two in µs per page. The run before it had the table and the zeros, but not yet the fast
path's new end:

| core | | `main` | new | `main`, run before | new, run before |
| --- | --- | ---: | ---: | ---: | ---: |
| A76 | level 2, cold read | 8.06 | 8.23 | 8.13 | 8.25 |
| | level 3, cold read | 9.47 | 9.58 | 9.50 | 9.62 |
| | level 3, warm read | 5.51 | 5.50 | 5.51 | 5.50 |
| | level 3, write | 13.34 | 13.29 | 13.34 | 13.34 |
| A55 | level 2, cold read | 33.47 | 33.55 | 33.70 | 33.26 |
| | level 3, cold read | 37.92 | 38.44 | 38.31 | 37.69 |
| | level 3, warm read | 15.30 | 15.35 | 15.30 | 15.33 |
| | level 3, write | 36.69 | 36.61 | 36.64 | 36.65 |

Two modules of the same code are up to 0.39 µs apart in the A76's cold reads and 1.2 in the A55's. The A76's
cold reads are 0.11 to 0.17 µs slower in both runs, 1 to 2%, below that spread. On the A55 the sign turns
from run to run.

Not measured: the VM with a fixed clock, and the VM with the fast path's new end.

## Level 3 with the greedy matcher, its literals priced by a sample and written through slots: 14% faster writes on the Mi 9T's A76 and 10% on its A55 for 2.1% more bytes, kept

Status: kept, 2026-12-22. Now: removed with level 3 on 1 Jan 2027 ([one level](format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)). Before: current. Its phone numbers have the `zstd` of Linux 4.14, with 1.5.7 `seqlz-3` takes 50% and 48% of its time ([30th December](phones.md#the-mi-9ts-times-per-page-again-with-zstd-157-seqlz-3-takes-50-and-48-of-its-time-39-of-that-of-the-phones-own-library)).

*What does level 3 pay for that levels 1 and 2 do not, and is it worth it? Three things were not. Its
literal coder looked up every literal in all 8 fixed tables and then again for the stream sizes; the
sample and the slots of level 2 spare both. A delta was taken if it saved 1 bit of its sample, about 4
bytes, which is mostly the sample's error, and a block with deltas costs about 4000 instructions more; it
now has to save 16 bits, about 58 bytes. The lazy step and the step back cost about 1.7 µs per page on the
A76, from branch misses, for 1.8% of the bytes: 10 bytes per µs, where the step from level 2 to the
greedy level 3 gives 26. All three together: 882.9 instead of 864.9 bytes per page on the ten samples,
in the Mi 9T's kernel `write + 0.73 * warm read` -12% on the A76 and -8% on the A55. Levels 1 and 2 write
the same bytes in the same time. All levels now have one matcher. The loss: on two of the three desktop
samples level 3 takes more zsmalloc memory than `zstd` 3, 1168 against 1163 bytes per page on
`zram0-2026-09-24`, where `main` had 1146, and 1174 against 1118 on `zram0-2026-09-28`, where `main` had
1145; on the mean of the ten it stays 3.2% below. Kept with Martin's yes.* Code: `lit_sample()`,
`code_slots()`, `seqlz_code_own()`, `DELTA_SAVES_BITS` in `src/seqlz_compress_literals.c`,
`seqlz_match_block()` in `src/seqlz_match.h`; `seqlz_lazy()` and the step back are gone, in git before;
branch `level3-greedy`.

**Setup.** Base: `main` at `4f9fc3f`. Bytes and zsmalloc cost: the ten samples. Instructions: arm64
freestanding, NDK r21e's clang 9 -O3, `qemu-aarch64`, 500 pages of the ten samples. Mi 9T:
`tools/zram-phone/run.sh` with `BUS=1 COOL=45`, 3 rounds, 20 000 pages, 2000 of each sample, two modules of
every variant, their mean.

| level 3 | bytes per page | zsmalloc cost | arm64 instructions, `write + 0.73 * read` |
| --- | ---: | ---: | ---: |
| `main` | 864.92 | 888.12 | 82 086 |
| + literals by the sample, slots | 865.79 | 888.99 | 78 628 |
| + a delta saves 16 bits | 867.22 | 890.44 | 76 347 |
| + greedy matcher | 882.88 | 906.41 | 71 121 |
| `zstd` 3 | | 936.1 | |

µs per page in the phone's kernel, one run:

| level 3 | A76 write / warm / cold | A76 `write + 0.73 * warm` | A55 write / warm / cold | A55 `write + 0.73 * warm` |
| --- | --- | ---: | --- | ---: |
| `main` | 15.69 / 5.41 / 9.69 | 19.64 | 40.52 / 15.04 / 38.64 | 51.50 |
| the literals and the deltas | 15.05 / 5.25 / 9.55 | 18.88 | 38.58 / 14.62 / 37.42 | 49.25 |
| and the greedy matcher | 13.32 / 5.34 / 9.59 | 17.22 | 36.38 / 14.85 / 37.37 | 47.22 |

With cold reads the last row is 10.7% and 7.4% below `main`. A run with levels 1 and 2 too: level 2 -1.6%
and -1.0%, level 1 -1.1% and +0.1%, A76 and A55, `write + 0.73 * warm read`, about the noise of two copies.
x86-64, gcc 16.2.1, user space, cycles only as boost was on: the literals alone -1.9%, with the greedy
matcher -11.6%, before the deltas' 16 bits.

**The slots.** Without a delta all 8 are in the matcher's state, also with 4096 literals: 5200 bytes, before
the codes and the description of the block's own table. With one the deltas are there, so 3 slots go
where the table's counts were and 5 into dst behind the block, for which zram's two pages always have room.
In a smaller dst without it the plain literals are coded. A first version had the slots of blocks with 1280
literals or more all in dst and a second coder with exact stream sizes for a smaller dst; the 200 000
pages come out the same, with 100 lines less, and the phone's times are
the same: level 3 writes in 13.37 against 13.36 µs on the A76 and 36.70 against 36.77 on the A55.

**The numbers of the phone again, 22nd December.** `lz4`, `zstd` 3 and the three levels in one run on the
19 775 pages of p3 (`p3-sample20000-nosame`), as on 1st November
([1st November](score.md#the-numbers-again-on-1st-november-seqlz-3-44-below-zstd-3-in-70-of-its-time-the-readmes-charts)),
`lz4` and `zstd` built as modules from the 4.14 tree, which the phone's kernel does not have. Means of 3
rounds in µs, per page written = `write + 0.73 * cold read`; the chart is `docs/plots/levels-phone.svg`, the
one of 1st November `docs/plots/levels-phone-2026-11-01.svg`:

| codec | bytes per page | A76 write / warm / cold | A76 per page written | A55 write / warm / cold | A55 per page written |
| --- | ---: | --- | ---: | --- | ---: |
| `lz4` | 1364.0 | 10.22 / 3.71 / 6.27 | 14.80 | 25.45 / 8.97 / 25.02 | 43.71 |
| `seqlz-1` | 1071.1 | 10.24 / 3.88 / 7.45 | 15.68 | 27.72 / 11.48 / 30.29 | 49.83 |
| `seqlz-2` | 994.5 | 10.96 / 4.52 / 8.02 | 16.81 | 29.95 / 13.15 / 33.90 | 54.70 |
| `seqlz-3` | 897.5 | 13.37 / 5.53 / 9.58 | 20.36 | 36.70 / 15.31 / 38.21 | 64.59 |
| `zstd` 3 | 951.4 | 36.28 / 16.09 / 21.81 | 52.20 | 114.10 / 39.30 / 69.86 | 165.10 |
| `seqlz-3` of `main` | | 15.65 / 5.64 / 10.07 | 23.00 | 40.94 / 15.53 / 38.93 | 69.36 |

`seqlz-3` stores 5.7% less than `zstd` 3 on p3 in 39% of its time on both cores (8.4% less in 50% and 46% on
1st November). Hull on the A76: `lz4`, `seqlz-1`, `seqlz-2`, `seqlz-3` at 332, 67 and 27 bytes per µs; on
the A55 48, 16 and 9.8. The run's `SETUP` had 10 codecs, two more builds of seqlz among them; every run held
its clock, the clusters were at 33.2 to 52.5 C after the runs.

**Tried on the way, not kept.**

| what | result |
| --- | --- |
| level 2 with level 3's deltas | 912.6 bytes (-33.2) for +9669 instructions, +1.67 µs A76, +4.04 A55, 20 bytes per µs: below the line from level 2 to the greedy level 3 |
| the same, deltas to the last offset written while the literals are copied | 916.9 bytes, compress +13 050 instructions |
| tables of the block's own at level 2, from 1280 / 2000 literals | -19.0 / -13.5 bytes for +0.97 / +0.61 µs A76, 19.5 / 22 bytes per µs |
| exact stream sizes for every block instead of slots | saves about 900 instructions instead of 3458 |
| lazy step without branches; step back by a count of leading zeros | fewer misses, +1700 / +930 cycles A76 |
| between greedy and lazy: only the step back, lazy below 5, 6, 8 bytes | none above 9.9 bytes per µs on the A76 |
| `pos + 1` into the table at a match | -0.8 to -1.5 bytes, times the same: not worth a second path |
| hash by a 32-bit multiply | +4.7 to +10 bytes, or the same bytes for +2038 instructions |
| 8192 / 2048 hash slots | level 1 -2.1 / +4.4 bytes, +315 / -178 cycles A76, +2600 / -970 A55 |
| two deltas per block, by run length, offset, lane | -0.7 to -2.5 bytes of literals, a bound |
| own table from 2000 / 900 / 640 literals, delta step 17 / 43, estimate's margin 16 / 96, the raw thresholds | all between the hull's two slopes |
| records without a branch, deltas 16 bytes first, a 16-byte match loop | within 0.5% of the cycles or slower |

The kernel VM and the Pixel 9a the same day:
[22nd December](score.md#the-numbers-again-on-22nd-december-in-the-vm-and-on-the-pixel-9a-seqlz-3-13-below-zstd-3-in-57-of-its-time).

```sh
BUS=1 COOL=45 ROUNDS=3 CODECS="lz4 zstd seqlz-na-1 seqlz-na-2 seqlz-na-3" tools/zram-phone/run.sh \
    ~/seqlz-corpus/phone-dump/p3-sample20000-nosame.pages <out> seqlz_na.ko >mi9t-summary.txt   # lz4 and zstd loaded before
./build/seqlz-bench-interleaved --no-timing --codecs lz4,zstd,seqlz-1,seqlz-2,seqlz-3 \
    --corpus ~/seqlz-corpus/phone-dump/p3-sample20000-nosame >sizes-p3.txt
tools/plot-levels.py mi9t-summary.txt sizes-p3.txt docs/plots/levels-phone.svg   # the script is in the tag three-levels
```

## Level 3 faster: its deltas priced per record, one load less after a match, level 3 writes 2.3% faster on the Mi 9T's A55, kept; 4 positions from two loads and ten more not kept

Status: kept, 2026-12-21. Now: no records and no sum per record since 1 Jan 2027 ([XOR deltas at level 2](literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)). A delta has to save 16 bits since 22 Dec ([greedy level 3](#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)).

*Where does level 3 still lose time, and which changes hold in the phone's own kernel? `simpleperf` on
the Mi 9T, user space, puts 47% of level 3's codec cycles in the matcher, 24% in the decoder, 18% in
the literal side and 8% in `encode_seq()`, on both cores. A swarm of agents on 21 Dec tried each part,
at the same bytes. Counted with clang 23 -O2, nine changes saved instructions, and the user-space
harness, built with the same clang, timed the best five together at 1.2% to 1.4% less per page. In
the phone's own kernel, built with NDK r21e's clang 9 at -O3, four of them wrote 0.5 µs per page
slower than `main`: a
level 3 loop over two positions per step in the matcher, -1343 instructions with clang 23, is +767
with clang 9 and makes writes 2.9% slower on the A76. Two changes hold with both compilers and in the
kernel. `pick_delta()` skips the records without a sample and loads the bytes of a sample without
the tests for the block's start, and `seqlz_delta_literals()` has a loop per delta: level 3 writes
0.23 µs per page faster on the A55, in two runs. The matcher takes the bytes at `pos` after a match
from the load at `pos - 2` that it does for the table: one load less per match, writes 1.6% faster
at level 3 on the A55 and 1.3% to 1.4% at levels 1 and 2, the A76 within its control. Both together,
5 rounds: level 3 writes 2.3% faster on the A55 and 0.9% on the A76, levels 1 and 2 1.8% and 1.4% on
the A55; on the A76 levels 1 and 2 write 0.04 to 0.08 µs slower, in two runs. Kept: the two, the same
bytes at every level. Not kept: level 3's no-match loop with 4 positions a round from two loads of 8
bytes instead of eight loads, their bytes and hashes from shifts. Written out by hand, 63 lines with a
`goto`, it wrote 1.4% and 0.9% faster on the A55 in two runs on top of the two. As a loop over the 4
positions, 36 lines, clang 9 counts 1844 instructions less than for the hand-written one, and the A55
writes 2.4% slower than without either.* Code: `pick_delta()`, `delta_record()`,
`seqlz_delta_literals()` (`src/seqlz_compress_literals.c`); the end of the match path in
`seqlz_match_block()` (`src/seqlz_match.h`); branch `level3-delta-pricing`.

**Setup.** Base: branch `level3-four-patches` ([four level 3 changes](#four-level-3-changes-from-arm64-instruction-counts-054-bytes-per-page-less-09-less-time-per-page-on-the-mi-9ts-a76-and-20-on-its-a55-kept)).
Instructions: arm64 freestanding with the kernel's flags under `qemu-aarch64`, 500 pages of the ten
samples, with clang 23 -O2 and with NDK r21e's clang 9 -O3 `-falign-functions=64` as
`tools/zram-phone/build.sh` builds the module; x86-64 `seqlz-worst count`, gcc 16.2.1, the ten
samples. Bytes: every row of the ten samples the same as the base, at every level. Kernel:
`tools/zram-phone`, `BUS=1`, 20 000 pages of p3, cpu7 (A76) at 2208 MHz, cpu2 (A55) at 1804.8 MHz,
each module alone in turns, a control copy of the base in the same run. User space on the Mi 9T: the
harness of [four level 3 changes](#four-level-3-changes-from-arm64-instruction-counts-054-bytes-per-page-less-09-less-time-per-page-on-the-mi-9ts-a76-and-20-on-its-a55-kept), 5 rounds.

Where level 3's cycles go (user space, `simpleperf` 20 000 cycles per sample, 3 runs, share of the
codec's cycles; the rest of the process is the harness and the kernel's page faults):

| part | A76 | A55 |
| --- | ---: | ---: |
| matcher (`seqlz_match_block()`, `seqlz_lazy()`) | 47% | 45% |
| decoder (sequences 18%, literals 6% on the A76) | 24% | 23% |
| literal side (`seqlz_code_own()`, deltas, `code_sampled()`) | 18% | 19% |
| `encode_seq()` | 8% | 9% |

On the A55 `seqlz_hash5()`, one 64-bit multiply per position, is 6% of all cycles.

Compress instructions per page:

| | clang 23 L1 / L2 / L3 | clang 9 L1 / L2 / L3 | gcc x86-64 L1 / L2 / L3 |
| --- | --- | --- | --- |
| base | 38 242 / 43 061 / 67 753 | 39 337 / 44 312 / 66 916 | 51 659 / 57 928 / 81 342 |
| deltas per record | same / same / 66 697 | same / same / 66 237 | same / same / 80 586 |
| one load less after a match | same / same / 66 697 | 39 166 / 44 140 / 66 075 | 51 100 / 57 369 / 79 426 |
| not kept: rounds of 4, by hand | same / same / 64 783 | same / same / 65 832 | 51 629 / 57 898 / 75 052 |
| not kept: rounds of 4, a loop | same / same / 65 256 | same / same / 63 988 | 51 449 / 57 718 / 77 230 |

Mi 9T kernel, write µs per page (warm reads move by less than the control copy):

| run | | A76 base | A76 changed | A55 base | A55 changed | control A76 / A55 |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| 2, 3 rounds | deltas, L3 | 15.79 | 15.68 | 41.43 | 41.20 | -0.02 / +0.02 |
| 3, 5 rounds | deltas, L3 | 15.83 | 15.67 | 41.47 | 41.24 | -0.11 / -0.01 |
| 4, 5 rounds | load, L3 | 15.77 | 15.78 | 41.38 | 40.72 | +0.11 / +0.01 |
| 4 | load, L2 | 11.42 | 11.50 | 31.02 | 30.63 | |
| 4 | load, L1 | 10.65 | 10.70 | 28.47 | 28.08 | |
| 4 | both, L3 | 15.77 | 15.68 | 41.38 | 40.63 | |
| 5, 5 rounds | both, L3 | 15.78 | 15.64 | 41.50 | 40.54 | -0.02 / -0.04 |
| 5 | both, L2 | 11.39 | 11.43 | 31.14 | 30.70 | |
| 5 | both, L1 | 10.59 | 10.67 | 28.59 | 28.08 | |
| 6, 5 rounds | rounds of 4 by hand, L3, base = both | 15.65 | 15.58 | 40.66 | 40.10 | +0.03 / -0.04 |
| 7, 5 rounds | rounds of 4 by hand, L3, base = both | 15.72 | 15.63 | 40.61 | 40.24 | |
| 7 | rounds of 4 as a loop, L3 | 15.72 | 15.72 | 40.61 | 41.58 | +0.01 / -0.01 |
| 7 | loop, L2 | 11.47 | 11.51 | 30.70 | 30.68 | |
| 7 | loop, L1 | 10.69 | 10.71 | 28.03 | 28.13 | |

Not kept, the same bytes unless named:

- Level 3's no-match loop with 4 positions a round from two loads of 8 bytes, the bytes and hashes of
  the 4 from `v` by shifts, those at the repeated offset from one load at `pos + back`, after a match
  all 8 bytes at `pos` loaded again at level 3. Written out by hand, 63 lines with a `goto` to the
  match path: kernel writes -1.4% and -0.9% A55, -0.4% and -0.6% A76 (runs 6 and 7). As a `for` loop
  over the 4 that leaves the round at a match and lets the code below find it again, 36 lines: clang 9
  1844 instructions less than by hand, clang 23 +473, gcc +2178, and the A55 writes 2.4% slower than
  without either, a control copy within 0.06 µs. Not worth 63 lines for 1% on the A55.
- Level 3's no-match loop two positions per step: clang 23 -1343 compress instructions, gcc -9307,
  user space (clang 23) A76 -0.10, A55 -0.42 µs. With the second position's load and hash at the
  top: clang 23 -1981, gcc -8367, clang 9 +767, kernel (clang 9) writes +0.46 µs A76, +0.32 A55. Clang 9's loop is about 17
  instructions per position already, and the pair adds entry and exit code on every match. Three
  positions per step +1729, the table entry loaded before the store +1673 (clang 23).
- One `decode_block()` per delta, the distance a constant: decode -274 (clang 23), -298 (clang 9),
  levels 1 and 2 -42; kernel warm reads -0.09 µs A76, -0.11 A55, writes +0.06 on both, so about
  even, for +5.3 KB of code. Three of them (4 and 8 together) keep 29 of the 274; undoing the deltas
  from a register +327 with clang 9.
- One copy of the bitstream on coded blocks instead of two (`encoder_end()`): compress -655, -658,
  -387 at levels 1 to 3 (clang 23), -452 (clang 9, level 3); kernel A76 +0.01, A55 -0.10 µs, with the
  deltas -0.08 more on the A55. 305 lines across the encoder's interface for that.
- The step back 8 bytes at a time with a `clz`: -267 (clang 23), user space within the noise, and
  more instructions next to the two-position loop.
- No step back for a match at the repeated offset (it never extends: the position before would have
  matched): -44. A table candidate at `m + 1` skipped in `seqlz_lazy()`: -33.
- `read_own_table()` without the branches for a run alone and two lengths: decode +198, user space
  the same time.
- Two literals per put in the stream writer: level 2 +173, level 3 +337.
- The token and offset class before the literal copy in `encode_seq()`: +358.
- `pos` and `limit` as `unsigned long` in the matcher (again, see [six changes](literals.md#six-encoder-and-decoder-changes-with-the-same-bytes-found-by-arm64-instruction-counts-15-less-time-per-page-at-level-2-in-the-vm-08-at-level-1-kept-ten-more-not-kept)):
  level 3 -1058 (clang 23), -952 (clang 9), levels 1 and 2 -422 and -1103 with clang; gcc x86-64
  levels 1 and 2 +4833 (+9.4%), the matcher spills more.
- Trades, bytes per page given back per 1000 arm64 instructions saved (2.85 is level 3's line):
  `SEQLZ_LAZY_LEN` 18 1.90, `DELTA_STEP` 43 1.98 and 61 2.36, `OWN_LITERALS_MIN` 1536 2.15 and 2048
  2.41, `OWN_EST_SAVES_MIN` 112 3.09, the lazy step only for the table 4.06; the best three together
  +1.38 bytes for -628 (2.20). None taken.

The user-space harness with clang 23 picked the wrong one of the matcher changes. A count with clang
9 -O3 agreed with the kernel for five of the six changes that went there; the user-space timing with
clang 23 for two of the three it had timed. The sixth, the rounds of 4 as a loop, had the fewest clang
9 instructions of all and wrote 3.3% slower on the A55 than the same rounds by hand. Why, I don't know
yet: the module's code for it was not read.

Not measured: the kernel VM; the changes on the Pixel 9a; other kernel compilers than clang 9.

## Level 3's own table from 1280 literals, its deltas priced on every 29th: 5.9% less time per page in the VM for 1.1% more memory, kept

Status: kept, 2026-12-20. Now: removed with level 3 on 1 Jan 2027 ([one level](format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)). Before: current. The three constants apart, 20 Dec: each 1.0 to 1.5 bytes per page per 1000 arm64 instructions, all three back -9.1 bytes for +7138 ([twelve parse ideas](matcher.md#level-3-toward-zstd-3-on-the-desktop-dumps-a-second-hash-table-hash-chains-more-repeat-offsets-rules-for-the-candidates-at-most-09-bytes-per-page-per-1000-instructions-not-kept)).

*A block's own literal table and the pricing of its deltas take about a fifth of level 3's compress
instructions, and on blocks with few literals they save few bytes: of the blocks with 512 to 1535
literals, 41% built a table of their own and then did not keep it. Three constants of
`seqlz_compress_literals.c` change: a block needs 1280 literals for a table of its own, not 512
(`OWN_LITERALS_MIN`); the entropy estimate has to say 80 bytes saved before the code is built, not 32
(`OWN_EST_SAVES_MIN`, the exact gates after it stay at `OWN_SAVES_MIN` 32); the deltas are priced on
every 29th literal, not every 11th (`DELTA_STEP`). Ten samples: level 3 865.5 instead of 856.3 bytes
per page (+1.1%), 9.0% fewer compress instructions on arm64. Kernel VM, four samples: 0.78 µs less per
page written (-5.9%) for 1.08% more zsmalloc memory, 10.9 bytes per page below the line between levels
2 and 3. In the Mi 9T's kernel 6.9% less on the A76 and 7.0% on the A55. Kept: level 3 stays the
level with `zstd` 3's memory, 1.1% bigger, in less time.* Code: `OWN_LITERALS_MIN`,
`OWN_EST_SAVES_MIN`, `own_code()`, `DELTA_STEP` in `src/seqlz_compress_literals.c`; branch
`swarm-combined`.

**Setup.** Base: `main` at `6f8855c`. Kernel VM: `tools/zram-vm/run.sh`, `MODE=swap BOOTS=3`, kernel
tree moonnova, gcc, cpu2 locked at 4501 MHz with boost off (`cputune lock -c 2`), the VM set (p3, p5,
`zram0`, `zram0-2026-09-24`), mean of the four. Mi 9T: `tools/zram-phone/run.sh` with `BUS=1
ROUNDS=3`, NDK r21e's clang 9 at -O3, 20 000 pages, 2000 of each of the ten samples; no `lz4`, the
phone's kernel has no `CRYPTO_LZ4`. Both compare the branch with and without this change, with the
encoder and decoder changes of the [same-bytes entry](literals.md#six-encoder-and-decoder-changes-with-the-same-bytes-found-by-arm64-instruction-counts-15-less-time-per-page-at-level-2-in-the-vm-08-at-level-1-kept-ten-more-not-kept) below it, and two more that were
dropped later (`encode_seq()`'s flush and the literal decoder's unchecked rounds). Instructions:
`seqlz-worst count`, gcc 16.2.1 on x86-64, the ten samples; arm64 with clang, freestanding, counted by
`qemu-aarch64 -one-insn-per-tb`, 500 pages, 50 of each sample.

| | ten samples, bytes per page | x86-64 compress / decode | arm64 compress / decode |
| --- | ---: | ---: | ---: |
| before | 856.32 | 87 146 / 26 188 | 75 302 / 24 204 |
| kept | 865.46 | 80 500 / 25 432 | 68 491 / 23 756 |

Kernel VM, level 3, mean of the four samples: `write + 0.73 * flushed read` 13.34 to 12.56 µs, swap-out
-0.72 µs, flushed swap-in -0.08 µs, zsmalloc memory 992.8 to 1003.5 bytes per page (`mem_used` / 20 000).
The four samples: -0.70, -0.69, -0.79, -0.94 µs; a control copy of `main` in the same boots moved by
-0.05 to +0.05.

Mi 9T, zram in its kernel, level 3, µs per page:

| | A76 write | A76 warm read | A55 write | A55 warm read |
| --- | ---: | ---: | ---: | ---: |
| before | 17.34 | 5.49 | 45.28 | 14.96 |
| kept | 15.99 | 5.32 | 41.56 | 14.68 |

A smaller margin than 48 bytes built tables that were then not kept; the delta's byte in the header
is still priced at 1 bit of the sample, 29 real bits: priced at 0, level 3 is 0.15 bytes per page
bigger.

Not measured: the three constants apart in the VM or on the phone; another own-table estimate that
needs no margin.

## The single level: none of level 3's parts makes `seqlz-2` better by the swap cost, +0.6% to +2.1% over eight sets of 4 KiB pages, not kept

Status: not kept, 2026-12-31. Now: level 2 has deltas since 1 Jan 2027, cheaper ones than level 3's of this entry ([XOR deltas at level 2](literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).

*seqlz gets one level in the end. Should it take level 3's deltas, its own literal table, or both? With `bytes² × (read + write)`, 4 KiB
pages, in the kernel VM, all five variants are worse than `seqlz-2` over eight sets of pages, in every boot: +0.63% to +2.11%, `seqlz-3` as it is
+0.82%. On phone pages `seqlz-3` is 3.6% better, on the PC's pages and the public ones 2.9% to 4.4% worse, because it takes 10% to 13% more time to
write there and saves only 2.4% of the bytes. `seqlz-2` as it is stays the best candidate. It has 2761 lines, level 3 adds 1117.* Code: not in the tree. `main` of 29b217f with
switches for the parts of `seqlz_code_own()` and `pick_delta()` in `src/seqlz_compress_literals.c`.

**Setup.** Kernel VM, `MODE=swap`, Linux 4405c18c95d2, gcc, Ryzen 9 7950X fixed at 3.6 GHz, 4 boots, 20 000 pages per set: the public sets tabs, search
and make of [swap-cost.md](../swap-cost.md#test-pages), the phones p3, p5 and phone-mi9t-2026-10-04, the PC's zram0 and zram0-2026-09-24. All variants in the same boot. The rule was
fixed before the run: a part goes in for 1.0% or more over the mean of the eight sets, better in every boot.

| variant | swap cost against `seqlz-2` | boots | bytes | read | write | phone (3) | PC (2) | public (3) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `seqlz-2` built again, the noise | -0.05% | -0.33 to +0.31 | 0 | -0.2% | +0.1% | -0.2% | 0.0% | +0.1% |
| `seqlz-3` | +0.82% | +0.44 to +1.25 | -4.3% | +5.1% | +12.9% | -3.6% | +4.4% | +2.9% |
| only deltas, where they save 48 bits of the sample | +1.49% | +1.33 to +1.69 | -2.0% | +1.7% | +7.7% | -1.8% | +3.7% | +3.3% |
| only the own table, where it saves 32 bytes | +0.63% | +0.43 to +0.88 | -1.5% | +1.3% | +5.1% | +0.3% | +1.0% | +0.8% |
| both, 32 bits and 32 bytes | +0.86% | +0.68 to +1.18 | -3.9% | +3.8% | +12.3% | -3.5% | +3.8% | +3.3% |
| both, 96 bits, 160 bytes, from 2000 literals | +2.11% | +1.90 to +2.34 | -1.9% | +0.9% | +9.1% | -0.4% | +4.1% | +3.3% |

`lz4` = 100: `seqlz-2` 54.9, `seqlz-3` 55.3. The strict variant is the worst: it still pays for the pricing on every page and uses the result less often. A choice
per set that costs nothing would take level 3 for tabs, p3 and p5 only, and gain 1.5% on the mean.

**16 KiB blocks, calculated.** The same variants with 16 KiB blocks, timed on the Mi 9T's cores without the kernel's part (writes on the A76, cold reads 2/3 A55 and
1/3 A76, 10 rounds), zsmalloc's bytes of two samples from the Mi 9T: aligned 16 KiB of a program's memory whose four 4 KiB pages were all in swap. The kernel's part of a
read and a write is the same for all variants, so the result depends on how large it is:

| variant | bytes, 4 / 16 KiB | codec's time in µs | 4 KiB: kernel 0, 5, 10, 20 µs | 16 KiB: kernel 0, 5, 10, 20 µs |
| --- | ---: | ---: | ---: | ---: |
| `seqlz-2` | 1 / 1 | 17.7 / 48.3 | 0 | 0 |
| `seqlz-1` | 1.066 / 1.057 | 15.6 / 42.2 | +0.2, +3.1, +5.0, +7.3% | -2.4, -1.1, 0.0, +1.8% |
| `seqlz-3` | 0.920 / 0.893 | 21.2 / 64.0 | +1.4, -2.3, -4.7, -7.5% | +5.6, +3.1, +1.1, -2.0% |
| only deltas | 0.955 / 0.950 | 19.5 / 56.1 | +0.7, -1.4, -2.7, -4.3% | +4.7, +3.3, +2.2, +0.4% |
| only the own table | 0.978 / 0.957 | 19.7 / 58.2 | +6.4, +4.0, +2.5, +0.7% | +10.4, +8.6, +7.2, +4.9% |
| both | 0.929 / 0.905 | 20.7 / 61.2 | +1.1, -2.2, -4.2, -6.7% | +3.7, +1.7, 0.0, -2.7% |

So with 4 KiB pages on that phone `seqlz-3` would be some percent better, with 16 KiB about equal or worse.

Not measured: 16 KiB pages in a kernel; app switching on the phone with these variants; a cheap test on the page before the pricing, which was
[tried for level 3](#six-more-encoder-changes-for-level-3-a-gate-before-the-pricing-more-inserts-a-second-lazy-step-seqlz_lazy_len-the-own-tables-estimate-8192-hash-slots-none-kept).
