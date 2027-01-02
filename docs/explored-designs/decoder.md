# Explored designs: decoder

The entries of one area of the [catalog](../explored-designs.md#catalog). How to read and add them:
[explored-designs.md](../explored-designs.md).

## Which branches: three in the sequence loop are 58% of the 130 misses of a page seen once

Status: measurement, 2026-10-07. Now: Line numbers stale: seqlz.c split in three ('seqlz.c split in three'). Follow-ups: 'The refill without its branch', 'The fast path's condition', 'The offset below 8', 'A branch or more work'. On the Mi 9T on 31 Oct, [branch misses per read](#branch-misses-per-read-on-the-mi-9t-levels-1-and-2-miss-4-to-15-more-than-lz4-per-page-level-3-33-to-79-more-half-of-it-the-deltas): levels 1 and 2 miss 4 to 15 more than `lz4`, on the Ryzen now 3.

*Where are the 110 mispredictions of "The decoder in a fault, found"? In userspace, the same effect
shows when every page is decoded once: 130 branch misses per page, and 12 when the page was decoded
right before. Three branches of the sequence loop are 58% of them, the refill of the bit buffer the
largest. Nothing changed yet.* Code: `tools/seqlz-branches/`.

`decode_once.c` compresses every page as `seqlz-fast-lit` and then decodes each page once, in order, or
twice in a row; `run.sh` builds `seqlz.c` with the kernel's flags of `cmake/kernel_codecs.cmake` and
`-g`, which leaves the code the same instruction for instruction. The 20 000-page sample of the first
desktop dump without the same-filled pages and the ones zram stores as they are, 19 577 pages, CPU 2 of
the Ryzen 9 7950X at 4.5 GHz, boost off, gcc 16.2.1. Per decode, from `perf stat`, the compression
subtracted:

| | seen once | right after the same page |
| --- | ---: | ---: |
| branch misses | 130.0 | 11.6 |
| branches | 2859 | 2857 |
| instructions | 23 479 | 23 464 |
| cycles | 6970 | 4911 |

2059 cycles, 0.46 µs, for 118 misses, as in the kernel VM. Where the mispredicted branches of a page
seen once are, from the branch records of AMD's LBR (`perf record -j any`), by source line of
commit `99bac5e`, two runs:

| where | the branch | share | per decode |
| --- | --- | ---: | ---: |
| `seqlz.c:940` | `NEXT_TOKEN()`: are fewer than 23 bits left, refill? | 24% to 25% | 32 |
| `seqlz.c:934` | the fast path: no length value follows, and far from the ends | 18% to 19% | 24 |
| `seqlz.c:954` | the match's offset at least 8, or the overlapping copy | 15% to 17% | 20 to 22 |
| `page_lz.h:285` | `copy_match()`'s loop, on the slow path, for long matches | 12% to 13% | 16 |
| `seqlz.c:909` | an escaped token | 7% | 9 |
| `seqlz.c:963` | a match longer than 16 bytes | 5% | 7 |
| `page_lz.h:222` | `copy_literals()`'s loop, for long literal runs | 5% | 6 |
| `seqlz.c:1002` | a literal length value | 4% | 5 |
| `page_lz.h:265` | the loop of an offset below 8 | 3% to 4% | 4 |

The literal streams of `decode_literals()` mispredict at most 2 per page. A share is of the sampled
branch records; a branch that stalls may be counted a bit more often than it runs.

What could take them out, none built yet:

* **The refill without a branch.** Whether the 64-bit buffer has 23 bits left depends on the code
  lengths of the sequences before, which a predictor learns only for a page it has seen. Built: every
  second fast sequence refills without the check, on out-of-order cores, see
  [The refill without its branch](#the-refill-without-its-branch-every-second-fast-sequence-63-ns-less-per-swap-in-on-x86-64-and-the-a76-kept).
* **The fast path's condition** mispredicts when a length value follows, after 8.5% of the matches and
  the literal runs of 15 bytes and more. Fewer of them needs other tables or a larger token, a format
  change; or the length values in the fast path too. Tried, four ways, none faster, see
  [The fast path's condition](#the-fast-paths-condition-its-22-misses-per-page-are-the-length-values-four-ways-around-them-slower-not-kept).
* **The offset below 8** goes to its own copy. One copy for every offset, without a branch, would have to
  build the repeated 8 bytes also when the offset is 8 or more. Tried, slower, see
  [The offset below 8](#the-offset-below-8-one-copy-for-every-offset-saves-12-misses-per-page-and-costs-more-not-kept).
* **A match longer than 16 bytes**, line 963. Fixed copies of 32 or 40 bytes instead were slower
  ("Six choices made on the PC", 6), but measured with a hot loop and the read benchmark, where the
  predictor knew the page. In a fault the branch costs more. That holds for every choice so far between
  a branch and more work: each should be measured again with `MODE=swap`. Measured again, both hold, see
  [A branch or more work, again in a swap-in](#a-branch-or-more-work-again-in-a-swap-in-the-old-choices-hold-and-loops-over-2000-pages-were-never-trained).
* **The loops of long copies**, `copy_match()` and `copy_literals()`, run a number of times that depends
  on the length. No idea yet.

```sh
tools/seqlz-branches/run.sh <build dir with SEQLZ_KERNEL_TREE> <pages file>
```

## Branch misses per read on the Mi 9T: levels 1 and 2 miss 4 to 15 more than lz4 per page, level 3 33 to 79 more, half of it the deltas

Status: measurement, 2026-10-31. Now: 'The deltas undone 16 bytes at a time' (#312) takes 22 of the deltas' 49.5 misses per page with deltas on the A76 and 30 of 91.6 on the A55.

*On x86-64 a page decoded once mispredicted 130 branches (7 Oct), and the decoder variants against it
were measured on x86-64 and in the VM only, each entry ending with the phones untried (#303). Counted now
on the Mi 9T, one decompression per page after compressing it, the page seen once and in the cache, on
the same 18 863 pages of p3 for all codecs: `seqlz-1` and `seqlz-2` miss 4.0 and 4.4 branches more per
page than `lz4` on the A76, 7.0 and 14.8 more on the A55, and 3.0 and 3.5 more on the Ryzen. At 11 to 13
cycles per miss on the A76 that is about 0.02 µs per read, so the variants killed on x86-64 have no more
to win on the phone than there: the issue's line for running them was 30 misses per page. Level 3 is
over it, 32.6 more than `lz4` on the A76 and 79.4 on the A55, and most of that is level 3's deltas, not
the loop over the sequences: level 3 built without its deltas misses 50.6 less on each page that gets
them on the A76 and 92.2 less on the A55, the same on the others. A profile of the misses on the A76
puts the deltas' share in `undelta_literals()` on the slow path, the exits of its word loops and its
byte loop, whose trip counts are each sequence's literals; `dt` 3, whose distance changes per
sequence, misses no more than 1 and 2: whole words past the literals, as `undelta_fast()` writes them,
or chunks of 16, could save up to 0.1 µs per read at level 3 on the A76 (#312).* Code: the counter `misses.c` in
`~/seqlz-corpus/research/2026-10-31-tools/`, on the kernel codecs of `bench/kernel_codecs/`; level 3
without deltas a patch of `compress_own()`, not committed; #303.

**Setup.** `misses.c` compresses each page with zram's call of the codec, then counts the user-space
branch misses, instructions and cycles of one decompression with `perf_event_open`, on the core it is
pinned to. Every page is decoded once, so the predictor has seen other pages, not this one, as in a
swap-in; the compressed page and the destination are in the cache. Pages: the 19 775 of p3 that are not
same-filled, of them the 18 863 that every codec compresses below 3625 bytes. arm64: the kernel codecs
built with NDK r30's clang 21 and the kernel's arm64 flags (an NDK CMake build with
`SEQLZ_KERNEL_TREE`), the Mi 9T's A76 (cpu7) and A55 (cpu2) at the governor's clocks, which move
cycles, not misses or instructions. x86-64: gcc 16.2.1, Ryzen 9 7950X. The counters' own reads add 6 to
8 misses on the phone and 18 on the Ryzen to every row alike.

| per page decoded | A76 misses | A55 misses | Ryzen misses | A76 instructions | A76 cycles |
| --- | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 85.6 | 100.1 | 104.1 | 8 583 | 5 031 |
| `seqlz-1` | 89.6 | 107.1 | 107.1 | 12 837 | 5 533 |
| `seqlz-2` | 90.0 | 114.9 | 107.6 | 15 667 | 6 478 |
| `seqlz-3` | 118.2 | 179.5 | 135.4 | 21 641 | 8 821 |

Medians: 84 / 89 / 89 / 110 on the A76. Level 3's misses on the same page as `seqlz-2`'s, by what the
page got, A76 / A55:

| level 3 pages | share | more than `seqlz-2` |
| --- | ---: | ---: |
| raw literals | 46.1% | +3.3 / +16.0 |
| fixed table | 14.8% | +9.1 / +27.8 |
| fixed table, deltas | 26.2% | +57.7 / +106.1 |
| own table | 3.0% | +40.0 / +79.0 |
| own table, deltas | 9.8% | +86.0 / +145.1 |

By `dt`, fixed table, A76: 4 bytes +66.9, 8 bytes +64.4, the last offset's +52.5 (A55 +106.9, +97.1,
+113.7). Level 3 without deltas on the same 18 865 pages: 99.7 misses per page on the A76 against 118.4,
145.5 on the A55 against 184.6; on the 36.1% of the pages that get deltas +50.6 and +92.2, on the others
+0.7 and +9.1.

Not measured: the time of the misses in a fault, the Pixel 9a, levels in the phone's kernel with
`COUNTS=1`, which counts whole runs, writes and reads together.

```sh
cmake -S . -B build-android -G Ninja -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-30 -DSEQLZ_KERNEL_TREE=<tree>
cmake --build build-android --target seqlz_kernel_lz4 seqlz_kernel_seqlz seqlz_kernel_runtime
$NDK/.../aarch64-linux-android30-clang -O2 -Isrc -Ibench/kernel_codecs misses.c build-android/*.a -static
adb shell su -c 'taskset 80 ./misses p3.pages'                      # PERPAGE=1 for every page
```

## The deltas undone 16 bytes at a time, their distance picked once per block: 22 to 30 fewer branch misses per page with deltas, level 3's warm reads 0.06 to 0.10 µs faster on the Mi 9T, kept

Status: kept, 2026-10-31. Now: current.

*Level 3 mispredicted 49.5 branches more on the A76 and 91.6 more on the A55 on each page with deltas
than on the same page without them ([Branch misses per read on the Mi 9T](#branch-misses-per-read-on-the-mi-9t-levels-1-and-2-miss-4-to-15-more-than-lz4-per-page-level-3-33-to-79-more-half-of-it-the-deltas), #312).
`undelta_literals()` undid the deltas in a loop of words and then a loop of bytes, both with trip
counts that change from sequence to sequence, and `delta_dist()` picked the distance from the block's
delta field in every sequence. Now the deltas go 16 bytes at a time, `undelta16()`, as
`copy_literals()` copies them: where the block has room, the last step goes up to 15 bytes past the
literals, which the match and the sequences after them write again, so a run of up to 16 literals is
one step and has no tail; without the room, the tail goes byte by byte. The distance of `dt` 1 and 2
is picked once per block. On the 7 406 pages of p3 with deltas that leaves 27.2 misses more than
without deltas on the A76 and 61.4 on the A55, 22 and 30 fewer, and 277 fewer instructions per page.
In the phone's kernel, level 3's warm reads are 0.06 to 0.10 µs faster on the A76 and 0.08 µs on the
A55, against 0.01 to 0.03 µs between the two copies of `main`; cold reads, writes and level 2 move
within the copies. Kept by Martin, as the misses fall on both cores and the code is 9 lines longer,
328 bytes of text with clang 9. Always 4 bytes at a time, without the branch between 4 and 8, costs
1 000 instructions per page and 1.5% to 3% of the decode cycles: not kept. Half the excess on the A76
and two thirds on the A55 are still there.* Code: `undelta16()`, `undelta_literals()`, `delta_fixed`
in `decode_block()`, `src/seqlz_decompress.c`; test "the deltas of literals that end near the page's
end are undone, and no byte past it is written"; branch undelta-misses; #312.

**Setup.** Branch misses: `misses.c` of the [entry above](#branch-misses-per-read-on-the-mi-9t-levels-1-and-2-miss-4-to-15-more-than-lz4-per-page-level-3-33-to-79-more-half-of-it-the-deltas),
p3, one decompression per page, the kernel codecs built with NDK r30's clang 21, the Mi 9T's A76 (cpu7)
and A55 (cpu2). Two runs per build agree within 0.7 misses. Without deltas: level 3 with the deltas
switched off in `compress_own()`, not committed. Reads and writes: `tools/zram-phone/run.sh` with
`BUS=1 COOL=45 ROUNDS=4`, p3, modules of NDK r21e's clang 9 at -O3, two copies of each build. x86-64:
gcc 16.2.1, Ryzen 9 7950X.

| misses per page with deltas, more than without | A76 | A55 |
| --- | ---: | ---: |
| `main` | 49.5 | 91.6 |
| 16 bytes at a time | 31.1 | 71.2 |
| and the distance once per block (kept) | 27.2 | 61.4 |

These are from a run that prints every page, which adds misses to every row alike. Without printing,
over the 19 549 pages of p3 that level 3 compresses below 3625 bytes: misses 120.5 to 112.8 on the
A76, 179.3 to 164.9 on the A55; instructions 22 969 to 22 692; A76 cycles 9 504 to 9 389, the A55's
within their spread. Always 4 bytes at a time: 111.7 and 163.0 misses, 23 706 instructions, A76 cycles
9 635. On the Ryzen, with level 2's pages too: level 3 136.6 to 128.7 misses, 30 221 to 30 461
instructions, 9 352 to 9 281 cycles; level 2 106.2 to 106.4.

Mi 9T, µs per page, the two copies of each build:

| level 3 | A76 write | A76 warm | A76 cold | A55 write | A55 warm | A55 cold |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `main` | 18.32 / 18.24 | 5.91 / 5.90 | 10.04 / 10.09 | 48.54 / 48.45 | 15.95 / 15.92 | 39.31 / 38.94 |
| 16 bytes at a time | 18.30 / 18.34 | 5.86 / 5.84 | 10.08 / 10.18 | 48.47 / 48.56 | 15.92 / 15.87 | 39.48 / 39.48 |
| kept | 18.27 / 18.32 | 5.78 / 5.84 | 10.08 / 10.21 | 48.42 / 48.70 | 15.84 / 15.86 | 39.43 / 38.77 |

Level 2, A76 warm: `main` 4.66 / 4.56, kept 4.66 / 4.65; A55 warm 13.14 / 13.15 and 13.16 / 13.16.

Not measured: the kernel VM, other dumps on the phone, where the rest of the excess goes.

## The refill without its branch, every second fast sequence: 63 ns less per swap-in on x86-64 and the A76, kept

Status: kept, 2026-10-07. Now: The per-core loops (in_order_core()) were replaced by one out-of-order loop on every core (#152) in 'The kernel copy's choices measured in one boot'; the refill of B stays.

*The largest of the branches of "Which branches": `NEXT_TOKEN()` refills the bit buffer only when
fewer than 23 bits are left, which depends on the codes before. Now a fast sequence on an out-of-order
core refills every second time without asking. In a swap-in the decoder takes 63 ns less on x86-64, the
A76 decodes a page seen once 75 ns faster, and the in-order A55 keeps the loop it had.* Code:
`seqlz_decode()` and `decode_page()` in `src/seqlz.c`.

Every refill without a check puts a load in front of the next token's lookup: its address depends on
the bits the sequence used, the lookup on what it loads. Two ways, both behind the fast path's
condition, which now also needs 8 bytes of input:

* **A, every fast sequence.** Measured with `tools/seqlz-branches/run.sh`, x86-64 as there, cycles per
  decode, two runs each:

  | | branch misses | cycles, page seen once | cycles, right after the same page |
  | --- | ---: | ---: | ---: |
  | before | 129.8, 129.9 | 6961, 7082 | 4836, 4698 |
  | A | 102.3, 102.1 | 7033, 6992 | 5236, 5323 |

  The refill's branch is gone, 28 misses less, and its loads take what they save, and 500 cycles more
  on a page the predictor knows. Not kept.
* **B, every second fast sequence.** A refill leaves at least 56 bits, two fast sequences take at most
  2 * (11 + 14), and after a sequence of the slow path it always refills. A branch that alternates is
  one any predictor gets right:

  | | branch misses | cycles, page seen once | cycles, right after the same page |
  | --- | ---: | ---: | ---: |
  | before | 130.1, 130.0 | 6982, 6943 | 4868, 4646 |
  | B | 101.2, 101.6 | 6732, 6668 | 4809, 4890 |

**In the kernel.** VM of `tools/zram-vm/run.sh` at `986c24e0fe44`, `MODE=swap`, the backend's prefetch,
20 000 pages of the first desktop dump, CPU 2 at 4.5 GHz, boost off, the two kernels booted in turns,
3 boots each, means in ns:

| kernel | `lz4` `zcomp_decompress()` | `seqlz-fast-lit` `zcomp_decompress()` | its whole swap-in |
| --- | ---: | ---: | ---: |
| gcc 16.2.1, before | 1414 to 1426 | 2010, 2010, 2011 | 4122 to 4127 |
| gcc 16.2.1, B | 1414 to 1426 | 1935, 1940, 1941 | 4045 to 4059 |
| clang 22.1.8, before | 1372 to 1383 | 2020, 2030, 2040 | 4133 to 4140 |
| clang 22.1.8, B | 1373 to 1385 | 1976, 1980, 1983 | 4077 to 4091 |

With clang `run.sh` also showed B 300 to 600 cycles slower on a page the predictor knows, which is no
swap-in.

**On the phone B loses on the little core.** `decode_once.c` for arm64, `seqlz.c` with the kernel's flags
for arm64, on the Mi 9T with the 20 000-page sample of its second dump, cpu2 at 1804.8 MHz and cpu7 at
2208 MHz, ns per decode, 4 or 8 runs each:

| | page seen once | right after the same page |
| --- | ---: | ---: |
| A55, before | 11 378 to 11 563 | 6626 to 6726 |
| A55, B | 11 367 to 11 785 | 6864 to 6970 |
| A76, before | 3309 to 3340 | 2488 to 2494 |
| A76, B | 3241 to 3272 | 2483 to 2491 |

The in-order A55 waits for every load, and its mispredictions cost less. So the refill depends on the
core, as the token table's prefetch already does: `in_order_core()` by the core's id in arm64 kernels,
out of order everywhere else. A switch at run time inside the loop cost the A55 200 to 250 ns on its own, the
compare more in the fast path's condition and the alternation on every sequence. Kept is a loop per
kind of core: `decode_page()` is inlined twice with `in_order` a constant, and the in-order copy for
arm64 is the loop of before, the same 1000 instructions in the NDK's build. Two copies are about 3.7 KB
more code in an arm64 kernel, from the instructions of that build, and each core runs one of them. Elsewhere `in_order_core()` is a constant and there is one
copy. Measured with the kept code, the A55 through `-DSEQLZ_IN_ORDER=1`, which picks the in-order loop
in userspace:

| | page seen once | right after the same page |
| --- | ---: | ---: |
| A55, before | 11 447 to 11 626 | 6647 to 6716 |
| A55, kept | 11 491 to 11 569, one run 10 304 | 6638 to 6737 |
| A76, before | 3311 to 3331 | 2481 to 2495 |
| A76, kept | 3240 to 3255 | 2476 to 2489 |
| x86-64 kernel, gcc, `zcomp_decompress()` before | 1995, 2001, 2008 | |
| x86-64 kernel, gcc, `zcomp_decompress()` kept | 1936, 1938, 1942 | |

The whole swap-in in that gcc kernel 4111 to 4130 before and 4050 to 4064 ns with it, `lz4` 1423 to 1431
in both, swap-out the same. The one A55 run at 10 304 ns has the same code as the others, not found why.
Not measured: the phone's own kernel, where a big and a little core run the same kernel.

Checked: the tests with both loops, `SEQLZ_IN_ORDER` 0 and 1, with ASan and UBSan, 16 KiB pages, the
spec decoder, the same bytes on the endian test, 60 s of fuzzing per target with each loop. Three
mutations fail the tests under the sanitizers: the alternation not reset after the slow path, no
refill at all, and the fast path without its input bound.

## seqlz's decoder for an in-order core: 15% fewer instructions, 0.7 to 0.8 µs less at cold p99 on the A55, kept

Status: kept, 2026-10-03. Now: 8 KiB table costs A55 cold reads in the phone kernel ("In the phone's own kernel"); 10-bit token table not kept ("The token table in 10 bits again"); TOK_VALUE_AT stays ("Five simplifications").

*On the Cortex-A55 the sequence loop of `seqlz_decode()` issued two instructions per cycle, so fewer
instructions were faster almost one for one.* `simpleperf` on the Mi 9T's little core showed 1.87 times
`lz4`'s instructions per page at an IPC of 0.99, and 18 of the about 60 instructions per sequence went
into unpacking the token: the offset class, its raw bits from a packed constant, the mask, the shift of
classes 4 and 5. Four changes, the format stays the same:

* The token table has entries of 4 bytes instead of 2, with what the decoder needs ready to use: the
  two shifts that bring the offset's raw bits into place, the bits of the whole sequence, `ll`, `ml`,
  and one bit for "a length value follows", which replaces two compares. 8 KiB instead of 4 KiB, once
  per device, not per CPU.
* The fast path does not check `nl` against the literals left. Its 16 byte copy stays inside the
  input; a page whose literals run past their end is rejected by the next sequence on the slow path,
  where every page ends. Without the new check there, ASan reports a heap overflow in the existing test.
* The room checks of the fast path are compares against precomputed limits.
* The tables are prefetched 8 lines per loop iteration, and a match is copied from `d - off` once
  computed: clang computed `d + 8 - off` anew for every load.

Per page of the decode loop on the little core, phone pages, `simpleperf stat` of 6 passes minus 1:

| step | instructions | cycles |
| --- | --- | --- |
| before | 17 842 | 16 976 to 17 308 |
| match copy from `d - off` | 17 542 | |
| room checks as compares, no `nl` check | 16 809 | 16 676 |
| prefetch 8 lines per iteration | 16 547 | 16 247 |
| token entries of 4 bytes | 15 539 | 15 776 |
| the length value flag in the entry | 15 129 | 15 797 |

The last step saved instructions but no cycles: the chain from one token's lookup to the next is the
limit there. `lz4` needs 9640 instructions and 11 874 cycles for the same pages.

Latency in the harness, A/B of the binary of `main` and this one, alternating, 5 rounds per core, each
run with `lz4`, Δ against `lz4` in ns with the smallest and largest of the 5 runs:

| pages | core | Δ cold p50 before / after | Δ cold p99 before | Δ cold p99 after |
| --- | --- | --- | --- | --- |
| desktop | little | 3481 / 2477 | 8677 [8547, 8818] | 7895 [7848, 7973] |
| desktop | big | 1745 / 1294 | 3955 [3903, 4249] | 3638 [3620, 3736] |
| phone | little | 2352 / 1847 | 7514 [7424, 7571] | 6787 [6756, 6849] |
| phone | big | 780 / 512 | 3673 [3301, 3812] | 3387 [3234, 3645] |

Cold p99 of `seqlz-fast-lit` against `lz4`'s is now 1.64 instead of 1.69 times on the little core with
desktop pages, 1.55 instead of 1.61 with phone pages. These runs have only the two codecs, so they are
lower than the 1.87 of the quick bench above, where `zstd` runs in between. The larger token table did
not cost cold reads: an 8 KiB table was slower once, see `docs/seqlz.md`, but that was 4096 entries of
2 bytes, indexed by 12 bits.

x86-64 gains too, the Ryzen 9 7950X with boost on, so only the A/B within a run counts: 19 656 instead
of 22 073 instructions per page in the decode loop, and Δ cold p99 against `lz4` -170 [-220, -90] ns
instead of -50 [-80, -40] on the desktop sample, -300 [-360, -270] instead of -240 [-260, -230] on the
phone pages. In these two codec runs `seqlz-fast-lit` is already faster than `lz4` at cold p99 on
x86-64, unlike in the four codec quick bench; why is not looked into yet.

## The next token before the copies: reads faster on both phone cores, kept

Status: kept, 2026-10-03. Now: Re-measured with 64-byte function alignment in "seqlz-fast on the phone": holds; it also made the two-stream decoder useless there.

*In `seqlz_decode()`, a sequence without a length value looks up the next token before it copies.* By
source line on the little core, the fast path waited for its own token: the entry was loaded right
before its fields were needed, and the match copy then waited for the offset. The next token's entry
only needs the bits after this sequence, known after its `drop`, so the lookup now goes before the
16 to 48 bytes of copies, which fill the time the load takes on an in-order core. The slow path looks
it up after its length values, as before.

In the harness, phone pages, `main` and this alternating, 5 runs per core, Δ against `lz4` in ns with
the smallest and largest of the 5:

| core | | `main` | this |
| --- | --- | --- | --- |
| little | cold p50 | 2169 [2147, 2202] | 2007 [1984, 2054] |
| little | cold p99 | 7364 [7225, 7454] | 7178 [6989, 7235] |
| little | warm p99 | 6614 [6568, 6679] | 6459 [6431, 6558] |
| big | cold p50 | 456 [379, 473] | 330 [275, 335] |
| big | cold p99 | 3204 [3086, 3398] | 3011 [2939, 3095] |
| big | warm p99 | 2363 [2344, 2374] | 2121 [2100, 2138] |

x86-64, the decode loop: 5800 instead of 5967 user cycles per page, the same instructions. The lookup
needs two more registers, and on arm64 two values go to the stack; the little core gains anyway.

**Tried and not kept: `copy_match()` with 16 bytes per round.** For runs with an offset of 1, 2 or 4
two stores per round, for offsets of 16 and more two loads, then two stores. On the little core 3.4%
fewer cycles per page and 6% fewer instructions, but cold p99 against `lz4` 7798 [7644, 7870] instead of
7400 [7268, 7646] ns and warm p99 6859 instead of 6630: the slowest pages have many short matches and
runs, and the extra loop and the check of the step are branches that mispredict there. Together with
the next token it was worse at p99 than the next token alone.
## The decoder with the page prefetched on the Mi 9T: `seqlz-1` 0.75 µs slower than `lz4` on the A55, not 4.1, byte tokens from a trained table not kept

Status: not kept, 2026-10-19. Now: current.

*Why did `seqlz-1` decode in 1.54 times `lz4`'s time on the A55 in a userspace loop over a sample?
The loop streamed the compressed pages without prefetching them, and zram's glue prefetches each page
before the decode (`bench_prefetch_page()`). With each page prefetched, kernel compile flags, p3,
µs per page on the A55 / A76: `seqlz-1` 7.35 / 2.84, `lz4` 6.60 / 2.63, 11% and 8% slower for 21%
fewer bytes. Without the prefetch `seqlz-1` was 11.55 on the A55: its two forward streams (literals,
then the bitstream behind them) defeat the A55's hardware prefetcher, `lz4`'s one stream does not.
With the prefetch the entropy coding of tokens and offsets buys 266 bytes per page (`seqlz`'s parse
in `lz4`'s format 1313 bytes, `seqlz-1` 1047) for 1.4 µs on the A55 and 0.4 on the A76, 190 and 665
bytes per µs. Four byte formats without a bit reader were built: the best, a token byte that indexes
a trained table of 255 (literal length, match length, offset class) triples inside `lz4`'s own
decoder, keeps 179 of the 266 bytes for 1.0 µs on the A55 and is slower than `seqlz-1` on the A76.
Not kept: no better than `seqlz-1` on the A55, worse on the A76, and one decode loop serves all cores
(#152).* Code: not committed; `abl.c`, `fwlz.c`, `bt.c`, `bytetok.c`, `btz.c`, `lzt_decompress.c`
(`lib/lz4`'s `LZ4_decompress_generic()` with the table), `lzs_decompress.c` in
`~/seqlz-corpus/research/2026-10-17-tools/research/`; log
`~/seqlz-corpus/research/2026-10-19-page-codec.md` (R6 to R16).

Setup: p3, 19 775 pages, one pass over all pages in slot order per run, median of 5 to 7 runs. Mi 9T,
A55 cpu2 at 1.8 GHz, A76 cpu7 at 2.2 GHz, clocks fixed, NDK r30 clang, `seqlz` and `lz4` with the
kernel's compile flags (the compile lines of `seqlz_kernel_seqlz`, `-O3`, `-falign-functions=64`)
in the last table; the earlier prototypes with `-O2`. PC: Ryzen 9 7950X at 4.5 GHz, gcc `-O2`.
"lz4fmt" = `seqlz-1`'s sequences written in `lz4`'s format, decoded by the kernel's `lz4`; "floor" =
`seqlz-1`'s sequences from arrays decoded before, only the copies timed.

**The prefetch.** ns per page, A55 / A76:

| decoder | bytes per page | pages streamed | each page prefetched | 64 pages in cache |
| --- | ---: | ---: | ---: | ---: |
| `seqlz-1` | 1047.0 | 11 547 / 2719 | 7352 / 2844 | 6242 / 2438 |
| `lz4` | 1335.3 | 7469 / 2423 | 6601 / 2634 | 5772 / 2297 |
| lz4fmt | 1313.1 | 6869 / 2223 | 5949 / 2440 | 4843 / 1924 |
| lzt, byte tokens, `lz4`'s decoder | 1133.0 to 1133.8 | 7850 / 2833 | 6947 / 3084 | 5926 / 2682 |
| lzs, lzt in 3 streams | 1138.6 | 12 232 / 2930 | 7413 / 3131 | 6346 / 2622 |

On the A76 the prefetch costs every decoder 0.1 to 0.25 µs. `lz4` gains 0.9 µs from it on the A55, not
explained. Before the prefetch, `simpleperf stat` on the A55 per decode, cycles / instructions / branch
misses / backend stall cycles: `seqlz-1` 20 800 / 12 193 / 95 / 12 710, lz4fmt 13 000 / 7352 / 83 /
7817, lzt 13 900 / 9616 / 120 / 7153. IPC 0.59, backend stalls 61% of `seqlz-1`'s cycles; 13.4% of the
samples at the shift after the refill load in `next_token_fast()`, 15.7% at the token table load that
waits on the refilled bits.

**Where the parse and the format stand**, pages streamed, ns per page, x86-64 / A55 / A76: floor 904 /
6493 / 1929, lz4fmt 924 / 7035 / 2232, `lz4` 1023 / 7636 / 2439, the copies of `lz4`'s own parse alone
1012 / 7038 / 2175, `seqlz-1` 1269 / 11 730 / 2765. `lz4`'s parse has 18% to 24% more sequences than
`seqlz-1`'s (195.8 against 165.8 per page on p3, 10-04 192.6 / 163.9, 24th September 267.9 / 216.7):
`seqlz`'s parse in `lz4`'s format decodes faster than `lz4`. The parse costs no time, the coding of the
sequences does.

**Byte formats without a bit reader**, pages streamed, ns per page, rows from three runs of the same day:

| format | bytes per page, p3 | x86-64 | A55 | A76 |
| --- | ---: | ---: | ---: | ---: |
| fwlz: fixed-width codes from a palette per page, coded literals | 1000.1 | 2726 | 19 294 | 5434 |
| fwlz, raw literals | 1079.1 | 1688 | 12 974 | 3589 |
| bt: one-byte tokens from a 1 KiB trained table, own decoder | 1132.3 | 1411 | 10 567 | 2810 |
| lzt: bt's tokens in `lz4`'s decoder, literal length cap 15 | 1133.8 | 1393 | 7827 | 2829 |
| `seqlz-1` | 1047.0 | 1268 | 11 566 | 2753 |
| `seqlz-2` | 972.0 | 1594 | 14 271 | 3283 |
| `lz4` | 1335.3 | 1020 | 7483 | 2429 |

lzt over the ten samples: 1144.1 bytes per page against lz4fmt 1316.5, `seqlz-1` 1048.9 and `lz4`
1337.5 (+9.1% over `seqlz-1`, -14.5% under `lz4`); the table was trained on p1, p2, p4 and 23rd
September, out-of-sample ratios the same. lzt's token takes 25 more instructions than `lz4`'s on x86-64,
field extraction and offset assembly (about 14 instructions for the offset, one load in `lz4`); on arm64
a field is one `ubfx`, which is why the A55 pays little and the A76 a lot. Two tiers of byte tokens
(240 one-byte, 16 × 256 two-byte) get 1097.8 on p3, +4.9% over `seqlz-1`, with a 16 KiB table: bad for
cold reads, not timed. Three streams (lzs: tokens, extension bytes and offsets, literals) gave nothing
on x86-64 and the A76 and cost the A55 56% without the prefetch.

Not measured: the byte formats in zram on the phone; why `lz4` gains from the prefetch on the A55;
whether the glue's prefetch comes early enough in the phone's kernel.

## The worst case at every level: real pages cost most at level 3, 1.15 times p99 to compress and 1.62 to decode; a decode in registers, not kept

Status: measurement, 2026-10-24. Now: current.

*How slow can a page be at each level, now that level 3 has its lazy matcher, a table of the page's own
and the deltas? `seqlz-worst --level` and `COST_LEVEL` made the search of 6 October work at every level.
Real pages stay the costliest at level 3: 316 541 instructions to compress (1.15 times p99, 3.4 times
p50) and 127 140 to decode (1.62 times p99); half an hour of fuzzing from made-up pages found less. They
are tables of records: hundreds of sequences of one or two literals and a match below 8 bytes. To
compress, level 3 does fixed work per sequence (about 190 instructions more than level 2). To decode,
the deltas at a distance of 5 to 7 make each `add4()` of `undelta_fast()` load what the one before just
stored, in part, which the core cannot forward: 2.94 times level 2's cycles for 2.05 times its
instructions on x86-64. The 16 bytes in registers instead: 36% fewer cycles on that page on x86-64; on
the Mi 9T 3.4% faster on the A76 for the worst pages, 1% to 2% slower on the A55, about zero with the
phone's mix. Not kept: nothing per page on the phone, for about 40 more lines in the decoder's fast
path. Merging the compressor's two walks over the records was not built either: the second needs the
delta the first picks, so the pricing would move into `encode_seq()`, more code in the matcher's loop.*
Code: at the tag `three-levels`, `tools/seqlz-worst/`
(`--level`, `COST_LEVEL`, `seqlz_1_cost_fuzz` and `seqlz_3_cost_fuzz`), the test of every delta
distance (`test/seqlz_test.cpp`, `seqlz_test_delta_distances`); the register version not committed;
branch `seqlz-worst-levels`.

**Instructions per page**, `seqlz-worst --level <n> count`, x86-64, gcc 16.2.1, the ten samples together,
decode only of pages below 3625 bytes, which zram keeps compressed:

| level | compress p50 | p99 | max | decode p50 | p99 | max |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 53 077 | 114 410 | 160 666 | 18 656 | 37 607 | 61 673 |
| 2 | 58 176 | 172 491 | 184 510 | 20 938 | 52 291 | 63 096 |
| 3 | 93 289 | 276 209 | 316 541 | 22 830 | 78 674 | 127 140 |

**The searches**, `cost_fuzz.c` as on 6 October: seeded with the 512 made-up pages of `seqlz-worst pages`
(the decoder's target with them compressed at level 3, `make_seeds`' level-3 pages and `seqlz-worst
--level 2|3 streams`), 3 rounds of 10 minutes with the fine buckets from 1% below the best so far, 4
libFuzzer workers per target (2 for `lz4`), all six side by side next to three other jobs. The
sequence target crashed in libFuzzer's `-fork` mode (in `GlobalEnv::secondsSinceProcessStartUp`, not in
seqlz) and ran with `-jobs` instead. Best found, instructions, the clang build of each target; then the
found pages counted as the real ones, gcc:

| target | from the seeds | found, clang | real max, clang | found, gcc | real max, gcc |
| --- | --- | --- | --- | --- | --- |
| level 1 compress / its decode | 125 634 / 59 792 | 133 657 / 62 703 | 152 596 / 66 038 | 140 178 / 55 568 | 160 666 / 61 673 |
| level 2 compress / its decode | 163 735 / 61 987 | 167 660 / 65 605 | 163 975 / 66 039 | 189 594 / 67 435 | 184 510 / 63 096 |
| level 3 compress / its decode | 264 390 / 101 773 | 308 616 / 115 725 | 350 804 / 128 316 | 300 258 / 105 478 | 316 541 / 127 140 |
| `lz4` compress / its decode | 83 635 / 37 139 | 83 923 / 41 917 | | | |
| decoder on any valid page | 125 887 | 129 454 | | | |
| level 3 from sequences, decode | 38 733 | 114 993 | | 119 915 | |

Level 2 found a little more than real pages, 1.10 and 1.29 times p99 (6 October: 1.14 and 1.59 with
clang). Level 3 kept climbing, but from made-up pages it did not reach the real record tables: they need
a match at just the right offset after nearly every literal, deltas that pay and an own table that pays.

**Why level 3 compresses those pages slowly.** The costliest page (zram0-2026-09-24), 799 sequences, 779
with one literal: 319 600 instructions at level 3 against 166 700 at level 2, per `perf`:
`compress_own()` 197 000 against `compress_block()`'s 160 000 (the records, a lazy look for each match
below 20 bytes, the step back: 46 per sequence), `seqlz_delta_literals()` 87 000 (two walks over the
records, pricing, then moving and subtracting: 109 per sequence), `seqlz_code_own()` 32 000. In cycles
2.13 times level 2 for 1.92 times the instructions: no stall. On all of p3, per page, level 3 is 102 000
instructions against 62 000: `compress_own()` 65 300 (level 2's matcher and encoder 53 400),
`seqlz_code_own()` 19 500 (7 900), `seqlz_delta_literals()` 16 300, of it at least 40% the pricing
of every 5th literal, about 25 instructions each for 151 of them per page and 30 per record for 121.
69% of p3's pages end without a delta and 56% with raw literals, and pay for the pricing all the same.

**Why level 3 decodes those pages slowly.** The costliest page (zram0-2026-09-28), 679 sequences, the
delta of the last offset, offsets below 8. Per decode, x86-64, `perf stat` with `ls_bad_status2.stli_other`
(a load that cannot be forwarded from an older store): level 2 63 734 instructions, 23 736 cycles,
1186 such loads; level 3 130 636, 69 685, 5368. `undelta_fast()` adds back 16 bytes per sequence, at a
distance of 5 to 7 with four `add4()`, and each loads 4 bytes of which the `add4()` before stored some.
At 4, at 8 and from 16 on, the loads find whole stores or bytes before d, and forward.

**The 16 bytes in registers**, `undelta_fast()` from the deltas at lit straight into d: below 8 the dist
bytes before d from one load, the rest with shifts of the result; 8 to 15 the first word from memory, the
second from the bytes before d and the first word; from 16 on two loads before d. On that page 132 545
instructions, 43 696 cycles, 1858 such loads (-36% cycles, +1.5% instructions). Mi 9T, zram in its own
kernel, `BUS=1`, 3 rounds, level 3, µs per page, `a` and `a2` `main` built twice, `b` registers, `c`
registers only at 5 to 7 and 9 to 15:

| pages | codec | A55 warm | A55 cold | A76 warm | A76 cold |
| --- | --- | --- | --- | --- | --- |
| the 400 costliest to decode of the ten samples | `a` / `a2` | 39.46 / 39.23 | 66.10 / 64.65 | 14.72 / 14.70 | 18.48 / 18.99 |
| | `b` | 40.18 | 66.79 | 14.22 | 18.63 |
| | `c` | 40.72 | 67.40 | 14.54 | 18.35 |
| p3, 19 775 pages | `a` / `a2` | 15.68 / 15.61 | 38.71 / 37.98 | 5.71 / 5.72 | 9.82 / 10.12 |
| | `b` | 15.79 | 38.20 | 5.69 | 9.99 |
| | `c` | 15.83 | 38.65 | 5.78 | 10.08 |

A first run of `a`, `a2` and `b` gave the same: A76 worst pages 14.17 against 14.73 / 14.72, A55 39.80
against 39.13 / 39.45. With two thirds of the reads on the A76, `b` is about zero per page on the phone;
the A55 is in-order and pays for the longer chain of shifts. Not kept: about zero on the phone, and
more code than the four `add4()`.

Not measured: the kernel VM; pricing the deltas in `encode_seq()`.

## The worst case: the slowest pages found cost 1.3 times the p99 of real ones, as for `lz4`

Status: measurement, 2026-10-06. Now: all three levels searched on 24 Oct ([the worst case at every level](#the-worst-case-at-every-level-real-pages-cost-most-at-level-3-115-times-p99-to-compress-and-162-to-decode-a-decode-in-registers-not-kept)); offset classes and tables changed 14 Oct.

*How slow can a page be? plan.md's Phase 4 wants the bound stated and measured.* The work is bounded by
construction: the matcher moves forward at every position, with or without a match, and extends a
match at most to the start of the literals before it and to the end of the page; the decoder stops
after at most `PAGE / 4 + 1` sequences, and each copies at most what is left of the page. What the
constants come to was measured with `tools/seqlz-worst/worst.c`. It counts instructions, branch misses
and cycles in user space with `perf_event_open`; instructions are the same also on a busy machine, which
time is not. On the A55 a single run's cycles can be 5 times the others, also for the same page, so the
cycles below are medians over the 16 pages of a kind, and the instructions are the bound.

**The slowest pages found, and why they are slow.** Made-up pages of 9 kinds, 16 of each per parameter,
512 in all (`seqlz-worst pages`), and three searches with `tools/seqlz-worst/cost_fuzz.c`, a
fuzz target that makes cost coverage, as PerfFuzz does: the instructions of a call pick one of 2048
functions, so a page that costs more than any before is new to the fuzzer. 30 libFuzzer workers for
about an hour together, on the compressor, on the decoder with a compressed page as input, and on the
decoder with a list of sequences as input, which `seqlz_encode()` turns into a valid page, so that a
mutation changes a sequence instead of breaking the Huffman code. Two things made the first runs
useless: seqlz built with the fuzzer's coverage counters cost 3.6 times as much on one page and 6.6
times on another, so the search climbed the wrong order, and buckets of 1024 instructions were too
coarse to climb at all. Without the counters in seqlz, and with buckets of 16 instructions above the
best known cost, the searches found pages 1.3% to 4.2% costlier than the made-up ones. Looking at what
those pages are gave two kinds by hand that cost more than anything found:

* **`records`**, the most for the compressor: records of 18 literals and 4 bytes that are the same in
  every record. The literals are drawn with a weight of 2^(-0.9 * their code length in literal table
  5): they code, but with as many bits as still pays, and every literal costs the whole way, the
  position tried, counted in 8 tables, coded. 18 literals need a length value each time. And the 4
  bytes match the record before at the last offset, which only the repeat check finds, 105 of the 180
  matches have just these 4 bytes: the shortest matches, so the most sequences for the bytes they cover.
  The costliest page of the second desktop dump is such a table of records, with 4-byte matches at the
  last offset.
* **`escaped`**, the most for the decoder: 6 literals and a match of 5 at an offset below 8, again and
  again. No token with 6 literals and a match of 5 has a code, they are too rare, so 344 of 372 tokens
  are escapes, a refill and 12 bits each, every match goes through the pattern copy, and the 2221
  literals are coded.

Instructions per page, against the samples of 20 000 pages of the dumps, without the same-filled pages
zram never passes on, decode only of pages below 3625 bytes, which zram keeps compressed; x86-64 with
gcc, arm64 with the NDK's clang:

| pages | compress p50 | compress p99 | compress max | decode p50 | decode p99 | decode max |
| --- | --- | --- | --- | --- | --- | --- |
| x86-64, desktop 1 | 61 714 | 146 649 | 171 088 | 22 800 | 46 950 | 58 623 |
| x86-64, desktop 2 | 76 728 | 164 569 | 173 102 | 26 790 | 47 627 | 65 226 |
| x86-64, phone 10-03 | 41 498 | 148 579 | 170 110 | 16 830 | 42 500 | 53 961 |
| x86-64, phone 10-04 | 49 957 | 159 830 | 170 140 | 18 382 | 44 326 | 54 080 |
| x86-64, made-up | 114 372 | 175 656 | 175 956 | 40 148 | 74 164 | 74 317 |
| arm64, phone 10-04 | 41 459 | 123 931 | 129 708 | 13 156 | 35 090 | 40 645 |
| arm64, made-up | 88 945 | 136 119 | 136 439 | 30 755 | 56 404 | 56 515 |

Compressing costs at most 2.3 to 4.2 times the median page of a dump, and the costliest real pages are
within 2% of the costliest made-up ones on x86-64, 5% on arm64. Decoding costs at most 4.0 and 4.3 times
the median of the phone, `escaped` 14% more than any real page on x86-64, 39% more than any of the
phone's on arm64.

In time on the Mi 9T, cycles, the real pages with the median cycles of the costliest made-up kind:

| | compress p50 | compress p99 | costliest made-up | decode p50 | decode p99 | costliest made-up |
| --- | --- | --- | --- | --- | --- | --- |
| A55 | 42 130 | 123 528 | 129 581, `records` 17 | 12 548 | 33 971 | 43 484, `escaped` 7 |
| A76 | 20 750 | 46 562 | 55 140, `alphabet` 4 | 6 677 | 15 977 | 20 102, `escaped` 3 |

On the A55 the slowest compression takes 72 µs at 1.8 GHz, 1.05 times the real p99, the slowest decode
24 µs, 1.3 times. Most of zram's cold read, 61 µs on average on the A55, are misses, not the decode;
with the 17 µs its decode takes more than the median page's, the slowest page would read in about 78
µs, an estimate, not measured.

`lz4` has the same spread. Both codecs on the made-up pages and on phone 10-04,
`seqlz-bench-interleaved` on the A55, median time per page of 5 loops:

| | real p50 | real p99 | slowest made-up | slowest / p50 | slowest / p99 |
| --- | --- | --- | --- | --- | --- |
| `lz4` compress | 15.3 µs | 34.9 µs | 42.7 µs, `alphabet` 8 | 2.8 | 1.22 |
| `lz4` decode | 5.6 µs | 11.9 µs | 18.6 µs, `alphabet` 2 | 3.3 | 1.57 |
| `seqlz-fast-lit` compress | 23.2 µs | 68.4 µs | 86.3 µs, `skewed` | 3.7 | 1.26 |
| `seqlz-fast-lit` decode | 8.1 µs | 21.0 µs | 27.9 µs, `escaped` 5 | 3.5 | 1.33 |

**The decoder on pages it only gets from a damaged zram**, valid pages the matcher never writes,
written from chosen sequences (`seqlz-worst decode`), the most instructions of each kind's 16
pages, cycles the median:

| kind | sequences | x86-64 instructions | arm64 instructions | A55 cycles | A76 cycles |
| --- | --- | --- | --- | --- | --- |
| as many sequences as fit, 4 bytes each | 1023 | 75 890 | 49 465 | 35 842 | 15 466 |
| the same, offsets of 12 bits | 1023 | 75 186 | 48 948 | 35 232 | 14 204 |
| every token escaped | 834 | 105 234 | 70 559 | 46 696 | 25 927 |
| offsets below 8, 4 bytes, escaped | 1022 | 150 047 | 107 099 | 71 468 | 38 155 |
| only literals, long codes | 1 | 39 937 | 32 984 | 30 138 | 11 541 |
| 4 coded literals, then a match of 4 | 512 | 66 875 | 48 382 | 38 003 | 18 466 |
| length values for `ll` and `ml` | 82 | 18 166 | 14 997 | 10 926 | 4 579 |
| short sequences of random shape | 680 | 68 591 | 47 600 | 38 523 | 22 265 |

The most is a match of 4 bytes at an offset below 8 for every sequence, all escapes: 107 000
instructions on arm64, 1.9 times `escaped`, 71 500 cycles on the A55, 40 µs, still below the slowest
compression. The search on sequences found 1.3% more than that stream as it started from it, 158 890
instructions with clang against 156 823. Inputs that are not valid end early; `fuzz/afl.sh` stops any
input after 1 s, and none of the decoder's targets had one in 3.8 billion inputs.

**The other codecs, searched the same way: `seqlz-fast-lit` has the smallest worst case against its
own p99.** `cost_fuzz.c` with `-DCOST_CODEC=bench_codec_<codec>` calls any codec of
`bench/kernel_codecs/zram_codec.h` as zram does, with the kernel's flags and zram's default level: the
compressor's instructions, and the decoder's on what it wrote if that is below 3625 bytes, which zram
keeps compressed. One search per codec, 7 to 9 libFuzzer workers, 3 rounds of 10 minutes with the base
of the fine buckets 1% below the best so far, seeded with made-up pages only: the 512 of
`seqlz-worst pages`, 20 of `records` and `escaped`, 60 for `zstd` and 24 rebuilt from the
sequences `lz4` found in real pages, with new literals. `zstd` needed its own: a fuzzer that changes
bytes rarely gets it past raw literals and its predefined tables, the pages that cost most are a few
byte values with rare other ones strewn in, so that the literals are Huffman coded in 4 streams and
the lengths and offsets get tables of their own. A search seeded with real pages too found up to 4%
more, 18% for `lzo-rle`'s decode, but those pages are made of real data.

The costliest page of each codec and objective is in `tools/seqlz-worst/pages/`, its instructions with
all four codecs in `instructions.tsv`. None of the 8 pages shares a 16-byte window with 4 or more
different bytes with any page of the dumps, the resident pages or the corpus the tables were trained on.
Instructions, clang, each page in a process of its own, against the 80 000 pages of the four samples,
decode only of pages that zram keeps compressed:

| codec | compress p50 | p99 | max | costliest found | / p99 | decode p50 | p99 | max | costliest found | / p99 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `lz4` | 27 499 | 67 538 | 85 996 | 84 673 | 1.25 | 11 612 | 21 852 | 37 177 | 56 306 | 2.58 |
| `lzo-rle` | 27 556 | 72 848 | 96 757 | 105 773 | 1.45 | 15 446 | 33 255 | 55 618 | 57 756 | 1.74 |
| `zstd` 3 | 152 316 | 346 973 | 400 506 | 431 955 | 1.24 | 54 647 | 106 322 | 146 343 | 169 935 | 1.60 |
| `seqlz-fast-lit` | 61 521 | 164 794 | 184 486 | 188 090 | 1.14 | 23 706 | 50 495 | 69 392 | 80 394 | 1.59 |

* Against its own p99 `seqlz-fast-lit` has the smallest worst case of the four, 1.14 for compress and
  1.59 for decode, `zstd` 1.60. `lz4`'s decode has the most, 2.58.
* In instructions `seqlz-fast-lit`'s worst compress is 2.2 times `lz4`'s and 0.44 times `zstd`'s, its
  worst decode 1.43 times `lz4`'s, 1.39 times `lzo-rle`'s and 0.47 times `zstd`'s, the same order as
  the medians.
* `lz4`'s costliest decode is the same weakness as `escaped`: 1020 matches of 4 bytes and 13 literals,
  offsets 2 and 4 most, and below 8 `lz4` takes its slower copy for overlapping matches. The page has 3
  different bytes.
* For `lz4`'s compression the search stayed 1.5% below the costliest real page.

The 8 pages with each codec, instructions compress / decode, 0 where zram stores the page as it is:

| page | `lz4` | `lzo-rle` | `zstd` 3 | `seqlz-fast-lit` |
| --- | --- | --- | --- | --- |
| `lz4-compress` | 84 673 / 24 103 | 92 023 / 0 | 315 564 / 98 486 | 171 639 / 79 656 |
| `lz4-decode` | 52 867 / 56 306 | 19 195 / 16 396 | 52 390 / 27 203 | 31 275 / 17 627 |
| `lzo-rle-compress` | 79 884 / 0 | 105 773 / 0 | 380 695 / 75 456 | 118 468 / 0 |
| `lzo-rle-decode` | 54 025 / 35 704 | 65 857 / 57 756 | 241 956 / 83 766 | 91 008 / 33 735 |
| `zstd-compress` | 64 788 / 30 214 | 69 275 / 41 604 | 431 955 / 135 991 | 163 071 / 57 022 |
| `zstd-decode` | 58 791 / 33 547 | 64 617 / 46 239 | 419 741 / 169 935 | 159 175 / 60 281 |
| `seqlz-fast-lit-compress` | 80 424 / 0 | 99 128 / 0 | 367 411 / 79 354 | 188 090 / 59 880 |
| `seqlz-fast-lit-decode` | 84 634 / 24 155 | 91 820 / 0 | 310 223 / 96 864 | 171 457 / 80 394 |

## A page ends where its bits end: no damaged page with bytes or bits too many decodes, 0.1 µs on the A55, kept

Status: kept, 2026-10-08. Now: src/seqlz.c split ("seqlz.c split in three"); the stream-end check became lit_stream_ends() ("The kernel copy's long functions split"). Verdict current.

*Until now the bits and bytes after a page's last code were ignored, and a literal stream could be
longer than its codes. zram stores no checksum, so that let damaged pages through that a strict check
catches, and `lz4` rejects input it did not use. Now a page and each of its literal streams must end in
their last byte, with the bits after the last code 0, and a stream without literals has size 0 (#126).
The compressor wrote such pages already; its bytes did not change. Same time in the kernel VM, on the
phone's A55 0.07 to 0.10 µs more per warm read.* Code: `src/seqlz.c`, the end of `decode_page()` and of
`decode_literals()`; both reference decoders; docs/format.md.

**The first version rejected valid pages.** It read a literal stream's bits after its last code from
the decoder's 64 bits. Those hold the stream's next 8 bytes with a 1 in the lowest bit that marks how
far it read, and when exactly the stream's last 8 bytes are in them, its last bit is that 1. 3 of the
60 000 pages of three dumps hit that, and the kernel VM's first boot on the first desktop dump stopped
at them. The tests, the fuzzers and 4000 synthetic pages did not: it takes 57 bits read after the last
refill, five codes of 10 bits and 7 bits of the first byte, which needs codes of different lengths.
The check now reads those bits from the page, `test/seqlz_ref_test.cpp` has pages of 9 and 10 bit
codes made by hand that hit it, and every page of the three dumps decodes again.

**Kernel VM**, `tools/zram-vm/run.sh` at `986c24e0fe44`, `MODE=swap`, 20 000 pages per dump, CPU 2 at
a fixed 4.5 GHz, boost off, `main` and this change, both kernels built first, 3 boots each per dump in
turns. The swap-in, µs, first dump / second dump:

| | `main` | strict |
| --- | ---: | ---: |
| `lz4` | 3.217 / 3.267 | 3.210 / 3.270 |
| `seqlz-fast` | 3.577 / 3.703 | 3.567 / 3.697 |
| `seqlz-fast-lit` | 3.737 / 3.993 | 3.737 / 4.000 |

Within 0.01 µs; the boots of one kernel differ by up to 0.03 µs.

**Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, 20 000 pages of the second phone dump, 3
rounds, two copies of `main` (`ma`, `mb`) and this change (`st`), the warm read in µs:

| | `ma` | `mb` | `st` |
| --- | ---: | ---: | ---: |
| A55, `seqlz-fast` | 11.20 | 11.20 | 11.27 |
| A55, `seqlz-fast-lit` | 12.15 | 12.18 | 12.25 |
| A76, `seqlz-fast` | 3.98 | 3.95 | 3.93 |
| A76, `seqlz-fast-lit` | 4.36 | 4.38 | 4.36 |

On the A76 the same. On the in-order A55 0.07 to 0.10 µs more, 0.6% to 0.8%, where the copies of
`main` differ by at most 0.03: the checks at the end of each of the 8 streams and of the bitstream. The
writes are the same, within 0.08 µs. The cold reads move by up to 1.5 µs between rounds on the A55;
`st`'s are inside the ranges of the copies' rounds, for `seqlz-fast-lit` 0.6 µs above their means.

## The own literal table's lookup tables prefetched before its parse: level 3's cold reads 0.55 µs faster on the A55, kept

Status: kept, 2026-10-31. Now: removed with level 3 on 1 Jan 2027 ([one level](format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)). Before: current; the parse and the fill [made faster](#the-own-literal-tables-parse-and-fill-made-faster-little-left-without-a-format-change-the-fill-8-of-a-build-with-gcc-and-1-with-clang-not-kept), not kept.

*Every read of a page with a literal table of its own builds the decoder's table from the page's
description, `read_own_table()`. In zram on the Mi 9T that takes about 4.3 µs per build on the A76, 2.5
times the 1.7 µs measured warm in user space on 15 October, about 9% of level 3's read time there. Each
step of the parse looks up `seqlz_tables.own.quad[]` and waits for it, so on a cold read the misses of
its 16 lines come one after the other; the fixed literal tables were prefetched before the decode, the
own one not. Prefetching `quad[]` and `decode[]` makes level 3's cold reads 0.55 µs faster on the A55, in
two runs and with both copies below both of `main`; on the A76 0.24 µs, but its two copies differ by 0.47.
The same bytes, the encoder does not change. Also writing the 2 KiB of the output page that take the
table first, a prefetch for writing, gave nothing more.* Code: `read_lit_header()` in
`src/seqlz_decompress_literals.c`; branch `own-table-prefetch`; issue #291.

**Where the time goes.** `simpleperf record -e cpu-cycles:k` around one `zramphone` run, level 3, 20 000
pages of the second phone dump, of which 17.6% have a table of their own (`main` of `7cf4faa`), each page
written 3 times and read 6 times: `read_own_table()` is 2.91% of the A76's kernel cycles, 6.82 × 10⁹, and
2.30% of the A55's, 18.43 × 10⁹. Per build, 3514 pages times 6 reads, that is about 9 400 cycles on the
A76 and 20 000 on the A55, where the profile slowed the cold reads too, 51.6 instead of 37 µs. The other
functions of the decoder show as `$x`, the arm64 mapping symbol, not by name. On x86-64 in user space,
`perf record` of 5 warm decodes of p3 at level 3 puts 3.1% of the cycles in `read_own_table()`, 52.4% in
the decoder as a whole; `own_fill()`, which writes the 1024 entries 8 bytes at a time, is a small part.

**The Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, 4 rounds, 20 000 pages of the second
phone dump, NDK r21e's clang 9, level 3 only, `main` (`7cf4faa`) as `a` and `a2`; write / warm read /
cold read in µs. First run, `p1` the prefetch of `quad[]` and `decode[]`, `p2` also the output page:

| | A55 | A76 |
| --- | --- | --- |
| `a` | 48.32 / 15.29 / 36.70 | 18.36 / 5.57 / 9.74 |
| `a2` | 48.33 / 15.36 / 37.93 | 18.40 / 5.52 / 9.68 |
| `p1` | 48.40 / 15.20 / 36.65 | 18.44 / 5.59 / 9.30 |
| `p2` | 48.25 / 15.31 / 38.52 | 18.37 / 5.58 / 9.75 |

Second run, `p1` built twice:

| | A55 | A76 |
| --- | --- | --- |
| `a` | 48.37 / 15.28 / 37.84 | 18.39 / 5.57 / 9.78 |
| `a2` | 48.40 / 15.35 / 38.04 | 18.40 / 5.61 / 10.02 |
| `p1` | 48.38 / 15.26 / 37.30 | 18.44 / 5.53 / 9.43 |
| `p1b` | 48.50 / 15.27 / 37.49 | 18.46 / 5.65 / 9.90 |

The writes do not run the changed code; their 0.1 µs is where the code lands.

Not measured: the kernel VM; why the build costs 2.5 times as much in zram as warm, beyond the misses
of `quad[]`; a faster parse.

```sh
# the profile: phone.sh with simpleperf record around zramphone, report while the module is loaded
taskset 80 simpleperf record -e cpu-cycles:k -o perf.data ./zramphone pages 1 seqlz-a-3
simpleperf report -i perf.data --sort symbol
BUS=1 COOL=45 ROUNDS=4 CODECS="seqlz-a-3 seqlz-a2-3 seqlz-p1-3 seqlz-p1b-3" tools/zram-phone/run.sh \
    ~/seqlz-corpus/phone-dump/p2-sample20000.pages out/run out/a/seqlz_a.ko out/a2/seqlz_a2.ko \
    out/p1/seqlz_p1.ko out/p1b/seqlz_p1b.ko
```

## The own literal table's parse and fill made faster: little left without a format change, the fill 8% of a build with gcc and 1% with clang, not kept

Status: not kept, 2026-10-31. Now: current.

*After [the prefetch of its lookup tables](#the-own-literal-tables-lookup-tables-prefetched-before-its-parse-level-3s-cold-reads-055-µs-faster-on-the-a55-kept),
how much faster can `read_own_table()` get? On x86-64, warm, a build takes 2 227 cycles, 7 708
instructions and 24.3 branch misses; the parse is 1 587 cycles of it, 84 steps of about 19 cycles each,
`own_fill()` the rest. The parse is a serial chain, each step waits for the lookup before, and its
misses are where a run comes alone, in 9 of the 84 steps. Breaking the chain of `count[]` in memory saves
45 cycles; doing the runs without a branch, decoding two lengths always and undoing the second at the
end, or a wider `quad[]` cost more instructions, more cache in zram or save about 2 instructions per
step, and were not built. `own_fill()` with a constant number of 8-byte stores per byte for each length
gives the same tables: 8% fewer cycles per build with gcc 16.2.1 at `-O3`, 1% with clang 22.1.8, which
also misses 3.7 branches more. The phone's module is built with clang; not kept, not timed on the phone.*
Code: `read_own_table()`, `own_fill()` in `src/seqlz_decompress_literals.c`; the variants and the harness
not committed; issue #291.

**The harness.** The 9 083 pages of p2, p3 and the desktop sample of 23rd September whose block at level
3 has a table of its own (`89553c6`), their descriptions copied out, `read_own_table()` on all of them
21 and 1 times, `perf stat -e cycles:u,instructions:u,branch-misses:u`, the difference per build; Ryzen
9 7950X, CPU 2 at a fixed 4.5 GHz, boost off. The tables and ends of each variant, of the valid
descriptions and of 64 copies of each with one bit flipped, compared by hash against `main`'s.

| variant | cycles | instructions | branch misses |
| --- | ---: | ---: | ---: |
| `main`, gcc `-O2` | 2 227 | 7 708 | 24.3 |
| without `own_fill()`, the parse alone | 1 587 | 4 958 | 16.5 |
| the parse with `count[]` in a register (wrong tables, timing only) | 1 557 | 4 658 | 16.8 |
| `own_fill()` with a constant store count per length, gcc `-O2` | 2 086 | 6 783 | 24.4 |
| `main`, gcc `-O3` | 2 284 | 7 333 | 24.4 |
| the same fill, gcc `-O3` | 2 097 | 6 443 | 24.2 |
| `main`, clang `-O3` | 2 372 | 6 504 | 24.2 |
| the same fill, clang `-O3` | 2 352 | 6 178 | 27.9 |

Per build the parse takes 83.6 steps: 46.9 decode two lengths with one lookup, 8.6 are runs alone, and
10.5 refill the bits; 121.9 bytes get a code, from 60.1 bytes of description.

Not measured: the phone; why the build costs 2.5 times as much in zram as warm, beyond the misses of
`quad[]`.

## The literal decoder without pointers past the block, the own table's reader without its mask: the same blocks, within 2% of the cycles, kept

Status: kept, 2026-12-25. Now: current, in the VM the same time as before.

*A review of the book found that on a damaged block the literal decoder makes pointers behind the end of
the block. Nothing is read through them and the block is rejected, but C does not define them. Fixed: gcc
needs 1.5% to 2.1% more instructions per page with coded literals, clang 1.9% to 2.6% fewer, and the
cycles differ by less than 2%.* Code: `lit_refill()`, `lit_refill_tail()`, `lit_stream_sizes()`,
`read_own_table()` in `src/seqlz_decompress_literals.c`.

**The pointers.** There were two places. `lit_stream_sizes()` calculated the start of each stream before
the check that all of them are in the block, up to 17 653 bytes past the end in 200 000 damaged blocks.
And `lit_refill()` moved a stream on by up to 7 bytes per refill also behind the end, 248 bytes in a block
made for it. Now the sizes are checked first, and `lit_refill_tail()` stops a stream at the end with one
bit used, so that `lit_stream_ends()` rejects it.

**The mask.** `read_own_table()` cleared the bits that were loaded but not counted in `avail`. The next
refill loads the same bytes to the same place, and the check of the last byte's padding uses only counted
bits, so the mask did nothing.

**Three ways to write the check in `lit_refill()`**, instructions per page of p3 at level 2 (the refill
alone, without the other changes):

| | gcc 16.2.1 | clang 23.1.8 |
| --- | ---: | ---: |
| before | 29 888 | 35 993 |
| `end - *ip < 8 + (used >> 3)` | 31 121 | 36 230 |
| `end - *ip < 15` | 30 777 | 35 449 |
| `*ip > last`, `last` once per block, kept | 30 450 | 34 957 |

All changes together, per page with coded literals, cycles as the best of 5 rounds, two runs each:

| | gcc before | gcc now | clang before | clang now |
| --- | ---: | ---: | ---: | ---: |
| level 2, p3, instructions | 29 888 | 30 524 | 35 993 | 35 074 |
| level 2, `zram0`, instructions | 28 730 | 29 245 | 34 540 | 33 814 |
| level 3, p3, instructions | 37 475 | 38 052 | 42 097 | 41 258 |
| level 3, `zram0`, instructions | 31 484 | 31 978 | 37 033 | 36 327 |
| level 2, p3, cycles | 8505, 8626 | 8563, 8649 | 9269, 9209 | 9152, 9123 |
| level 3, p3, cycles | 10 513, 10 539 | 10 525, 10 578 | 11 358, 11 393 | 11 159, 11 189 |

**Setup.** User space on the Ryzen 9 7950X, `-O2`, the clock not fixed, on the 20 000-page samples, only
the pages whose literals are coded and that compress below 3625 bytes, 6 413 to 9 732 of them. The old and
the new decoder agree on 9 million damaged blocks, on whether they are valid and on their bytes, and a copy
with assertions had no pointer outside of the block in 4.5 million of them.

**In the kernel VM** (26 Dec, gcc, 3 boots, p3, p5, `zram0`, `zram0-2026-09-24`, 4.5 GHz) the decoder before the change and after it are within 0.8% of each other in every write and swap-in, a second
copy of the new one within 1.3%. So there is no cost.

Not measured: the phone. The A55 is the one to look at, as it cares the most about
instructions, but the phone's module is built with clang, where there are fewer.

## Five simplifications measured in the VM and on the phone: the literal streams as arrays kept, four not

Status: partly kept, 2026-10-10. Now: current.

*Five places where the code is more complex than it has to be, for a speed that was measured on the
old decoder, in userspace, or not at all: `decode_literals()` with 8 streams written out by name
(`i0` to `i7`, `b0` to `b7`), `prefetch_lines()` with 8 prefetches per iteration, `copy_match_fast()`
with 5 stores before its loop, the token entry's bit `TOK_VALUE_AT`, and 8 literal streams instead
of 4. Measured as backends of one kernel next to a second copy of the same source, and on the Mi 9T
next to a second module of `main`. Kept: the streams as arrays, 105 lines less; the A55 reads coded
pages 0.1 µs faster with it. Not kept: the prefetch loop costs the A76 0.8 µs in cold reads of coded
pages, without `TOK_VALUE_AT` the A55 reads raw pages 0.2 µs slower, both within the VM's noise; the
loop in `copy_match_fast()` and 4 streams are slower with gcc and clang in the VM.* Code:
`decode_literals()` in `src/seqlz_decompress.c`.

**Kernel VM**, `tools/zram-vm/run.sh` with `VARIANTS`, `MODE=swap`, the backend's prefetch, CPU 2 at a
fixed 4.5 GHz, boost off, 3 boots per kernel, 20 000 pages per dump. At most 8 codecs fit into one
boot, so two kernels, A and B, each with `seqlz`, `seqlz-lit` and `same`, the same source again. The
mean over the boots minus `seqlz`'s or `seqlz-lit`'s, in µs, swap-out / warm swap-in / flushed
swap-in:

| | gcc 16.2.1, first desktop dump | gcc, second phone dump | clang 22.1.8, first desktop dump | clang, second phone dump |
| --- | --- | --- | --- | --- |
| A: the streams as arrays, coded | +0.027 / +0.036 / +0.043 | +0.036 / +0.042 / +0.043 | -0.066 / +0.025 / +0.020 | -0.021 / +0.025 / +0.029 |
| A: 4 literal streams, coded | -0.020 / +0.059 / +0.060 | -0.019 / +0.054 / +0.061 | -0.026 / +0.063 / +0.068 | +0.002 / +0.046 / +0.075 |
| A: `prefetch_lines()` a plain loop, raw | +0.003 / +0.011 / +0.025 | +0.024 / +0.023 / +0.006 | +0.072 / -0.019 / +0.022 | +0.048 / +0.015 / +0.012 |
| A: `prefetch_lines()` a plain loop, coded | +0.020 / +0.019 / +0.022 | +0.016 / +0.009 / +0.022 | +0.087 / +0.024 / +0.023 | +0.068 / +0.019 / +0.030 |
| A: `same`, raw | +0.022 / -0.022 / -0.012 | +0.005 / -0.021 / -0.021 | +0.048 / -0.003 / +0.044 | +0.040 / +0.033 / +0.025 |
| A: `same`, coded | +0.037 / -0.014 / -0.005 | +0.046 / -0.008 / +0.006 | +0.054 / +0.036 / +0.040 | +0.050 / +0.037 / +0.038 |
| B: `copy_match_fast()` with a loop, raw | +0.052 / +0.008 / +0.022 | +0.045 / +0.014 / +0.013 | -0.073 / +0.025 / +0.046 | -0.069 / +0.048 / +0.041 |
| B: `copy_match_fast()` with a loop, coded | +0.009 / +0.018 / +0.002 | +0.009 / +0.021 / +0.025 | -0.042 / +0.038 / +0.052 | -0.038 / +0.046 / +0.058 |
| B: without `TOK_VALUE_AT`, raw | -0.039 / +0.014 / +0.021 | -0.001 / +0.010 / +0.006 | +0.068 / +0.004 / +0.022 | +0.046 / +0.016 / +0.019 |
| B: without `TOK_VALUE_AT`, coded | +0.012 / +0.027 / -0.009 | +0.009 / -0.004 / +0.004 | +0.063 / +0.016 / +0.017 | +0.040 / +0.030 / +0.033 |
| B: `same`, raw | -0.023 / +0.001 / -0.004 | +0.008 / -0.010 / -0.011 | +0.032 / +0.011 / +0.023 | +0.008 / +0.026 / +0.013 |
| B: `same`, coded | +0.013 / -0.006 / -0.017 | +0.003 / -0.010 / -0.005 | -0.017 / +0.026 / +0.029 | +0.002 / +0.021 / +0.044 |

`seqlz-lit`'s swap-ins take 3.45 to 3.76 µs, so 0.04 µs is about 1%. The copy of the same source moved
by up to 0.044 µs with clang, 0.022 with gcc: that is where the code lands. Against it, the arrays are
1.3% slower with gcc and 0.4% faster with clang, the prefetch loop 0.6 to 1.0% slower with gcc and 0.4
to 0.5% faster with clang, without `TOK_VALUE_AT` 0.4 to 0.6% slower with gcc and 0.1 to 0.2% faster
with clang. The loop in `copy_match_fast()` is 0.5 to 0.7% slower with both, 4 streams 1.8% with gcc
and 0.7% with clang. 4 streams make pages smaller, 2.7 and 2.8 bytes on the desktop dumps and 1.1 and
1.5 on the phone dumps (`seqlz-fast-lit`, zsmalloc cost): 0.1 to 0.2% less memory for 0.7 to 1.8%
slower reads, and a change of the format. Not kept.

**The Mi 9T**, `tools/zram-phone/run.sh` with `BUS=1`, `COOL=45`, 4 rounds, the second phone dump,
NDK r21e's clang 9, the A55 at 1.80 GHz and the A76 at 2.21 GHz. `a` and `a2` are two modules of
`main`. Means in µs, warm read / cold read; the writes did not move:

| module | A55, raw | A55, coded | A76, raw | A76, coded |
| --- | --- | --- | --- | --- |
| `a`, `main` | 11.36 / 29.56 | 12.36 / 31.68 | 3.86 / 7.16 | 4.26 / 7.68 |
| `a2`, `main` again | 11.27 / 28.33 | 12.29 / 31.18 | 3.90 / 6.91 | 4.32 / 7.54 |
| the streams as arrays | | 12.19 / 30.09 | | 4.30 / 7.80 |
| `prefetch_lines()` a plain loop | 11.32 / 28.23 | 12.43 / 30.35 | 3.92 / 7.27 | 4.35 / 8.47 |
| without `TOK_VALUE_AT` | 11.54 / 29.23 | 12.38 / 31.29 | 3.91 / 7.25 | 4.33 / 7.50 |

The prefetch loop's cold reads of coded pages on the A76, 8.15 to 8.84 µs over the rounds against
7.38 to 7.99 for `a` and `a2`: its literal table is 2 KiB, 32 lines, and one prefetch per iteration
takes more instructions than the prefetches, as the comment said. Without `TOK_VALUE_AT` the A55's warm
reads of raw pages, 11.46 to 11.70 against 11.18 to 11.46: the in-order core pays for the two compares
in the fast path's condition. The arrays read coded pages on the A55 faster than both copies of
`main`, and on the A76 within them, but for its cold reads, 0.12 µs above `a`; `a` and `a2` differ
there by 0.14. The A55's cold reads spread by 2 to 4 µs over the rounds and decide nothing. A first run
with all three in one module had the A76's reads 0.1 µs slower warm and 0.6 to 0.7 µs cold; the run
per change puts the cold reads on the prefetch loop, and the warm ones on it and `TOK_VALUE_AT`, 0.03
to 0.06 µs each.

## copy_match() without its dead branch: within what the code's place moves, kept

Status: kept, 2026-10-10. Now: current.

*In `copy_match()`, `back` is `off` whenever its loop runs, and `step` is then 8: both branches for an
offset below 8 set `back` to 0. Without `back`, and with the loop only for an offset of 8 or more, the
code says what it does, but gcc and clang lay out `seqlz_decompress()` differently, in two variants
tried. gcc's warm reads got up to 0.04 µs faster on one dump, clang's swap-ins 0.01 to 0.03 µs slower
on both, and the swap-outs, whose code did not change, moved by up to 0.05 µs. Kept: the simpler code
for a difference that is not larger than where the code lands.* Code: `copy_match()` in
`src/seqlz_decompress.c`, #174.

**Kernel VM**, `tools/zram-vm/run.sh` at `454a0ad` with `VARIANTS`, `MODE=swap`, the backend's
prefetch, CPU 2 at a fixed 4.5 GHz, boost off, 3 boots per kernel, 20 000 pages per dump. `cm` is the
variant, `same` the same source as `seqlz` again, all backends of one kernel, taking turns. The mean
over the boots minus `seqlz`'s, in µs, swap-out / warm swap-in / flushed swap-in, raw literals and
coded:

| | `cm`, raw | `cm`, coded | `same`, raw | `same`, coded |
| --- | --- | --- | --- | --- |
| gcc 16.2.1, first desktop dump | -0.030 / -0.036 / -0.019 | +0.012 / -0.022 / -0.007 | -0.013 / -0.012 / +0.010 | -0.000 / +0.003 / +0.006 |
| gcc, second phone dump | +0.025 / -0.022 / -0.019 | +0.032 / -0.027 / -0.015 | -0.008 / -0.016 / +0.000 | +0.012 / -0.021 / -0.014 |
| clang 22.1.8, first desktop dump | -0.053 / +0.013 / +0.029 | -0.042 / +0.007 / +0.016 | +0.012 / -0.003 / -0.003 | +0.007 / +0.006 / -0.009 |
| clang, second phone dump | -0.036 / +0.017 / +0.027 | -0.041 / +0.022 / +0.029 | +0.033 / -0.007 / +0.002 | +0.004 / +0.005 / -0.007 |

`seqlz`'s own means were 3.53 / 3.69 µs warm with gcc on the first dump and 3.56 / 3.74 with clang.
On the phone dump with gcc, `same` moved as much as `cm`, so only the first dump says anything for
gcc. With clang, `cm`'s swap-ins are slower in all 8 cells, `same`'s within 0.009 µs, and the
flushed ones outside the range of the boots: 3.62 to 3.64 µs against 3.58 to 3.61, and 3.54 to 3.57
against 3.52 to 3.53. But `cm`'s swap-outs move by 0.04 to 0.05 µs, although the encoder is the same
source: that is only where the code lands, and the sign of the reads turns with the compiler. `same`
measures the boots, not that; a decoder laid out anew moves by as much. So the variant is kept for
the code, which says what it does, and not for its time. First rejected for clang's numbers,
then kept on a second look at the swap-outs.

Not measured on the Mi 9T: two modules of the same source differ there by 0.13 µs in the A55's warm
reads ([The kernel copy's choices](kernel.md#the-kernel-copys-choices-measured-in-one-boot-and-on-the-phone--o3-kept-one-decode-loop-prefetch-no-__aligned64-no-load16)),
six times what is to be seen here.

## seqlz-fast-lit faster at the same memory: five tries, none kept

Status: not kept, 2026-09-25. Now: 4-byte token entries kept later for the A55 ("seqlz's decoder for an in-order core"); arm64 little cores measured from 3 Oct ("arm64: on a phone"); batches of 32 again on pages seen once, 16 Oct: 32% to 53% slower ([batches again](#the-sequences-in-batches-of-32-again-on-pages-seen-once-32-to-53-slower-not-kept)).

Where the time goes, in loops over 2000 pages of the second dump: compressing 26 900 cycles per page,
77% of it in the matcher with the sequences' encoder inlined, 19% in coding the literals; `lz4` needs
19 400, `seqlz-fast` without coded literals 23 700. Decoding 9300 cycles, 31 700 instructions and 147
mispredictions per page, `lz4` 5300, 13 500 and 95; 18% of it decoding the literals, the rest the
sequences. The matcher waits for its chain of hash, table and candidate; the decoder is bound by its
instructions, at 3.4 per cycle. Each try against the same code without it, same bytes out:

| try | what | result |
| --- | --- | --- |
| the matcher's way back into the literals 8 bytes at a time | a load of 8 bytes before the position and before the match, XOR, count the zero bytes, instead of a loop byte by byte | 1400 to 1800 cycles more per page, 7000 instructions more, no fewer mispredictions: the first byte usually differs, and that branch predicts |
| the literals raw where coding keeps the page in its zsmalloc class | saves the writing of the streams and the decoding | 35 and 59 of 10 695 and 11 991 coded pages: the 1/16 the coding has to save already keeps them out |
| the literal table from a sample | see "The encoder prices all 8 tables at once" | at most 400 cycles, 1.5% of a write |
| the token table's entries as 32 bits, everything the decoder needs precomputed | raw bits and shift of the offset, lengths, a new offset, a flag for the fast path; 8 KiB instead of 4 | 9545 against 9289 cycles to decode |
| the sequences in batches of 32, zstd's way | first the bits of 32 sequences into an array, then their copies | 12 190 against 9280 and 11 060 against 8430 cycles: in one loop the copies run while the chain of the bits waits |

The codec is at its knee for this design: what is left takes a design change, e.g. fewer bits to
decode per sequence, or an architecture where the balance is different (arm64's little cores, not
measured yet).

## The fast path's condition: its 22 misses per page are the length values, four ways around them slower, not kept

Status: not kept, 2026-10-07. Now: Wider token partly tried 13 Oct in "Offset classes without bits" (ml in 6 bits, 7 classes): not kept. src/seqlz.c split 10 Oct ("seqlz.c split in three").

*The second largest branch of "Which branches": the fast path's condition, 22.7 misses per page seen
once. It misses once for each sequence with a length value, and that is data. What can go are the
misses of the slow path after it, about 35 per page. Every variant that took some of them out cost
more than they did.* Measured with `tools/seqlz-branches/run.sh` and a changed `src/seqlz.c`; the
variants are not in the repository.

Of the 207 sequences of a page, 178.5 take the fast path. The other 28.2: 7.5 with a literal length
value, 13.9 with a match length value, 0.5 with both, and 6.3 near the end of the page, of the
literals or of the input. The 22 with a value are the 22.7 misses of the condition. The token says
whether a value follows, and the branch predictor cannot know the token of a page it has not seen.
After the miss the slow path mispredicts again: `copy_match()`'s loop 15.6 per page, `copy_literals()`'s
5.7, `nl == SEQLZ_LL_CAP` 4.2, the loop of an offset below 8 4.2 and some more. The lengths behind the
values: 70% of the long literal runs are at most 32 bytes and 93% at most 64; 54% of the long matches
are at most 64 bytes and 88% at most 128.

x86-64 as in "Which branches": `seqlz.c` with the kernel's flags, gcc 16.2.1, the 19 577 pages of the
first desktop dump, CPU 2 of the Ryzen 9 7950X at 4.5 GHz, boost off. Per decode:

| | branch misses, page seen once | TSC ticks, page seen once | TSC ticks, right after the same page |
| --- | ---: | ---: | ---: |
| before, 5 runs | 101.1 to 101.5 | 6696 to 6892 | 4904 to 4948 |
| A, a path of its own for a value far from the ends | 84.0 | 7015 | 5592 |
| A with only the values without a branch | 100.7 | 7115 | 5387 |
| B, the slow path with the values without a branch | 106.0 | 7220 | 5459 |
| C, the slow path with 64 literal bytes without a loop, 3 runs | 97.6 to 97.8 | 6656 to 6675 | 4949 to 5200 |
| C with 64 match bytes | 97.7 | 6718 | 5012 |
| C with 128 match bytes | 93.5 | 6786 | 5237 |
| C with 64 literal and 128 match bytes | 93.5 | 6862 | 5310 |
| D, a count of the fast sequences before the ends, 2 runs | 106.3, 106.3 | 6946, 6992 | 5097, 5105 |

* **A, a path of its own for the sequences with a value**, behind the fast one: both values decoded
  without a branch, used or not by a mask, then 64 literal bytes and 128 match bytes without a loop
  when they fit. 17 misses less, but gcc then kept `br.p` and `br.count` on the stack in the fast
  path, a load and a store in the chain of every sequence. Without the fixed copies it is as slow.
* **B, the values without a branch in the slow path** as it is. Both values are read for every slow
  sequence, two table lookups between its token and the next one. With the branch the core runs ahead
  instead. And 5 misses more, not found why.
* **C, the copies without a loop**, the values decoded as before. Up to 8 misses less, and the copies
  cost as much: 128 bytes for a match of 40 are three times the stores, and with an offset of 8 to 16
  each load waits for the store before it. With 64 literal bytes about 45 ticks, 10 ns, less on a page
  seen once and up to 250 more on a page seen before, which is within what moves between runs.
* **D, a count instead of the compares with the ends.** The fast path compares `d`, `lit` and the
  input with their bounds, 3 compares and 3 branches per sequence. A fast sequence moves `d` by at most 48 bytes,
  `lit` by 14 and the input by 7, so a count of the fast sequences that fit can replace the compares,
  computed again after each slow sequence and each escape. The count runs out long before the ends,
  because these steps are the largest, not the usual ones, and each time it runs out the branch
  mispredicts. The compares mispredict only at the end of the page.

Fewer sequences with a value would need a wider token, a format change, not tried: a fifth bit for
the literal length doubles the token's 1536 symbols, and codes of at most 11 bits have room for 2048
([seqlz, third decoder round](format.md#seqlz-third-decoder-round-one-repeat-offset-offset-class-in-the-token-and-why-cold-is-slow),
4 / 5 bits for ll / ml are kept from there). Not measured: any of the variants on the phone or in
the kernel VM, since none was faster in userspace on x86-64.

## The offset below 8: one copy for every offset saves 12 misses per page and costs more, not kept

Status: not kept, 2026-10-07. Now: current.

*The third largest branch of "Which branches": the fast path's `off >= 8U`, 19 misses per page seen
once. One copy for every offset, without that branch, takes 12 of them out, and needs 10 to 19
instructions more in every fast sequence. The loop runs at about 0.2 cycles per instruction, so that is
more than the misses cost. Slower with gcc and with clang, not kept.* Measured with
`tools/seqlz-branches/run.sh` and a changed `src/seqlz.c`; the variants are not in the repository.

Of the 178.5 fast sequences of a page, 12.8 have an offset below 8: 10.4 the offset 2, 0.85 the
offset 6, 0.69 the offset 1, 0.46 the offset 4, 0.37 the offset 7, the rest almost never. 19.0 have the
offset 8. The branch misses more often than it is taken, so the predictor also guesses a short offset
where there is none.

**One copy for every offset.** The first 8 bytes are `(load64(d - off) & mask) * repeat`: for an offset
below 8 the low `off` bytes, repeated as the branch's copy does now, and for 8 and more `mask` is all
ones and `repeat` 1, which is the plain load. The next chunks load from `d + 8 - back`, where `back` is
the offset, or for an offset below 8 the smallest multiple of it that is at least 8: 8, 8, 9, 8, 10,
12, 14. So each load reads only bytes the stores before it wrote or that were there before, as for
offsets of 8 to 16 now, and a match of up to 34 bytes needs no loop for any offset. The index into the
tables of `repeat` and of `back` is the offset, or 8 for 8 and more.

**Merged into the fast path's condition.** A single test of "a length value follows or the offset is
below 8", and the short offsets go to `copy_match()` on the slow path.

x86-64 as in "Which branches": `seqlz.c` with the kernel's flags, gcc 16.2.1 or clang 22.1.8, the
19 577 pages of the first desktop dump, CPU 2 of the Ryzen 9 7950X at 4.5 GHz, boost off. Per decode,
2 runs each:

| | branch misses, page seen once | instructions | TSC ticks, page seen once | TSC ticks, right after the same page |
| --- | ---: | ---: | ---: | ---: |
| gcc, before | 101.1, 101.6 | 24 595 | 6701, 6703 | 4913, 4914 |
| gcc, one copy | 88.9, 89.0 | 28 011 | 7045, 7060 | 5508, 5517 |
| gcc, one copy with fewer instructions | 88.7, 88.8 | 27 476 | 6949, 7046 | 5473, 5500 |
| gcc, one copy, index masked by `& 7` | 88.6, 88.7 | 27 718 | 7059, 7175 | 5504, 5578 |
| gcc, merged into the condition | 107.9, 108.0 | 25 168 | 7094, 7102 | 5069, 5075 |
| clang, before | 99.7, 100.0 | 26 433 | 6971, 7009 | 5243, 5444 |
| clang, one copy, index masked by `& 7` | 88.2, 88.6 | 28 293 | 7121, 7121 | 5614, 5619 |

A miss costs about 20 ticks here, (6700 - 4914) / (101 - 10). On a page the predictor knows, the
loop does 24 580 instructions in 4914 ticks, so 12 misses less pay for about 1200 instructions more,
6.7 per fast sequence. The one copy has 16 to 19 with gcc and 10 with clang: the minimum of the offset and 8, two table loads, the
mask with two shifts, the multiply, the start of the next chunks. And the x86-64 kernel flags have
`-fsanitize=bounds-strict`, as Fedora's config: gcc keeps a compare and a branch for each table, also
with the index masked by `& 7`, because it gets the index from a register that holds 0 for another
reason. Merged into the condition, the short offsets miss there and again at `copy_match()`'s own test
of the offset, 7 misses more.

Not measured: the A55 and the A76, since none of it was faster on x86-64. On the in-order A55 a miss
costs fewer cycles and every instruction more, so I expect the one copy to lose there too.

## A branch or more work, again in a swap-in: the old choices hold, and loops over 2000 pages were never trained

Status: not kept, 2026-10-07. Now: current.

*"Which branches" asked for every choice between a branch and more work to be measured again where a
page is decoded once. Two choices of the decoder apply to the code as it is. Both hold in the kernel
VM with `MODE=swap`: the fast path's match copies without their branches are 30 ns slower per decode,
the slow path's first copy of 32 bytes instead of 16 gives nothing. And loops over 2000 pages, with
which many choices before were measured, do not let the branch predictor learn the pages, for the
decoder and for the compressor.* Measured with a changed `src/seqlz.c` and `src/page_lz.h`; the
variants are not in the repository.

The two choices:

* **The fast path's match copies**, 16 bytes and 16 or 8 more behind `len > 16` and `len > 32`. In
  ["Six choices made on the PC", 6](phones.md#6-the-fast-paths-copies-as-they-are) 32 bytes always and 8 more
  behind `len > 32`, and 40 bytes always, were slower on the phone and in the PC's loop.
* **`copy_match()`'s first copy**, 16 bytes without a loop. 32 bytes were faster at p50 and slower at
  p99, when most matches went through it. Now the fast path takes the short ones, and the slow path
  gets mostly the matches with a length value, of 35 bytes and more.

The others in this file are of an older format, or were measured on pages seen once already: the
refill, the fast path's condition and the offset below 8 above.

**Pages seen once, userspace.** `tools/seqlz-branches/run.sh`, `seqlz.c` with the kernel's flags, gcc
16.2.1, the 19 577 pages of the first desktop dump, CPU 2 of the Ryzen 9 7950X at 4.5 GHz, boost off.
Per decode, 2 runs each:

| | branch misses, page seen once | TSC ticks, page seen once | TSC ticks, right after the same page |
| --- | ---: | ---: | ---: |
| as now | 101.2, 101.2 | 6740, 6811 | 4915, 4922 |
| fast path, 32 bytes always, 8 more behind `len > 32` | 87.2, 87.5 | 6944, 7170 | 5528, 5679 |
| fast path, 40 bytes always | 87.3, 87.7 | 7119, 7240 | 5724, 5753 |
| `copy_match()`, 32 bytes first | 99.6, 99.9 | 6673, 6699 | 4937, 4946 |

The fixed copies take out 14 misses, and are slower even on a page the predictor knows, by 600 to 800
ticks for 574 instructions more. Most likely the loads: for an offset below 32 the added copies load
bytes that the stores just before them wrote, and a load that overlaps a store only in part waits for
it, as `ls_bad_status2.stli_other` showed for the first fast path, in [zram: prefetch the compressed data before decompression](kernel.md#zram-prefetch-the-compressed-data-before-decompression).

**In the kernel.** VM of `tools/zram-vm/run.sh` at `986c24e0fe44`, gcc 16.2.1, `MODE=swap`, the
backend's prefetch, 20 000 pages of the first desktop dump, CPU 2 at 4.5 GHz, boost off, the kernels
booted in turns. ns:

| kernel | boots | `seqlz-fast-lit` `zcomp_decompress()` | its swap-in, mean | its swap-in, p99 |
| --- | ---: | ---: | ---: | ---: |
| as now | 6 | 1930 to 1950, mean 1940 | 4042 to 4070 | 5789 to 5845 |
| `copy_match()`, 32 bytes first | 6 | 1928 to 1951, mean 1936 | 4048 to 4066 | 5743 to 5811 |
| fast path, 32 bytes always, 8 more behind `len > 32` | 3 | 1969, 1975, 1980 | 4078 to 4100 | 6042 to 6115 |

`lz4`'s `zcomp_decompress()` moved by 1416 to 1443 ns over the same boots. The fast path's copies
stay, they are about 30 ns faster per decode and 250 ns at p99 of the swap-in. 32 bytes first in
`copy_match()` is 3.5 ns faster on the mean of 6 boots, less than the boots scatter, so the 16 bytes
stay too.

**Which measurements before let the predictor learn the pages.** The same decoder and the compressor
of `seqlz-fast-lit`, in a loop over the first 200 or 2000 pages or over all, per page from the
difference of 22 and 11 loops, and each page once or right after the same page as in
`tools/seqlz-branches/decode_once.c`:

| | decode, branch misses | compress, branch misses |
| --- | ---: | ---: |
| each page once | 101.2 | 302.2 |
| right after the same page | 10.1 | 22.4 |
| a loop over 200 pages | 1.5 | 175.9 |
| a loop over 2000 pages | 100.1 | 299.8 |
| a loop over the 19 577 pages | 101.1 | 303.1 |

So a loop over 2000 pages sees the pages as a swap-in and a swap-out do, and the choices measured
with one hold. What was optimistic were the measurements that use a page twice in a row: zram's read
benchmark, see "The decoder in a fault", and the harness, which times 5 runs of each codec one page
after the other. The compressor mispredicts 280 branches more on a page it has not seen, about 6900
cycles or 1.5 µs per page written, against about 2100 cycles for the decoder. A swap-out compresses each page
once, so the VM's writes already have them.

Not measured: the phone, since the choices hold on x86-64 and the A55 pays more for every store and
less for every miss.

## The sequences in batches of 32 again, on pages seen once: 32% to 53% slower, not kept

Status: not kept, 2026-10-16. Now: current.

*Decoding the sequences in batches, first the numbers of 32 sequences from the bitstream, then their
copies, as `zstd` does, was 31% slower in a hot loop on 25th September ([five
tries](#seqlz-fast-lit-faster-at-the-same-memory-five-tries-none-kept)). A hot loop lets the branch
predictor learn each page, which a swap-in does not, so it was tried again on pages seen once. It is
worse there too: 10 693 to 10 715 instead of 6972 to 7263 TSC ticks per decode on the first desktop
dump, 8837 to 9358 instead of 6688 to 6769 on p3, and 33 to 49 more branch misses per page. The
decision on whether a length value follows is now made twice, once while the numbers are read and once
for the fast or slow copy, and both miss on the same data; the two loops' exits miss too. Not kept, no
kernel VM run.* Code: not committed.

The variant: `seqlz_decode()`'s loop as two loops. The first reads up to 32 sequences into three
arrays of `u16`, with the escape, the length values and every check of the page's bounds, and a refill
without a branch while 8 bytes of input are left. The second copies them, with the fast path's copies
where the sequence has no length value and there is room, else `copy_literals()` and `copy_match()`.
The same bytes out, the tests and 20 000 pages of p3 and of 24th September at all three levels with
ASan and UBSan, truncated pages included. `tools/seqlz-branches/run.sh`, x86-64 userspace, the kernel's
flags, CPU 2 at 4.5 GHz, boost off, two runs each, per decode of a page seen once:

| | ticks, first desktop dump | branch misses | ticks, p3 | branch misses |
| --- | ---: | ---: | ---: | ---: |
| `main` | 7263, 6972 | 98.3, 96.1 | 6688, 6769 | 87.5, 87.7 |
| batches of 32 | 10 715, 10 693 | 142.5, 145.6 | 8837, 9358 | 120.6, 121.4 |

Where the misses are, from AMD's branch records of the first run on the first desktop dump, share of
the mispredicted branches times the misses per decode: in `main` the fast path's condition 26%, about
25 per page, the offset below 8 16%, `copy_match()`'s loop 14%. In the batches the second loop's choice
of fast or slow copy 20%, about 29, the first loop's test for a length value 8%, about 11, so 40 where
`main` had 25 for the same decision; the escape 11%, about 16 instead of 6; the exits of the two loops
13%, about 19; the offset below 8 8%.

Not measured: the phones, and batches with the copies' decision stored as a bit by the first loop,
which still needs a branch on it in the second.

## The decoder checks its room for two sequences at once and prefetches in steps: the swap cost 2.3% lower in the VM and 5.3% to 5.7% on the Mi 9T, the same format, kept

Status: kept, 2027-01-01. Now: current. Inside the app test the prefetch of the tables saves 5% to 7% of a swap-in, and one of the code costs 5% ([2nd January](#the-decoders-prefetches-in-turns-inside-the-app-test-on-the-mi-9t-the-one-of-its-tables-saves-5-to-7-of-a-swap-in-one-of-its-code-costs-5-not-kept)).

*Can the same blocks be written and read in less time? The decoder got four changes, the compressor [two](matcher.md#the-match-length-without-a-branch-in-its-first-16-bytes-14-fewer-branch-misses-in-a-write-on-x86-64-the-same-blocks-kept).
The swap cost in the kernel VM is 2.14% lower at level 1, 2.32% at level 2 and 2.44% at level 3, better in each of nine sets of pages
and in each boot (a second build of `main`: +0.02% and -0.09%). On the Mi 9T it is 5.3% to 5.7% lower at level 2, mostly from cold reads on the
A55. The format, the blocks and the verdict on a damaged block are the same. Kept.*

Code: `decode_block()` in `src/seqlz_decompress.c`, `seqlz_decode_literals()` in `src/seqlz_decompress_literals.c`, `struct seqlz_tables` in
`src/seqlz_tables.h`, `tools/gen-tables/`.

**The changes.**

* The fast path checked the room in the block, in the literals and in the input for every sequence. Now one check and one
  refill do for two sequences, and near the end a check for one remains. An offset of 0 is refused only where the offset is below 8 anyway.
* The literals: how many rounds of 40 can load 8 bytes of every stream is known before the loop, so the loop has no check per stream. 7 of
  8 literals are stored as the 2 bytes of their table entry, the last stream first, which saves the shift.
* The tables of the sequences are one piece at the start of `struct seqlz_tables`, and an entry of a length value has 2 bytes
  instead of 4: 9 KiB to prefetch instead of 10.
* In a block with coded literals these 9 KiB are prefetched while the literals are decoded, 512 bytes per round of 40 literals. An in-order core has
  room for a few misses only and waits at the next prefetch.

Level 2 on 10 000 pages of the phone and 10 000 of the desktop: arm64, clang `-O3`, 17.9% fewer instructions per page to decompress and 4.9% to
compress; x86-64, gcc, 8.7% and 4.7%.

**Kernel VM**, `MODE=swap`, x86-64, Ryzen 9 7950X at 3.6 GHz, gcc 16.2.1, Linux 4405c18c95d2, 4 boots, 20 000 pages per set, against `main` `e54659c`. Times of
`seqlz-2` in µs per page, minus is better:

| | read, `main` | read, new | write, `main` | write, new | swap cost, level 1 | level 2 | level 3 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| p3 | 4.43 | 4.37 | 7.59 | 7.41 | -2.1% | -1.9% | -2.0% |
| p5 | 4.43 | 4.37 | 7.65 | 7.40 | -2.5% | -2.5% | -2.2% |
| phone-mi9t-2026-10-04 | 4.30 | 4.22 | 7.32 | 7.14 | -2.1% | -2.1% | -2.1% |
| zram0 | 4.59 | 4.51 | 8.17 | 7.99 | -1.9% | -2.0% | -2.5% |
| zram0-2026-09-24 | 4.88 | 4.79 | 9.02 | 8.73 | -2.3% | -2.7% | -2.6% |
| zram0-2026-10-22 | 4.96 | 4.86 | 9.07 | 8.81 | -2.4% | -2.6% | -3.0% |
| tabs | 4.56 | 4.47 | 7.84 | 7.68 | -1.9% | -2.0% | -2.1% |
| search | 5.43 | 5.30 | 9.83 | 9.48 | -2.3% | -3.1% | -3.1% |
| make | 4.24 | 4.17 | 7.11 | 6.97 | -1.7% | -1.8% | -2.3% |

With a kernel built by clang, the version before the prefetch in steps, four sets, 2 boots: -2.85% (read -3.9%, write -2.3%), control -0.11%.

**Mi 9T**, zram in its own kernel 4.14, clang 9 `-O3`, `BUS=1`, A76 at 2.21 GHz, A55 at 1.80 GHz, 8 rounds, the modules loaded again in every round, level 2, µs per
page. The last column is the swap cost with writes on the A76, two thirds of the cold reads on the A55 and one on the A76, against the mean of the two builds of `main`:

| `main`, built again, new | write, A76 | cold read, A55 | cold read, A76 | swap cost |
| --- | ---: | ---: | ---: | ---: |
| p3 | 10.86, 10.87, 10.72 | 33.48, 33.72, 31.30 | 8.53, 8.46, 7.84 | -5.3% |
| p5 | 10.87, 10.86, 10.76 | 34.12, 33.45, 31.34 | 8.67, 8.66, 8.08 | -5.3% |
| phone-mi9t-2026-10-04 | 10.29, 10.23, 10.12 | 32.70, 32.11, 29.97 | 8.15, 8.47, 7.70 | -5.7% |

The two builds of `main` are 0.4%, 1.2% and 1.0% apart, and the standard error of a mean is 0.4% to 1.2%.

**After a cleanup** of the same code (one struct for the encoder's tables, one helper for the room check, no line prefetched twice in a round), measured again in the same runs as the
version above. Swap cost against `main`, minus is better:

| | before the cleanup | after |
| --- | ---: | ---: |
| VM, p3, phone-mi9t-2026-10-04, zram0-2026-09-24, zram0-2026-10-22, 3 boots | -2.16% | -2.62% |
| Mi 9T, p3, 6 rounds | -4.6% | -2.9% |
| Mi 9T, p5, 8 rounds | -5.0% | -5.7% |

So the two are the same within the noise, and a single run on the Mi 9T can be off by more than 1%.

**Where the code lies moves the numbers.** In the VM the write of the same compressor is 0.7% to 1.3% faster or slower when other code of the
module changes: in a run of four sets, 3 boots, the new version is at -2.94%, and with functions aligned to 64 bytes at -2.34%. On the A55 a cold read differs by up
to 1 µs between two loads of the same module, so runs with the modules loaded once show too small an error.

**The prefetch in steps**, the same code with and without it. Mi 9T: -1.1% on p5, -0.3% and -1.1% on phone-mi9t-2026-10-04, -1.4% and -2.1% on p3, each ±0.9%. VM: 0.0% to +0.4%, and
-0.11% and +0.68% in the run with the two alignments, so nothing that can be told apart.

**Where a cold read of the A55 goes**, profiled in zram with the cycle counter on p5, before the prefetch in steps: 17.5 µs of it are in the decoder, for `lzo` 12.2 µs. The
prefetch of the tables blocks for 2.7 µs, 16 ns per line, the misses of the code itself take about 3 µs, the stores to the page 1.2 µs.

**Not kept:**

* The decoder's code prefetched like its tables, again after [6th October](phones.md#the-a55-again-the-write-as-on-4-october-the-decoders-code-prefetched-for-cold-reads-not-kept).
  With the modules loaded again in every round, p3, 6 rounds: 0.3% better, ±0.9%. Two runs with the modules loaded once had 3.2% (p3) and 1.0% (p5). In the VM +0.14%. No other
  codec in the kernel prefetches its code.
* The tables prefetched to the second-level cache only: -2.8% against -3.6% on p3.
* The token table in two levels, 928 entries instead of 2048: about 1% better on the phone, 1.2% worse in the VM.
* Literals coded where that saves 1/32 of them instead of 1/16, `LIT_SAVES_SHIFT`: 0.66% fewer bytes. VM, six sets: -0.65%, -0.59% and -0.52%, control up to 0.17%. Mi 9T: +0.9% on
  phone-mi9t-2026-10-04 and +0.1% on p3, as the reads take longer. Other values in the VM: 1/64 -0.27%, 1/32 with 27 bytes instead of 35 +0.17%, with 43 bytes -0.59%.
* Every 11th literal in the sample instead of every 7th: +0.22% in the VM.

**Counted, not built:** token codes of up to 12 bits instead of 11, 1.3 bytes per page. Four token tables per level, the table of a block chosen by its first 32
sequences: 5.7 to 6.2 bytes per page less on three sets of the phone, 18 and 21 on two of the desktop, for three times 20 KiB of tables more. It is a change of the format, worth
about 1.2% of the swap cost on the phone and 2.5% on the desktop before the time it costs.

**Checked:** old and new codec side by side on 1.5 billion whole and damaged blocks of levels 1 to 3, and on 265 million with ASan and UBSan: the same blocks, verdicts
and pages. 159 million blocks built token by token, before the prefetch in steps, also in
32-bit, and 60 895 on s390x, ppc32 and ARMv5 under qemu: the same. `tools/format-check/mutants.py`, whose texts no longer matched the code,
repaired: the bugs it plants are found or missed as on 2nd November.

Not measured: levels 1 and 3 on the phone; the Pixel 9a; the charts of the README.

Commands: `VARIANTS="base=<main> same=<main> fin=." ALGOS=base-1,same-1,fin-1,base-2,same-2,fin-2,base-3,fin-3 BOOTS=4 MODE=swap
tools/zram-vm/run.sh <linux> <pages>...`; `ROUNDS=1 BUS=1 WCOLD=2097152 CODECS=... tools/zram-phone/run.sh`, once per round with another codec first.

## The decoder's prefetches in turns inside the app test on the Mi 9T: the one of its tables saves 5% to 7% of a swap-in, one of its code costs 5%, not kept

Status: not kept, 2027-01-02. Now: current.

*Can the cold read on a small core get cheaper without a higher swap cost? 30 ideas were tried, 28 of them built and timed in userspace, and only one helped there: the decoder prefetches its own code, cold reads on
the A55 15% faster. In the phone's zram benchmark that was 3% and 1.7% of the swap cost. Inside the app test the same decoder is 4.7% slower per swap-in, 3.5% on the A55. So it is not
kept. The prefetch of the tables, which the decoder has, is worth it there: without it a swap-in takes 5.4% to 7.0% longer.*
Code: `tm-variants` in `tools/zram-phone/timer/`. The decoders are not merged, the ideas are described below.

**How cold is the decoder in use?** The benchmarks differ in what they throw out of the caches before a read. The userspace test reads 2 MiB of other data and runs 64 KiB of other code, zram's benchmark reads
the 2 MiB only. So the app test has to decide. `tm-variants` registers one algorithm with up to 4 builds of the codec behind it. Every 67 ms, drawn from the time, another one does the
work of all cores, so all of them get the same apps, cores and clocks. One of the 4 is a second copy of `main`, what it differs by is noise.

**Setup:** Mi 9T, Linux 4.14, clocks free, `HOG=2304 LMK=psi ROUNDS=4`, 3 runs per table, a reboot before each, 12 rounds of 24 apps, 2nd January. `main` at `a7a7935`, clang 9 `-O3`. The codec alone without zram, its prefetch
of the compressed data inside. Time per page, `main` in µs, the others against it, lower is better, ± the standard error over the rounds:

| | pages | `main` | second copy | tables: only the literals' prefetched | no table prefetched |
| --- | ---: | ---: | ---: | ---: | ---: |
| swap-in, A55 | 3.21 M | 14.31 | +0.1 ±0.7% | +4.2 ±0.5% | +7.8 ±0.8% |
| swap-in, A76 | 1.89 M | 5.42 | -0.2 ±2.3% | +6.8 ±1.6% | +5.6 ±1.6% |
| swap-in, all | 5.10 M | 11.00 | +0.3 ±1.5% | +5.4 ±1.3% | +7.0 ±1.9% |
| in front during a launch | 1.12 M | 7.01 | +1.5 ±1.7% | +8.0 ±2.6% | +9.9 ±3.7% |

| | pages | `main` | second copy | code prefetched | code prefetched, the loop's in steps |
| --- | ---: | ---: | ---: | ---: | ---: |
| swap-in, A55 | 3.08 M | 14.72 | -1.4 ±0.4% | +3.5 ±0.5% | +4.5 ±0.4% |
| swap-in, A76 | 1.82 M | 5.34 | +0.6 ±1.0% | +2.1 ±1.1% | +2.0 ±1.1% |
| swap-in, all | 4.91 M | 11.17 | -0.9 ±1.0% | +4.7 ±1.1% | +4.7 ±1.3% |
| in front during a launch | 1.12 M | 6.85 | +3.3 ±2.2% | +6.4 ±3.2% | +8.6 ±2.5% |

| | pages | `main` | second copy | token table in two levels | token entries of 2 bytes |
| --- | ---: | ---: | ---: | ---: | ---: |
| swap-in, A55 | 3.14 M | 14.47 | -0.7 ±0.7% | +0.4 ±0.6% | +3.7 ±0.7% |
| swap-in, A76 | 1.88 M | 5.56 | -1.8 ±1.4% | +3.0 ±1.9% | +5.3 ±1.4% |
| swap-in, all | 5.02 M | 11.30 | -2.4 ±1.2% | -1.7 ±1.5% | +2.5 ±1.1% |
| in front during a launch | 1.12 M | 7.18 | -0.9 ±2.7% | +1.8 ±1.6% | +3.6 ±3.0% |

* The second copy is up to 2.4% off, so a difference below about 3% says nothing here. The turns of the table with the code were 17 ms, not 67.
* All swap-ins can change more than those of either core, as the share of the A55 is not the same in every build's turns.
* A swap-in on the A55 takes 23 800 cycles in the decoder here. In zram's benchmark the cold read had 31 500 in it, 17.5 µs at 1.8 GHz, [before the prefetch in steps](#the-decoder-checks-its-room-for-two-sequences-at-once-and-prefetches-in-steps-the-swap-cost-23-lower-in-the-vm-and-53-to-57-on-the-mi-9t-the-same-format-kept).
  The tables are often not in the cache, the code mostly is.
* Every build has tables of its own, and the others push them out. That favours the prefetch a bit.

**The code prefetched.** `seqlz_decompress()` asks for 2.5 KiB of the loop it will run, with or without deltas, and for 4.5 KiB of `seqlz_decode_literals()` if the literals are coded. The first version asked
for both loops. That one in the phone's zram benchmark, 9000 pages from the phone's samples, 12 rounds: swap cost -1.68% ±0.33, the second copy of `main` -0.31% ±0.37, A55 cold read 33.39 to 32.43 µs,
warm 12.54 to 13.21, A76 cold 8.33 to 8.44.

**The other ideas**, in userspace on the phone and the PC, an estimate of the swap cost against `main`, 1.000 is the same, unchanged copies got 0.9975 to 1.0009. All read today's blocks. None changed the
cold read on the A55 by more than 2%:

| Idea | estimate |
| --- | ---: |
| One place for the copies of literals in the slow path | 0.998 |
| Rest of the literals stream by stream | 0.998 |
| `unlikely()` on what a normal page never runs | 0.998 |
| `decode_block()` once, with and without deltas | 0.999 |
| Tables at a cache line | 0.999 |
| The escape and the byte by byte refill in functions of their own | 1.003 |
| Token entries of 2 bytes, 4 KiB less tables, A55 warm +8.7% | 1.003 |
| Token table in two levels | 1.005 |
| The compressor drops weak matches, fewer tokens | 1.013 |
| Literals coded only where that saves more, 1/8 and 60 bytes | 1.014 |

One loop for all 8 streams made warm reads on the A55 4.5% slower, literals stored 8 at a time 5.5%. A smaller loop for the prefetches made cold reads on the A76 11% slower. `-O2` or no unrolling for the decoder did not help either.

Not measured: the launch times; the VM, as nothing was left to check; another phone.

```sh
for v in base same a b; do tools/zram-phone/build.sh $v <tree of $v>/src <out>/$v; done; tools/zram-phone/timer/build.sh <out>/tm
# seqlz_*.ko, tm.ko, hog and the scripts of tools/phone-apps/ in /data/local/tmp/seqlz, then
VARIANTS=seqlz-base,seqlz-same,seqlz-a,seqlz-b ALGOS=tm-variants TM=1 LMK=psi ROUNDS=4 HOG=2304 tools/phone-apps/run.sh
tools/zram-phone/timer/variants.py results base same a b
```
