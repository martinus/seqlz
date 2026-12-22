# src/seqlz_format.h

The format as constants. Every file of the codec includes it. The two small functions that turn a
sequence's numbers into what the format stores are in
[`seqlz_internal.h`](seqlz_internal.h.html#b57). The long comment at the top is the whole format in brief;
[chapter 4](book:#ch-format) has it in words, and `docs/format.md` is the specification. The notes say
why each number has its value.

Level 1 keeps the literals as they are, and everything up to line 152 is level 1's. The constants of
coded literals at the end of the file come with [level 2](#b154) and [level 3](#b197).

A reading order:

1. [The comment at the top](#b9): sequences, the token, offset classes, length values, the block's
   layout.
2. [The table sizes](#b63) and [the token's fields](#b73): what the longest codes cost a cold read.
3. [The escape](#b85), for the tokens without a code.
4. [The nibble constants](#b138): the offset bits of each class.
@intro 2
Level 2 codes the literals with one of 8 fixed literal tables. This file has the numbers of that: the
longest literal code, the 8 tables and the 8 streams the literals are dealt out to
([tables and streams](#b154)), and [the header](#b170) of a block with coded literals, with its
byte 2.
@intro 3
Level 3 adds two things to level 2's header. [Deltas](#b197): each literal stored as its difference
to an earlier byte of the block, with a byte 3 that says which one. And [a table of the block's
own](#b223), code 8 of byte 2, whose code lengths the block carries after the stream sizes.

## The format in one comment

@@ 1-8
@anchor ch-header
Three includes: `linux/build_bug.h` for the `static_assert()`s, `linux/types.h` for `u8` and `u16`, and
the interface
[`linux/seqlz.h`](linux-seqlz.h.html) for `SEQLZ_LEVELS`, which includes nothing itself. No more,
because a program that runs on the build machine and writes the tables includes this file too, and
such a program may use only the few headers the kernel has for it
([at build time](book:#ch-codes--kernel)). The guard is named after the file's place in the kernel,
`lib/seqlz/`.
@more {#ch-header--summary} The kernel's copy: four headers
The kernel's copy has four headers written from `src/`, and `seqlz_lengths.h`, generated in the tree:
`include/linux/seqlz.h`, the interface zram calls, which
`port.py` writes from [`src/linux/seqlz.h`](linux-seqlz.h.html), and in `lib/seqlz/` this file, `seqlz_tables.h`
and `seqlz_internal.h`, with the guards they have in `src/`. `seqlz_encoder.h` and `seqlz_match.h` are
not among them: in the kernel they are part of `seqlz_compress.c`. The kernel's copy of this file
also drops `#include <linux/seqlz.h>`: `port.py` resolves the `#if SEQLZ_LEVELS` in the copy, and the
headers for programs on the build machine do not have that file.
@end

@@ 9-28
The decoder works a sequence at a time: copy `ll` literals, then `ml` bytes from `offset` bytes
back. `lz4` stores the same three numbers in whole bytes, a token byte with 4 bits for `ll` and 4
for `ml - 4`, then every offset in 2 bytes. seqlz's token also holds the offset's class, and it is a
Huffman symbol, so a frequent combination takes a few bits. E.g. 1 literal and a match of 7 at the
repeat offset (class 0), the typical sequence of an array of pointers, is token `1 + 16 * 3 + 0 =
49`: a code of {{tok.len.49}} bits and no offset bits, where `lz4` spends 3 bytes besides the
literal. The formula in line 17 is exactly what [`seqlz_token()`](seqlz_internal.h.html#b45)
computes.

"1 to the bytes before it": a match can reach back to the block's first byte and no further, so 4095
is the largest offset in a 4 KiB block, which is what class 3's 12 bits hold
([the token](book:#ch-format--token)).

@@ 29-38
Class 1 is offset 2 alone since 14th October 2026; before, it held the offsets below 16 in 4 bits.
Offset 2 is about 8% of the offsets that are not the repeat offset, on phone and desktop pages, more
than any other single offset
([`docs/explored-designs.md`](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#offset-2-in-1-bit-multiples-of-8-below-2048-in-8-03-to-08-smaller-at-the-same-speed-kept)).
Class 1's bit, always 1, buys the decoder a single path: the token's decode entry says how many bits
to read and how far to shift them, and `1 << 1` is 2 like any other class's offset ([token
entry](book:#ch-internal--token-entry)). Offset 2 without any bits would need a third choice per
sequence in the decoder, which was [measured slower](#ch-header--classes).

Classes 4 and 5 exist because memory pages are full of 8-byte fields: offset 72 is sent as `72 / 8 =
9` in 5 bits, instead of 8 bits in class 2 ([offset classes](book:#ch-format--offsets)). On the zram
pages of a desktop, 64% of the offsets from 16 to 255 that are not the repeat offset are multiples of
8, and 52% of those from 256 on
([`docs/explored-designs.md`](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#seqlz-fast-lit-by-the-score-no-budget-offsets-in-steps-of-8)).

@@ 39-50
A length value of 16 or more is sent as "where its highest bit is", as a symbol, then the bits below
that bit. E.g. 100 is `0b1100100`: the highest bit is bit 6, so symbol 18, then the 6 bits `100100`.
The highest bit itself is not sent, the symbol says where it is.

Until 11th October 2026 the last sequence had a token too. It told the decoder only what it could
work out, and cost 1.2 bytes per page
([`docs/explored-designs.md`](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-last-sequence-without-a-token-12-bytes-per-page-less-kept)).
The same rule bounds the decoder on any input, valid or not: every sequence before the last writes
at least 4 bytes, so it stops after at most {{const.MAX_SEQUENCES}} sequences ([how a page
ends](book:#ch-format--end)).

@@ 51-60
The `u16` lets the decoder read from two places at once: the literals start at byte 2, the bitstream
at byte `2 + n` for `n` literals ([the layout](book:#ch-format--layout)). The decoder copies literals
16 bytes at a time, so the copy of the last ones may read into the bitstream. That is harmless: it is
still inside the input. The comment's last sentences, coded literals and deltas, are what
[levels 2 and 3](#b154) add.

In the kernel's copy the last line points at `Documentation/staging/seqlz.rst`, which `port.py` writes
from `docs/format.md`: the kernel has no `docs/`, and `port.py` refuses a copy that names it.
@anim abbits The 9-byte example page, one field per step

## The block size and the token

@@ 61-62
`SEQLZ_BLOCK_BITS` is `12U` whatever the kernel's page size, and
[`linux/seqlz.h`](linux-seqlz.h.html#b13) has the same block as `SEQLZ_BLOCK_SIZE`, 4096. Until 1st
November 2026 this was a build setting, `SEQLZ_PAGE_BITS`, 14 for blocks of 16 KiB with tables of their
own, which the kernel's copy never had
([`docs/format.md`](https://github.com/martinus/seqlz/blob/main/docs/format.md#status)).

@@ 63-72
The longest code sets the size of the decode table: the decoder looks up the next `L` bits in a table
of `2^L` entries ([table decoding](book:#ch-compression--table-decoding)). 11 bits are 2048 entries of
4 bytes, 8 KiB, 128 cache lines of 64 bytes. A **cold** read, of a page swapped out a while ago, finds
none of them in the cache and pays for each line it touches ([cache](book:#ch-cpu--cache)).

With 10 bits fewer tokens get a code of their own and more take the escape, so blocks get larger. The
smaller table paid off only on the Mi 9T's in-order Cortex-A55; on its A76 and in the kernel VM on
x86-64 it did not, so 11 stays.
@more {#ch-header--token} What 10-bit tokens and 9-bit length values cost, measured
The length values' tables follow the same rule: 8 bits are 256 entries of 4 bytes, 1 KiB. Codes of
length values were once allowed 9 bits, and a cold read took about 80 ns longer on the PC
([`docs/explored-designs.md`](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#seqlz-third-decoder-round-one-repeat-offset-offset-class-in-the-token-and-why-cold-is-slow),
the row "length values with codes of at most 8 bits").
@assert ch06.MAX_BITS == 8 and ch06.TOKEN_BITS == 11

The token table is the larger trade. With 10 bits it would be 4 KiB, but fewer tokens get a code of
their own, more take the escape and a second lookup, and pages get larger. It was measured last on
11th October 2026, with a decoder that prefetches the token table on every core
([`seqlz_prefetch_lines()`](#ch-dec-basics--prefetch)), so 10 bits meant 64 cache lines less to load on
every core
([`docs/explored-designs.md`](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-token-table-in-10-bits-again-the-a55s-cold-reads-13-µs-faster-x86-64-2-to-4-slower-not-kept)).
Pages were 3.5 bytes larger on average. On the Mi 9T's A55, the little in-order core, cold reads of
pages with coded literals were 1.3 µs faster, about 0.9 µs less per page written with 0.73 reads per
write. On the A76, the big out-of-order core, the cold reads did not change and the warm reads were
0.16 µs slower; in the kernel VM on x86-64 swap-ins were 2% to 4% slower.

On 5th October 10 bits had read cold 2.0 to 2.7 µs faster on the A76 too
([item 1](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#1-the-token-table-in-10-bits-cold-reads-2-to-3-µs-faster-on-both-cores-for-3-to-6-bytes)).
That gain went when the bitstream became most significant bit first: a code's entries now sit next to
each other, and a page touches fewer lines of the table anyway ([chapter 3](#ch-cpu--msb-first)). So
10 bits pays only on the in-order core, and 11 bits stay.
@end

@@ 73-84
The token holds `ll` in bits 0 to 3, `ml - 4` in bits 4 to 8 and the class in bits 9 to 11
([the token's drawing](book:#ch-format--token) shows token 2098). 6 classes make
`SEQLZ_TOKEN_SYMBOLS` `6 << 9`, 3072. Larger `ll` and `ml` need a length value after the token, which
is a second lookup in another table.

The two widths cannot grow: the decoder's token entry stores `ml` as it is, the cap plus 4, in 6 bits.
`31 + 4 = 35` fits 6 bits; with 6 bits for `ml - 4` it would be `63 + 4 = 67`, which does not
([token entry](book:#ch-internal--token-entry)).
@more {#ch-header--token-bits} Why 5 bits for `ml - 4`, not 4
The fewer sequences need a length value, the fewer second lookups. With 4 bits for `ml - 4` a match
length value followed 18.7% of the matches, with 5 bits 8.5%, at the same memory, and the decoder went
from 9400 to 9180 cycles per page on the PC, measured before the token had an offset class
([`docs/explored-designs.md`](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#second-round-branches-tails-and-table-sizes),
"Rarer escapes: a token of 512 symbols").
@end
@more {#ch-header--classes} Why 6 offset classes, and not 7 or 8
"Two more save little": `tools/seqlz-bound/space.py` priced layouts of 6 to 8 classes, each a number
of bits and a divisor of 1, 2, 4 or 8, on 20 000 pages of each of seven dumps, the token codes of each
dump trained on the other six. Against the classes before 14th October 2026, today's 6 save 5.15 bytes
per page of tokens and offset bits, the mean of the seven dumps, and the best 7 save 6.24.

Offsets that need no bits save more, e.g. 2 and 8 as classes of their own, 8.46 bytes with 8 classes.
But then the decoder chooses from three for each offset, its bits, a fixed one or the repeat offset,
and with that one more select the Mi 9T's A55 wrote 1.0% and read warm pages 1.7% slower, its A76 read
warm pages 2.2% slower
([`docs/explored-designs.md`](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#offset-2-in-1-bit-multiples-of-8-below-2048-in-8-03-to-08-smaller-at-the-same-speed-kept)).
@end

## The escape and the caps

@@ 85-107
A code of `l` bits uses `1 / 2^l` of the code space, and the sum may not exceed 1
([complete codes](book:#ch-compression--complete)). With at most 11 bits that is room for 2048 codes,
for 3072 tokens. So rare tokens are sent as the escape, symbol 3072, then their number in 12 plain
bits. The values 3072 to 4095 are no token, and the decoder rejects them.

`SEQLZ_MAX_ESCAPE_LEN` turns a promise of the encoder into a limit on the tables. The encoder's proof
that two pages always fit assumes a token and its offset take at most 31 bits. The longest pair is an
escaped token with a class 3 offset, so the escape's code may have `31 - 12 - 12 = 7` bits on 4 KiB
blocks. The table generator checks it ([all symbols](book:#ch-codes--all-symbols)).

The caps double as flags: `ll` 15 in a token means "15 or more", and `ll - 15` follows.
@more {#ch-header--escape} How many tokens have a code, and why not all of them
{{ch04.tok_coded}} tokens have a code of their own. All others are sent as the escape, symbol
{{ch06.ESCAPE}}, followed by the token in 12 plain bits, the fewest that hold 3071. The escape as a
whole is frequent, with a {{ch06.esc_len}}-bit code.

What a code for every token would take from the frequent ones was measured when the token had
1536 symbols: with 11 bits each needs at least $\frac{1}{2048}$ of the code space, 75% of it together.
Pages took 27.5% of their size instead of the 26.6% the frequencies promised; with the escape and the
same 11-bit table, 26.8%
([`docs/explored-designs.md`](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#seqlz-third-decoder-round-one-repeat-offset-offset-class-in-the-token-and-why-cold-is-slow)).

The 31 bits of `SEQLZ_SEQ_BITS` are what the encoder's `static_assert`s check
([why two pages fit](#ch-encoder--two-pages)). They leave the escape's code
$31 - 12 - 12 = {{ch06.MAX_ESCAPE_LEN}}$ bits. With the trained {{ch06.esc_len}} bits the longest
pair is {{ch06.esc_pair}} bits; any other token code is at most 11 bits, $11 + 12 = 23$.
@assert ch06.esc_len <= ch06.MAX_ESCAPE_LEN and ch04.longest.tok == 11
@end

## Length values and the u16

@@ 108-125
`SEQLZ_LEN_LOG_BASE` is 12 so that the two kinds of symbols meet without a gap: symbol 16 is 16 to 31
(highest bit 4), 17 is 32 to 63, and the last on 4 KiB blocks, 23, is 2048 to 4095. That is 24
symbols.

The literal count can borrow the top bit of the `u16` because it never reaches it: at most 4096
literals, 13 bits. The decoder reads the count as the `u16` masked with `SEQLZ_LIT_CODED - 1U`
([`seqlz_decompress()`](book:#ch-decode)). A build of level 1 rejects a block with the bit set.
@more {#ch-header--length-values} The largest length value, and a symbol that went
The length values have {{ch06.LEN_SYMBOLS}} symbols, the last one {{ch06.last_sym}}.
@assert ch06.last_sym == 23 and ch06.LEN_SYMBOLS == 24

The largest length value of a 4 KiB page is `ll - 15` for 4092 literals before a match of 4 bytes,
{{ch06.max_ll_value}}, or `ml - 35` for a match of 4095 bytes after 1 literal, {{ch06.max_ml_value}}:
both symbol {{ch06.max_ll_sym}}, the last, as the comment says. Until 11th October 2026 there was one
symbol more, 4096 to 8191, which no valid page sent. As the encoder wants a code for every length
value symbol, the trained tables still gave it 8 bits, 1/256 of each table's code space; it went when
the tables were trained again ([#182](https://github.com/martinus/seqlz/issues/182)).
[The format](#ch-format--length-values) has why the symbol is not sent in 5 plain bits instead.
@assert ch06.max_ll_sym == ch06.max_ml_sym == ch06.last_sym
@end

## The tables as code lengths

@@ 126-137
@anchor ch-header--lengths
A canonical Huffman code follows from the code lengths alone, so one byte per symbol is the whole
table: {{size.lengths}} bytes for the sequences.
The decoder and encoder tables are computed from these at build time. Because the compiled-in
lengths, `seqlz_default_lengths` from [`seqlz_lengths.h`](seqlz_lengths.h.html), are part of the format,
`docs/format.md` lists their SHA-256, so that a decoder written from the spec can check it has the
right ones. Level 2 adds 8 literal tables, `seqlz_lit_sets[][]`
([declared in `seqlz.h`](seqlz.h.html#b39)), part of the format too.
@anim table From code lengths to a decode table and back

## Offset classes

@@ 138-152
Six small numbers in one constant, which the compiler puts into the instruction, not into memory:
for class 3, `0x85C810 >> 12` is `0x85C`, and `& 15` leaves `0xC`, 12. Only the encoder reads it
while it runs, in [`seqlz_off_class()`](seqlz_internal.h.html#b77) for every match, and its `ENC_SHIFT()` reads
`SEQLZ_SHIFT_NIBBLES`, `0x330010`, the same way. The decoder never does:
[`token_entry()`](seqlz_tables.h.html#b95) puts each token's offset bits and shift into its decode
entry when the tables are built, so the token's one lookup gives them too.
@more {#ch-header--offsets} The six nibbles, and what the compiler makes of them
Class 5 holds the multiples of 8 below `8 << 8`, {{ch06.class5_end}}
([`docs/explored-designs.md`](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#offset-2-in-1-bit-multiples-of-8-below-2048-in-8-03-to-08-smaller-at-the-same-speed-kept)).
@assert ch06.CLASS5_BITS == 8 and ch06.class5_end == 2048

The encoder and the decoder need each class's number of offset bits, {{ch06.RAW_BITS}}.
`SEQLZ_RAW_NIBBLES` holds them as one nibble per class:

```text
class:     5  4  3  2  1  0
nibble:    8  5  C  8  1  0     SEQLZ_RAW_NIBBLES = 0x85C810
```
@assert ch06.RAW_NIBBLES == "0x85C810"

The block size goes into the fourth nibble as `SEQLZ_BLOCK_BITS << 12`, and the compiler folds the
whole expression into one constant: gcc's code for `seqlz_off_class()` loads
`${{ch06.RAW_NIBBLES_dec}}`. In `SEQLZ_SHIFT_NIBBLES`, `0x330010`, the shift is 1 for class 1 and 3
for classes 4 and 5. The token's decode table entry has 2 bits for that shift
([token entry](#ch-internal--token-entry)).
@assert ch06.OFF_SHIFT == "0, 1, 0, 0, 3, 3"
@end

## Coded literals

@@ 153-153
The numbers of coded literals, which a build of level 1 does not have.

@@ 154-169
A literal table codes the 256 byte values in codes of at most 10 bits, so its decode table has 1024
entries of 2 bytes, 2 KiB. 9 bits would halve it; the comment says how that went. The `static_assert` guards code, not the format: the
encoder's `lit_streams()` and the decoder's `seqlz_decode_literals()` are written out by hand for 8
streams.

Why 8 streams: the decoder knows where literal `k + 1` starts only after it has looked up literal `k`,
so one stream is one chain of lookups, each waiting for the one before. 8 streams are 8 independent
chains, which a CPU works on side by side ([chains](book:#ch-cpu--chains)). That there are also 8
tables is a coincidence: all streams of a block use its one table.
@anim streams Literals dealt out to 8 streams, and decoded a round at a time
@more {#ch-header--literals} 9-bit codes, 4 streams and 16 tables, measured
With codes of at most 9 bits the decode table would be half the cache lines on a cold read, but on the
Mi 9T that was no faster on either core, and pages got up to 64 bytes larger
([item 2 of "Six choices"](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#2-the-literal-tables-in-9-bits-no-faster-up-to-64-bytes-larger-not-kept)).
The other two choices are measured where their code is:
[16 tables against 8](#ch-codes--lit-sets-file) and [4 streams against 8](#ch-literals-dec--cost).
@end

@@ 170-196
@anchor ch-internal--byte2
8 sizes of `w` bits each are exactly `w` bytes, hence `3 + w`. E.g. a block whose largest stream has
100 bytes needs `w = 7` and a header of 10 bytes.

The code field has 4 bits. At level 2 it is 0 to 7, the fixed tables; level 3 adds 8, a table of the
block's own ([further down](#b223)). 9 to 15 are invalid on purpose, so that a future format can tell
itself apart ([no version](book:#ch-format--version)). Bit 7 and byte 3 are level 3's
[deltas](#b197): a decoder built for level 2 rejects a block with code 8 or bit 7 set. The two
`static_assert`s tie the constants to that layout: 3 bits hold the 8 widths, 5 to 12, and they end where
the delta's bit starts.
@more {#ch-header--header} Byte 2 and the header, bit by bit
```text
byte 2:      bit 7 | bit 6  bit 5  bit 4 | bit 3  bit 2  bit 1  bit 0
             deltas|       w - 5         |      the literals' code
byte 3:      only at level 3 with bit 7 set: which delta, 1 to 3
then:        the 8 stream sizes in bytes, w bits each, lowest bit first, w bytes together
```

The header is $3 + w$ bytes, 8 to 15, and `SEQLZ_LIT_HEADER(0)` is 3, the offset of the first size
byte. With level 3's deltas the delta's byte sits at byte 3, before the sizes, and the header is one
byte longer. The header reads in order: byte 2 says whether the delta's byte is there.

A stream holds every 8th literal of at most 10 bits, at most 640 bytes, which need 10 bits; the 3 bits
of the width allow up to 12, which blocks of 16 KiB needed until 1st November 2026. Widths of 3 and 4
bits would need a fourth bit for the width, and only 1.8% of the pages with coded literals would use
them
([`docs/explored-designs.md`](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#stream-sizes-in-as-many-bits-as-the-largest-needs-kept)).

Bit 7 had to be 0 until level 3 began to store its literals as deltas, on 21st October 2026. E.g. the
made-up text page of [level 2's bytes](#ch-format--coded) has byte 2 `{{ch04.text.t}}`: table
{{ch04.text.set}} in bits 0 to 3, $w - 5 = {{ch04.text.w5}}$ in bits 4 to 6, bit 7 clear.
`SEQLZ_LIT_CODE_MASK`, `SEQLZ_LIT_WIDTH_AT` and `SEQLZ_LIT_DELTA_AT` are the mask and the shifts that
pick the fields.
@assert ch04.text.set < 8 and ch04.text.w5 + 5 == ch04.text.w and int(ch04.text.t, 16) < 128
@end

@@ 197-222
A delta turns a slowly growing value into one small number that repeats. E.g. a page of pointers, each
16 larger than the one before: the low byte `0x30` minus the low byte of the pointer 8 bytes back,
`0x20`, is `0x10`, and so is the next one, `0x40 - 0x30`. A subtraction and not a XOR: `0x40` XOR
`0x30` is `0x70`, so a XOR gives one value per pattern of carries ([deltas](book:#ch-format--deltas)).

Why "4 or more" for `SEQLZ_DELTA_LAST`: the decoder adds 4 or 8 bytes at a time, which only works if
every byte it adds is at least 4 bytes back. So `seqlz_delta_last()` stretches the offsets below 4: `last` 1
or 2 gives 4, 3 gives 6. After a match at offset 3 the bytes repeat every 3, so the byte 6 back equals the
byte 3 back. The encoder and the decoder both call it. 0 is not a valid value: bit 7 already says whether there are deltas.
@more {#ch-header--deltas} The page of 512 pointers, as deltas and as a XOR
The encoder subtracts the earlier byte from the literal, the decoder adds it back, both modulo 256,
with the byte the encoder used, which the decoder has written to the page by then. A literal that
equals the byte it is to becomes 0, and one that is a little larger or smaller becomes a small number
or one just below 256, e.g. `0x01` or `0xff`. When many of a page's literals do that, their deltas are
a handful of values that come again and again, and a literal table codes those in fewer bits than the
literals as they are.

[The page of 512 pointers](#ch-matcher--back), `0x7f1234560010 + 16 * i`, shows the
second choice. At level 3 its sequences are mostly 1 literal, the low byte of a pointer, and the 7
bytes after it copied from the pointer before, offset 8. `SEQLZ_DELTA_8` stores each such literal as
its delta to the low byte of the pointer before, 8 bytes back: the literal `0x30` minus `0x20`, which
gives `0x10`. `SEQLZ_DELTA_LAST` would take the same bytes after the first sequence, as every offset
before them is 8, and its price is the same; the encoder keeps the first of equal prices
([the four prices](#ch-literals-enc--delta-prices)). Of the {{delta.ptr.n_lit}} literals,
{{delta.ptr.distinct.plain}} different byte values as they are become {{delta.ptr.distinct.deltas}}
as deltas, and {{delta.ptr.h.10}} of them are `0x10`. Level 2 stores the page in {{delta.ptr.l2.len}}
bytes, its literals coded with a fixed table, against {{pointers.len}} with raw literals at level 1;
level 3 without deltas would store it in
{{delta.ptr.l3plain.len}} bytes, with them in {{delta.ptr.l3.len}}. Its byte 2 is
`{{delta.ptr.l3.t}}`: code {{delta.ptr.l3.code}}, a fixed table, $w = {{delta.ptr.l3.w}}$,
bit 7 set, and byte {{delta.ptr.l3.dt_at}}, right before the sizes, is {{delta.ptr.l3.dt}},
`SEQLZ_DELTA_8`.
@assert delta.ptr.l3.dt == ch06.DELTA_8 and delta.ptr.price[2] == delta.ptr.price[3] and delta.ptr.recs_last8 == delta.ptr.recs - 1 and delta.ptr.l3.code < own.lit_own and delta.ptr.l3.len < delta.ptr.l3plain.len <= delta.ptr.l2.len < pointers.len and delta.ptr.l3.dt_at == 3

This page shows why a delta and not a XOR. A XOR of the same literals with the same bytes, which
level 3 wrote before the deltas, gives {{delta.ptr.xor.distinct}} values: only {{delta.ptr.xor.h.10}}
are `0x10`, the others `0x30`, `0x70`, `0xf0` and more, wherever adding `0x10` carries into the
upper bits of the low byte, e.g. from `0x30` to `0x40`, where `0x30` XOR `0x40` is `0x70`. Pointers to
objects in a row, counters and sizes grow by a little from one field to the next, and a subtraction
turns that into one small value where a XOR gives one value per pattern of carries.
@assert delta.ptr.xor.distinct > delta.ptr.distinct.deltas and F("delta.ptr.xor.h.10") < F("delta.ptr.h.10") and min(F("delta.ptr.xor.h.30"), F("delta.ptr.xor.h.70"), F("delta.ptr.xor.h.f0")) > 0

The delta's byte is byte 3 with every code, a fixed table's or the page's own, and the sizes, the
description and the streams move one byte up behind it. `seqlz_delta_last()`
([its values](#ch-internal--delta-last)) computes the distance of `SEQLZ_DELTA_LAST`, the encoder picks the
delta in `seqlz_delta_literals()` ([the deltas](#ch-literals-enc--deltas)), and the decoder adds the
bytes back in `undelta_literals()` ([the deltas](#ch-literals-dec--undelta)). On ten samples of 20 000
pages, level 3 stores 869.7 bytes per page with deltas, 915.6 without, 5.0% less, measured on 21st and
22nd October 2026
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3-stores-its-literals-as-deltas-not-xors-084-fewer-bytes-than-the-xor-kept),
[one rule](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#one-rule-for-which-literals-are-deltas-045-fewer-bytes-a-simpler-spec-kept));
[chapter 6](#ch-decisions--deltas) has what it costs in time.
@end
@more {#ch-internal--delta-last} `seqlz_delta_last()` for offsets 1 to 8, and who calls it
The encoder's `seqlz_delta_literals()` and the decoder's `delta_dist()`, for `undelta_literals()` and
`copy_undelta_fast()`, call it, so it is in the header both include. What the deltas are for: [the deltas](#ch-header--deltas).

| `last` | 1 | 2 | 3 | 4 | 5 | 8 |
| --- | --- | --- | --- | --- | --- | --- |
| `seqlz_delta_last(last)` | {{delta.last.1}} | {{delta.last.2}} | {{delta.last.3}} | {{delta.last.4}} | {{delta.last.5}} | {{delta.last.8}} |
@assert delta.last[1] == delta.last[2] == delta.last[4] == 4 and delta.last[3] == 6 and delta.last[8] == 8

A match with offset 1 or 2 repeats a pattern of 1 or 2 bytes, so the byte 4 back is the one the match
would have copied next, as the byte 6 back is with offset 3. An offset of 4 or more is the distance as
it is.
@end

@@ 223-252
A block's own table goes in byte order, so a byte value costs no bits of its own, only its length or
its part of a run. E.g. a run of 32 is `0b100000`, 6 bits: symbol `SEQLZ_OWN_RUN + 6 = 15`, then the
5 bits below the top one, `00000`. The code of these symbols, `seqlz_own_lengths`, is fixed and
generated into `seqlz_lengths.h` after the 8 literal tables ([the file](seqlz_lengths.h.html#b377)).
Most byte values of such a table get long codes, so the length 10 has a {{own.len.9}}-bit code
there, and the length 1 one of {{own.len.0}} bits. A table takes 0.4 to 0.5 bytes per byte value
with a code, 40 to 100 bytes on most blocks that have one
([`docs/format.md`](https://github.com/martinus/seqlz/blob/main/docs/format.md#a-blocks-own-literal-table)),
and the encoder sends one only where it saves at least `OWN_SAVES_MIN`, 32 bytes, against the best
fixed table, its description included ([the encoder](seqlz_compress_literals.c.html#b641)).

The `static_assert`: code 8, the block's own table, comes right after the 8 fixed ones, and the decoder rejects
every code above it. A 9th fixed table would need code 8 itself, and the build would stop.

The comment's last paragraph is why a block's own table costs the decoder no memory. Its decode table
needs 2 KiB, and work memory per CPU is what the project counts. The output block is still free while
the literals are decoded into the scratch, so the table is built there
([own table](book:#ch-literals-dec--own)).
@anim owndesc How a page's own table is described, one symbol per step
@more Byte 2 of a block with its own table
E.g. the text page of [level 3's bytes](#ch-format--own) has byte 2 `{{own.text.t}}`: code
{{own.text.lcode}}, the block's own table, in bits 0 to 3, $w - 5 = {{own.text.w5}}$ in bits 4 to 6,
and bit 7 clear: its literals are stored as they are, without deltas.
@assert own.text.lcode == own.lit_own and own.text.w5 + 5 == own.text.w and int(own.text.t, 16) < 128
@end
