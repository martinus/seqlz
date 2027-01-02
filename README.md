<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/logo/logo-dark.svg">
    <img src="docs/logo/logo-light.svg" alt="seqlz" height="80">
  </picture>
</h1>

[![CI](https://github.com/martinus/seqlz/actions/workflows/ci.yml/badge.svg)](https://github.com/martinus/seqlz/actions/workflows/ci.yml)

**Nearly as small as `zstd`, nearly as fast as `lz4`.** seqlz is a compression codec for Linux zram.

When the RAM gets full, zram compresses the memory that was not used for a while, and keeps it in RAM. Nearly every Android
phone does this, and many Linux desktops, e.g. Fedora. `lz4` is fast but saves less RAM, `zstd` saves more but takes
twice the time. With seqlz you don't have to choose.

## As small as zstd, in half the time

On a phone seqlz even needs the least RAM of the four, and `zstd` takes 2.4 times as long. On a PC `zstd` is 1% smaller and takes
twice as long ([the runs](docs/explored-designs/score.md#the-final-numbers-of-the-single-level-2nd-january-2027-seqlz-stores-30-less-than-lz4-in-8-more-time-in-the-vm-08-more-than-zstd-3-in-half-its-time)):

<img src="docs/plots/memory-time.svg" alt="RAM in % of the page against time per page, lower left is better, in three panels. Phone, big core: lzo-rle 32.0% and 14.5 µs, lz4 33.3% and 14.8, seqlz 22.6% and 17.0, zstd 3 23.2% and 40.6. Phone, little core, the same RAM: lzo-rle 42.0 µs, lz4 43.8, seqlz 55.9, zstd 3 131.7. PC: lzo-rle 34.9% and 8.8 µs, lz4 36.5% and 8.7, seqlz 25.5% and 9.3, zstd 3 25.3% and 19.1.">

## Programs run faster when RAM is short

Three jobs in a VM with too little RAM. seqlz was faster than the others in every run:

<img src="docs/plots/jobs-pc.svg" alt="Three bar charts per codec for jobs in a Linux VM on a Ryzen 9 7950X, shorter is better, with a dot per run. A browser with 24 tabs and 1 GiB of RAM: lzo-rle 42.7 s, lz4 44.1, seqlz 33.7, zstd 3 46.8. A search server with 896 MiB: lzo-rle 29.7 s, lz4 32.3, seqlz 23.5, zstd 3 28.4. A kernel build with 1280 MiB: lzo-rle 196.5 s, lz4 203.9, seqlz 178.4, zstd 3 209.2.">

On the phone apps open faster, too. In December, with little free RAM, an app opened in 644 ms on average, with `lz4` it took
855 ms. `zstd` was as fast as seqlz in this test, because the phone swapped too little for the codec's time to matter
([24 apps, 7 runs](docs/explored-designs/phones.md#the-app-test-with-the-same-disksize-for-every-codec-seqlz-3-launches-apps-26-faster-than-lz4-with-34-less-memory-as-fast-as-zstd-157-for-10-less-cpu-time-in-the-kernel)).

[Why a new codec](docs/why.md) has all numbers, the alternatives, and where seqlz is worse.

## How it works

Like `lz4` and `zstd`, seqlz stores new bytes as they are, and replaces bytes that were there before by a copy. A page is
too small to carry its own code tables, so they are fixed and part of the format, trained on real pages of a
phone and a desktop. [How seqlz works](https://martin.ankerl.com/seqlz/) explains it in 10 minutes, with animations.

## Where it stands

The codec and the kernel port are done. The zram maintainers [asked
for](https://lore.kernel.org/linux-mm/atl35k5lvs34BIej@google.com/) a library in `lib/`, and the next step is to send it
([the plan](docs/plan.md#9-where-the-project-stands-and-the-next-actions)).

The decoder never reads or writes outside its buffers, whatever the input is. It is fuzzed, and compared with two decoders
that were written from [the format's description](docs/format.md) alone.

> [!WARNING]
> The format is frozen since 2nd January 2027, but the review of the kernel series can still change it. So don't store
> pages with it that have to decode in a later version.

## Try it

This adds seqlz to a Linux tree, for kernels with 4 KiB pages. Then enable `CONFIG_ZRAM_BACKEND_SEQLZ`, and pick the codec before zram gets its size:

```sh
python3 tools/kernel-port/port.py <linux tree>
echo seqlz > /sys/block/zram0/comp_algorithm
```

To build only the codec and its tests you need CMake 3.25, Ninja, and a C and C++20 compiler:

```sh
cmake -S . -B build -G Ninja -DSEQLZ_WERROR=ON
cmake --build build
./build/seqlz_test
```

[`tools/your-dump.sh`](docs/why.md#8-on-a-dump-of-your-own) takes a dump of your own zram and prints memory and time for
each codec.

## Documentation

| document | read it if you want to |
| --- | --- |
| [How seqlz works](https://martin.ankerl.com/seqlz/) | understand it |
| [Why a new codec](docs/why.md) | review the case for it and against it |
| [The seqlz format](docs/format.md) | write a decoder |
| [Measuring](docs/measuring.md) | repeat the measurements |
| [Explored designs](docs/explored-designs.md) | know what was tried |
| [CONTRIBUTING.md](CONTRIBUTING.md) | change something |

[`docs/README.md`](docs/README.md) has the rest, and [CONTRIBUTING.md](CONTRIBUTING.md#what-is-where) says what is in which directory.

## License

seqlz is dual licensed under **`MIT OR GPL-2.0-only`**, at your option: [LICENSE-MIT](LICENSE-MIT),
[LICENSE-GPL-2.0](LICENSE-GPL-2.0). The GPL-2.0-only option is there so the codec can go into the
Linux kernel, the MIT option so that userspace and non-GPL projects can use it too. zstd does the
same.

The `seqlz-bench-*` binaries are an exception: they link GPL-2.0-only kernel code, so they are
GPL-2.0 works. They are for measuring and not for distribution.
