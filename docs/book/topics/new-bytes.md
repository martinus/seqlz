# What happens to the bytes that are new?

:::short
Once the copies are only a few bits each, most of what is left in a compressed page are its new bytes. They get short codes as well, from one of 8
fixed tables. And where they are only a bit different from an earlier byte, just the difference is stored.
:::

## 8 tables to choose from {#tables}

In text an `e` is frequent, in machine code it's something else, and in a table of numbers it is 0. One table for all of them
would be a bad compromise. So there are 8, and the page says in 3 bits which one it uses.

Nobody decided what each table is for. Pages whose new bytes look alike were put into one group, and each group got its table. Why 8 of them?

@figure tables

With 16 there is a bit more to gain. But then it's less likely that the table of a page is [still in the
cache](fast-reads.html#memory), and reading gets slower.

To find the best table the compressor has to try all 8. This is cheaper than it sounds: for each byte the 8 code lengths are in one 64-bit number, so [one addition tries all
8 tables](code/seqlz_compress_literals.html#b215). And it looks only at every {{literals.sample}}th byte. That is enough to see which table is the best.

## Nearly the same is not new {#deltas}

Here is an array of pointers. They are 16 bytes apart. The upper 7 bytes are always the same and are copied, and the
lowest one is different each time:

@figure deltas

20, 30, 40, 50, 60: no table has short codes for that. But take the exclusive or of each byte with the one 8 bytes before, and there are only a few
different values left, and half of them are `10`. This is called a **delta**. Counters, sizes, addresses: memory is full of values that differ only a little from
the one before.

How far back is the other byte? If the last copy came from a multiple of 8 back, it's that distance, else it is 8. The decoder knows that too, so nothing has to be
stored for it, only one bit per page that says if it has deltas.

A real difference would be a bit better than the exclusive or, because 15 and 16 are close, but have 5 different bits. But the
exclusive or does 8 bytes in one instruction. Together with its codes this made the [swap cost](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept) 7% lower for the
pages of a phone, and no better for those of a desktop.

## Dealt like cards {#streams}

Each code starts where the last one ends, and that is [slow to read](fast-reads.html#chains). So the new bytes are dealt out to 8 streams, like cards to 8 players. The
decoder reads all 8 at the same time:

@anim streams The new bytes of the page of the start page. At the top all of them, below the 8 streams they are dealt to. Press play to watch them being read.

## Often it's not worth it {#raw}

About half of the pages keep their new bytes as they are. Codes only pay when they save 1/16 of the bytes
and {{literals.saves}} more, because reading them takes time, even if there are only a few. Coding them in every page made the pages
less than 1% smaller, and reading them [took more than 10% longer](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#every-block-with-coded-literals-no-raw-ones-03-to-07-fewer-bytes-6-to-8-more-cycles-on-the-mi-9t-not-kept) on a phone.

:::code
- [`pick_table()`](code/seqlz_compress_literals.html#b215), tries all 8 tables
- [`lit_streams()`](code/seqlz_compress_literals.html#b60), writes the streams
- [`seqlz_decode_literals()`](code/seqlz_decompress_literals.html#b133), reads them
- [`undelta8()`](code/seqlz_decompress.html#b208), undoes the deltas
:::
