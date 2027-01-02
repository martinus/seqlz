# The seqlz format

<!-- not in the kernel's copy -->
seqlz compresses one block, for zram a memory page, into one compressed block. This file describes the bytes, so that a
decoder can be written from it alone, and it says which compressed blocks are valid. It describes the
format for blocks of 4 and of 16 KiB.
Sentences marked *Why:* explain a choice and are not part of the format; the measurements behind them are in
[explored-designs.md](explored-designs.md). How seqlz works, for a reader new to compression, is
in the book [seqlz, line by line](https://martin.ankerl.com/seqlz/), the result and the numbers in
[why.md](why.md).

`tools/seqlz-ref/seqlz_ref.py` and `tools/seqlz-ref/seqlz_ref.c` are decoders written from this
file, slow on purpose, and checked against `seqlz_decompress()`, see
[How this file was checked](#how-this-file-was-checked).

The text between the comments "not in the kernel's copy" and "end" is left out of the kernel's copy of
this file, which `tools/kernel-port/port.py` writes as reStructuredText; the comments "in the kernel's
copy" have text only for that copy.
<!-- end -->
<!-- in the kernel's copy:
seqlz compresses one block, for zram a memory page, into one compressed block. This document describes the
bytes, so that a decoder can be written from it alone, and it says which compressed blocks are valid.
-->

<!-- not in the kernel's copy -->
## Status

> [!IMPORTANT]
> This is the format of 2nd January 2027 for pages of 4 and of 16 KiB, and nobody uses it yet. Until seqlz has users
> it may still change, the tables included, and such a change updates this file: its rules, the hashes
> of the tables and the examples. Once seqlz is in a kernel, zram's pages still live only as long as the
> kernel that wrote them, so a change needs no new name in zram, see
> [No version in the block](#no-version-in-the-block).

`src/` does blocks of 4 KiB only, with any page size, and the zram backend is for 4 KiB pages only. Blocks of
16 KiB are read by the two reference decoders, and a prototype of the codec wrote and read them ([explored-designs.md](explored-designs/16k-pages.md#one-format-and-one-set-of-tables-for-blocks-of-4-and-16-kib-nothing-lost-at-4-kib-16-kib-6-to-10-smaller-than-four-blocks-kept)).
<!-- end -->

## The idea

Like lz4 and zstd, seqlz describes a block as a list of **sequences**. Each sequence says: copy the next
`ll` **literals** (bytes stored in the compressed block as they are) to the output, then copy a **match**
of `ml` bytes that starts `off` bytes back in the output, its **offset**. The last sequence has literals
only, the ones left, and no bits: they fill the rest of the block, and that is how a decoder knows it is
the last. The numbers `ll`, `ml` and `off` are stored with **prefix codes** (Huffman
codes) from fixed tables that are part of the format and not in the compressed block. *Why:* a block
is too small to carry tables of its own.

## Notation

- Sizes are in bytes unless they say bits. A literal is one byte.
- Numbers of several bytes are little endian: the first byte is the low one.
- `|x|` is the length of `x`: the bytes of a byte string, the bytes written so far for `out`.
- `a << b` is `a * 2^b`, `a >> b` is `a` divided by `2^b`, rounded down, `a & b` is the bitwise and,
  `a div b` and `a mod b` are the quotient and remainder, `c ? a : b` is `a` if `c` holds, else `b`.
- A **bit string** like `110` is written in the order its bits are read, the first one leftmost. A
  number like 6 is a number. `read(3)` of the bits 1, 1, 0 is the number 6; the same bits as a code are
  the bit string `110`.
<!-- not in the kernel's copy -->
- A *Why:*, also with a few more words as in *Why 17:*, runs to the end of its paragraph: what follows it
  there is not part of the format either.
<!-- end -->

## Block size

seqlz is defined for blocks of 4 KiB and of 16 KiB, whatever the page size is. Both have the same layout and
the same tables. The block size is not stored in the compressed block: who decompresses it has to know it, as
zram does, whose blocks all have the page size. `seqlz_compress()` and `seqlz_decompress()` do blocks of 4 KiB so
far. Two numbers in this document depend on it:

| name | 4 KiB | 16 KiB | what it is |
| --- | --- | --- | --- |
| `P` | 12 | 14 | log2 of the block size |
| `BLOCK` | 4096 | 16384 | bytes of the uncompressed block |

*Why one set of tables:* tables trained on blocks of 16 KiB made those only 0.6% to 1.6% smaller.

The compressed block is a byte string of length `len`. Its length is not stored in it either: zram
stores it and gives it to the decoder.

## Layout of a compressed block

There are two layouts: one with the literals stored as they are (**raw literals**), one with them coded
(**coded literals**). Bytes 0 and 1 are a 2-byte number `h`. Its highest bit, `h & 0x8000` (bit 7 of
byte 1), says which layout it is. The other 15 bits, `n = h & 0x7fff`, are the number of literals; 15
bits could count up to 32767, but a block has at most `BLOCK` literals, and `n > BLOCK` is invalid in both
layouts. So 16 KiB is the largest block size that this header can hold.

**Raw literals**, `h & 0x8000` is 0:

| offset | size | content |
| --- | --- | --- |
| 0 | 2 | `h`, which is `n` |
| 2 | `n` | the literals, in block order |
| `2 + n` | the rest, up to `len` | `B`, the bitstream of the sequences |

**Coded literals**, `h & 0x8000` is not 0:

| offset | size | content |
| --- | --- | --- |
| 0 | 2 | `h`, which is `0x8000 + n` |
| 2 | 1 | `t`: which fixed literal table, `t & 7`, and whether the literals are deltas, `e = t >> 3`, see [Literals as deltas](#literals-as-deltas) |
| 3 | `w` | `s[0]` to `s[7]`, the size of each literal stream, `w` bits each |
| `3 + w` | `s[0] + ... + s[7]` | the 8 literal streams, one after the other |
| `3 + w + s[0] + ... + s[7]` | the rest, up to `len` | `B`, the bitstream of the sequences |

Literal table `k` has the 256 code lengths at bytes `256 * k` to `256 * k + 255` of `LIT`, see
[The tables](#the-tables). `t` above 15 is invalid.

`w` is not in the block, it follows from `n`. A stream has at most every 8th literal, rounded up, of at
most 10 bits each, and `w` is the number of bits of the largest size that gives:

```text
m = ((n + 7) div 8 * 10 + 7) div 8
w = the smallest number with 2^w > m
```

E.g. 1000 literals are at most 125 per stream, `m = 157` bytes, `w = 8`. A block of 4096 literals has
`m = 640`, `w = 10`, one of 16384 literals `m = 2560`, `w = 12`. *Why:* the `w` that fits the sizes a block really has would be 0.6 bits less on average,
so 0.6 bytes per block with coded literals, but it would need a field of its own and a rule for it.

The `w` bytes from byte 3 on are one number `S` of `8 * w` bits, little endian, and
`s[j] = (S >> (j * w)) & ((1 << w) - 1)`: 8 sizes of `w` bits fill exactly `w` bytes, so `w` counts
both, the bits of one size and the bytes of all 8.

The coded literals are split into 8 **streams**: literal 0 goes to stream 0, literal 1 to stream 1, ...,
literal 8 to stream 0 again. Stream `j` starts at byte `start[j] = 3 + w + s[0] + ... + s[j-1]`,
so `start[0] = 3 + w`. *Why:* in one stream each literal's code can only be found once the one before is
decoded, a chain of table lookups; 8 streams are 8 chains, which a CPU works on side by side.

A block is invalid if

- `len < 2`, or `n > BLOCK`;
- with raw literals `2 + n > len`;
- with coded literals `len < 17`, also if everything else is right, `t > 15`, or
  `3 + w + s[0] + ... + s[7] > len`. *Why 17:* a decoder can
  then load each size with a 4-byte load and no other check; with `w = 12` the last load ends at byte 17. The
  compressor never writes one that short.

## Prefix codes

A **prefix code** gives each symbol a bit string, its **code**, and no code is the start of another
one. That way a decoder can read bit by bit and knows when a code is complete. Frequent symbols get
short codes, rare ones long codes. E.g. with the three symbols A, B, C and the codes `0`, `10`, `11`,
the bits `0 11 10` are A C B.

A table here holds only the **length** of each symbol's code, 0 for a symbol without a code. The codes
themselves follow from the lengths, as in deflate (RFC 1951, section 3.2.2): shorter codes first, and
among codes of the same length the symbols in the order of their number. As a rule:

1. `count[l]` is the number of symbols with a code of length `l`; `count[0]` is taken as 0.
2. `first[1] = 0`, and for `l >= 2`: `first[l] = (first[l-1] + count[l-1]) * 2`.
3. The symbols with a code of length `l`, in the order of their number, get the numbers `first[l]`,
   `first[l] + 1`, ...
4. A symbol's code is its number written in binary with exactly `l` digits, leading zeros included;
   the most significant digit is the code's first bit.

E.g. the lengths A 1, B 2, C 2 give A the number 0, B 2 and C 3, and so the codes `0`, `10`, `11` from
above.

Every table is **complete**: its codes use up all bit strings, `2^-l` summed over all codes is exactly 1.
Then every long enough string of bits starts with exactly one code, and a decoder never meets bits that
are no code.

## The tables

The tables are part of the format: they are fixed, and a block cannot say that it uses others. A new
set of tables would be a new format, see [No version in the block](#no-version-in-the-block). Each table
is a list of code lengths, one byte per symbol, symbol 0 first:

<!-- in the kernel's copy:
| table | symbols | longest code | in `lib/seqlz/seqlz_lengths.h` |
| --- | --- | --- | --- |
| tokens and escape, `TOK` | 3073 | 11 bits | `seqlz_default_lengths.token` |
| length values, `VAL` | 26 | 8 bits | `seqlz_default_lengths.value` |
| literal tables 0 to 7 | 256 each | 10 bits | `seqlz_default_lengths.lit[0]` to `[7]` |
-->
<!-- not in the kernel's copy -->
| table | symbols | longest code | in `src/seqlz_lengths.h` |
| --- | --- | --- | --- |
| tokens and escape, `TOK` | 3073 | 11 bits | `seqlz_default_lengths.token` |
| length values, `VAL` | 26 | 8 bits | `seqlz_default_lengths.value` |
| literal tables 0 to 7 | 256 each | 10 bits | `seqlz_default_lengths.lit[0]` to `[7]` |
<!-- end -->

`VAL` codes the lengths `ll` and `ml` of a sequence when they are too large for a token.
*Why one table for both:* with one each, blocks were 0.03% smaller, and a decoder has 512 bytes more of
tables to read from memory.

### Where the tables come from

<!-- in the kernel's copy:
Every table is built from counts that are in the kernel, `lib/seqlz/seqlz_counts.txt`, by
`scripts/gen-seqlz-lengths.py`, which writes the code lengths, `lib/seqlz/seqlz_lengths.h`; the
codes and decode tables are built from them when the kernel is built. The counts say how often each
token and length value symbol occurred on the training pages, and for each literal table how often each
byte occurred as a literal on the pages that table codes best. The pages are 1 091 983 memory pages of a
desktop and a phone. They are not published, because memory pages hold keys and passwords. The counts
can't give those back: they are sums over all pages, each literal table's over 11 727 pages or more, and
they don't say which symbol came after which or on which page.
-->
<!-- not in the kernel's copy -->
Every table is built from counts that are in this repository,
[`bench/seqlz_counts.txt`](../bench/seqlz_counts.txt). They have how often each token and length
value symbol occurred on the training pages, and for each literal table how often each byte occurred as
a literal on the pages that table codes best. `tools/kernel-port/gen-seqlz-lengths.py` turns the counts
into the tables in `src/`, and `tools/seqlz-ref/check.sh` checks in CI that they are its output, byte for
byte. `bench/seqlz_train.cpp` does the same in C++ for the training, and the test `seqlz_train` checks
that it gives the same tables. The kernel gets the generator as
`scripts/gen-seqlz-lengths.py` and the counts.

The tables are counted on 1 091 983 pages: three sessions of a Xiaomi Mi 9T under memory pressure, the
resident pages of a desktop and 200 000 pages of its zram dump of 28th September 2026. Those pages are
not published, because memory dumps hold keys and passwords. The counts can't give those back: they are
sums over all pages, each literal table's over 11 727 pages or more, and they don't say which symbol came
after which or on which page. `seqlz-train --corpus <pages> --counts <file>` counts other pages the same
way.
<!-- end -->

The SHA-256 of each table's lengths, as bytes in symbol order (the literal tables one after the other),
so that a decoder can check that it has the right ones:

| table | SHA-256 |
| --- | --- |
| `TOK` | `d879efa4c845b03d8a5b9227da5539541f5eba2ebae852fef81ef628c0fe3289` |
| `VAL` | `d9cffc5037f79dadf6f411ea2a2967fe258dc8c647d32644b7f1e77e9b9dd5f2` |
| `LIT` | `fa6318c9ea76008ee8f3dbd8282c36a579f09bfc94be55567a464bbe01097c29` |

<!-- not in the kernel's copy -->
`tools/seqlz-ref/seqlz_ref.py` checks them. How the tables were trained is in
[explored-designs.md](explored-designs/tables.md#the-tables-trained-again-4-less-on-one-desktop-dump-the-phone-the-same).
<!-- end -->
<!-- in the kernel's copy:
The KUnit tests of seqlz check them.
-->

## The bitstream of the sequences

`B` is all bytes from its start up to `len`, and `|B|` is their number. It is read one bit at a time,
starting with bit 7, the most significant bit, of its first byte: bit `i` of `B` is bit `7 - (i mod 8)`
of byte `i div 8`, as in the literal streams. A decoder reads three kinds of things from it:

- `read(n)`: the next `n` bits as a number, the first bit read is the most significant one. `read(0)`
  is 0.
- `symbol(table)`: the next bits, one by one, until they are a code of the table; the first bit read
  is the code's first bit. The result is the symbol of that code.
- `value()`: a length value, see below.

The literal streams are read the same way, each from its own bits: `symbol()` there takes the next bits of
that stream, not of `B`. *Why:* the most
significant bit first: a decoder looks up the next code by the top bits of its register, and in a
table indexed by them each code's entries are one range, so a block needs fewer of the table's cache
lines; read the other way round, the entries of a code are spread over the whole table.

A valid block ends where its bits end: after the last bit it needs, fewer than 8 bits of `B` are left,
all in its last byte, and they are 0; if it needs no bits, `B` is empty. A block that needs a bit past the end of `B` is invalid. A decoder
may read zeros past the end instead of checking at every read, and check at the end that it did not
need them; `seqlz_decompress()` does that, and the result is the same as checking at every read.
*Why:* zram stores no checksum, so this is what tells a damaged block from a valid one, at one compare
per block, and the compressor writes nothing else.

### Length values

A length value is a number from 0 up to 16383. Small values are a symbol of their own, larger
ones a symbol for a range of values plus bits that say which one in the range:

```text
s = symbol(VAL)
if s < 16:  value = s
else:       b = s - 12;  value = 2^b + read(b)
```

The symbols 16 to 25 stand for the ranges `[2^b, 2^(b+1))` with `b = s - 12`, i.e. 16 to 31, 32 to
63, and so on up to 8192 to 16383, and `read(b)` says how far into the range the value is. E.g. 100 is in `[64, 128)`, so
`b = 6`, the symbol is 18, and `read(6)` gives `100 - 64 = 36`. The largest value a
block needs is `ll - 15` of `BLOCK - 4` literals before a block's only match, `BLOCK - 19`. So the symbols 24 and 25,
for 4096 and more, only occur in blocks of 16 KiB. In a block of 4 KiB they are no error of their own, but the
length they give is longer than the block, which makes it invalid, see [Decoding](#decoding).

### Tokens

Each sequence but the last starts with a **token**, one symbol of `TOK` that holds three numbers at
once, so that the most frequent combinations take few bits:

```text
ll  = token & 15         the literal length, 0 to 15; 15: 15 or more
mlf = (token >> 4) & 31  the match length minus 4, 0 to 31; 31: 31 or more
c   = token >> 9         the class of the offset, 0 to 5
```

That is 16 * 32 * 6 = 3072 tokens. A match is at least 4 bytes, so the token stores `ml - 4`, the
**match length field** `mlf`. *Why:* one code for the three numbers lets frequent combinations share a
short code, and matches of 3 bytes at the last offset would make a block about 1.5% smaller for 8%
more sequences, which writing and reading both pay for.

Symbol 3072 of `TOK` is the **escape**: it is followed by the token's number in 12 bits. Any token can
be sent escaped, also one that has a code of its own; it means the same. *Why:* there are only 2048
codes of 11 bits, fewer than the 3072 tokens, and most tokens are rare, so only the frequent ones have
a code.

Reading a token:

```text
token = symbol(TOK)
if token == 3072:
    token = read(12)
    if token >= 3072: the block is invalid
```

After the token come the offset bits of its class, then a length value if the token's `ll` is 15, then
one if its `mlf` is 31, see [Decoding](#decoding).

### Offsets

The offset's class says how it is stored: each class reads its **offset bits** and turns them into
the offset. *Why:* small offsets are frequent, and so are multiples of 8, at which 8-byte values like
pointers repeat, so they get classes with fewer bits. Offset 2, at which 16-bit values repeat, is
with 8 the most frequent offset other than the last one, and gets a class of its own.

| class | offset bits | offset | offsets it can send |
| --- | --- | --- | --- |
| 0 | none | the last offset again | the offset of the sequence before, 1 for the first |
| 1 | 1 | `read(1) * 2` | 2 |
| 2 | 8 | `read(8)` | 1 to 255 |
| 3 | `P` | `read(P)` | 1 to `BLOCK - 1` |
| 4 | 5 | `read(5) * 8` | 8 to 248, multiples of 8 |
| 5 | 8 | `read(8) * 8` | 8 to 2040, multiples of 8 |

Class 1 stores the offset divided by 2, classes 4 and 5 divided by 8. The last offset starts as 1
for each block. An offset can be sent in any class that holds it, also one with more bits than it needs.
An offset of 0, which classes 1 to 5 give for offset bits of 0, or one larger than `|out|` after this
sequence's literals are copied, makes the block invalid, see [Decoding](#decoding).

## Decoding

`lits` are the `n` literals from the layout (with coded literals: decoded as in
[Coded literals](#coded-literals)), `used` is the number of them already copied, `out` is the block
being written, `last` is 1. `copy(k)` appends the next `k` literals, `lits[used]` to
`lits[used + k - 1]`, to `out`, one after the other, with raw literals and with `e = 0` as they are,
with `e = 1` as [Literals as deltas](#literals-as-deltas) says, and adds `k` to `used`.

```text
loop:
    if n - used == BLOCK - |out|:                the last sequence
        copy(n - used)
        stop
    token: ll, mlf, c
    x = read(offset bits of class c)
    off = (c == 0) ? last : x as the offset of class c
    if ll == 15: ll = 15 + value()
    if ll > n - used or ll > BLOCK - |out|: invalid
    copy(ll)
    ml = mlf + 4
    if mlf == 31: ml = 35 + value()
    last = off
    if off == 0 or off > |out| or ml > BLOCK - |out|: invalid
    ml times: append the byte off places before the end of out

at the stop: no bit needed past the end of B, fewer than 8 bits of B left, all 0, else invalid
```

The match is copied one byte at a time, each byte after the one before is written, so it can repeat
bytes it writes itself: with `off = 1` and `ml = 10` it repeats the last byte 10 times. A block copy
like `memcpy` gives other bytes when `off < ml`.

There is no count of the sequences, and the last sequence has no token. Every match is at least 4
bytes, so once the literals left are as many as the bytes the block still needs, no match can follow:
the literals left are the last sequence. A block whose last match reaches the end of the block ends with
no literals left, a block of literals only has `n = BLOCK` and no bits in `B`. Every sequence before
the last writes at least 4 bytes, so a decoder stops after at most `BLOCK / 4 + 1` sequences, also on
blocks that are not valid. *Why:* a decoder knows `n` and `BLOCK`, so a token for the last sequence
would only say what the decoder knows already, in about 1.2 bytes per block.

Two things follow from the rules: a valid block has `n >= 1`, because the first match needs a byte
before it, and the first match's offset is at most that sequence's `ll`.

## Coded literals

Each literal stream is read most significant bit first: bit `i` of stream `j` is bit `7 - (i mod 8)` of
the compressed block's byte `start[j] + i div 8`. Stream `j` holds literal `j`, `j + 8`, `j + 16`, ... below `n`,
each as one symbol of the literal table that byte 2 names, one after the other; a code's first bit is
the first one read.

The block is invalid if a stream `j`

- has literals whose codes take `bits` bits, and not `8 * s[j] - 8 < bits <= 8 * s[j]`: the codes end
  in the stream's last byte;
- has literals, and a bit after the last code in the stream's last byte is not 0;
- has no literals, which are streams `n` to 7 when `n < 8`, and `s[j]` is not 0.

A decoder may read past the end of a stream, the next stream's bytes or zeros, if it checks these
rules; the result is the same.

## Literals as deltas

With `e = 1` each literal was stored as its delta to an earlier byte of the block, the exclusive or of the
two, before it was coded, and `copy()` undoes that. For the literals of one sequence, `q = |out|` is where
`copy()` starts to write, and `last` the offset of the sequence before, 1 for the first. The distance `x`
is the same for all of them: `x = last` if `last` is a multiple of 8, else `x = 8`. The literal that
`copy()` writes to `out[p]` is

- the stored byte as it is, if `q < 8` and `p < q + 16`;
- else the stored byte, exclusive or `out[p - x]`.

In [Decoding](#decoding) `copy(ll)` comes before `last = off`, so a sequence's literals use the offset
of the sequence before, as class 0 does, and the last sequence's literals the offset of the last
match, 1 in a block without one. In a valid block `last` is never 0 and never more than `q`, or it is the
1 of the start, so the byte `x` before `p` is always there.

`out[p - x]` is any byte already written, of a match or a literal, of this sequence or an earlier one,
as it is in the block, i.e. a literal with its delta already undone. The last sequence is no
different. *Why:* memory pages are full of 8-byte fields, whose bytes are often those of the
field before or differ from them in a few bits, as counters, sizes and addresses of objects in a row do,
and a literal after a match often differs only a little from the byte the match would have copied. As
deltas, such literals are many zeros and few other values, which the literal tables code in fewer bits.
With `x` at least 8, the bytes that 8 deltas are to are all written before them, so a decoder can undo 8
at a time. It can also undo 16 for every sequence, however many literals that has. For a sequence that
starts before byte 8 some of them would need a byte before the block, so its first 16 are stored as they
are.

## Example

The 9 bytes `02 00 61 62 33 f2 fe fb 60` are a 4 KiB block of `ab` 2048 times:

- `02 00`: `h = 2`, raw literals, `n = 2`; then the literals `61 62`, `a` and `b`.
- `B` is `33 f2 fe fb 60`, 40 bits, read most significant bit first:

| bits | read as | means |
| --- | --- | --- |
| `0011` | `symbol(TOK)` = 3072 | the escape: the token has no code of its own |
| `001111110010` | `read(12)` = 1010 | `ll = 2`, `mlf = 31`, class 1 |
| `1` | `read(1)` = 1 | `off = 1 * 2 = 2` |
| | | `a b` appended |
| `1111110` | `symbol(VAL)` = 23, `b = 11` | |
| `11111011011` | `read(11)` = 2011 | `ml = 35 + 2^11 + 2011 = 4094`, `ab` repeated |
| | | 0 literals left for 0 bytes of the block: the last sequence, the end |
| `00000` | | the rest of the last byte |

A 16 KiB block of `ab` 8192 times is `02 00 61 62 33 f2 ff ff 6c`. It differs from the match's length on:
`11111111` is `symbol(VAL)` = 25, `b = 13`, then `1111111011011` is `read(13)` = 8155, so
`ml = 35 + 2^13 + 8155 = 16382`, and 2 bits are left, `00`.

<!-- not in the kernel's copy -->
## What the compressor writes

Not part of the format: any block that decodes is fine, and one block can be written in many ways, as
with lz4 or zstd. For reference, `seqlz_compress()` writes:

- the matches of a greedy matcher (`seqlz_match.h`);
- each offset with class 0 when it is the last one, else the class with the fewest offset bits that
  holds it;
- the escape only for a token without a code;
- coded literals only where they take more than `n / 16 + 35` bytes less than raw ones, by an
  estimate from every 7th literal, with the literal table that codes those in the fewest bits. So a block
  has to save enough to be worth decoding its literals. The estimate can be wrong, the few blocks where
  it is stay as they are;
- deltas where the best table codes them in more than 12 bytes less than the literals as they are, by the
  same estimate;
- a block with more than 3824 literals without its matches: all its bytes as one run of literals.

The compressor needs a buffer of two blocks, which every compressed block fits, and never fails. zram
stores a page that does not compress well enough as it is, so that page never reaches the decoder.
<!-- end -->

## No version in the block

zram keeps its pages only while the kernel that wrote them runs: they are decompressed by the same
code, also the ones it wrote back to a backing device, and no page meets a newer decoder. So a change of
the format needs a new kernel, not a new algorithm name in zram, which would be visible to users in
`comp_algorithm` and in the Kconfig default. Two things would change that: another user of the codec
that keeps pages longer, or zram's pages kept across a kexec by live update (`kernel/liveupdate/`),
which zram does not do. The
values of byte 2 above 15 are invalid now with coded literals and free for a format that has to tell itself apart.

<!-- not in the kernel's copy -->
## How this file was checked

`tools/seqlz-ref/seqlz_ref.py` decodes bit by bit, from this file alone, and `tools/seqlz-ref/seqlz_ref.c`
is the same in C, fast enough to be fuzzed: `fuzz/seqlz_diff_fuzz.c` gives any input to both and to
`seqlz_decompress()`, and fails when they disagree, whether a block is valid or what it decodes to.
`fuzz/smoke.sh` runs it for a minute in CI, `fuzz/afl.sh` for longer.

`test/seqlz_ref_test.cpp` checks the examples above, the compressor's blocks, damaged
blocks, blocks whose literals are deltas, and blocks made by hand for the rules that damage
rarely reaches: a byte 2 above 15, a literal code outside its stream, a block of literals only, and bits
after the last sequence that are not 0, e.g. a token. `test/seqlz_rules_test.cpp` has a valid and an invalid block for each rule of the
clean-room list of rules.

The reference decoders changed with `src/` in the same commits, so [format-check.md](format-check.md)
checks this file again with programs written in a clean room, by agents that never saw `src/`. On 2nd
November 2026 two decoders, one from this file and one from the kernel's copy, and a writer that makes
every block this file allows, against `seqlz_decompress()` and `seqlz_ref.c`: 25 billion inputs on
x86-64, 32-bit x86 and s390x, no difference. On the way 26 places of this file changed, none of them the
format. [format-check-results.md](format-check-results.md) has the numbers. That was the format before
1st January 2027, when the rule for the deltas changed, and the format lost a block's own literal table,
the second table of length values and the field for `w`. On 2nd January the length values got two more
symbols, for blocks of 16 KiB, and a block with coded literals at least 17 bytes. The clean-room programs, for blocks of 4 KiB, were
changed by hand for both, from this file, and no new clean room has read it yet.
<!-- end -->
