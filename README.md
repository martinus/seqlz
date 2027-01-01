<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/logo/logo-dark.svg">
    <img src="docs/logo/logo-light.svg" alt="seqlz" height="80">
  </picture>
</h1>

[![CI](https://github.com/martinus/seqlz/actions/workflows/ci.yml/badge.svg)](https://github.com/martinus/seqlz/actions/workflows/ci.yml)

**Nearly as small as `zstd`, nearly as fast as `lz4`.** seqlz is a compression codec for Linux zram. It is for the moment
when your programs need more RAM than you have. Less is better here, and the percentages are how much more it is than with `seqlz-2`:

| with too little RAM | `seqlz-2` | `lz4` | `zstd` 3 |
| --- | ---: | ---: | ---: |
| PC: a browser with 24 tabs | **34.4 s** | +31% | +36% |
| PC: a search server | **23.6 s** | +39% | +21% |
| PC: a kernel build | **180.0 s** | +16% | +18% |
| Phone: opening an app | **644 ms** | +33% | the same |
| RAM for 1 GiB of swapped-out memory | **270 MiB** | +38% | -4% |

`lz4` is behind in all of them, and `zstd` is behind on the PC. seqlz's default level is at the front on both, so you don't have to
choose any more. With enough RAM it makes no difference which codec you use.

## Why you want this

You probably use zram already. Nearly every Android phone has it, and so do many Linux desktops,
e.g. Fedora. When the RAM gets full, zram takes the memory that was not used for a while, compresses
it, and keeps it in RAM instead of writing it to a slow disk.

How well that works depends on the compressor:

- `lz4` and `lzo-rle` are fast, but the compressed memory stays large. So less RAM is left for your programs, and
  more has to be swapped.
- `zstd` makes it small, but takes twice the time or more. The CPU works for the swap instead of for
  you.
- seqlz makes it nearly as small as `zstd`, and a page takes only 3% more time than with `lz4` on a PC. For every GiB of swapped-out
  memory you get 100 MiB more for your programs than with `lz4`, without new hardware.

### On a PC: heavy work finishes earlier

I tried three jobs in a VM with too little RAM: a browser with 24 tabs, a small search server, and a kernel build. `seqlz-2` was
faster than `lz4`, `lzo-rle` and `zstd` in all three, in every round
([the runs](docs/explored-designs/score.md#the-numbers-again-on-1st-january-2027-seqlz-2-stores-28-less-than-lz4-in-3-more-time-in-the-vm-seqlz-1-is-smaller-and-faster-than-lz4)).

<img src="docs/plots/jobs-pc.svg" alt="Three bar charts per codec for jobs in a Linux VM on a Ryzen 9 7950X, shorter is better, with a dot per run. A browser with 24 tabs and 1 GiB of RAM: lzo-rle 43.3 s, lz4 45.0, seqlz-2 34.4, seqlz-3 35.7, zstd 3 46.8. A search server with 896 MiB: lzo-rle 30.1 s, lz4 32.9, seqlz-2 23.6, seqlz-3 24.1, zstd 3 28.7. A kernel build with 1280 MiB: lzo-rle 199.4 s, lz4 208.8, seqlz-2 180.0, seqlz-3 181.4, zstd 3 212.9.">

With even less RAM it is the difference between finishing and not finishing. With 1 GiB the kernel build runs out of memory
with `lz4`, in 3 of 3 runs. With `seqlz-2` it finishes in 264 s, with `zstd` in 332 s
([December](docs/explored-designs/score.md#a-kernel-build-short-of-memory-13-faster-with-seqlz-2-than-with-lz4-at-1280-mib-15-faster-than-with-zstd-3-and-at-1-gib-lz4-does-not-finish)).
With a bit more RAM the lead over `lz4` gets smaller, 4% to 5% for the browser and the search server
([December, too](docs/explored-designs/score.md#a-search-server-and-a-browser-short-of-memory-seqlz-2-16-to-27-faster-than-lz4-lzo-rle-and-zstd-3-at-the-tight-size-4-to-26-at-the-moderate-one)).

### On a phone: apps open faster

I launched 24 apps in turn on a Xiaomi Mi 9T, with little free RAM. With `seqlz-3` an app opens in 636 ms on
average, with `lz4` it takes 855 ms. The compressed memory also takes a third less RAM
([app test](docs/explored-designs/phones.md#the-app-test-with-the-same-disksize-for-every-codec-seqlz-3-launches-apps-26-faster-than-lz4-with-34-less-memory-as-fast-as-zstd-157-for-10-less-cpu-time-in-the-kernel)).

<img src="docs/plots/apps-phone.svg" alt="Two bar charts per codec for a Xiaomi Mi 9T, 24 apps launched in turn, shorter is better, with a dot per run. Mean time of all launches: lz4 855 ms, seqlz-1 637, seqlz-2 644, seqlz-3 636, zstd 3 642. RAM that the compressed memory takes: lz4 768 MiB, seqlz-1 579, seqlz-2 559, seqlz-3 513, zstd 3 516.">

`zstd` opens the apps as fast here, but the kernel needs 11% more CPU time with it. On a slower phone that matters: with
the two big cores switched off, `seqlz-3` opens an app in 807 ms and `zstd` in 866 ms, and `seqlz-3` was faster in 6 of 6
repetitions ([slower phone](docs/explored-designs/phones.md#the-mi-9t-without-its-big-cores-seqlz-3-launches-apps-7-faster-than-zstd-157-and-waits-26-less-for-memory)).

seqlz is not in Linux yet, I'm preparing it for upstream. You can already [try it](#try-it).

## Which level

There is one format and one decoder, and the compressor has three levels:

- **`seqlz-1`** is for slow CPUs, e.g. with only little cores. On the PC it takes 3% less time per page than `lz4` and
  20% less memory. On the Mi 9T's cores it takes 3% and 9% more time.
- **`seqlz-2`** is the default, and right for most. It takes 3% more time per page than `lz4` for 28% less memory,
  and it was faster than `lz4`, `lzo-rle` and `zstd` in the three jobs on the PC.
- **`seqlz-3`** is the smallest. It is for you if you use `zstd` today: about the same size, in 55% of the time. In the
  browser and the search server it is 2% to 4% slower than `seqlz-2`.

## All numbers

| | memory per page | time per page | app launch, phone | browser | search server | kernel build | work memory per CPU |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 36.5% | 9.54 µs | 855 ms | 45.0 s | 32.9 s | 208.8 s | 20 KiB |
| `lzo‑rle` | 34.9% | 9.66 µs | - | 43.3 s | 30.1 s | 199.4 s | 16 KiB |
| `seqlz‑1` | 29.1% | 9.29 µs | 637 ms | - | - | 181.2 s | 8 KiB |
| `seqlz‑2` | 26.4% | 9.87 µs | 644 ms | 34.4 s | 23.6 s | 180.0 s | 16 KiB |
| `seqlz‑3` | 24.9% | 11.08 µs | 636 ms | 35.7 s | 24.1 s | 181.4 s | 16 KiB |
| `zstd` 3 | 25.3% | 20.23 µs | 642 ms | 46.8 s | 28.7 s | 212.9 s | 188 KiB |

The first two columns are zram as swap in a Linux VM on a Ryzen 9 7950X at 4.5 GHz, the mean over
four zram dumps of a phone and a desktop. The time is one swap-out plus 0.73 swap-ins, the mix of a
phone in daily use ([the
run](docs/explored-designs/score.md#the-numbers-again-on-1st-january-2027-seqlz-2-stores-28-less-than-lz4-in-3-more-time-in-the-vm-seqlz-1-is-smaller-and-faster-than-lz4)).
The app launch is the mean of 7 runs on the Mi 9T, with 2.25 GiB of its RAM locked and the same swap size for every codec. The jobs are
the mean of 6 runs, of the kernel build 4, on the same Ryzen at 3.6 GHz: the browser with 1 GiB and the search server with 896 MiB on 4 CPUs,
the kernel build with 1280 MiB on 16. `zstd` is version 1.5.7 in all of them, the one in Linux today. A dash is not measured. All of it is
from 1st January 2027, but the app launches are from 29th December 2026, before seqlz got faster twice.

<img src="docs/plots/levels-vm.svg" alt="Memory per page against the time per page written for lz4, lzo-rle, zstd 3 and seqlz levels 1 to 3. seqlz-1 is smaller and faster than lz4 and lzo-rle; seqlz-2 takes 3% more time than lz4; seqlz-3 stores less than zstd 3, in 55% of its time. A dashed line joins the three levels of seqlz, the codecs with the lowest score for some exchange rate of bytes against time.">

More of them, on the Mi 9T's own kernel and on a Pixel 9a, are in [Why a new codec](docs/why.md),
with the alternatives and the objections.

### What it is worse at

- **You only notice it when memory is tight.** All tests above are set up like that. On the Mi 9T with all its cores, apps open as
  fast with today's `zstd` as with seqlz, because compressing is [only 10% of its CPU
  time](docs/explored-designs/phones.md#where-the-cpu-time-goes-in-the-app-test-with-zstd-157-the-codec-is-10-of-it-finding-the-pages-to-swap-out-12). The battery lasts as long, too: `zstd` takes 2.0 to 2.5 times the energy per page, but for the
  whole phone I measured 2%, which is [within the noise](docs/explored-designs/phones.md#energy-per-page-on-the-mi-9t-zstd-157-takes-20-to-25-times-that-of-seqlz-3-the-whole-phone-in-the-app-test-2-more-within-the-noise). It is also one phone and one PC.
- **It is slower than `lz4`, most on small cores.** Per page `seqlz-2` takes 3% more time in the VM,
  11% more on the Mi 9T's big core and 19% more on its little core. A cold swap-in, which is what an
  app waits for, takes 3.81 µs with `seqlz-2` and 3.35 µs with `lz4` in the VM. On the little core
  it is 30.41 against 24.72 µs.
- **`zstd` 3 can be a bit smaller on desktop pages.** On one of the two desktop dumps it takes
  2.4% less memory than `seqlz-3`, on the other 1.1% more, on phone pages it takes more, too. In the search server, which is mostly
  source code, it takes 4% less.
- **There is no support for 16 KiB pages yet.** The zram backend needs a kernel with 4 KiB pages. A
  16 KiB page as four blocks of 4 KiB would take [roughly 7% to 12% more
  memory](docs/explored-designs/16k-pages.md#the-emulators-16-kib-pages-are-four-swap-slots-of-4-kib-on-real-neighbours-four-blocks-cost-11-to-12-not-7-to-9-measured)
  than as one block of 16 KiB. I had to put these pages together from 4 KiB pages, a device with 16 KiB
  pages was not measured.
- **The tables are trained on my own machines**, one phone and one desktop. On [five kinds of pages
  they never
  saw](docs/explored-designs/tables.md#the-tables-on-five-new-page-populations-tables-of-their-own-12-smaller-at-level-2-07-at-level-3-kept-as-they-are)
  tables of their own would gain 1.2% on average at level 2, and 0.7% at level 3.

## How it works

Like `lz4` and `zstd`, seqlz cuts a page into sequences: some literals, bytes stored as they are,
then a match, a copy of earlier bytes of the page. The differences are in how a sequence is written
down ([compression from zero](https://martin.ankerl.com/seqlz/#ch-compression)):

- **One token per sequence.** The literal count, the match length and the offset's class are one
  symbol with a Huffman code from a fixed table, so a frequent sequence takes a few bits and the
  decoder needs one table lookup per sequence ([the
  token](https://martin.ankerl.com/seqlz/#ch-format--token)).
- **Offset classes.** The repeat offset costs no bits, and two classes store offsets that are
  multiples of 8, which pointers and fields of 8 bytes make common ([offset
  classes](https://martin.ankerl.com/seqlz/#ch-format--offsets)).
- **Fixed tables.** All codes are trained once and are part of the format: a page carries no table
  at levels 1 and 2, and the decoder builds nothing from it ([where the code lengths come
  from](https://martin.ankerl.com/seqlz/#ch-codes--lengths)).
- **The page.** A small header, all literals in one block, then the sequences as one bitstream. The
  encoder writes it in one pass, the literals from the front of zram's buffer and the bits from its
  back ([the encoder](https://martin.ankerl.com/seqlz/#ch-encoder)).

What the levels do:

- **`seqlz-1`**: a greedy matcher, the literals as they are.
- **`seqlz-2`**: the same, and the literals coded with the best of 8 fixed literal tables for the
  page, in 8 streams that the decoder decodes side by side ([coding the
  literals](https://martin.ankerl.com/seqlz/#ch-literals-enc)).
- **`seqlz-3`**: the same matcher, a page gets a literal table of its own where that saves 32 bytes,
  and the literals are stored as deltas to the byte 4 or 8 before, or to the byte at the last
  match's offset, where that codes them in fewer bits ([the
  deltas](https://martin.ankerl.com/seqlz/#ch-header--deltas)).

Why each choice, with what it was measured at: the book's chapter [Why seqlz is shaped this
way](https://martin.ankerl.com/seqlz/#ch-decisions).

## Where it stands

The codec and the kernel port are done and measured. The zram maintainers [asked
for](https://lore.kernel.org/linux-mm/atl35k5lvs34BIej@google.com/) a library in `lib/`, as the
other compression libraries are, and that is what [`tools/kernel-port/`](tools/kernel-port) writes
into a Linux tree: `lib/seqlz/` with its KUnit tests, and a zram backend. The next step is to send
the series to Andrew Morton. After that come 16 KiB pages. The details are in [the plan,
§9](docs/plan.md#9-where-the-project-stands-and-the-next-actions).

The decoder never reads or writes outside its buffers, whatever the input is. It is fuzzed with
ASan, UBSan and MSan, and compared with two decoders that were written from [the format's
description](docs/format.md) alone.

> [!WARNING]
> The format can still change. Don't store pages with it that have to decode in a later version.

## Try it

**The codec and its tests.** You need CMake 3.25, Ninja, and a C and C++20 compiler. CMake fetches
doctest.

```sh
cmake -S . -B build -G Ninja -DSEQLZ_WERROR=ON
cmake --build build
./build/seqlz_test
```

**In a kernel.** This adds seqlz to a Linux tree. Then enable `CONFIG_ZRAM_BACKEND_SEQLZ`, and pick
the codec before zram gets its size:

```sh
python3 tools/kernel-port/port.py <linux tree>
echo seqlz > /sys/block/zram0/comp_algorithm
echo "algo=seqlz level=3" > /sys/block/zram0/algorithm_params    # level 2 without this
```

**The jobs from above.** They need QEMU with KVM, and no page dump. 6 rounds of the kernel build with 6 codecs take
about 2 hours. The browser and the search server are in [Measuring](docs/measuring.md), they take about 20 minutes each:

```sh
MEM=1280M tools/zram-build/run.sh <linux tree> out
```

**On your own pages.** [`tools/your-dump.sh`](docs/why.md#8-on-a-dump-of-your-own) takes a dump of
your zram and prints memory and time for each codec. How to measure everything else is in
[Measuring](docs/measuring.md), and how to change something in [CONTRIBUTING.md](CONTRIBUTING.md).

## What is where

| directory | what it holds |
| --- | --- |
| [`src/`](src) | the codec, freestanding C: encoder, decoder, matcher, and the trained tables |
| [`bench/`](bench) | the benchmark harness: per-page timing, zsmalloc's cost model, table training, zram's codecs built in userspace |
| [`test/`](test) | the doctest unit tests, `seqlz_test` |
| [`fuzz/`](fuzz) | libFuzzer and AFL++ targets: the decoder, the roundtrip, the decoder against the reference decoder |
| [`tools/`](tools) | page collectors, reference decoders, the kernel VM, the phone tests, plots, see [`tools/README.md`](tools/README.md) |
| [`docs/`](docs) | how seqlz works, the format, the plan, how to measure, and every design measured, see [`docs/README.md`](docs/README.md) |
| [`cmake/`](cmake) | builds zram's `lz4`, `lzo` and `zstd` from a kernel tree with the kernel's flags |

## Documentation

| document | read it if you want to |
| --- | --- |
| [Why a new codec](docs/why.md) | review the case for seqlz and against it in one page, with the alternatives, the open weaknesses, and how to check it on pages of your own |
| [seqlz, line by line](https://martin.ankerl.com/seqlz/) | read every line of `src/` explained, with the decoder and the matcher step by step on real pages; the book's sources are in [`docs/book/`](docs/book) |
| [The seqlz format](docs/format.md) | write a decoder, or check one |
| [Reading the code](docs/reading.md) | read and review `src/`, in an order and with what to check |
| [Measuring](docs/measuring.md) | benchmark, in a kernel VM, in userspace or on a phone, and collect pages |
| [The plan](docs/plan.md) | know the goal, how designs are scored, what zram needs, and where the project stands |
| [Explored designs](docs/explored-designs.md) | know what was tried, with the numbers, before you try it again |

## License

seqlz is dual licensed under **`MIT OR GPL-2.0-only`**, at your option: [LICENSE-MIT](LICENSE-MIT),
[LICENSE-GPL-2.0](LICENSE-GPL-2.0). The GPL-2.0-only option is there so the codec can go into the
Linux kernel, the MIT option so that userspace and non-GPL projects can use it too. zstd does the
same.

The `seqlz-bench-*` binaries are an exception: they link GPL-2.0-only kernel code, so they are
GPL-2.0 works. They are for measuring and not for distribution.
