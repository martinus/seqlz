<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/logo/logo-dark.svg">
    <img src="docs/logo/logo-light.svg" alt="seqlz" height="80">
  </picture>
</h1>

[![CI](https://github.com/martinus/seqlz/actions/workflows/ci.yml/badge.svg)](https://github.com/martinus/seqlz/actions/workflows/ci.yml)

**More room in the RAM you already have.** seqlz is a compression codec for Linux zram. Swapped-out
memory takes 28% less RAM than with `lz4`, for 9% more time per page.

## Why you want this

You probably use zram already. Nearly every Android phone has it, and so do many Linux desktops,
e.g. Fedora. When the RAM gets full, zram takes the memory that was not used for a while, compresses
it, and keeps it in RAM instead of writing it to a slow disk.

How well that works depends on the compressor, and so far you had to choose:

- `lz4` and `lzo-rle` are fast, but the compressed memory stays large. The phone runs out of RAM
  earlier and closes your apps.
- `zstd` makes it small, but takes twice the time or more. The CPU works for the swap instead of for
  you.

seqlz gives you most of both. For every GiB of swapped-out memory `lz4` needs 374 MiB of RAM, and
`seqlz-2` needs 270 MiB. That is 100 MiB more for your apps, without new hardware.

### On a phone: your apps stay open

I launched 25 apps in turn on a Xiaomi Mi 9T, with little free RAM. With `lz4` 44 of 48 launches had to
start the app from scratch, because Android had closed it. With `seqlz-3` it was 6. That
also makes the average launch faster: 0.7 s with `seqlz-3` and 1.3 s with `lz4`
([app test](docs/explored-designs/phones.md#the-app-test-with-20-runs-per-codec-60-cold-launches-of-48-with-seqlz-3-114-with-zstd-3-161-with-seqlz-2-439-with-lz4)).
These are means of 20 runs per codec, and the phone was busy with them for 41 hours. I also gave `lz4` more and more RAM
until it launched the apps as fast as `seqlz-3`. That took about 1 GiB
([RAM test](docs/explored-designs/phones.md#how-much-more-ram-lz4-needs-to-open-apps-as-fast-as-seqlz-3-on-the-mi-9t-about-1-gib-95-920-to-1085-mib)).

How far `zstd` is behind depends on the kernel. Up to Linux 6.11 it gets 768 KiB of tables for each page of 4 KiB,
and the average launch takes 0.9 s. Since 6.12 the tables are 32 KiB. With those it is 0.67 s, and 0.60 s with `seqlz-3` in the same
8 runs. `seqlz-3` was faster in all 8, but it does not keep more apps open than this `zstd`, and `seqlz-2` is slower than both, 0.78 s
([`zstd` test](docs/explored-designs/phones.md#zstd-3-on-the-mi-9t-with-the-tables-zram-gives-it-since-linux-612-670-ms-per-launch-in-the-app-test-seqlz-3-598-seqlz-2-783-with-the-older-ones-a-write-takes-24-times-as-long)).

<img src="docs/plots/apps-phone.svg" alt="Two bar charts per codec for a Xiaomi Mi 9T, 25 apps launched in turn, shorter is better, with a dot per run. Cold launches of 48: lzo 42.5, lz4 43.9, seqlz-1 22.2, seqlz-2 16.1, seqlz-3 6.0, zstd 3 of Linux up to 6.11 11.4. Mean time of all launches: lzo 1272 ms, lz4 1297, seqlz-1 921, seqlz-2 804, seqlz-3 682, zstd 3 894.">

### On a PC: heavy work finishes earlier

A kernel build in a VM with 1280 MiB of RAM takes 178 s with `seqlz-2`, 203 s with `lz4` and 208 s with `zstd`.
With 1 GiB it runs out of memory with `lz4`, in 3 of 3 runs, and with seqlz it finishes. With 2 GiB there is
enough RAM, and it takes the same time with every codec, within 2%
([kernel build](docs/explored-designs/score.md#a-kernel-build-short-of-memory-13-faster-with-seqlz-2-than-with-lz4-at-1280-mib-15-faster-than-with-zstd-3-and-at-1-gib-lz4-does-not-finish)).

<img src="docs/plots/kernel-build.svg" alt="Two bar charts per codec for a kernel build in a Linux VM on a Ryzen 9 7950X, shorter is better, with a dot per run. With 1280 MiB of RAM: lzo-rle 195.8 s, lz4 203.3, seqlz-1 179.4, seqlz-2 177.5, seqlz-3 179.5, zstd 3 207.8. With 1 GiB: lzo-rle 362.2 s, lz4 out of memory in 3 of 3 runs, seqlz-1 267.9, seqlz-2 263.7, seqlz-3 267.9, zstd 3 331.7.">

Both tests are set up so that memory is really tight, so they show the best case for a smaller codec.
It is also one phone, with one set of apps.

seqlz is not in Linux yet, I'm preparing it for upstream. You can already [try it](#try-it).

## Which level

There is one format and one decoder, and the compressor has three levels:

- **`seqlz-2`** is the default, and right for most. It takes 9% more time per page than `lz4`.
- **`seqlz-3`** is for when memory is really tight, as in the app test above: it had 6 cold launches
  there, and `seqlz-2` 16. It launched the apps faster than today's `zstd`, and `seqlz-2` did not. It is
  also for you if you use `zstd` today: about the same size, in 57% of the time.
- **`seqlz-1`** is for slow CPUs, e.g. with only little cores. It takes 3% more time than `lz4` for
  20% less memory.

## All numbers

| | memory per page | time per page | cold app launches | kernel build | work memory per CPU |
| --- | ---: | ---: | ---: | ---: | ---: |
| `lz4` | 36.5% | 9.46 µs | 43.9 of 48 | 203.3 s | 20 KiB |
| `lzo-rle` | 34.9% | 9.58 µs | 42.5 (`lzo`) | 195.8 s | 16 KiB |
| `seqlz-1` | 29.1% | 9.75 µs | 22.2 | 179.4 s | 8 KiB |
| `seqlz-2` | 26.4% | 10.30 µs | 16.1 | 177.5 s | 16 KiB |
| `seqlz-3` | 25.0% | 11.50 µs | 6.0 | 179.5 s | 16 KiB |
| `zstd` 3 | 25.3% | 20.09 µs | 11.4 (Linux up to 6.11) | 207.8 s | 188 KiB |

The first two columns are zram as swap in a Linux VM on a Ryzen 9 7950X at 4.5 GHz, the mean over
four zram dumps of a phone and a desktop. The time is one swap-out plus 0.73 swap-ins, the mix of a
phone in daily use ([the
run](docs/explored-designs/score.md#the-numbers-again-on-22nd-december-in-the-vm-and-on-the-pixel-9a-seqlz-3-13-below-zstd-3-in-57-of-its-time)).
The app launches are the mean of 20 runs on the Mi 9T, with 1.5 GiB of its RAM locked. The kernel
build is with 1280 MiB, on 16 CPUs of the same Ryzen at 3.6 GHz. In the app launches `zstd` has the large
tables of the phone's old kernel. With the small ones it had 7.0 cold launches, the mean of 8 runs, and `seqlz-3` had
4.8 in the same series. All of it is from 22nd to 27th December 2026.

<img src="docs/plots/levels-vm.svg" alt="Memory per page against the time per page written for lz4, lzo-rle, zstd 3 and seqlz levels 1 to 3. seqlz-1 to seqlz-3 lie between lz4 and zstd 3 in time; seqlz-3 stores less than zstd 3, in less time. A dashed line joins lz4 and the three levels, the codecs with the lowest score for some exchange rate of bytes against time.">

More of them, on the Mi 9T's own kernel and on a Pixel 9a, are in [Why a new codec](docs/why.md),
with the alternatives and the objections.

### What it is worse at

- **It is slower than `lz4`, most on small cores.** Per page `seqlz-2` takes 9% more time in the VM,
  14% more on the Mi 9T's big core and 25% more on its little core. A cold swap-in, which is what an
  app waits for, takes 3.89 µs with `seqlz-2` and 3.36 µs with `lz4` in the VM. On the little core
  it is 33.90 against 25.02 µs.
- **`zstd` 3 is a bit smaller on desktop pages.** On the two desktop dumps alone it takes 0.3% and
  2.3% less memory than `seqlz-3`, on phone pages it takes more.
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

**The kernel build from above.** It needs QEMU with KVM, and no page dump. 6 rounds of 6 codecs take
about 2 hours:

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
