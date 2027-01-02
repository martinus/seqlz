# src/seqlz_format.h

The format in numbers. Both sides include this file, so they always agree. The comment at the top
describes the format, and [chapter 4](book:#ch-format) does the same slowly and with pictures. If you
want to write your own decoder, use [the
specification](https://github.com/martinus/seqlz/blob/main/docs/format.md).

So what's left for the notes here? The question why it is 11 bits and not 10, or 6 classes and not 8.
Most of these numbers are a trade between small pages and small tables, and nearly all were found by
trying.

- [How large are the tables?](#b66)
- [What fits into a token?](#b78)
- [What about rare tokens?](#b90)
- [How many bits does an offset have?](#b133)
- [How many literal tables and streams?](#b148) And [the header](#b182), which says where to find
  everything.
- [The deltas](#b217)

## The format in one comment

@@ 1-7
@anchor ch-header
Not many includes, as a small program that runs on [the build machine](book:#ch-codes--kernel) uses this
file too. There most kernel headers don't exist.
@more {#ch-header--summary} Where this file goes in the kernel
Into `lib/seqlz/`, together with `seqlz_tables.h` and `seqlz_internal.h`. The matcher and the encoder
are headers here too, but in the kernel they are pasted into `seqlz_compress.c`, because nobody else
needs them. A script, [`port.py`](book:#ch-zram-glue--port), does this.
@end

@@ 8-25
Compare it with `lz4`, which also stores literals, length and offset. It uses whole bytes for that, at
least three per sequence. In seqlz the three share one Huffman symbol, and frequent combinations are
very short.

An example is an array of pointers. The typical sequence is 1 literal, 7 bytes of match, and the same
offset as before. That is token `1 + 16 * 3 = 49`, and its code has {{tok.len.49}} bits. There is
nothing else to store for this sequence, except for the literal ([more about the
token](book:#ch-format--token)).

@@ 26-35
Two classes look strange. **Class 1** is for offset 2 only, which happens a lot. And although it's
always the same offset, it has one bit that is always 1. Isn't this a waste? Yes, but the decoder gets
each offset in the same way: take some bits, shift them. An offset without bits would be a special case,
and this [costs more than the bit](#ch-header--classes).

**Classes 4 and 5** are for multiples of 8. Memory is full of pointers and other fields with 8 bytes, so
repetitions often have such a distance. The lowest 3 bits are then always 0, and don't have to be stored
([chapter 4](book:#ch-format--offsets)).

@@ 36-47
Large lengths are rare, so they don't get a symbol each. The symbol only says between which powers
of 2 the number is, and the rest follows as normal bits.

The end of the page is a nice detail. How does the decoder know that a sequence is the last? It isn't
told. When as many literals are left as bytes are missing, there can't be another match ([how a page
ends](book:#ch-format--end)).

@@ 48-57
The literals are all together at the start, and not mixed with the sequences like in `lz4`. This has two
advantages. The decoder can read both parts at the same time, and when the literals are coded, all of
them can be decoded in one go.
@anim abbits The 9-byte example page, one field per step

## The block size and the token

@@ 58-65
2 to the power of 12 is 4096. A block always has this size here, also on systems with larger pages.

The second number is for the future. On some devices a page has 16 KiB, and the format already has room
for them, so it doesn't have to change when somebody needs it. This costs very little: two more symbols
for length values, which no page of 4 KiB uses ([what it would give](#ch-decisions--16k)).

@@ 66-77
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

It also helps that similar codes are next to each other in the table. So [a page uses only some of its
cache lines](#ch-cpu--msb-first), no matter how large it is.
@assert ch06.VALUE_BITS == 8 and ch06.TOKEN_BITS == 11
@end

@@ 78-89
How much of the lengths should be in the token? With more bits, fewer sequences need an additional
length value, which is a second lookup. But each bit also doubles the number of tokens, and then more of
them are too rare to get a code.
@more {#ch-header--token-bits} Why 5 bits for the match length
Up to 34 bytes fit into the token. With 4 bits it would be only up to 18, and more than twice as many
matches would need a length value. This was measured: the pages had the same size, but the decoder was
slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#second-round-branches-tails-and-table-sizes)).
@assert ch17.ml_alone_max == 34
@end
@more {#ch-header--classes} Why 6 classes?
More classes would be possible, 8 fit into the same bits. A program has tried many combinations, and
with 8 classes one can save only a few more bytes per page
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#offset-classes-from-a-histogram-todays-are-close-two-more-give-01-points-at-most)).

One idea did more: offsets 2 and 8 get classes of their own, without any bits. But then the decoder has
three cases. Read the offset, use the one from before, or use a fixed one. One more decision for each
sequence was measurable on both cores of the phone, and so it was not used
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#offset-2-in-1-bit-multiples-of-8-below-2048-in-8-03-to-08-smaller-at-the-same-speed-kept)).

Fewer classes would be simpler, but the two small ones pay for themselves. Without class 1 the pages get
0.5% larger, and without class 4 it's 0.6%
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)).
@end

## The escape and the caps

@@ 90-113
There are 3072 tokens, but codes with at most 11 bits have room for 2048. So some can't have one. For
these there is the escape: its code, and then the token as a normal number.

`SEQLZ_MAX_ESCAPE_LEN` is there for a proof. The encoder must be sure that a page always fits into
zram's buffer, even the worst possible one. For that it needs to know how many bits a sequence can have
at most. If someone trains new tables and the escape gets too long, [the tables can't be
built](seqlz_codes.c.html#b131).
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
@more {#ch-header--seq-bits} How long can a sequence get?
Here the worst case is an escaped token with an offset of class 3: {{ch06.esc_len}} bits for the escape,
12 for the token and 12 for the offset, so {{ch06.esc_pair}}. In a block of 16 KiB the offset has 14.

`SEQLZ_SEQ_BITS` is {{ch06.SEQ_BITS}}, one less than the 32 bits of the shortest match. So even such a
sequence is shorter than the bytes it replaces. What is left for the escape are {{ch06.MAX_ESCAPE_LEN}}
bits.
@assert ch06.SEQ_BITS == 31 and ch06.MAX_ESCAPE_LEN == 5 and ch06.esc_pair == ch06.esc_len + 24
@end

## Length values and the u16

@@ 114-132
Symbols 0 to 15 are the values themselves. From 16 on, a symbol stands for a whole range. The constant
12 is chosen so that there is no gap between the two.

The top bit of the `u16` says if the literals are coded. 15 bits are left for the number of literals.
That's also why 16 KiB is the largest block the format can have.
@more {#ch-header--length-values} How large can a length value be?
Take a page with a single literal, followed by a match of 4095 bytes. The token has 35 of these, so the
value is {{ch06.max_ml_value}}. The number of literals can be a bit larger, {{ch06.max_ll_value}}. Both
have symbol {{ch06.max_ll_sym}}.

So symbols 24 and 25 never occur in a page of 4 KiB. They still have a code, and so the others are a tiny
bit longer than necessary. But it's hardly noticeable, 0.01 to 0.03 bytes per page
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/16k-pages.md#one-format-and-one-set-of-tables-for-blocks-of-4-and-16-kib-nothing-lost-at-4-kib-16-kib-6-to-10-smaller-than-four-blocks-kept)).
@assert ch06.max_ll_sym == ch06.max_ml_sym == 23 and ch06.last_sym == 25 and ch06.LEN_SYMBOLS == 26
@end

## Offset classes

@@ 133-147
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

@@ 148-156
**10 bits** for the longest code. With 9 the table would be half as large, but not faster, and the pages
get larger.

**8 tables.** One table can't be good for text and for numbers. More tables fit better, but then each of
them is used less often, and it's less likely that it is still in the cache.
@more {#ch-header--literals} Where the alternatives were tried
[9-bit
codes](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/phones.md#2-the-literal-tables-in-9-bits-no-faster-up-to-64-bytes-larger-not-kept)
were measured on the phone. [16 tables](#ch-codes--lit-sets-file) are discussed where the tables are.
@end

@@ 157-167
@anchor ch-header--lengths
All the tables, stored in the shortest possible way: only the length of each code. The [codes themselves
follow from that](book:#ch-compression--canonical-codes), and so does everything else.

The literals and the matches have one table for their length values, not two. With one each, pages were
0.03% smaller, but the decoder would need 512 bytes more from memory
([format.md](https://github.com/martinus/seqlz/blob/main/docs/format.md#the-tables)).

If these lengths change, no page that was written before can be read any more. For zram this is no
problem, because its pages don't survive a reboot. Anyone who stores pages for longer has to keep the
old lengths.
@anim table From code lengths to a decode table and back

@@ 168-181
Why 8 streams? So that the decoder can do [8 things at once](book:#ch-cpu--chains). That there are 8
tables and 8 streams is just a coincidence.

How long can a stream get? That's easy to say, as no code has more than 10 bits. The rest of the file
makes good use of it.
@anim streams Literals dealt out to 8 streams, and decoded a round at a time

@@ 182-212
@anchor ch-internal--byte2
The header for coded literals. The decoder must know which table was used, and where each of the 8
streams starts. For that it needs their sizes.

How many bits should a size have? Always 10 is a waste when there are only a few literals. And as many
as the largest size needs has to be written down somewhere. But the decoder knows the number of
literals, so it knows how large a stream can be at most. This gives a width that both sides can
calculate, and nobody has to store it.
@more {#ch-header--header} The header bit by bit
```text
bytes 0, 1:  bit 15: the literals are coded | bits 14 to 0: how many
byte 2:      bits 7 to 4: 0 | bit 3: deltas | bits 2 to 0: the literal table
then:        the 8 stream sizes in bytes, w bits each, lowest bit first, w bytes together
```

8 sizes with `w` bits each are exactly `w` bytes, so there is never a partly used byte.

An example, a page full of words: `{{ch04.text.head}}`. The first two bytes are `{{ch04.text.h}}`, so
there are {{ch04.text.n}} coded literals. Byte 2 is {{ch04.text.t}}: table {{ch04.text.set}}, and no
deltas. A stream has at most {{ch04.text.m}} bytes, so each size has {{ch04.text.w}} bits. The first
stream has {{ch04.text.s.0}} bytes.
@assert ch04.text.h == "0x8dba" and ch04.text.w == 10 and int(ch04.text.t, 16) < 8

| literals | largest possible stream | bits per size |
| --- | --- | --- |
| 100 | {{ch04.width.100.m}} bytes | {{ch04.width.100.w}} |
| 1000 | {{ch04.width.1000.m}} bytes | {{ch04.width.1000.w}} |
| 4096 | {{ch04.width.4096.m}} bytes | {{ch04.width.4096.w}} |

In byte 2 everything above 15 is not used, and a decoder has to reject it. So there is some room if the
format should ever change ([more](book:#ch-format--version)).
@end
@more {#ch-header--block-min} Why at least {{ch06.LIT_BLOCK_MIN}} bytes?
To get a size out of the packed bits, the decoder loads 4 bytes, shifts and masks. In a damaged page the
block might end in the middle of these 4 bytes. One check at the start is enough, if it is for the worst
case: with 12 bits per size the last one starts in byte 13, and the 4 bytes end at byte 17.

No real page is ever so short. The encoder codes the literals only where this saves at least
{{ch11.coded_min}} bytes, so there have to be quite a few of them.
@assert ch06.LIT_BLOCK_MIN == 17 == 3 + 7 * ch06.MAX_SIZE_BITS // 8 + 4
@end

## Deltas

@@ 213-216
Byte 2 has room for 8 tables in 3 bits, and right above is the bit for the deltas. It's one bit for the
whole page, so all of its literals are deltas or none.

@@ 217-240
Many values in memory are similar to the one next to them: a pointer, a counter, a size. So are their
bytes, and the XOR of two similar bytes has only a few bits set. All these deltas look alike, and this
is good for a Huffman code ([deltas](book:#ch-format--deltas)).

Which byte to compare with? If the last match copied from 24 bytes before, the page probably has
structs with 24 bytes. So the byte 24 before is the same field of the previous struct. If the last
offset isn't a multiple of 8 it's not a struct, and the byte 8 before is the best guess. None of this has
to be stored, the decoder knows the last offset anyway.

The first bytes of the page have nothing 8 bytes before them. The decoder doesn't want to check this for
each literal, as it always undoes 16 at once. So when a sequence starts there, its first 16 literals
stay as they are.
@more {#ch-header--deltas} Example: a page of 512 pointers
[In this page](#ch-matcher--back) each pointer is larger than the one before by 16. For most of them
there is just 1 literal, the low byte. The others are the same as in the pointer before, and are a
match.

So the literals are `10`, `20`, `30`, and so on. For a Huffman code this is bad. There are
{{delta.ptr.distinct.plain}} different values, and the 16 most frequent ones all occur about equally
often. But the byte 8 before is always the low byte of the previous pointer. `20` XOR `30` is `10`,
`40` XOR `50` is `10` too, and so it is for every second pointer. Of the {{delta.ptr.n_lit}} literals
{{delta.ptr.top.deltas.0.n}} are now `{{delta.ptr.top.deltas.0.byte}}`, and {{delta.ptr.top.deltas.1.n}}
are `{{delta.ptr.top.deltas.1.byte}}`. There are only {{delta.ptr.distinct.deltas}} different values.

| | bytes |
| --- | --- |
| raw literals | {{delta.ptr.raw_len}} |
| coded, without deltas | {{delta.ptr.plain_len}} |
| coded, with deltas | {{delta.ptr.len}} |
@assert delta.ptr.len < delta.ptr.plain_len < delta.ptr.raw_len and delta.ptr.top.deltas[0].byte == "10" and delta.ptr.top.deltas[1].byte == "30" and delta.ptr.seqs_last8 == delta.ptr.seqs - 1 and pointers.len == delta.ptr.raw_len

**Why not subtract?** In this page the difference would always be `10`, and that's even better. But a
subtraction has borrows, and they must not run from one byte into the next. XOR doesn't have this
problem: 8 bytes are a single instruction, for the encoder and for the decoder. On pages of a phone it
keeps 92% to 99% of what the subtraction saves
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).
@end
@more {#ch-internal--delta-last} The distance for a few offsets
| `last` | 1 | 2 | 4 | 8 | 12 | 16 | 24 | 100 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `seqlz_delta_dist(last)` | {{delta.dist.1}} | {{delta.dist.2}} | {{delta.dist.4}} | {{delta.dist.8}} | {{delta.dist.12}} | {{delta.dist.16}} | {{delta.dist.24}} | {{delta.dist.100}} |
@assert delta.dist[12] == delta.dist[100] == delta.dist[1] == 8 and delta.dist[24] == 24

The mask works like this: for 24, `far` is 1 and `0U - far` has all bits set, so the result is
`8 + (24 - 8)`. For 100, `far` is 0 and so is the mask, and only the 8 is left.

With a distance below 8, e.g. 1, the decoder couldn't undo 8 deltas at once: each would need the
result of the one before.
@end
