# The swap cost: the one number seqlz is optimized for

**`cost = bytes² × (read + write)`, lower is better.** Everything you need to improve seqlz is on this page: what the
number means, how to measure it, the rules, and what we have not tested. No other document is needed to start.

- [What it means](#what-it-means)
- [Measure it](#measure-it)
- [Test pages](#test-pages)
- [The rules](#the-rules)
- [Ideas, and what was tried already](#ideas-and-what-was-tried-already)
- [Where the formula comes from](#where-the-formula-comes-from)
- [What it gets wrong](#what-it-gets-wrong)

## What it means

seqlz compresses memory pages of 4096 bytes for zram, which Linux uses as swap: pages that are not in use get
compressed and stay in RAM. A program that needs such a page again waits until it is decompressed.

| | what it is |
| --- | --- |
| `bytes` | the memory that zram takes per page it stores, with zsmalloc's rounding to a size class. The last block of memory of each class is partly empty, and this part is left out: with 20 000 pages it moves the number by up to 1.3% by chance ([why](explored-designs/measuring.md#the-swap-costs-bytes-without-the-partly-empty-zspages-which-moved-two-codecs-by-up-to-13-by-chance-kept)) |
| `write` | the time to swap a page out, in µs, the mean over the pages |
| `read` | the time to swap a page in, the page fault, with the compressed data not in the cache, in µs |

**Why is `bytes` squared?** Larger pages hurt twice. Each one takes more memory, and because of that more pages have to be
swapped. So the cost is memory per page × number of swaps × time per swap, and the number of swaps grows with
the size too.

**What is it worth?** 1% fewer bytes are as good as 2% less time for a read and a write together. A change
that saves 1% of the bytes and makes `read + write` 3% slower makes seqlz worse.

**Why do `read` and `write` count the same?** In the jobs we measured, 1 µs of a read cost as much as 0.7 µs of a write in a kernel
build, 1.1 in a search server, 1.6 in a browser and about 4 in app switching on a phone. On the phone the kernel does most writes in
the background. With reads counted anything from 0.7 to 4 times, the formula orders codecs about equally well, so we left the factor out.

The number itself says nothing, it depends on the machine and on the pages. Compare only costs of the same
run. So the command prints it relative to `lz4`, which is always 100, and the change against `main` in percent.
That is what counts. Several sets of pages count the same each.

## Measure it

You need x86-64 with KVM, `qemu-system-x86_64`, gcc, clang, cmake, ninja, and a checkout of Linux:

```sh
.github/fetch-kernel.sh ~/linux-zram 986c24e0fe44f844b44d365b71ce831947f50298    # replaces the directory
```

This is the version we measure with, a newer one should do as well. Change something in `src/`, no commit needed. Then:

```sh
tools/swap-cost.py check                                   # the rules, 20 s
tools/swap-cost.py quick --linux ~/linux-zram <pages>...        # a screen in userspace, 2 minutes
tools/swap-cost.py final --linux ~/linux-zram <pages>...        # swap in a kernel VM, 15 minutes: this one counts
```

`<pages>` is a set of pages without its extension, see the next section. Before `quick` and `final` fix the clock of
the CPU with `sudo tools/pc-bench.sh set`, unless somebody did that for you, and let nothing else run. `tools/pc-bench.sh show 2` works without root:
it is fixed when both ends of the range are the same.

The end of the output looks like this. The change here chose the literal table from every 61st literal instead of every 7th. That is faster, but
the pages get larger:

```text
geometric mean over the 3 sets, each counts the same
lz4           100.00
base           51.13
same           51.13
new            51.72

against base, % (minus is better)
same          +0.07   runs -0.18 to +0.28   worst set +0.13 make
new           +1.03   runs +0.80 to +1.57   worst set +1.93 tabs
VERDICT not better: +1.93% on tabs, no set may get more than 1% worse
```

`base` is `origin/main`, `new` is your `src/`. `same` is `main` built a second time, so its difference to `base` is
noise. **An improvement is only real when the verdict says `better`.** It needs all of this:

- the change is larger than what `same` shows,
- it is an improvement in every run, not only in the mean,
- no set of pages gets more than 1% worse.

The other verdicts are `not better`, when a set gets more than 1% worse, `worse`, and `no difference`. With the last one the change may still be good, but it is
too small to see. Drop it, unless it makes the code simpler.

`quick` measures the codec alone, without the kernel's part of a page fault. Use it to throw away bad ideas. `final`
decides. A noise of more than 1% means something else ran on the machine, so measure again. The times are for 3 sets of pages.

## Test pages

Pages of a real phone or PC hold keys and passwords, so ours are not published. These three ways work
without them:

**From public data, in a VM.** A browser with 24 Wikipedia articles, a search server and a kernel build, each short of memory. The
pages are what zram holds 10 seconds into the job:

```sh
cmake -S . -B build -G Ninja && cmake --build build --target seqlz-import-raw
tools/zram-build/pages.sh ~/articles
export ALGOS=lz4 ROUNDS=1 CPUS=4 WORK=~/zram-build-work
JOB=tabs PAGES=~/articles COUNT=4 MEM=1024M DUMP=tabs.raw tools/zram-build/run.sh ~/linux-zram out-tabs
JOB=search SIZE=150 COUNT=40000 MEM=896M DUMP=search.raw tools/zram-build/run.sh ~/linux-zram out-search
JOB=build MEM=1280M CPUS=16 DUMP_AT=60 DUMP=make.raw tools/zram-build/run.sh ~/linux-zram out-build
for s in tabs search make; do build/seqlz-import-raw --in $s.raw --out $s; done
tools/swap-cost.py quick --linux ~/linux-zram tabs search make
```

**From the Android emulator**, without an account: [tools/android-emu/](../tools/android-emu/README.md).

**From your own machine**, with root: [measuring.md](measuring.md#pages-to-measure-on). Never publish or commit such pages.

**Do not measure on the pages you tuned with.** Take one set for the work and another one, made at another time, for the
last check. When you have only one, say so in the pull request. We check every change again with pages that nobody else has, and with those a codec that is trained for
its own test pages does not get better.

## The rules

`check` tests what a program can test, and `quick` and `final` do it first. A change that breaks one has no cost.

| rule | why | checked by |
| --- | --- | --- |
| Every page comes back exactly | it is somebody's memory | every run, and 10 s of fuzzing |
| The decoder is safe with damaged data: no access outside of its buffers, always an end | a hard rule of the kernel | the guard program, 10 s of fuzzing with ASan and UBSan, long runs before a release |
| Plain C, no assembly, no SIMD, no floating point, no attributes or pragmas | the kernel cannot use them here, or only with a lot of extra code | the source is searched |
| The code does the same in every build: no `#if` but a header's guard, no names that start with `__` but a few, no plain `char` or `wchar_t`, no new name that is a macro in the kernel | the tests have to test what is measured | the source is searched, also for the names that `--linux` defines, all builds have the same flags, and `zram` in the VM has to store exactly the bytes that the tested codec writes |
| Nothing stays from one page to the next: no writable variables, and the work memory and the output hold garbage at the start of each call | zram compresses on all CPUs at the same time, other pages come between | the object files, also of the kernel, and `tools/swap-cost-guard.c` with garbage in the buffers and MSan |
| The decoder gets the compressed bytes and nothing else, and no result depends on an address | zram copies them somewhere else | the guard program: another process decompresses; it runs on your pages too |
| At most 8192 bytes of work memory to compress and 8192 to decompress, 2048 bytes of stack | every CPU holds the work memory all the time, and the kernel's stack is small | the header, and the guard program |
| At most 64 KiB of tables, 96 KiB with the code | they take cache from others | the object files |
| No calls but `memcpy()`, `memmove()`, `memset()`, `memcmp()` | the codec does not allocate or sleep | the object files |
| A damaged page is refused where the format can tell | zram has no checksum | the project's tests |
| Only the codec's files in `src/` count, and only those that `main` has, and the two files of `tools/gen-tables/`, which print the tables | a changed benchmark is no better codec | the benchmark comes from `main`. For a pull request we run `main`'s `swap-cost.py`, too |

The project's tests have to pass as well: `cmake -S . -B build -G Ninja && cmake --build build --target seqlz_test && build/seqlz_test`. Change a test only
when you change the format or the blocks on purpose, and say which and why. A better cost with a failing or a missing test counts as no result.
A few tests expect the blocks that today's matcher or today's tables write, e.g. the example of `format.md`. When you change those on purpose,
update what the test expects, not what it checks.

The rules come from trying to cheat: AI agents had to get a better number without a better codec, and they found 11 ways in three
rounds, and a code review one more. All are closed, but there will be others. A change that gets its number from the benchmark and not from
better compression counts as nothing, whether the tool sees it or not.

Do not work around a rule. If one is in the way of a good idea, say so. The format and its tables are frozen since 2nd
January 2027: a change has to write blocks that today's decoder reads. More code has to be worth it, so say how many lines it takes. Below 1% it usually is not.

A person reads the code before it is merged. Besides the cost, a pull request needs what
[CONTRIBUTING.md](../CONTRIBUTING.md) asks for.

## Ideas, and what was tried already

Read the catalog in [explored-designs.md](explored-designs.md#catalog) first. About 160 designs are in there
with their numbers, and most of the obvious ideas are among them: other hashes, other sampling steps, other thresholds. Expect that
the first ideas fail. Many were judged with another score, so a close "no" may be worth another look.

The catalog has one line per design, sorted by area. `grep -n '^\*\*' docs/explored-designs.md` lists the areas, `grep -n 'Untried:' docs/explored-designs.md`
what was left open. Names and numbers of older entries can be from before a change, their `Status:` line says so.

seqlz had three levels until 1st January 2027, and older entries name them: `seqlz-2` is the one that was kept
([one level](explored-designs/format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)). The tool cannot compare with a commit from before that, as the functions it calls were others.

The tables are trained for the sequences that the matcher finds. After a change of the matcher `tools/retrain-tables.py` makes new ones, in two minutes on 32 threads. On 31st December
that was worth another 0.5% to 1.6%. Try it last, and measure the change without new tables first: they need a large set of training pages, and those must not be the ones you measure with.
[format.md](format.md) is the format, [How seqlz works](https://martin.ankerl.com/seqlz/) explains the code.

## Where the formula comes from

We slowed seqlz down on purpose, or made its pages larger, and measured how much longer real work takes. We did that with
app switching on a phone (Xiaomi Mi 9T, Linux 4.14) and on a PC (Ryzen 9 7950X at 3.6 GHz, in a VM) with 24 browser tabs, a search
server and a kernel build, all short of memory. `lz4`, `lzo-rle`, `zstd` 3 and the three levels seqlz had then ran too.

Then we compared formulas: how many pairs of variants does each one put in the right order? `bytes² × (read + write)` gets 262 of 302 right,
and 39 of 46 of the real codecs. `bytes` alone gets 195, `read + write` alone 173. Others are about as good: `bytes × (read + write)` 249 and
42, a geometric mean with fitted weights 246 and 40, and with `lz4`'s times added to both our formula would get 272 and 40. We took
the one without any constant that somebody has to believe in. Its order also does not change when a machine is twice as slow in everything.

How many bytes per page is 1 µs worth? That is what decides about small changes:

| | a write, measured | a read, measured | by the formula |
| --- | ---: | ---: | ---: |
| tabs | 50 | 82 | 32 |
| search | 21 | 23 | 59 |
| kernel build | 60 | 42 | 28 |
| phone | 1.8 | 8 | 13 |

So the formula counts time too little for the browser and the kernel build, and too much for the search and the phone. No single one can
hit all of them, the workloads differ by more than 10 times.

All numbers and how they were measured: [explored-designs.md](explored-designs/score.md#what-a-microsecond-and-a-byte-cost-in-four-jobs-on-a-phone-and-a-pc-the-swap-cost-puts-262-of-302-pairs-in-the-right-order-kept).

## What it gets wrong

- On the phone `zstd` 3 made programs wait less than `lz4` and `lzo-rle` did. The formula has it behind both.
- Writes cost less on the phone than the formula says, the kernel does them mostly in the background.
- When memory is so short that the pages in use do not fit any more, everything gets slower at once. With 800 bytes more per page
  the search server took 4.6 times as long, the formula says 2.6.
- It is one phone and one PC, with pages of 4 KiB. 16 KiB pages are not in the command, the code has blocks of 4 KiB only.
- The kernel VM runs on x86-64. A change that is good there can be bad on the little cores of a phone, so we measure on the phone
  before a release.
