# src/seqlz_tables.h

A Huffman code turns a symbol into bits, and back. Both directions need a table, and this file says what
the entries look like.

For the encoder this is easy: symbol in, code and length out. The decoder has the difficult part. It
sees bits and has to find out which symbol they are, and it doesn't even know how many of them belong to
it. The [table](#b11) answers this with a single lookup.

But the best trick is what else can be put into an entry. The decoder does not really want the symbol.
It wants to know how many literals to copy, how long the match is, and where the offset is. So the
[token's entry](#b48) has exactly that, ready to use. The work was done once, when seqlz was built, and
not for each sequence.

There are {{ch17.tables}} codes: one for the token, one for the length values, and [8 for the
literals](#b103). Their tables have {{size.tables|grp}} bytes together, with [one more](#b122) that helps
to find out which of the 8 is the best. They never change, and all CPUs share them.

## Decode tables

@@ 1-10
@anchor ch-internal
@anchor ch-internal--head
Only two includes. A small program that [creates the tables](book:#ch-codes--kernel) at build time uses
this header too, and there most of the kernel's headers don't exist.

@@ 11-25
Take the length values: their longest code has 8 bits, so take the next 8 bits of the stream as an
index. If the code is shorter, some of these bits belong to whatever comes after it. And that could be
anything.

So the entry is simply repeated for each possibility. A code with 3 bits has 32 entries, for all
combinations of the 5 other bits. No matter what follows, the lookup finds the right symbol, and also
says "only 3 of the bits were mine". The other tables work in the same way, just with 11 bits for the
tokens and 10 for the literals.
@anim table From code lengths to a decode table and back
@more {#ch-internal--decode-tables} Example: the length values 64 to 127
They have the common symbol 18, with the code `{{val.code.18}}`. This is its entry:

| bits | field | symbol 18 |
| --- | --- | --- |
| 0 to 3 | the code's length | {{val.len.18}} |
| 4 to 7 | extra bits after the code | {{ch07.val18.extra}} |
| 8 to 15 | the value, or 1 if there are extra bits | {{ch07.val18.base}} |

The code has {{val.len.18}} of the 8 bits, so there are {{ch07.val18.entries}} identical entries
`{{ch07.val18.entry}}`, from {{ch07.val18.first}} to {{ch07.val18.last}}. The decoder skips the code,
reads 6 more bits, and the value is $2^6$ plus these bits.

Why isn't the 64 in the entry? It would fit, but the base of the largest symbol would not: that is 8192,
and then an entry needs 32 bits. But all these bases are powers of 2, and the exponent is already there,
it is the number of extra bits. So 8 bits are enough, and the table is half as large.
@assert ch07.val18.base == 1 and ch07.val18.extra == 6 and ch07.size.value_decode == 512
@end

@@ 26-29
Only 26 of the 32 entries are used. But with a power of 2, a simple mask is a proof that the index is
valid.
@more {#ch-internal--masks} What a mask is good for that does nothing
The kernel can be built with checks for wrong shifts and wrong indexes. Then the compiler adds a branch
wherever it can't prove that everything is right. With `x & 31` it can: the result is always below 32.

A normal compiler run removes the mask again when it is useless, e.g. for shifts, because the CPU does
the same anyway. So it costs nothing, and builds with the checks get clearly faster ([chapter
3](#ch-cpu--ubsan)).
@end

@@ 30-39
How code and length are packed for the encoder. It knows the symbol, so nothing has to be repeated here:
one symbol, one entry.

24 bits for the code is a lot, as the longest one in the tables has 11. The reason is the escape: a
token without a code is sent as the escape and 12 more bits, and the encoder's table has both as [one
long code](#b113).
@more {#ch-internal--token-table} Three examples
| token | what it is | code | length | `enc` |
| --- | --- | --- | --- | --- |
| 49 | 1 literal, match of 7, repeat offset | `{{tok.code.49}}` | {{tok.len.49}} | `{{ch07.tok.49.enc}}` |
| 3072 | the escape | `{{tok.code.3072}}` | {{tok.len.3072}} | `{{ch07.tok.3072.enc}}` |
| 1797 | 5 literals, match of 20, class 3 | none, sent as the escape and 1797 | 16 | `{{ch07.tok.1797.enc}}` |
@assert tok.len[1797] == 0 and ch07.tok[49].c == 0 and int(F("ch07.tok.1797.enc"), 16) == 16 << 24 | 3 << 12 | 1797 and tok.len[3072] == 4

The first one looks strange, because its code is 0. But it has {{tok.len.49}} bits, and
`{{tok.code.49}}` is a perfectly valid code. It is the first of all codes, for the most frequent token.
@end
@more {#ch-internal--value-table} And a length value
For symbol 18 it is `{{ch07.val18.enc}}`: the length {{val.len.18}} at the top, and the code
`{{val.code.18}}` at the bottom.
@end

## The token entry

@@ 40-47
Each field in the entry must be large enough for the largest value. If someone changes the format, e.g.
for longer matches, this tells them immediately when a field is too small.

@@ 48-62
This is the entry that the decoder gets for a token. Everything is ready:

- **How to get the offset.** Shift left by `N` to remove the code, shift right by `BACK` to get just the
  bits of the offset, shift left by `SHIFT` if it has to be multiplied by 2 or 8.
- **How far to go**, `DROP`: code and offset together.
- **How many literals, and how long the match is.**
- **Two flags**: is there a length value, and is this the escape?

The same three shifts work for each class of offset. So there is no `if` for the class. The entry has
different numbers in it instead ([an
example](#ch-internal--token-2098-two-literals-a-match-of-7-16-bytes-back)).
@more {#ch-internal--token-entry} The 32 bits in a figure
Token 2098 is 2 literals, 7 bytes of match, and an offset that is a multiple of 8. Below it the escape,
which needs only two of the fields.

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 230" role="img" aria-label="The 32 bits of a token table entry: escape, value flag, an unused bit, ml, ll, drop, shift, back and n, with the bits of token 2098 and of the escape">
  <g font-size="11" text-anchor="middle">
    <text x="50" y="14">31</text><text x="70" y="14">30</text><text x="90" y="14">29</text>
    <text x="110" y="14">28</text><text x="210" y="14">23</text><text x="230" y="14">22</text>
    <text x="290" y="14">19</text><text x="310" y="14">18</text><text x="390" y="14">14</text>
    <text x="410" y="14">13</text><text x="430" y="14">12</text><text x="450" y="14">11</text>
    <text x="550" y="14">6</text><text x="570" y="14">5</text><text x="670" y="14">0</text>
  </g>
  <g stroke="currentColor" stroke-width="1">
    <rect x="40" y="22" width="20" height="30" class="fill-mark"/>
    <rect x="60" y="22" width="20" height="30" class="fill-sheet"/>
    <rect x="80" y="22" width="20" height="30" fill="none"/>
    <rect x="100" y="22" width="120" height="30" class="fill-sheet"/>
    <rect x="220" y="22" width="80" height="30" class="fill-sheet"/>
    <rect x="300" y="22" width="100" height="30" class="fill-acc"/>
    <rect x="400" y="22" width="40" height="30" class="fill-acc"/>
    <rect x="440" y="22" width="120" height="30" class="fill-acc"/>
    <rect x="560" y="22" width="120" height="30" class="fill-acc"/>
  </g>
  <g font-size="12" text-anchor="middle">
    <text x="50" y="42" class="on-fill">E</text><text x="70" y="42">V</text><text x="90" y="42">-</text>
    <text x="160" y="42">ML</text><text x="260" y="42">LL</text><text x="350" y="42" class="on-fill">DROP</text>
    <text x="420" y="41" class="on-fill" font-size="10">SHIFT</text><text x="500" y="42" class="on-fill">BACK</text><text x="620" y="42" class="on-fill">N</text>
  </g>
  <g font-size="11">
    <text x="4" y="82">2098</text>
    <text x="4" y="164">esc</text>
  </g>
  <g stroke="currentColor" stroke-width="1" fill="none">
    <rect x="40" y="66" width="640" height="24"/>
    <rect x="40" y="148" width="640" height="24"/>
    <line x1="100" y1="66" x2="100" y2="90"/><line x1="220" y1="66" x2="220" y2="90"/>
    <line x1="300" y1="66" x2="300" y2="90"/><line x1="400" y1="66" x2="400" y2="90"/>
    <line x1="440" y1="66" x2="440" y2="90"/><line x1="560" y1="66" x2="560" y2="90"/>
    <line x1="60" y1="66" x2="60" y2="90"/><line x1="80" y1="66" x2="80" y2="90"/>
    <line x1="100" y1="148" x2="100" y2="172"/><line x1="220" y1="148" x2="220" y2="172"/>
    <line x1="300" y1="148" x2="300" y2="172"/><line x1="400" y1="148" x2="400" y2="172"/>
    <line x1="440" y1="148" x2="440" y2="172"/><line x1="560" y1="148" x2="560" y2="172"/>
    <line x1="60" y1="148" x2="60" y2="172"/><line x1="80" y1="148" x2="80" y2="172"/>
  </g>
  <g font-size="12" text-anchor="middle">
    <text x="50" y="83">{{ch07.tok.2098.bits.escape}}</text><text x="70" y="83">{{ch07.tok.2098.bits.value}}</text><text x="90" y="83">{{ch07.tok.2098.bits.free}}</text>
    <text x="160" y="83">{{ch07.tok.2098.bits.ml}}</text><text x="260" y="83">{{ch07.tok.2098.bits.ll}}</text><text x="350" y="83">{{ch07.tok.2098.bits.drop}}</text>
    <text x="420" y="83">{{ch07.tok.2098.bits.shift}}</text><text x="500" y="83">{{ch07.tok.2098.bits.back}}</text><text x="620" y="83">{{ch07.tok.2098.bits.n}}</text>
  </g>
  <g font-size="12" text-anchor="middle" class="acc">
    <text x="160" y="108">ml {{ch07.tok.2098.ML}}</text><text x="260" y="108">ll {{ch07.tok.2098.LL}}</text><text x="350" y="108">{{ch07.tok.2098.DROP}}</text>
    <text x="420" y="108">{{ch07.tok.2098.SHIFT}}</text><text x="500" y="108">{{ch07.tok.2098.BACK}}</text><text x="620" y="108">{{ch07.tok.2098.N}}</text>
  </g>
  <g font-size="11">
    <text x="40" y="128">{{ch07.tok.2098.entry}}: a {{tok.len.2098}}-bit code, then 5 offset bits, the offset is them times 8</text>
  </g>
  <g font-size="12" text-anchor="middle">
    <text x="50" y="165">{{ch07.tok.3072.bits.escape}}</text><text x="70" y="165">{{ch07.tok.3072.bits.value}}</text><text x="90" y="165">{{ch07.tok.3072.bits.free}}</text>
    <text x="160" y="165">{{ch07.tok.3072.bits.ml}}</text><text x="260" y="165">{{ch07.tok.3072.bits.ll}}</text><text x="350" y="165">{{ch07.tok.3072.bits.drop}}</text>
    <text x="420" y="165">{{ch07.tok.3072.bits.shift}}</text><text x="500" y="165">{{ch07.tok.3072.bits.back}}</text><text x="620" y="165">{{ch07.tok.3072.bits.n}}</text>
  </g>
  <g font-size="12" text-anchor="middle" class="mark">
    <text x="50" y="190">esc</text><text x="350" y="190">{{ch07.tok.3072.DROP}}</text>
  </g>
  <g font-size="11">
    <text x="40" y="214">{{ch07.tok.3072.entry}}: drop the escape's {{tok.len.3072}} bits, then read the token in 12 bits</text>
  </g>
</svg>
</div>
<figcaption>A token table entry: bits 0 to 18 tell the decoder how to cut the offset out of the bitstream, bits 19 to 28 are the lengths, the top bits flags.</figcaption>
</figure>
@end
@more {#ch-internal--token-entry-measured} Was that worth twice the size?
An entry could be half as large, with just the token and the length of its code. The decoder would then
take the token apart by itself, for each sequence.

Nearly a third of all instructions in the loop were just for that, when it was still done this way. On a
small core, which has to do one thing after the other, this is time. A larger table takes more room in
the cache, so this could have been a bad trade. It was measured, and it was not
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#seqlzs-decoder-for-an-in-order-core-15-fewer-instructions-07-to-08-µs-less-at-cold-p99-on-the-a55-kept)).
@end

@@ 63-77
Gets the fields out of an entry.
@more {#ch-internal--examples} Try it: print the entry of a token
```c
#include <stdio.h>
#include "seqlz.h"

int main(void)
{
	unsigned int s = 2098, n = seqlz_default_lengths.token[s];
	u32 e = token_entry(s, n);

	printf("%#010x n %u back %u shift %u drop %u ll %u ml %u value %u\n",
	       e, TOK_N(e), TOK_BACK(e), TOK_SHIFT(e), TOK_DROP(e), TOK_LL(e),
	       TOK_ML(e), (e >> TOK_VALUE_AT) & 1);
	return 0;
}
```
@program ch07-entry

Build it from the repository's root with `gcc -O2 -Isrc t.c`. It prints

@output ch07-entry
@end

@@ 78-93
Creates an entry. This is used in two places: when the tables are built, and in the decoder for tokens
without a code. For these the table has no entry, so it's made on the fly.

`(64U - raw_bits) & 63U` is a small trick. An offset without any bits, the repeat offset, would need a
shift by 64, which isn't allowed. With the mask it becomes 0. And no other class ever has 0 there, so
the decoder can use it to ask "is this a repeat offset?"
@more {#ch-internal--token-entry-code} Why is the match length stored with the minimum of 4 added?
In the token it is stored without it, because this saves a bit. In the entry there is enough room, so it
already has the real length. This is one addition less for each sequence.
@end
@more {#ch-internal--a-class-3-token-and-one-with-a-length-value} Two tokens that differ only in the flag
Token 1552 has no literals, and 5 bytes with any offset. Its entry is `{{ch07.tok.1552.entry}}`.

Token 1567 is the same but with "15 or more" literals, `{{ch07.tok.1567.entry}}`. Bit 30 is set, and so
the decoder [leaves the fast path](#ch-decode--fast) and reads how many it really are.
@assert ch07.tok[1567].value == 1 and ch07.tok[1552].value == 0
@end

## The tables

@@ 94-102
For literals the length is at the bottom, not at the top as for the others. The reason is how [the
encoder uses it](book:#ch-literals-enc--lit_put-one-code-into-an-accumulator). It adds up whole entries
to get the sum of the lengths, and doesn't care about the garbage above.

And 16 bits are enough here, as a literal has no escape. The table has half the size, so there are fewer
cache lines to load for a page.

@@ 103-107
The table for one literal code, in both directions. An entry for the decoder has only the literal and the
length of its code.
@more {#ch-internal--lit-table} Example: the letter `e`
In table 0, which is one for text, `e` has the code `{{lit.0.code.101}}`, {{lit.0.len.101}} bits. So
{{ch07.lit_e.entries}} entries of `decode` have the value `{{ch07.lit_e.entry}}`: `65` is the letter,
and `04` the length.

For the encoder it is `{{ch07.lit_e.enc}}`. The code 1 is above the 6 bits of the length, and this is 64,
plus 4 for the length.
@assert lit[0].len[0x65] == 4 and ch07.lit_e.c == 1 and int(F("ch07.lit_e.enc"), 16) == 64 + 4
@end

@@ 108-112
What the decoder needs for the sequences, and nothing else. Both tables are next to each other, so that
[one loop](#ch-dec-basics--prefetch) can load them into the cache.

@@ 113-121
@anchor ch-internal--uncoded
The encoder's tables. The one for the token has all 3072 tokens, also those that have no code. For them it
has the escape and the token's number, already put together. So the encoder doesn't have to know that there
is such a thing as an escape. It just writes the bits.

With 0 for these tokens it would have to check each time. This is a branch that depends on the data, and
[those are expensive](#ch-cpu--branches).

@@ 122-128
Which of the 8 tables is the best for a page? For that one has to add up the code lengths of the
literals, for each table. But the encoder needs only one addition for each literal it looks at, because
all 8 lengths are packed into one number.

How this is used is explained [in the encoder](book:#ch-literals-enc--lanes).
@more {#ch-internal--lit-cost} Example: two literals, one addition
<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 170" role="img" aria-label="The lit_cost words of bytes 0x00 and 0x65, eight 8-bit lanes each, and their sum, where lane 4 is the smallest">
  <g font-size="11">
    <text x="230" y="16" text-anchor="middle">table 7</text>
    <text x="290" y="16" text-anchor="middle">table 6</text>
    <text x="350" y="16" text-anchor="middle">table 5</text>
    <text x="410" y="16" text-anchor="middle">table 4</text>
    <text x="470" y="16" text-anchor="middle">table 3</text>
    <text x="530" y="16" text-anchor="middle">table 2</text>
    <text x="590" y="16" text-anchor="middle">table 1</text>
    <text x="650" y="16" text-anchor="middle">table 0</text>
    <text x="230" y="30" text-anchor="middle">bits 63..56</text>
    <text x="650" y="30" text-anchor="middle">bits 7..0</text>
  </g>
  <g font-size="12">
    <text x="4" y="55">lit_cost[0x00]</text>
    <text x="4" y="69" font-size="11">{{ch07.lit_cost.0}}</text>
    <text x="4" y="97">+ lit_cost[0x65]</text>
    <text x="4" y="111" font-size="11">{{ch07.lit_cost.101}}</text>
    <text x="4" y="147">= the sums</text>
    <text x="4" y="161" font-size="11">{{ch07.lit_cost.sum}}</text>
  </g>
  <g stroke="currentColor" stroke-width="1">
    <rect x="200" y="40" width="480" height="30" class="fill-sheet"/>
    <rect x="200" y="82" width="480" height="30" class="fill-sheet"/>
    <rect x="200" y="132" width="480" height="30" class="fill-paper"/>
    <rect x="380" y="132" width="60" height="30" class="fill-acc"/>
    <line x1="260" y1="40" x2="260" y2="70"/><line x1="320" y1="40" x2="320" y2="70"/>
    <line x1="380" y1="40" x2="380" y2="70"/><line x1="440" y1="40" x2="440" y2="70"/>
    <line x1="500" y1="40" x2="500" y2="70"/><line x1="560" y1="40" x2="560" y2="70"/>
    <line x1="620" y1="40" x2="620" y2="70"/>
    <line x1="260" y1="82" x2="260" y2="112"/><line x1="320" y1="82" x2="320" y2="112"/>
    <line x1="380" y1="82" x2="380" y2="112"/><line x1="440" y1="82" x2="440" y2="112"/>
    <line x1="500" y1="82" x2="500" y2="112"/><line x1="560" y1="82" x2="560" y2="112"/>
    <line x1="620" y1="82" x2="620" y2="112"/>
    <line x1="260" y1="132" x2="260" y2="162"/><line x1="320" y1="132" x2="320" y2="162"/>
    <line x1="380" y1="132" x2="380" y2="162"/><line x1="440" y1="132" x2="440" y2="162"/>
    <line x1="500" y1="132" x2="500" y2="162"/><line x1="560" y1="132" x2="560" y2="162"/>
    <line x1="620" y1="132" x2="620" y2="162"/>
    <line x1="200" y1="122" x2="680" y2="122"/>
  </g>
  <g font-size="13" text-anchor="middle">
    <text x="230" y="60">{{lit.7.len.0}}</text><text x="290" y="60">{{lit.6.len.0}}</text><text x="350" y="60">{{lit.5.len.0}}</text>
    <text x="410" y="60">{{lit.4.len.0}}</text><text x="470" y="60">{{lit.3.len.0}}</text><text x="530" y="60">{{lit.2.len.0}}</text>
    <text x="590" y="60">{{lit.1.len.0}}</text><text x="650" y="60">{{lit.0.len.0}}</text>
    <text x="230" y="102">{{lit.7.len.101}}</text><text x="290" y="102">{{lit.6.len.101}}</text><text x="350" y="102">{{lit.5.len.101}}</text>
    <text x="410" y="102">{{lit.4.len.101}}</text><text x="470" y="102">{{lit.3.len.101}}</text><text x="530" y="102">{{lit.2.len.101}}</text>
    <text x="590" y="102">{{lit.1.len.101}}</text><text x="650" y="102">{{lit.0.len.101}}</text>
    <text x="230" y="152">{{ch07.lit_sum.7}}</text><text x="290" y="152">{{ch07.lit_sum.6}}</text><text x="350" y="152">{{ch07.lit_sum.5}}</text>
    <text x="410" y="152" class="on-fill">{{ch07.lit_sum.4}}</text><text x="470" y="152">{{ch07.lit_sum.3}}</text><text x="530" y="152">{{ch07.lit_sum.2}}</text>
    <text x="590" y="152">{{ch07.lit_sum.1}}</text><text x="650" y="152">{{ch07.lit_sum.0}}</text>
  </g>
</svg>
</div>
<figcaption>Two literals, 0x00 and 0x65, priced in all 8 literal tables with one 64-bit add; table {{ch07.lit_best}} codes them in {{ch07.lit_best_bits}} bits.</figcaption>
</figure>

A zero byte is very short in the tables 3, 4 and 6, which are for pages with many zeros. The `e` is short
in table 0. For the two together table {{ch07.lit_best}} is the best.
@assert lit[3].len[0] == lit[4].len[0] == lit[6].len[0] == 2 and min(lit[0].len[0], lit[1].len[0], lit[2].len[0], lit[5].len[0], lit[7].len[0]) > 2 and ch07.lit_best == 4
@end

@@ 129-133
All of them in one constant. They could also be calculated when the module is loaded. But then something
has to do it, before the first page, exactly once, on a machine with many CPUs. As a constant they are
simply there. And if there is a mistake in one, [it doesn't compile](book:#ch-codes--kernel).
@more {#ch-internal--tables} Which parts are really used?
{{size.tables|grp}} bytes sound like a lot for the cache. But one page needs only a few parts of it:

| field | offset | bytes | read by |
| --- | --- | --- | --- |
| `decode.token` | 0 | {{ch07.size.token_decode|grp}} | decoder, every sequence |
| `decode.value` | {{ch07.off.value_decode|grp}} | {{ch07.size.value_decode}} | decoder, long lengths |
| `enc.token` | {{ch07.off.token_enc|grp}} | {{ch07.size.token_enc|grp}} | encoder, every sequence |
| `enc.value` | {{ch07.off.value_enc|grp}} | {{ch07.size.value_enc}} | encoder, long lengths |
| `lit[0]` to `lit[7]` | {{ch07.off.lit|grp}} | $8 \times {{ch07.size.lit_table}} = {{ch07.size.lit|grp}}$ | decoder: one `decode`; encoder: one `enc` |
| (padding) | {{ch07.off.pad|grp}} | {{ch07.pad}} | |
| `lit_cost` | {{ch07.off.lit_cost|grp}} | {{ch07.size.lit_cost|grp}} | encoder, for a sample of the literals |

To read a page it's `decode` and one literal table, {{ch12.bytes_coded|grp}} bytes. That's a good part of
a 32 KiB L1 cache, but it fits. Each additional bit for the longest code would double one of these.
@assert ch12.bytes_coded == ch07.size.decode + ch07.size.lit_decode
@end
