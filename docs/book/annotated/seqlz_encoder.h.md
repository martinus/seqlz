# src/seqlz_encoder.h

The encoder: it writes each sequence the moment the matcher of `seqlz_match.h` finds it, so matcher
and encoder are one loop. The literals go out as they are, raw. Per sequence the token's code, the
offset bits and the length values go into a bitstream ([the format](book:#ch-format)). Levels 2 and 3
code the literals afterwards, in `seqlz_compress_literals.c`. The file is a header of `static`
functions, so that `seqlz_compress.c` inlines it into its loops and `seqlz_harness.c` can use it too;
the kernel's copy has this code in its `seqlz_compress.c`.

The problem the file solves: in the page the bitstream comes after all literals, but how many
literals there are is known only after the last sequence. So the encoder writes from both ends of
`dst`, the literals from the front and the bitstream backwards from the back, and turns the bitstream
around at the end.

A reading order that follows the call:

1. The layout: [both ends of `dst`](#b15), [the room a sequence needs](#b37) and
   [why two pages always fit](#b51).
2. The matcher calls [`encode_seq()`](#b153) for each sequence: the room check, the literals, then the
   bits through [`enc_put()`](#b89) and [`enc_flush()`](#b117).
3. [`encoder_init()`](#b246) starts a page, [`encoder_finish()`](#b256) turns the bitstream around
   behind the literals.
@more {#ch-encoder--example} The page of `ab`, bit by bit
[The format chapter](#ch-format--example) takes the {{ab.len}} bytes `{{ab.hex}}` of a page of `ab`
2048 times apart; here they come into being. The matcher finds {{ab.seqs}} sequences: at position 2
the slot of `ababa` was never written and holds 0, and the 4 bytes at 0 match, so
{{ch10.ab.s1.ll}} literals and a match at offset {{ch10.ab.s1.off}} to the end of the page,
{{ch10.ab.s1.ml}} bytes; the last sequence has 0 literals.
@assert ab.seqs == 2 and ab.lits == ch10.ab.s1.ll == 2 and ch10.ab.s1.ml == 4094

| step | what happens | `acc` after | `cnt` |
| --- | --- | --- | --- |
| literals | 16 bytes `abab...` copied to `d + 2`, `lit` moves on by 2 | | 0 |
| token and offset | token {{ch10.ab.s1.tok}} has no code: the escape's code `{{ch10.ab.s1.esccode}}` and the token's 12 bits `{{ch10.ab.s1.tokbits}}`, then the offset `{{ch10.ab.s1.offbits}}` | `{{ch10.ab.s1.acc}}` | {{ch10.ab.s1.cnt}} |
| `ml` value | code `{{ch10.ab.s1.mlv.code}}`, extra `{{ch10.ab.s1.mlv.xbits}}` | `{{ch10.ab.s1.mlv.acc}}` | {{ch10.ab.s1.mlv.cnt}} |
| flush | `{{ch10.ab.f1.word}}` stored at `end - 8`: `{{ch10.ab.f1.stored}}`; `p` = `end - {{ch10.ab.f1.p}}` | | {{ch10.ab.f1.cnt1}} |
| last sequence | 0 literals, no bits | | {{ch10.ab.f1.cnt1}} |
| finish | the byte below `p` is the last of the bitstream; {{ab.b.bytes}} bytes of bitstream; u16 = {{ab.lits}} | | |

`encoder_finish()` copies the {{ab.b.bytes}} bytes one at a time from `end - 1` down, `{{ab.b.hex}}`,
right after `61 62`: {{ab.len}} bytes. The 14 more bytes of `abab` the literal copy wrote are
overwritten by the bitstream or lie beyond the {{ab.len}} bytes returned. In the order the decoder
reads them, the {{ab.b.bits}} bits are `{{ch10.ab.s1.esccode}}` (the escape) `{{ch10.ab.s1.tokbits}}`
(token {{ch10.ab.s1.tok}}) `{{ch10.ab.s1.offbits}}` (offset {{ch10.ab.s1.off}}, sent as 1)
`{{ch10.ab.s1.mlv.code}}` (symbol {{ch10.ab.s1.mlv.sym}} of the `ml` table)
`{{ch10.ab.s1.mlv.xbits}}` ({{ch10.ab.s1.mlv.x}}). The steps one by one are in the panels of
[`enc_put_code()`](#ch-encoder--put), [`encode_seq()`](#ch-encoder--one-put) and
[`encoder_finish()`](#ch-encoder--finish).
@assert ab.b.bytes == ch10.ab.f1.moved + 1 and ab.b.pad == 8 - ch10.ab.f1.cnt1
@assert ch10.ab.s1.putbits + ch10.ab.s1.mlv.code + ch10.ab.s1.mlv.xbits == ab.b.bin

::: try Compress a page yourself
In the repository, save this as `ab.c` and build it, the tables from
`tools/gen-tables/gen-tables.sh seqlz_tables.c`, then `gcc -O2 -Isrc -o ab ab.c src/seqlz_*.c seqlz_tables.c`:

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
At level 3 the encoder also writes a record of {{delta.rec}} bytes for each sequence with literals:
where the sequence starts in the page, how many literals it has, and the offset before it.
`seqlz_delta_literals()` reads the records once the page is matched, to pick the literals' delta
([the records](book:#ch-encoder--records)). The records get a third area of `dst`, from `ENC_REC_AT`
up toward the bitstream, so the literals stay in one piece. The code for it is in four blocks:
[the fields](#b31), [the room check's target](#b168), [the write](#b187) and
[where the records start](#b234).

## The file

@@ 1-14
A header of `static` functions and not a `.c` file of its own, because `encode_seq()` runs once per
sequence inside the matcher's loop, and a call into another file is not inlined without link-time
optimization. Two files include it: `seqlz_compress.c`, and `seqlz_harness.c`, whose `seqlz_encode()`
writes a page from sequences a test hands it, through the same `encode_seq()`. The kernel's copy has no
such header: `port.py` puts what follows the includes into the kernel's `seqlz_compress.c`, right
before the matcher. The three includes are kernel headers; a userspace build gets them from
`src/linux/`.

## Both ends of dst

@@ 15-30
@anchor ch-encoder
@anchor ch-encoder--state
The layout, and all the encoder carries from one sequence to the next. One pass and any `dst` size: two
passes, matcher into an array then encoder, were 6% slower ([one pass](book:#ch-encoder--layout)).

The bits of `acc` above the `cnt` that count are not cleared: they are old bits, already written, and
the shift in [`enc_flush()`](#b117) drops them. `src_end` is the end of the page in the compressor, the
end of the caller's literals in `seqlz_encode()`. `last` starts at 1 for each page, as in the matcher
and the decoder ([offsets](book:#ch-format--offsets)), so a first match at offset 1, as in a page of
zeros, is class 0 and sends no offset bits.

The matcher leaves the encoder no registers, so this struct lives on the stack
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-compressor-second-round-fewer-instructions)).
@anim ends The buffer dst during a real page, from both ends, then turned around
@more {#ch-encoder--layout} Both ends of `dst`, drawn, and why one pass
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

Byte 0 of the bitstream, the first the decoder reads, is the last byte of `dst`, and the two ends grow
toward each other. The animation under the note does the same with a real page, the slab of task
records from [chapter 5](#ch-trace), one sequence per step; its buttons give `dst` the two pages of
zram, the smallest size the page fits into, and 1 byte less.

::: why One pass, any buffer
Two passes, the matcher into an array and then the encoder, were 6% slower
([measured](#ch-matcher--emit)). A second buffer for the bitstream needs more work memory per CPU.
Until 8th October 2026 the encoder wrote the bitstream forwards, behind room for a page of literals at
`d + 2 + 4096`, and moved it down at the end, which needed a `dst` of two pages. zram gives two pages,
zswap, the kernel's compressed cache in front of another swap device, gives one, and `lz4`, `lzo` and
`zstd` take any buffer and fail when the page does not fit
([#122](https://github.com/martinus/seqlz/issues/122)). The layout from both ends takes any `dst`,
writes the same bytes, and made writes in the kernel VM 0.20 µs faster per page; on the Mi 9T they
stayed within 0.22 µs
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-compressor-into-a-buffer-of-any-size-the-bitstream-from-the-back-the-same-bytes-in-zram-writes-2-faster-in-the-vm-kept),
commit `66aab11`).
:::

What this design gives up is the buffer of one page. The page is written with raw literals first, so a
page whose raw form does not fit fails, also where its coded form would. With a `dst` of exactly one
page, as zswap gives, that costs 0.2% more memory on desktop and phone pages
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#coded-literals-from-the-matchers-table-a-buffer-of-one-page-costs-01-to-05-instead-of-16-to-29-kept)).
zram gives two pages, and there it costs nothing.
@end
@more {#ch-encoder--room-check} The room check: 32 bytes, and a page that fails with room to spare
Before each sequence its literals and `ENC_ROOM` bytes more must fit between `lit` and `p`; at level 3
with records, its [record](#ch-encoder--records) and `ENC_ROOM` bytes more between the records and `p`
([the check's target](#b168)). The literal copies write up to 16 bytes past the
last literal, so the literals reach at most `lit + ll + 16`. A sequence flushes at most twice; the
first moves `p` down by at most 7 bytes, and the second stores 8 bytes below that, so the bits reach
no lower than `p - 15`. With `p - lit >= ll + 32` the two never meet, with 1 byte spare. Until 11th
October 2026 the comment counted this as 40 bytes, not 32
([#180](https://github.com/martinus/seqlz/issues/180)).

As the check is not exact, a page can fail although it would have fit with up to 31 bytes to spare:
[the page of pointers](#ch-matcher--back) compresses to {{pointers.len}} bytes and needs a `dst` of
{{ch10.ptr.min_dst}}.
@assert ch10.ptr.min_dst - pointers.len < ch10.enc_room and ch10.slab.min_dst - slab.len < ch10.enc_room
@end
@more {#ch-encoder--two-pages} Why two pages are always enough, in numbers
Every sequence but the last covers at least 4 bytes, and its token and offset take at most
`SEQLZ_SEQ_BITS`, 31 bits: 11 bits of code and 12 of offset, or an escaped token, whose escape code
`SEQLZ_MAX_ESCAPE_LEN` holds to 7 bits ([the escape](#ch-header--escape)); with today's
{{tok.len.3072}}-bit escape the real maximum is {{ch10.max_tok_off}}. Length values come only with long
sequences: an `ll` value, at most $8 + {{ch10.len_extra_max}} = {{ch10.len_bits_max}}$ bits, only with
15 literals or more, which alone are worth $15 / 4 \times 31 = 116$ bits of the budget, and an `ml`
value only with a match of 35 bytes or more, worth 271. The last sequence has no bits. So:

| | 4 KiB pages |
| --- | --- |
| bits at most, `SEQLZ_BLOCK_SIZE / 4 * 31` | ${{ch10.bound.seqs.tex}} \times 31 = {{ch10.bound.bits.tex}}$ |
| bytes of bitstream at most | {{ch10.bound.bytes|grp}} |
| the u16 + every byte a literal + that bitstream | $2 + {{ch10.bound.page.tex}} + {{ch10.bound.bytes.tex}} = {{ch10.bound.total.tex}}$ |
| two pages | {{ch10.bound.two|grp}} |
| left over, must be ≥ `ENC_ROOM` | {{ch10.bound.left}} |
@assert F("ch10.bound.left") >= ch10.enc_room

The bound adds the most literals and the most bits, which no page has at once. It holds without
records. At level 3 the records and the bitstream share the {{delta.rec_room|grp}} bytes of two pages
behind `ENC_REC_AT`, and a page that does not fit there is matched again without records
([`compress_own()`](seqlz_compress.c.html#b35)).
@end

@@ 31-36
Level 3's fields. The field `rec` and the parameter `with_rec` of [`encode_seq()`](#b153) do two jobs:
the parameter is a constant at each call and keeps the record code out of the matcher of levels 1 and 2
at compile time; the field is the switch at run time. `compress_own()` turns it on when `dst` reaches
`ENC_REC_AT` and `ENC_ROOM` bytes past it, and `encoder_init()` turns it off for the second pass of a
page whose records did not fit ([when a record is written](#ch-encoder--rec-when)). `pos` counts the
bytes of the page the sequences so far cover, literals and match; `recs` moves up from `ENC_REC_AT`,
{{delta.rec}} bytes per record.

@@ 37-50
32 bytes, and not the exact number a sequence needs: that depends on its bits, which are only known
once they are computed. So a page can fail although it would just have fit. The panel counts the 31
bytes that `ENC_ROOM` has to cover.

@@ 51-88
The arguments of the comments, checked by the compiler: a change of a table or a constant that breaks
one stops the build.

Why it matters that two pages always fit: zram has no fallback for a compressor that fails. Its write
logs `Compression failed!` and returns the error. It stores a page raw only when the page compresses
to `huge_class_size` bytes or more, never because the compressor gave up.

For 4 KiB pages `ENC_BITSTREAM_MAX` is {{ch10.bound.bytes|grp}} bytes, and two pages hold it, the u16 and
a page of literals with {{ch10.bound.left}} bytes to spare, where `ENC_ROOM` needs {{ch10.enc_room}}.

`ENC_SHIFT()` is [`SEQLZ_OFF_SHIFT()`](seqlz_format.h.html) with 15 for class 0: `| 15U` sets class 0's
nibble, the lowest, and leaves the others. An offset is below $2^{15}$, so shifted by 15 it is 0, which
is what class 0, the repeat offset, sends; the `static_assert` checks both facts.
@more {#ch-encoder--asserts} The accumulator's 58 bits and the 8098 bytes the `static_assert`s check
After a flush at most 7 bits are left, so token, offset and a match length value fit before the next
one: $7 + 31 + 20 = 58$ bits. The 20 has a bit to spare: a value is at most 8 bits of code and
{{ch10.len_extra_max}} extra bits, {{ch10.len_bits_max}}; the tables had one more symbol with
one more extra bit, which no page needs, until 11th October 2026
([#182](https://github.com/martinus/seqlz/issues/182)). A literal length value would add as many bits
again, so it gets a flush of its own ([when the flushes come](#ch-encoder--flushes)).

`ENC_VALUE_BITS` is generous, a code of 8 bits and `SEQLZ_BLOCK_BITS` more, the 20 bits of the
accumulator's 58. The copies and the flushes then take
$16 + \lfloor 58 / 8 \rfloor + 8 = 31 \le 32$ bytes, and the u16, a page of literals, the largest
bitstream and `ENC_ROOM` take $2 + 4096 + {{ch10.bound.bytes.tex}} + 32 = 8098$ bytes, which fit
`SEQLZ_COMPRESS_BOUND`.
@assert F("ch10.bound.total") + ch10.enc_room == 8098 and F("ch10.bound.two") == 8192 and ch10.enc_room == 32

Until 23rd October 2026 the argument was only in the comment, which had been wrong once: it counted
40 bytes instead of 32 (commit `75756b7`).
@end

## Bits

@@ 89-99
Older bits move up and the new ones go in at the bottom, so the first bit put is the highest of those
that count. [`enc_flush()`](#b117) writes from the top, so the bits leave in the order they were put,
which is the order the decoder reads. Nothing here checks the bound: the flushes in `encode_seq()`
keep `cnt` low enough ([when the flushes come](#ch-encoder--flushes)). The `& 63U` changes no value;
it lets the compiler drop the check that `CONFIG_UBSAN_SHIFT` would add before a shift it cannot prove
in range ([the masks](book:#ch-internal--masks)).

@@ 100-116
The code goes above the extra bits, so the decoder reads it first and learns from its symbol how many
extra bits follow. `extra` may have more bits than its low `n_extra`: `put_len_value()` passes the
whole length value, whose higher bits the symbol already says, and the mask drops them. `& 31U` is for
UBSan again.
@more {#ch-encoder--put} The `ml` value of the page of `ab`, through these lines
The page of `ab` repeated has a match of {{ch10.ab.s1.ml}} bytes, so `ml - 4` is {{ch10.ab.s1.ml4}} and
the length value ${{ch10.ab.s1.ml4}} - 31 = {{ch10.ab.s1.mlv.v}}$: symbol {{ch10.ab.s1.mlv.sym}} with
{{ch10.ab.s1.mlv.extra}} extra bits, whose {{ch10.ab.s1.mlv.len}}-bit code in the `ml` table is
`{{ch10.ab.s1.mlv.code}}`, entry `{{ch10.ab.s1.mlv.entry}}`:
@assert ch10.ab.s1.mlv.v == 4059 and ch10.ab.s1.mlv.code == ml.code[23]

| | value |
| --- | --- |
| `extra & ((1U << 11) - 1U)` | {{ch10.ab.s1.mlv.v}} & 2047 = {{ch10.ab.s1.mlv.x}} = `{{ch10.ab.s1.mlv.xbits}}` |
| `(u64){{ch10.ab.s1.mlv.codehex}} << 11` | `{{ch10.ab.s1.mlv.shifted}}` |
| value put | <code>{{ch10.ab.s1.mlv.shifted}} &#124; {{ch10.ab.s1.mlv.x}}</code> = `{{ch10.ab.s1.mlv.put}}`, {{ch10.ab.s1.mlv.n}} bits: `{{ch10.ab.s1.mlv.bits}}` |

The top bit of 4059, the 2048, is not sent: the symbol says it.
@end

@@ 117-129
Always one store of 8 bytes, however many are full: no loop over the bytes and no branch on their
number. At most 7 are full, so the store also writes bytes below the new `p`, leftovers that the next
flush writes over. That is why the room check counts 15 bytes below `p` for a sequence's two flushes
([the room check](#ch-encoder--room-check)). Read from the end of `dst` backwards, the bits come in the
order they were put.

For `cnt` 0 the shift would be by 64, which the `& 63U` turns into a shift by 0: the old word is
written once more, below `p`, and the next flush overwrites it.
@anim accum The accumulator, put by put and flush by flush, for a real page
@more {#ch-encoder--flush} The first two sequences of the page of pointers, flush by flush
On [the page of pointers](#ch-matcher--back):

- Sequence 1, {{ch10.ptr.s1.ll}} literals and {{ch10.ptr.s1.ml}} bytes at offset
  {{ch10.ptr.s1.off}}, is token {{ch10.ptr.s1.tok}}, code `{{ch10.ptr.s1.code}}`, and the offset
  `{{ch10.ptr.s1.offbits}}` in {{ch10.ptr.s1.raw}} bits: `cnt = {{ch10.ptr.s1.cnt}}`. The flush
  stores `acc << {{ch10.ptr.f1.shift}}` = `{{ch10.ptr.f1.word}}` at `p - 8`, which puts
  `{{ch10.ptr.f1.e1}}`, the first 8 bits, at `p - 1` and `{{ch10.ptr.f1.e2}}`, the 6 bits left and two
  0s, at `p - 2`. `p` moves down by {{ch10.ptr.f1.moved}}, `cnt` is {{ch10.ptr.f1.cnt1}}.
- Sequence 2, {{ch10.ptr.s2.ll}} literal and {{ch10.ptr.s2.ml}} bytes at the repeat offset, is token
  {{ch10.ptr.s2.tok}}, code `{{ch10.ptr.s2.code}}`, no offset bits. The flush writes
  `{{ch10.ptr.f2.e2}}` at the new `p - 1`, the same byte as before, now with all its bits, and
  `{{ch10.ptr.f2.e3}}` below it. `p` moves down by {{ch10.ptr.f2.moved}}, `cnt` is
  {{ch10.ptr.f2.cnt1}}.
@assert ch10.ptr.s1.code + ch10.ptr.s1.offbits == "10101011" + "000001" and ch10.ptr.f2.e3 == "00" and ch10.ptr.s2.code == tok.code[49] and ch10.ptr.f1.cnt1 == 6 and ch10.ptr.f2.cnt1 == 2

The animation under the note does the same, put by put and flush by flush, for the first 4 sequences
of [chapter 5](#ch-trace)'s page; its values come from the encoder's own helpers, through
`anim/accum.c`, which checks them against `encode_seq()`.

A flush with `cnt` 0 does happen: a sequence with an `ll` value and no `ml` value flushes twice, the
second time possibly with no bits. Before commit `66aab11` the bitstream went forwards and the flush
swapped the bytes of each word; now the swap is in [`encoder_finish()`](#b282), once per page.
@end

@@ 130-140
One function for both kinds of length value: an `ll` value for {{ch17.ll_value_from}} literals or more,
an `ml` value for a match of {{ch17.ml_value_from}} bytes or more, each with its own table `t`.
[`seqlz_len_symbol()`](seqlz_internal.h.html#b57) splits the value into a symbol and a count of extra
bits. The symbol is masked to the 32 entries of `enc[]` for UBSan; `v` goes in whole,
`enc_put_code()` keeps only its extra bits.

@@ 141-152
Why a token can lack a code: with codes of at most {{ch18.bits.token}} bits there are at most
{{ch12.tok.entries|grp}} of them, fewer than the {{const.TOKEN_SYMBOLS|grp}} tokens, and most tokens are
rare, so only {{ch10.tok_codes}} get one ([escape](book:#ch-format--token)). The others have the
escape's code and their own 12 bits as one entry, which
[`build_token()`](seqlz_codes.c.html#b58) puts into the table. So this is one load and two
shifts, for every token.

Until 20th December 2026 the entry of a token without a code was 0, and this function tested for it and
built the escaped code itself. Without that branch level 1 compresses with 3.5% fewer instructions on
arm64 and level 2 with 3.1%; the table grew by 6 KiB ([measured](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#six-encoder-and-decoder-changes-with-the-same-bytes-found-by-arm64-instruction-counts-15-less-time-per-page-at-level-2-in-the-vm-08-at-level-1-kept-ten-more-not-kept)).
@more {#ch-encoder--codes} Token 10, escaped, step by step
{{ch10.tok_codes}} of the {{const.TOKEN_SYMBOLS}} tokens have a code of their own
([the table's entries](#ch-internal--token-table)); token 10, `ll` 10 and a match of 4 bytes at the
repeat offset, has none:
@assert tok.len[10] == 0

| | value |
| --- | --- |
| the escape's entry, `enc[3072]` | `{{ch10.esc.entry}}`: length {{ch10.esc.len}}, code `{{ch10.esc.codehex}}` |
| token 10's entry, `enc[10]` | `{{ch10.esc10.enc}}`: length {{ch10.esc.len}} + 12, code <code>{{ch10.esc.codehex}} &lt;&lt; 12 &#124; 10</code> |
| `*len` | {{ch10.esc10.len}} |
| returned | `{{ch10.esc10.ret}}`: `{{ch10.esc10.bits}}` |
@end

## encode_seq(), one sequence

@@ 153-167
`seqlz_match_block()` calls it for every sequence it finds and hands its own `with_rec` on: `false` in
`compress_block()`, `true` in level 3's `compress_own()`. The tests' `seqlz_encode()` calls it through
`encode_all()` in `seqlz_harness.c`, with sequences a test gives. Being `__always_inline`, each place
gets its own copy, and there `with_rec` is a constant that decides whether the copy has the record code.

`top` and `need` are the two sides of the room check below: the end of what grows up from the front
of `dst`, and how many bytes this sequence adds there. Without records that is the literals, `lit`
and `ll`.

@@ 168-176
With records, what grows toward the bitstream is the records, not the literals: `top` becomes `recs`
and `need` the record, {{delta.rec}} bytes, or 0 for a sequence without literals, which gets none.
The literals need no check of their own then. However many a page has, they end at most 16 bytes past
a page of them, and that is where [`ENC_REC_AT`](#b234) puts the first record, so the literals never
reach the records, nor the bitstream above them.
@more {#ch-encoder--rec-when} When a record is written
A record needs three things: `with_rec`, `true` from the callers that write records, level 3's
`compress_own()` and `encode_raw()` in `seqlz_harness.c`, and `false` from the matcher of levels 1
and 2; `e->rec`, which is false in the second pass without records; and `ll` not 0, because a sequence
without literals has no deltas. `with_rec` is a constant at every call, so the matcher of levels 1 and 2 is
compiled without any of this, and a build of fewer levels has none of it in the source either.
@end

@@ 177-186
A failed check returns no error. It sets `p` to `lit`, and from then on `p - top` is 0 or negative,
so every later sequence fails the check too, without a flag of its own to test. The matcher runs on to
the end of the page and `encoder_finish()` returns 0. That wasted matching costs nothing with zram's
two pages, where the check never fails without records; with records, a failure sends level 3 to its
second pass ([`compress_own()`](seqlz_compress.c.html#b35)).
@more {#ch-encoder--emit} Why the compare is signed
`e->p - top` is a difference of two pointers, a signed number, and the cast of `need + ENC_ROOM` to
`long` keeps the compare signed. Without records the room is never negative: all three callers,
`compress_block()`, `compress_own()` and `encode_raw()` in `seqlz_harness.c`, reject a `dst_cap`
below {{ch10.dst_min}}, and a failed check stops at `p == lit`. With records `top` is `recs`, which is
above `lit`, and after a failed check `p` is at `lit`, below the records: `p - top` is negative. An
unsigned compare would see a huge room there and let the encoder write on. The first version of the
records compared unsigned, and 2 pages of a phone sample then did not decode
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3s-records-behind-the-literals-not-between-them-level-3-writes-42-faster-on-the-mi-9ts-a76-and-20-on-its-a55-002-bytes-per-page-more-kept));
the test "compress into a dst of any size" caught it.
@end

@@ 187-196
Level 3 only: the record, three `u16`, with where the sequence starts in the page, how many literals
it has, and the offset before it. The deltas need those, and the raw literals alone do not have them:
once the literals are written one after the other, where a sequence's literals start in the page is
gone. `seqlz_delta_literals()` reads the records once the page is matched
([records](book:#ch-encoder--records)). Then `pos` moves on by the whole sequence, for the next
record.
@more {#ch-encoder--record-bytes} The first two records of the page of pointers
The record is the position of the sequence's first literal, `e->pos`, the number of literals, and
`e->last`, the offset of the sequence before, which the end of `encode_seq()` sets to `off` only after
the record is written. The records lie side by side from `ENC_REC_AT` up, {{delta.rec}} bytes apart,
and the literals they describe lie in one piece at the front of `dst`. `pos` moves
on by the whole sequence, literals and match, whenever `with_rec` is the constant `true`, also without
records, where nobody reads it. The first two records of [the page of pointers](#ch-matcher--back), as
the bytes in `dst`:

| record | bytes | `pos` | `ll` | `last` |
| --- | --- | --- | --- | --- |
| 0 | `{{delta.ptr.rec.0.hex}}` | {{delta.ptr.rec.0.pos}} | {{delta.ptr.rec.0.ll}} | {{delta.ptr.rec.0.last}} |
| 1 | `{{delta.ptr.rec.1.hex}}` | {{delta.ptr.rec.1.pos}} | {{delta.ptr.rec.1.ll}} | {{delta.ptr.rec.1.last}} |

The first sequence takes the first pointer and the low byte of the second as literals, and copies 7
bytes from 8 back, so the second starts at {{delta.ptr.rec.1.pos}} with `last` 8.
@assert delta.ptr.rec[0].pos == 0 and delta.ptr.rec[0].last == 1 and delta.ptr.rec[1].pos == delta.ptr.rec[0].ll + 7 and delta.ptr.rec[1].last == 8
@end

@@ 197-212
The first copy runs even for a sequence without literals, with no test of `ll`: 16 bytes past `lit`
that nothing keeps. Most sequences have few literals (1 in the page of pointers), so that one copy is
usually all, and no loop's exit branch can mispredict: that is why it is not the first round of the loop
after it. The bytes past `ll` land in `ENC_ROOM`, and the next sequence's literals overwrite them, a [wild copy](book:#ch-cpu--wild-copy). `__builtin_memcpy()` with a constant 16 is always inlined, also
with `CONFIG_FORTIFY_SOURCE` ([why the builtin](seqlz_internal.h.html#b17)).

The last sequence (`ml == 0`) has only its literals and no bits. Until 11th October 2026 it had a
token and maybe an `ll` value, about 9 bits per page ([how a page ends](book:#ch-format--end)).

@@ 213-233
The bits of a sequence, in the order the decoder reads them: the token's code, the offset bits, the
`ll` value if `ll` is {{ch17.ll_value_from}} or more, the `ml` value if `ml` is
{{ch17.ml_value_from}} or more. Three helpers make the token: `seqlz_off_class()` picks the offset's
class and its number of bits, `seqlz_token()` packs `ll` and `ml`, each capped, and the class into one
number, and `token_code()` looks up its code ([the figure](#ch-encoder--seq176) has all three for one
sequence). The flush after an `ll` value keeps the accumulator below 64 bits
([when the flushes come](#ch-encoder--flushes)). `e->last` becomes `off` at the end, after
`seqlz_off_class()` used the old one, and at level 3 [the record](#b187).
@more {#ch-encoder--seq176} Sequence 176 of the page of task records, line by line
The figure takes sequence 176 of [chapter 5](#ch-trace)'s page through these lines: a new offset of
class {{ch10.slab.s176.cls}}, a token with a code of its own, and an `ll` value. The animation of
`dst` under the note on [both ends](#b15) counts the same {{ch10.slab.s176.nbits}} bits for it;
`facts/ch10_12.c` reads them back from `dst` and checks them against the codes put.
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
@more {#ch-encoder--one-put} Token and offset in one put, measured
The first sequence of [the page of `ab`](#ch-encoder--example) is {{ch10.ab.s1.ll}} literals and a
match at offset {{ch10.ab.s1.off}}, with `last` 1: class {{ch10.ab.s1.cls}}, {{ch10.ab.s1.raw}} bit,
token $2 + 16 \times 31 + 512 \times 1 = {{ch10.ab.s1.tok}}$.
@assert ch10.ab.s1.ll == 2 and ch10.ab.s1.cls == 1 and ch10.ab.s1.raw == 1 and ch10.ab.s1.tok == 2 + 16 * 31 + 512

The offset is shifted right by `ENC_SHIFT(cls)`: for classes 1 to 5 by the class's shift, and
`seqlz_off_class()` picks a class whose bits hold the shifted offset; for class 0 by 15, to 0. Without
that, class 0 would OR the offset into the low bits of the token's code. Clearing only class 0's
offset, instead of masking every offset to `raw_bits` bits, came with commit `996248b`, with no number
of its own, as a mask `& (0U - (cls != 0))`. The shift replaced it on 31st October 2026, with 0.7% to
1.3% fewer instructions per page at level 1
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#fewer-instructions-per-sequence-in-encode_seq-class-0s-offset-shifted-by-15-07-to-13-fewer-instructions-at-level-1-kept-the-literal-copy-the-escape-and-a-class-table-not-kept)).
One put instead of two took 21 786 to 21 233 cycles per page on x86-64
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-compressor-second-round-fewer-instructions)).
For the page of `ab`: `{{ch10.ab.s1.codehex}} << {{ch10.ab.s1.raw}} | ({{ch10.ab.s1.off}} >> 1) = {{ch10.ab.s1.put}}`,
{{ch10.ab.s1.putn}} bits.
@assert ch10.ab.s1.off >> 1 == int(ch10.ab.s1.offbits, 2)
@end
@more {#ch-encoder--flushes} When the flushes come
An `ll` value gets a flush of its own, and every sequence ends with one, so the budget holds at every
put:

| put | `cnt` before at most | bits at most | `cnt` after at most |
| --- | --- | --- | --- |
| token and offset | 7 | 31 | 38 |
| `ll` value | 38 | 20 | 58, then a flush leaves 7 |
| `ml` value | 38 | 20 | 58 |

Without the flush between them, an `ll` and an `ml` value after a long escaped token could reach
$7 + 31 + 20 + 20 = 78$ bits.
@end

## Start and finish

@@ 234-245
Literals and records grow up, the bitstream comes down, and one check has to keep all three apart
([the check with records](#b168)). `ENC_REC_AT` is byte {{delta.rec_at|grp}} of `dst` for 4 KiB pages. In
zram's two pages the records and the bitstream share the {{delta.rec_room|grp}} bytes behind it, a little less than a page, so a page with
many short sequences can run out of room there although it fits without records; the panel says how
often. A fixed start also hands `seqlz_delta_literals()` the records as one array, from `ENC_REC_AT`
to `e->recs`, {{delta.rec}} bytes each.
@more {#ch-encoder--rec-at} Why behind the literals, measured
Until 10th November 2026 each record sat right before its sequence's literals, and after the match
`seqlz_delta_literals()` moved every sequence's literals down over the records, also on a page that
got no deltas. On x86-64 that was most of its work, about 14 instructions per sequence on a page
without deltas. With the records apart, level 3 compresses with 5.6% fewer instructions with gcc on
a Ryzen 9 7950X, and writes 4.2% faster on the Mi 9T's A76 and 2.0% on its A55, in zram in the phone's
kernel.

The price is room. Before, records shared all of `dst` with the literals and the bitstream; now they
share only the part behind `ENC_REC_AT`. A page with many sequences with literals can run out there,
is matched again without records, and is stored without deltas, as before a page that did not fit
with them. That was 0 to 9 of 20 000 pages a sample, 0.02 compressed bytes per page more. A `dst` too
short to reach `ENC_REC_AT` and `ENC_ROOM` bytes past it gets no records at all
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3s-records-behind-the-literals-not-between-them-level-3-writes-42-faster-on-the-mi-9ts-a76-and-20-on-its-a55-002-bytes-per-page-more-kept)).
@end

@@ 246-255
@anchor ch-encoder--init
The compound literal zeroes every field it does not name: `acc` and `cnt` start at 0. `p` starts at
the end of `dst`, `lit` behind the 2 bytes of the u16, which is written last, and `last` at 1. At level
3 it also clears `rec`, `pos` and `recs`: [`compress_own()`](seqlz_compress.c.html#b35) sets `rec` and
`recs` after the call, and calls it once more for a page that did not fit with its records, which then
stays without them.

@@ 256-281
The end of a page in three steps. `p == lit` is the mark a failed room check left
([the check](#b177)), and 0 tells the caller that `dst` was too small. Else the last byte needs no
store: the last flush already wrote its bits, with zeros below them, which is the padding the format
wants, so `p` only moves down to count it. Then the u16, the number of raw literals.
@more {#ch-encoder--finish} The last byte, written once, and the u16 of the page of pointers
`p == lit` only after a failed room check, since a successful one leaves at least 16 bytes between
them. The zeros below the last bits are exactly the end [a valid page](#ch-format--validity) has.
Until 11th October 2026 a store here wrote that byte a second time; without it the bytes were the
same on the 600 pages of `test/seqlz_endian.c` and on both desktop dumps (commit `c9db4e5`,
[#180](https://github.com/martinus/seqlz/issues/180)).

The u16 for [the page of pointers](#ch-matcher--back) is {{pointers.lits}} literals,
`{{ch10.ptr.u16}}`, with `SEQLZ_LIT_CODED` 0; `seqlz_code_literals()` rewrites it if the literals get
coded.
@end

@@ 282-307
The bitstream turned around into its place right after the literals. Where the two places do not
overlap, 8 bytes per step: a little-endian load and a big-endian store reverse them, a load, a byte
swap and a store on x86-64.

Where they overlap, a copy that reads from the end would overwrite bytes it has not read yet. So the
code first reverses the bitstream where it is, swapping from both ends, and then moves it down with
`memmove()`, which allows the overlap. That takes a page that nearly fills `dst`: the gap between the
literals and the bitstream must be smaller than the bitstream.
@more {#ch-encoder--reverse} The last 8 bytes of the page of pointers, turned around
A little-endian load of the 8 bytes at `end - 8 - k` puts the byte at the highest address on top, and
a big-endian store writes the top byte to the lowest address, so the 8 bytes come out reversed: with
`gcc -O2` for x86-64 a load, a `bswap` and a store, with `clang -O2` for arm64 a `rev`. For
[the page of pointers](#ch-matcher--back) the last 8 bytes of `dst` are `{{ch10.ptr.last8}}`, read as
`{{ch10.ptr.le64}}` and written as `{{ch10.ptr.head8}}`, the bitstream's first 8 bytes in order.

The animation of `dst` under the note on [both ends](#b15) does all of this for
[chapter 5](#ch-trace)'s page, whose smallest `dst` takes the path that overlaps.
@assert ch10.slab.min_dst - slab.len < slab.b.bytes
@end
