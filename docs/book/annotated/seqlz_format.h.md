# src/seqlz_format.h

The format in numbers. Both sides include this file, so they always agree. The comment at the top
describes the format, and [chapter 4](book:#ch-format) does the same slowly and with pictures. If you
want to write your own decoder, use [the
specification](https://github.com/martinus/seqlz/blob/main/docs/format.md).

So what's left for the notes here? The question why it is 11 bits and not 10, or 6 classes and not 8.
Most of these numbers are a trade between small pages and small tables, and nearly all were found by
trying.

- [How large are the tables?](#b63)
- [What fits into a token?](#b73)
- [What about rare tokens?](#b85)
- [How many bits does an offset have?](#b138)
@intro 2
For coded literals: [how many tables and streams](#b154), and [the header](#b170), which says where to
find everything.
@intro 3
For level 3: [the deltas](#b197), and [a literal table of the page's own](#b223).

## The format in one comment

@@ 1-8
@anchor ch-header
Not many includes, as a small program that runs on [the build machine](book:#ch-codes--kernel) uses this
file too. There most kernel headers don't exist.
@more {#ch-header--summary} Where this file goes in the kernel
Into `lib/seqlz/`, together with `seqlz_tables.h` and `seqlz_internal.h`. The matcher and the encoder
are headers here, but in the kernel they are pasted into `seqlz_compress.c`, because nobody else needs
them. A script, `port.py`, does this. It also removes the `#if SEQLZ_LEVELS`, so the kernel has only the
code for the levels it gets.
@end

@@ 9-28
Compare it with `lz4`, which also stores literals, length and offset. It uses whole bytes for that, at
least three per sequence. In seqlz the three share one Huffman symbol, and frequent combinations are
very short.

An example is an array of pointers. The typical sequence is 1 literal, 7 bytes of match, and the same
offset as before. That is token `1 + 16 * 3 = 49`, and its code has {{tok.len.49}} bits. There is
nothing else to store for this sequence, except for the literal ([more about the
token](book:#ch-format--token)).

@@ 29-38
Two classes look strange. **Class 1** is for offset 2 only, which happens a lot. And although it's
always the same offset, it has one bit that is always 1. Isn't this a waste? Yes, but the decoder gets
each offset in the same way: take some bits, shift them. An offset without bits would be a special case,
and this [costs more than the bit](#ch-header--classes).

**Classes 4 and 5** are for multiples of 8. Memory is full of pointers and other fields with 8 bytes, so
repetitions often have such a distance. The lowest 3 bits are then always 0, and don't have to be stored
([chapter 4](book:#ch-format--offsets)).

@@ 39-50
Large lengths are rare, so they are not stored exactly in the symbol. It only says between which powers
of 2 the number is, and the rest follows as normal bits.

The end of the page is a nice detail. How does the decoder know that a sequence is the last? It isn't
told. When as many literals are left as bytes are missing, there can't be another match ([how a page
ends](book:#ch-format--end)). Before that was noticed, each page had one more token at the end, which
said something that the decoder already knew.

@@ 51-60
The literals are all together at the start, and not mixed with the sequences like in `lz4`. This has two
advantages. The decoder can read both parts at the same time, and at level 2 all the literals can be
decoded in one go.
@anim abbits The 9-byte example page, one field per step

## The block size and the token

@@ 61-62
2 to the power of 12 is 4096. A block has always this size, also on systems with larger pages. A page of
16 KiB can be stored as four blocks ([why](#ch-decisions--16k)).

@@ 63-72
The longest code decides how large the decode table is, because the table has an entry for each possible
combination of bits. One bit more is twice the size.

For a page that was swapped out, the table is most likely not in the cache. So a large table is slow.
But with short codes only, there is not enough room for all the tokens. More of them need the escape,
and pages get larger.
@more {#ch-header--token} 10 bits or 11?
This was close, and it was measured several times. With 10 bits the table would have 4 KiB instead of 8.
The small core of the phone gets faster with it, but the large one doesn't, and also not the PC. And all
pages get a few bytes larger
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/tables.md#the-token-table-in-10-bits-again-the-a55s-cold-reads-13-µs-faster-x86-64-2-to-4-slower-not-kept)).

In an earlier version, 10 bits were better on the large core too. What changed in between was the order
of the bits. Now similar codes are next to each other in the table, and [a page uses fewer cache
lines](#ch-cpu--msb-first) of it, no matter how large it is.
@assert ch06.MAX_BITS == 8 and ch06.TOKEN_BITS == 11
@end

@@ 73-84
How much of the lengths should be in the token? With more bits, fewer sequences need an additional
length value, which is a second lookup. But each bit also doubles the number of tokens, and then more of
them are too rare to get a code.
@more {#ch-header--token-bits} Why 5 bits for the match length
Up to 34 bytes fit into the token now. With 4 bits it was only up to 18, and more than twice as many
matches needed a length value. The pages had the same size, but the decoder was slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#second-round-branches-tails-and-table-sizes)).
@end
@more {#ch-header--classes} Why 6 classes?
More classes would be possible, 8 fit into the same bits. A program has tried many combinations, and
with 7 or 8 classes one can save another byte per page.

One idea did more: offsets 2 and 8 get classes of their own, without any bits. But then the decoder has
three cases. Read the offset, use the one from before, or use a fixed one. One more decision for each
sequence was measurable on both cores of the phone, and so it was not used
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#offset-2-in-1-bit-multiples-of-8-below-2048-in-8-03-to-08-smaller-at-the-same-speed-kept)).
@end

## The escape and the caps

@@ 85-107
There are 3072 tokens, but codes with at most 11 bits have room for 2048. So some can't have one. For
these there is the escape: its code, and then the token as a normal number.

`SEQLZ_MAX_ESCAPE_LEN` is there for a proof. The encoder must be sure that a page always fits into
zram's buffer, even the worst possible one. For that it needs to know how many bits a sequence can have
at most. If someone trains new tables and the escape gets too long, it doesn't compile.
@more {#ch-header--escape} Why don't all the possible 2048 get a code?
Because the code space is limited. A code with 11 bits takes 1/2048 of it. If all the rare tokens get
one, a large part of the space is gone, and the frequent ones have to be longer. This is bad, because
those matter most.

So only {{ch04.tok_coded}} tokens have a code. All others share the escape, and because they share it
the escape is frequent, with only {{ch06.esc_len}} bits. It was compared with a code for every token,
and is clearly better
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#seqlz-third-decoder-round-one-repeat-offset-offset-class-in-the-token-and-why-cold-is-slow)).
@assert ch06.esc_len <= ch06.MAX_ESCAPE_LEN and ch04.longest.tok == 11
@end

## Length values and the u16

@@ 108-125
Symbols 0 to 15 are the values themselves. From 16 on, a symbol stands for a whole range. The constant
12 is chosen so that there is no gap between the two.

The number of literals is at most 4096, and this needs only 13 of the 16 bits. So the top bit can say if
the literals are coded.
@more {#ch-header--length-values} How large can a length value be?
Take a page with a single literal, followed by a match of 4095 bytes. The token has 35 of these, so the
value is {{ch06.max_ml_value}}. The number of literals can be a bit larger, {{ch06.max_ll_value}}. Both
have symbol {{ch06.max_ll_sym}}, the last one.
@assert ch06.last_sym == 23 and ch06.LEN_SYMBOLS == 24

There was once a symbol 24, for 4096 and more, which no page could ever need. It still had a code, so
all others were a tiny bit longer than necessary.
@assert ch06.max_ll_sym == ch06.max_ml_sym == ch06.last_sym
@end

## The tables as code lengths

@@ 126-137
@anchor ch-header--lengths
The three tables that every page needs, stored in the shortest possible way: only the length of each
code. The [codes themselves follow from that](book:#ch-compression--canonical-codes), and so does
everything else.

If these lengths change, no page that was written before can be read any more. For zram this is no
problem, because its pages don't survive a reboot. Anyone who stores pages for longer has to keep the
old lengths.
@anim table From code lengths to a decode table and back

## Offset classes

@@ 138-152
A table with 6 small numbers. But it is not an array, which would be a load from memory. All 6 are
packed into one constant with 4 bits each, and the compiler puts it directly into the instruction.
@more {#ch-header--offsets} The constant in hex
```text
class:     5  4  3  2  1  0
nibble:    8  5  C  8  1  0     SEQLZ_RAW_NIBBLES = 0x85C810
```
@assert ch06.RAW_NIBBLES == "0x85C810"

Each digit is one class. For class 3 it's `C`, 12 bits. The other constant, `0x330010`, has the shifts
in the same way. Class 1 is multiplied by 2, 4 and 5 by 8.
@assert ch06.OFF_SHIFT == "0, 1, 0, 0, 3, 3"
@assert ch06.CLASS5_BITS == 8 and ch06.class5_end == 2048
@end

## Coded literals

@@ 153-153
From here on it's for level 2 and 3.

@@ 154-169
**10 bits** for the longest code. With 9 the table would be half as large, but not faster, and the pages
get larger.

**8 tables.** One table can't be good for text and for numbers. More tables fit better, but then each of
them is used less often, and it's less likely that it is still in the cache.

**8 streams**, so that the decoder can do [8 things at once](book:#ch-cpu--chains). That there are 8
tables and 8 streams is just a coincidence.
@anim streams Literals dealt out to 8 streams, and decoded a round at a time
@more {#ch-header--literals} Where the alternatives were tried
[9-bit
codes](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/phones.md#2-the-literal-tables-in-9-bits-no-faster-up-to-64-bytes-larger-not-kept)
were measured on the phone. [16 tables](#ch-codes--lit-sets-file) and [4
streams](#ch-literals-dec--cost) are discussed where the code for them is.
@end

@@ 170-196
@anchor ch-internal--byte2
The header for coded literals. The decoder must know which table was used, and where each of the 8
streams starts. For that it needs their sizes, and these are packed with as few bits as the largest of
them needs.

The tables have the numbers 0 to 8. 9 to 15 are not used, and a decoder has to reject them. So there is
some room if the format should ever change ([more](book:#ch-format--version)).
@more {#ch-header--header} The header bit by bit
```text
byte 2:      bit 7 | bit 6  bit 5  bit 4 | bit 3  bit 2  bit 1  bit 0
             deltas|       w - 5         |      the literals' code
byte 3:      only at level 3 with bit 7 set: which delta, 1 to 3
then:        the 8 stream sizes in bytes, w bits each, lowest bit first, w bytes together
```

8 sizes with `w` bits each are exactly `w` bytes, so there is never a partly used byte.

Why at least 5 bits? The width needs a field as well. It has 3 bits, for 8 different widths. The
shortest ones, 3 and 4, are rarely enough, so the 8 start at 5
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#stream-sizes-in-as-many-bits-as-the-largest-needs-kept)).
@assert ch04.text.set < 8 and ch04.text.w5 + 5 == ch04.text.w and int(ch04.text.t, 16) < 128
@end

@@ 197-222
Many values in memory are just a bit larger than the one next to them. The bytes look different, but the *differences*
are all alike, and this is good for a Huffman code ([deltas](book:#ch-format--deltas)).

There are three choices for the whole page: the byte 4 before, the byte 8 before, or as far as the last
offset.

The third one has a special rule: the distance is never below 4. The decoder wants to add 4 bytes at
once, and for that it needs 4 bytes that are finished. If the offset was 1, the same byte is repeated
anyway, and the one 4 before is as good as the one just before.
@more {#ch-header--deltas} Example: a page of 512 pointers
[In this page](#ch-matcher--back) each pointer is larger than the one before by 16. For most of them
there is just 1 literal, the low byte. The others are the same as in the pointer before, and are a
match.

So the literals are `10`, `20`, `30`, and so on. For a Huffman code this is bad. There are
{{delta.ptr.distinct.plain}} different values, and the 16 most frequent ones all occur about equally
often. But the byte 8 before is always the low byte of the previous pointer, and the difference is
always `10`. Now nearly all literals are the same: {{delta.ptr.h.10}} of {{delta.ptr.n_lit}}.

| | bytes |
| --- | --- |
| level 1, raw literals | {{pointers.len}} |
| level 2, coded with a fixed table | {{delta.ptr.l2.len}} |
| level 3, if it had no deltas | {{delta.ptr.l3plain.len}} |
| level 3 | {{delta.ptr.l3.len}} |
@assert delta.ptr.l3.dt == ch06.DELTA_8 and delta.ptr.price[2] == delta.ptr.price[3] and delta.ptr.recs_last8 == delta.ptr.recs - 1 and delta.ptr.l3.code < own.lit_own and delta.ptr.l3.len < delta.ptr.l3plain.len <= delta.ptr.l2.len < pointers.len and delta.ptr.l3.dt_at == 3

**Why not XOR?** This was the first version, as it is a bit faster. But `30` XOR `40` is `70`, and `70`
XOR `80` is `f0`. Each time a carry goes through several bits, the result is different. So there are
{{delta.ptr.xor.distinct}} different values, and not {{delta.ptr.distinct.deltas}}
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3-stores-its-literals-as-deltas-not-xors-084-fewer-bytes-than-the-xor-kept)).
@assert delta.ptr.xor.distinct > delta.ptr.distinct.deltas and F("delta.ptr.xor.h.10") < F("delta.ptr.h.10") and min(F("delta.ptr.xor.h.30"), F("delta.ptr.xor.h.70"), F("delta.ptr.xor.h.f0")) > 0
@end
@more {#ch-internal--delta-last} The distance for the last offsets 1 to 8
| `last` | 1 | 2 | 3 | 4 | 5 | 8 |
| --- | --- | --- | --- | --- | --- | --- |
| `seqlz_delta_last(last)` | {{delta.last.1}} | {{delta.last.2}} | {{delta.last.3}} | {{delta.last.4}} | {{delta.last.5}} | {{delta.last.8}} |
@assert delta.last[1] == delta.last[2] == delta.last[4] == 4 and delta.last[3] == 6 and delta.last[8] == 8

For an offset of 3 it must be a multiple of 3, or it wouldn't be the same byte. 6 is the first one that
is large enough.
@end

@@ 223-248
A page can bring its own literal table. How do you describe 256 code lengths in a few bytes? Many bytes
don't occur at all, and they often come in groups. So it's a list: "skip 32, length 3, skip 64, length
4, ..." And this list has its own small Huffman code, which is fixed.

A typical description is 40 to 100 bytes long
([format.md](https://github.com/martinus/seqlz/blob/three-levels/docs/format.md#a-blocks-own-literal-table)).
With enough literals [this pays off](seqlz_compress_literals.c.html#b639).

There is no mark for the end. A complete code [fills the code space](book:#ch-compression--complete)
exactly, and when this happens it must have been the last one.
@anim owndesc How a page's own table is described, one symbol per step
@more Why symbol 18, a run of 256 or more, exists
It can never be valid, as there are only 256 bytes. But then every possible sequence of bits means
something, and the decoder doesn't need a check for "this is no code". It finds the error anyway,
because the run goes too far.
@assert own.text.lcode == own.lit_own and own.text.w5 + 5 == own.text.w and int(own.text.t, 16) < 128
@end
