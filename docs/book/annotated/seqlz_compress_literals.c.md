# src/seqlz_compress_literals.c

After the matcher is done, a page consists of literals and a bitstream. The bitstream is small already.
The literals are not, they are just bytes that didn't match anything. This file makes them smaller with
a Huffman code: frequent bytes get short codes.

Three questions decide everything here.

**Which code?** A code that is made for exactly this page would be the smallest, but making it takes
time, and it has to be stored in the page too. So there are 8 fixed tables that both sides already know,
and one only has to find out which one is the best.

**The literals, or their deltas?** Many pages have arrays of numbers or pointers, where each value
differs only a bit from the one before. There it's better to store the difference, a XOR with [an earlier
byte of the page](book:#ch-format--deltas).

**Is it worth it?** Each read of the page has to decode the literals again. Many pages have only a few
literals, or literals that look like random numbers. For these it is better to leave them as they are,
and to find that out as cheaply as possible.

The answer to all three is the same: take a sample. Look at every {{ch11.sample.step}}th literal, add up
how long the codes would be with each table, and decide.

In the order it runs:

1. [`seqlz_code_literals()`](#b297) is the start.
2. [`pick_table()`](#b215) takes the sample, and [a rule](#b144) decides if the literals stay raw.
3. [`write_deltas()`](#b243) makes the deltas, if they are better.
4. [`code_streams()`](#b255) writes the [8 streams](#b60), then the header, and puts everything [in its
   place](#b279).
@more {#ch-literals-enc--example} An example page, before and after
The panels in this file use one example, the **page of letters**: {{ch11.letters}} random letters out of
`etaoinshrdlu` and the space, and after that only zeros. It starts with `{{ch11.first24}}`.

The matcher finds a single match, all the zeros. So there are {{ch11.n}} literals, and just {{ch11.bs}}
bytes of bitstream. With raw literals it would take {{letters.len}} bytes, with coded ones it takes
{{letters.coded.len}}.
@assert ch11.n == ch11.letters + 1 and ch11.off == 1 and letters.coded.on == 1 and letters.coded.delta == 0

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 256" font-size="12" role="img" aria-label="dst before and after the literals are coded: the raw literals are coded into 8 slots in the work memory, the streams are copied over the raw literals' old place, and the bitstream moves from the back of dst to behind them">
  <text x="20" y="22">dst after the matcher: room for the u16, raw literals, and the bitstream at the back</text>
  <rect x="20" y="30" width="60" height="30" fill="none" stroke="currentColor" stroke-dasharray="4 3"/>
  <text x="50" y="50" text-anchor="middle">u16</text>
  <rect x="80" y="30" width="330" height="30" fill="none" stroke="currentColor"/>
  <text x="245" y="50" text-anchor="middle">{{ch11.n}} raw literals</text>
  <rect x="410" y="30" width="210" height="30" fill="none" stroke="currentColor" stroke-dasharray="2 3"/>
  <text x="515" y="50" text-anchor="middle">...</text>
  <g class="acc">
    <rect x="620" y="30" width="80" height="30" class="fill-acc" stroke="currentColor" fill-opacity="0.25"/>
    <text x="660" y="50" text-anchor="middle">bitstream</text>
  </g>
  <text x="20" y="74" text-anchor="middle">0</text>
  <text x="80" y="74" text-anchor="middle">2</text>
  <text x="410" y="74" text-anchor="middle">{{ch11.raw.bs}}</text>
  <text x="700" y="74" text-anchor="end">{{ch10.dst}}</text>

  <line x1="240" y1="78" x2="240" y2="106" stroke="currentColor"/>
  <path d="M236 100 L240 108 L244 100 Z" fill="currentColor"/>
  <text x="248" y="96">lit_streams()</text>
  <text x="20" y="130">work memory</text>
  <rect x="170" y="110" width="270" height="30" class="fill-sheet" stroke="currentColor" stroke-dasharray="4 3"/>
  <text x="305" y="130" text-anchor="middle">8 slots, one stream each</text>

  <line x1="300" y1="140" x2="300" y2="196" stroke="currentColor"/>
  <path d="M296 190 L300 198 L304 190 Z" fill="currentColor"/>
  <text x="308" y="172">8-byte copies</text>

  <g class="acc">
    <line x1="660" y1="60" x2="496" y2="194" stroke="currentColor"/>
    <path d="M492 188 L490 199 L501 195 Z" fill="currentColor"/>
    <text x="606" y="130">put_bitstream()</text>
  </g>

  <text x="20" y="194">the compressed page: {{letters.coded.len}} bytes</text>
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
</svg>
</div>
<figcaption>dst before and after the literals are coded, not to scale: the 8 streams are written into slots, copied over the raw literals' old place, and the bitstream moves from the back to behind them.</figcaption>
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
- `{{ch11.byte2}}`: table {{ch11.set}}, and no deltas. Table {{ch11.set}} is the one for text.
- `{{ch11.sizes.hex}}`: the sizes of the 8 streams, {{ch11.sizes_comma}}, with {{ch11.width}} bits each.
- From byte {{ch11.q.0}} to {{ch11.q8hex}}: the streams. The first one starts with {{ch11.s0.codes5}},
  the codes of literals 0, 8, 16, 24 and 32.
- `{{letters.b.hex}}`: the bitstream.
@assert ch11.set == 0 and lit[0].len[0x65] == 4 and lit[0].len[0x20] == 4 and ch11.byte2 == "00"

How was the table found? These are the sums for the {{ch11.sample.n}} sampled literals:

| table | bits of the sample | times {{ch11.sample.step}}, in bytes |
| --- | --- | --- |
| {{ch11.rank.0.table}} | {{ch11.rank.0.bits}} | {{ch11.rank.0.est}} |
| {{ch11.rank.1.table}} | {{ch11.rank.1.bits}} | {{ch11.rank.1.est}} |
| {{ch11.rank.2.table}} | {{ch11.rank.2.bits}} | {{ch11.rank.2.est}} |
| others | {{ch11.others.min}} to {{ch11.others.max}} | |

The best table for the deltas would take about {{ch11.sample.delta}} bytes. So the literals stay as they
are. And then the rule: {{ch11.sample.plain}} + {{ch11.coded_min}} = {{ch11.sample.lhs}} is less than
{{ch11.n}} - {{ch11.n16}} = {{ch11.sample.rhs}}, so they are coded.
@assert ch11.full.set == ch11.set and ch11.sample.plain + ch11.coded_min == ch11.sample.lhs < ch11.sample.rhs == ch11.n - ch11.n16 and ch11.sample.delta > ch11.sample.plain

::: try Compress a page of your own
In a scratch directory, with the repository's path in `$R` (`R=/path/to/seqlz`):

```c
#include <stdio.h>
#include "seqlz.h"

static struct seqlz_state st;
static u8 page[SEQLZ_BLOCK_SIZE], dst[SEQLZ_COMPRESS_BOUND];

int main(void)
{
	unsigned int k, len, seed = 1;

	for (k = 0; k < 200; k++) {
		seed = seed * 1103515245u + 12345u;
		page[k] = "etaoinshrdlu "[(seed >> 16) % 13];
	}
	len = seqlz_compress(page, dst, &st);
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

## Codes into streams

@@ 1-13
Kernel headers only. [Outside the kernel](book:#ch-linux) there are small replacements with the same
names.

@@ 14-24
How many codes can be collected before they have to be written? The register has 64 bits. Up to 7 can be
left from before, and {{ch11.run}} codes have at most 50. With 6 it could be too many.

These 57 bits are also counted in the 6 bits that an entry has for its length, and there 63 is the
largest number. The two asserts check both limits.

@@ 25-42
Append one code to a stream. This runs for each literal, so it should be as short as possible.

The entry has the length and the code in one number, the length in the low bits. And now look at
`*bits += e`. It adds the *whole* entry, although only the length is needed. The code is added too, but
to the higher bits, where nobody looks. This saves one instruction to cut it off. It is done only once,
when the bits are written.
@more {#ch-literals-enc--lit_put-one-code-into-an-accumulator} Example: the first 5 literals of stream 0
In [the page of letters](#ch-literals-enc--example) these are literals 0, 8, 16, 24 and 32. In the last
column you see the real count, the low 6 bits of `bits`. Everything above them is the garbage that does
not matter.
@assert ch11.run == 5

| literal | `enc[b]` | code | `acc` after | `bits` after | low 6 bits |
| --- | --- | --- | --- | --- | --- |
| `{{ch11.put.0.ch}}` | `{{ch11.put.0.enc}}` | `{{ch11.put.0.code}}`, {{ch11.put.0.len}} bits | `{{ch11.put.0.acc}}` | `{{ch11.put.0.sum}}` | {{ch11.put.0.low}} |
| `{{ch11.put.1.ch}}` | `{{ch11.put.1.enc}}` | `{{ch11.put.1.code}}`, {{ch11.put.1.len}} bits | `{{ch11.put.1.acc}}` | `{{ch11.put.1.sum}}` | {{ch11.put.1.low}} |
| `{{ch11.put.2.ch}}` | `{{ch11.put.2.enc}}` | `{{ch11.put.2.code}}`, {{ch11.put.2.len}} bits | `{{ch11.put.2.acc}}` | `{{ch11.put.2.sum}}` | {{ch11.put.2.low}} |
| `{{ch11.put.3.ch}}` | `{{ch11.put.3.enc}}` | `{{ch11.put.3.code}}`, {{ch11.put.3.len}} bits | `{{ch11.put.3.acc}}` | `{{ch11.put.3.sum}}` | {{ch11.put.3.low}} |
| `{{ch11.put.4.ch}}` | `{{ch11.put.4.enc}}` | `{{ch11.put.4.code}}`, {{ch11.put.4.len}} bits | `{{ch11.put.4.acc}}` | `{{ch11.put.4.sum}}` | {{ch11.put.4.low}} |
@end

@@ 43-59
Writes all complete bytes of a stream. It works as [the one for the
bitstream](seqlz_encoder.h.html#b58), only forwards. It always stores 8 bytes and moves on by the
complete ones. What was too much gets overwritten by the next flush.

This is only possible because each stream has more than enough room behind it. How this can be, when the
streams should be stored directly one after the other, is explained [below](#b161).
@more {#ch-literals-enc--lit_flush-whole-bytes-to-memory-big-endian} Example: the first flush of stream 0
```text
n          = bits & 63 = {{ch11.flush.n}}
acc << {{ch11.flush.shift}}  = {{ch11.flush.sh}}        the {{ch11.flush.n}} bits on top, zeros below
stored     = {{ch11.flush.stored}}   at the start of the slot
p         += {{ch11.flush.n}} >> 3 = {{ch11.flush.moved}}               bits = {{ch11.flush.n}} & 7 = {{ch11.flush.cnt}}
```

`{{ch11.flush.final}}` are finished. Of `{{ch11.flush.part}}` only the first {{ch11.flush.cnt}} bits are
used. The next flush writes this byte again, with more bits in it.
@assert ch11.flush.cnt == 3 and ch11.flush.moved == 3
@end

## Four streams at a time

@@ 60-87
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
the other is slow ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#numbers-that-were-only-in-the-codecs-comments-until-10th-october-2026)).
@end
@more {#ch-literals-enc--noinline} Why this one must not be inlined
Everywhere else `__always_inline` makes it faster, here it's the other way round. All 8 tables are in one
large struct, whose address is known when the kernel is built. With the function inlined, the phone's
compiler sees that `enc` is this address plus the number of the table, and it calculates that again and
again, for each literal. As an argument of a real function it's just a pointer
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)).
@end

@@ 88-104
Each stream takes {{ch11.run}} literals, and then writes. The inner loop has a constant number of
rounds, so the compiler can write them all out.
@more {#ch-literals-enc--runs-of-32-literals} Which literals are these?
In the first half, stream 0 takes literals 0, 8, 16, 24, 32, stream 1 takes 1, 9, 17, 25, 33, and so on
up to stream 3. Together with the second half these are {{ch11.run_lits}} literals. Then comes the next
run.
@assert ch11.run_lits == 40
@end

@@ 105-127
What is left at the end, at most one run. The same thing, but it has to ask for each literal if it's
still there.

At the end a byte might be partly used. It is already written, with zeros behind the last bit, and only
has to be counted.
@more {#ch-literals-enc--the-tail-at-most-4-literals-per-stream-one-switch} Example: a page with {{ch11.tail_n}} literals
The runs take the first {{ch11.tail0}}. Streams 0 to 3 get what is left like this:

```text
{{ch11.tr0.0}}
{{ch11.tr0.1}}
{{ch11.tr0.2}}
{{ch11.tr0.3}}
{{ch11.tr0.4}}
```

And streams 4 to 7:

```text
{{ch11.tr4.0}}
{{ch11.tr4.1}}
{{ch11.tr4.2}}
{{ch11.tr4.3}}
{{ch11.tr4.4}}
```
@assert ch11.tail0 == 200 and ch11.tail4 == 204 and ch11.tail_n == 210
@end

@@ 128-143
The decoder has to know where each stream starts, so the header gets the 8 sizes, packed with as few bits
as possible. With 8 sizes it always ends at a complete byte: 8 numbers with 5 bits are exactly 5 bytes.

Here a store of 4 bytes may write over the end of the header. This is fine, as the streams come there
only afterwards.
@more {#ch-literals-enc--sizes} Example: 8 sizes in {{ch11.width}} bytes
[The page of letters](#ch-literals-enc--example) has the sizes {{ch11.sizes}}. They go into the header one
after the other:

```text
{{ch11.sz.0}}
{{ch11.sz.1}}
{{ch11.sz.2}}
{{ch11.sz.3}}
{{ch11.sz.4}}
{{ch11.sz.5}}
{{ch11.sz.6}}
{{ch11.sz.7}}
```

None of them is above 31, so 5 bits would be enough. But then the header would have to say that it's 5.
Instead both sides [calculate it](seqlz_format.h.html) from the number of literals: with {{ch11.n}} of
them a stream could have 33 bytes, and this needs {{ch11.width}} bits. On average that costs less than a
byte per page.
@assert ch11.width == 6 and F("ch11.sizes").startswith("18, 17,") and (((ch11.n + 7) // 8) * 10 + 7) // 8 == 33
@end

## The rule, and the slots

@@ 144-160
@anchor ch-literals-enc--rule
Is it worth it? The literals are coded only if that saves more than 1/16 of them, and a few bytes on
top.

Why not always, if it saves something? First, zsmalloc stores pages in [size classes](book:#ch-zram).
Saving 5 bytes often doesn't get a page into a smaller class, and then nothing is saved at all. Second,
each read then has to decode the literals. This has a fixed cost, like getting the table into the cache,
also if there are only a few literals.

The step is a prime number, on purpose. Memory is full of fields with 4 or 8 bytes. With a step of 4 the
sample would see the same byte of each number every time, and never the others.
@more {#ch-literals-enc--51} Why {{ch11.coded_min}} bytes?
There is no right value here. It is a trade between size and time, so it was measured. With a low value
a lot of pages get coded which save next to nothing, and each of them is slower to read. With a high
one, pages that would be worth it stay raw. Both directions were tried, and both were worse
([less than 35](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept), [more than 35](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).

The sample counts only the codes. The header with the sizes, and the last byte of each stream, which is
rarely full, are not in it. So a part of these {{ch11.coded_min}} bytes is not saved, but pays for that.
@assert ch11.coded_min == 35 and ch11.header_max == 13
@end
@more {#ch-literals-enc--delta-saves} And {{ch11.delta_min}} bytes for the deltas
The deltas must be clearly better, not only by a bit. Undoing them takes time in each read. A larger
number was tried as well. On a PC only a few pages have deltas, so there is no time to win there. And on a
phone the bytes lost are worth more than the time
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#deltas-only-where-they-save-more-than-12-bytes-no-better-at-20-to-100-bytes-not-kept)).
@assert ch11.delta_min == 12
@end
@more {#ch-literals-enc--raw} Why not code all pages, and have a single layout?
It would be simpler: one way to store literals instead of two. But on a phone about half of the pages
have raw literals, and these are the fast ones. The decoder copies them directly out of the compressed page.
Everything else has to go through the table and a buffer first. With all pages coded they get a bit
smaller, and the time for it is a lot more than it's worth
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#every-block-with-coded-literals-no-raw-ones-03-to-07-fewer-bytes-6-to-8-more-cycles-on-the-mi-9t-not-kept)).
@end

@@ 161-173
@anchor ch-literals-enc--slots
Now to the question where the streams are written. In the page they are stored without any gap. But
where does stream 1 start? This is only known when stream 0 is finished, and we want to write them at
the same time.

One could look at each literal twice: once to add up the sizes, and once to write. Instead, each stream
gets a **slot**, with enough room for the longest it could possibly be. They are written there and then
copied together. Copying a few hundred bytes is a lot cheaper than looking up each literal a second
time.

And where are the slots? In the hash table of the matcher, which nobody needs any more. So this costs no
additional memory.
@more {#ch-literals-enc--asserts} What the asserts check
- The 8 slots fit into the work memory, also for a page that has only literals:
  {{ch11.slots_bytes|grp}} of {{ch11.state_bytes|grp}} bytes.
- The sums of the sample fit into 16 bits. With the longest code for each literal of a full page the sum
  is {{ch11.sample.max_bits|grp}}.
@assert ch11.slots_bytes < ch11.state_bytes and ch11.sample.max_bits < 65536
@end

## The sample

@@ 174-191
Here is the problem: for each literal we want to know the code length in 8 tables. That's 8 lookups and
8 additions.

But a code length is a tiny number, at most 10. So 8 of them fit next to each other in a single 64-bit
number, one byte each. [This table](seqlz_tables.h.html) has them prepared for each of the 256
bytes. Now a single lookup and a single addition is enough for all 8.

A byte can only count up to 255, and this could overflow after {{ch11.sample.run}} literals. Before that
happens, `add_run()` moves the sums into larger, 16-bit lanes. For these one number is too small, so
there are two: one for the even tables, one for the odd ones.
@more {#ch-literals-enc--lanes} Example: 4 literals, 4 additions instead of 32
The literals are `e`, a space, another `e`, and a zero. Here are their entries, first the lengths from
table 0 to 7, and then the number. There table 0 is the last pair of digits:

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

@@ 192-214
Find the best of the 8. The sum and the number of the table are put into one value, with the sum on top.
Then the smallest value is the smallest sum, and the table comes with it for free. There is no branch for
"is this one better", which the CPU could only guess.

@@ 215-242
@anchor ch-literals-enc--deltas
@anchor ch-literals-enc--choice
Price each sampled literal twice, as it is and as its delta. That is why the encoder has collected [the
bytes for the deltas](#ch-encoder--refs): with both arrays side by side a delta is only a XOR, and nobody
has to know where in the page this literal was.

At the end there are 16 sums, and the best one wins, if it's clearly better.
@anim pricing The sums of the sample, one add per literal, and their move into the 16-bit lanes
@more {#ch-literals-enc--sample} How good is a sample?
Good enough to find the right table: compared to looking at each literal, the pages get larger by a
fraction of a byte. Looking at all the literals was a third of the work of this file, and the sample
made the writes faster on both phone cores
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#the-literal-table-from-a-sample-the-streams-into-slots-level-2-writes-14-to-18-faster-on-the-mi-9t-for-05-bytes-per-page-kept-the-sample-before-the-pass-level-3-from-the-counts-and-four-counts-not-kept)).

Sometimes it's wrong, and then a page gets a few bytes larger than with raw literals. The streams are
written by then, and their real size is known. So one could check again and take it back.
But it's rare, and the check is not for free, so the sample has the last word
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#one-level-the-codec-with-level-2-only-and-a-simpler-format-006-smaller-to-002-larger-writes-3-to-4-faster-on-the-mi-9t-kept)).
@end
@more {#ch-literals-enc--delta-prices} Example: the page of pointers
[This page](#ch-matcher--back) has {{delta.ptr.n_lit}} literals, {{delta.ptr.sampled}} are looked at. Most
of them are the low bytes of the pointers, `10`, `20`, `30` and so on. All values are equally
frequent, so a Huffman code can't do much. This changes with the XOR:

| | as they are | as deltas |
| --- | --- | --- |
| different values | {{delta.ptr.distinct.plain}} | {{delta.ptr.distinct.deltas}} |
| the most frequent | `{{delta.ptr.top.plain.0.byte}}`, {{delta.ptr.top.plain.0.n}} times | `{{delta.ptr.top.deltas.0.byte}}`, {{delta.ptr.top.deltas.0.n}} times |
| best table | {{delta.ptr.price.table_plain}} | {{delta.ptr.price.table_deltas}} |
| estimate in bytes | {{delta.ptr.price.plain}} | {{delta.ptr.price.deltas}} |
| real size of the streams | {{delta.ptr.coded.plain}} | {{delta.ptr.coded.deltas}} |

Every second number differs from the one before only in its lowest bit, and here this is the `10`. So
nearly half of the literals become the same byte. The estimate is {{delta.ptr.price.deltas}} + {{delta.saves}} against
{{delta.ptr.price.plain}}, so the deltas are used.
@assert delta.ptr.price.deltas + delta.saves < delta.ptr.price.plain and delta.ptr.coded.deltas < delta.ptr.coded.plain and delta.ptr.top.deltas[0].byte == "10"
@end

## Writing it

@@ 243-254
Now the deltas are really made, 8 at a time. They overwrite the other bytes, which are not needed any
more. The literals are still there unchanged.

A XOR has no carry from one byte to the next. So 8 bytes in a 64-bit number are 8 independent deltas, and
nothing has to be done for it. With a subtraction each byte could borrow from its neighbour.
@more {#ch-literals-enc--delta-write} Example: the first literals of the page of pointers
```text
literals      {{delta.ptr.plain}}
the others    {{delta.ptr.refs}}
deltas        {{delta.ptr.deltas}}
```

The first sequence starts at the very beginning of the page, so its literals have only zeros to go with,
and stay as they are. After that each literal is the low byte of the next pointer, and the byte 8 before
is the low byte of the last one.
@assert delta.ptr.seq[0].kept == delta.ptr.seq[0].ll == 9 and delta.ptr.seq[1].dist == 8
@end

@@ 255-278
@anchor ch-literals-enc--overview
Write the streams into the slots, and then the header.

They can't be written directly to their place. Mostly the raw literals are still there, and these are
what we are reading. So one of the two has to be somewhere else for a moment. And once the streams are
in the slots, nobody needs the raw literals any more, and the header can go over them.
@more {#ch-literals-enc--header} Three examples for byte 2
It has two fields: the table in bits 0 to 2, and in bit 3 if there are deltas.

| page | table | deltas | byte 2 |
| --- | --- | --- | --- |
| [letters](#ch-literals-enc--example) | {{ch11.set}} | no | `0x{{ch11.byte2}}` |
| [pointers](#ch-matcher--back) | {{delta.ptr.table}} | yes | `{{delta.ptr.t}}` |
| [counters](#ch-literals-dec--counters) | {{delta.ctr.table}} | yes | `{{delta.ctr.t}}` |
@assert letters.coded.delta == 0 and int(delta.ptr.t, 16) == delta.ptr.table + 8 and int(delta.ctr.t, 16) == delta.ctr.table + 8
@end

@@ 279-296
Now move the streams to where they belong, one after the other. 8 bytes at a time, and what is too much
gets overwritten by the next stream. After the last one [comes the
bitstream](seqlz_encoder.h.html#b204), so nothing has to be exact here.
@anim slots The streams written into slots, then copied over the raw literals

@@ 297-320
@anchor ch-literals-enc
All of it in a few lines: take a sample, and then write the literals, their deltas, or nothing at all.

For a page that stays raw nearly everything is already done. The encoder has written the literals to
where they belong, and only their number is missing. So for these pages all of this has cost just the
sample.

The `memcpy()` is for the case that [the whole page became literals](seqlz_encoder.h.html#b232). Then they
are still in the original page.
