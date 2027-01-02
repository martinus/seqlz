# What was tried and dropped?

:::short
Most ideas. Many of them made the pages smaller, or something faster, but not by as much as they cost. Each link goes to the
measurement.
:::

## Smaller, but too slow {#slow}

- **A better search.** Waiting a byte for a better copy, several candidates per position, longer chains. The pages get smaller, and the time
  grows [by more than that is worth](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#level-3-toward-zstd-3-on-the-desktop-dumps-a-second-hash-table-hash-chains-more-repeat-offsets-rules-for-the-candidates-at-most-09-bytes-per-page-per-1000-instructions-not-kept).
- **Three distances to remember, as in `zstd`.** The second and the third were used by one copy in ten, and keeping them in order took
  [17% of the decoder's time](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#seqlz-third-decoder-round-one-repeat-offset-offset-class-in-the-token-and-why-cold-is-slow).
- **A table made for a single page.** Good for the few pages that fit none of the 8 tables. On average it saves 1.5% of the bytes, and writing takes [5%
  longer](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#the-single-level-none-of-level-3s-parts-makes-seqlz-2-better-by-the-swap-cost-06-to-21-over-eight-sets-of-4-kib-pages-not-kept).
- **Compressing old pages again**, with a lot more effort. It took more than 200 µs per page to save [about 80
  bytes](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/recompression.md#recompression-measured-not-pursued).

## Faster, but too large {#large}

- **Whole bytes instead of bits**, as in `lz4`. Reading gets faster, and [more than a third of the savings is lost](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#bytelz-seqlz-fasts-matcher-a-byte-oriented-format). But
  the memory was the point.
- **Compressors made for memory pages.** They look at 64-bit words and store which ones are zero or similar. They read faster than `lz4`, but need [more than half of a
  page](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/other-codecs.md#word-model-wkdm-style-64-bit-words), where `lz4` needs a third. What repeats in a page is all over the page, and not only between neighbours.

## Sounds good, does nothing {#nothing}

- **ANS instead of Huffman codes.** It can spend parts of a bit, so it is closer to the optimum. Here that's only [about
  0.3%](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#how-tight-the-bits-are-ans-would-give-03-at-most-the-offsets-have-2-16-literal-tables-01-to-2), and the decoder gets one more thing to wait for.
- **Skipping where nothing is found**, as `lz4` does. To calculate the step costs time at each position, and it made [the normal pages
  slower](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-matcher-without-its-step-writes-1-to-3-faster-kept), to be faster on pages that end up uncompressed anyway.
- **Calculating instead of an `if`, wherever it's possible.** It halved the wrong guesses, and the decoder got [a lot
  slower](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#second-round-branches-tails-and-table-sizes). More work is paid every time, a wrong guess only when it's wrong.
- **4 streams instead of 8.** A few bytes less per page, and [never faster](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#five-simplifications-measured-in-the-vm-and-on-the-phone-the-literal-streams-as-arrays-kept-four-not).

## It worked, and is still not in {#worked}

- **Assembly for the small cores of a phone.** The search took [9% fewer
  cycles](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-matchers-table-with-the-bytes-its-loop-in-assembly-on-arm64-9-fewer-compress-cycles-on-the-a55-not-kept). But it would be a second search to maintain, for one kind of CPU.
- **Two loops, one for big and one for small cores.** Each was the best for its core. But the kernel shouldn't have a list of CPUs in there that somebody has to
  [extend for each new one](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#the-kernel-copys-choices-measured-in-one-boot-and-on-the-phone--o3-kept-one-decode-loop-prefetch-no-__aligned64-no-load16).
- **Two tables for the tokens.** More than 1% better [on a PC, and nothing on a phone](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/tables.md#two-token-tables-each-token-names-the-table-of-the-next-the-swap-cost-12-to-17-lower-on-the-pcs-pages-about-the-same-on-the-mi-9t-16-kib-more-tables-not-kept), for 16 KiB more.
- **Levels.** For a while there were three: fast, normal and small. By the [swap cost](zram.html#cost) the one in the middle was the best, so it's the [only one
  left](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept). Now nobody has to choose.

## What I still don't know {#unknown}

- **Your pages.** The tables are made from the pages of one desktop and one phone. Others fit as well, but I haven't measured many.
- **Small cores.** On those of my phone, reading a page takes [36% longer than with `lz4`](https://github.com/martinus/seqlz/blob/main/docs/why.md#5-objections). In the tests with real apps the smaller pages were worth more, but that's
  one phone.
- **Pages of 16 KiB.** Android moves there. The format can do it, the code can't yet.

All measurements, also of what was kept, are in [the list of designs](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md).
