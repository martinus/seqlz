# src/seqlz_codes.c

This file builds the tables. The format only has the *length* of each code, everything else is
calculated here: the codes that the encoder writes, and the tables in which the decoder looks them up.

It's not in the kernel image, and it doesn't run while seqlz compresses. A small program runs it once at
build time, and writes the finished tables [as C code](book:#ch-codes--kernel). So nobody cares if it is
fast. What matters is that a table is never wrong, because a wrong table is found only when the pages
are already broken. That's why there are more checks here than one would expect.

All of it is a single idea, used for each kind of table. In the order of the file:

1. [`first_codes()`](#b24) finds the first code of each length, and checks that the lengths make sense.
2. [`build_token()`](#b58) gives each symbol its code, and fills the part of the decode table that
   belongs to it.
3. Then the same for the [length values](#b90).
4. [`has_all_symbols()`](#b228) checks what the encoder needs in addition.

@more {#ch-codes--kernel} How the build and the kernel get the tables: `gen_seqlz_tables.c`
`tools/gen-tables/gen_seqlz_tables.c` is a small program that calls `seqlz_tables_build()` and prints
what it gets:

@listing tools/gen-tables/gen_seqlz_tables.c 1-{{ch15.kport.gen_main}}

The script `gen-tables.sh` compiles and runs it. The result is `seqlz_tables.c` with {{size.tables|grp}}
bytes of constant data, made from only {{ch08.length_bytes}} bytes of code lengths.

The kernel does it in the same way. This is nothing unusual, the tables for its CRC checksums are made
like this too. `port.py` puts this file and the program into one, `lib/seqlz/gen_seqlz_tables.c`, and
the kernel's Makefile runs it.

**Why not at boot?** An earlier version did this. But then each boot does the same work again, with
always the same result. And the kernel image isn't even smaller, as it had to reserve the memory for the
tables anyway. There's another advantage: when a table is wrong, the build stops. At boot it would be
too late.

**Why not check in the finished file?** It would be long, and nobody could review it. The code lengths
are short, and the program is easy to read.

The machine that builds the kernel can be different from the one that runs it, even with another byte
order. This is no problem because the program prints numbers, and not memory. CI compares the output of
a big endian machine with that of a PC.
@end
@intro 2
Level 2 has [8 literal tables](#b112) built in the same way, and [the code lengths packed
together](#b136), so that the encoder can compare all tables at once.
@intro 3
Level 3 needs [one more small code](#b155), with which a page describes its own table, and [a lookup
table](#b181) that decodes two code lengths at once.

## Lengths to codes

@@ 1-11
@anchor ch-codes
@anchor ch-codes--size
`seqlz.h` is included because the tests call `seqlz_tables_build()` as well, with other lengths and also
with wrong ones.

@@ 12-23
What the decoder has to know about a length value: where its range starts, and how many bits follow. For
symbol 18 the range is 64 to 127, so 64 and 6 bits. This is `0x4060`: the 64 is `0x40` in the upper
part, then the 6, and there is room for the length of the code in the last digit.
@more {#ch-codes--length-entry} Are 4 bits enough for the number of extra bits?
Yes, the last symbol is {{ch08.le_last_symbol}} and has {{ch08.le_last_extra}} of them. For symbol 18
the function returns `{{ch08.le.18}}` ([the layout of the entry](#ch-internal--decode-tables), [how
length values work](#ch-header--length-values)).
@assert ch08.le_last_symbol == 23
@end

@@ 24-49
The most important check of the file. Imagine the decode table as a shelf with 2048 places. A short code
takes many of them, a long one only a few. [In a complete code](book:#ch-compression--complete) all
places are taken, and each exactly once.

What if it isn't so?

- **Places are left:** some bits don't mean anything. The decoder would have to check for this in each
  lookup, forever.
- **Too many are taken:** the loops below would write behind the end of the table.

With this check here, both can't happen, and the decoder doesn't have to check anything.

The first `if` is there because `of_len` has only 16 entries, and a length could be any byte.
@more {#ch-codes--first-codes} Examples of wrong lengths
With 3 bits, the table has 8 places:

| lengths | `k` | |
| --- | --- | --- |
| 1, 1, 1 | $4 + 4 + 4 = 12$ | too many codes: code 2's range would be the entries 8 to 11 |
| 1, 2, 0 | $4 + 2 = 6$ | a gap: the indices starting with `11` belong to no code |
| 0, 0, 0 | 0 | no code at all |
| 1, 2, 4 | | $4 > 3$: returns before `k` is computed |

There is a test for each of these. The first check is really needed. Take a table that is correct, and
add one more symbol with a length of 12. The sum only looks at lengths up to 11, so it is still correct.
@end

@@ 50-57
Counting, basically. Codes of the same length are consecutive numbers. For the next length, go on where
the shorter ones have stopped, and append a 0 bit.

With the lengths A = 2, B = 1, C = 3, D = 3 you get B = `0`, A = `10`, C = `110`, D = `111`. As both
sides use the same rule, there is [no need to store the codes](book:#ch-compression--canonical-codes).
Deflate, which is used by `gzip` and PNG, does it like this too.
@more {#ch-codes--first-codes-ll} The same for a real table
The code lengths for the number of literals are `{{ch08.ll.lengths}}`. The shortest codes have 3 bits,
and there are 4 of them, for the symbols 0, 1, 16 and 17. The first code for each length:

| length | 3 | 4 | 5 | 6 | 7 | 8 |
| --- | --- | --- | --- | --- | --- | --- |
| first code | {{ch08.ll.next.3}} | {{ch08.ll.next.4}} | {{ch08.ll.next.5}} | {{ch08.ll.next.6}} | {{ch08.ll.next.7}} | {{ch08.ll.next.8}} |

There is no code with 7 bits, but the calculation doesn't care, and just goes on.
@assert (ll.codes_of[1], ll.codes_of[2], ll.codes_of[3], ll.codes_of[4], ll.codes_of[5], ll.codes_of[6], ll.codes_of[7], ll.codes_of[8]) == (0, 0, 4, 3, 6, 7, 0, 4) and ll.len[0] == ll.len[1] == ll.len[16] == ll.len[17] == 3
@assert tok.codes_of[3] == 0 and tok.codes_of[4] > 0 and ch08.tok.next[11] + tok.codes_of[11] == 2048
@end

## The builders

@@ 58-89
How to fill the table. The decoder takes the next 11 bits and uses them as an index, but it doesn't know
how many of them belong to the code. So a code with 4 bits has to be found with *any* 7 bits behind it.
These are 128 entries, and because the code is at the front, they are all next to each other.

The second loop is for the tokens that don't have a code. They get the code of the escape with the
token's number behind it, already put together. So the encoder doesn't even notice that a token is rare.
It takes what's in the table and writes it.
@anim table From code lengths to a decode table and back to symbols
@more {#ch-codes--build-token} Token 49 in numbers
It has the shortest possible code, `{{tok.code.49}}`, so it is at the very start:

```text
first index   {{ch07.tok.49.c}} << (11 - {{tok.len.49}})        = {{ch07.tok.49.first}}   {{tok.code.49}} 0000000
last index    (({{ch07.tok.49.c}} + 1) << (11 - {{tok.len.49}})) - 1  = {{ch07.tok.49.last}}   {{tok.code.49}} 1111111
{{ch07.tok.49.entries}} entries of {{ch07.tok.49.entry}}, bytes {{ch08.tok49.byte_first}} to {{ch08.tok49.byte_last}} of the table: {{ch08.tok49.lines}} cache lines of 64 bytes
```
@assert tok.len[49] == 4 and ch07.tok[49].c == 0

That's a sixteenth of the whole table for a single token. It looks like a waste, but it's the other way
round: because the token is so frequent, the decoder uses these few cache lines again and again.
@assert tok.codes_of[4] == 3 and tok.len[49] == tok.len[2097] == tok.len[3072] == 4 and ch08.tok.len4.bytes == 1536

Before 6th October 2026 the bits were read in the other order. Then the entries of a code are spread
over the whole table, and nearly each lookup needs another cache line ([chapter 3](#ch-cpu--msb-first)).
@end

@@ 90-111
@anchor ch-codes--build-values
The same for the length values, in smaller tables with 256 entries.

@@ 112-135
And again for the literals, with a symbol for each possible byte.

If you know deflate you might miss something here. It reads its bits from the other end, so a decoder
has to reverse each code before it can fill the table. We don't need that.
@more {#ch-codes--build-lit} An example from table 0
This is the table for text. The space and the `e` have the first two codes with 4 bits,
`{{lit.0.code.32}}` and `{{lit.0.code.101}}`. The space is first because its byte is the smaller number,
not because it's more frequent.
@assert ch08.lit[0].min == 4 and lit[0].len[32] == lit[0].len[101] == 4 and lit[0].codes_of[4] >= 2
@end

## Literal costs

@@ 136-154
@anchor ch-codes--lit-sets
The encoder wants to know [which of the 8 tables is the best](seqlz_compress_literals.c.html) for a
page. The obvious way is 8 loops over the literals, one for each table.

But a code length is a small number, and 8 small numbers fit into one `u64`. So `lit_cost` has for each
byte the length of its code in all 8 tables, side by side. The encoder adds these up, and [a single
addition](book:#ch-internal--lit-cost) counts for all the tables at once.

For the `e` this is `{{ch07.lit_cost.101}}`. The last two digits are for table 0, with {{lit.0.len.101}}
bits, and the first two for table 7, with {{lit.7.len.101}}.

## OWN and quad[]

@@ 155-180
@anchor ch-codes--own
Level 3 can store a table in the page, as [a list of code lengths](book:#ch-format--own). This list is
compressed as well, with one more Huffman code, and that one is always the same. It is called `OWN`, and
this here builds it.

Each of its 19 symbols must have a code, because no one knows in advance what a page needs.

@@ 181-212
This is for speed. To read a table of its own, the decoder has to read a lot of small codes, one after
the other. The frequent ones have only 2 or 3 bits, so often two of them fit into 8 bits. `quad[]` has
the answer for all 256 possibilities: which code lengths are these, how many bytes are skipped before
each, and where does it go on?

The loop does just what the decoder would do, one symbol after the other, until the 8 bits are used up
or something doesn't fit.
@more {#ch-codes--quad} Step by step with `0xd1`
In binary this is `{{own.q.d1.bits}}`:

| `pos` | `w` | symbol, code | what happens |
| --- | --- | --- | --- |
| 0 | `{{own.q.d1.bits}}` | {{own.q.d1.sym}}, `{{own.code.10}}` | a run, `nb = 1`, `run = 1`, `pos = 4` |
| 4 | `{{own.q.d1.w4}}` | 8, `{{own.code.8}}` | the length 9, `before[0] = 1`, `pos = end[0] = 6` |
| 6 | `{{own.q.d1.w6}}` | 9, `{{own.code.9}}` | the length 10, `before[1] = 0`, `pos = end[1] = 8` |
@assert own.q.d1.sym == 10 and own.code[8] == "00" and own.code[9] == "01" and own.q.d1.end1 == 6

So these 8 bits mean: skip 1 byte, then a byte with a code of 9 bits, then one with 10. Three symbols
with a single lookup.
@end

@@ 213-227
Puts the answer into 32 bits. When not even one length fits, only the top bit is set, and the decoder
has to do it [slowly](book:#ch-internal--own).

When there is just one length, `end[1]` is a copy of `end[0]`. So the decoder can go on from the second
one, and doesn't need an `if` to find out how many there were.
@more {#ch-codes--quad-entry} `0xd1` as a picture
@assert len(own.code[10]) == 4 and len(own.code[8]) == len(own.code[9]) == 2 and own.q.d1.symlen == 4 and len(own.q.d1.b.free) == 9 and int(own.q.d1.b.free, 2) == 0 and own.q.d1.b.all == own.q.d1.b.alone + own.q.d1.b.free + own.q.d1.b.run2 + own.q.d1.b.run1 + own.q.d1.b.end2 + own.q.d1.b.end1 + own.q.d1.b.l2 + own.q.d1.b.l1 and int(own.q.d1.b.all, 2) == int(own.q.d1.entry, 16)

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 262" role="img" aria-label="The 8 bits 0xd1 decoded with the code OWN into a run of 1, the length 9 and the length 10, and where build_own() puts them in the 32 bits of quad[0xd1]" font-size="12">
  <text x="10" y="16" font-weight="bold">k = 0xd1, the 8 bits {{own.q.d1.bits}}, read with decode[] symbol by symbol</text>
  <g class="mark"><rect x="184" y="34" width="176" height="30" class="fill-mark" fill-opacity="0.3" stroke="currentColor"/></g>
  <line x1="228" y1="59" x2="228" y2="64" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="272" y1="59" x2="272" y2="64" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="316" y1="59" x2="316" y2="64" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <text x="202.1" y="53.7" textLength="139.8" lengthAdjust="spacing" font-weight="bold" font-size="13">{{own.code.10}}</text>
  <g class="acc"><rect x="360" y="34" width="88" height="30" class="fill-acc" fill-opacity="0.3" stroke="currentColor"/></g>
  <line x1="404" y1="59" x2="404" y2="64" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <text x="378.1" y="53.7" textLength="51.8" lengthAdjust="spacing" font-weight="bold" font-size="13">{{own.code.8}}</text>
  <g><rect x="448" y="34" width="88" height="30" class="fill-sheet" stroke="currentColor"/></g>
  <line x1="492" y1="59" x2="492" y2="64" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <text x="466.1" y="53.7" textLength="51.8" lengthAdjust="spacing" font-weight="bold" font-size="13">{{own.code.9}}</text>
  <line x1="184" y1="64" x2="184" y2="72" stroke="currentColor"/>
  <text x="184" y="84" text-anchor="middle" font-size="11">0</text>
  <line x1="360" y1="64" x2="360" y2="72" stroke="currentColor"/>
  <text x="360" y="84" text-anchor="middle" font-size="11">{{own.q.d1.symlen}}</text>
  <line x1="448" y1="64" x2="448" y2="72" stroke="currentColor"/>
  <text x="448" y="84" text-anchor="middle" font-size="11">{{own.q.d1.end1}}</text>
  <line x1="536" y1="64" x2="536" y2="72" stroke="currentColor"/>
  <text x="536" y="84" text-anchor="middle" font-size="11">{{own.q.d1.end2}}</text>
  <text x="172" y="84" text-anchor="end" font-size="11" class="mut">pos</text>
  <g class="mark"><text x="272.0" y="102" text-anchor="middle" font-size="11">symbol {{own.q.d1.sym}}</text><text x="272.0" y="116" text-anchor="middle" font-size="11">a run of {{own.q.d1.run1}}</text></g>
  <g class="acc"><text x="404.0" y="102" text-anchor="middle" font-size="11">symbol 8</text><text x="404.0" y="116" text-anchor="middle" font-size="11">length {{own.q.d1.l1}}</text></g>
  <g><text x="492.0" y="102" text-anchor="middle" font-size="11">symbol 9</text><text x="492.0" y="116" text-anchor="middle" font-size="11">length {{own.q.d1.l2}}</text></g>
  <text x="10" y="150" font-weight="bold">quad[0xd1] = {{own.q.d1.entry}}, bit 31 on the left</text>
  <g><rect x="24" y="176" width="21" height="26" class="fill-paper" stroke="currentColor"/></g>
  <text x="30.9" y="193.3" textLength="7.2" lengthAdjust="spacing" font-weight="bold" font-size="12">{{own.q.d1.b.alone}}</text>
  <text x="34.5" y="220" text-anchor="middle" font-weight="bold">{{own.q.d1.alone}}</text>
  <text x="34.5" y="236" text-anchor="middle" font-size="10" class="mut">31</text>
  <text x="139.5" y="170" text-anchor="middle" font-size="10">unused</text>
  <g><rect x="45" y="176" width="189" height="26" class="fill-paper" stroke="currentColor"/></g>
  <line x1="66" y1="197" x2="66" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="87" y1="197" x2="87" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="108" y1="197" x2="108" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="129" y1="197" x2="129" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="150" y1="197" x2="150" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="171" y1="197" x2="171" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="192" y1="197" x2="192" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="213" y1="197" x2="213" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <text x="51.9" y="193.3" textLength="175.2" lengthAdjust="spacing" font-weight="bold" font-size="12">{{own.q.d1.b.free}}</text>
  <text x="139.5" y="236" text-anchor="middle" font-size="10" class="mut">30 to 22</text>
  <text x="265.5" y="170" text-anchor="middle" font-size="10">before[1]</text>
  <g><rect x="234" y="176" width="63" height="26" class="fill-paper" stroke="currentColor"/></g>
  <line x1="255" y1="197" x2="255" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="276" y1="197" x2="276" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <text x="240.9" y="193.3" textLength="49.2" lengthAdjust="spacing" font-weight="bold" font-size="12">{{own.q.d1.b.run2}}</text>
  <text x="265.5" y="220" text-anchor="middle" font-weight="bold">{{own.q.d1.run2}}</text>
  <text x="265.5" y="236" text-anchor="middle" font-size="10" class="mut">21 to 19</text>
  <text x="328.5" y="170" text-anchor="middle" font-size="10">before[0]</text>
  <g class="mark"><rect x="297" y="176" width="63" height="26" class="fill-mark" fill-opacity="0.3" stroke="currentColor"/></g>
  <line x1="318" y1="197" x2="318" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="339" y1="197" x2="339" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <text x="303.9" y="193.3" textLength="49.2" lengthAdjust="spacing" font-weight="bold" font-size="12">{{own.q.d1.b.run1}}</text>
  <text x="328.5" y="220" text-anchor="middle" font-weight="bold">{{own.q.d1.run1}}</text>
  <text x="328.5" y="236" text-anchor="middle" font-size="10" class="mut">18 to 16</text>
  <text x="402.0" y="170" text-anchor="middle" font-size="10">end[1]</text>
  <g><rect x="360" y="176" width="84" height="26" class="fill-sheet" stroke="currentColor"/></g>
  <line x1="381" y1="197" x2="381" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="402" y1="197" x2="402" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="423" y1="197" x2="423" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <text x="366.9" y="193.3" textLength="70.2" lengthAdjust="spacing" font-weight="bold" font-size="12">{{own.q.d1.b.end2}}</text>
  <text x="402.0" y="220" text-anchor="middle" font-weight="bold">{{own.q.d1.end2}}</text>
  <text x="402.0" y="236" text-anchor="middle" font-size="10" class="mut">15 to 12</text>
  <text x="486.0" y="170" text-anchor="middle" font-size="10">end[0]</text>
  <g class="acc"><rect x="444" y="176" width="84" height="26" class="fill-acc" fill-opacity="0.3" stroke="currentColor"/></g>
  <line x1="465" y1="197" x2="465" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="486" y1="197" x2="486" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="507" y1="197" x2="507" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <text x="450.9" y="193.3" textLength="70.2" lengthAdjust="spacing" font-weight="bold" font-size="12">{{own.q.d1.b.end1}}</text>
  <text x="486.0" y="220" text-anchor="middle" font-weight="bold">{{own.q.d1.end1}}</text>
  <text x="486.0" y="236" text-anchor="middle" font-size="10" class="mut">11 to 8</text>
  <text x="570.0" y="170" text-anchor="middle" font-size="10">len[1]</text>
  <g><rect x="528" y="176" width="84" height="26" class="fill-sheet" stroke="currentColor"/></g>
  <line x1="549" y1="197" x2="549" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="570" y1="197" x2="570" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="591" y1="197" x2="591" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <text x="534.9" y="193.3" textLength="70.2" lengthAdjust="spacing" font-weight="bold" font-size="12">{{own.q.d1.b.l2}}</text>
  <text x="570.0" y="220" text-anchor="middle" font-weight="bold">{{own.q.d1.l2}}</text>
  <text x="570.0" y="236" text-anchor="middle" font-size="10" class="mut">7 to 4</text>
  <text x="654.0" y="170" text-anchor="middle" font-size="10">len[0]</text>
  <g class="acc"><rect x="612" y="176" width="84" height="26" class="fill-acc" fill-opacity="0.3" stroke="currentColor"/></g>
  <line x1="633" y1="197" x2="633" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="654" y1="197" x2="654" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <line x1="675" y1="197" x2="675" y2="202" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <text x="618.9" y="193.3" textLength="70.2" lengthAdjust="spacing" font-weight="bold" font-size="12">{{own.q.d1.b.l1}}</text>
  <text x="654.0" y="220" text-anchor="middle" font-weight="bold">{{own.q.d1.l1}}</text>
  <text x="654.0" y="236" text-anchor="middle" font-size="10" class="mut">3 to 0</text>
  <text x="24" y="170" font-size="10">alone</text>
</svg>
</div>
<figcaption>The 8 bits <code>0xd1</code> decoded with <code>OWN</code>, and the fields of <code>quad[0xd1]</code> they fill, from the tables the build makes.</figcaption>
</figure>
@end

## Checks and the entry point

@@ 228-242
@anchor ch-codes--all-symbols
The decoder is happy with any complete code. When a symbol has no code, it will simply never see it.

For the encoder this is not enough. It gets any page, and must be able to write everything that's in
there. A token without a code can use the escape. But there is no escape for length values, so each must
have a code. A table without it would work for years, until this one page comes.

The length of the escape is checked too, because [the proof that a page always
fits](book:#ch-header--escape) needs it.

@@ 243-246
The same for the literals: each byte needs a code. Without this check it would be especially bad. A
missing code has length 0, so to the encoder the table would look *cheaper*, and it would choose it just
for the pages which it can't store.

@@ 247-249
One answer for everything. It doesn't say what's wrong, but it only fails when someone has trained new
tables.

@@ 250-266
All zero first, as the builders only write what they need. They skip symbols without a code, and
`lit_cost` is put together with `|=`.

When something fails, the tables are only half finished. That's fine, because then the build stops and
nobody uses them.
@more {#ch-codes--init} How it was before
Until 22nd October 2026, each program had to call `seqlz_tables_init()` before it could use seqlz.
Tables with a missing code were possible, and the encoder had to check for this in each block. Now they
[can't even be built](#ch-codes--kernel), and the check is gone.
@end

@@ 267-270
The 8 literal tables.

@@ 271-274
And `OWN` with its `quad[]`.

@@ 275-276
Finished.
