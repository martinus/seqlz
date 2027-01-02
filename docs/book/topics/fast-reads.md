# Why is reading fast?

:::short
Reading a page is little work: in the page of the [start page](index.html) it's {{page.copies}} short copies. What takes the time is waiting. A CPU waits for
memory, for a branch that it guessed wrong, and for a result that isn't ready yet. Each part of
the decoder is there to avoid one of the three.
:::

## Waiting for memory {#memory}

Between two reads, the program has used its own data, and the decoder's tables are often not in
the cache any more. Each part of a table that has to come from RAM costs about 100 ns. One after the other, that
would be most of the time for a whole page.

So the decoder asks for them early, before it needs the first. Then they are on their
way at the same time:

@anim misses A model: 8 table lookups, each one missing the cache. Choose one of the three, and press play.

This is worth it. On a phone, while switching between apps, reading a page takes
[5% to 7% longer without it](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#the-decoders-prefetches-in-turns-inside-the-app-test-on-the-mi-9t-the-one-of-its-tables-saves-5-to-7-of-a-swap-in-one-of-its-code-costs-5-not-kept).

## Waiting after a wrong guess {#branches}

When the code has an `if`, the CPU guesses how it will go and runs ahead. If the guess was wrong, the work
is thrown away, and about 10 to 20 cycles are gone. That's as long as a whole copy takes. With
data that is different each time, half of the guesses may be wrong.

The best `if` is the one that isn't there:

- **Copy too much.** To copy exactly 3 bytes, you need to ask how many there are. So it always copies 16.
  The 13 that were too many get overwritten by the next copy.
- **Ask once for two.** Is there enough room for the largest two copies possible? Then neither of them
  has to ask again. Only long copies and the last few of a page have to be [more careful](code/seqlz_decompress.html#b566).
- **Turn the question into a number.** A copy can use the same distance as the one before. Instead of
  an `if`, both distances are computed, and the CPU [picks one](code/seqlz_decompress.html#b494).

## Waiting for a result {#chains}

The next token starts where the last one ends. So you have to know how long the last one was, and that's in the
table. It's a chain, and a CPU can't run ahead on a chain.

- **One lookup per copy.** Token, lengths and the kind of distance are one symbol. With one
  symbol for each, the chain would be three times as long.
- **Look up the next token first.** It takes a few cycles until the table answers. The decoder [asks
  before it copies](code/seqlz_decompress.html#b534), and the copies fill the time.
- **8 chains instead of one.** The new bytes have codes as well, and they would be a very long chain.
  So they are dealt out to 8 streams, and the CPU works on all 8 at the same time.

@figure chains

## What's left {#left}

Compared with `lz4`, seqlz still has to undo the short codes, and `lz4` has none. In a virtual
machine on a PC a read takes [18% longer](zram.html#cost), on the small cores of a phone about a third. These cores can't run ahead at all, so every wait that is left counts fully.

:::code
- [`decode_block()`](code/seqlz_decompress.html#b397), the loop
- [The fast path](code/seqlz_decompress.html#b506), without the questions
- [`seqlz_prefetch_lines()`](code/seqlz_decompress.html#b436), asks for the tables
- [Watch it run](code/seqlz_decompress.html#run), one statement at a time
:::
