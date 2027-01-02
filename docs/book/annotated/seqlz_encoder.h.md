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

1. [`encoder_init()`](#b195) starts a page.
2. The matcher calls [`encode_seq()`](#b130) for each sequence. It copies the literals, and collects the
   bits with [`enc_put()`](#b47) and [`enc_flush()`](#b58).
3. [`encoder_finish()`](#b232) gets the literals coded, and moves the bitstream behind them.
@more {#ch-encoder--example} A complete example: the page of `ab`, bit by bit
[Chapter 4](#ch-format--example) shows the {{ab.len}} bytes `{{ab.hex}}`, which are a whole page of
`abab...`. Here you can see how they are made.

The matcher finds just one match: {{ch10.ab.s1.ll}} literals, and then {{ch10.ab.s1.ml}} bytes with
offset {{ch10.ab.s1.off}}, up to the end of the page.
@assert ab.seqs == 2 and ab.lits == ch10.ab.s1.ll == 2 and ch10.ab.s1.ml == 4094

| step | what happens | `acc` after | `cnt` |
| --- | --- | --- | --- |
| literals | 16 bytes `abab...` copied to `dst + 2`, `lit` moves on by 2 | | 0 |
| token and offset | token {{ch10.ab.s1.tok}} has no code: the escape's code `{{ch10.ab.s1.esccode}}` and the token's 12 bits `{{ch10.ab.s1.tokbits}}`, then the offset `{{ch10.ab.s1.offbits}}` | `{{ch10.ab.s1.acc}}` | {{ch10.ab.s1.cnt}} |
| `ml` value | code `{{ch10.ab.s1.mlv.code}}`, extra `{{ch10.ab.s1.mlv.xbits}}` | `{{ch10.ab.s1.mlv.acc}}` | {{ch10.ab.s1.mlv.cnt}} |
| flush | `{{ch10.ab.f1.word}}` stored at `end - 8`: `{{ch10.ab.f1.stored}}`; `p` = `end - {{ch10.ab.f1.p}}` | | {{ch10.ab.f1.cnt1}} |
| last sequence | 0 literals, no bits | | {{ch10.ab.f1.cnt1}} |
| finish | the 2 literals stay raw; the byte below `p` is the last of the bitstream, which has {{ab.b.bytes}} bytes | | |

At the end the {{ab.b.bytes}} bytes of the bitstream are at the end of the buffer, in the wrong order.
`encoder_finish()` copies them behind `61 62`, the two literals. In the order the decoder will read
them, the bits are:

- `{{ch10.ab.s1.esccode}}`: the escape, as a token like this one is too rare for its own code
- `{{ch10.ab.s1.tokbits}}`: the token itself, {{ch10.ab.s1.tok}}
- `{{ch10.ab.s1.offbits}}`: offset 2
- `{{ch10.ab.s1.mlv.code}}` and `{{ch10.ab.s1.mlv.xbits}}`: the rest of the match length, which is too
  large for the token
@assert ab.b.bytes == ch10.ab.f1.moved + 1 and ab.b.pad == 8 - ch10.ab.f1.cnt1 and ab.coded.on == 0 and ab.coded.len == ab.len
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
static u8 page[SEQLZ_BLOCK_SIZE], dst[SEQLZ_COMPRESS_BOUND];

int main(void)
{
	unsigned int i, len;

	for (i = 0; i < SEQLZ_BLOCK_SIZE; i++)
		page[i] = i & 1 ? 'b' : 'a';
	len = seqlz_compress(page, dst, &st);
	for (i = 0; i < len; i++)
		printf("%02x ", dst[i]);
	printf("\n");
	return 0;
}
```
@program ch10-ab

It prints:

@output ch10-ab
:::
@end

## Both ends of dst

@@ 1-15
The encoder is in a header for the same reason [the matcher](seqlz_match.h.html) is: it has to be
inlined into the matcher's loop. A function call for each sequence would cost more than most of the
things `encode_seq()` does.

@@ 16-36
@anchor ch-encoder
@anchor ch-encoder--state
This is all the encoder has to remember between two sequences: the bits that are not written yet, the
two write positions, and the last offset.

There is a third thing in the buffer, between the two ends. The literals may be stored as
[deltas](book:#ch-format--deltas), and for each delta one needs the other byte as well. These are
collected [while the literals are copied](#ch-encoder--refs).
@anim ends The buffer dst during a real page, from both ends, then turned around
@more {#ch-encoder--layout} The buffer, drawn, and what else was possible
<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 222" role="img" aria-label="While encoding, the literals grow from the front of dst after 2 bytes left for the u16, the bytes that their deltas are to grow at a fixed distance behind them, and the bitstream grows backwards from the end of dst; at the end the literals are coded and the bitstream is copied, turned around, to right after them.">
  <text x="20" y="26" font-size="12">while encoding</text>
  <rect x="20" y="34" width="40" height="36" fill="none" stroke="currentColor" stroke-width="1" stroke-dasharray="4 3"/>
  <rect class="fill-sheet" x="60" y="34" width="140" height="36" stroke="currentColor" stroke-width="1"/>
  <rect x="200" y="34" width="120" height="36" fill="none" stroke="currentColor" stroke-width="1"/>
  <g class="acc"><rect class="fill-sheet" x="320" y="34" width="140" height="36" stroke="currentColor" stroke-width="1"/></g>
  <rect x="460" y="34" width="60" height="36" fill="none" stroke="currentColor" stroke-width="1"/>
  <g class="mark"><rect class="fill-sheet" x="520" y="34" width="180" height="36" stroke="currentColor" stroke-width="1.5"/></g>
  <g font-size="12" text-anchor="middle">
    <text x="40" y="56">u16</text>
    <text x="130" y="56">literals →</text>
    <text x="260" y="56">free</text>
    <text x="490" y="56">free</text>
  </g>
  <g class="acc" font-size="12" text-anchor="middle"><text x="390" y="56">for the deltas →</text></g>
  <g class="mark" font-size="12" text-anchor="middle"><text x="610" y="56">← bitstream</text></g>
  <g font-size="11">
    <text x="20" y="86">dst</text>
    <text x="60" y="86" text-anchor="middle">+2</text>
    <text x="200" y="86" text-anchor="middle">lit</text>
    <text x="320" y="86" text-anchor="middle">+2 + {{ch10.ref_at}}</text>
    <text x="460" y="86" text-anchor="middle">lit + {{ch10.ref_at}}</text>
    <text x="520" y="86" text-anchor="middle">p</text>
    <text x="700" y="86" text-anchor="end">dst + {{ch10.dst}}</text>
  </g>
  <text x="20" y="136" font-size="12">after encoder_finish()</text>
  <rect class="fill-sheet" x="20" y="144" width="160" height="36" stroke="currentColor" stroke-width="1"/>
  <g class="mark"><rect class="fill-sheet" x="180" y="144" width="180" height="36" stroke="currentColor" stroke-width="1.5"/></g>
  <rect x="360" y="144" width="340" height="36" fill="none" stroke="currentColor" stroke-width="1" stroke-dasharray="4 3"/>
  <g font-size="12" text-anchor="middle">
    <text x="100" y="166">header, literals</text>
    <text x="530" y="166">not part of the page</text>
  </g>
  <g class="mark" font-size="12" text-anchor="middle"><text x="270" y="166">bitstream →</text></g>
  <g font-size="11">
    <text x="20" y="196">dst</text>
    <text x="180" y="196" text-anchor="middle">out</text>
  </g>
  <g class="mark" fill="none" stroke="currentColor" stroke-width="1.5">
    <path d="M 610 92 C 610 124, 300 100, 273 140"/>
    <polygon class="fill-mark" points="271,144 268,134 278,136"/>
  </g>
  <g class="mark" font-size="11"><text x="716" y="110" text-anchor="end">copied, byte order</text><text x="716" y="124" text-anchor="end">turned around</text></g>
</svg>
</div>
<figcaption>The buffer while encoding, and after encoder_finish(), not to scale: the bitstream moves from the back to right after the literals.</figcaption>
</figure>

The first byte of the bitstream is the very last byte of the buffer, and it grows down from there. So it
is in reverse order, byte by byte, and has to be turned around when it is copied. That is cheap, [8
bytes at a time](#ch-encoder--reverse).

There were two other ways to do this:

- **Two passes.** First find all sequences, then write the literals, then the bits. It needs an array
  for the sequences, and it is [slower](#ch-matcher--emit).
- **Leave a gap.** The bitstream starts after room for a full page of literals. With the bytes for the deltas this would need three pages. But a page that has lots of literals has
  few bits, and the other way round. From both ends they can share the room.
@end

## Bits

@@ 37-46
Bits can't be written to memory one by one. So they are collected in a register first, and written when
there are enough of them.

A comment can say "7 + 31 + 21 = 59 bits, this fits". But if someone changes a table next year, nobody
will read it. So all these arguments are also `static_assert`s: if one is no longer true, it does not
compile.
@more {#ch-encoder--flushes} When a sequence needs two flushes
A flush for each value would always be safe, and slow. So how many bits can be in the accumulator?

| put | `cnt` before at most | bits at most | `cnt` after at most |
| --- | --- | --- | --- |
| token and offset | 7 | {{ch06.SEQ_BITS}} | 38 |
| `ll` value | 38 | {{ch06.LEN_VALUE_BITS}} | 59, then a flush leaves 7 |
| `ml` value | 38 | {{ch06.LEN_VALUE_BITS}} | 59 |
@assert 7 + ch06.SEQ_BITS == 38 and 38 + ch06.LEN_VALUE_BITS == 59

With only one flush at the end, a sequence with two length values could have 80 bits, and the first ones
would be lost at the top. So there is one after the `ll` value. Most sequences have none, and need a
single flush.
@end

@@ 47-57
New bits come in at the bottom and push the older ones up. So the first bit that was put is always the
highest one. This is the order in which the [decoder reads them](#ch-compression--msb).

You will see `& 63U` at many shifts. In C a shift by 64 or more is undefined. Here it cannot happen, but
the kernel can be built with a sanitizer that checks each shift where the compiler cannot prove that.
With the mask it can, and the check is gone. On x86-64 and arm64 the mask costs nothing, because the
shift instruction does it anyway ([more](book:#ch-internal--masks)).

@@ 58-70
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
`{{ch10.ptr.f1.e1}}`, a complete byte, and `{{ch10.ptr.f1.e2}}`, which has the other 7 bits and a zero.
The position moves by {{ch10.ptr.f1.moved}}, and the 7 bits stay in the accumulator.

The next sequence adds the bits `{{ch10.ptr.s2.code}}`. Now the flush writes `{{ch10.ptr.f2.e2}}` to
where `{{ch10.ptr.f1.e2}}` was. It has the same 7 bits at the top, and below them the first of the new
ones. Here this is a 0 too, so the byte doesn't change. Now it is complete, and the position moves on.
@assert ch10.ptr.s1.code + ch10.ptr.s1.offbits == "11001010" + "1100001" and ch10.ptr.f2.e2 == ch10.ptr.f1.e2 and ch10.ptr.s2.code == tok.code[49] and ch10.ptr.f1.cnt1 == 7 and ch10.ptr.f2.cnt1 == 2 and ch10.ptr.f2.moved == 1
@end

@@ 71-77
Only {{ch10.tok_codes}} of the {{const.TOKEN_SYMBOLS|grp}} tokens have their own code, the others need
[the escape](book:#ch-format--token). You would expect an `if` for that somewhere. There is none: the
table simply has the finished bits for all tokens, also for the escaped ones, with the escape's code in
front. This makes the table larger, but there is one branch less for each sequence.
@more {#ch-encoder--codes} Example: token 10
A match of 4 bytes at the repeat offset after 10 literals is token 10. It has no code of its own:
@assert tok.len[10] == 0

| | value |
| --- | --- |
| the escape's entry, `token[3072]` | `{{ch10.esc.entry}}`: length {{ch10.esc.len}}, code `{{ch10.esc.codehex}}` |
| token 10's entry, `token[10]` | `{{ch10.esc10.enc}}`: length {{ch10.esc.len}} + 12, code <code>{{ch10.esc.codehex}} &lt;&lt; 12 &#124; 10</code> |
| `*len` | {{ch10.esc10.len}} |
| returned | `{{ch10.esc10.ret}}`: `{{ch10.esc10.bits}}` |

The entry was made when seqlz was built, in [`build_token()`](seqlz_codes.c.html).
@end

@@ 78-90
A length value has two parts, a Huffman code and some plain bits. They go into the accumulator together.
The code comes first, because the decoder needs it to know how many plain bits follow.
[`seqlz_len_symbol()`](seqlz_internal.h.html) splits the value into the two.

Lengths of literals and of matches have different frequencies, so a table for each would save some bits.
But it is next to nothing, and the decoder would have one more table to get into the cache
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)).
@more {#ch-encoder--put} Example: the match length in the page of `ab`
The match has {{ch10.ab.s1.ml}} bytes. The token can say "35 or more", and the rest,
{{ch10.ab.s1.mlv.v}}, is a length value. It is between 2048 and 4095, and this range has the symbol
{{ch10.ab.s1.mlv.sym}}. The other 11 bits say where in the range it is.
@assert ch10.ab.s1.mlv.v == 4059 and ch10.ab.s1.mlv.code == val.code[23] and ch10.ab.s1.mlv.extra == 11

| | value |
| --- | --- |
| `v & ((1U << 11) - 1U)` | {{ch10.ab.s1.mlv.v}} & 2047 = {{ch10.ab.s1.mlv.x}} = `{{ch10.ab.s1.mlv.xbits}}` |
| `(u64){{ch10.ab.s1.mlv.codehex}} << 11` | `{{ch10.ab.s1.mlv.shifted}}` |
| value put | <code>{{ch10.ab.s1.mlv.shifted}} &#124; {{ch10.ab.s1.mlv.x}}</code> = `{{ch10.ab.s1.mlv.put}}`, {{ch10.ab.s1.mlv.n}} bits: `{{ch10.ab.s1.mlv.bits}}` |

The top bit of {{ch10.ab.s1.mlv.v}} is not sent, as the symbol already says it.
@end

@@ 91-103
This table removes a special case. Classes 1 to 5 send their offset, shifted by a few bits. Class 0
sends nothing. Instead of asking which one it is, the offset of class 0 is shifted so far that nothing
is left of it. Then the same code is right for all classes.

## Why there is always room

@@ 104-110
@anchor ch-encoder--records
This is where the bytes for the deltas are, always the same distance behind their literal. So no second
position has to be updated, `lit` is enough for both.

@@ 111-129
@anchor ch-encoder--room-check
Nowhere in this file is a check if there is still room. That's only possible because somebody has
calculated that there always is. The comment has the numbers, and the two `static_assert`s make sure that
they stay right.

Why not simply check? It would be one more branch per sequence, in the hottest loop, for something that
can't happen. And what should it do then? The matcher is in the middle of a page, and zram has no plan B
when a compressor fails.
@more {#ch-encoder--two-pages} The worst page there can be
Compression can make data larger, so it is not enough to say "this is unlikely". What is the most that
the literals and the bitstream can have together?

A byte of the page is a literal, or it is in a match. As a literal it takes a byte. So the question is
only if a sequence can need more bits than its match has:

| sequence | bits of the match in the page | bits it can need |
| --- | --- | --- |
| a match of 4 bytes | 32 | {{ch06.SEQ_BITS}}, token and offset |
| the same after 15 literals | 32 | 31 and 8 for the length value: 7 more than the match |
| the same after 31 literals | 32 | 31, 8 and 4 extra bits: 11 more than the match |
| longer matches | 8 more per byte | at most 21 for the length value, but only from 35 bytes on |
@assert ch06.SEQ_BITS == 31 and ch06.VALUE_BITS == 8 and ch06.LEN_VALUE_BITS == 21 and ch06.LL_CAP == 15

The lines in the middle are easy to overlook. "The bitstream is never longer than the matches" sounds
right, but it's wrong ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).

The worst is the second line, again and again. It is 19 bytes of the page, which fits 215 times, and 7
bits each time. All together that's {{ch10.excess}} bytes, and this is `ENC_EXCESS`.
@assert ch10.excess == 4096 // 19 * 7 // 8 + 1 and 4096 // 19 == 215

Now everything can be added up: 2 bytes for the header, {{ch10.ref_at|grp}} to the bytes for the deltas,
a page and {{ch10.excess}} bytes for literals and bits, and 32 for what is [written too
much](#ch-encoder--excess). These are {{ch10.dst_used|grp}} bytes, and `dst` has {{ch10.dst|grp}}.
@assert ch10.dst_used == 2 + ch10.ref_at + 4096 + ch10.excess + 32 and ch10.dst_used < ch10.dst
@end
@more {#ch-encoder--excess} Why 32 bytes more
A copy of a fixed size and a store of a fixed size are fast, because they need no branch. But they write
too much, and there has to be room for it. The copies write up to 16 bytes past the literals. The
flushes always store 8 bytes, even if only one of them is complete. Together with the up to 7 complete
ones that's 15 bytes below the old position.
@end

## encode_seq(), one sequence

@@ 130-142
@anchor ch-encoder--emit
The distance of the deltas depends only on the offset of the sequence before, so it's the same for all
literals of this one. The decoder will [calculate it the same way](#ch-literals-dec--undelta).

@@ 143-169
The first 16 bytes are copied without asking how many there are, even if there are none. Most sequences
have only a few literals, so this one copy is all that is needed, and there is no branch that could be
mispredicted. What was copied too much is overwritten by the next sequence ([wild
copy](book:#ch-cpu--wild-copy)).

Then the same for the bytes that the deltas are to. When the sequence starts in the first 8 bytes of the
page, some of these bytes would be before the page. So its first 16 are 0 instead. A XOR with 0 changes
nothing, so no other code here has to know about this case.

The last loop is only for the end of the page. There a copy of 16 bytes would read over the end of the
input.
@more {#ch-encoder--refs} Why it copies the other bytes, and does not write the deltas
If a page gets deltas or not is decided at the end, when all its literals are known. Until then both are
possible. One could do it like this:

- **Write literals and deltas.** Each page then pays for the XOR, also those that don't use it.
- **Remember where each literal was**, and make the deltas at the end. That's a small record per
  sequence, and then a second loop over all the sequences, where most have only one or two literals.
  This loop was most of the work.
- **Copy the bytes that are needed**, side by side with the literals. This is one more load and store
  per sequence, and no branch. If there are deltas in the end, it is [a simple
  loop](seqlz_compress_literals.c.html#b240) over two arrays. If not, they are forgotten.

The second one was tried as well. On a PC it cost more time than the deltas are worth there, and with the
third one this is nearly gone ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).
@end
@more {#ch-encoder--builtin} Why `__builtin_memset()`
For 16 bytes `memset()` is a single store, and compilers know that. But the kernel of the test phone is
built with `-fno-builtin`. There a `memset()` is a real function call. It happens only at the start
of a page, so this can't matter?

It does, writes are about 3% faster without the call. When there is a call in a loop, the compiler has to keep
all variables in places where the call doesn't destroy them, also for the rounds without a call
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)).
@end

@@ 170-194
Now the bits. Three small steps make the token: find the class of the offset, put class and lengths into
one number, look up its code. Then code and offset go into the accumulator together.

The two `if`s are for lengths that do not fit into the token. Only a few sequences have them, and then a
branch is the right thing.

The order at the end matters: `e->last` changes only after the class was computed with the old one.
@more {#ch-encoder--seq124} Example: one sequence, line by line
This is a sequence from the text in [chapter 5](#ch-trace)'s page. It has everything: a new offset, a
token with its own code, and a length value for the literals.
@assert ch10.slab.s124.tlen == 8 and ch10.slab.s124.raw == 12 and ch10.slab.s124.llv.len == 3 and ch10.slab.s124.llv.extra == 4 and ch10.slab.s124.escaped == 0 and ch10.slab.s124.ll >= 15 and ch10.slab.s124.mlf < 31 and ch10.slab.s124.seqbits == ch10.slab.s124.code + ch10.slab.s124.offbits + ch10.slab.s124.llv.code + ch10.slab.s124.llv.xbits

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 340" role="img" aria-label="Sequence 124 of chapter {{chapter:ch-trace}}'s page through encode_seq(): its offset class, its token, the token's code, the offset bits, the ll value, and the 27 bits they make" font-size="12">
  <text x="10" y="16" font-weight="bold">sequence 124 of chapter {{chapter:ch-trace}}'s page: ll = {{ch10.slab.s124.ll}}, ml = {{ch10.slab.s124.ml}}, off = {{ch10.slab.s124.off}}, e-&gt;last = {{ch10.slab.s124.last}}</text>
  <text x="10" y="48" class="mut" font-size="11">1</text>
  <text x="28" y="48">seqlz_off_class({{ch10.slab.s124.off}}, {{ch10.slab.s124.last}})</text>
  <text x="408" y="48"><tspan class="acc" font-weight="bold">class {{ch10.slab.s124.cls}}</tspan>, raw_bits = <tspan class="mark" font-weight="bold">{{ch10.slab.s124.raw}}</tspan></text>
  <text x="10" y="74" class="mut" font-size="11">2</text>
  <text x="28" y="74">seqlz_token({{ch10.slab.s124.ll}}, {{ch10.slab.s124.ml}}, {{ch10.slab.s124.cls}})</text>
  <text x="408" y="74">{{ch10.slab.s124.llf}} + 16 * {{ch10.slab.s124.mlf}} + 512 * {{ch10.slab.s124.cls}} = <tspan font-weight="bold">{{ch10.slab.s124.tok}}</tspan></text>
  <text x="10" y="100" class="mut" font-size="11">3</text>
  <text x="28" y="100">enc_code(enc.token[{{ch10.slab.s124.tok}}], &amp;tlen)</text>
  <text x="408" y="100">code <tspan class="acc" font-weight="bold">{{ch10.slab.s124.code}}</tspan>, tlen = {{ch10.slab.s124.tlen}}</text>
  <text x="10" y="126" class="mut" font-size="11">4</text>
  <text x="28" y="126">enc_put(e, code &lt;&lt; {{ch10.slab.s124.raw}} | ({{ch10.slab.s124.off}} &gt;&gt; {{ch10.slab.s124.shift}}), {{ch10.slab.s124.tlen}} + {{ch10.slab.s124.raw}})</text>
  <text x="408" y="126">{{ch10.slab.s124.putn}} bits: offset bits <tspan class="mark" font-weight="bold">{{ch10.slab.s124.offbits}}</tspan></text>
  <text x="10" y="152" class="mut" font-size="11">5</text>
  <text x="28" y="152">ll &gt;= 15: put_len_value(e, {{ch10.slab.s124.llv.v}})</text>
  <text x="408" y="152">symbol {{ch10.slab.s124.llv.sym}}: code <tspan font-weight="bold">{{ch10.slab.s124.llv.code}}</tspan>, extra <tspan class="mut" font-weight="bold">{{ch10.slab.s124.llv.xbits}}</tspan></text>
  <text x="10" y="178" class="mut" font-size="11">6</text>
  <text x="28" y="178">enc_flush(e)</text>
  <text x="408" y="178">the whole bytes of acc go below p</text>
  <text x="10" y="204" class="mut" font-size="11">7</text>
  <text x="28" y="204">ml - 4 = {{ch10.slab.s124.ml4}}, below 31: no ml value</text>
  <text x="408" y="204">enc_flush(e), then e-&gt;last = {{ch10.slab.s124.off}}</text>
  <line x1="396" y1="32" x2="396" y2="214" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <text x="10" y="244" font-weight="bold">the {{ch10.slab.s124.nbits}} bits of the sequence, in the order the decoder reads them</text>
  <g class="acc"><rect x="28" y="258" width="176" height="28" class="fill-acc" fill-opacity="0.3" stroke="currentColor"/></g>
  <text x="35" y="277" textLength="162" lengthAdjust="spacing" font-weight="bold" font-size="13">{{ch10.slab.s124.code}}</text>
  <text x="116.0" y="304" text-anchor="middle" font-size="11">token {{ch10.slab.s124.tok}}</text>
  <g class="mark"><rect x="204" y="258" width="264" height="28" class="fill-mark" fill-opacity="0.3" stroke="currentColor"/></g>
  <text x="211" y="277" textLength="250" lengthAdjust="spacing" font-weight="bold" font-size="13">{{ch10.slab.s124.offbits}}</text>
  <text x="336.0" y="304" text-anchor="middle" font-size="11">offset {{ch10.slab.s124.off}}</text>
  <g><rect x="468" y="258" width="66" height="28" class="fill-sheet" stroke="currentColor"/></g>
  <text x="475" y="277" textLength="52" lengthAdjust="spacing" font-weight="bold" font-size="13">{{ch10.slab.s124.llv.code}}</text>
  <text x="501.0" y="304" text-anchor="middle" font-size="11">symbol {{ch10.slab.s124.llv.sym}}</text>
  <g class="mut"><rect x="534" y="258" width="88" height="28" class="fill-paper" stroke="currentColor"/></g>
  <text x="541" y="277" textLength="74" lengthAdjust="spacing" font-weight="bold" font-size="13">{{ch10.slab.s124.llv.xbits}}</text>
  <text x="578.0" y="304" text-anchor="middle" font-size="11">low {{ch10.slab.s124.llv.extra}} of {{ch10.slab.s124.llv.v}}</text>
  <text x="116.0" y="320" text-anchor="middle" font-size="11" class="mut">{{ch10.slab.s124.tlen}} bits</text>
  <text x="336.0" y="320" text-anchor="middle" font-size="11" class="mut">{{ch10.slab.s124.raw}} bits</text>
  <text x="545.0" y="320" text-anchor="middle" font-size="11" class="mut">the ll value, {{ch10.slab.s124.llv.n}} bits</text>
</svg>
</div>
<figcaption>Sequence 124 of chapter {{chapter:ch-trace}}'s page through <code>encode_seq()</code>, from its <code>ll</code>, <code>ml</code> and offset to the bits that go into <code>acc</code>, from the real encoder's helpers.</figcaption>
</figure>
@end
@more {#ch-encoder--one-put} One put for token and offset
Each `enc_put()` depends on the one before, since they all shift the same accumulator. So it is better
to combine token and offset first, which the CPU can do on the side, and to shift the accumulator only
once. For this to be possible, the bits of the offset must be clean: a single bit too many would change
the token's code. This is why class 0 [needs its shift of 15](#b91).

In [the page of `ab`](#ch-encoder--example), the offset 2 has class {{ch10.ab.s1.cls}} with
{{ch10.ab.s1.raw}} bit, so `{{ch10.ab.s1.codehex}} << {{ch10.ab.s1.raw}} | ({{ch10.ab.s1.off}} >> 1)` is
`{{ch10.ab.s1.put}}`, {{ch10.ab.s1.putn}} bits.
@assert ch10.ab.s1.ll == 2 and ch10.ab.s1.cls == 1 and ch10.ab.s1.raw == 1 and ch10.ab.s1.tok == 2 + 16 * 31 + 512
@assert ch10.ab.s1.off >> 1 == int(ch10.ab.s1.offbits, 2)
@end

## Start and finish

@@ 195-203
@anchor ch-encoder--init
`p` starts at the end of the buffer and `lit` 2 bytes after its start. In these 2 bytes comes the number
of literals, when it is known.

`last` starts with 1. So a page that starts with a run of equal bytes can use the [repeat
offset](book:#ch-format--offsets) right away, without sending an offset.

@@ 204-231
The bitstream is copied to its place and turned around.

First the last byte. It may have only a few bits, and you would expect that they have to be written now.
But the last flush always stores 8 bytes, so this byte is already there, with zeros in the unused bits.
It only has to be counted. The decoder checks these zeros later ([why](#ch-format--validity)).

Could the copy overwrite bytes that it still has to read? The comment counts that it can't: the literals
and two times the bitstream always fit into `dst`. So where the copy ends is always below where the
original starts.
@more {#ch-encoder--reverse} 8 bytes turned around with 3 instructions
Load 8 bytes as little endian, and the byte with the highest address is at the top of the number. Store
the number as big endian, and the top byte gets the lowest address. So the 8 bytes are now in reverse
order. The CPU has an instruction for that, and no loop is needed.

The last 8 bytes in the buffer of [the page of pointers](#ch-matcher--back) are `{{ch10.ptr.last8}}`.
They are written as `{{ch10.ptr.head8}}`, and this is how its bitstream starts.
@assert ch10.ptr.last8[-2:] == ch10.ptr.head8[:2] and ch10.ptr.last8[-5:-3] == ch10.ptr.head8[3:5] and ch10.ptr.last8[:2] == ch10.ptr.head8[-2:]
@end

@@ 232-264
@anchor ch-encoder--finish
Code the literals, and put the bitstream behind them. In this order, because only after the coding it's
known how long the literals are.

The `else` is for pages with more than {{ch10.ref_max|grp}} literals. There the literals have grown into
the bytes for the deltas, so these are destroyed. But the original page is still there. So the code
forgets all the matches, and takes the whole page as one run of literals. For a single run the distance
is always 8, and so a shifted copy of the page is all that is needed for the deltas.
@more {#ch-encoder--all-literals} Isn't it a pity about the matches?
There can't be many. At most 271 of the 4096 bytes were in a match, and each match has its
price too.
@assert delta.dist[1] == 8 and ch10.ref_max == ch10.ref_at - 16 and 4096 - ch10.ref_max - 1 == 271

On the other hand, literals like these can still have short codes, or differ only a little
from those 8 bytes before, and this can save a lot more
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).

Such pages are rare, at most about 1 in 100 on the phone. So nobody has to care that the page is copied
once more.
@end
