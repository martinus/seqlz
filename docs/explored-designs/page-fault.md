# Explored designs: the page fault

The entries of one area of the [catalog](../explored-designs.md#catalog). How to read and add them:
[explored-designs.md](../explored-designs.md).

## The whole page fault: the kernel's part is the same for every codec, the gap to `lz4` about halves

Status: measurement, 2026-10-06. Now: Its guess (tables leave the caches) is refuted by 'The decoder in a fault: 0.28 µs'; cause found in 'The decoder in a fault, found'; score recomputed in 'The score with the swap times'. Faults of 16 and 64 KiB: "Swap-in of 16 and 64 KiB in one fault" (24 Dec).

*How much of a swap-in is the codec?* "A Compressed RAM Service" (Gregory Price,
[LPC 2026](https://lpc.events/event/20/contributions/2424/)) is about CXL memory that compresses in
hardware: its pages stay mapped read-only, a read does not fault at all, a write moves the page back to
DRAM ([the mm/cram RFC](https://lkml.iu.edu/2602.2/06848.html)). There is no codec in the kernel and
the device is a server part, so it does not replace zram on a phone; a full CRAM node reclaims to swap,
which can be zram. The talk's argument for it is a measurement of Kairui Song, per page of a swap-in:

| part | µs per page |
| --- | --- |
| page fault handling | about 1.92 |
| swap machinery (slot, swap cache, rmap, zram, ...) | about 1.04 |
| `lzo` decompression | about 0.32 |

Decompression would be less than 10% of a swap-in. The times so far in this file are zram alone:
`tools/zram-vm/run.sh` reads `/dev/zram0` with `O_DIRECT`, zramphone the same on the phone. What the
kernel adds is the same for every codec, so the score of `plan.md` §1.1 does not change from it, the
differences of the times and the exchange rates stay. What changes is how a codec reads against
another: 1.5 times `lz4` in the codec is less for the task that waits for the page.

**Measured.** `MODE=swap tools/zram-vm/run.sh` in the VM, `tools/swap-fault/swap_fault.c` on the Mi 9T,
in its own Linux 4.14 with `seqlz` as a module built from this branch. zram is the only swap, one
device per codec, swapped on in turn. 20 000 pages and 2000 same-filled ones are in one anonymous
mapping, swapped out with `MADV_PAGEOUT` (on 4.14 `/proc/self/reclaim`) and touched in a random order,
one fault each, `page-cluster` 0. The VM has the two desktop dumps, the phone the second phone dump.
zram stores a same-filled page without the codec, so its fault is the kernel's part: the page fault,
the swap entry, zram's slot and a `memset()` of the page. The rest of a page's time is the codec's,
with zsmalloc's mapping and the compression stream. `seqlz` prefetches the compressed data before
`seqlz_decode()`, as its backend does (`KARGS=zram.zram_prefetch=8` in the VM, the module's glue on the
phone); the others have no prefetch of their own. Cold on the PC is the compressed data flushed before
the decompression, the flushes' mean (207 to 224 ns) subtracted. On the phone 64 KiB, 256 KiB or
2 MiB of other data are read before each fault; 2 MiB also evicts the kernel's code and data, and is
"cold" here. Swap-out one page per `madvise()` call, which has the call's cost in it, and all pages in
one call, where reclaim batches, the mean over all 22 000 pages. Means over the pages of the median of
3 runs, µs, the kernel's part in parentheses:

| PC, VM, first / second dump | bytes per page | swap-in cold | swap-in warm | swap-out per page | swap-out, all in one call |
| --- | --- | --- | --- | --- | --- |
| `lz4` | 1470 / 1792 | 3.25 / 3.30 (1.82) | 3.16 / 3.22 (1.80) | 6.48 / 7.11 (2.50) | 5.33 / 5.76 |
| `lzo-rle` | 1379 / 1714 | 3.70 / 3.92 (1.84) | 3.60 / 3.83 (1.82) | 6.32 / 7.05 (2.55) | 5.16 / 5.69 |
| `zstd` 3 | 1026 / 1223 | 6.48 / 6.82 (1.90) | 6.30 / 6.62 (1.90) | 14.78 / 16.09 (2.64) | 13.11 / 14.02 |
| `seqlz-fast` | 1138 / 1508 | 3.67 / 3.86 (1.83) | 3.60 / 3.79 (1.83) | 7.03 / 7.69 (2.56) | 5.82 / 6.27 |
| `seqlz-fast-lit` | 1069 / 1367 | 3.84 / 4.17 (1.83) | 3.77 / 4.10 (1.84) | 7.57 / 8.48 (2.59) | 6.34 / 7.01 |

| Mi 9T, phone pages, A76 | bytes per page | warm | after 64 KiB | after 256 KiB | cold, after 2 MiB | swap-out per page | all in one call |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `lz4` | 1300 | 5.25 (2.54) | 4.96 (2.59) | 5.22 (2.77) | 8.34 (5.11) | 14.39 | 10.27 |
| `lzo` | 1216 | 6.41 (2.60) | 6.02 (2.61) | 6.33 (2.76) | 9.72 (5.11) | 15.49 | 11.25 |
| `zstd` 3 | 898 | 16.94 (2.70) | 16.58 (2.73) | 17.06 (2.84) | 23.48 (5.61) | 41.90 | 32.92 |
| `seqlz-fast-lit` | 934 | 5.91 (2.60) | 5.71 (2.66) | 6.19 (2.81) | 10.48 (5.23) | 16.48 | 12.25 |

| Mi 9T, phone pages, A55 | bytes per page | warm | after 64 KiB | after 256 KiB | cold, after 2 MiB | swap-out per page | all in one call |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `lz4` | 1300 | 15.91 (5.99) | 14.38 (5.93) | 16.51 (7.48) | 71.26 (50.97) | 41.41 | 30.90 |
| `lzo` | 1216 | 17.44 (6.10) | 16.02 (5.97) | 18.38 (7.54) | 72.95 (50.78) | 44.50 | 33.66 |
| `zstd` 3 | 898 | 48.28 (8.28) | 44.34 (6.61) | 46.87 (8.22) | 140.36 (57.59) | 163.54 | 132.39 |
| `seqlz-fast-lit` | 934 | 17.90 (6.01) | 17.51 (6.04) | 20.78 (7.52) | 82.92 (51.65) | 49.83 | 38.71 |

**Where the codec's part goes, PC.** A third swap-in per run, flushed, with `zcomp_decompress()` timed
alone in zram (`zram_decomp_ns` of `zram-prefetch.patch`); the timing adds about 0.1 µs to the fault, so
this pass is apart from the table. First dump, means in µs:

| codec | whole swap-in | the kernel's part | zram and zsmalloc | `zcomp_decompress()` | its share |
| --- | --- | --- | --- | --- | --- |
| `lz4` | 3.51 | 1.93 | 0.16 | 1.43 | 41% |
| `lzo-rle` | 3.98 | 1.94 | 0.16 | 1.88 | 47% |
| `zstd` 3 | 6.88 | 2.04 | 0.11 | 4.73 | 69% |
| `seqlz-fast` | 3.95 | 1.99 | 0.09 | 1.87 | 47% |
| `seqlz-fast-lit` | 4.13 | 1.97 | 0.13 | 2.04 | 49% |

![The whole page fault per codec, the kernel's part in grey](../plots/swap-fault.svg)

What it says:

* **Decompression is 41% of `lz4`'s cold swap-in on the PC, not 10%.** 1.43 µs of 3.51, zram and
  zsmalloc 0.16, the kernel 1.93. How the 0.32 µs of the talk were measured, the slide does not say;
  here the compressed data is cold and the page decompressed into is new.
* **The kernel's part is the same for every codec, so the gaps shrink.** `seqlz-fast-lit` swaps in 18%
  and 26% slower than `lz4` on the PC's two dumps, the codec alone 41% and 55%, and stores 27% and 24%
  less. On the phone's own pages it stores 28% less than `lz4` and 4% more than `zstd`, and swaps in
  13% slower warm on both cores, 15% to 26% with other data before. `zstd` takes 2 to 3.2 times
  `lz4`'s swap-in.
* **On the A55, 2 MiB of other data is mostly the kernel waiting for memory.** A same-filled page takes
  51 µs then, 6 µs warm and 7.5 µs after 256 KiB. Up to 256 KiB the kernel's code and data stay in
  the caches; which of these a real swap-in sees depends on what ran before it. The first fault of a
  burst after an app was in the background is closer to 2 MiB, the ones after it to 256 KiB or warm.
* **A fault on a new anonymous page, without swap, is 0.78 µs on the PC** (p50), so zram's swap path
  adds about 1 µs to it. On the phone this baseline ran with a bug that touched some pages twice, so
  it is left out.
* **Swap-out:** the same-filled page takes 2.5 µs per call on the PC, `seqlz-fast-lit` 17% to 19% more
  than `lz4` per page, 19% to 22% in one call. On the phone 15% to 25%.

**The read harness and the fault disagree on `seqlz-fast-lit`.** In zram's `O_DIRECT` read it is 0.12 to
0.20 µs slower than `lz4` with its prefetch, 0.22 to 0.35 µs without, whether the codecs take turns on
every page or each has a boot of its own (first dump, means in µs):

| `run.sh` read mode, first dump | `lz4` | `seqlz-fast-lit` |
| --- | --- | --- |
| one codec per boot, compressed data flushed, without / with the prefetch | 2.59 / 2.51 | 2.81 / 2.63 |
| one codec per boot, flushed, another page first, without / with | 2.64 / 2.56 | 2.94 / 2.76 |
| five codecs taking turns, compressed data flushed, without / with | 2.50 / 2.45 | 2.85 / 2.63 |
| five codecs taking turns, flushed, another page first, without / with | 2.62 / 2.59 | 2.90 / 2.72 |

In the fault it is 0.59 µs slower, and `zcomp_decompress()` alone shows the same 0.61. So the decoder
itself is slower in a fault. Likely, not measured: the fault path touches page tables, the allocator,
the rmap and the LRU between two decompressions, which pushes `seqlz`'s tables out of the caches;
`lz4` has none. The fault is closer to a real swap-in, so its numbers are the ones to use. If they
hold, `seqlz-fast-lit` costs `r * 0.51` µs, 0.17 µs at `r = 0.34`, per page written more against
`lz4` than the score has now, which has it 0.08 µs slower; not recomputed yet. Tables that stay in the
caches, or a prefetch of all of them on x86, might get some of it back. They do not, see
[The decoder in a fault](#the-decoder-in-a-fault-028-µs-slower-than-in-zrams-read-benchmark-warm-caches-give-back-012):
the gap to the read benchmark is 0.28 µs, and warm tables give back at most 25 ns of it.

Without the prefetch in the module, on the same phone pages, `seqlz-fast-lit` swapped in 1 µs slower
on the A55 warm and 0.2 µs slower on the A76 cold, as "The phone's module did not prefetch the
compressed data" found for zram's reads.

## The decoder in a fault: 0.28 µs slower than in zram's read benchmark, warm caches give back 0.12

Status: measurement, 2026-10-07. Now: The remaining 0.17 µs are found in 'The decoder in a fault, found' (branch prediction).

*Is `seqlz`'s decoder slower in a page fault because its tables leave the caches between two faults, as
"The whole page fault" guessed? Measured: the decoder is slower in a fault, by less than thought, and
cold caches are less than half of it. Nothing in the codec changed.* Code: `zram.zram_warm` in
`tools/zram-vm/zram-prefetch.patch` and `backend_seqlz.c`, `seqlz.decomp=1` in `tools/zram-vm/init.c`.

The 0.4 µs of "The whole page fault" compared two different things: `zcomp_decompress()` alone in the
fault against the whole `pread()` of the read benchmark. The read benchmark now times
`zcomp_decompress()` alone too, with `seqlz.decomp=1` on the kernel command line. Its closest
condition to a fault is "flushed, other page first": the compressed data flushed, and before it the
same codec decoded another page, so there is no training on the page itself. Kernel VM of
`tools/zram-vm/run.sh` at `986c24e0fe44`, gcc 16.2.1, CPU 2 of a Ryzen 9 7950X at 4.5 GHz, boost off,
20 000 pages of the first desktop dump, `lz4` and `seqlz-lit` in every boot, the backend's prefetch,
means over the pages in ns:

| `zcomp_decompress()` alone | `lz4` | `seqlz-fast-lit` | gap |
| --- | ---: | ---: | ---: |
| read benchmark, flushed, other page first (2 boots) | 1364, 1349 | 1658, 1667 | 306 |
| swap-in fault, flushed (5 boots) | 1411 to 1428 | 2001 to 2015 | 590 |

So the fault adds 0.35 µs to `seqlz-fast-lit`'s decoder and 0.06 µs to `lz4`'s, and the gap between
them grows by 0.28 µs. In the read benchmark the whole `pread()` shows 0.26 to 0.28 µs of the 0.31.

**Warm caches, outside the timed call.** `zram.zram_warm=N` runs something right before the timed
`zcomp_decompress()` of a swap-in: 1 reads every cache line of `seqlz`'s tables (43 280 bytes) and of its
literal scratch, 2 decodes a made-up page of about 100 sequences and coded literals, which warms the
decoder's code, the tables it uses and the branch predictors, on another page. 3 writes the destination
page, for every codec, 4 does 3 and 2. `MODE=swap`, the same setup, ns:

| `zram_warm` | boots | `lz4` | `seqlz-fast-lit` | gap |
| --- | ---: | ---: | ---: | ---: |
| 0, nothing | 5 | 1411 to 1428 | 2001 to 2015 | 590 |
| 1, tables and scratch read | 2 | 1406, 1412 | 1982, 2001 | 583 |
| 2, a page decoded before | 2 | 1421, 1425 | 1954, 1955 | 532 |
| 3, the destination written | 2 | 1384, 1422 | 1938, 1942 | 537 |
| 4, both 3 and 2 | 2 | 1403, 1408 | 1875, 1882 | 473 |

* **The tables are not it.** Read before the decode, they make it 6 to 25 ns faster. The prefetch of
  all of them, which x86 builds already do, leaves little to gain.
* **Everything warm gives back 0.12 µs of the 0.28.** The decoder's code and branch predictors are
  about 50 ns, the destination page about 65 ns, which a fault takes new from the allocator, where the
  read benchmark decodes into the same buffer every time. `lz4` gains up to 30 ns from the same.
* **0.17 µs are not found here.** They are branch prediction: the read benchmark decodes a page several
  times in a row, see [The decoder in a fault, found](#the-decoder-in-a-fault-found-110-branch-mispredictions-per-page-that-a-decode-of-the-same-page-before-hides).

The fault's times, not the read benchmark's, are what a swap-in waits for, and the score is not
recomputed with them yet, see "The whole page fault". Warming the caches in the kernel is no fix: the
warm-up costs more than it saves, with mode 2 the whole swap-in took 2.0 µs longer.

```sh
KARGS="zram.zram_prefetch=8 zram.zram_warm=2" MODE=swap ALGOS=lz4,seqlz-lit tools/zram-vm/run.sh <linux tree> <corpus>
KARGS="seqlz.decomp=1" ALGOS=lz4,seqlz-lit tools/zram-vm/run.sh <linux tree> <corpus>
```

## The decoder in a fault, found: 110 branch mispredictions per page that a decode of the same page before hides

Status: measurement, 2026-10-07. Now: 'Which branches: three in the sequence loop' locates the misses; 'The refill without its branch' removes part of them; on 31 Oct levels 1 and 2 missed only 3 to 15 branches per page more than `lz4` ([branch misses per read](decoder.md#branch-misses-per-read-on-the-mi-9t-levels-1-and-2-miss-4-to-15-more-than-lz4-per-page-level-3-33-to-79-more-half-of-it-the-deltas)).

*What are the 0.17 µs that cold caches do not explain in "The decoder in a fault"? The branch
predictor. `seqlz-fast-lit`'s decoder mispredicts about 110 branches per page more in a fault than right
after it decoded the same page, and every benchmark so far decoded a page more than once.* Code:
`zram.zram_pmu` and `zram.zram_warm=5` to `7` in `tools/zram-vm/zram-prefetch.patch` and
`backend_seqlz.c`, `seqlz.cond` in `tools/zram-vm/init.c`.

**perf kvm was the wrong tool.** Sampling the guest from the host with periods of 100 000 cycles and 500
cache misses gave 75 000 samples a second, each one an interrupt of the guest, and `lz4`'s swap-in
took 7.1 instead of 3.5 µs. Periods long enough not to disturb leave too few samples in the decoder.
So zram counts instead: `zram.zram_pmu=1` creates six of the guest's counters at boot and adds up
their difference around every timed `zcomp_decompress()`, kernel only. Every read of a counter exits
to the host, which costs 77 to 80 µs per call and stirs the caches the same way in every mode: the
counts are the guest's alone, but not those of an undisturbed fault. The data TLB counter is not
supported in the guest and reads 0.

**Decoding the same page right before.** Two more warm-ups of the kind of "The decoder in a fault": 5
decodes the compressed page of the fault before, a real page instead of 2's made-up one, and 6 also
writes the destination. 7 decodes this very page once, right before it is timed, as the read
benchmark does without meaning to: it reads every page 6 times in a row, once per codec and prefetch
mode, so "other page first" still decoded the same page with the same codec a few reads earlier. The
same setup as there, `zcomp_decompress()` alone, means in ns:

| `zram_warm` | boots | `lz4` | `seqlz-fast-lit` |
| --- | ---: | ---: | ---: |
| 0, nothing | 3 | 1415 to 1442 | 1991 to 2017 |
| 5, the page before decoded again | 2 | 1416, 1437 | 1933, 1964 |
| 6, 5 and the destination written | 2 | 1386, 1391 | 1864, 1873 |
| 7, this page decoded before | 2 | 1429, 1430 | 1412, 1419 |

With `zram.zram_pmu=1`, per `zcomp_decompress()` of 58 098, one boot each:

| `seqlz-fast-lit` | `zram_warm=0` | `zram_warm=7` |
| --- | ---: | ---: |
| cycles | 13 436 | 11 569 |
| instructions | 24 087 | 24 082 |
| branch misses | 200.9 | 89.5 |
| L1 data cache misses | 389.4 | 386.1 |

`lz4`, without a warm-up in either boot, 162.3 and 161.6 branch misses.

* **Another page decoded before does not help, the same page does.** 5 gives back about 50 ns, as 2 did. 7
  gives back 0.6 µs and makes `seqlz-fast-lit` as fast as `lz4`.
* **It is branch prediction, not the caches.** With 7, the branch misses fall by 111 and the cycles by
  1867, about 17 cycles per miss; instructions and L1 misses stay the same.
* **Every number of the decoder before this is too good for it.** The read benchmark of
  `tools/zram-vm/run.sh` reads each page 6 times in a row, and the userspace harness takes the median of
  5 decodes per page, probably with the same effect, not measured. `MODE=swap` decodes each page once
  per pass, with 20 000 other pages in between, and is what a swap-in waits for: `seqlz-fast-lit`
  decodes 0.59 µs slower than `lz4` there, not 0.31.
* **Where the decoder can still get faster.** About 200 branch misses per page in a fault, counted with
  the counters' exits in between, 110 of them in branches that a predictor gets right only after it saw
  the page. A decoder with fewer branches that depend on the data would gain up to about 0.5 µs per
  swap-in. Which branches they are: [Which branches](decoder.md#which-branches-three-in-the-sequence-loop-are-58-of-the-130-misses-of-a-page-seen-once).

```sh
KARGS="zram.zram_prefetch=8 zram.zram_warm=7" MODE=swap ALGOS=lz4,seqlz-lit tools/zram-vm/run.sh <linux tree> <corpus>
KARGS="zram.zram_prefetch=8 zram.zram_pmu=1" MODE=swap ALGOS=lz4,seqlz-lit tools/zram-vm/run.sh <linux tree> <corpus>
```
