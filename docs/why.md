# Why a new codec for zram

*The case for seqlz and against it, for whoever reviews the series.*

I wrote seqlz, so this is the argument of its author. To keep it checkable, every number here has its
hardware, its date and a link to the measurement, or it says "not measured". The cons that I cannot
refute are in it as they are. The numbers of section 3 are from one run per machine, of 1st January 2027 where
nothing else is said, those of section 4 from one run of 11th November, so that they compare with each other; the history
of every design behind them is in
[explored-designs.md](explored-designs.md).

## Contents

1. [What seqlz is for](#1-what-seqlz-is-for)
2. [What it costs the kernel](#2-what-it-costs-the-kernel)
3. [What it buys](#3-what-it-buys)
4. [The alternatives](#4-the-alternatives)
5. [Objections](#5-objections)
6. [What would make it not worth merging](#6-what-would-make-it-not-worth-merging)
7. [Open, and what would settle it](#7-open-and-what-would-settle-it)
8. [On a dump of your own](#8-on-a-dump-of-your-own)

## 1. What seqlz is for

zram keeps swapped-out pages compressed in RAM, so every byte a codec saves is RAM the system gets
back, and every µs it takes is spent in a page fault or in reclaim. Today zram users pick between
`lz4` and `lzo-rle`, fast and large, and `zstd`, small and 2 to 4 times slower per page. seqlz is a
codec for single 4 KiB pages in between: LZ sequences coded with fixed Huffman tables that are part of
the format, three levels of the compressor, one decoder.

zram as swap in a kernel VM, Ryzen 9 7950X at a fixed 4.5 GHz, the mean over four zram dumps of a phone
and a desktop, 1st January 2027 ([the run](explored-designs/score.md#the-numbers-again-on-1st-january-2027-with-the-deltas-seqlz-2-stores-30-less-than-lz4-in-7-more-time-in-the-vm-08-more-than-zstd-3-in-half-its-time)):
`seqlz-2` stores a page in 25.5% of its size in 10.19 µs per page written, `lz4` in 36.5% in 9.52 µs.
That is 30% less memory for 7% more time: about 112 MiB less for every GiB of pages in zram, for
0.17 s more CPU time per GiB written. "Per page written" is a swap-out plus 0.73 swap-ins, the reads
per write of a phone in daily use ([plan.md §1.1](plan.md#11-the-score-memory-against-time-not-bars)).

## 2. What it costs the kernel

- **Code.** `lib/seqlz/` and a zram backend of 89 lines. The three levels go in as one patch each,
  912, 673 and 448 lines of code on 1st January 2027, with the program that generates the tables and
  the interface, so that a reviewer sees what each level costs and can stop at one. With comments they
  are 3679 lines, without the generated code lengths and the KUnit tests. The tests and the backend are
  one patch each after them, for all three levels.
- **A decoder for untrusted input.** zram feeds the decoder only what its own compressor wrote, but a
  decoder in `lib/` has to be safe on any input: it never reads or writes outside its buffers and
  ends in bounded time. It is fuzzed in CI and continuously (ClusterFuzzLite), with ASan, UBSan and MSan;
  two decoders written in a clean room from [format.md](format.md) alone decode 25 billion inputs the
  same as `seqlz_decompress()` ([format-check-results.md](format-check-results.md)). KUnit tests, and a
  swap thrash of 34.3 million pages at all three levels under KASAN, lockdep and UBSan without a report
  ([plan.md §9](plan.md#9-where-the-project-stands-and-the-next-actions)). The deepest stack frame is
  368 to 552 bytes on the four architectures CI builds, `seqlz_decode_literals()`, `code_slots()` or
  `seqlz_code_own()`; `tools/kernel-port/check.sh` fails at 1024.
- **A frozen format.** The tables are part of the format, 5 188 bytes of code lengths. zram's pages do
  not outlive a boot, so a later kernel can change format and tables, but each change is a patch to
  review, and what is merged first is what users get.
- **A maintainer.** One, me. Nobody uses seqlz outside this repository yet.
- **Work memory per CPU.** 8 KiB for `seqlz-1`, 16 KiB for the other two, against 20 KiB for `lz4`
  and 188 KiB for `zstd` 3, as `kmalloc()` and `vmalloc()` hand them out with zram's split contexts
  ([work memory](explored-designs/score.md#work-memory-per-cpu-in-the-score-zstd-3-drops-off-the-hull-below-27-and-79-mib-in-zram-per-cpu),
  the README for seqlz's).

## 3. What it buys

![Memory per page against the time per page written for lz4, lzo-rle, zstd 3 and seqlz levels 1 to 3 in the kernel VM](plots/levels-vm.svg)

Memory as % of the page, time per page written in µs, write + 0.73 × cold read, 1st January 2027, the Pixel 9a 22nd December 2026:

| codec | kernel VM, x86-64 | Mi 9T in its own kernel, A76 / A55 | Pixel 9a userspace, X4 / A720 / A520 |
| --- | --- | --- | --- |
| `lz4` | 36.5%, 9.52 | 33.3%, 14.68 / 44.06 | 33.3%, 5.51 / 6.28 / 14.94 |
| `lzo-rle` | 34.9%, 9.64 | not in its kernel | 32.0%, 5.42 / 6.07 / 14.71 |
| `seqlz-1` | 29.1%, 9.22 | 26.1%, 15.30 / 47.57 | 26.1%, 5.41 / 6.50 / 19.64 |
| `seqlz-2` | 25.5%, 10.19 | 22.6%, 17.41 / 56.39 | 24.3%, 5.85 / 7.22 / 21.88 |
| `seqlz-3` | 25.2%, 10.60 | 22.4%, 18.23 / 59.30 | 21.9%, 7.37 / 9.01 / 27.18 |
| `zstd` 3 | 25.3%, 20.22 | 23.2%, 40.18 / 130.80 | 23.2%, 16.86 / 19.12 / 64.91 |

The VM is the mean over four zram dumps, two of a phone and two of a desktop, 20 000 pages each, 3
boots. The Mi 9T (Linux 4.14 with the `zstd` 1.5.7 of 7.4-rc3, NDK r21e's clang 9) and the Pixel 9a (no root, clocks not fixed, the codec
in a harness, not zram, and the seqlz of 22nd December) use 19 775 pages of one phone session. `seqlz-2` is smaller than `zstd` 3 on the
phone's pages, 2.6% on that session, but not on a desktop's: in the VM it takes 0.7% and 4.9% more memory
on the two desktop dumps, `seqlz-3` 0.9% less and 2.8% more. In the harness's model of zsmalloc, over ten samples, `seqlz-2` stores 0.1% less on the
mean, from 2.9% less on a phone's to 6.4% more on a desktop's, and `seqlz-3` 1.4% less. The runs:
[the VM and the Mi 9T](explored-designs/score.md#the-numbers-again-on-1st-january-2027-with-the-deltas-seqlz-2-stores-30-less-than-lz4-in-7-more-time-in-the-vm-08-more-than-zstd-3-in-half-its-time),
[the Pixel 9a](explored-designs/score.md#the-numbers-again-on-22nd-december-in-the-vm-and-on-the-pixel-9a-seqlz-3-13-below-zstd-3-in-57-of-its-time).

Which codec is best depends on what a µs per page is worth to you in bytes per page. In the VM
`seqlz-1`, `seqlz-2` and `seqlz-3` each have the lowest memory plus time for some such exchange rate:
from `seqlz-1` to `seqlz-2` at 151 bytes per µs, to `seqlz-3` at 34. `lz4`, `lzo-rle` and
`zstd` 3 have it for none, as `seqlz-1` is smaller and faster than the first two. On one of the desktop dumps alone `zstd` 3 has it below 3 bytes per µs.
On the Mi 9T `lz4` is still the fastest. On the big core the steps from it are at 472, 68 and 11 bytes per µs, on the little core at 83, 16 and 3:
there seqlz pays only if memory is dear.

A kernel build in a VM with zram as its only swap shows what this means for a whole job. On 16 CPUs of a Ryzen 9 7950X at 3.6 GHz,
with 1280 MiB of RAM, it takes 179.6 s with `seqlz-2`, 208.0 s with `lz4` and 211.3 s with `zstd` 3, the mean of 4 runs. In December
it took 263.7 s with 1 GiB and `seqlz-2` and 331.7 s with `zstd` 3, and with `lz4` it ran out of memory in 3 of 3 runs. With 2 GiB all codecs were within 2%
([kernel build](explored-designs/score.md#a-kernel-build-short-of-memory-13-faster-with-seqlz-2-than-with-lz4-at-1280-mib-15-faster-than-with-zstd-3-and-at-1-gib-lz4-does-not-finish)).
The three levels are within 0.8% of each other there, so it does not tell which level to use.

Two more jobs in such a VM, with 4 CPUs, give the same picture: a browser with 24 tabs and a search server. When memory is tight, `seqlz-2` takes 24% and 28% less time than `lz4`
and 27% and 17% less than `zstd` 3, in 6 of 6 rounds, and `seqlz-3` is as fast in the browser and 2% slower in the search. With a bit more RAM it was 4% to 5% less than `lz4` and 26% and 10% less than `zstd` 3 in December
([search and tabs](explored-designs/score.md#a-search-server-and-a-browser-short-of-memory-seqlz-2-16-to-27-faster-than-lz4-lzo-rle-and-zstd-3-at-the-tight-size-4-to-26-at-the-moderate-one)).

On the Mi 9T 24 apps are launched in turn, with 2304 MiB of its RAM locked and the same 5 GiB of swap for every codec, 48 counted launches per run and 7 runs per codec, on 29th December 2026. The mean launch takes
855 ms with `lz4`, 637, 644 and 636 with the three levels and 642 with `zstd` 1.5.7, the one of Linux 7.4-rc3. zram's memory at the end is 768, 579, 559, 513 and 516 MiB. Against `lz4` `seqlz-3` is faster in 7 of 7
repetitions (p = 0.017). Against `zstd` there is no difference in the launch time (p = 0.65), only in the CPU time of the kernel, 690 instead of 768 s, in 7 of 7 repetitions ([app test](explored-designs/phones.md#the-app-test-with-the-same-disksize-for-every-codec-seqlz-3-launches-apps-26-faster-than-lz4-with-34-less-memory-as-fast-as-zstd-157-for-10-less-cpu-time-in-the-kernel)).

Why so little against `zstd`? The phone swaps about 4000 pages per second there, the browser with its 24 tabs 120 000 to 170 000. Compressing and decompressing are 10% of the phone's CPU time with `zstd`
([profile](explored-designs/phones.md#where-the-cpu-time-goes-in-the-app-test-with-zstd-157-the-codec-is-10-of-it-finding-the-pages-to-swap-out-12)), and `kswapd` does most of it in the background. With the two big cores
switched off it can't keep up as well, and then `seqlz-3` launches apps in 807 ms and `zstd` in 866, faster in 6 of 6 repetitions (p = 0.030, [slower phone](explored-designs/phones.md#the-mi-9t-without-its-big-cores-seqlz-3-launches-apps-7-faster-than-zstd-157-and-waits-26-less-for-memory)).
The battery does not notice: per page `zstd` takes 2.0 to 2.5 times the energy, for the whole phone the difference is 2%, within the noise ([energy](explored-designs/phones.md#energy-per-page-on-the-mi-9t-zstd-157-takes-20-to-25-times-that-of-seqlz-3-the-whole-phone-in-the-app-test-2-more-within-the-noise)).

Until 28th December the test gave each codec its own swap size, scaled to the same RAM. That of `lz4` filled up, Android closes apps then, and `lz4` had 44 cold launches of 48 where `seqlz-3` had 6
([20 runs](explored-designs/phones.md#the-app-test-with-20-runs-per-codec-60-cold-launches-of-48-with-seqlz-3-114-with-zstd-3-161-with-seqlz-2-439-with-lz4)). With the same size for all it is 3.9 and 0.1. That `zstd` was also
the one of kernels up to 6.11, with 768 KiB of tables for a page of 4 KiB instead of 32
([the tables](explored-designs/phones.md#zstd-3-on-the-mi-9t-with-the-tables-zram-gives-it-since-linux-612-670-ms-per-launch-in-the-app-test-seqlz-3-598-seqlz-2-783-with-the-older-ones-a-write-takes-24-times-as-long)).

It is one phone and one PC, and in all of these tests the memory is set so tight that a program has to swap. With enough RAM the codec does not matter.

<details>
<summary>The phones as charts, the slowest pages, and how the VM times</summary>

The Mi 9T in its own kernel, and the Pixel 9a's three kinds of core in userspace, the same pages:

![seqlz's levels against lz4 and zstd 3 on the Mi 9T, memory against time](plots/levels-phone.svg)

![Memory against the time to write and to read a page on the Cortex-X4, A720 and A520 of a Pixel 9a](plots/pixel-cores.svg)

**How the VM times.** [`tools/zram-vm/run.sh`](../tools/zram-vm/run.sh) boots a kernel with every
codec as a zram backend, one CPU of the Ryzen 9 7950X fixed at 4.5 GHz, 3 boots per dump with the
codecs in turns. With `MODE=swap`, the numbers above, a program in the VM swaps each page out and
faults it back in, so a time is the whole fault, the kernel's part included. Without it, zram's reads
and writes are timed with `pwrite` and `pread`, the compressed page flushed from the cache before a
cold read; that decode follows one of the same page, which trains the branch predictor, so such reads
are a little faster than a swap-in's. The chart has them, with the codec alone in a hot loop on the
left, in thousands of CPU cycles per page:

![seqlz-2 against zram's codecs: cycles in a hot loop, and write, cold read and memory in the kernel VM](plots/seqlz-speed.svg)

**The slowest pages.** In that read mode, 1st January 2027, on the two desktop dumps, p99 is the
time 99% of the 20 000 pages stay below: `seqlz-2` reads cold pages in 5.23 and 5.29 µs at p99,
`lzo-rle` in 4.86 and 5.12, `lz4` in 4.42 and 4.37; it writes in 10.1 and 10.2 µs, `lz4` in 9.7 and
10.0, `zstd` 3 in 24.5 and 24.8
([the run](explored-designs/score.md#the-numbers-again-on-1st-january-2027-with-the-deltas-seqlz-2-stores-30-less-than-lz4-in-7-more-time-in-the-vm-08-more-than-zstd-3-in-half-its-time)).
The slowest pages found, made up to be slow, cost `seqlz-2` 1.59 times the p99 of real pages to
decode, `lz4` 2.58 times its own, 6th October 2026
([worst case](explored-designs/decoder.md#the-worst-case-the-slowest-pages-found-cost-13-times-the-p99-of-real-ones-as-for-lz4)).

**Work memory.** One `kmalloc()` per CPU: the matcher's hash table of 8192 bytes, and at levels 2 and
3 the decoder's 6160 bytes, a buffer it decodes literals into and level 3's decode table of the page's
own; with one zram context per CPU the two share 8 KiB, with split contexts they take 8 and 8 KiB. `lz4` takes 16 416 bytes from `vmalloc()`, 5 pages.
The tables are generated when the kernel is built, constant data that all CPUs share.

</details>

## 4. The alternatives

All in one kernel VM run of 11th November 2026, set up as the run of section 1 but with boost on, so its
times are lower for every codec and compare only with each other:
the mean over the same four dumps, memory as % of the page, µs per page written
([the run](explored-designs/score.md#all-alternatives-in-one-run-11th-november-no-zstd-level-stores-less-than-seqlz-2-in-less-time-wkdm-on-the-hull-at-the-fast-end)).

![seqlz's levels, lz4 and lzo-rle against zstd at every level from -5 to 22, in zram as swap: memory against the swap-out, the cold swap-in and the time per page written](plots/zstd-levels-1111.svg)

| alternative | memory | µs per page written | where it wins |
| --- | ---: | ---: | --- |
| `lz4` | 36.5% | 7.28 | the fastest swap-in but one, 2.65 µs |
| `lzo-rle`, zram's default | 34.9% | 7.38 | about as good as `lz4`: 4.5% less memory for 0.10 µs more |
| WKdm, Apple's C version | 50.1% | 6.44 | the fastest write, 4.13 µs: the best choice above 666 bytes per µs |
| `seqlz-1` | 29.1% | 7.75 | from 218 to 624 bytes per µs |
| `seqlz-2` | 26.4% | 8.26 | from 33 to 218 bytes per µs |
| `seqlz-3` | 24.2% | 10.96 | below 33 bytes per µs, down to where only `zstd` 12 and above store less |
| `zstd` 3 | 25.3% | 16.15 | nowhere: 4.5% more memory than `seqlz-3` in 1.47 times its time |
| `zstd` -5, -3, -1 | 38.4%, 34.3%, 29.5% | 10.35, 10.91, 11.50 | nowhere: more memory than `seqlz-2` in more time |
| `zstd` 1, 2, 5, 7, 9 | 25.8% to 24.4% | 15.09 to 68.46 | nowhere: more memory than `seqlz-3` in more time |
| `zstd` 12, 15, 19, 22 | 23.7% to 23.2% | 171 to 986 | 0.5 to 1.0 points of the page less than `seqlz-3`, for 160 µs and more per page |
| `lz4hc` | 32.7% | 36.14 | the fastest swap-in, 2.52 µs; nowhere on the line |

Levels 2 and 3 changed since that run. On 1st January 2027 `seqlz-2` stores 25.5% of a page in 1.07 times `lz4`'s
time, here it was 26.4% in 1.13 times. `seqlz-3` stores 25.2% in 1.04 times `seqlz-2`'s time, here it was 24.2% in 1.33 times.
So `zstd` 5, 7 and 9, at 24.6% to 24.4%, now store less than it too, for about 20 µs and more per page.

The line of best choices goes WKdm, `lzo-rle`, `seqlz-1`, `seqlz-2`, `seqlz-3`; `lz4` is a few bytes
per µs above it, next to `lzo-rle`. Three more, two of them from other runs:

- **`lz4` in hardware**, e.g. Qualcomm's `qpace-lz4`: no hardware here. In this run, with `lz4`'s own
  time set to 0 and the swap's costs left, `seqlz-2` stays the best choice up to 81 to 84 bytes per µs
  on the four dumps.
- **`lz4` and `zstd` with a dictionary**, trained on one desktop dump and measured on a later one, in
  userspace on 23rd September: `lz4` 0.70% less memory, still 3.48% above `lzo-rle`; `zstd` 3 6.97%
  more ([dictionaries](explored-designs/other-codecs.md#lz4-with-a-dictionary)). Not in the VM.
- **zram's recompression**, writing with a fast codec and compressing idle pages again with a second:
  7.8 to 10.1 µs per idle page with `seqlz-3`, 13.3 to 15.9 with `zstd` 3, VM, 16th October
  ([recompression](explored-designs/recompression.md#recompression-with-level-3-78-to-101-µs-per-page-level-3s-memory-at-level-1s-write-time-on-the-hull-where-idle-time-weighs-less-than-03)).
  It complements seqlz rather than replacing it: `seqlz-1` writes, `seqlz-3` recompresses.

## 5. Objections

**"A swap-in is what the user waits for, and you made it slower."** That is right. A cold swap-in of
`seqlz-2` takes 3.92 µs in the VM against `lz4`'s 3.35, 17% more; on the Mi 9T's little core 33.39
against 25.26 µs, 32% more, 1st January 2027. It is mostly the work of the decoding: in a hot loop on the Ryzen `seqlz-2` needs 22 428 instructions per
page, `lz4` 11 763. Mispredicted branches are not the reason any more, on 31st October 2026 `seqlz-2` had 4 per page
more than `lz4` on the A76 and the Ryzen, and 15 more on the A55
([branch misses per read](explored-designs/decoder.md#branch-misses-per-read-on-the-mi-9t-levels-1-and-2-miss-4-to-15-more-than-lz4-per-page-level-3-33-to-79-more-half-of-it-the-deltas)).
The exchange rates above weigh this: on the little core `seqlz-1` pays only where a µs per page
written is worth less than 83 bytes per page. How much a phone's user feels 8 µs more per swap-in on a
little core is not measured.

**"Your tables are trained on your machines."** Partly right. They are trained on three sessions of
one phone under memory pressure, the resident pages of one desktop and a third zram dump of that
desktop. On five populations they never saw, Chrome and Firefox on the desktop, the same phone 12 days
later, and the Android 13 and 15 emulators, tables trained on each would gain 1.2% at `seqlz-2` and
0.7% at `seqlz-3`, and `seqlz-3` stayed below `zstd` 3 on all five, 16th October 2026
([five populations](explored-designs/tables.md#the-tables-on-five-new-page-populations-tables-of-their-own-12-smaller-at-level-2-07-at-level-3-kept-as-they-are)).
A workload whose pages look like none of these is not measured.

**"Android is moving to 16 KiB pages."** That is right, and seqlz has no format for them. The library
takes blocks of 4 KiB with any page size, and the zram backend needs 4 KiB pages. Four blocks of 4 KiB
take more memory than one block of 16 KiB with tables of its own: 10.9% to 11.7% on groups of four adjacent
pages of desktop processes, 6.5% to 8.5% on groups of four swap slots of the Android 17 emulator. `seqlz-3`
then stores 8.8% and 1.7% more than `zstd` 3 on the whole page, instead of 2.4% and 4.5% less
([16 KiB](explored-designs/16k-pages.md#the-emulators-16-kib-pages-are-four-swap-slots-of-4-kib-on-real-neighbours-four-blocks-cost-11-to-12-not-7-to-9-measured),
[plan.md §3.5](plan.md#35-page-size-is-not-always-4-kib)). Blocks of 16 KiB would not need tables of
their own: with the 4 KiB tables they take 0.5% to 2.2% more on the same groups
([4 KiB tables on 16 KiB blocks](explored-designs/16k-pages.md#16-kib-blocks-with-the-4-kib-tables-05-to-22-more-memory-than-tables-trained-for-them-measured)).
Times on 16 KiB pages: not measured. Pages of a kernel that really has 16 KiB pages: not measured.

**"Just run `zstd` at a lower level."** The negative levels store more than `seqlz-2` and are still
slower, see section 4: no level from -5 to 22 stores less than `seqlz-2` in less time.

**"`lz4` in hardware makes this moot."** Even at 0 µs for `lz4` itself, the swap's own costs stay,
and `seqlz-2` stores 30% less. On a device with such an engine the range where seqlz is the better
choice shrinks, by the what-if of section 4 to 84 bytes per µs and below. Not measured on hardware.

**"Nobody uses it, and one person maintains it."** That is right. The dumps it was measured on hold
keys and passwords and cannot be published, which is why [section 8](#8-on-a-dump-of-your-own) exists.

**"The format will need to change."** Probably, e.g. for 16 KiB pages. zram's pages do not outlive a
boot, so a change needs no migration, but it needs a review each time.

## 6. What would make it not worth merging

Any of these, measured on your own pages with [section 8](#8-on-a-dump-of-your-own):

- `zstd` at some level, or `lz4` or `zstd` with a dictionary, reaching `seqlz-2`'s memory in
  `seqlz-2`'s time.
- `lz4` or `lzo-rle` having the lower memory plus time at the exchange rate your system accepts. In
  the VM run `seqlz-1` needs a µs per page written to be worth less than 1030 bytes per page, on the
  Mi 9T's little core less than 58.
- A phone with 16 KiB pages where four blocks of 4 KiB lose to `zstd` 3 at both memory and time, or to
  `lz4` at the exchange rate its users accept.
- A swap-in on a phone's little core that a user can measure, e.g. in app launch times, at the same
  RAM.

## 7. Open, and what would settle it

- **16 KiB pages.** A format for 16 KiB blocks, or four blocks of 4 KiB, measured on a phone with
  16 KiB pages.
- **A current phone in its own kernel.** The Pixel 9a numbers are a userspace harness; zram there
  needs root, which that phone does not get.
- **The alternatives with boost off, and on the phones.** Section 4's run had boost on; the Mi 9T and
  the Pixel 9a have only `lz4`, `lzo-rle` and `zstd` 3 next to seqlz.
- **The cold swap-in on little cores**, where `seqlz-2` is 32% behind `lz4`.
- **If upstream says "prove it elsewhere first"**, whether a userspace release is the way to do that is
  not decided.

## 8. On a dump of your own

`tools/your-dump.sh` takes a zram dump or a corpus of this repository and prints the table of
[section 3](#3-what-it-buys) for your pages: `lz4`, `lzo-rle`, `zstd` 3 and the three levels as zram
swap in a kernel VM, with the exchange rates. It needs x86-64 with KVM and a Linux tree, and takes
about 5 minutes for 3 boots on 20 000 pages, plus building the kernel:

```sh
cmake -S . -B build -G Ninja && cmake --build build --target seqlz-import-raw seqlz-sample-corpus seqlz-score
.github/fetch-kernel.sh linux 986c24e0fe44f844b44d365b71ce831947f50298
(umask 077; sudo dd if=/dev/zram0 bs=1M iflag=direct | dd of=zram0.raw bs=4096 iflag=fullblock conv=sparse)
sudo tools/pc-bench.sh set                                 # boost off, CPU 2 at a fixed clock
tools/your-dump.sh build linux zram0.raw out
```

`ALGOS=lz4,zstd:-1,zstd:1,seqlz-2` and the like choose other codecs, at most 8 per run. The pages
are whatever was in memory: delete `zram0.raw` and `out/` afterwards. On a rooted phone,
`tools/swap-fault/` and `tools/zram-phone/` measure the same in the phone's kernel, with more setup
([measuring.md](measuring.md#on-an-android-phone)).
