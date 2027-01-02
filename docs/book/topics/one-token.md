# How does a copy fit into two bytes?

:::short
A copy is three numbers. seqlz makes one symbol out of them, and symbols that are frequent in real memory get short codes.
The page of the [start page](index.html) has {{page.copies}} copies, and they take {{page.copies_len}} bytes together, not even 10 bits each.
:::

## Bits make the difference {#bits}

`lz4` is fast, but its pages are a lot larger than those of `zstd`. Where does that come from? `zstd`
searches better, and it writes what it found in fewer bits. So I took the same copies and wrote them down in
different ways:

@figure ways

Most of it is the writing, and not the searching. That's the whole idea of seqlz: search as cheaply as
`lz4`, and write it down in bits.

## Three numbers, one token {#token}

Before each copy come some new bytes. So there are three numbers: how many new bytes, how long the copy is, and how far
back it starts. The first two and the *kind* of distance become one number, the **token**:

@figure token

This one says: 2 new bytes, then a copy of 7 bytes, and the distance is a small multiple of 8. As a plain number it would
take 12 bits. Its code has {{token.2098}}, and those of the frequent ones are a lot shorter.

Why one number, and not three codes? Because they have to do with each other. One new byte and then 7 that are
copied, that is an array of pointers where only the lowest byte differs. Then the distance is most likely
the same as last time. This combination is the most frequent one of all, and its code has {{token.pointers}} bits. It's also [faster to
read](fast-reads.html#chains): one lookup instead of three.

## Rare tokens have no code {#escape}

There are {{tokens.all}} different tokens, and only the {{tokens.coded}} most frequent ones have a code. The others
share one, the **escape**, and behind it the token follows as a plain number.

With a code for every token the table would be at least twice as large, and a table that large [doesn't stay in the
cache](fast-reads.html#memory).

## The distance {#distance}

In a page of 4096 bytes a distance needs 12 bits. But most of them are not random, and the token already says what
kind it is:

| kind | bits after the token |
| --- | ---: |
| the same as last time | {{offset.0}} |
| exactly 2, in arrays of 16-bit values | {{offset.1}} |
| a multiple of 8, up to 248 | {{offset.4}} |
| a multiple of 8, up to 2040 | {{offset.5}} |
| any other up to 255 | {{offset.2}} |
| any other | {{offset.3}} |

These kinds come from counting, and from a program that tried thousands of other ways to cut them. The last change made the pages [less than 1%
smaller](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#offset-2-in-1-bit-multiples-of-8-below-2048-in-8-03-to-08-smaller-at-the-same-speed-kept), so there is not much left to find.

Long lengths, e.g. of a run of zeros, don't fit into the token. Then the size of the number follows as a code, and
then its bits.

## The tables are in the code {#tables}

To read a code you need the table it was made with. `zstd` makes a table for its data and stores it along. For
a file that's right. But a page shrinks to about 1 KiB, and there even the description of a table is a lot.

So the tables of seqlz are made once, from the pages of a real phone and a real desktop, and are compiled in. Does that fit every machine? On
five other kinds of pages, tables of their own [would save about
1%](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/tables.md#the-tables-on-five-new-page-populations-tables-of-their-own-12-smaller-at-level-2-07-at-level-3-kept-as-they-are).
I can't say more than that, on your machine I haven't measured it.

:::code
- [`seqlz_token()`](code/seqlz_internal.html#b25) and [`seqlz_off_class()`](code/seqlz_internal.html#b57), how the token is made
- [`encode_seq()`](code/seqlz_encoder.html#b130), writes it
- [The entry of the decoder's table](code/seqlz_tables.html#b48), all a lookup gives
- [The tables](code/seqlz_codes.html), from code lengths to lookup tables
- [The format](https://github.com/martinus/seqlz/blob/main/docs/format.md), if you want to write a decoder yourself
:::
