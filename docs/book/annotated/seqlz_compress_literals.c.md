# src/seqlz_compress_literals.c

After the matcher is done, a page consists of literals and a bitstream. The bitstream is small already.
The literals are not, they are just bytes that didn't match anything. This file makes them smaller with
a Huffman code: frequent bytes get short codes.

Two questions decide everything here.

**Which code?** A code that is made for exactly this page would be the smallest, but making it takes
time, and it has to be stored in the page too. Level 2 uses one of 8 fixed tables that both sides
already know. It only has to find out which one is the best. Level 3 can also make its own.

**Is it worth it?** Each read of the page has to decode the literals again. Many pages have only a few
literals, or literals that look like random numbers. For these it is better to leave them as they are,
and to find that out as cheaply as possible.

The answer to both is the same: take a sample. Look at every {{ch11.sample.step}}th literal, add up how
long the codes would be with each table, and decide.

In the order it runs at level 2:

1. [`seqlz_code_literals()`](#b382) is the start.
2. [`lit_sample()`](#b273) picks the table, and [a rule](#b209) decides if the literals stay raw.
3. [`code_slots()`](#b310) writes the [8 streams](#b113), then [the header](#b345), and moves everything
   [to its place](#b362).

Level 3 has two more steps before that, [deltas](#b410) and [its own table](#b619), and uses the same
`code_slots()` at the end.
@more {#ch-literals-enc--example} An example page, before and after
The panels in this file use one example, the **page of letters**: {{ch11.letters}} random letters out of
`etaoinshrdlu` and the space, and after that only zeros. It starts with `{{ch11.first24}}`.

The matcher finds a single match, all the zeros. So there are {{ch11.n}} literals, and just {{ch11.bs}}
bytes of bitstream. Level 2 makes {{letters.coded.len}} bytes out of {{letters.len}}. Level 3 needs just
as many, because so few literals are not enough for a table of its own. But it looks at other literals
to choose, and takes table {{ch11.full.set}}.
@assert ch11.n == ch11.letters + 1 and ch11.off == 1

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 280" font-size="12" role="img" aria-label="dst before and after code_slots(): the raw literals are coded into 8 slots in the matcher's state, the streams are copied over the raw literals' old place, and the bitstream moves down behind them">
  <text x="20" y="22">dst after compress_block(): {{letters.len}} bytes, raw literals</text>
  <rect x="20" y="30" width="60" height="30" class="fill-sheet" stroke="currentColor"/>
  <text x="50" y="50" text-anchor="middle">{{ch11.raw.u16}}</text>
  <rect x="80" y="30" width="440" height="30" fill="none" stroke="currentColor"/>
  <text x="300" y="50" text-anchor="middle">{{ch11.n}} raw literals</text>
  <g class="acc">
    <rect x="520" y="30" width="80" height="30" class="fill-acc" stroke="currentColor" fill-opacity="0.25"/>
    <text x="560" y="50" text-anchor="middle">bitstream</text>
  </g>
  <text x="20" y="74" text-anchor="middle">0</text>
  <text x="80" y="74" text-anchor="middle">2</text>
  <text x="520" y="74" text-anchor="middle">{{ch11.raw.bs}}</text>
  <text x="600" y="74" text-anchor="middle">{{letters.len}}</text>

  <line x1="300" y1="78" x2="300" y2="106" stroke="currentColor"/>
  <path d="M296 100 L300 108 L304 100 Z" fill="currentColor"/>
  <text x="308" y="96">lit_streams()</text>
  <text x="20" y="104">st-&gt;literals</text>
  <rect x="170" y="110" width="270" height="30" class="fill-sheet" stroke="currentColor" stroke-dasharray="4 3"/>
  <text x="305" y="130" text-anchor="middle">8 slots, one stream each</text>

  <line x1="300" y1="140" x2="300" y2="196" stroke="currentColor"/>
  <path d="M296 190 L300 198 L304 190 Z" fill="currentColor"/>
  <text x="308" y="172">8-byte copies</text>

  <g class="acc">
    <line x1="560" y1="60" x2="490" y2="196" stroke="currentColor"/>
    <path d="M484 190 L489 199 L492 189 Z" fill="currentColor"/>
    <text x="536" y="130">memmove()</text>
  </g>

  <text x="20" y="194">dst after code_slots(): {{letters.coded.len}} bytes</text>
  <rect x="20" y="200" width="60" height="30" class="fill-sheet" stroke="currentColor"/>
  <text x="50" y="220" text-anchor="middle">{{ch11.u16}}</text>
  <rect x="80" y="200" width="30" height="30" class="fill-sheet" stroke="currentColor"/>
  <text x="95" y="220" text-anchor="middle">{{ch11.byte2}}</text>
  <rect x="110" y="200" width="60" height="30" class="fill-sheet" stroke="currentColor"/>
  <text x="140" y="220" text-anchor="middle">sizes</text>
  <rect x="170" y="200" width="35" height="30" fill="none" stroke="currentColor"/>
  <rect x="205" y="200" width="35" height="30" fill="none" stroke="currentColor"/>
  <rect x="240" y="200" width="35" height="30" fill="none" stroke="currentColor"/>
  <rect x="275" y="200" width="35" height="30" fill="none" stroke="currentColor"/>
  <rect x="310" y="200" width="35" height="30" fill="none" stroke="currentColor"/>
  <rect x="345" y="200" width="35" height="30" fill="none" stroke="currentColor"/>
  <rect x="380" y="200" width="35" height="30" fill="none" stroke="currentColor"/>
  <rect x="415" y="200" width="35" height="30" fill="none" stroke="currentColor"/>
  <text x="187" y="220" text-anchor="middle">s0</text>
  <text x="222" y="220" text-anchor="middle">s1</text>
  <text x="257" y="220" text-anchor="middle">s2</text>
  <text x="292" y="220" text-anchor="middle">s3</text>
  <text x="327" y="220" text-anchor="middle">s4</text>
  <text x="362" y="220" text-anchor="middle">s5</text>
  <text x="397" y="220" text-anchor="middle">s6</text>
  <text x="432" y="220" text-anchor="middle">s7</text>
  <g class="acc">
    <rect x="450" y="200" width="80" height="30" class="fill-acc" stroke="currentColor" fill-opacity="0.25"/>
    <text x="490" y="220" text-anchor="middle">bitstream</text>
  </g>
  <rect x="530" y="200" width="70" height="30" fill="none" stroke="currentColor" stroke-dasharray="2 3"/>
  <text x="565" y="220" text-anchor="middle">unused</text>
  <text x="20" y="244" text-anchor="middle">0</text>
  <text x="80" y="244" text-anchor="middle">2</text>
  <text x="110" y="244" text-anchor="middle">3</text>
  <text x="170" y="244" text-anchor="middle">{{ch11.q.0}}</text>
  <text x="205" y="244" text-anchor="middle">{{ch11.q.1}}</text>
  <text x="240" y="244" text-anchor="middle">{{ch11.q.2}}</text>
  <text x="275" y="244" text-anchor="middle">{{ch11.q.3}}</text>
  <text x="310" y="244" text-anchor="middle">{{ch11.q.4}}</text>
  <text x="345" y="244" text-anchor="middle">{{ch11.q.5}}</text>
  <text x="380" y="244" text-anchor="middle">{{ch11.q.6}}</text>
  <text x="415" y="244" text-anchor="middle">{{ch11.q.7}}</text>
  <text x="450" y="244" text-anchor="middle">{{ch11.q.8}}</text>
  <text x="530" y="244" text-anchor="middle">{{letters.coded.len}}</text>
  <text x="170" y="262" text-anchor="middle">q[0]</text>
  <text x="450" y="262" text-anchor="middle">q[8]</text>
</svg>
</div>
<figcaption>One page in dst before and after code_slots(), not to scale: the 8 streams are written into slots, copied over the raw literals' old place, and the bitstream moves down.</figcaption>
</figure>
@end
@more {#ch-literals-enc--bytes} The same page, byte by byte
```text
{{ch11.dump.0}}
{{ch11.dump.1}}
{{ch11.dump.2}}
{{ch11.dump.3}}
{{ch11.dump.4}}
{{ch11.dump.5}}
{{ch11.dump.6}}
{{ch11.dump.7}}
{{ch11.dump.8}}
{{ch11.dump.9}}
```
@assert ch11.dump_lines == 10

- `{{ch11.u16}}` is the header, little endian `{{ch11.u16hex}}`. The top bit says that the literals are
  coded, the rest is their number, {{ch11.n}}.
- `{{ch11.byte2}}`: table {{ch11.set}}, and the sizes have {{ch11.width}} bits each. Table {{ch11.set}}
  is one of those for text.
@assert ch11.set == 0 and lit[3].len[0x65] == 4 and lit[0].len[0x65] == 4 and letters.l3.len == letters.coded.len and ch11.n < own.enc.min_lits
- `{{ch11.sizes.hex}}`: the sizes of the 8 streams, {{ch11.sizes_comma}}.
- From byte {{ch11.q.0}} to {{ch11.q8hex}}: the streams. The first one starts with {{ch11.s0.codes5}},
  the codes of literals 0, 8, 16, 24 and 32.
- `{{letters.b.hex}}`: the bitstream, the same as before.

How was the table found? These are the sums for the {{ch11.sample.n}} sampled literals:

| table | bits of the sample | times {{ch11.sample.step}}, in bytes |
| --- | --- | --- |
| {{ch11.rank.0.table}} | {{ch11.rank.0.bits}} | {{ch11.rank.0.est}} |
| {{ch11.rank.1.table}} | {{ch11.rank.1.bits}} | {{ch11.rank.1.est}} |
| {{ch11.rank.2.table}} | {{ch11.rank.2.bits}} | {{ch11.rank.2.est}} |
| others | {{ch11.others.min}} to {{ch11.others.max}} | |

Two tables are equal here, and then the first one is used. With all the literals and not only a sample,
table {{ch11.full.set}} would have been a little bit better. A sample can be wrong, but not by much.
@assert F("ch11.rank.0.bits") == F("ch11.rank.1.bits") and F("ch11.rank.0.table") == ch11.set and ch11.full.set != ch11.set and ch11.full.bits < ch11.full.set_bits and ch11.sample.lhs < ch11.sample.rhs and ch11.rule.lhs + ch11.rule.gap == ch11.rule.rhs

::: try Compress a page of your own
In a scratch directory, with the repository's path in `$R` (`R=/path/to/seqlz`):

```c
#include <stdio.h>
#include "seqlz.h"

static struct seqlz_state st;
static u8 page[SEQLZ_BLOCK_SIZE], dst[2 * SEQLZ_BLOCK_SIZE];

int main(void)
{
	unsigned int k, len, seed = 1;

	for (k = 0; k < 200; k++) {
		seed = seed * 1103515245u + 12345u;
		page[k] = "etaoinshrdlu "[(seed >> 16) % 13];
	}
	len = seqlz_compress_block(&st, page, dst, sizeof(dst), 2);
	for (k = 0; k < len; k++)
		printf("%02x%c", dst[k], k % 16 == 15 ? '\n' : ' ');
	printf("\n%u bytes\n", len);
	return 0;
}
```
@program ch11-letters

Build it with `gcc -O2 -I$R/src ex.c $R/src/seqlz_*.c seqlz_tables.c`, where `$R` is the repository. The
tables are made with `$R/tools/gen-tables/gen-tables.sh seqlz_tables.c`. It prints the page above, and
at the end:

@output ch11-letters 10-11

With {{ch11.lraw}} letters instead of 200 there is too little to save and the literals stay raw. One
more, and they are coded.
@assert ch11.lraw < 200 and ch11.lraw_coded == 1
:::
@end
@more {#ch-literals-enc--cost} Where the time goes
Deciding is cheap, writing the streams is not. So a page that stays raw should leave as early as
possible. For a long time *each* literal was priced in all the tables, and most of the pages that did
this stayed raw anyway
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/phones.md#8-coded-literals-on-the-a55-78-instructions-per-literal-at-one-per-cycle)).
The [sample](#b273) came later, and made level 2 clearly faster.
@end
@intro 3
Level 3 does more to get the literals small, in two steps before the coding:

1. **[Deltas](#b410).** Many pages have arrays of numbers or pointers, where each value is only a bit
   larger than the one before. The bytes themselves look random, but their differences are small.
   [`seqlz_delta_literals()`](#b584) checks if this is such a page.
2. **[Its own table](#b619).** With enough literals, a table made only for this page can be better than
   the 8 fixed ones, even though it has to be stored in the page. [`seqlz_code_own()`](#b990) tries
   that.

In both cases most of the work is to find out quickly that it's *not* worth it.
@more {#ch-literals-enc--cost3} Why level 3 does not try everything
It once tried a lot more. The deltas were priced with every 5th literal, smaller pages tried a table of
their own too, and when the deltas didn't help, it started again without them. This gave slightly
smaller pages and a lot of wasted time. Of the pages with 512 to 1535 literals, 41% built a table and
then did not use it
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3s-own-table-from-1280-literals-its-deltas-priced-on-every-29th-59-less-time-per-page-in-the-vm-for-11-more-memory-kept)).

For each of these attempts one can ask: how many bytes does it save, for how much time? The bad ones are
gone. A page needs {{own.enc.min_lits}} literals now to try its own table, a delta must save about
{{delta.saves_bytes}} bytes, and everything is decided with samples
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)).
@assert own.enc.min_lits == 1280 and delta.saves_bytes == 58
@end

## Three ways to store the literals

@@ 1-20
Kernel headers only. [Outside the kernel](book:#ch-linux) there are small replacements with the same
names.

Nearly the whole file is inside of `#if SEQLZ_LEVELS >= 2`. Level 1 needs nothing of it.

## Lanes of 8 tables

@@ 21-42
Eight sums are packed into two 64-bit numbers. This function unpacks them again and returns the smallest
one. How they get in there comes next.
@more {#ch-literals-enc--lit-bits} Example: the sum of table 5
Even tables are in `even`, odd ones in `odd`, 16 bits each. So table 5 is the third one in `odd`: shift
right by 32, and keep 16 bits. For [the 4 literals of the next panel](#ch-literals-enc--lanes) this is
`0x{{ch11.sum.5.hex}}`, so {{ch11.sum.5.dec}} bits.
@end

@@ 43-55
Here is the problem: for each literal we want to know the code length in 8 tables. That's 8 lookups and
8 additions.

But a code length is a tiny number, at most 10. So 8 of them fit next to each other in a single 64-bit
number, one byte each. [This table](seqlz_tables.h.html#b159) has them prepared for each of the 256
bytes. Now a single lookup and a single addition is enough for all 8.

A byte can only count up to 255, and this would overflow after 25 literals. Before that happens,
`lanes_spill()` moves the sums into larger, 16-bit lanes.
@more {#ch-literals-enc--lanes} Example: 4 literals, 4 additions instead of 32
The literals are `e`, a space, another `e`, and a zero. Here are their entries. Each pair of digits is
the code length in one table, the last pair is table 0:

```text
{{ch11.cost.65}}
{{ch11.cost.20}}
{{ch11.cost.00}}
```

A zero byte e.g. is short in tables for binary data and long in those for text. Add up the four, and
split the sum into even and odd tables:

```text
x                = {{ch11.x}}
x & lanes        = {{ch11.even}}    even: tables 6, 4, 2, 0 = {{ch11.sum.6.dec}}, {{ch11.sum.4.dec}}, {{ch11.sum.2.dec}}, {{ch11.sum.0.dec}}
x >> 8 & lanes   = {{ch11.odd}}    odd:  tables 7, 5, 3, 1 = {{ch11.sum.7.dec}}, {{ch11.sum.5.dec}}, {{ch11.sum.3.dec}}, {{ch11.sum.1.dec}}
```

One could also use vector instructions for this. In the kernel these are not simply available, their
registers would have to be saved first. Doing it with a normal register is called [SWAR](#ch-cpu--swar).
@end

## Codes into streams

@@ 56-73
Append one code to a stream. This runs for each literal, so it should be as short as possible.

The entry has the length and the code in one number, the length in the low bits. And now look at
`*bits += e`. It adds the *whole* entry, although only the length is needed. The code is added too, but
to the higher bits, where nobody looks. This saves one instruction to cut it off. It is done only once,
when the bits are written.
@more {#ch-literals-enc--lit_put-one-code-into-an-accumulator} Example: the first 5 literals of stream 0
In [the page of letters](#ch-literals-enc--example) these are literals 0, 8, 16, 24 and 32. In the last
column you see the real count, in the low byte of `bits`. The digits above it are the garbage that does
not matter.
@assert ch11.run == 5

| literal | `enc[b]` | code | `acc` after | `bits` after | low byte |
| --- | --- | --- | --- | --- | --- |
| `{{ch11.put.0.ch}}` | `{{ch11.put.0.enc}}` | `{{ch11.put.0.code}}`, {{ch11.put.0.len}} bits | `{{ch11.put.0.acc}}` | `{{ch11.put.0.sum}}` | {{ch11.put.0.low}} |
| `{{ch11.put.1.ch}}` | `{{ch11.put.1.enc}}` | `{{ch11.put.1.code}}`, {{ch11.put.1.len}} bits | `{{ch11.put.1.acc}}` | `{{ch11.put.1.sum}}` | {{ch11.put.1.low}} |
| `{{ch11.put.2.ch}}` | `{{ch11.put.2.enc}}` | `{{ch11.put.2.code}}`, {{ch11.put.2.len}} bits | `{{ch11.put.2.acc}}` | `{{ch11.put.2.sum}}` | {{ch11.put.2.low}} |
| `{{ch11.put.3.ch}}` | `{{ch11.put.3.enc}}` | `{{ch11.put.3.code}}`, {{ch11.put.3.len}} bits | `{{ch11.put.3.acc}}` | `{{ch11.put.3.sum}}` | {{ch11.put.3.low}} |
| `{{ch11.put.4.ch}}` | `{{ch11.put.4.enc}}` | `{{ch11.put.4.code}}`, {{ch11.put.4.len}} bits | `{{ch11.put.4.acc}}` | `{{ch11.put.4.sum}}` | {{ch11.put.4.low}} |
@end

@@ 74-87
Writes the last few bytes of the last stream one by one. All other places can write 8 bytes and don't
care about too much. Here the bitstream comes right after it, and must not be overwritten.

@@ 88-112
Writes all complete bytes of a stream. It works as [the one for the
bitstream](seqlz_encoder.h.html#b117), only forwards. It always stores 8 bytes and moves on by the
complete ones. What was too much gets overwritten by the next flush.

This is only possible because each stream has more than enough room behind it. How this can be, when the
streams should be stored directly one after the other, is explained [below](#b225).
@more {#ch-literals-enc--lit_flush-whole-bytes-to-memory-big-endian} Example: the first flush of stream 0
```text
n        = bits & 255 = {{ch11.flush.n}}
acc<<{{ch11.flush.shift}}  = {{ch11.flush.sh}}        the {{ch11.flush.n}} bits on top, zeros below
w        = {{ch11.flush.w}}        bswap64
stored   = {{ch11.flush.stored}}   at q[0], byte {{ch11.q.0}} of the page
p       += {{ch11.flush.n}} >> 3 = {{ch11.flush.moved}}               bits = {{ch11.flush.n}} & 7 = {{ch11.flush.cnt}}
```

`{{ch11.flush.final}}` are finished. Of `{{ch11.flush.part}}` only the first {{ch11.flush.cnt}} bits are
used. The next flush writes this byte again, with more bits in it.
@assert ch11.flush.cnt == 3 and ch11.flush.moved == 3
@end

## Four streams at a time

@@ 113-137
Now all the literals. Literal 0 goes into stream 0, literal 1 into stream 1, and literal 8 is in stream
0 again.

The 8 streams are for [the decoder](seqlz_decompress_literals.c.html), which can then decode 8 literals
at the same time. But they are useful here too. In a single stream each code has to wait for the one
before it, as it is appended to it. With several streams the CPU has several things to do that don't
depend on each other.
@more {#ch-literals-enc--streams} Why 4 at a time, when there are 8?
Each stream needs three values: where to write, the collected bits, and their number. For 8 streams
that's 24, and x86-64 has only 16 registers. The rest would have to be kept in memory. 4 streams fit
well, and already keep the CPU busy. So the loop runs twice, first for streams 0 to 3 and then for 4 to 7.

This is a guess after the fact, as 8 at once was never measured. Measured is only that one stream after
the other is slow
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#numbers-that-were-only-in-the-codecs-comments-until-10th-october-2026)).
@end

@@ 138-154
Each stream takes {{ch11.run}} literals, and then writes. Why {{ch11.run}}? The register has 64 bits. Up
to 7 bits can be left from before, and {{ch11.run}} codes have at most 50. With 6 it could be too many.
@more {#ch-literals-enc--runs-of-32-literals} Which literals are these?
In the first half, stream 0 takes literals 0, 8, 16, 24, 32, stream 1 takes 1, 9, 17, 25, 33, and so on
up to stream 3. Together with the second half these are {{ch11.run_lits}} literals. Then comes the next
run.
@assert ch11.run_lits == 40
@end

@@ 155-190
What is left at the end, at most one run. The same thing one by one. `k += 4` jumps over the literals
which belong to the other half.

At the end a byte might be partly used. It is already written, with zeros behind the last bit, and only
has to be counted.
@more {#ch-literals-enc--the-tail-at-most-4-literals-per-stream-one-switch} Example: a page with {{ch11.tail_n}} literals
```text
{{ch11.tr.0}}
{{ch11.tr.1}}
{{ch11.tr.2}}
{{ch11.tr.3}}
{{ch11.tr.4}}
{{ch11.tr.5}}
{{ch11.tr.6}}
```
@assert ch11.tr.lines == 7

The second half begins with stream 4, which uses the same variables as stream 0 did. This is why 0 and 4
are the same `case`.
@assert ch11.tail4 % 8 == 4 and ch11.tr4.jump > ch11.n
@end

@@ 191-208
The decoder has to know where each stream starts, so the header gets the 8 sizes. They are packed with
as few bits as possible. With 8 sizes it always ends at a complete byte: 8 numbers with 5 bits are
exactly 5 bytes.
@more {#ch-literals-enc--sizes} Example: 8 sizes in 5 bytes
[The page of letters](#ch-literals-enc--example) has the sizes {{ch11.sizes}}. None is above 31, so
{{ch11.width}} bits are enough. The result is `{{ch11.sizes.hex}}`.
@assert ch11.width == 5 and F("ch11.sizes").startswith("18, 17,")
@end

## The rule, the sample and the slots

@@ 209-224
Is it worth it? The literals are coded only if that saves more than 1/16 of them, and a few bytes on
top.

Why not always, if it saves something? First, zsmalloc stores pages in [size classes](book:#ch-zram).
Saving 5 bytes often doesn't get a page into a smaller class, and then nothing is saved at all. Second,
each read then has to decode the literals. This has a fixed cost, like getting the table into the cache,
also if there are only a few literals.
@more {#ch-literals-enc--rule} Why it is asked twice
Before the streams are written there is only the estimate from the sample. If this says it's hopeless,
we are done. But a sample can be a bit off, so for this first check the rule is less strict: a `margin`
of {{ch11.sample.margin}} bytes.

After the streams are written their real size is known, and the rule is asked again without the margin.
@end
@more {#ch-literals-enc--51} Why {{ch11.coded_min}} bytes at level 2, and {{ch11.coded_min_own}} at level 3?
There is no right value here. It is a trade between size and time, so it was measured. With a low value
a lot of pages get coded which save next to nothing, and each of them is slower to read. With a high
one, pages that would be worth it stay raw. On the phone, going from 19 to 51 made both cores faster and
the pages only a little larger
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#coded-literals-only-where-they-save-51-bytes-27-µs-per-page-written-less-on-the-a55-kept)).

Later each level got its own value. Whoever selects level 3 wants smaller pages and accepts that it
takes longer, so the lower value fits better there
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#the-literal-coding-thresholds-per-level-35-bytes-at-level-2-19-at-level-3-own-tables-from-32-33-and-49-bytes-per-page-less-kept)).
@assert ch11.coded_min == 35 and ch11.coded_min_own == 19
@end

@@ 225-259
@anchor ch-literals-enc--slots
Now to the question where the streams are written. In the page they are stored without any gap. But
where does stream 1 start? This is only known when stream 0 is finished, and we want to write them at
the same time.

The first solution was to look at each literal twice: once to add up the sizes, and once to write. Now
each stream gets a **slot** instead, with enough room for the longest it could possibly be. They are
written there and then copied together. Copying a few hundred bytes is a lot cheaper than looking up
each literal a second time.

And where are the slots? In the hash table of the matcher, which nobody needs any more. So this costs no
additional memory.
@more {#ch-literals-enc--asserts} What the asserts check
- The 8 slots fit into the matcher's memory, also for a page that has only literals:
  {{ch11.slots_bytes|grp}} of {{ch11.state_bytes|grp}} bytes.
- The header is never larger than what the rule saves. This is needed for the copy at the end, [where
  it's explained](#ch-literals-enc--in-place).
- The sums of the sample fit into 16 bits.
@end

@@ 260-272
How many bits do the sizes need? As many as the largest one. To find out it is not necessary to compare
them. OR them all together, and the highest bit in the result is the highest bit of the largest.
@more {#ch-literals-enc--width} Two examples
| largest size | `all`, the sizes ORed, with bit 4 set | `clz` | `width` | header bytes |
| --- | --- | --- | --- | --- |
| {{ch11.s0.bytes}} bytes, [the page of letters](#ch-literals-enc--example) | `{{ch11.max.bin}}` = {{ch11.max.all}} | {{ch11.max.clz}} | {{ch11.width}} | {{ch11.header}} |
| {{ch11.lit_stream_max}} bytes, the largest a 4 KiB page can have | `0b1010010000` | 22 | 10 | 13 |
@assert ch11.lit_stream_max == 640 and ch11.max.all >= ch11.s0.bytes and 0b1010010000 == 640 | 16

The minimum of 5 bits is there because the header has only 3 bits to store the width.
@end

@@ 273-299
The sample: every `step`th literal is priced with all 8 tables at once, and the best table wins.

The step is {{ch11.sample.step}} at level 2, and {{own.enc.sample_step}} at level 3. Both are prime
numbers, on purpose. Memory is full of fields with 4 or 8 bytes. With a step of 4 the sample would see
the same byte of each number every time, and never the others.
@anim pricing The sums of the sample, one add per literal, and their move into the 16-bit lanes
@more {#ch-literals-enc--sample} How good is a sample?
Good enough to find the right table: compared to looking at each literal, the pages get larger by a
fraction of a byte. Some of this comes from pages where the sample is wrong and says "hopeless".

Looking at all the literals was a third of the work of this file. The sample made level 2 faster on both
phone cores
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#the-literal-table-from-a-sample-the-streams-into-slots-level-2-writes-14-to-18-faster-on-the-mi-9t-for-05-bytes-per-page-kept-the-sample-before-the-pass-level-3-from-the-counts-and-four-counts-not-kept)).
@end

## code_slots()

@@ 300-309
The result of all decisions: which table, how much the coding has to save, and for level 3 also which
delta and if the page has its own table. Level 2 needs only the first three fields.

@@ 310-344
From here on both levels do the same. Write the streams into the slots, and then see how long they
really are.

If it was not worth it after all, just return. The page in `d` was not touched yet, and still has its
raw literals.
@more {#ch-literals-enc--overview} Why the streams can't be written directly to their place
Their place is where the raw literals are now, and these are still needed as the input. One of the two
has to be somewhere else for a moment. Before, the raw literals were moved away. Now it is the streams.
This is better because of the slots: the sizes don't have to be known in advance.
@end

@@ 345-361
The header. It overwrites the first raw literals, but these are not needed any more.
@more {#ch-literals-enc--header} Three examples for byte 2
It has three fields: the table in bits 0 to 3, the width of the sizes minus 5 in bits 4 to 6, and in bit
7 if there are deltas.

| page | table | width | deltas | byte 2 |
| --- | --- | --- | --- | --- |
| [letters](#ch-literals-enc--example) | {{ch11.set}} | {{ch11.width}} | no | `0x{{ch11.byte2}}` |
| [text at level 3](#ch-literals-enc--own) | 8, its own | {{own.text.w}} | no | `{{own.text.t}}` |
| [pointers at level 3](#ch-matcher--back) | {{delta.ptr.l3.code}} | {{delta.ptr.l3.w}} | yes | `{{delta.ptr.l3.t}}` |
@assert delta.ptr.l3.w == 6 and delta.ptr.l3.code == 1
@end

@@ 362-381
Now move the streams to where they belong, one after the other. 8 bytes at a time, and what is too much
gets overwritten by the next stream. Only the last one has to be exact. Then the bitstream moves down
behind them.
@anim slots The streams written into slots, then copied over the raw literals
@more {#ch-literals-enc--in-place} Can the streams overwrite the bitstream?
It is still behind the raw literals at that time, so this would be bad. But there is the rule: the coded
literals are smaller than the raw ones, by at least `coded_min` bytes. And the header is never larger
than that. So header and streams together always end before the raw literals did.

This depends on two constants from different places fitting together. That's why there is [a
`static_assert`](#b225) for it, and [one more](#b966) for level 3, where the header can have one byte
more.
@end
@more {#ch-literals-enc--memmove} Why the bitstream is copied twice
The encoder has already copied it once, from the end of the buffer to behind the raw literals. Now it
moves again. It would seem better to wait and copy it only once.

This was tried, and it got *slower*, even at level 1 where nothing changes at all. The compiler arranged
the matcher's loop differently because of it
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#the-bitstream-copied-once-behind-the-literals-raw-or-coded-writes-up-to-03-µs-slower-in-the-vm-and-08-µs-on-the-a55-not-kept)).
A few hundred bytes copied twice are a small price.

It has to be `memmove()`, as the old and the new place can overlap.
@end
@more {#ch-literals-enc--why-spare} Why level 2 doesn't use the end of `dst` for that
zram gives the compressor a buffer of two pages, so there would be plenty of room at the end of it. But
zswap, the other user in the kernel, gives only one page. There some pages would not have had enough
room for it, and would have kept their raw literals
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#coded-literals-from-the-matchers-table-a-buffer-of-one-page-costs-01-to-05-instead-of-16-to-29-kept)).
@end

## seqlz_code_literals()

@@ 382-409
@anchor ch-literals-enc
All of level 2 in a few lines: take a sample, leave if it's hopeless, otherwise write.

Most of the pages that stay raw leave at the first `return`. For them all of this has cost less than a
hundred lookups.

## Deltas

@@ 410-425
The deltas are even more expensive to try than the tables, because each literal has to be priced four
times: as it is, and with three kinds of delta. So the sample is smaller, only every {{delta.step}}th
literal.

A delta must also be clearly better, not only by a bit. With it both writing and reading take longer.
@more {#ch-literals-enc--delta-step} Why {{delta.saves_bytes}} bytes?
There are often only a few dozen sampled literals. If a delta is better by a single bit in the sample,
this is just chance. At first such pages did use a delta: time was spent on both sides, and for nothing.
With {{delta.penalty}} bits in the sample, about {{delta.saves_bytes}} bytes for the page, the
difference is most likely real
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)).
@assert delta.penalty == 16 and delta.step == 29
@end

@@ 426-436
The same as [above](#b43), for four sums.

@@ 437-447
Subtract 8 bytes at once. If a byte gets negative it would normally borrow from the next one, and this
must not happen here.

The idea: before the subtraction, set the top bit in each byte of `a`, and clear it in each byte of `b`.
Now every byte of `a` is larger, and nobody has to borrow from a neighbour. After that the top bits are
corrected with a XOR.
@more {#ch-literals-enc--sub-bytes} Example: `00 01` minus `10 00`
The first byte is `00 - 10`, which has to borrow. The result should be `f0`, and the second byte should
stay `01`:

```text
a                     {{delta.sub.a}}
b                     {{delta.sub.b}}
a | high              {{delta.sub.a_hi}}
b & ~high             {{delta.sub.b_lo}}
difference            {{delta.sub.diff}}
(a ^ ~b) & high       {{delta.sub.fix}}
sub_bytes(a, b)       {{delta.sub.r}}      bytes f0 01: 0x00 - 0x10 = 0xf0, 0x01 - 0x00 = 0x01
a - b                 {{delta.sub.plain}}      bytes f0 00: the borrow took byte 1's 1
```

@assert delta.sub.r == "0x00000000000001f0" and delta.sub.plain == "0x00000000000000f0"

A normal subtraction has taken the 1 from the second byte. The decoder does [the same with an
addition](#ch-literals-dec--undelta).
@end
@more {#ch-literals-enc--sub-bytes-word} A whole word, byte by byte
This one is from [the page of counters](#ch-literals-dec--counters). Only byte 0 has to borrow. You can
see that it takes the 1 from its own top bit, and all the other bytes don't notice.
@assert delta.lane.borrow == "0" and delta.lane.wrong == "1" and delta.lane.ahigh == "" and delta.lane.bhigh == "0" and delta.lane.diff[0] < "80" and sorted(delta.lane.diff.values())[1] >= "80" and delta.lane.fix[0] == "00" and sorted(delta.lane.fix.values()) == ["00"] + ["80"] * 7 and max(delta.lane.r.values()) < "80"

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 310" font-size="12" role="img" aria-label="sub_bytes() on a word of the page of counters, byte by byte: the 8 bytes of a and b, a with bit 7 set and b with it cleared, their difference, the fix of bit 7, the result, and a plain subtraction, where the borrow of byte 0 makes byte 1 wrong">
  <text x="675" y="18" text-anchor="middle">byte 0</text>
  <text x="613" y="18" text-anchor="middle">byte 1</text>
  <text x="551" y="18" text-anchor="middle">byte 2</text>
  <text x="489" y="18" text-anchor="middle">byte 3</text>
  <text x="427" y="18" text-anchor="middle">byte 4</text>
  <text x="365" y="18" text-anchor="middle">byte 5</text>
  <text x="303" y="18" text-anchor="middle">byte 6</text>
  <text x="241" y="18" text-anchor="middle">byte 7</text>
  <line x1="20" y1="88" x2="710" y2="88" stroke="currentColor" stroke-opacity="0.35"/>
  <line x1="20" y1="154" x2="710" y2="154" stroke="currentColor" stroke-opacity="0.35"/>
  <line x1="20" y1="218" x2="710" y2="218" stroke="currentColor"/>
  <text x="202" y="45" text-anchor="end">a</text>
  <rect x="648" y="30" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="675" y="45" text-anchor="middle">{{delta.lane.a.0}}</text>
  <rect x="586" y="30" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="613" y="45" text-anchor="middle">{{delta.lane.a.1}}</text>
  <rect x="524" y="30" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="551" y="45" text-anchor="middle">{{delta.lane.a.2}}</text>
  <rect x="462" y="30" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="489" y="45" text-anchor="middle">{{delta.lane.a.3}}</text>
  <rect x="400" y="30" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="427" y="45" text-anchor="middle">{{delta.lane.a.4}}</text>
  <rect x="338" y="30" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="365" y="45" text-anchor="middle">{{delta.lane.a.5}}</text>
  <rect x="276" y="30" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="303" y="45" text-anchor="middle">{{delta.lane.a.6}}</text>
  <rect x="214" y="30" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="241" y="45" text-anchor="middle">{{delta.lane.a.7}}</text>
  <text x="202" y="73" text-anchor="end">b</text>
  <rect x="648" y="58" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="675" y="73" text-anchor="middle">{{delta.lane.b.0}}</text>
  <rect x="586" y="58" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="613" y="73" text-anchor="middle">{{delta.lane.b.1}}</text>
  <rect x="524" y="58" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="551" y="73" text-anchor="middle">{{delta.lane.b.2}}</text>
  <rect x="462" y="58" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="489" y="73" text-anchor="middle">{{delta.lane.b.3}}</text>
  <rect x="400" y="58" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="427" y="73" text-anchor="middle">{{delta.lane.b.4}}</text>
  <rect x="338" y="58" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="365" y="73" text-anchor="middle">{{delta.lane.b.5}}</text>
  <rect x="276" y="58" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="303" y="73" text-anchor="middle">{{delta.lane.b.6}}</text>
  <rect x="214" y="58" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="241" y="73" text-anchor="middle">{{delta.lane.b.7}}</text>
  <text x="202" y="111" text-anchor="end">a | high</text>
  <rect x="648" y="96" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="675" y="111" text-anchor="middle">{{delta.lane.ahi.0}}</text>
  <rect x="586" y="96" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="613" y="111" text-anchor="middle">{{delta.lane.ahi.1}}</text>
  <rect x="524" y="96" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="551" y="111" text-anchor="middle">{{delta.lane.ahi.2}}</text>
  <rect x="462" y="96" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="489" y="111" text-anchor="middle">{{delta.lane.ahi.3}}</text>
  <rect x="400" y="96" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="427" y="111" text-anchor="middle">{{delta.lane.ahi.4}}</text>
  <rect x="338" y="96" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="365" y="111" text-anchor="middle">{{delta.lane.ahi.5}}</text>
  <rect x="276" y="96" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="303" y="111" text-anchor="middle">{{delta.lane.ahi.6}}</text>
  <rect x="214" y="96" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="241" y="111" text-anchor="middle">{{delta.lane.ahi.7}}</text>
  <text x="202" y="139" text-anchor="end">b &amp; ~high</text>
  <rect x="648" y="124" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="675" y="139" text-anchor="middle">{{delta.lane.blo.0}}</text>
  <rect x="586" y="124" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="613" y="139" text-anchor="middle">{{delta.lane.blo.1}}</text>
  <rect x="524" y="124" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="551" y="139" text-anchor="middle">{{delta.lane.blo.2}}</text>
  <rect x="462" y="124" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="489" y="139" text-anchor="middle">{{delta.lane.blo.3}}</text>
  <rect x="400" y="124" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="427" y="139" text-anchor="middle">{{delta.lane.blo.4}}</text>
  <rect x="338" y="124" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="365" y="139" text-anchor="middle">{{delta.lane.blo.5}}</text>
  <rect x="276" y="124" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="303" y="139" text-anchor="middle">{{delta.lane.blo.6}}</text>
  <rect x="214" y="124" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="241" y="139" text-anchor="middle">{{delta.lane.blo.7}}</text>
  <text x="202" y="177" text-anchor="end">(a | high) - (b &amp; ~high)</text>
  <g class="acc"><rect x="648" y="162" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor" stroke-width="2"/><text x="675" y="177" text-anchor="middle">{{delta.lane.diff.0}}</text></g>
  <rect x="586" y="162" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="613" y="177" text-anchor="middle">{{delta.lane.diff.1}}</text>
  <rect x="524" y="162" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="551" y="177" text-anchor="middle">{{delta.lane.diff.2}}</text>
  <rect x="462" y="162" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="489" y="177" text-anchor="middle">{{delta.lane.diff.3}}</text>
  <rect x="400" y="162" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="427" y="177" text-anchor="middle">{{delta.lane.diff.4}}</text>
  <rect x="338" y="162" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="365" y="177" text-anchor="middle">{{delta.lane.diff.5}}</text>
  <rect x="276" y="162" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="303" y="177" text-anchor="middle">{{delta.lane.diff.6}}</text>
  <rect x="214" y="162" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="241" y="177" text-anchor="middle">{{delta.lane.diff.7}}</text>
  <text x="202" y="205" text-anchor="end">(a ^ ~b) &amp; high</text>
  <rect x="648" y="190" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="675" y="205" text-anchor="middle">{{delta.lane.fix.0}}</text>
  <rect x="586" y="190" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="613" y="205" text-anchor="middle">{{delta.lane.fix.1}}</text>
  <rect x="524" y="190" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="551" y="205" text-anchor="middle">{{delta.lane.fix.2}}</text>
  <rect x="462" y="190" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="489" y="205" text-anchor="middle">{{delta.lane.fix.3}}</text>
  <rect x="400" y="190" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="427" y="205" text-anchor="middle">{{delta.lane.fix.4}}</text>
  <rect x="338" y="190" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="365" y="205" text-anchor="middle">{{delta.lane.fix.5}}</text>
  <rect x="276" y="190" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="303" y="205" text-anchor="middle">{{delta.lane.fix.6}}</text>
  <rect x="214" y="190" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="241" y="205" text-anchor="middle">{{delta.lane.fix.7}}</text>
  <text x="202" y="241" text-anchor="end">sub_bytes(a, b)</text>
  <g class="acc"><rect x="648" y="226" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor" stroke-width="1.5"/><text x="675" y="241" text-anchor="middle">{{delta.lane.r.0}}</text></g>
  <g class="acc"><rect x="586" y="226" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor" stroke-width="1.5"/><text x="613" y="241" text-anchor="middle">{{delta.lane.r.1}}</text></g>
  <g class="acc"><rect x="524" y="226" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor" stroke-width="1.5"/><text x="551" y="241" text-anchor="middle">{{delta.lane.r.2}}</text></g>
  <g class="acc"><rect x="462" y="226" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor" stroke-width="1.5"/><text x="489" y="241" text-anchor="middle">{{delta.lane.r.3}}</text></g>
  <g class="acc"><rect x="400" y="226" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor" stroke-width="1.5"/><text x="427" y="241" text-anchor="middle">{{delta.lane.r.4}}</text></g>
  <g class="acc"><rect x="338" y="226" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor" stroke-width="1.5"/><text x="365" y="241" text-anchor="middle">{{delta.lane.r.5}}</text></g>
  <g class="acc"><rect x="276" y="226" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor" stroke-width="1.5"/><text x="303" y="241" text-anchor="middle">{{delta.lane.r.6}}</text></g>
  <g class="acc"><rect x="214" y="226" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor" stroke-width="1.5"/><text x="241" y="241" text-anchor="middle">{{delta.lane.r.7}}</text></g>
  <text x="202" y="285" text-anchor="end">a - b</text>
  <rect x="648" y="270" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="675" y="285" text-anchor="middle">{{delta.lane.plain.0}}</text>
  <g class="mark"><rect x="586" y="270" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor" stroke-width="2"/><text x="613" y="285" text-anchor="middle">{{delta.lane.plain.1}}</text></g>
  <rect x="524" y="270" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="551" y="285" text-anchor="middle">{{delta.lane.plain.2}}</text>
  <rect x="462" y="270" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="489" y="285" text-anchor="middle">{{delta.lane.plain.3}}</text>
  <rect x="400" y="270" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="427" y="285" text-anchor="middle">{{delta.lane.plain.4}}</text>
  <rect x="338" y="270" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="365" y="285" text-anchor="middle">{{delta.lane.plain.5}}</text>
  <rect x="276" y="270" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="303" y="285" text-anchor="middle">{{delta.lane.plain.6}}</text>
  <rect x="214" y="270" width="54" height="22" rx="3" class="fill-sheet" stroke="currentColor"/><text x="241" y="285" text-anchor="middle">{{delta.lane.plain.7}}</text>
  <g class="mark"><path d="M675 294 C675 310 613 310 613 296" fill="none" stroke="currentColor" stroke-width="1.5"/><path d="M609 302 L613 294 L617 302 Z" fill="currentColor"/></g>
  <text class="mark" x="574" y="308" text-anchor="end">the borrow of byte 0</text>
</svg>
</div>
<figcaption><code>sub_bytes()</code> byte by byte on the 8 bytes at byte {{delta.lane.at}} of the page of counters minus the 8 bytes {{delta.lane.dist}} before, byte 0 on the right. Byte 0 borrows: in <code>sub_bytes()</code> the borrow stays inside byte 0, in the plain <code>a - b</code> byte 1 comes out 1 too small.</figcaption>
</figure>
@end

@@ 448-460
The encoder has written [a record](seqlz_encoder.h.html#b187) for each sequence: where its literals are
in the page, how many, and which offset was used before. This reads one.

@@ 461-479
Price the sampled literals. There are four sums, one for each choice, and each of them has the 8 tables
in it.

@@ 480-520
For each sampled literal, get the bytes 4, 8 and `last` before it in the page, subtract, and look up
what each result would cost.

The sample is every {{delta.step}}th literal of the *page*. Most sequences have only a few literals, so
for most of them there is nothing to do, and they are skipped right at the start.
@more {#ch-literals-enc--delta-loop} How the steps go on over several sequences
`j` is the number of literals to skip until the next sample. A sequence with fewer literals than that
just reduces `j`. Otherwise the loop runs, and what is left of the last step goes to the next sequence.

For [the page of pointers](#ch-matcher--back) that means {{delta.ptr.recs}} records, but only
{{delta.ptr.sampled}} literals to look at.
@assert delta.ptr.sampled == (delta.ptr.n_lit + delta.step - 1) // delta.step
@end

@@ 521-552
Take the best of the four. For each choice the best of the 8 tables is used, as it would be later.
@more {#ch-literals-enc--delta-prices} Example: the page of pointers
| choice | none | `SEQLZ_DELTA_4` | `SEQLZ_DELTA_8` | `SEQLZ_DELTA_LAST` |
| --- | --- | --- | --- | --- |
| bits, with {{delta.penalty}} added for a delta | {{delta.ptr.price.0}} | {{delta.ptr.price.1}} | {{delta.ptr.price.2}} | {{delta.ptr.price.3}} |
@assert delta.ptr.pick == ch06.DELTA_8 and delta.ptr.price[2] == delta.ptr.price[3] < min(delta.ptr.price[0], delta.ptr.price[1]) and delta.ptr.recs_last8 == delta.ptr.recs - 1 and delta.ptr.rec[0].dist == 4

A delta to the byte 8 before is much better than none. No surprise, as a pointer has 8 bytes, and each
one in this page is `0x10` larger than the one before. So the deltas are nearly always `0x10`, and with
the best table this byte is short. The page gets from {{delta.ptr.l3plain.len}} to {{delta.ptr.l3.len}}
bytes.

`SEQLZ_DELTA_LAST` is just as good, because in this page the offset before is 8 too. If two are equal
the first is used.
@end

@@ 553-583
Write the deltas of one sequence, 8 at a time. The first and the last sequences of a page are done byte
by byte. At the start there is no earlier byte, and at the end 8 bytes might be too many.
@more {#ch-literals-enc--delta-write} Example: the first 12 literals of the page of pointers
```text
as they are   {{delta.ptr.plain}}
deltas        {{delta.ptr.deltas}}
```

The first 8 have nothing before them and stay. After that each literal is the low byte of the next
pointer, and all of them have become `10`. Now it is easy to compress.
@assert delta.ptr.plain == "10 00 56 34 12 7f 00 00 20 30 40 50" and delta.ptr.deltas == "10 00 56 34 12 7f 00 00 10 10 10 10" and delta.ptr.pick == ch06.DELTA_8 and delta.ptr.rec[0].ll == 9 and F("delta.ptr.xor.h.10") > F("delta.ptr.xor.h.30") > F("delta.ptr.xor.h.70") and F("delta.ptr.h.10") > F("delta.ptr.xor.h.10")
@end

@@ 584-598
The start of level 3's work: pick a delta, and if there is one, write all deltas into the memory of the
matcher. The literals in the page are not changed. If the deltas turn out to be useless they are still
there.
@more {#ch-literals-enc--deltas} Why this is not done while matching
The kind of delta is the same for the whole page, and which one is the best can only be said when all
literals are known. So it has to wait until the matcher is done. To find the literals again it needs the
records.

The bytes to subtract come from the original page. This is easier than on the reading side, where they
[have to be decoded first](book:#ch-decode--deltas).
@end

@@ 599-618
Three times the same loop. With `4U` and `8U` as constants the compiler can make better code than with a
variable.

## A table of the page's own

@@ 619-638
Now to the page's own table. For that we need to know how often each byte occurs. There is no sample any
more, each literal is counted.
@more {#ch-literals-enc--histograms} Why there are two counters for each byte
Counting is: load the counter, add 1, store it. If the next literal is the same byte, it has to wait for
this store. And the same byte many times in a row is common, think of spaces.

So the even literals use one set of counters and the odd ones another. Two neighbours are never in the
same one. The two are added together later.
@end

@@ 639-708
The constants for the page's own table, and the memory for it.

As always, there is none. So this has to fit into the matcher's hash table too, together with the deltas
and later the slots. The order of the fields is important. What is needed until the end, the codes and
the description, is at the back, and the slots may overwrite everything before that.
@more {#ch-literals-enc--the-work-memory} Three thresholds, and what they are for
- At least {{own.enc.min_lits}} literals, or it isn't even tried. The table takes some bytes in the
  page, and with a few literals it can't earn that back.
- The **estimate** has to say that it saves {{own.enc.est_saves_min}} bytes. Only then a code is built.
- The **code** has to save {{own.enc.saves_min}} bytes. Only then it is used.

Why does the estimate have to be better than what is needed in the end? Because it is too optimistic.
Without that, many pages built a code just to throw it away
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3s-own-table-from-1280-literals-its-deltas-priced-on-every-29th-59-less-time-per-page-in-the-vm-for-11-more-memory-kept)).
@assert own.enc.work == 4096 and own.enc.work_size <= own.enc.work and own.enc.max_lits == 4096 and own.enc.min_lits == 1280 and own.enc.desc_room == 512 and own.enc.est_margin == 48
@end

@@ 709-758
How long should the code of each byte be? [Huffman's algorithm](book:#ch-compression--huffman) finds the
best lengths, but it has to sort the bytes by how often they occur, and then builds a tree. That takes
time. Here is something faster that is nearly as good.

First idea: a byte that is 1/8 of all the literals should get 3 bits, one with 1/16 should get 4. In
between, round up. This is simple, and as long as no code is longer than the table allows, it's always
valid. But because of the rounding up, some of it is wasted.

Second idea: give away what is left. Who should get a shorter code? Those that were rounded up the most.
The bytes are put into 16 buckets for that, which is much faster than sorting.
@anim ownlens own_lengths() on two real pages, bucket by bucket
@more {#ch-literals-enc--own_lengths-close-to-huffman-without-sorting} Example: the text page
Let's say there are $n$ literals, and a byte occurs $f$ times. With $l$ bits its code takes $1/2^l$ of
all the possible codes. It should not take more than its share $f/n$, so $l$ is the smallest number with
$f \cdot 2^l \ge n$.

The value $f \cdot 2^l / n$ is then between 1 and 2. At 1 the length is just right. Near 2, the byte has
almost earned one bit less. This is what the buckets are made from. For the 13 different bytes in [the
text page](#ch-literals-enc--own), some of them:

| byte | count | `l` | $f \cdot 2^l$ | $f \cdot 2^l / n$ | bucket | final length |
| --- | --- | --- | --- | --- | --- | --- |
| space | {{own.enc.b.20.freq}} | {{own.enc.b.20.l0}} | {{own.enc.b.20.f2l}} | {{own.enc.b.20.ratio}} | {{own.enc.b.20.gain}} | {{own.enc.b.20.len}} |
| `l` | {{own.enc.b.6c.freq}} | {{own.enc.b.6c.l0}} | {{own.enc.b.6c.f2l}} | {{own.enc.b.6c.ratio}} | {{own.enc.b.6c.gain}} | {{own.enc.b.6c.len}} |
| `n` | {{own.enc.b.6e.freq}} | {{own.enc.b.6e.l0}} | {{own.enc.b.6e.f2l}} | {{own.enc.b.6e.ratio}} | {{own.enc.b.6e.gain}} | {{own.enc.b.6e.len}} |
| `u` | {{own.enc.b.75.freq}} | {{own.enc.b.75.l0}} | {{own.enc.b.75.f2l}} | {{own.enc.b.75.ratio}} | {{own.enc.b.75.gain}} | {{own.enc.b.75.len}} |
| `e` | {{own.enc.b.65.freq}} | {{own.enc.b.65.l0}} | {{own.enc.b.65.f2l}} | {{own.enc.b.65.ratio}} | {{own.enc.b.65.gain}} | {{own.enc.b.65.len}} |
| `a` | {{own.enc.b.61.freq}} | {{own.enc.b.61.l0}} | {{own.enc.b.61.f2l}} | {{own.enc.b.61.ratio}} | {{own.enc.b.61.gain}} | {{own.enc.b.61.len}} |
| `d` | {{own.enc.b.64.freq}} | {{own.enc.b.64.l0}} | {{own.enc.b.64.f2l}} | {{own.enc.b.64.ratio}} | {{own.enc.b.64.gain}} | {{own.enc.b.64.len}} |
@assert own.enc.b["20"].l0 == 3 and own.enc.b["6c"].l0 == 4 and own.enc.b["6c"].len == 3 and own.enc.b["75"].len == 3 and own.enc.b["6e"].len == 4 and own.enc.b["6e"].gain == own.enc.b["75"].gain and own.enc.changed == 2

In the last column, `l` and `u` are one bit shorter than at first. How this happens comes in [the next
block](#ch-literals-enc--repair).

The limits of `q` are only for rounding errors, and for very rare bytes which would need more than 10
bits. They get 10, as the decoder's table can't do more.
@end

@@ 759-782
Two repairs. The first is for a code that is too full, which can only happen when a length was cut to 10
bits. Then the bytes that lose the least get longer codes.

The second one gives away what is left. It starts with those in the highest bucket and makes their codes
shorter, until everything is used.
@more {#ch-literals-enc--repair} Example: who gets the free codes in the text page
Count in units of the shortest piece, 1/1024 of all codes. The first lengths use {{own.enc.space0}} of
them, so {{own.enc.room0}} are free.

Making a 4-bit code one bit shorter takes 64. `l` is in the highest bucket that can use it, and gets the
first 64. `u` gets the others. Now nothing is left.

A real Huffman code would have given it to `n` and not to `u`, because there are {{own.enc.nu_diff}}
more of it in the page. But both are in the same bucket, and within a bucket nobody looks at the count.
So for this page the shortcut costs {{own.enc.nu_diff}} bits, less than 3 bytes.
@assert own.enc.nu_diff < 24
@end

@@ 783-797
A logarithm without floating point, which kernel code can't use. The position of the top bit is the
integer part, and a small table has the rest. It is only needed for an estimate, so it does not have to
be exact.
@more {#ch-literals-enc--log2} Example: `log2_256(608)`
$512 = 2^9$ is the largest power of 2 in 608, so the integer part is {{own.enc.log.e}}. $608 / 512$ is
about 1.19, and the table says what the logarithm of this is: {{own.enc.log.frac}} / 256. Together
that's {{own.enc.b.20.log}} / 256. The exact value would be {{own.enc.b.20.log_exact}} / 256.
@assert own.enc.b["20"].freq == 608 and own.enc.log.e == 9
@end

@@ 798-803
4 counters at once, for [`own_present()`](#b862) further down.

@@ 804-819
Appends bits to the description of the table. It is another small bit writer, this one forwards and for
just one stream.

@@ 820-861
The decoder needs to know the table, so it has to be described in the page, in as few bytes as possible.

It is enough to store the *length* of each code, as [the codes follow from
that](book:#ch-compression--canonical-codes). Many bytes don't occur at all, and these often come in
long runs. So the description is a list of "skip so many bytes" and "this one has length 4". These
symbols have a fixed Huffman code too ([the format](book:#ch-format--own)).
@more {#ch-literals-enc--canonical-codes-and-the-description} Example: the text page
It has 13 different bytes, the space and 12 letters. The first is the space, byte 32. So the description
starts with "skip 32", then the length of the space. The next is `a`, so skip again, and so on. In total
this is {{own.enc.d}} bytes. [The format chapter](#ch-format--own) reads them again symbol by symbol.
@assert own.enc.d == own.text.dbytes
@end

@@ 862-886
Adds the even and the odd counters, and notes which bytes occur at all, one bit for each. Then the next
loops can visit only these. A page often has only a few dozen different literals, and not 256.

It works on 4 counters at once, so there is no branch for each of them.
@more {#ch-literals-enc--own_code-which-bytes-and-what-the-entropy-promises} Example: which of 4 bytes occur?
The bytes `0x60` to `0x63`. In [the text page](#ch-literals-enc--own) only `0x61` occurs, the `a`:

```text
c                    = {{own.enc.pr.c}}   the 4 sums, a in lane 1
(c & low) + low      = {{own.enc.pr.plus}}   bit 15 of a lane set where its low 15 bits are not 0
(c | ...) & ~low >> 15 = {{own.enc.pr.tops}}   one bit per lane that is not 0, at 0, 16, 32 or 48
* 0x0001000200040008 = {{own.enc.pr.mul}}
>> 48 & 15           = {{own.enc.pr.nibble}}               bit 1: byte 0x61, a
```

Adding `0x7fff` to a counter makes its top bit 1, unless the counter is 0. So now there is one bit for
each of the 4, but they are far apart. The multiplication brings them next to each other: it adds up
several shifted copies of the number, and in bits 48 to 51 exactly the four we want come together.
@end

@@ 887-931
All steps to build a table: which bytes occur, estimate, lengths, codes, description. After each step
that can tell, it stops if it's not worth it.

`m &= m - 1` removes the lowest bit that is set. With this the loop runs only for the bytes that occur.

@@ 932-944
The estimate, before anything is built. There is a formula for how small a page can get with *any* code,
the [entropy](book:#ch-compression--entropy). It needs only the counts. Then add about half a byte for
each code, for the description. If even this ideal is not good enough, a real code won't be either.
@more {#ch-literals-enc--entropy} Example: the text page
The best possible code needs {{own.enc.h_bits}} bits per literal, {{own.enc.h_bytes}} bytes for all.
About {{own.enc.desc_est}} bytes more for the description of {{own.enc.n}} lengths, that's
{{own.enc.est}}. With the best fixed table it would be {{own.enc.limit}}. So it is worth a try.
@assert own.enc.est_lhs < own.enc.limit and own.enc.n == 13
@end

@@ 945-957
Make the codes from the lengths, exactly as it is done [for the fixed tables](#ch-codes--first-codes).
On the way add up how many bits the literals will need. This is now the exact number.
@more {#ch-literals-enc--own-bits} How close is this to the ideal?
For the text page it's {{own.enc.bits_per_lit}} bits per literal. The entropy was {{own.enc.h_bits}}. A
code can only have whole bits, so it can't reach this completely.
@end

@@ 958-965
The last check, now with the real size. If it's good enough, `*coded` gets it, and the caller continues
with this table.
@more {#ch-literals-enc--own} Example: the text page
The **text page** has {{own.enc.n_lit}} literals, only 12 different letters and the space. The best
fixed table is for any kind of text, and also has codes for bytes that never occur here. It needs
{{own.enc.set_bits_per_lit}} bits per literal, the page's own only {{own.enc.bits_per_lit}}.
@assert own.enc.set == ch04.text.set and own.enc.n_lit == ch04.text.n

The {{own.enc.d}} bytes for the description are quickly earned back. All together, the literals take
{{own.enc.total}} bytes instead of {{own.enc.fixed_total}}.
@assert own.enc.first_lhs <= own.enc.limit and own.enc.saves_min == 32 and own.enc.total < own.enc.fixed_total
@end

## seqlz_code_own()

@@ 966-983
Checks that everything fits: the header before the bitstream, the slots before the codes, and the sums
into 16 bits.
@more {#ch-literals-enc--asserts3} What is where in the matcher's memory
**Without deltas** the 8 slots start at the beginning. For a page full of literals they need
{{ch11.slots_bytes|grp}} bytes and go into `struct own_work`, which begins at {{own.enc.work_at|grp}}.
That's fine. At this time the counters there have done their job, and the codes are further back.

**With deltas** the first {{own.enc.max_lits|grp}} bytes are taken. Only 3 slots fit between them and
the codes. The other 5 go [behind the page](#b1015) in `dst`.
@assert ch11.slots_bytes > own.enc.work_at
@end

@@ 984-989
Where the memory for the page's own table starts: in the second half of the matcher's memory, behind the
deltas.

@@ 990-1014
@anchor ch-literals-enc--code-own-entry
The start of level 3's coding. First: which literals, the plain ones or the deltas?

If it turns out later that the deltas stay raw, the page goes back to plain raw literals. One could now
try to code the plain ones, but it is hardly ever successful. That was done before, and it cost time on
many pages for nearly nothing
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3-without-its-second-try-of-the-plain-literals-071-bytes-per-page-more-writes-18-and-20-faster-on-the-mi-9t-kept)).

@@ 1015-1024
With deltas there isn't enough memory for all slots, so 5 of them go behind the page in the output
buffer. zram's buffer is large enough. If somebody else uses a smaller one, there might be no room, and
then the deltas are not used. The page gets a bit larger, but is still correct.

@@ 1025-1036
@anchor ch-literals-enc--choice
Second: which table? Take a sample to find the best fixed one. With enough literals, try to make one
that is better.

These are estimates, so sometimes the other one would have been a few bytes smaller. This doesn't matter
for the decoder, it reads from the page which table it is.

@@ 1037-1047
From here it is the same as at level 2: leave if it's hopeless, otherwise write.
