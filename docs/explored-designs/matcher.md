# Explored designs: matcher

The entries of one area of the [catalog](../explored-designs.md#catalog). How to read and add them:
[explored-designs.md](../explored-designs.md).

## The matcher on an in-order core: 3.4% fewer compress cycles on the A55, same output, kept

Status: kept, 2026-10-03. Now: Load-ahead still in src/page_lz.h. Step back removed for levels 1 and 2 ("The matcher without its step back"); growing step and 4-byte hash not kept ("Memory for speed on the phone").

*`match_page()` loads one position ahead, the bytes it writes do not change.* By source line, with
`simpleperf` on the Mi 9T's little core and the phone's pages, `seqlz-fast-lit`'s compression went to
the positions without a match (46%, the hash included), extending matches in `count()` (24%), writing
the bitstream (18%) and coding the literals (10%). The loop over the positions is one chain: 8 bytes,
the 64 bit multiply of the hash, the table entry, the 4 bytes at the candidate, the compare. The A55
issues in order and waits at every link, at 0.91 instructions per cycle. Changes:

* The next position's 8 bytes, hash, table entry and the 4 bytes at its candidate are loaded while this
  one is compared. The entry is read after the position before was stored, as before.
* The 4 bytes to compare come from the 8 of the hash, the last offset is a negative index: 15 instead of
  17 instructions per position.
* The encoder masks the offset only for class 0: an offset of class 1 to 5 has no more bits than the
  class sends.

Every page's compressed length is the same as before for `seqlz-fast`, `seqlz-fast-lit` and `bytelz`, on
the 455 239 pages of the desktop dump and the 81 709 of the phone's. Per page in the compress loop on the
little core, `main` and this alternating, median of 5 runs: 42 349 [42 018, 43 290] instead of 43 841
[43 722, 45 211] cycles, 39 762 instead of 40 965 instructions; x86-64 16 148 instead of 16 489 user
cycles. In the harness, phone pages, median of 5 runs with `lz4`:

| core | compress p50 | compress p99 | against `lz4`, p50 / p99 |
| --- | --- | --- | --- |
| little, before | 19.56 µs | 63.5 µs | 1.57 / 1.86 times |
| little, after | 19.00 µs | 59.8 µs | 1.52 / 1.76 times |
| big, before | 7.50 µs | 20.0 µs | 1.37 / 1.43 times |
| big, after | 7.40 µs | 19.2 µs | 1.35 / 1.37 times |

Tried and not kept, all with the same output: the next table entry chosen by a compare instead of read
after the store, 9% more cycles, from more instructions; `count()` with 16 bytes per round, 1% more,
most matches end in its first 16 bytes. Two that change the output, measured for later: `lz4`'s growing
step without a match, 2.4% fewer cycles for 2.4 bytes more per page, and a hash of 4 bytes with a 32
bit multiply, 2.3% fewer cycles for 1.9% more memory.

## The matcher without its step back: writes 6.6% faster on the A76 and 1% to 2% in the VM, kept

Status: kept, 2026-10-15. Now: current for levels 1 and 2; level 3 keeps the step back ("Level 3, a lazy matcher").

*In `src/page_lz.h`, `seqlz_match_page()`.* After a hit the matcher no longer steps back while the
byte before `pos` is the byte before the candidate. On the Mi 9T's Cortex-A76, zram in its own kernel,
`seqlz-fast-lit` writes a page 0.8 µs faster, 6.6%, and 3% on the A55; in the kernel VM 1.0% to 2.3%.
Pages get between 1.6 bytes smaller and 3.7 bytes larger, reads stay the same. `seqlz-fast`, with raw
literals, loses more: up to 15 bytes per page, 1.3%, because a byte that is not in a match costs it a
whole byte.

**Why it was measured.** A profile of the write on the A76 (`simpleperf` in userspace, below): a
sequence costs about 59 cycles, 62% of a page, and a literal 6.7. The step back extends 2.4% of the
matches, by 1 or 2 bytes, 0.03 bytes per match on average. But it stands between choosing the
candidate and counting the match: `seqlz_match_len()` loads at `pos` and `m`, which the step can move,
so every match waits for two more loads and a compare. A step of at most 1 byte, as a select without a
loop, was as slow as the loop: the branch was not the cost, the wait was.

**Phone**, the Mi 9T, zram in its own kernel, `tools/zram-phone/run.sh` with `BUS=1`, the 19 775 pages
of p3, the dump the tables did not see, NDK r21e's clang 9 with the module's flags, two runs of 3 rounds
each, means in µs:

| | A76 write | A76 warm / cold read | A55 write | A55 warm / cold read |
| --- | --- | --- | --- | --- |
| `seqlz-fast-lit`, `main` | 12.77, 12.77 | 4.57 / 7.60, 4.50 / 7.85 | 33.99, 34.10 | 12.84 / 32.28, 12.94 / 32.26 |
| without the step back | 11.95, 11.93 | 4.59 / 8.49, 4.61 / 8.30 | 33.14, 33.09 | 12.89 / 32.43, 12.94 / 32.20 |

The decoder is the same code in both. Its cold reads on the A76 moved between 7.57 and 8.44 µs for
`main` alone in four runs that day, the placement of the code, see
[Less noise on the phone](measuring.md#less-noise-on-the-phone-one-codec-per-process-and-the-memorys-clocks-fixed).

**Kernel VM**, `tools/zram-vm/run.sh MODE=swap BOOTS=3`, Ryzen 9 7950X at 4.5 GHz, gcc 16.2.1, the
20 000-page samples, `main` as a variant in the same boots, means of 3 boots, bytes per page / write /
cold read in µs; boots of a codec differ by at most 0.13 µs:

| dump | `seqlz-fast-lit`, `main` | without the step back | `seqlz-fast`, `main` | without the step back |
| --- | --- | --- | --- | --- |
| p3 | 1039.1 / 6.75 / 3.84 | 1037.5 / 6.63 / 3.84 | 1109.8 / 6.24 / 3.53 | 1114.7 / 6.09 / 3.52 |
| p5 | 995.1 / 6.79 / 3.80 | 998.8 / 6.72 / 3.79 | 1050.0 / 6.30 / 3.56 | 1063.3 / 6.15 / 3.56 |
| 23rd September | 1029.7 / 7.32 / 3.92 | 1033.0 / 7.15 / 3.91 | 1118.4 / 6.79 / 3.70 | 1119.0 / 6.64 / 3.71 |
| 24th September | 1268.5 / 8.10 / 4.21 | 1268.5 / 8.01 / 4.22 | 1462.2 / 7.36 / 3.86 | 1477.6 / 7.13 / 3.85 |

With `r = 0.34`, `seqlz-fast-lit` without the step back is smaller and faster on p3, as small and
faster on the dump of 24th September, and has the lower score below 53 and 19 bytes per µs on p5 and
the dump of 23rd September. `seqlz-fast` trades 0.15 to 0.23 µs for 0.6 to 15.4 bytes, the lower
score below 4 to 89 bytes per µs. Above those rates `main` keeps the lower score.

**Userspace on the A76**, a static benchmark of `src/` with the module's compiler and flags, cpu7 at
2208 MHz, 5000 pages of p3, `simpleperf stat` per page written:

| | cycles | instructions | branch misses |
| --- | --- | --- | --- |
| `main` | 16 169 | 35 402 | 218 |
| without the step back | 14 503 | 32 422 | 182 |

A fit of the cycles of 4000 pages to their sequences and literals ($R^2$ 0.996) gives 58.5 cycles per
sequence for `main` and 52.3 without the step back. Of those 52, encoding the token, offset and
lengths takes about 10, the literals' copy below 1, and the rest is the matcher: the miss of the branch
that leaves the loop over positions without a match, and the loads after it.

**Also measured on the A76, not kept.** Userspace as above, write time against `main`'s 9876 ns,
bytes per page from the compressed lengths of p3 (`main` 843.5):

| variant | write | bytes | why not |
| --- | --- | --- | --- |
| one byte back at most, a select | +0.6% | 844.0 | the wait stays |
| every second position looked up, both inserted | -0.9% | 856.0 | reads 4.9% slower |
| `lz4`'s growing step after 16 / 64 misses | +4.4% / +6.4% | 848.8 / 844.3 | more state in the loop, as in [The matcher without its step](#the-matcher-without-its-step-writes-1-to-3-faster-kept) |
| no repeated offset in the loop without a match | -11.2% | 880.9 | 4.4% larger |
| a table of 2048 slots, on top of no step back | -0.8% | 848.4 | 2.1 bytes for 0.8% |
| no insert after a match, on top of no step back and the pointer below | -0.8% | 862.1 | 1.9% larger |
| two positions per step, chosen with selects | -4.7% | 846.3 | slower than no step back alone, -8.9% |
| the loop without a match written twice, the bound check in its branch | +3.3% on top | 846.3 | clang 9 splits the branch again |
| the position as a pointer instead of an index | -1.3% on top | 846.3 | small, and depends on the compiler |

NDK r30's clang 21 instead of clang 9 writes 2.2% faster and reads 5% faster by itself; the gain of no
step back is the same with both.

## Memory for speed on the phone: no trade worth it, not kept

Status: not kept, 2026-10-03. Now: lz4's growing step retried on the A76 in "The matcher without its step back": write +4.4% / +6.4%, not kept.

*Three changes to the matcher that cost memory, measured by the score of `plan.md` §1.1 on the Mi 9T.*
After PR #61 and #62 the matcher and the decoder had no cheap instructions left on the little core, so
the next question was what memory buys. Each variant was a compile time switch in `match_page()`:

* **step**: `lz4`'s growing step without a match, `1 + (pos - anchor) >> 6`, see "The matcher without
  its step" for why it was removed on x86-64.
* **hash4**: a hash of 4 bytes with a 32 bit multiply, `lz4`'s, instead of 5 bytes with a 64 bit one.
* **both**.

Bytes per page, `seqlz-fast` / `seqlz-fast-lit`:

| variant | phone pages | desktop pages |
| --- | --- | --- |
| `main` | 749.8 / 714.0 | 1084.3 / 993.1 |
| step | 752.4 / 716.4 | 1088.9 / 995.5 |
| hash4 | 758.2 / 731.9 | 1084.0 / 1010.9 |
| both | 759.9 / 732.8 | 1085.7 / 1012.2 |

Time per page written, `write + 0.34 * cold read`, from `seqlz-score`, phone pages, 20 000 of them,
median of 3 runs, clock fixed; `lz4` needs 1059.3 bytes and 15.90 / 7.09 µs:

| variant | `seqlz-fast-lit`, little core | big core | `seqlz-fast`, little core | big core |
| --- | --- | --- | --- | --- |
| `main` | 23.92 µs | 8.32 µs | 21.40 µs | 8.11 µs |
| step | 23.63 µs | 8.44 µs | 21.11 µs | 8.25 µs |
| hash4 | 23.51 µs | 8.38 µs | 21.35 µs | 8.42 µs |
| both | 22.93 µs | 8.65 µs | 20.69 µs | 8.73 µs |

The best one, both together, saves 1.0 µs per page written on the little core, 4%, for 2.7% more memory,
and is slower on the big core, as every variant is. The clearer trade is one that exists already:
`seqlz-fast`, without coded literals, needs 2.5 µs less on the little core for 5% more memory. On the big
core `seqlz-fast-lit` takes 1.17 times `lz4`'s time per page written, on the little core 1.50 times:
what is left there is the format, the Huffman coded sequences, two candidates per position, and the
literal coding.

## The matcher's table with the bytes, its loop in assembly on arm64: 9% fewer compress cycles on the A55, not kept

Status: not kept, 2026-10-04. Now: current; inline assembly still ruled out.

*With its loop over the positions in assembly, `seqlz-fast` compressed with 9% fewer cycles on the Mi
9T's little core, and in the phone's kernel its slowest writes were as fast as `lz4`'s. In C, which the
codec has to stay, the same design gains 2.5% in the harness and nothing in the phone's kernel.* The
assembly version is on the branch `seqlz-matcher-asm`. Its changes in `match_page()`:

* A table entry has 8 bytes: the position, the generation of the page and the 4 bytes at the position.
  2048 slots, 16 KiB, `lz4`'s size, instead of 4096 slots of 2 bytes. A candidate is compared with its
  entry, without a load from the page, and the generation, counted up per page, replaces clearing the
  table for every page: an entry of an earlier page never matches, the table is cleared when the count
  wraps after 2^20 pages.
* On arm64 the loop over the positions without a match is inline assembly, two positions per round,
  each with its own registers, so nothing is moved for the next position. It finds the same matches as
  the C loop: the sequences of all 20 000 pages of the second phone dump's sample hash the same on the
  phone, with and without the assembly, and on x86-64.
* The search stops 9 bytes before the end of the page instead of 8: the assembly reads the 8 bytes two
  positions on, and with 8 its last round read one byte behind the page. A test compresses a page that
  ends where the memory ends; with 8 it crashes on the phone.

**Why.** By instruction with `simpleperf` on the little core, the second dump's sample, the compress
loop: the positions without a match took 41% of the cycles, `count()` 24%, writing the sequence 18%,
the backward extension and the restart after a match 6% each. As clang 21 compiles the C, a position
is one chain: 8 bytes, the 64 bit multiply of the hash, the table entry, the 4 bytes at the candidate,
the compare, about 18 cycles for 16 instructions. `lz4`'s loop is the same chain with 15 instructions;
it visits fewer positions. A page of the sample has 163 sequences and 643 literals, so a run without a
match is 4 positions long on average, and a pipeline that has to be filled again after every match
costs more than it saves.

Cycles and instructions per page in the compress loop on the little core, `simpleperf stat` of 6
passes minus 1, median of 3, with the harness's two clock reads per page:

| variant | same matches | cycles | instructions |
| --- | --- | --- | --- |
| `main` | | 42 000 | 37 560 |
| C: hash 3, entry 2, bytes 1 position ahead | yes | 45 300 | 48 300 |
| C: two positions per step | yes | 40 300 | 38 200 |
| C: the same, one branch, next bytes loaded ahead | yes | 42 600 | 41 100 |
| C: entries with bytes and generation, median of 5 | no | 40 650 | 40 090 |
| the same, next entry read before the store, fixed by a compare | no | 43 700 | 42 200 |
| the same, bytes 2 and hash 1 position ahead | no | 44 900 | 45 300 |
| the same, two positions per round as in the assembly | no | 41 800 | 42 200 |
| the same, the test at the end of the step | no | 43 800 | 48 800 |
| the same, hash and next bytes pinned with an empty `asm` | no | 40 300 | 44 600 |
| assembly, today's table | yes | 39 700 | 38 700 |
| assembly, entries with bytes and generation | no | 38 700 | 41 300 |
| the same, two positions per round | no | 38 000 | 39 500 |
| the same, the search stops 1 position earlier, median of 5 | no | 38 300 | 39 200 |

clang turned each C version that loads ahead back into the chain: it moves the next position's hash
and entry behind the branch, where only the path without a match uses them, or across the loop's edge
into the next step. With the test at the end of the step it read the entry in the next step and
computed the hash there again. `-mtune=cortex-a55` did not change that, 41 700 cycles for `main`. The
big core: the assembly 18 150 and the C with the new entries 18 380 instead of 18 800 cycles.

In the harness, the second dump's sample, `main` and the other build alternating, 3 rounds per core,
each run with `lz4`, Δ against `lz4` in ns with the smallest and largest of the 3, and the mean time to
compress a page:

| core | | `main` | C, new entries | assembly |
| --- | --- | --- | --- | --- |
| little | Δ compress p50 | 5463 [5460, 5480] | 5192 [5129, 5219] | 4143 [4132, 4184] |
| little | Δ compress p99 | 11 962 [11 882, 11 971] | 10 846 [10 552, 10 861] | 7969 [7949, 7975] |
| little | mean, `lz4` 15.5 µs | 21.17 µs | 20.65 µs | 19.16 µs |
| big | Δ compress p50 | 1300 [1291, 1310] | 961 [949, 965] | 762 [751, 785] |
| big | Δ compress p99 | 1915 [1913, 1916] | 1186 [1179, 1221] | 782 [723, 789] |
| big | mean, `lz4` 6.8 µs | 7.92 µs | 7.62 µs | 7.37 µs |

In the phone's own kernel, the setup of the section on it, 19 752 pages of the second dump, all four in
one run, write p50 / p99 / mean in µs:

| core | `lz4` | `main` | C, new entries | assembly |
| --- | --- | --- | --- | --- |
| little | 24.4 / 53.4 / 25.0 | 29.7 / 58.9 / 30.0 | 30.2 / 60.2 / 30.4 | 28.3 / 53.0 / 28.0 |
| big | 9.6 / 18.5 / 9.5 | 11.1 / 20.6 / 10.8 | 11.1 / 20.4 / 10.7 | 10.7 / 19.7 / 10.3 |

The modules are built with the phone kernel's compiler, clang 9 from NDK r21e, and with it the C
version gains nothing. `seqlz.o` of the assembly version built with clang 21 instead, the rest of the
module unchanged, writes 0.3 to 0.4 µs faster and reads warm 0.1 to 0.2 µs faster; cold reads do not
change.

The costs of the new entries, also in C: 723.15 instead of 721.88 bytes per page on the first dump,
917.77 instead of 915.82 on the second, from the smaller table; 16 392 instead of 8192 bytes of work
memory per CPU, `lz4` has 16 416; on x86-64 1.4% more cycles, 15 962 instead of 15 749 per page. For
2.5% on the little core in the harness and nothing in the kernel, the C version is not worth these.

**Tried and not kept**, all on the little core with the assembly: `count()` with 16 bytes per round for
long matches, 38 400 cycles against 38 000; the next position's table entry and bytes loaded before the
sequence is written, so that writing it fills their time, 40 100.

Two more for the C matcher of `main`, on the little core:

* **A growing step only after 512 positions without a match**, so that it hits mostly the pages zram
  stores raw: every position up to there in the loop of `main`, then a second loop with a step of
  `1 + (pos - start) >> 5`. 0.1% more bytes, 0.03% from 1024 on; the same cycles per page, and p99 49.6
  instead of 47.5 µs, because the second loop has the whole chain at every position it tries.
* **No clearing of the table for a page.** A position of an earlier page is a correct candidate too,
  because its 4 bytes are compared in the current page, as long as it is before the current position;
  one compare per position instead of 8 KiB of stores. 0.05% more bytes, and twice the time, 44.4 instead
  of 21.5 µs per page, 41% of the cycles at the store into the table. Why is not clear.

## Ratio from the parse and the tables on phone pages, measured offline, not built

Status: not built, 2026-10-04. Now: Lazy step built into level 3 ("Level 3, a lazy matcher"); tables later trained on phone sessions ("The tables trained on phone sessions").

*Six ideas for `seqlz-fast`'s memory on phone pages, each measured with the format as it is, none
worth its cost.* Bytes per page on the 20 000 page samples of the two phone dumps, pages zram stores
raw counted as 4096; `main` needs 916.8 on the second dump and 724.2 on the first.

Where the bytes go first, on the second dump's sample: 4.2% of the pages are stored raw, 172 of the
928 bytes per page; of the rest, 486 bytes per page are literals and 267 the sequences, 13.3 bits per
sequence. The literals are the largest part, and coding them order 0 takes only about 10% off.

| idea | second dump | first dump | why not |
| --- | --- | --- | --- |
| lazy, a longer match one position on wins, 1 step | 907.5 | 716.9 | -1.0%, one more lookup and `count()` per sequence |
| lazy, 2 steps | 907.5 | 717.0 | no better than 1 |
| lazy, 1 step, offset priced 4 bits lower | 905.8 | 714.7 | -1.2% |
| a fixed step of 2 without a match | 961.9 | 757.4 | +4.9%, misses most matches of 4 and 5 bytes |
| the last offset only checked up to 16 positions after a match | 919.3 | 724.6 | +0.3%, for one load less per position |
| the last offset not checked | 950.8 | 754.1 | +3.7% |

* **Literals as the difference to the byte at the last offset**, as LZMA codes a literal after a
  match: order 0 per page 6.01 bits per literal, the same as the bytes themselves, on the second dump,
  5.80 instead of 5.97 on the first. Arrays of records with a counter in them look like they would gain,
  the average does not.
* **Repeats of 2 and 3 bytes at the last offset**, below the 4 bytes of a match: 19.7% of the literals
  equal the byte at the last offset, in runs of 3 bytes 12.4 times per page, of 2 bytes 15.2 times. A
  match of 3 costs a token and a split of the literal run; worth about 10 bits each, 1.5% of the page,
  for 8% more sequences, which both directions pay for.
* **Code tables trained on phone pages** instead of the development machine's resident pages, full
  dumps: trained on the second dump, the first needs 719.85 instead of 721.88 bytes; trained on the
  first, the second needs 915.51 instead of 915.82. On their own training dump they gain 0.3% to 0.6%.
  The tables from the desktop fit phone pages.

## The matcher without its step against the other codecs: 0.02 to 0.05 us per page less

Status: measurement, 2026-09-30. Now: Decision in "The matcher without its step: writes 1% to 3% faster, kept". Literals in the page reverted, see "16 KiB pages, tuned".

The matcher without its step in one boot per dump with `lz4`, `lzo-rle` and `zstd` 3, twice, against
`main`'s `seqlz-fast-lit` in two boots of its own. Kernel VM, 20 000 pages per dump, CPU 2 at a
fixed 4.5 GHz, `r = 0.34`, means, times in us, first dump / second dump, the two boots separated by
a comma:

![seqlz-fast-lit with the matcher without its step against the other codecs](../plots/codecs-matcher.svg)

| | bytes per page | write | cold read | us per page written | write p99, ns |
| --- | --- | --- | --- | --- | --- |
| `lz4` | 1450.4 / 1754.5 | 5.26, 5.26 / 5.75, 5.73 | 2.53, 2.57 / 2.54, 2.54 | 6.12, 6.13 / 6.61, 6.59 | |
| `lzo-rle` | 1361.1 / 1678.5 | 5.06, 5.08 / 5.66, 5.64 | 2.79, 2.75 / 2.86, 2.84 | 6.01, 6.02 / 6.63, 6.60 | |
| `seqlz-fast-lit`, `main` | 1035.5 / 1324.0 | 6.70, 6.69 / 7.43, 7.40 | 2.98, 2.98 / 3.12, 3.13 | 7.71, 7.71 / 8.49, 8.46 | 12 260, 12 220 / 12 341, 12 289 |
| without the step | 1038.7 / 1321.6 | 6.65, 6.63 / 7.39, 7.35 | 2.98, 2.97 / 3.17, 3.17 | 7.67, 7.64 / 8.47, 8.43 | 11 720, 11 580 / 11 909, 11 690 |
| `zstd` 3 | 1012.3 / 1197.5 | 13.28, 13.39 / 14.36, 14.36 | 5.26, 5.29 / 5.51, 5.51 | 15.07, 15.19 / 16.23, 16.24 | |

With all four codecs in a boot the writes gain 0.05 us, less than the 0.21 and 0.25 us of the boots
with `lzo-rle` and `seqlz-lit` alone, and write p99 4% to 5%. `lzo-rle` writes 0.05 to 0.07 us
slower in these boots than in `main`'s, which have only it and `seqlz-lit`, so part of the
difference is the mix of codecs in a boot. Per page written it is 0.02 to 0.05 us less, for 3.2
bytes more and 2.4 bytes less per page: small, always in the same direction, and the matcher has
less code.

**With the literals in the page as well**, in one boot per dump with the other codecs, the two
changes cancelled out: writes 6.63 and 7.37 us against 6.70 and 7.43, cold reads 3.12 and 3.34 us
against 2.98 and 3.12, 7.69 against 7.71 and 8.51 against 8.49 us per page written. That is why the
literals in the page were reverted, see "16 KiB pages, tuned".
## The matcher without its step: writes 1% to 3% faster, kept

Status: kept, 2026-09-30. Now: Lazy step built later as level 3, seqlz_lazy() in src/page_lz.h ("Level 3, a lazy matcher and a literal table of the page's own").

*In `src/page_lz.h`, `match_page()`, for `seqlz` and `bytelz`.* The matcher now tries every
position. Before, like `lz4`'s acceleration, the step to the next position grew with the literals
since the last match, `1 + (pos - anchor) >> 6`, so incompressible pages went by fast. Without it
the pages that compress are 5% faster to write, and in the kernel VM `seqlz-fast-lit` writes 0.21
and 0.25 us faster per page, 3%, at 3.2 bytes more and 2.4 bytes less per page, in boots with
`lzo-rle` and `seqlz-lit` alone; in boots with all four codecs 0.05 us, see the section above. Cold
reads stay the same. The price is the pages that zram stores raw: they take 2.3 us longer each, the
whole page is searched.

![The matcher variants against main](../plots/matcher-no-step.svg)

**Kernel VM**, 20 000 pages per dump, CPU 2 at a fixed 4.5 GHz, `main` and the change in 2 boots
each, `r = 0.34`, means over the pages, times in us, first dump / second dump:

| | bytes per page | write | cold read | us per page written | write p99 |
| --- | --- | --- | --- | --- | --- |
| `seqlz-fast-lit`, `main` | 1035.5 / 1324.0 | 6.68, 6.69 / 7.42, 7.44 | 2.97, 2.94 / 3.18, 3.14 | 7.69 / 8.50 | 12 200 / 12 400 ns |
| without the step | 1038.7 / 1321.6 | 6.47, 6.48 / 7.19, 7.19 | 2.95, 2.94 / 3.12, 3.14 | 7.48 / 8.25 | 11 330 / 11 460 ns |

Boots of the same code differ by at most 0.02 us, `lzo-rle` in all 8 boots by 0.03. Against `lz4`'s
write p99 from older boots, 9240 and 9600 ns, write p99 goes from 1.32 and 1.29 times to 1.23 and
1.19. In the model the first dump gets 2.0 bytes smaller; in the kernel zsmalloc needs 3.2 bytes
more for it, within the 16 byte steps of its classes.

**Why it is faster.** Not because of the positions it visits: starting the step after 1024 literals
instead of 64 visits the same positions on almost every page and writes the same bytes as no step,
but is slower than `main`. The step needs `anchor` in the loop for positions without a match, and
the matcher's loop has no register to spare; without it the loop runs more instructions in fewer
cycles. A step behind a branch that only starts after 64 literals (`__builtin_expect`), the same
positions as `main`, was as slow as `main` too. Compress loop over 20 000 pages, the median of 5
runs per page, the mean over the pages, page and output cold, first dump / second dump:

| step after | bytes per page | mean compress | p99 | pages stored raw: mean / max |
| --- | --- | --- | --- | --- |
| 64 literals (`main`) | 995.0 / 1291.7 | 5126 / 5820 ns | 10 390 / 10 500 ns | 2275 / 9340, 2232 / 8220 ns |
| 128 | 993.7 / 1289.2 | 5155 / 5853 ns | 10 520 / 10 570 ns | 2619 / 14 030, 2501 / 8480 ns |
| 256 | 993.3 / 1288.3 | 5200 / 5906 ns | 10 530 / 10 570 ns | 3070 / 8150, 2971 / 8540 ns |
| 1024 | 993.0 / 1287.9 | 5230 / 5982 ns | 10 530 / 10 620 ns | 4660 / 8470, 4507 / 8480 ns |
| never (kept) | 993.0 / 1287.9 | 4933 / 5580 ns | 9530 / 9730 ns | 4951 / 7980, 4927 / 7380 ns |

In cycles per page (`perf stat`, loops over 2000 pages, the median of 5 processes), compressing
takes 22 932 instead of 23 979 and 25 561 instead of 26 719, with 1170 and 2840 more instructions;
the matcher alone (`seqlz-fast`, first dump) 20 073 instead of 21 035. Decoding the new sequences
takes 8669 instead of 8521 and 9523 instead of 9310 cycles, with 70 more instructions per page; in
the kernel the cold reads show no difference. `bytelz` uses the same matcher and was not measured
again.

**Four more ideas for the matcher, measured, not kept:**

* **Offset 8 as a third candidate**, next to the last offset and the table, in the same branch:
  994.8 / 1291.4 / 1279.8 bytes per page on the three dumps against 995.0 / 1291.7 / 1279.8, 300 and
  500 cycles more. The table already finds these matches.
* **The longer of the two candidates** where the last offset and the table both hit at different
  places, instead of always the last offset: 969.4 / 1259.7 bytes per page against 968.4 / 1258.8,
  offline on 20 000 pages of the first two dumps; only if the table's match is longer by more than 2
  bytes 968.1 / 1258.2, by more than 8, 16 or 32 bytes 968.3 / 1258.5 to 1258.7. Per page both hit
  at different places 23.5 / 20.8 times, the table's match is longer in 2.6 / 3.2 of them, longer by
  more than 8 bytes in 0.45 / 0.61, and a match of 96 bytes or more from the table against 8 or
  fewer from the last offset comes once in 70 / 125 pages. Where it does, the greedy matcher finds
  the rest right behind the short match, for one more sequence, and the last offset's 0 bits make up
  for most of that. Cycles not measured, it needs a second `count()`.
* **A minimum length for the table's matches**, shorter ones stay literals and the search goes on at
  the next position; matches at the last offset as before. Offline, 20 000 pages of the first two
  dumps, 968.4 / 1258.8 bytes per page today: at least 5 bytes 968.0 / 1258.6, 6 bytes 984.3 /
  1272.9, 8 bytes 1118.6 / 1367.7. Only for offsets from 256 on that are no multiple of 8, class 3:
  at least 6 bytes 968.9 / 1256.9, 8 bytes 972.2 / 1262.5. Even a match of 5 bytes at a 12-bit
  offset, about 21 bits, is cheaper than its 5 literals, about 35, and a byte later there is rarely
  a longer one.
* **The start of each match into the table**, as `zstd`'s fast mode does, next to the position 2
  before its end: 995.2 / 1288.6 / 1276.4 bytes per page for 600 and 500 cycles more, 29 bytes per
  us on the second dump and nothing on the first.

`seqlz-hc-lit` 3, `lz4hc`'s matches, needs 959.9 / 1226.2 / 1188.1 bytes per page for 77 786 and 87
491 cycles: the rest of the gap to it is the search for older and longer matches, which the entries
above already priced (2 positions per hash, hash chains, lazy matching).

Tests: a page with a match of 8 bytes at offset 20 and, 600 to 615 bytes later, a repeat of exactly
4 bytes at the same offset, which only the check of the last offset finds and only at its first
byte. Mutation, caught: the step back in (the repeat is lost at p = 600).
## The matcher's hash with a 40-bit mask and a 64-bit multiplier: better avalanche, 0.01% to 0.02% more memory, not kept

Status: not kept, 2026-10-28. Now: current.

*`seqlz_hash5()` is zstd's hash of 5 bytes, `((v << 24) * 889523592379) >> 52` for 4 KiB pages. That is
bits 28 to 39 of the low 40 bits of `v` times a 40-bit prime: a product's bit k depends only on the bits
0 to k of its factors, so the input bits 28 to 39 reach only the hash bits at and above their place, bit
39 only the top one. `((v & 0xffffffffff) * 0x9e3779b97f4a7c15) >> 52` takes the hash from bits 52 to 63,
which every input bit reaches; `0x9e3779b97f4a7c15` is 2^64 divided by the golden ratio. With single bit
flips the mixing gets better, mean |p − 0.5| 0.277 against 0.258, but on the ten samples the pages get
0.01% to 0.02% larger at every level. The mask with zstd's 40-bit prime mixes worse than now: its low
input bits reach the hash bits only through carries. Not kept: no fewer bytes; the hash's spread is not
what limits the matcher, a table of half the slots cost 2.7 bytes per page
([5. The matcher's hash](phones.md#5-the-matchers-hash-5-bytes-into-4096-slots-stays)). Not timed.* Code:
`seqlz_hash5()` in `src/seqlz_match.h`; the variant was not committed.

**Mixing.** 200 000 random 40-bit inputs, each of the 40 bits flipped, how often each of the 12 hash
bits flips (0.5 is ideal), x86-64, gcc 16.2.1 `-O2`:

| hash | mean \|p − 0.5\| | weakest input byte | input/hash bit pairs that never flip |
| --- | ---: | --- | ---: |
| `(v << 24) * 889523592379`, now | 0.277 | byte 4, 0.404 | 66 of 480 |
| `(v & 0xffffffffff) * 889523592379` | 0.340 | byte 0, 0.499 | 24 of 480 |
| `(v & 0xffffffffff) * 0x9e3779b97f4a7c15` | 0.258 | byte 3, 0.302 | 0 of 480 |

**Memory.** `seqlz-bench-interleaved --no-timing --codecs seqlz-1,seqlz-2,seqlz-3` on the ten 20 000-page
samples, Release builds of main at `842f337` and of the variant, gcc 16.2.1. Column `cost` of the sizes
(the bench's zsmalloc model) and compressed bytes, mean per page over the ten samples:

| level | cost, now | cost, variant | bytes, now | bytes, variant |
| --- | ---: | ---: | ---: | ---: |
| `seqlz-1` | 1074.3 | 1074.5 (+0.02%) | 1046.1 | 1046.2 (+0.01%) |
| `seqlz-2` | 984.5 | 984.6 (+0.02%) | 958.8 | 958.9 (+0.01%) |
| `seqlz-3` | 894.2 | 894.2 (+0.01%) | 870.4 | 870.5 (+0.01%) |

Per sample the cost moved by −0.1 to +0.5 bytes, +0.0 or more on 27 of the 30 rows.

Not measured: the time to write a page. The variant has the same multiply; on x86-64 an `and` with a
40-bit constant instead of a `shl`, on arm64 one `and` with a bitmask immediate. Without fewer bytes, a
time would not change the verdict.

## One copy of the repeat offset in the matcher and the encoder: 2% to 3% faster with gcc on x86-64, 1.4% slower writes on the Mi 9T, not kept

Status: not kept, 2026-10-31. Now: current.

*`seqlz_match_block()` keeps the repeat offset as `last` and as `back` (= -`last`), and `encode_seq()`
as `e->last`, which equals the matcher's `last` before each update. Can the matcher do with fewer? Without
`back` or without its `last`, gcc on x86-64 runs 2.3% to 4.6% more instructions at levels 1 and 2 for no
fewer cycles: it uses both, `back` saves the subtraction in the load of the repeat candidate, `last` the
negation where the offset itself is needed. With the matcher reading `e->last` instead of a `last` of its
own, the instructions grow by 2.7% to 3.2% and the cycles fall by 1.7% to 3.4% at levels 1 and 2, in
three runs. On the Mi 9T, two copies of each side, level 2 writes 0.17 µs slower on the A76 (+1.4%),
where the two copies of `main` differ by 0.02, and 0.20 µs on the A55, within its 0.28; level 3 and the
reads the same. As with `cand = 0`, the phone's clang 9 got the matcher's registers otherwise than gcc
on x86-64. Not kept, and the kernel VM not run for it.* Code: `seqlz_match_block()` in
`src/seqlz_match.h`; for the last variant also `struct find_recorder` in `src/seqlz_harness.c`, which
then keeps a `last` as the encoder does; not committed; issue #292.

**x86-64**, user space, `seqlz-worst --level N count` on the ten samples of 20 000 pages, gcc 16.2.1,
Ryzen 9 7950X, CPU 2 at a fixed 4.5 GHz, boost off, compression per page against `main` (`06be315`),
the same bytes for all:

| variant | level 1 instructions / cycles | level 2 | level 3 |
| --- | --- | --- | --- |
| `main` | 53 417 / 17 314 | 62 128 / 19 461 | 96 542 / 32 570 |
| without `back` | +2.70% / +1.24% | +2.32% / +3.20% | +0.71% / +2.19% |
| without the matcher's `last` | +4.57% / +0.26% | +3.93% / +1.97% | +0.80% / +3.19% |
| the matcher reads `e->last` | +3.17% / -3.43% | +2.73% / -2.53% | +0.67% / +1.20% |

Again on p3 and the desktop sample of 23rd September, twice: the last variant 2.6% and 2.8% fewer cycles
at level 1, 2.8% and 1.7% at level 2.

**The Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, 4 rounds, 20 000 pages of the second
phone dump, NDK r21e's clang 9, `main` as `a` and `a2`, the matcher reading `e->last` as `b` and `b2`;
write / warm read / cold read in µs:

| | A55, level 2 | A76, level 2 | A55, level 3 | A76, level 3 |
| --- | --- | --- | --- | --- |
| `a` | 31.93 / 13.30 / 32.32 | 11.80 / 4.68 / 7.97 | 48.30 / 15.70 / 38.70 | 18.36 / 5.70 / 9.62 |
| `a2` | 31.65 / 13.09 / 32.56 | 11.78 / 4.67 / 7.71 | 48.52 / 15.58 / 37.73 | 18.47 / 5.78 / 9.43 |
| `b` | 32.02 / 13.19 / 32.37 | 11.96 / 4.69 / 8.35 | 48.50 / 15.59 / 37.57 | 18.38 / 5.76 / 9.96 |
| `b2` | 31.96 / 13.14 / 32.58 | 11.96 / 4.64 / 8.00 | 48.47 / 15.54 / 37.46 | 18.32 / 5.74 / 9.68 |

`tools/samecode/samecode.sh` finds `compress_own()` and `seqlz_compress()` different on x86-64 with gcc
and clang and on arm64.

Not measured: the kernel VM; the encoder taking the previous offset as an argument instead of
`e->last`, which changes `encode_seq()` for the harness and the book's step-through too.

## Level 3 toward zstd 3 on the desktop dumps: a second hash table, hash chains, more repeat offsets, rules for the candidates, at most 0.9 bytes per page per 1000 instructions, not kept

Status: not kept, 2026-12-20. Now: current.

*Level 3 stores less than `zstd` 3 on the mean of the ten samples (899.4 zsmalloc bytes per page
against 936.1) but more on two desktop dumps: `zram0-2026-09-24` 1170.0 against 1163.0, and
`zram0-2026-09-28` 1150.0 against 1118.0 (+2.9%). Does a better matcher close that? A swarm of agents
on 20 Dec tried twelve ideas on the parse at level 3, against `main` at `101ed6c`. None buys bytes at
level 3's own rate against level 2, 2.85 bytes per page per 1000 arm64 W (`compress + 0.73 *
decode`, the W below; 865.46 against 945.80 compressed bytes for W 85 832 against 57 660): the best, rule B (the lazy step compares `8 * len` minus the
offset's bits instead of lengths), gives -1.17 bytes for +1329 W, 0.88 per 1000. A second hash table of
8-byte hashes as in `zstd`'s `dfast` gives -1.78 bytes for +14 019 W and 4 KiB per CPU; hash chains of
2 to 4 -1.3 to -2.3 bytes for +4250 to +9247 W and 8 KiB. Not kept: the matcher is not where the
desktop bytes are. Coding `zstd` 3's own parse of the compressible pages of `zram0-2026-09-28` in
seqlz's format takes 488 sequence bytes per page against `zstd`'s 443, and seqlz's parse is 12.5 bytes
cheaper than `zstd`'s under seqlz's prices; the gap is in how the sequences are coded, which the
[offset buckets](format.md#offsets-as-a-bucket-code-and-raw-bits-8-bytes-per-page-less-at-levels-2-and-3-level-3s-reads-19-slower-on-the-mi-9ts-a76-not-kept)
and the [four token tables](format.md#four-token-tables-one-per-block-level-3-98-bytes-per-page-less-the-same-time-on-the-mi-9ts-a76-44-more-on-its-a55-not-pursued)
go after.* Code: patches of `seqlz_match.h`, `seqlz_compress_literals.c`, `seqlz_decompress.c` in the
swarm's scratch copies, not committed.

**Setup.** Bytes: compressed bytes per page (a raw page 4096), level 3, mean of the ten samples,
`seqlz-worst count`. W: arm64 instructions per page as in the [four kept
changes](level3.md#four-level-3-changes-from-arm64-instruction-counts-054-bytes-per-page-less-09-less-time-per-page-on-the-mi-9ts-a76-and-20-on-its-a55-kept),
500 pages. `main` level 3: 865.46 bytes, W 85 832. "Measured" = the coordinator built the patch again
and got the same numbers; "agent" = the agent's numbers only.

| idea | bytes | W | bytes per 1000 W | work memory | |
| --- | ---: | ---: | ---: | ---: | --- |
| second hash table, 8-byte hash, 2048 slots (`zstd`'s `dfast`); desktop -3.6 and -5.9 | -1.78 | +14 019 | 0.13 | +4 KiB | measured |
| the same in the main loop only, 1024 or 4096 slots, a 6-byte hash | no better | | | | agent |
| hash chain of 2 / 3 / 4 in the lazy step, `prev[4096]` | -1.29 / -1.93 / -2.32 | +4250 / +7430 / +9247 | 0.30 / 0.26 / 0.25 | +8 KiB | agent |
| a second and third repeat offset as a third candidate | -1.9 | +10 233 | 0.19 | | agent |
| the same, the bound of the format change, entropy model | -2.2 / -3.1 | | | | agent |
| a 4-byte hash everywhere | +13.49 | | | | agent |
| drop a 4-byte match at an offset that costs bits | -0.23 | +1322 | 0.17 | | agent |
| a second table of 4-byte hashes in the lazy step | -0.29 | +8541 | 0.03 | +8 KiB | agent |
| rule A: both candidates hit, take the one that saves more | -0.41 | +2519 | 0.16 | | agent |
| rule B: the lazy step compares `8 * len` minus the offset's bits | -1.17 | +1329 | 0.88 | | measured |
| rule B without its filter | -2.09 | +5435 | 0.38 | | agent |
| rule B with a tolerance in the main loop | -2.67 | +6981 | 0.38 | | agent |
| rule C: skip a 4-byte match at a 12-bit offset | -0.23 | +1278 | 0.18 | | agent |
| the offset class by token code plus offset bits where the token escapes | -0.29 | +1660 | 0.17 | | agent |
| catch-up: shorten a match by up to 16 so the next starts earlier | +1.78 | +7791 | | | measured |
| keep the short match, the longer one from its end | +5.46 | | | | measured |
| no lazy step at the repeated offset only for matches of 5 or more | +0.07 | +489 | | | agent |
| no lazy step for table matches of 12 to 19 | +1.71 | -410 | 4.2 given back | | agent |
| `seqlz_lazy()` without its test of the repeated offset | same | +378 | | | agent |
| token and length tables trained on level 3's parse, not level 2's | -0.8 | | | | agent |

Level 3's own table and deltas, the constants of 20 Dec apart, from 512 / 32 / 11 to 1280 / 80 / 29
(`OWN_LITERALS_MIN`, `OWN_EST_SAVES_MIN`, `DELTA_STEP`), agent: 1280 literals +6.01 bytes for -4089 W,
the estimate at 80 +2.48 for -1905 W, every 29th +2.05 for -2045 W, each 1.0 to 1.5 bytes per 1000 W.
All three back to 512 / 32 / 11 -9.1 bytes for +7138 W (1.28 per 1000), under the 2.85 of level 3; the
estimate gate removed -1.18 bytes for +1730 W. Deltas only at a distance of 8 or more (no `DELTA_4`),
in the encoder alone: +4.25 bytes for -1129 W, 3.8 given back per 1000 W; also without the delta to
the last offset below 8: +16.9 for -3593 W, 4.7 per 1000. The decoder's bit reader `always_inline`:
levels 1 and 2 decode +380 instructions. The decode loop with fewer live registers: level 3 decode
-307, levels 1 and 2 +53, not applied.

Where an optimal parse gains, a DP with level 3's candidates only (chain 1), every 10th page, agent:
-12.85 bytes per page on p3, -28.36 on `zram0-2026-09-28`. The model splits that into the DP taking
the repeated offset where level 3 does not (+10.1 and +12.1), level 3's match dropped for literals
(+8.4 and +7.8, mostly 5-byte matches at classes 2 to 5) and the same start at another offset (-4.9
and +6.8). Banning 4-byte matches at classes 2 and up costs the DP little. Level 3's sequences on
`zram0-2026-09-28` take 421 bytes per page (tokens 1440 bits, escapes 347, lengths 181, offsets 1404),
on p3 276; 11.5% of the desktop's sequences escape, 6.9% of the phone's.

Not measured: any of these on the phone; rule B with the four kept changes.

## Fewer instructions per sequence in encode_seq(): class 0's offset shifted by 15, 0.7% to 1.3% fewer instructions at level 1, kept; the literal copy, the escape and a class table not kept

Status: kept, 2026-10-31. Now: current.

*Level 1's write on the A76 was 8.2 µs against `lz4`'s 7.6, and the encoder about 65 to 74 instructions
per sequence against a floor of 25 to 30 (#304). Read in clang 9's arm64 code, the common sequence,
without length values and with at most 16 literals, took 78: the fit check 4, the literals 18, class,
token, code, offset bits and the put 47, the flush and the repeat offset 9. Four changes, all with the
same bytes. Kept is the one that makes the code shorter: class 0's offset is shifted by 15 instead of
masked after a test of the class, since an offset is below `1 << 15`; level 1 compresses with 0.7% to
1.3% fewer instructions with every compiler, 2 to 3 per sequence. Not kept: one table for a class's raw
bits and shift, instead of two constants of nibbles every compiler builds again for each sequence
(with the shift -1.0% to -4.6% at level 1, but on the Mi 9T no faster: the A55 within main's spread at
levels 1 and 2 and 0.11 µs slower at level 3); the literal copy with one test of the block's end (clang
9 -1.7%, gcc +0.3%, clang 22 +1.0%); the escape's code in a branch of its own (gcc -1.6%, the clangs
make it selects again). All four made the A55 write 0.25 to 0.42 µs faster, which came from the literal
copy, the change that costs gcc and clang 22 instructions: fewer instructions on one compiler are not
time on another core. Not kept for more code that pays on one compiler each, and the issue's
-0.2 to -0.4 µs on the A76 did not show with any of them.* Code: `ENC_SHIFT()` and `encode_seq()` in
`src/seqlz_encoder.h`, branch `encode-class`; the four on branch `encode-seq` (#309, not merged), the
shift and the table at `aa7f3fc`; #304.

**Instructions per page**, compress, `seqlz-worst --level N count`. arm64: the codec built with NDK r21e's
clang 9 at `-O3`, the phone module's compiler, and with NDK r30's clang 21, the harness with r30, run on
the Mi 9T's A76 on the 20 000 pages of p3. x86-64: gcc 16.2.1 (the CMake build) and clang 22.1.8, the ten
samples. `main` is `fbbb396`. The first rows add one change each to the row before:

| level 1 | arm64 clang 9 | arm64 clang 21 | x86-64 gcc | x86-64 clang |
| --- | ---: | ---: | ---: | ---: |
| `main` | 38 930 | 37 795 | 53 417 | 45 664 |
| + the literal copy | 38 280 | 37 720 | 53 598 | 46 106 |
| + the escape in a branch | 38 280 | 37 720 | 52 557 | 46 106 |
| + class 0 shifted by 15 | 37 952 | 37 392 | 51 865 | 45 420 |
| + the class table, all four | 37 460 (-3.8%) | 36 737 (-2.8%) | 51 878 (-2.9%) | 42 973 (-5.9%) |
| the shift and the table | 37 948 (-2.5%) | 36 811 (-2.6%) | 52 892 (-1.0%) | 43 580 (-4.6%) |
| the shift alone, kept | 38 602 (-0.8%) | 37 304 (-1.3%) | 53 060 (-0.7%) | 45 168 (-1.1%) |

| the shift alone against `main` | arm64 clang 9 | arm64 clang 21 | x86-64 gcc | x86-64 clang |
| --- | ---: | ---: | ---: | ---: |
| level 2 | 44 528 to 44 201 | 44 410 to 43 919 | 60 878 to 60 520 | 53 170 to 52 675 |
| level 3 | 78 963 to 78 654 | 78 742 to 78 432 | 96 420 to 95 819 | 94 384 to 94 204 |

All forms give the same bytes as `main` at every level: the same sizes on the ten samples, and
`test/seqlz_endian.c`'s hash `9cbb428df30dbfbc` over its 600 pages, 64- and 32-bit. Sequences per page
at level 1 on p3: 166.8.

**The Mi 9T**, zram in its kernel, `tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, 4 rounds, the 19 775
pages of p3, NDK r21e's clang 9, the A55 at 1.80 GHz and the A76 at 2.21 GHz, two copies of each module,
`main` from `fbbb396`, two sessions. Writes in µs, the mean of the two copies, and in brackets how far
`main`'s two copies were apart:

| | A55, `main` | A55, the change | A76, `main` | A76, the change |
| --- | ---: | ---: | ---: | ---: |
| all four, level 1 | 28.08 (0.01) | 27.66 | 10.45 (0.08) | 10.43 |
| all four, level 2 | 31.11 (0.23) | 30.82 | 11.43 (0.10) | 11.42 |
| all four, level 3 | 48.58 (0.13) | 48.33 | 18.30 (0.07) | 18.18 |
| the shift and the table, level 1 | 27.99 (0.15) | 27.98 | 10.42 (0.06) | 10.36 |
| the shift and the table, level 2 | 31.19 (0.03) | 31.03 | 11.44 (0.12) | 11.37 |
| the shift and the table, level 3 | 48.46 (0.02) | 48.57 | 18.31 (0.07) | 18.24 |

Reads are the same code; cold reads move by up to 0.8 µs between two copies of it. The shift alone was
not timed: it saves fewer instructions than the shift and the table, which no core showed.

Not measured: the kernel VM; the Pixel 9a. Tried before and not built again: a second pass, a byte format
and three offset classes (research log of 19 Oct, R19, R22).

```sh
# arm64 instructions: the codec with clang 9, the harness with r30, static, on the phone as root
for f in src/seqlz_*.c t.c; do $NDK21/.../aarch64-linux-android30-clang -O3 -std=gnu11 -Isrc -c $f; done
$NDK30/.../aarch64-linux-android30-clang -O2 -std=gnu11 -Isrc -c tools/seqlz-worst/worst.c
$NDK30/.../aarch64-linux-android30-clang -static -o worst *.o -lm
adb shell su -c 'taskset 80 ./worst --level 1 count p3.pages'
tools/zram-phone/build.sh ka <src/> out/ka; ...
BUS=1 COOL=45 ROUNDS=4 CODECS="seqlz-m2a-1 seqlz-m2b-1 seqlz-ka-1 seqlz-kb-1 ..." tools/zram-phone/run.sh \
    ~/seqlz-corpus/phone-dump/p3-sample20000.pages out/run out/m2a/seqlz_m2a.ko ...
```

## The repeated offset tried one byte further on, and tables trained for it: the swap cost 3.9% lower in the VM and 0.6% to 2.0% on the Mi 9T, kept

Status: kept, 2026-12-31. Now: current; positions are `size_t` since 1 Jan 2027 ([match length](#the-match-length-without-a-branch-in-its-first-16-bytes-14-fewer-branch-misses-in-a-write-on-x86-64-the-same-blocks-kept)).

*Can the matcher find cheaper sequences for the same work? It compared the repeated offset at the same position
as the hash candidate. Now it compares it one byte further on, with the first 4 bytes of the 8 that are
loaded for the next position anyway, and takes it over the candidate, for one literal more. With the tables
trained for the new sequences the swap cost of `seqlz-2` is 3.87% lower in the kernel VM, better in each of nine
sets and in each boot (a second build of `main`: +0.09%), of `seqlz-1` 3.96% and of `seqlz-3` 3.24%. Most of it is the write,
4.7% faster at level 2. On the Mi 9T the times stay the same and the pages take 0.5% to 0.7% less. Kept: no new
path in the format, about ten lines.*

Code: `seqlz_match_block()` in `src/seqlz_match.h`, `src/seqlz_lengths.h`, `bench/seqlz_counts.txt`. A table change,
so a format change: `TOK`, `ML`, `LIT` and `OWN` are new, `LL` came out the same. The decoder's code is the same.

An AI agent found it with `docs/swap-cost.md` as its only brief, on the public pages tabs, search and make.
The numbers here are ours, on the final code.

**Why it works.** Right after a match the repeated offset cannot match the next byte, the match would have
been longer, so a try at the same position is lost there. When both the repeated offset at `pos + 1` and a new
offset at `pos` match, one literal more and no offset bits mostly cost less. On p3 the loop runs 876 rounds
per page instead of 931, and 83 matches have an offset that is not the last one instead of 112, for 793 literals
instead of 765.

**Kernel VM**, `MODE=swap`, x86-64, Ryzen 9 7950X at 3.6 GHz, gcc 16.2.1, Linux 4405c18c95d2, 4 boots, nine sets of 20 000
pages, none of them the training sample (p3 and p5 are other sessions of the same phone, zram0 and the others of the same desktop, tabs, search and
make are the public ones). Against `main` `ec5ac31`, minus is better; bytes are zsmalloc's in zram:

| | swap cost | lowest to highest boot | bytes | read | write |
| --- | ---: | ---: | ---: | ---: | ---: |
| `seqlz-1` | -3.96% | -4.08 to -3.91 | -0.36% | -0.28% | -4.90% |
| `main`'s `seqlz-1` built again | -0.10% | -0.25 to 0.00 | 0 | -0.34% | +0.03% |
| `seqlz-2` | -3.87% | -4.02 to -3.66 | -0.41% | -0.03% | -4.73% |
| `main`'s `seqlz-2` built again | +0.09% | -0.15 to +0.35 | 0 | -0.06% | +0.17% |
| `seqlz-3` | -3.24% | -3.31 to -3.18 | -0.99% | +0.63% | -2.30% |

| `seqlz-2` | bytes, `main` | bytes, new | write µs, `main` | write µs, new | swap cost |
| --- | ---: | ---: | ---: | ---: | ---: |
| p3 | 1039.5 | 1037.7 | 7.89 | 7.54 | -3.2% |
| p5 | 994.9 | 989.1 | 7.93 | 7.59 | -3.8% |
| phone-mi9t-2026-10-04 | 935.9 | 938.4 | 7.63 | 7.31 | -2.2% |
| zram0 | 1032.4 | 1031.3 | 8.52 | 8.12 | -3.3% |
| zram0-2026-09-24 | 1264.8 | 1273.0 | 9.38 | 8.95 | -1.8% |
| zram0-2026-10-22 | 1316.4 | 1315.6 | 9.46 | 9.02 | -3.1% |
| tabs | 901.9 | 886.7 | 8.22 | 7.79 | -6.7% |
| search | 1553.9 | 1540.0 | 10.16 | 9.72 | -4.2% |
| make | 695.9 | 687.9 | 7.53 | 7.08 | -6.6% |

Two sets take more memory, zram0-2026-09-24 0.65% and phone-mi9t-2026-10-04 0.26%.

**Mi 9T**, zram in its own kernel 4.14, clang 9 `-O3`, `BUS=1`, A76 at 2.21 GHz, A55 at 1.80 GHz, 6 rounds, level 2, µs per page; the swap
cost with zram's `mem_used`, 0.50% less on p3 and 0.71% on p5:

| | write | cold read | swap cost |
| --- | ---: | ---: | ---: |
| p3, A76: `main`, built again, new | 10.84, 10.83, 10.77 | 8.86, 8.89, 8.90 | +0.1%, -1.1% |
| p3, A55 | 29.87, 29.94, 29.94 | 33.40, 33.35, 33.57 | 0.0%, -0.6% |
| p5, A76 | 10.89, 10.87, 10.80 | 9.23, 9.18, 9.21 | -0.3%, -2.0% |
| p5, A55 | 29.39, 29.37, 29.46 | 33.66, 34.13, 33.24 | +0.7%, -2.0% |

**The loop.** The first version loaded the repeated offset's 4 bytes where they were compared, with the old tables. On the Mi 9T that
wrote 0.8% and 2.0% slower than `main` on the A55 and 0.2% and 0.6% slower on the A76 (phone-mi9t-2026-10-04 and p3).
Loading them one position ahead, like the candidate's, with positions as `size_t`: 0.8% and 1.3% slower on the A55, 0.9% and 1.3%
faster on the A76 (phone-mi9t-2026-10-04 and p5). The final code has positions as `unsigned int`, because `size_t` needs casts for `-Wconversion`,
and the new tables: 0.2% slower on the A55 and 0.6% to 0.8% faster on the A76 (p3 and p5). Which of the two made the A55 better was
not measured.

**The parts**, level 2 in the VM. The new parse with the old tables: -1.87% on the first six sets (bytes
+0.25%, write -3.55%). The new parse and the new tables together: -2.35% on the same six,
so the tables alone are worth about 0.5% there, and -3.24% on all nine. The better loop is the rest.
These are three runs, so their differences are only roughly right.

Tried by the agent on top, bytes and instructions only, not kept: the repeated offset at the position and at the next one
only when the candidate matches (the same parse, no time saved); the table entry of the skipped position (0.3% fewer bytes, 3% more
compress cycles); the longer of the two matches when both hit (0.7% fewer bytes, 7% more cycles); one byte back before a candidate's
match (0.45% fewer bytes, 2% more cycles, no difference in `quick`); the insert after a match at `pos - 1` or `pos - 3` (more
bytes). A prefetch of the page's first 8 lines at levels 1 and 2 gave 0.8% and 1.0% on the agent's three sets and +0.02% on the
six others: not kept.

Tried in the code review, not timed: a page that starts with 6 or more equal bytes gets one literal more than needed, because at position 1 the
cleared table's candidate 0 has the repeated offset already and the try at position 2 wins over it. With a first `rep_bytes` that cannot match,
`~get_unaligned_le32(next + pos)`, the mean page of p3 and zram0 takes 0.15 to 0.24 compressed bytes less at levels 1 and 2.

Not measured: levels 1 and 3 on the phone; the Pixel 9a; the charts of the README, which still show the version of 22nd December.

Commands: `VARIANTS="base=<main> same=<main> fin=." ALGOS=base-1,same-1,fin-1,base-2,same-2,fin-2,base-3,fin-3 BOOTS=4 MODE=swap
tools/zram-vm/run.sh <linux> <pages>...`, `tools/zram-phone/run.sh`, `tools/retrain-tables.py`.

## The match length without a branch in its first 16 bytes: 14% fewer branch misses in a write on x86-64, the same blocks, kept

Status: kept, 2027-01-01. Now: current.

*Where does a write wait on x86-64? At its branches, 310 mispredicted per page at level 2. By the last branch records 57% to 65% of them are
the test for a match, one per sequence, and 24% were in `seqlz_match_len()`, which asked which 8 of the first 16 bytes differ. Now it computes that without a
branch: 267 misses, and a write in the kernel VM about 3% faster than without it. On the Mi 9T no difference. Kept, with two smaller changes of the compressor.
The blocks are the same. The result of all changes together: [the decoder](decoder.md#the-decoder-checks-its-room-for-two-sequences-at-once-and-prefetches-in-steps-the-swap-cost-23-lower-in-the-vm-and-53-to-57-on-the-mi-9t-the-same-format-kept).*

Code: `seqlz_match_len()`, `seqlz_match_block()` in `src/seqlz_match.h`, `encode_seq()`, `enc_class[]` in `src/seqlz_encoder.h`.

**The parts**, swap cost of level 2 against `main` `e54659c` in the kernel VM, gcc 16.2.1, Ryzen 9 7950X at 3.6 GHz, p3, p5, zram0-2026-09-24 and
zram0-2026-10-22, 2 or 3 boots, minus is better. They are from two runs, whose second builds of `main` were within 0.10%:

| | swap cost |
| --- | ---: |
| positions as `size_t` in the matcher's loop | -0.29% |
| the encoder: bits and shift of an offset class in one load, `cnt` as wide as a register, the loops for more than 16 literals behind one branch | -0.55% |
| both, and the decoder's changes | -1.18% |
| and the match length without a branch | -2.94% |

Where the code lies moves a write by about 1%, so these are only roughly right. gcc makes a branch of `x1 ? x1 : x2`, so the code has a mask. It costs arm64 309 of about 38 000 instructions.

**Not kept**, cycles to compress a page on x86-64 in user space, on a sample of the desktop's pages, against the kept code's 18 540:

| | cycles | |
| --- | ---: | --- |
| 2 positions after a match tried at once, the better one taken without a branch | +15% | 251 misses instead of 267 |
| 3 positions | +19% | 228 misses |
| 4 positions per load of 8 bytes | +4.7% | arm64 9.6% fewer instructions |
| the same with one branch for both tests | +12% | |
| the loop unrolled by 2, by 4 | +10% | arm64 560 and 800 instructions more |

Fewer misses but more cycles: without the branch, the next position waits for the hash, the table's entry and the compare of this one. A
predicted branch runs ahead of them.

**26 ideas tried by AI agents**, scored with instruction counts and compressed bytes only, as a factor of the estimated swap cost, below 1 is better: a lazy step
1.012, the longer of both candidates 1.023, one byte back before a match 1.010, no matches of 4 bytes from far away 1.056, short matches priced 1.020, tag bits of the hash in the
table's entry 1.087, a second candidate 1.015, a hash of 6 bytes 0.8% more bytes, larger steps without a match 1.0003. Only the positions as `size_t`, 0.992, went in.

**`pos < limit` tested once after a match, not twice**, in two forms of the loop: the phone's compiler takes 1.6% and 2.3% more instructions for a write, gcc on x86-64 the same number and 1% more cycles. Not kept.

Not measured: the Pixel 9a.

## The positions without a match in a loop of their own: the swap cost 2.9% lower in the VM, writes 1.5% faster on the Mi 9T's A76, the same blocks, kept

Status: kept, 2027-01-02. Now: current.

*The version with [one level](format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept) took 3.2% fewer instructions to compress a page than level 2 before, but in the kernel VM it wrote 4% to 5% slower. Why? gcc kept
the encoder's state in registers, so the matcher's variables went to the stack. With the positions that have no match in an inner loop, the compiler gives that loop the registers. The swap
cost is 2.9% lower in the VM, and as low as with three levels. On the Mi 9T the A76 writes 1.5% faster, the A55 0.6% slower. The blocks are the same. Found while cleaning up the code,
which also got 43 lines shorter.* Code: `seqlz_match_block()` in `src/seqlz_match.h`.

Before, a position without a match ended with `continue`, in the same loop as the code that writes a sequence. Inlined, that loop has the state of the matcher and of the encoder, more than
the 15 registers of x86-64. The inner loop also loads the table's entry and the bytes of both candidates at its top, so these three loads are in the code once, not three times.

**Swap cost in the kernel VM**, gcc 16.2.1, Ryzen 9 7950X at 3.6 GHz, 3 boots, `lz4` = 100, lower is better, geometric mean of p3, p5, zram0 and zram0-2026-09-24:

| | swap cost | write, p3 | write, zram0-2026-09-24 |
| --- | ---: | ---: | ---: |
| level 2 of `three-levels` | 52.96 | 7.75 µs | 9.05 µs |
| one level, one loop | 54.37 | 8.12 µs | 9.51 µs |
| one level, two loops | 52.80 | 7.74 µs | 9.04 µs |
| the same built again | 52.72 | 7.73 µs | 9.05 µs |

**What else was tried**, against one level with one loop. Cycles per write in user space with the kernel's flags, 4000 pages of p3 at 3.6 GHz, each page's best of 7 rounds, all codecs in turns in one process.
arm64 instructions with clang 9 and the kernel's flags, writes on the Mi 9T on phone-mi9t-2026-10-04:

| | gcc 16 | clang 23 | arm64 instructions | A55 | A76 |
| --- | ---: | ---: | ---: | ---: | ---: |
| two loops, the loads at the top | -6.4% | -2.1% | -4.2% | +0.9% | -1.5% |
| two loops, the loads one position ahead | -7.3% | -1.2% | +2.2% | +0.2% | +1.8% |
| one loop, `encoder_finish()` `noinline` | -6.7% | 0.0% | +2.3% | +2.2% | +0.8% |
| two loops and `encoder_finish()` `noinline` | -8.5% | -3.7% | -2.5% | +2.4% | -1.0% |
| one loop, the loads at the top | +1.6% | | -0.2% | 0.0% | +0.8% |

`noinline` helps x86-64 because the encoder's state then stays in memory. arm64 has registers for both, and pays for the loads and stores. In the VM the fourth one has 0.8% less swap cost than the first
one. The phone counts more, so it is not kept.

**The cleanup** was done by 78 AI agents with small tasks. The kernel's copy went from 1351 to 1308 lines of code, the generated tables are the same. These made the code simpler, but are not kept:

| | |
| --- | --- |
| the header read once in `seqlz_decompress()`, the loop over the sequences in a function of its own | reads from the cache 0.4% to 1.5% slower on the A55, with fewer instructions |
| `copy16()` as one `__builtin_memcpy()` of 16 bytes | clang makes a call of it for a CPU without unaligned access, e.g. RISC-V |
| one function for both copies of literals in the encoder | 31% more instructions on arm64 |
| the deltas undone in place, without a copy of its own in the fast path | 3% to 10% more instructions to decompress |
| the room of the fast path checked in another order | 3% more instructions to decompress |
| one loop for the last codes of the literal streams | 0.8% to 1.4% more instructions to decompress |
| a struct for a literal stream | 0.4% more instructions on arm64 |

So instruction counts alone are not enough to judge a change of the matcher, not on x86-64 either: here 3% fewer were 5% slower.

Not measured: clang in the VM, and an arm64 compiler newer than clang 9 on a phone.

```sh
VARIANTS="old=<three-levels> fin=<4af38ec> same=." ALGOS=lz4,zstd,old,fin,seqlz,same BOOTS=3 MODE=swap tools/zram-vm/run.sh <linux> <the four samples>
tools/swap-cost.py report <log>
```
