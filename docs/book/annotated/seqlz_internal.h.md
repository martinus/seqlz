# src/seqlz_internal.h

What the codec's own files share and nobody else needs: the compressor, `seqlz_compress.c`, and the
decompressor, `seqlz_decompress.c`, and from level 2 on the literal coder and decoder in
`seqlz_compress_literals.c` and `seqlz_decompress_literals.c`. The numbers of the levels are here too. The format's constants are in
[`seqlz_format.h`](seqlz_format.h.html), the tables' layout in [`seqlz_tables.h`](seqlz_tables.h.html),
and the API for the harness, tests and tools in [`seqlz.h`](seqlz.h.html). Most of the file is
constants with the reason for their value next to them. Level 1's part is the compressor's hash
table and per-CPU state, the token's number, and the prefetch of the decoder's tables; levels 2 and 3
have a block each at the end.

A reading order:

1. The compressor: [its hash table](#b39), [a token's number](#b45), its [length values](#b57) and
   [offset classes](#b77), and [its per-CPU state](#b100).
2. The decoder: [`seqlz_prefetch_lines()`](#b126), which asks for the tables before a page is decoded.
3. Level 2's block, [from line 158](#b158), and level 3's, [from line 208](#b208).
@more {#ch-header--compressor} The three levels side by side, measured
A **level** is what zram calls the knob a user sets per device, `level=` in
`/sys/block/zram0/algorithm_params` ([the backend](#ch-zram-glue--backend)). seqlz's three levels
write the same format, and one decoder reads them all:

| level | harness name | matcher | literals |
| --- | --- | --- | --- |
| 1 | `seqlz-1` | greedy | raw |
| 2, `SEQLZ_LEVEL_CODED` | `seqlz-2` | greedy | one of the 8 fixed tables, where it saves enough |
| 3, `SEQLZ_LEVEL_OWN` | `seqlz-3` | greedy | stored as deltas to earlier bytes of the page where that saves bytes; also a table of the page's own |

On the Mi 9T's Cortex-A76, in the phone's own kernel on 22nd December 2026, with 0.73 cold reads per page
written, level 1 stored a page of a phone session in 1071.1 bytes and took 15.7 µs for it, level 2 994.5
bytes and 16.8 µs, level 3 897.5 bytes and 20.4 µs
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)).
Level 3 had a matcher of its own until that day ([why it went](#ch-matcher--lazy)).
@end
@intro 2
Level 2's block of the file, [from line 158](#b158): the constants of the coded
literals, the decoder's scratch, and the two functions of the literal files that the main files call.
And [one member](#b112) of the compressor's state, the bytes where the literal coder writes its
streams.
@intro 3
Level 3's block, [from line 208](#b208): its minimum for coded literals, the records the
encoder writes for the deltas, and the two functions of level 3's literals. And [the member](#b116) of
the compressor's state that makes room for the work of a table of the page's own.

## The head of the file

@@ 1-16
The kernel's headers that this file uses itself. One of them is the interface, `linux/seqlz.h`: its
sizes of work memory are what the struct below has to fit. `seqlz_tables.h` brings `seqlz_format.h`
with it, so this one include gives the codec's files the format, the tables and the shared helpers.

## The levels

@@ 17-20
The number of a level is what zram's `level=` sets. Level 1 has no name here: it is what the code does
without a test of `level`.

@@ 21-28
Level 2's number, for the comparisons `level >= SEQLZ_LEVEL_CODED` and `level < SEQLZ_LEVEL_CODED`,
never `==`, so a higher level inherits what level 2 does. The assert ties it to the interface's
`SEQLZ_LEVEL_MAX`, which is `SEQLZ_LEVELS`: a build of level 2 or 3.

@@ 29-33
Level 3's number. The assert ties it to `SEQLZ_LEVEL_MAX`: level 3 is the top level of a build with
all three.

@@ 34-38
Two asserts that tie the format to the interface. The first: the block's size and its log2 are two
constants in two headers. The second: class 5's offsets are multiples of 8 sent in `SEQLZ_CLASS5_BITS`
bits, so they stay below `8 << 8 = 2048`, which has to be inside the block.

## Tokens, length values, offset classes

@@ 39-44
Each entry is a position in the page, so a `u16` is enough for blocks up to 64 KiB. 4096 entries of 2
bytes are one per position of a 4 KiB page, if the hash spread them perfectly. The measurements of 2048
and 8192 entries are in [`seqlz_match.h`](book:#ch-matcher--state).

@@ 45-56
A token is three fields in one number: `ll` in the low 4 bits, `ml - 4` in the next 5, the offset's
class above. Each field is capped, and a capped field means a length value follows in the bitstream.
E.g. 1 literal, a match of 7, class 0: `1 + (3 << 4) = 49`. 20 literals, a match of 100, class 3:
`15 + (31 << 4) + (3 << 9) = 2047`, both at their caps.

Only a sequence with a match has a token, so `ml` is at least 4 and `ml - SEQLZ_MIN_MATCH` never
wraps; the last sequence's `ml` of 0 would wrap, and `min()` would make it 31. gcc compiles each
`min()` to a conditional move, no branch.
@more {#ch-header--token-number} Tokens 49 and 2047 in the bitstream, and the line before 11th October
Token 49 is the sequence of an array of pointers, 1 literal and 7 bytes at the repeat offset
([the page of pointers](#ch-matcher--back)), with a {{tok.len.49}}-bit code. Token 2047 has both
fields at their caps, so both length values follow, `ll - 15 = 5` and `ml - 35 = 65`.
@assert ch06.tok[1].tok == 49 and ch06.tok[3].tok == 2047

Until 11th October 2026 the last sequence had a token, and the line was
`ml ? min(ml - 4, SEQLZ_ML_CAP) : 0`.
@end

@@ 57-76
`31 - __builtin_clz(v)` is the position of the highest set bit. The builtin is undefined for 0, but
`v` is at least 16 on that path. For `v = 100` it gives 6: symbol `12 + 6 = 18`, with 6 extra bits.

The builtins instead of the kernel's helpers: on x86-64 the kernel's `__ffs()` and `fls()` are inline
assembly, which the compiler can neither fold a constant through nor merge with the code around it.

gcc compiles it with one branch, for `v < 16`, and a `bsr`. That is fine here: the encoder calls it
only for the few sequences that have a length value.
@more {#ch-header--len-symbol} `seqlz_len_symbol()` on 100 and on 4059, bit by bit
`put_len_value()` calls it ([the encoder](#ch-encoder--put)) and writes the low `*extra_bits` bits of
`v` after the symbol's code. For `v = 100`, `{{ch06.lensym.100.bin}}`, the highest set bit is bit 6,
so the symbol is {{ch06.lensym.100.sym}}, and the 6 bits below it, {{ch06.lensym.100.low}}, follow.
The highest bit is not sent, the symbol says where it is.

The match of 4094 bytes in [the format's worked example](#ch-format--example) has
`ml - 35 = 4059`, symbol {{ch06.lensym.4059.sym}} and {{ch06.lensym.4059.extra}} plain bits.
@assert ch06.lensym[100].extra == 6 and ch04.ab.s[0].mlval == 4059 and ch04.ab.s[0].ml == 4094
@end
@more What the kernel's helpers did to the code
With the kernel's `__ffs()` and `fls()`, gcc wrote `seqlz_decode_literals()` and
`seqlz_code_literals()` in another shape (commit `e814b1c`). On the Mi 9T's 4.14 kernel, built with
clang, `CONFIG_FORTIFY_SOURCE` turned every 8- and 16-byte copy into a call: 63 calls to `memcpy()`
in one module of the codec (commit `48a7043`).
@end

@@ 77-99
Read the sum from 3: minus 1 below 256, minus 1 more for offset 2, plus 2 for a multiple of 8 below
2048 (`aligned`). E.g. offset 72 is `3 - 1 - 0 + 2 = 4`, offset 2 is `3 - 1 - 1 + 0 = 1`, offset 399
is 3. Offset 2048 is a multiple of 8 but not below 2048, so class 3.

`is_new` is a mask: `(off == last) - 1U` is 0 for the repeat offset and all ones otherwise, so `&
is_new` makes the class 0 without an `if`. `&` instead of `&&` for `aligned`: `&&` may skip its right
side, and compilers often keep that as a branch. Arithmetic and not a branch, because the classes of
consecutive matches follow no pattern a branch predictor could learn
([branches](book:#ch-cpu--branches)). gcc compiles the function for x86-64 without a jump.
@more {#ch-header--off-class} Which offsets each class takes, and the sum for 2, 72 and 399
The figure shows which offsets each class takes, and the sum for three offsets of
[chapter 5](#ch-trace)'s page, 2, 72 and 399. The class then picks its nibble of
`SEQLZ_RAW_NIBBLES`, the number of offset bits.
@assert ch06.off[2].cls == 1 and ch06.off[72].cls == 4 and ch06.off[399].cls == 3 and ch06.off[8].cls == ch06.off[24].cls == 4 and ch06.off[255].cls == ch06.off[15].cls == 2 and ch06.off[256].cls == ch06.off[2040].cls == 5 and ch06.off[2048].cls == ch06.off[4095].cls == 3 and ch06.class5_end == 2048

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 380" role="img" aria-label="The offsets of each class on an axis stretched below 256, then the class and the offset bits of the offsets 2, 72 and 399 computed as seqlz_off_class() does" font-size="12">
  <text x="10" y="10" font-size="11" class="mut">a new offset goes to</text>
  <line x1="430.0" y1="12" x2="430.0" y2="150" stroke="currentColor" stroke-width="0.8" stroke-dasharray="3 3" class="mut"/>
  <line x1="610.0" y1="12" x2="610.0" y2="150" stroke="currentColor" stroke-width="0.8" stroke-dasharray="3 3" class="mut"/>
  <text x="10" y="28">class 1, {{ch04.raw.1}} bit</text>
  <text x="10" y="54">class 2, {{ch04.raw.2}} bits</text>
  <text x="10" y="80">class 3, {{ch04.raw.3}} bits</text>
  <text x="10" y="106">class 4, {{ch04.raw.4}} bits</text>
  <text x="10" y="132">class 5, {{ch04.raw.5}} bits</text>
  <g class="acc"><circle cx="152.2" cy="24" r="4" fill="currentColor"/></g>
  <text x="162.2" y="28" font-size="11">only 2, sent as 2 &gt;&gt; 1</text>
  <rect x="151.1" y="43" width="278.9" height="14" class="fill-sheet" stroke="currentColor" stroke-width="0.8"/>
  <text x="438.0" y="54" font-size="11" class="halo">1 to 255, but 2 and the multiples of 8</text>
  <rect x="430.0" y="69" width="280.0" height="14" class="fill-sheet" stroke="currentColor" stroke-width="0.8"/>
  <text x="438.0" y="80" font-size="11">the rest from 256 to 4095</text>
  <g class="acc">
    <rect x="157.75" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="166.50" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="175.25" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="184.00" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="192.75" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="201.50" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="210.25" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="219.00" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="227.75" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="236.50" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="245.25" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="254.00" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="262.75" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="271.50" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="280.25" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="289.00" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="297.75" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="306.50" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="315.25" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="324.00" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="332.75" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="341.50" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="350.25" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="359.00" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="367.75" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="376.50" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="385.25" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="394.00" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="402.75" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="411.50" y="95" width="2" height="14" class="fill-acc"/>
    <rect x="420.25" y="95" width="2" height="14" class="fill-acc"/>
  </g>
  <text x="438.0" y="106" font-size="11" class="halo">8, 16, ..., 248, sent as off &gt;&gt; 3</text>
  <g class="acc"><rect x="430.0" y="121" width="180.0" height="14" class="fill-acc" fill-opacity="0.45" stroke="currentColor" stroke-width="0.8"/></g>
  <text x="422.0" y="132" font-size="11" text-anchor="end">256, 264, ..., 2040, sent as off &gt;&gt; 3</text>
  <line x1="150.0" y1="150" x2="710.0" y2="150" stroke="currentColor"/>
  <line x1="151.1" y1="150" x2="151.1" y2="155" stroke="currentColor"/>
  <text x="151.1" y="168" text-anchor="start">1</text>
  <line x1="430.0" y1="150" x2="430.0" y2="155" stroke="currentColor"/>
  <text x="430.0" y="168" text-anchor="middle">256</text>
  <line x1="610.0" y1="150" x2="610.0" y2="155" stroke="currentColor"/>
  <text x="610.0" y="168" text-anchor="middle">{{ch06.class5_end}}</text>
  <line x1="710.0" y1="150" x2="710.0" y2="155" stroke="currentColor"/>
  <text x="710.0" y="168" text-anchor="end">4095</text>
  <text x="10" y="168" font-size="11" class="mut">offset</text>
  <g class="mark"><path d="M152.2 149 l-4 -7 h8 z" fill="currentColor"/></g>
  <g class="mark"><path d="M228.8 149 l-4 -7 h8 z" fill="currentColor"/></g>
  <g class="mark"><path d="M444.4 149 l-4 -7 h8 z" fill="currentColor"/></g>
  <text x="10" y="188" font-size="11" class="mut">class 0 is any offset equal to last, the offset of the sequence before: no bits.</text>
  <g font-size="11" class="mut">
    <text x="30" y="222" text-anchor="end">off</text>
    <text x="64" y="222" text-anchor="middle">3</text>
    <text x="124" y="222" text-anchor="middle">off &lt; 256</text>
    <text x="204" y="222" text-anchor="middle">off == 2</text>
    <text x="290" y="222" text-anchor="middle">aligned</text>
    <text x="350" y="222" text-anchor="middle">class</text>
    <text x="470" y="222" text-anchor="middle">offset bits</text>
    <text x="628" y="222" text-anchor="middle">value sent</text>
  </g>
  <line x1="10" y1="229" x2="710" y2="229" stroke="currentColor" stroke-width="0.6" class="mut"/>
  <g class="mark"><text x="30" y="250" text-anchor="end" font-weight="bold">2</text></g>
  <text x="64" y="250" text-anchor="middle">3</text>
  <text x="94" y="250" text-anchor="middle">-</text>
  <text x="124" y="250" text-anchor="middle">{{ch06.off.2.lt256}}</text>
  <text x="164" y="250" text-anchor="middle">-</text>
  <text x="204" y="250" text-anchor="middle">{{ch06.off.2.eq2}}</text>
  <text x="247" y="250" text-anchor="middle">+ 2 *</text>
  <text x="290" y="250" text-anchor="middle">{{ch06.off.2.aligned}}</text>
  <text x="320" y="250" text-anchor="middle">=</text>
  <g class="acc"><text x="350" y="250" text-anchor="middle" font-weight="bold">{{ch06.off.2.cls}}</text></g>
  <text x="470" y="250" text-anchor="middle">nibble {{ch06.off.2.cls}}: {{ch06.off.2.raw}}</text>
  <text x="628" y="250" text-anchor="middle">2 &gt;&gt; {{ch06.off.2.shift}} = {{ch06.off.2.sent}}</text>
  <g class="mark"><text x="30" y="274" text-anchor="end" font-weight="bold">72</text></g>
  <text x="64" y="274" text-anchor="middle">3</text>
  <text x="94" y="274" text-anchor="middle">-</text>
  <text x="124" y="274" text-anchor="middle">{{ch06.off.72.lt256}}</text>
  <text x="164" y="274" text-anchor="middle">-</text>
  <text x="204" y="274" text-anchor="middle">{{ch06.off.72.eq2}}</text>
  <text x="247" y="274" text-anchor="middle">+ 2 *</text>
  <text x="290" y="274" text-anchor="middle">{{ch06.off.72.aligned}}</text>
  <text x="320" y="274" text-anchor="middle">=</text>
  <g class="acc"><text x="350" y="274" text-anchor="middle" font-weight="bold">{{ch06.off.72.cls}}</text></g>
  <text x="470" y="274" text-anchor="middle">nibble {{ch06.off.72.cls}}: {{ch06.off.72.raw}}</text>
  <text x="628" y="274" text-anchor="middle">72 &gt;&gt; {{ch06.off.72.shift}} = {{ch06.off.72.sent}}</text>
  <g class="mark"><text x="30" y="298" text-anchor="end" font-weight="bold">399</text></g>
  <text x="64" y="298" text-anchor="middle">3</text>
  <text x="94" y="298" text-anchor="middle">-</text>
  <text x="124" y="298" text-anchor="middle">{{ch06.off.399.lt256}}</text>
  <text x="164" y="298" text-anchor="middle">-</text>
  <text x="204" y="298" text-anchor="middle">{{ch06.off.399.eq2}}</text>
  <text x="247" y="298" text-anchor="middle">+ 2 *</text>
  <text x="290" y="298" text-anchor="middle">{{ch06.off.399.aligned}}</text>
  <text x="320" y="298" text-anchor="middle">=</text>
  <g class="acc"><text x="350" y="298" text-anchor="middle" font-weight="bold">{{ch06.off.399.cls}}</text></g>
  <text x="470" y="298" text-anchor="middle">nibble {{ch06.off.399.cls}}: {{ch06.off.399.raw}}</text>
  <text x="628" y="298" text-anchor="middle">399 &gt;&gt; {{ch06.off.399.shift}} = {{ch06.off.399.sent}}</text>
  <text x="10" y="331">SEQLZ_RAW_NIBBLES</text>
  <text x="10" y="347" font-size="11" class="mut">= {{ch06.RAW_NIBBLES}}</text>
  <rect x="170" y="316" width="60" height="24" class="fill-sheet" stroke="currentColor"/>
  <text x="200.0" y="333" text-anchor="middle" font-weight="bold">{{ch04.raw.5}}</text>
  <text x="200.0" y="356" text-anchor="middle" font-size="11">class 5</text>
  <text x="200.0" y="370" text-anchor="middle" font-size="11" class="mut">&gt;&gt; 20</text>
  <g class="acc"><rect x="230" y="316" width="60" height="24" class="fill-acc" fill-opacity="0.3" stroke="currentColor"/></g>
  <text x="260.0" y="333" text-anchor="middle" font-weight="bold">{{ch04.raw.4}}</text>
  <text x="260.0" y="356" text-anchor="middle" font-size="11">class 4</text>
  <text x="260.0" y="370" text-anchor="middle" font-size="11" class="mut">&gt;&gt; 16</text>
  <g class="acc"><rect x="290" y="316" width="60" height="24" class="fill-acc" fill-opacity="0.3" stroke="currentColor"/></g>
  <text x="320.0" y="333" text-anchor="middle" font-weight="bold">{{ch04.raw.3}}</text>
  <text x="320.0" y="356" text-anchor="middle" font-size="11">class 3</text>
  <text x="320.0" y="370" text-anchor="middle" font-size="11" class="mut">&gt;&gt; 12</text>
  <rect x="350" y="316" width="60" height="24" class="fill-sheet" stroke="currentColor"/>
  <text x="380.0" y="333" text-anchor="middle" font-weight="bold">{{ch04.raw.2}}</text>
  <text x="380.0" y="356" text-anchor="middle" font-size="11">class 2</text>
  <text x="380.0" y="370" text-anchor="middle" font-size="11" class="mut">&gt;&gt; 8</text>
  <g class="acc"><rect x="410" y="316" width="60" height="24" class="fill-acc" fill-opacity="0.3" stroke="currentColor"/></g>
  <text x="440.0" y="333" text-anchor="middle" font-weight="bold">{{ch04.raw.1}}</text>
  <text x="440.0" y="356" text-anchor="middle" font-size="11">class 1</text>
  <text x="440.0" y="370" text-anchor="middle" font-size="11" class="mut">&gt;&gt; 4</text>
  <rect x="470" y="316" width="60" height="24" class="fill-sheet" stroke="currentColor"/>
  <text x="500.0" y="333" text-anchor="middle" font-weight="bold">{{ch04.raw.0}}</text>
  <text x="500.0" y="356" text-anchor="middle" font-size="11">class 0</text>
  <text x="500.0" y="370" text-anchor="middle" font-size="11" class="mut">&gt;&gt; 0</text>
</svg>
</div>
<figcaption>The class <code>seqlz_off_class()</code> gives a new offset, on an axis stretched below 256, and its terms added up for the offsets 2, 72 and 399.</figcaption>
</figure>

| `off` | `aligned` | class | offset bits | value sent |
| --- | --- | --- | --- | --- |
| 2 | {{ch06.off.2.aligned}} | {{ch06.off.2.cls}} | {{ch06.off.2.raw}} | {{ch06.off.2.sent}} |
| 8 | {{ch06.off.8.aligned}} | {{ch06.off.8.cls}} | {{ch06.off.8.raw}} | {{ch06.off.8.sent}} |
| 255 | {{ch06.off.255.aligned}} | {{ch06.off.255.cls}} | {{ch06.off.255.raw}} | {{ch06.off.255.sent}} |
| 2040 | {{ch06.off.2040.aligned}} | {{ch06.off.2040.cls}} | {{ch06.off.2040.raw}} | {{ch06.off.2040.sent}} |
| 2048 | {{ch06.off.2048.aligned}} | {{ch06.off.2048.cls}} | {{ch06.off.2048.raw}} | {{ch06.off.2048.sent}} |
@assert ch06.off[8].cls == 4 and ch06.off[2048].cls == 3 and ch06.off[2].cls == 1 and ch06.off[2040].sent == 255

Offset 8 goes to class 4 in 5 bits, where class 2 could send it in 8. 2048 is a multiple of 8 beyond
class 5, so it is class 3. With `off == last` the class is 0 and no bits follow; `last` is 1 at the
start of a page, so a first match at offset 1, a run of one byte, is class 0 too. gcc 16.2.1 at `-O2`
for x86-64 compiles the function without a jump: `setcc` for the comparisons, an `add`, a `sub` and a
`lea` for the sum, a conditional move for the repeat offset.

::: try Print them yourself
```c
#include <stdio.h>
#include "seqlz.h"
int main(void)
{
	unsigned int raw, extra;
	unsigned int cls = seqlz_off_class(264, 1, &raw);
	unsigned int sym = seqlz_len_symbol(100, &extra);

	printf("0x%X %u %u\n", SEQLZ_RAW_NIBBLES, SEQLZ_LEN_SYMBOLS, SEQLZ_MAX_ESCAPE_LEN);
	printf("off 264: class %u, %u bits; v 100: symbol %u, %u bits\n", cls, raw, sym, extra);
	return 0;
}
```
@program ch06-print

`gcc -O2 -Isrc t.c && ./a.out` prints

@output ch06-print
:::
@end

## The compressor's state

@@ 100-111
The compressor's work memory, one per CPU, since zram compresses on every CPU at once. At level 1 it
is the matcher's hash table and nothing else, 8 KiB for 4 KiB pages. It is a union because levels 2
and 3 reuse those bytes once the matcher is through the page and the table is garbage
([level 2's member](#b112), [level 3's](#b116)).
@more {#ch-header--state} What lies where in `struct seqlz_state`
At level 1 the struct is the hash table, {{size.state}} bytes. A `static_assert` in
`seqlz_compress_literals.c` checks that the hash table alone has room for a page, so the union stays
{{size.state}} bytes at every level. Level 2's literal coder writes the coded streams there, in slots,
before it copies them over the raw literals in `dst`. Level 3 does the same, but where
`seqlz_delta_literals()` has written the literals' deltas there first, only 3 of the 8 slots fit behind them,
and the others go behind the page in `dst` ([where the slots go](#ch-literals-enc--asserts3)).
`struct own_work`, what the encoder needs for a page's own table, lies at byte {{own.enc.work_at}}, behind
the deltas ([own table](#ch-literals-enc--own)).

In a kernel without zram's split contexts the hash table and the decoder's scratch share one allocation
of 8 KiB per CPU; with the split they are two allocations of 8 KiB ([the backend](#ch-zram-glue--backend)).
@end

@@ 112-115
Level 2's member, the same bytes as a page of `u8`. Once the matcher is done, the literal coder writes
the coded streams there, in slots, and then copies them over the raw literals in `dst`, see
`code_slots()` ([the slots](book:#ch-literals-enc--overview)).

@@ 116-119
Level 3's member. `work` adds no byte: `(sizeof(u16) << SEQLZ_HASH_BITS) / sizeof(u64)` is the
table's size in `u64`s. What it adds is alignment. The `u16`s of the table align the union to 2
bytes, a `u64` to 8, and level 3 puts `struct own_work`, with `u32` members, behind the deltas in
`literals` ([what lies where](#ch-header--state)).

@@ 120-125
The end of the union and of the struct: one allocation per CPU, whatever the level.

## Prefetching the tables

@@ 126-139
When a swap-in comes, whatever ran since the last one may have pushed the decoder's tables out of the
caches, and each first lookup into a line is then a miss of about 100 ns. Prefetches issued back to
back let these misses overlap ([prefetches](book:#ch-cpu--prefetch)).

With `PREFETCH_STEP`, 512 bytes, per round, the token table takes {{ch12.tok.rounds}} rounds of 8 prefetches; the panel
has what one line per round cost. The comment's second paragraph belongs to `prefetch(end - 1)` in the
next block.
@anim misses A model of 8 cache misses, one after another or overlapped
@more {#ch-dec-basics--prefetch} Why the tables are prefetched, 8 lines at a time
The decoder looks things up in tables: one lookup in the token table, 8 KiB, per sequence, and for
coded literals, from level 2 on, one lookup per literal in a literal table of 2 KiB. Left alone, it
would pay the misses
one after the other, each time a lookup reaches a line that is not there yet. `prefetch(p)` says "the
line of `p` will be needed soon" and does not wait for it. Issued for every line of the tables at the
start, before the header is read, the trips to memory run at the same time, and by the time the loop
does its lookups most lines have arrived. `prefetch()` is `prfm` on arm64 and `prefetcht0` on x86-64,
the latter with a patch to the kernel ([`prefetch()` without SSE](#ch-compat--prefetch)); `L1_CACHE_BYTES` is the
line size, 64 on both.

The inner loop has constant bounds, and the compiler unrolls it to 8 prefetches in a row. The token
table takes {{ch12.tok.rounds}} rounds, each length table {{ch12.ll.rounds}} and a literal table
{{ch12.lit.rounds}}: {{ch12.lines_raw}} cache lines for a page with raw literals, {{ch12.lines_coded}},
{{ch12.kib_coded}} KiB, for one with coded literals, which prefetches the one literal table it uses. A
page with a table of its own prefetches none: it builds its table ([own table](#ch-literals-dec--own)).
@assert ch12.lines_coded - ch12.lines_raw == ch12.lit.cachelines

::: why 8 lines per round, not 1
With one line per round, the loop's add, compare and branch were more instructions than the
prefetches. On the Mi 9T's little Cortex-A55, 8 lines per round took the decoder from 16 809 to 16 547
instructions per page and from 16 676 to 16 247 cycles
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#seqlzs-decoder-for-an-in-order-core-15-fewer-instructions-07-to-08-µs-less-at-cold-p99-on-the-a55-kept)).
Measured again in October 2026, the plain loop made the big Cortex-A76 read pages with coded literals
cold in 8.15 to 8.84 µs over the rounds, against 7.38 to 7.99 µs for two builds with 8 lines
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#five-simplifications-measured-in-the-vm-and-on-the-phone-the-literal-streams-as-arrays-kept-four-not)).
Why 8 and not all 128 lines of the token table without a loop is not recorded.
:::

[Chapter 3](#ch-cpu--prefetch) has what the prefetches are worth on the A55, 14.5 µs per cold read. On
the A76 they once cost 1.2 µs, and for a while only in-order cores prefetched the token table. Since
10th October 2026 every core runs the same loop with the prefetch
([chapter 6](#ch-decisions--one-loop-for-all-cores)), and the cost did not show again: cold reads in
7.44 and 7.65 µs with it, 8.07 and 7.60 µs without, in two runs
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-kernel-copys-choices-measured-in-one-boot-and-on-the-phone--o3-kept-one-decode-loop-prefetch-no-__aligned64-no-load16)).
@end

@@ 140-151
The cast is there because the harness compiles this header as C++, where `void *` does not convert to
`const u8 *` by itself. The inner loop has constant bounds, and the compiler unrolls it to 8
`prefetch()` calls in a row: `prfm` on arm64, `prefetcht0` on x86-64.

`prefetch(end - 1)` covers a table that does not start a line. E.g. a table of 2048 bytes that starts 8
bytes into a line spans 33 lines; the loop asks for the lines of `p`, `p + 64`, ... `p + 1984`, 32
of them, and the last 8 bytes lie in the 33rd. Where `p` starts a line, `end - 1` is in a line the loop
asked for already, and the extra prefetch costs nothing.
@more {#ch-dec-basics--end-line} Which tables start inside a cache line
In `struct seqlz_tables` on a 64-bit build the token table is at offset {{ch12.tok.off}}, `ll.decode`
and `ml.decode` at {{ch12.ll.off|grp}} and {{ch12.ml.off|grp}}, {{ch12.ll.mod}} bytes past a
multiple of 64, and the literal tables at {{ch12.lit.off|grp}}, {{ch12.lit1.off|grp}} and so on,
{{ch12.lit.mod}} bytes past one. The harness aligns the struct to a page, so there the last
{{ch12.ll.tail}} entries of each length table and the last {{ch12.lit.tail}} of each literal table are
in a line of their own. The kernel's copy is one static object, which C aligns to its widest member,
the `u64` of `lit_cost`; a kernel build puts it at a multiple of 32 bytes with gcc for x86-64 and of 8
with gcc for arm64 and clang for x86-64. So there any table can start inside a line, and the literal
tables always do.
@assert ch12.ml.mod == ch12.ll.mod and ch12.tok.mod == 0 and ch12.ll.last_entry - ch12.ll.first_extra + 1 == ch12.ll.tail and ch12.lit.last_entry - ch12.lit.first_extra + 1 == ch12.lit.tail and ch12.lit.mod % 8 != 0

Until 11th October 2026 the decoder left that line out (#179). With canonical codes the last entries
belong to the longest codes, the rarest symbols, so it cost a miss only on a rare code.
`prefetch(end - 1)` is one `prefetch()` more per table; where the table starts a line, it asks for a
line the loop asked for already. Aligning the tables to 64 bytes instead would need a struct aligned to 64, which the tests and
tools that get it from `malloc()` do not have. On x86-64 the extra prefetch made no difference in a quick
bench; it was not measured on the phone (commit `bafef14`).
@end

@@ 152-157
The loop's last round prefetches up to `q + size - 64` only when `size` is a multiple of 512;
otherwise it would prefetch lines behind the table. These asserts stop the build if the token table
or a length table stops being one, e.g. with length codes of at most 6 bits: 64 entries of 4 bytes,
256 bytes. Level 2 adds [the same assert](#b189) for the literal tables. `sizeof_field(type, member)`
is the kernel's `sizeof(((type *)0)->member)`.

@@ 158-158
Level 2's constants, up to line 206.

## Coded literals

@@ 159-165
The encoder codes the literals only if `coded + coded_min < n - n / 16`: `n` literals, `coded` the
bytes of the 8 streams, and `coded_min` {{ch11.coded_min}}. E.g. 1000 literals may take at most
{{ch11.ex.1000.l2}} bytes coded, 100 literals at most {{ch11.ex.100.l2}}.

The minimum pays for a cost that does not shrink with the literals: a cold literal table and a second
pass over a buffer. [Why these bytes](book:#ch-literals-enc--51) has the measurements behind the
number. It also covers the larger header, at most 13 bytes more than the 2 of a page with raw
literals, `3 + 12`. A `static_assert` in `seqlz_compress_literals.c` checks that, because the coded
literals are written over the raw ones ([why that is safe](book:#ch-literals-enc--in-place)).

@@ 166-177
Coded literals are decoded into a buffer of their own first, all of them, before the loop over the
sequences starts. The loop then reads them as if they were raw, with the same 16-byte copies, so the
hot loop needs no second version. Such a copy can start at the last literal and read up to 15 bytes
past it. With raw literals the page's own bitstream lies there. In the buffer something has to lie
there too, and that is what the `SEQLZ_LIT_ROOM` bytes more are for.

The asserts tie the buffer to the interface: a caller allocates `SEQLZ_MEM_DECOMPRESS` bytes per CPU,
and this is where the two numbers must agree.

@@ 178-180
At level 3 the buffer has a second part, the decode table of a page's own literal table, behind the
literals ([why it lies there](book:#ch-literals-dec--own)).

@@ 181-183
A build without level 3 needs only the literals' part.

@@ 184-188
The decoder of the coded literals refills a stream with 8 bytes, then decodes several literals before
the next refill. 64 bits minus up to 7 bits already used in the first byte, minus one marker bit
([the sentinel](book:#ch-literals-dec--sentinel)), leave 56. With codes of at most 10 bits that is
`56 / 10 = 5` literals per stream and round, 40 for all 8 streams.

@@ 189-197
`LIT_STREAM_MAX` is the worst case of one stream: 512 literals of a 4 KiB page with 10-bit codes,
`(512 * 10 + 7) / 8 = 640` bytes. The first assert proves the stream's size field, at most 12 bits
wide, holds it, so the encoder needs no check per page.

The last assert is the literal tables' for `seqlz_prefetch_lines()`, as [the token's and the length
values'](#b152).

@@ 198-207
The two functions of the literal files that the main files call at level 2.
`seqlz_code_literals()` codes the literals with one of the fixed tables. `seqlz_decode_literals()`
decodes all coded literals into the scratch and returns where the bitstream starts. `delta` is for
level 3: it says whether the literals are differences to an earlier byte, and to which one.

## Deltas and a table of the page's own

@@ 208-208
Level 3's part of the file, up to line 227.

@@ 209-210
Level 3's minimum for coding the literals, {{ch11.coded_min_own}} instead of level 2's
{{ch11.coded_min}}, [`SEQLZ_LIT_CODED_MIN`](#b159): level 3 trades more time for bytes.
With a page's own table, the bytes of its description count as coded too. E.g. 1000 literals may
take at most {{ch11.ex.1000.l3}} bytes coded at level 3, against {{ch11.ex.1000.l2}} at level 2, and
100 literals {{ch11.ex.100.l3}} against {{ch11.ex.100.l2}}. The minimum also covers the header with the delta's byte, at most 14 bytes more
than the 2 of raw literals. [Why these bytes](book:#ch-literals-enc--51) has the measurements.

@@ 211-221
Level 3 decides on deltas once for the whole page, and only after the last sequence does it know which
delta is cheapest. For that it needs each literal's position and the offset of the sequence before,
which plain literals do not carry, so the encoder writes a 6-byte record for each sequence with
literals.

The records go into `dst` and not the state, because the state is the hash table until the matcher is
done. In `dst` they go behind the literals, from [`ENC_REC_AT`](seqlz_encoder.h.html#b234) up, where
only the bitstream competes for the room: a page whose records and bitstream do not both fit there is
matched again without records, and stored without deltas.
@more {#ch-encoder--records} What the records hold, and what they cost on the page of pointers
[`encode_seq()`](seqlz_encoder.h.html#b187) writes the records, and
[`seqlz_delta_literals()`](#ch-literals-enc--deltas) reads them once the page is matched. Each field
fits a `u16`, as a page's positions, lengths and offsets are at most 4096. The cost is room
in `dst`: on [the page of pointers](#ch-matcher--back), level 3 finds {{delta.ptr.n_lit}} literals in
{{delta.ptr.recs}} sequences, and their records take {{delta.ptr.rec_bytes|grp}} bytes more, out of the
{{delta.rec_room|grp}} that zram's two pages have behind `ENC_REC_AT` for records and bitstream.
@assert delta.ptr.rec_bytes == delta.rec * delta.ptr.recs
@end

@@ 222-227
Level 3's two functions of the literal coder: `seqlz_delta_literals()` turns the literals into deltas
after the matcher, `seqlz_code_own()` codes them, with a fixed table or the page's own.
`dst_cap` is how many bytes `d` has, for the 5 slots that
[may go behind the page](seqlz_compress_literals.c.html#b1015).

@@ 228-229
The end of the include guard.
