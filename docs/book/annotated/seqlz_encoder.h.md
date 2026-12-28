# src/seqlz_encoder.h

The matcher finds the sequences, the encoder writes them down. For each sequence that is not much: copy
the literals, look up a code, append a few bits.

The interesting problem is where to write. In a compressed page all the literals come first and the
bitstream after them ([the format](book:#ch-format)). But the encoder gets both at the same time, a few
literals here and a few bits there, and it does not know where the bitstream will start, because it does
not know how many literals there will be.

One could use a second buffer. But this would be work memory, for each CPU. So the encoder uses the
output buffer from both ends: literals from the front, bits from the back. Only at the end the bits are
moved to where they belong.

In the order the code runs:

1. [`encoder_init()`](#b246) starts a page.
2. The matcher calls [`encode_seq()`](#b153) for each sequence. It checks that there is room, copies the
   literals, and collects the bits with [`enc_put()`](#b89) and [`enc_flush()`](#b117).
3. [`encoder_finish()`](#b256) moves the bitstream behind the literals.
@more {#ch-encoder--example} A complete example: the page of `ab`, bit by bit
[Chapter 4](#ch-format--example) shows the {{ab.len}} bytes `{{ab.hex}}`, which are a whole page of
`abab...`. Here you can see how they are made.

The matcher finds just one match: {{ch10.ab.s1.ll}} literals, and then {{ch10.ab.s1.ml}} bytes with
offset {{ch10.ab.s1.off}}, up to the end of the page.
@assert ab.seqs == 2 and ab.lits == ch10.ab.s1.ll == 2 and ch10.ab.s1.ml == 4094

| step | what happens | `acc` after | `cnt` |
| --- | --- | --- | --- |
| literals | 16 bytes `abab...` copied to `d + 2`, `lit` moves on by 2 | | 0 |
| token and offset | token {{ch10.ab.s1.tok}} has no code: the escape's code `{{ch10.ab.s1.esccode}}` and the token's 12 bits `{{ch10.ab.s1.tokbits}}`, then the offset `{{ch10.ab.s1.offbits}}` | `{{ch10.ab.s1.acc}}` | {{ch10.ab.s1.cnt}} |
| `ml` value | code `{{ch10.ab.s1.mlv.code}}`, extra `{{ch10.ab.s1.mlv.xbits}}` | `{{ch10.ab.s1.mlv.acc}}` | {{ch10.ab.s1.mlv.cnt}} |
| flush | `{{ch10.ab.f1.word}}` stored at `end - 8`: `{{ch10.ab.f1.stored}}`; `p` = `end - {{ch10.ab.f1.p}}` | | {{ch10.ab.f1.cnt1}} |
| last sequence | 0 literals, no bits | | {{ch10.ab.f1.cnt1}} |
| finish | the byte below `p` is the last of the bitstream; {{ab.b.bytes}} bytes of bitstream; u16 = {{ab.lits}} | | |

At the end the {{ab.b.bytes}} bytes of the bitstream are at the end of the buffer, in the wrong order.
`encoder_finish()` copies them behind `61 62`, the two literals. In the order the decoder will read
them, the bits are:

- `{{ch10.ab.s1.esccode}}`: the escape, as a token like this one is too rare for its own code
- `{{ch10.ab.s1.tokbits}}`: the token itself, {{ch10.ab.s1.tok}}
- `{{ch10.ab.s1.offbits}}`: offset 2
- `{{ch10.ab.s1.mlv.code}}` and `{{ch10.ab.s1.mlv.xbits}}`: the rest of the match length, which is too
  large for the token
@assert ab.b.bytes == ch10.ab.f1.moved + 1 and ab.b.pad == 8 - ch10.ab.f1.cnt1
@assert ch10.ab.s1.putbits + ch10.ab.s1.mlv.code + ch10.ab.s1.mlv.xbits == ab.b.bin

::: try Compress a page yourself
In the repository, save this as `ab.c` and build it, the tables from
`tools/gen-tables/gen-tables.sh seqlz_tables.c`, then
`gcc -O2 -Isrc -o ab ab.c src/seqlz_*.c seqlz_tables.c`:

```c
#include "seqlz.h"
#include <stdio.h>
#include <stdlib.h>

static struct seqlz_state st;
static u8 page[SEQLZ_BLOCK_SIZE], dst[2 * SEQLZ_BLOCK_SIZE];

int main(void)
{
	unsigned int i, len;

	for (i = 0; i < SEQLZ_BLOCK_SIZE; i++)
		page[i] = i & 1 ? 'b' : 'a';
	len = seqlz_compress_block(&st, page, dst, sizeof(dst), 1);
	for (i = 0; i < len; i++)
		printf("%02x ", dst[i]);
	printf("\n");
	return 0;
}
```
@program ch10-ab

It prints:

@output ch10-ab

With level 2 or 3 instead of 1 the result is the same: {{ab.lits}} literals are too few to save the
{{ch11.coded_min}} bytes coded literals must save at level 2, or the {{ch11.coded_min_own}} of level 3.
@assert ab.coded.len == ab.len == ab.l3.len
:::
@end

@intro 3
At level 3 the encoder has one more job. The [deltas](book:#ch-format--deltas) are made after the whole
page is matched, and for them level 3 needs to know where in the page each literal was. The literals
alone do not tell that, as they are packed together. So the encoder writes a short record for each
sequence: where it starts, how many literals it has, and which offset was used before.

These records need a place as well, and again there should be no additional memory. So now there are
three things in the output buffer. The code for that is in four blocks: [the fields](#b31), [the
check](#b168), [writing a record](#b187), and [where the records start](#b234).

## The file

@@ 1-14
The encoder is in a header for the same reason [the matcher](seqlz_match.h.html) is: it has to be
inlined into the matcher's loop. A function call for each sequence would cost more than most of the
things `encode_seq()` does.

## Both ends of dst

@@ 15-30
@anchor ch-encoder
@anchor ch-encoder--state
This is all the encoder has to remember between two sequences: the bits that are not written yet, the
two write positions, and the last offset.

`last` starts with 1. So a page that starts with a run of equal bytes can use the [repeat
offset](book:#ch-format--offsets) right away, without sending an offset.
@anim ends The buffer dst during a real page, from both ends, then turned around
@more {#ch-encoder--layout} The buffer, drawn, and what else was possible
<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 222" role="img" aria-label="While encoding, the literals grow from the front of dst after 2 bytes left for the u16, and the bitstream grows backwards from the end of dst; at the end the bitstream is copied, turned around, to right after the literals.">
  <text x="20" y="26" font-size="12">while encoding</text>
  <rect x="20" y="34" width="40" height="36" fill="none" stroke="currentColor" stroke-width="1" stroke-dasharray="4 3"/>
  <rect class="fill-sheet" x="60" y="34" width="240" height="36" stroke="currentColor" stroke-width="1"/>
  <rect x="300" y="34" width="170" height="36" fill="none" stroke="currentColor" stroke-width="1"/>
  <g class="mark"><rect class="fill-sheet" x="470" y="34" width="230" height="36" stroke="currentColor" stroke-width="1.5"/></g>
  <g font-size="12" text-anchor="middle">
    <text x="40" y="56">u16</text>
    <text x="180" y="56">literals, in order →</text>
    <text x="385" y="56">free, ≥ ll + 32</text>
  </g>
  <g class="mark" font-size="12" text-anchor="middle"><text x="585" y="56">← bitstream, byte 0 last</text></g>
  <g font-size="11">
    <text x="20" y="86">d</text>
    <text x="60" y="86" text-anchor="middle">d+2</text>
    <text x="300" y="86" text-anchor="middle">lit</text>
    <text x="470" y="86" text-anchor="middle">p</text>
    <text x="700" y="86" text-anchor="end">d+dst_cap</text>
  </g>
  <text x="20" y="136" font-size="12">after encoder_finish()</text>
  <g class="acc"><rect class="fill-sheet" x="20" y="144" width="40" height="36" stroke="currentColor" stroke-width="1.5"/></g>
  <rect class="fill-sheet" x="60" y="144" width="240" height="36" stroke="currentColor" stroke-width="1"/>
  <g class="mark"><rect class="fill-sheet" x="300" y="144" width="230" height="36" stroke="currentColor" stroke-width="1.5"/></g>
  <rect x="530" y="144" width="170" height="36" fill="none" stroke="currentColor" stroke-width="1" stroke-dasharray="4 3"/>
  <g font-size="12" text-anchor="middle">
    <g class="acc"><text x="40" y="166" font-size="10.5">n_lit</text></g>
    <text x="180" y="166">literals</text>
    <text x="615" y="166">not part of the page</text>
  </g>
  <g class="mark" font-size="12" text-anchor="middle"><text x="415" y="166">bitstream, byte 0 first →</text></g>
  <g font-size="11">
    <text x="20" y="196">d</text>
    <text x="300" y="196" text-anchor="middle">d+2+n_lit</text>
    <text x="530" y="196" text-anchor="middle">d+len</text>
  </g>
  <g class="mark" fill="none" stroke="currentColor" stroke-width="1.5">
    <path d="M 585 72 C 585 112, 430 104, 418 140"/>
    <polygon class="fill-mark" points="417,144 413,134 422,136"/>
  </g>
  <g class="mark" font-size="11"><text x="716" y="106" text-anchor="end">copied, byte order</text><text x="716" y="120" text-anchor="end">turned around</text></g>
</svg>
</div>
<figcaption>The buffer while encoding, and after encoder_finish(): the bitstream moves from the back to right after the literals.</figcaption>
</figure>

The first byte of the bitstream is the very last byte of the buffer, and it grows down from there. So it
is in reverse order, byte by byte, and has to be turned around when it is copied. That is cheap, [8
bytes at a time](#ch-encoder--reverse).

There were two other ways to do this:

- **Two passes.** First find all sequences, then write the literals, then the bits. It needs an array
  for the sequences, and it is [slower](#ch-matcher--emit).
- **Leave a gap.** seqlz had this first: the bitstream started after room for a full page of literals,
  and was moved down at the end. It works, but only with an output buffer of two pages. zram has that.
  zswap, another user of compression in the kernel, has only one page.

With both ends, any buffer works. If the two meet, the page does not fit, and the caller gets a 0
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#the-compressor-into-a-buffer-of-any-size-the-bitstream-from-the-back-the-same-bytes-in-zram-writes-2-faster-in-the-vm-kept)).
@end
@more {#ch-encoder--room-check} Why 32 bytes of room, and what this costs
The two ends must never overwrite each other. So before each sequence there has to be enough room for
the literals, and for everything that is written in excess. The copies write up to 16 bytes too many.
The flushes always store 8 bytes, even if only one of them is complete, so they reach up to 15 bytes
below the old position. That makes 31.

This is the worst case and not what the sequence really needs. The exact number is only known after the
bits are calculated, and a check then would be too late, or would have to undo something. So it can
happen that a page is rejected that would just have fit, by up to 31 bytes. This does not matter in
zram, where there is always enough room.
@assert ch10.ptr.min_dst - pointers.len < ch10.enc_room and ch10.slab.min_dst - slab.len < ch10.enc_room
@end
@more {#ch-encoder--two-pages} Can a page become larger than two pages?
Compression can make data larger. zram has a buffer of two pages, and it has no plan B if the compressor
fails: it logs an error. So it is important to know the worst case, and it is not enough to say "this is
unlikely".

What is the worst that can happen per byte of input? A sequence with a match covers at least 4 bytes,
and its token and offset have at most 31 bits. That is less than the 32 bits that the 4 bytes have
themselves. Longer sequences may have length values, but they also cover more bytes. So the bitstream is
never larger than the page. The same is true for the literals. Together this is less than two pages, and
it is still too pessimistic, as a byte cannot be a literal and in a match at the same time.

| | 4 KiB pages |
| --- | --- |
| bits at most, `SEQLZ_BLOCK_SIZE / 4 * 31` | ${{ch10.bound.seqs.tex}} \times 31 = {{ch10.bound.bits.tex}}$ |
| bytes of bitstream at most | {{ch10.bound.bytes|grp}} |
| the u16 + every byte a literal + that bitstream | $2 + {{ch10.bound.page.tex}} + {{ch10.bound.bytes.tex}} = {{ch10.bound.total.tex}}$ |
| two pages | {{ch10.bound.two|grp}} |
| left over, must be ≥ `ENC_ROOM` | {{ch10.bound.left}} |
@assert F("ch10.bound.left") >= ch10.enc_room

This holds without the records of level 3. With them a page may not fit, and then it is [matched again
without records](seqlz_compress.c.html#b35).
@end

@@ 31-36
There is a constant and a variable for nearly the same thing here. `with_rec`, the parameter of
`encode_seq()`, is a constant at each call. For levels 1 and 2 it is `false`, and the compiler removes
all the code for the records from their loop. The field `rec` is for level 3 only, and can change: it is
turned off when a page did not fit with its records.

@@ 37-50
The comment counts how far a sequence can write beyond what it needs. This is the price for not asking:
a copy of a fixed size and a store of a fixed size are fast, because they need no branch. But then
something has to make sure that there is room for the excess, and this is done once per sequence, for
everything.

@@ 51-88
A comment can say "7 + 31 + 20 = 58 bits, this fits". But if someone changes a table next year, nobody
will read it. So all these arguments are also `static_assert`s: if one is no longer true, it does not
compile. This had a reason, one of these comments had been wrong before.

`ENC_SHIFT()` removes a special case. Classes 1 to 5 send their offset, shifted by a few bits. Class 0
sends nothing. Instead of asking which one it is, it shifts the offset of class 0 so far that nothing is
left of it. Then the same code is right for all classes.
@more {#ch-encoder--asserts} What each `static_assert` says
- **The accumulator** has 64 bits. After a flush up to 7 are left in it. Then a token with its offset
  (31) and a length value (20) are added, that is 58. A second length value would not fit, so there is
  [a flush in between](#ch-encoder--flushes).
- **`ENC_ROOM`** covers the copies and flushes of one sequence: 16 bytes, and 58 bits which move the
  position by 7 bytes, and then a store of 8. That is 31.
- **Two pages** hold the header, a page of literals, the largest bitstream and `ENC_ROOM`: 8098 of the
  8192 bytes.
- **Class 0**: an offset has less than 15 bits, so shifted by 15 it is zero.
@assert F("ch10.bound.total") + ch10.enc_room == 8098 and F("ch10.bound.two") == 8192 and ch10.enc_room == 32
@end

## Bits

@@ 89-99
New bits come in at the bottom and push the older ones up. So the first bit that was put is always the
highest one. This is the order in which the [decoder reads them](#ch-compression--msb).

You will see `& 63U` at many shifts. In C a shift by 64 or more is undefined. Here it cannot happen, but
the kernel can be built with a sanitizer that checks each shift where the compiler cannot prove that.
With the mask it can, and the check is gone. On x86-64 and arm64 the mask costs nothing, because the
shift instruction does it anyway ([more](book:#ch-internal--masks)).

@@ 100-116
A length value has two parts, a Huffman code and some plain bits. They go into the accumulator together.
The code comes first, because the decoder needs it to know how many plain bits follow.
@more {#ch-encoder--put} Example: the match length in the page of `ab`
The match has {{ch10.ab.s1.ml}} bytes. The token can say "35 or more", and the rest,
{{ch10.ab.s1.mlv.v}}, is a length value. It is between 2048 and 4095, and this range has the symbol
{{ch10.ab.s1.mlv.sym}}. The other 11 bits say where in the range it is.
@assert ch10.ab.s1.mlv.v == 4059 and ch10.ab.s1.mlv.code == ml.code[23]

| | value |
| --- | --- |
| `extra & ((1U << 11) - 1U)` | {{ch10.ab.s1.mlv.v}} & 2047 = {{ch10.ab.s1.mlv.x}} = `{{ch10.ab.s1.mlv.xbits}}` |
| `(u64){{ch10.ab.s1.mlv.codehex}} << 11` | `{{ch10.ab.s1.mlv.shifted}}` |
| value put | <code>{{ch10.ab.s1.mlv.shifted}} &#124; {{ch10.ab.s1.mlv.x}}</code> = `{{ch10.ab.s1.mlv.put}}`, {{ch10.ab.s1.mlv.n}} bits: `{{ch10.ab.s1.mlv.bits}}` |

The top bit of {{ch10.ab.s1.mlv.v}} is not sent, as the symbol already says it.
@end

@@ 117-129
How do you write 13 bits to memory? The obvious way is a loop that writes each byte that is complete.
But the number of complete bytes is different each time, so the loop would be hard to predict.

So this always stores 8 bytes, no matter how many of them count. Then it moves the position by the
number of complete bytes. The rest was written as well, but is overwritten by the next flush. So it does
no harm either when there are no bits at all and it stores old ones. It is one store and no branch, for
any number of bits.
@anim accum The accumulator, put by put and flush by flush, for a real page
@more {#ch-encoder--flush} Example: a byte that is written twice
On [the page of pointers](#ch-matcher--back) the first sequence has {{ch10.ptr.s1.cnt}} bits,
`{{ch10.ptr.s1.code}}` for the token and `{{ch10.ptr.s1.offbits}}` for the offset. The flush writes
`{{ch10.ptr.f1.e1}}`, a complete byte, and `{{ch10.ptr.f1.e2}}`, which has 6 bits and two zeros. The
position moves by {{ch10.ptr.f1.moved}}, and the 6 bits stay in the accumulator.

The next sequence adds the bits `{{ch10.ptr.s2.code}}`. Now the flush writes `{{ch10.ptr.f2.e2}}` to
where `{{ch10.ptr.f1.e2}}` was. It has the same 6 bits at the top, and the first two of the new ones
instead of the zeros.
@assert ch10.ptr.s1.code + ch10.ptr.s1.offbits == "10101011" + "000001" and ch10.ptr.f2.e3 == "00" and ch10.ptr.s2.code == tok.code[49] and ch10.ptr.f1.cnt1 == 6 and ch10.ptr.f2.cnt1 == 2
@end

@@ 130-140
Both length values work the same way, with a table each. Lengths of literals and of matches have
different frequencies, so sharing one table would cost some bits.
[`seqlz_len_symbol()`](seqlz_internal.h.html#b57) splits the value into symbol and plain bits.

@@ 141-152
Only {{ch10.tok_codes}} of the {{const.TOKEN_SYMBOLS|grp}} tokens have their own code, the others need
[the escape](book:#ch-format--token). You would expect an `if` here. There is none: the table simply has
the finished bits for all tokens, also for the escaped ones, with the escape's code in front. This makes
the table larger, but there is one branch less for each sequence, and this branch was not needed for
anything but saving table space.
@more {#ch-encoder--codes} Example: token 10
A match of 4 bytes at the repeat offset after 10 literals is token 10. It has no code of its own:
@assert tok.len[10] == 0

| | value |
| --- | --- |
| the escape's entry, `enc[3072]` | `{{ch10.esc.entry}}`: length {{ch10.esc.len}}, code `{{ch10.esc.codehex}}` |
| token 10's entry, `enc[10]` | `{{ch10.esc10.enc}}`: length {{ch10.esc.len}} + 12, code <code>{{ch10.esc.codehex}} &lt;&lt; 12 &#124; 10</code> |
| `*len` | {{ch10.esc10.len}} |
| returned | `{{ch10.esc10.ret}}`: `{{ch10.esc10.bits}}` |

The entry was made when seqlz was built, in [`build_token()`](seqlz_codes.c.html#b58).
@end

## encode_seq(), one sequence

@@ 153-167
Everything here is inlined into the matcher, and the matcher exists twice: once for levels 1 and 2, and
once for level 3. In the copy for levels 1 and 2, `with_rec` is `false` and the first block is not
there.

`top` and `need` prepare the room check: what grows towards the bitstream, and by how much. For levels 1
and 2 this is simply the literals.

@@ 168-176
With records there are three things in the buffer, literals, records, bitstream. Do we need two checks?
No. The records start behind the place that a whole page of literals would need, so the literals can
never reach them. Only the records and the bitstream can meet.
@more {#ch-encoder--rec-when} When there is no record
A sequence without literals gets no record, as there is nothing to make deltas of. And a page that did
not fit with its records is written again, with `e->rec` turned off.
@end

@@ 177-186
What happens if the page does not fit? The matcher is in the middle of its loop, and telling it to stop
would need a check of a return value for each sequence, for something that hardly ever happens. So it is
not told. The encoder sets the position so that this check will fail for all the following sequences
too, and nothing more is written. The matcher goes on to the end of the page for nothing, and
`encoder_finish()` then returns 0.
@more {#ch-encoder--emit} Why the comparison must be signed
After a failed check, `p` is moved to `lit`. With records `top` is above that, so `p - top` is negative.
If the comparison were unsigned, this would be a huge number, the check would say that there is plenty
of room, and the encoder would write over its own data.

The first version had exactly this bug. Two pages out of a phone sample could not be decompressed any
more, and the test that compresses into buffers of any size failed
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3s-records-behind-the-literals-not-between-them-level-3-writes-42-faster-on-the-mi-9ts-a76-and-20-on-its-a55-002-bytes-per-page-more-kept)).
@end

@@ 187-196
A record is what level 3 needs to compute the delta of each literal: where it was in the page, how many
there are, and the offset of the sequence before. All of this is known here, and would be lost
afterwards. The literals of all the sequences are written one after the other, without gaps.
@more {#ch-encoder--record-bytes} Example: the first two records of the page of pointers
| record | bytes | `pos` | `ll` | `last` |
| --- | --- | --- | --- | --- |
| 0 | `{{delta.ptr.rec.0.hex}}` | {{delta.ptr.rec.0.pos}} | {{delta.ptr.rec.0.ll}} | {{delta.ptr.rec.0.last}} |
| 1 | `{{delta.ptr.rec.1.hex}}` | {{delta.ptr.rec.1.pos}} | {{delta.ptr.rec.1.ll}} | {{delta.ptr.rec.1.last}} |

The first sequence has the first pointer and one byte of the second as literals, and a match of 7 bytes.
So the second one starts at {{delta.ptr.rec.1.pos}}, and the offset before it was 8. Its only literal is
the low byte of a pointer, and the byte 8 before it is the low byte of the pointer before.
@assert delta.ptr.rec[0].pos == 0 and delta.ptr.rec[0].last == 1 and delta.ptr.rec[1].pos == delta.ptr.rec[0].ll + 7 and delta.ptr.rec[1].last == 8
@end

@@ 197-212
The first 16 bytes are copied without asking how many there are, even if there are none. Most sequences
have only a few literals, so this one copy is all that is needed, and there is no branch that could be
mispredicted. What was copied too much is overwritten by the next sequence ([wild
copy](book:#ch-cpu--wild-copy)).

The last loop is only for the end of the page. There a copy of 16 bytes would read over the end of the
input.

@@ 213-233
Now the bits. Three small steps make the token: find the class of the offset, put class and lengths into
one number, look up its code. Then code and offset go into the accumulator together.

The two `if`s are for lengths that do not fit into the token. This is the case for about one sequence in
ten, and then a branch is the right thing.

The order at the end matters: `e->last` changes only after the class was computed with the old one.
@more {#ch-encoder--seq176} Example: one sequence, line by line
This is a sequence from the text in [chapter 5](#ch-trace)'s page. It has everything: a new offset, a
token with its own code, and a length value for the literals.
@assert ch10.slab.s176.tlen == 8 and ch10.slab.s176.raw == 12 and ch10.slab.s176.llv.len == 3 and ch10.slab.s176.llv.extra == 4 and ch10.slab.s176.escaped == 0 and ch10.slab.s176.ll >= 15 and ch10.slab.s176.mlf < 31 and ch10.slab.s176.seqbits == ch10.slab.s176.code + ch10.slab.s176.offbits + ch10.slab.s176.llv.code + ch10.slab.s176.llv.xbits

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 340" role="img" aria-label="Sequence 176 of chapter {{chapter:ch-trace}}'s page through encode_seq(): its offset class, its token, the token's code, the offset bits, the ll value, and the 27 bits they make" font-size="12">
  <text x="10" y="16" font-weight="bold">sequence 176 of chapter {{chapter:ch-trace}}'s page: ll = {{ch10.slab.s176.ll}}, ml = {{ch10.slab.s176.ml}}, off = {{ch10.slab.s176.off}}, e-&gt;last = {{ch10.slab.s176.last}}</text>
  <text x="10" y="48" class="mut" font-size="11">1</text>
  <text x="28" y="48">seqlz_off_class({{ch10.slab.s176.off}}, {{ch10.slab.s176.last}}, &amp;raw_bits)</text>
  <text x="408" y="48"><tspan class="acc" font-weight="bold">class {{ch10.slab.s176.cls}}</tspan>, raw_bits = <tspan class="mark" font-weight="bold">{{ch10.slab.s176.raw}}</tspan></text>
  <text x="10" y="74" class="mut" font-size="11">2</text>
  <text x="28" y="74">seqlz_token({{ch10.slab.s176.ll}}, {{ch10.slab.s176.ml}}, {{ch10.slab.s176.cls}})</text>
  <text x="408" y="74">{{ch10.slab.s176.llf}} + 16 * {{ch10.slab.s176.mlf}} + 512 * {{ch10.slab.s176.cls}} = <tspan font-weight="bold">{{ch10.slab.s176.tok}}</tspan></text>
  <text x="10" y="100" class="mut" font-size="11">3</text>
  <text x="28" y="100">token_code({{ch10.slab.s176.tok}}, &amp;tlen)</text>
  <text x="408" y="100">token.enc[{{ch10.slab.s176.tok}}]: code <tspan class="acc" font-weight="bold">{{ch10.slab.s176.code}}</tspan>, tlen = {{ch10.slab.s176.tlen}}</text>
  <text x="10" y="126" class="mut" font-size="11">4</text>
  <text x="28" y="126">enc_put(e, code &lt;&lt; {{ch10.slab.s176.raw}} | ({{ch10.slab.s176.off}} &gt;&gt; {{ch10.slab.s176.shift}}), {{ch10.slab.s176.tlen}} + {{ch10.slab.s176.raw}})</text>
  <text x="408" y="126">{{ch10.slab.s176.putn}} bits: offset bits <tspan class="mark" font-weight="bold">{{ch10.slab.s176.offbits}}</tspan></text>
  <text x="10" y="152" class="mut" font-size="11">5</text>
  <text x="28" y="152">ll &gt;= 15: put_len_value(e, &amp;seqlz_tables.ll, {{ch10.slab.s176.llv.v}})</text>
  <text x="408" y="152">symbol {{ch10.slab.s176.llv.sym}}: code <tspan font-weight="bold">{{ch10.slab.s176.llv.code}}</tspan>, extra <tspan class="mut" font-weight="bold">{{ch10.slab.s176.llv.xbits}}</tspan></text>
  <text x="10" y="178" class="mut" font-size="11">6</text>
  <text x="28" y="178">enc_flush(e)</text>
  <text x="408" y="178">the whole bytes of acc go below p</text>
  <text x="10" y="204" class="mut" font-size="11">7</text>
  <text x="28" y="204">ml - 4 = {{ch10.slab.s176.ml4}}, below 31: no ml value</text>
  <text x="408" y="204">enc_flush(e), then e-&gt;last = {{ch10.slab.s176.off}}</text>
  <line x1="396" y1="32" x2="396" y2="214" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <text x="10" y="244" font-weight="bold">the {{ch10.slab.s176.nbits}} bits of the sequence, in the order the decoder reads them</text>
  <g class="acc"><rect x="28" y="258" width="176" height="28" class="fill-acc" fill-opacity="0.3" stroke="currentColor"/></g>
  <text x="35" y="277" textLength="162" lengthAdjust="spacing" font-weight="bold" font-size="13">{{ch10.slab.s176.code}}</text>
  <text x="116.0" y="304" text-anchor="middle" font-size="11">token {{ch10.slab.s176.tok}}</text>
  <g class="mark"><rect x="204" y="258" width="264" height="28" class="fill-mark" fill-opacity="0.3" stroke="currentColor"/></g>
  <text x="211" y="277" textLength="250" lengthAdjust="spacing" font-weight="bold" font-size="13">{{ch10.slab.s176.offbits}}</text>
  <text x="336.0" y="304" text-anchor="middle" font-size="11">offset {{ch10.slab.s176.off}}</text>
  <g><rect x="468" y="258" width="66" height="28" class="fill-sheet" stroke="currentColor"/></g>
  <text x="475" y="277" textLength="52" lengthAdjust="spacing" font-weight="bold" font-size="13">{{ch10.slab.s176.llv.code}}</text>
  <text x="501.0" y="304" text-anchor="middle" font-size="11">symbol {{ch10.slab.s176.llv.sym}}</text>
  <g class="mut"><rect x="534" y="258" width="88" height="28" class="fill-paper" stroke="currentColor"/></g>
  <text x="541" y="277" textLength="74" lengthAdjust="spacing" font-weight="bold" font-size="13">{{ch10.slab.s176.llv.xbits}}</text>
  <text x="578.0" y="304" text-anchor="middle" font-size="11">low {{ch10.slab.s176.llv.extra}} of {{ch10.slab.s176.llv.v}}</text>
  <text x="116.0" y="320" text-anchor="middle" font-size="11" class="mut">{{ch10.slab.s176.tlen}} bits</text>
  <text x="336.0" y="320" text-anchor="middle" font-size="11" class="mut">{{ch10.slab.s176.raw}} bits</text>
  <text x="545.0" y="320" text-anchor="middle" font-size="11" class="mut">the ll value, {{ch10.slab.s176.llv.n}} bits</text>
</svg>
</div>
<figcaption>Sequence 176 of chapter {{chapter:ch-trace}}'s page through <code>encode_seq()</code>, from its <code>ll</code>, <code>ml</code> and offset to the bits that go into <code>acc</code>, from the real encoder's helpers.</figcaption>
</figure>
@end
@more {#ch-encoder--one-put} One put for token and offset
Each `enc_put()` depends on the one before, since they all shift the same accumulator. So it is better
to combine token and offset first, which the CPU can do on the side, and to shift the accumulator only
once. For this to be possible, the bits of the offset must be clean: a single bit too many would change
the token's code. This is what `ENC_SHIFT()` is for.

In [the page of `ab`](#ch-encoder--example), the offset 2 has class {{ch10.ab.s1.cls}} with
{{ch10.ab.s1.raw}} bit, so `{{ch10.ab.s1.codehex}} << {{ch10.ab.s1.raw}} | ({{ch10.ab.s1.off}} >> 1)` is
`{{ch10.ab.s1.put}}`, {{ch10.ab.s1.putn}} bits.
@assert ch10.ab.s1.ll == 2 and ch10.ab.s1.cls == 1 and ch10.ab.s1.raw == 1 and ch10.ab.s1.tok == 2 + 16 * 31 + 512
@assert ch10.ab.s1.off >> 1 == int(ch10.ab.s1.offbits, 2)
@end
@more {#ch-encoder--flushes} Why there are two flushes
A flush for each value would always be safe, and slow. So how many bits can be in the accumulator?

| put | `cnt` before at most | bits at most | `cnt` after at most |
| --- | --- | --- | --- |
| token and offset | 7 | 31 | 38 |
| `ll` value | 38 | 20 | 58, then a flush leaves 7 |
| `ml` value | 38 | 20 | 58 |

Without the first flush, a sequence with two length values could have 78 bits, and the first ones would
be lost at the top.
@end

## Start and finish

@@ 234-245
The start of the records is fixed: behind the most literals a page can have. This wastes the room
between the literals and the records, and there is a lot of it on most pages. But in zram's buffer of
two pages it does not matter, and it means that only one check is needed.

The records and the bitstream share what is left, {{delta.rec_room|grp}} bytes. For a page with very
many short sequences this may not be enough. Then level 3 goes without deltas.
@more {#ch-encoder--rec-at} Why they are not next to their literals
Before, each record was written right before the literals it belongs to. This needs no extra place, and
looks natural. But then the literals are not in one piece, and must be moved together at the end, also
on all the pages that get no deltas. This was most of the work.

Now nothing has to be moved. Level 3 writes 4% faster on the phone, and a few pages in 20 000 do not get
their deltas because of the room
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3s-records-behind-the-literals-not-between-them-level-3-writes-42-faster-on-the-mi-9ts-a76-and-20-on-its-a55-002-bytes-per-page-more-kept)).
@end

@@ 246-255
@anchor ch-encoder--init
`p` starts at the end of the buffer and `lit` 2 bytes after its start. In these 2 bytes comes the number
of literals, when it is known. All fields that are not named are zero, and so `rec` is off until level 3
turns it on.

@@ 256-281
`p == lit` can only come from [a failed check](#b177), as a good one always leaves some room between the
two.

Then the last byte. It may have only a few bits, and you would expect that they have to be written now.
But the last flush always stores 8 bytes, so this byte is already there, with zeros in the unused bits.
It only has to be counted. The decoder checks these zeros later ([why](#ch-format--validity)).
@more {#ch-encoder--finish} The number of literals
It is the first thing in the page and the last one that is written. For [the page of
pointers](#ch-matcher--back) with its {{pointers.lits}} literals it is `{{ch10.ptr.u16}}`. The top bit
is 0, which means that the literals are raw. If level 2 or 3 codes them, it writes this number again.
@end

@@ 282-307
The bitstream is copied to its place and turned around. This is easy as long as source and destination
do not overlap. They only do when the page nearly fills the buffer.

With an overlap, the copy would overwrite bytes that it still has to read. So it is done in two steps
there: first turn the bytes around where they are, then move them. It is slower, but it is right, and in
zram, with its buffer of two pages, it never happens.
@more {#ch-encoder--reverse} 8 bytes turned around with 3 instructions
Load 8 bytes as little endian, and the byte with the highest address is at the top of the number. Store
the number as big endian, and the top byte gets the lowest address. So the 8 bytes are now in reverse
order. The CPU has an instruction for that, and no loop is needed.

The last 8 bytes in the buffer of [the page of pointers](#ch-matcher--back) are `{{ch10.ptr.last8}}`.
They are written as `{{ch10.ptr.head8}}`, and this is how its bitstream starts.
@assert ch10.slab.min_dst - slab.len < slab.b.bytes
@end
