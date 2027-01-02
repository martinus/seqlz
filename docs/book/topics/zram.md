# What does zram need?

:::short
A compressor for zram gets one page at a time, and a program waits for every page that comes back. It needs memory on every CPU, and a byte that it
saves only counts sometimes. Most compressors are made for files, where all of this is different.
:::

## Swap without a disk {#swap}

When RAM runs short, Linux takes pages away that nobody used for a while. What a program has put there has to be kept
somewhere, and that used to be a disk. zram compresses the pages and keeps them in RAM. Most Android phones do this, and so do some Linux
distributions, e.g. Fedora.

Pages shrink to a quarter or a third, so three or four fit where one was before. And getting one back takes a few microseconds.

Nobody knows which page is needed next, so each one has to be compressed on its own. This is the hard part: compression means to find what
repeats, and in 4096 bytes there is not much to repeat.

## Writing can wait, reading can't {#wait}

Most pages are written in the background. But when a page is read, a program has touched it and stands still until it is
there.

And the page was swapped out *because* nobody used it. So nothing of it is in the CPU's caches any more, and often the tables of the
decoder aren't either. A benchmark that reads the same page again and again never sees this. It's one of the reasons why [the
decoder looks like it does](fast-reads.html).

## Some bytes are free {#slots}

zram doesn't store 1043 bytes in 1043 bytes. Its allocator has slots of fixed sizes, and the rest of a slot is lost:

@figure slots

So a few bytes more often cost nothing. And at the right there is a cliff: a page that is larger than 3624 bytes is stored as it is,
and all the work was for nothing.

## Every CPU pays {#cpu}

A compressor needs memory to work in, and every CPU has its own, all the time, even if nothing is swapped. `zstd` needs
188 KiB for that, `lz4` 20 KiB. seqlz has 8 KiB to compress and 8 KiB to decompress, and uses the first ones twice: for the table of the
[search](how-a-page-shrinks.html), and then for the [streams of the new bytes](new-bytes.html#streams).

## Why a slower one can be faster {#faster}

zram takes its room from the same RAM as the programs. When pages are stored smaller, more of them don't have to be swapped at
all:

@anim room A model, not a measurement: two machines with the same RAM do the same work. The sizes and times of a page are [measured ones of 2nd January 2027](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/score.md#the-final-numbers-of-the-single-level-2nd-january-2027-seqlz-stores-30-less-than-lz4-in-8-more-time-in-the-vm-08-more-than-zstd-3-in-half-its-time). Press play to watch it from the start.

This is only true while memory is short. If everything has enough room, then nothing is swapped, and the compressor doesn't matter.

## One number that decides {#cost}

One compressor is smaller, another one is faster. Which one is better? To answer this, I use one number, the **swap cost**. Lower is better:

<p class="formula">cost = bytes² × (read + write)</p>

Bytes count twice, because a larger page hurts twice: it takes more room, and then more pages have to be swapped. So 1% fewer bytes are worth 2% of
the time.
| 2nd January 2027 | bytes per page | write | read | swap cost |
| --- | ---: | ---: | ---: | ---: |
| `lz4` | 1495 | 6.33 µs | 3.20 µs | 100 |
| `lzo-rle` | 1428 | 6.12 µs | 3.63 µs | 93 |
| `seqlz` | 1046 | 6.55 µs | 3.79 µs | 53 |
| `zstd` 3 | 1038 | 14.50 µs | 6.27 µs | 105 |

These are means over four sets of pages from a phone and a desktop, in a [virtual machine on a Ryzen 9
7950X](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/score.md#the-final-numbers-of-the-single-level-2nd-january-2027-seqlz-stores-30-less-than-lz4-in-8-more-time-in-the-vm-08-more-than-zstd-3-in-half-its-time),
with `lz4` set to 100. It is one number for everybody, and it may be [wrong for your machine](https://github.com/martinus/seqlz/blob/main/docs/swap-cost.md).

:::code
- [`linux/seqlz.h`](code/linux-seqlz.html), the two functions that zram calls
- [`seqlz_compress()`](code/seqlz_compress.html), one page in, one compressed page out
- [`zram_seqlz.c`](https://github.com/martinus/seqlz/blob/main/src/zram_seqlz.c), how the benchmarks call it, which is the same as in zram
:::
