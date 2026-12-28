# src/seqlz_internal.h

What the compressor and the decompressor share, and nobody outside of the codec should see. Most of it
are constants, and the interesting question for each one is where the number comes from.

What you find here:

- [the levels](#b17), and which one codes the literals
- how a sequence becomes [a token](#b45), a [length value](#b57), and an [offset class](#b77)
- [the memory of the compressor](#b100), which is used for several things one after the other
- [prefetching](#b126) the decoder's tables
- the constants of [level 2](#b158) and [level 3](#b208)

What the format itself needs is in [`seqlz_format.h`](seqlz_format.h.html), and the tables are described
in [`seqlz_tables.h`](seqlz_tables.h.html).
@more {#ch-header--compressor} The three levels side by side
| level | harness name | matcher | literals |
| --- | --- | --- | --- |
| 1 | `seqlz-1` | greedy | raw |
| 2, `SEQLZ_LEVEL_CODED` | `seqlz-2` | greedy | one of the 8 fixed tables, where it saves enough |
| 3, `SEQLZ_LEVEL_OWN` | `seqlz-3` | greedy | stored as deltas to earlier bytes of the page where that saves bytes; also a table of the page's own |

All have the same matcher, and the same decoder reads them all. A higher level only does more with the
literals. Each one is a bit slower and makes the pages a bit smaller. zram can set it for each device
with `level=` in `/sys/block/zram0/algorithm_params` ([how](#ch-zram-glue--backend)).
@end
@intro 2
Level 2 needs a place where the streams are written, and a buffer for the decoder. Both are here: [a
second use](#b112) of the compressor's memory, and [the scratch buffer](#b166).
@intro 3
For level 3: [when literals are coded](#b209), [the records](#b211) for the deltas, and [yet another
use](#b116) of the compressor's memory.

## The head of the file

@@ 1-16
Only what is really needed. `linux/seqlz.h` is the public interface. It is included here so that the
numbers in it can be checked against the code.

## The levels

@@ 17-20
Level 1 has no name. It is just what happens when nothing else is requested.

@@ 21-28
The code always asks `level >= SEQLZ_LEVEL_CODED`, never `==`. So level 3 gets everything that level 2
does.

@@ 29-33
Level 3 is the last one. If somebody adds a level 4, this assert reminds them to look here.

@@ 34-38
Two checks at compile time. The first is for a number that is written down twice, in different headers.
The second makes sure that no offset class can go farther back than the size of a page.

## Tokens, length values, offset classes

@@ 39-44
How large should the hash table be? With 4096 entries, there is one for each position in a page. A
larger one finds a few more matches, but it has to be cleared for each page and needs more of the cache.
The [matcher's notes](book:#ch-matcher--state) have more about that.

@@ 45-56
Three numbers are packed into one: the literals in the lowest 4 bits, the match length in the next 5,
and the offset class above.

Long ones don't fit. Then the field gets its largest value, which means "this many or more", and the
rest follows as a length value.
@more {#ch-header--token-number} Two examples
- 1 literal, 7 bytes of match, the same offset as before: `1 + (3 << 4) = 49`. This is typical for
  [pointers](#ch-matcher--back), and so frequent that its code has only {{tok.len.49}} bits.
- 20 literals, 100 bytes of match, class 3: `15 + (31 << 4) + (3 << 9) = 2047`. Both fields are at their
  maximum, so two length values follow: 5 more literals, and 65 more bytes.
@assert ch06.tok[1].tok == 49 and ch06.tok[3].tok == 2047
@end

@@ 57-76
A length value can be anything up to a whole page. One code for each would be too many. So large values
are grouped: 16 to 31, 32 to 63, and so on. The symbol is the group, and the bits below the highest one
are sent as they are.

Finding the group means finding the highest bit, and CPUs have an instruction for that. Why
`__builtin_clz()`, when the kernel has `fls()`? On x86 that one is inline assembly, and the compiler
can't look inside to optimize the code around it.
@more {#ch-header--len-symbol} Two examples
- 100 is `{{ch06.lensym.100.bin}}`. The highest bit is bit 6, so the symbol is
  `12 + 6 = {{ch06.lensym.100.sym}}`, the group 64 to 127. The lower 6 bits follow,
  {{ch06.lensym.100.low}}.
- The match with 4094 bytes in [the `abab...` page](#ch-format--example): 35 are in the token, 4059 are
  left. Symbol {{ch06.lensym.4059.sym}}, and {{ch06.lensym.4059.extra}} bits.
@assert ch06.lensym[100].extra == 6 and ch04.ab.s[0].mlval == 4059 and ch04.ab.s[0].ml == 4094

The numbers 0 to 15 have a symbol each, and no additional bits.
@end

@@ 77-99
Which of the 6 classes does an offset belong to? This would be a chain of `if`s. But the offsets in a
page follow no pattern, so the CPU would often guess wrong.

So it is calculated. Each comparison gives 0 or 1, and these are added up in just the right way. The
result is a few simple instructions, and always the same ones.
@more {#ch-header--off-class} Which offsets are in which class
A small offset needs fewer bits. A multiple of 8 needs 3 fewer, because the lowest three are always
zero. In 64-bit programs these are very common.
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

Offset 8 is in class 4 and not in 2, because 5 bits are better than 8.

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
All the memory the compressor has, 8 KiB. It exists once per CPU, and stays allocated for as long as
zram is in use. So making it larger would cost memory also when nothing is swapped.

It is a `union`: the same bytes have several uses, one after the other. First they are the hash table.
When the matcher is done with the page nobody needs it any more, and then the literals can use it.
@more {#ch-header--state} The uses, one after the other
| when | level 1 | level 2 | level 3 |
| --- | --- | --- | --- |
| matching | hash table | hash table | hash table |
| then | | the slots of the 8 streams | the deltas in the first half, and in the second [what is needed for the page's own table](#ch-literals-enc--own) |
| then | | | the slots, wherever [there is room left](#ch-literals-enc--asserts3) |

The compiler checks that it all fits, with a few `static_assert`s in the files that use it.
@end

@@ 112-115
The second use, as bytes. The [slots](book:#ch-literals-enc--overview) of level 2 are here.

@@ 116-119
The third use. `u64` makes sure that the memory is aligned to 8 bytes, because level 3 puts a `struct`
into it.

@@ 120-125
Copies of literals nearly always take 16 bytes, also when there is only one. So the buffer for the
decoded literals has 16 more bytes behind them. For raw literals there is no such buffer, and at the end
of the input [the copy has to be careful](seqlz_decompress.c.html#b36).

## Prefetching the tables

@@ 126-139
A page is swapped in every now and then, and in between other programs use the cache. So when the
decoder starts, its tables are probably not in the cache. Each line has to come from memory, which takes
about as long as 1000 instructions.

The trick is to ask for all lines at once. The memory can deliver many of them at the same time, but
only if it is asked in time.
@anim misses A model of 8 cache misses, one after another or overlapped
@more {#ch-dec-basics--prefetch} Why this helps so much
Without prefetch, the decoder looks up a token, and finds that the line is not in the cache. It waits.
Then the next token needs another line. It waits again. Each of these waits is short, but there are many
of them.

`prefetch(p)` tells the CPU "I will need this soon", and returns immediately. The tables are the first
thing the decoder asks for, before it even looks at the page. When the loop starts, most of it has
arrived.

All lines are requested, although a page might not need each of them: {{ch12.lines_raw}} lines for a
page with raw literals, {{ch12.lines_coded}} with coded ones. Which ones are needed is only known when
it's too late.
@assert ch12.lines_coded - ch12.lines_raw == ch12.lit.cachelines

How much it is worth depends on the CPU. A small core waits for each miss, so there it was [one of the
largest improvements](#ch-decisions--prefetch). A large core can look ahead by itself, and for some time
only the small ones did the prefetch. Later it was measured again and made no difference there, so now
all cores do it
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#the-kernel-copys-choices-measured-in-one-boot-and-on-the-phone--o3-kept-one-decode-loop-prefetch-no-__aligned64-no-load16)).

::: why 8 lines per round, not 1
A simple loop would be: prefetch, add 64, compare, jump back. So of four instructions one does the work.
With 8 prefetches in a row it's 8 of 11. On the small core this can be measured
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#seqlzs-decoder-for-an-in-order-core-15-fewer-instructions-07-to-08-µs-less-at-cold-p99-on-the-a55-kept)).
:::
@end

@@ 140-151
Why the last `prefetch(end - 1)`? A table of 2048 bytes has 32 cache lines, but only if it starts
exactly at the beginning of one. If it starts in the middle it touches 33, and the loop would miss the
last.
@more {#ch-dec-basics--end-line} Can't the tables simply be aligned?
They could, but it is not enough to align the whole struct. The literal and the length tables don't
start at a multiple of 64 inside of it, so each of them would need its own padding. One more prefetch
per table is simpler.
@assert ch12.ml.mod == ch12.ll.mod and ch12.tok.mod == 0 and ch12.ll.last_entry - ch12.ll.first_extra + 1 == ch12.ll.tail and ch12.lit.last_entry - ch12.lit.first_extra + 1 == ch12.lit.tail and ch12.lit.mod % 8 != 0

It is also not very important. The last entries of a table belong to the longest codes, and these are
the rarest. For some time this line was missing, and on the PC no difference could be measured.
@end

@@ 152-157
The loop goes in steps of 512 bytes. If a table had another size, it would ask for memory that doesn't
belong to it. This is harmless, but useless.

@@ 158-158
From here on, everything is for coded literals.

## Coded literals

@@ 159-165
Coding must save more than that many bytes plus 1/16 of the literals. Otherwise the page is better off
with raw ones. The number was [found by measuring](book:#ch-literals-enc--51).

E.g. 1000 literals may take at most {{ch11.ex.1000.l2}} bytes when they are coded, and 100 literals at
most {{ch11.ex.100.l2}}.

@@ 166-177
The decoder's buffer. The literals of a page are decoded into it first, and then the loop reads them
from there as if they were raw. So there is no need for a second version of the loop. The price is one
page of memory for each CPU.

The assert compares it with what the public header tells the caller to allocate.

@@ 178-180
At level 3 there is also room for [the page's own table](book:#ch-literals-dec--own), behind the
literals.

@@ 181-183
Without level 3 this is not needed.

@@ 184-188
The reason for "5 literals between two refills", which you will find in the encoder and in the decoder.
The register has 64 bits, but up to 7 can already be used, and one is [the
marker](book:#ch-literals-dec--sentinel). So 56 are guaranteed, and that's 5 codes with 10 bits.

@@ 189-197
The largest stream that is possible: 512 literals, all with the longest code. This is 640 bytes and fits
into the 12 bits that the header can have for a size. So nobody has to check that while a page is
compressed.

@@ 198-207
The two functions that connect the main files with the ones for the literals.

## Deltas and a table of the page's own

@@ 208-208
The rest is for level 3.

@@ 209-210
The same limit as for level 2, only lower. Whoever selects level 3 wants smaller pages, also if this
takes a bit more time.

Here 1000 literals may take {{ch11.ex.1000.l3}} bytes instead of {{ch11.ex.1000.l2}}.

@@ 211-221
To make a delta one has to know where in the page a literal was. The matcher knows, but when it is done
this is lost: all the literals are packed together. So the encoder writes it down, 6 bytes for each
sequence.

Where to put these records? The compressor's memory is still the hash table at this time. So they go
into a part of the output buffer that is [not used yet](seqlz_encoder.h.html#b234).
@more {#ch-encoder--records} What is in a record
- **Where the literals start in the page.** To find the bytes before them.
- **How many there are.**
- **The offset of the sequence before.** This is needed for `SEQLZ_DELTA_LAST`.

The [page of pointers](#ch-matcher--back) has {{delta.ptr.recs}} of them, together
{{delta.ptr.rec_bytes}} bytes. They are never part of the compressed page.
@assert delta.ptr.rec_bytes == delta.rec * delta.ptr.recs
@end

@@ 222-227
The two steps of level 3 after the matcher: find a delta, and code the literals.

@@ 228-229
The end.
