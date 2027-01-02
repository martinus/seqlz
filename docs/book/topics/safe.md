# Why can't a damaged page do harm?

:::short
The decoder trusts nothing that it reads. Whatever the input is, it only touches its own buffers, and it always finishes. A
damaged page gives an error for one program, and nothing else happens.
:::

## Somebody will hand it garbage {#garbage}

zram stores no checksum. A bit can flip in RAM, another driver can write to the wrong place, and with writeback a
page can be on a disk for a while. So one day the decoder gets bytes that no compressor ever wrote.

In a normal program this would be a crash. In the kernel, a copy that goes a few bytes too far overwrites memory of somebody
else. So this is the one rule that is never traded for speed or size.

It's also what stopped the last attempt. zBeWalgo was proposed for zram in 2018 and never merged, and one of the objections was
that its decoder was [not safe](https://github.com/martinus/seqlz/blob/main/docs/plan.md#22-the-failure-zbewalgo-benjamin-warnke-2018-reached-v7-never-merged).

## What can be wrong {#wrong}

| a damaged page says | what happens |
| --- | --- |
| more new bytes than there are | checked, at the latest at the end |
| a copy from before the start of the page | checked for each copy, and a distance of 0 too |
| a copy beyond the end of the page | checked before the copy |
| a code that doesn't exist | can't happen: each combination of 11 bits [is a valid code](code/seqlz_codes.html#b12) |
| more bits than there are | it reads zeros, and the check at the end finds it |
| endless input | can't happen: each copy writes at least 4 bytes, so the page is full after 1024 |

## One question instead of five {#one}

Checks take time, and this loop runs more than a hundred times per page. So the decoder has two paths.

The fast one asks at the beginning: is there enough room for the largest two copies possible, in the page, in the new bytes and
in the bits?

@figure room

If yes, nothing in there can go too far, and only the distance has to be checked for each copy. Mostly the answer is yes.
For long copies, and close to the end of the page, the careful path checks every single thing [before it's done](code/seqlz_decompress.html#b566).

What happens when a damaged page has too few new bytes? The fast path doesn't notice. It copies bytes that don't belong
there, but still from its own buffer. The page is wrong then, and it is rejected at the end.

## It has to end exactly {#end}

The copies, the new bytes and the bits have to end at the same place: 4096 bytes written, no new byte left, and at most 7 bits
left over, all of them 0. A wrong bit in a code often moves
the end. So one check finds many of the damaged copies, but not all.

It is no checksum. If a new byte is wrong, then it's wrong in the page and wherever it is copied to, and nobody notices. That's the same with
`lz4` and the others.

## How do I know? {#know}

I don't trust my own reading of the code here, so other things have to confirm it:

- Fuzzers feed it with random and damaged input, in CI and for [billions of inputs](https://github.com/martinus/seqlz/blob/main/docs/format-check-results.md) in longer runs.
- Two other decoders were written only from the [description of the format](https://github.com/martinus/seqlz/blob/main/docs/format.md). For each input, all of them have to agree
  if it is valid, and on each byte.
- I [broke the decoder on purpose](https://github.com/martinus/seqlz/blob/main/docs/format-check-results.md#the-check-finds-a-difference-when-there-is-one), in 30 ways, to see if the tests notice. They found all that made a
  difference.

That is a lot of evidence, but it is not a proof.

:::code
- [The fast path](code/seqlz_decompress.html#b506) and [its one question](code/seqlz_decompress.html#b336)
- [The careful path](code/seqlz_decompress.html#b566)
- [The check at the end](code/seqlz_decompress.html#b383)
:::
