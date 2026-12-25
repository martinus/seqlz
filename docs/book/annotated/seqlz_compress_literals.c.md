# src/seqlz_compress_literals.c

The literal coder of levels 2 and 3. `seqlz_compress.c` first writes the page with raw literals, as at
level 1. Then the coder prices a sample of them, every {{ch11.sample.step}}th at level 2, in all 8 fixed
literal tables and takes the cheapest table. Where the sample says that coding cannot pay, the page stays
raw right there. Otherwise the coder writes the 8 streams into slots in the matcher's hash table, which is
free once the matcher is done, and copies them over the raw literals if that saves enough
([the format](book:#ch-format--coded)). So the coded literals cost no work memory. The sequences'
bitstream does not change; it only moves down behind the coded literals. The decoder's side is
[`seqlz_decompress_literals.c`](seqlz_decompress_literals.c.html).

A reading order that follows the call:

1. Level 2's entry point, [`seqlz_code_literals()`](#b382), which `seqlz_compress_block()` calls.
2. [`lit_sample()`](#b273) prices the sample and picks the table; [the rule](#b209) decides whether coding
   can pay.
3. [`code_slots()`](#b310) writes [the streams into slots](#b310) with [`lit_streams()`](#b113), checks
   the rule again on their real sizes, writes [the header](#b345) and moves the streams and the bitstream
   [into place](#b362).

Level 3 does the same and more: it can store the literals as deltas to earlier bytes of the page, and can
give a page a literal table of its own. Its lines are 412 to the end ([Part IV](#b410)), and it ends in
`code_slots()` too. A build of level 1 has none of this file.
@more {#ch-literals-enc--example} The page of letters, before and after
The page this file's panels take apart: {{ch11.letters}} letters, each drawn from `etaoinshrdlu` and a
space by the C library's classic linear congruential generator, `seed = seed * 1103515245 + 12345`
from `seed = 1`, taking `(seed >> 16) % 13`, then {{ch11.zeros}} zero bytes. The first 24 letters are
`{{ch11.first24}}`. The matcher finds {{letters.seqs}} sequences: {{ch11.n}} literals, the letters and
the first zero, and a match of {{ch11.ml}} bytes at offset {{ch11.off}} that copies the zero byte to
the end of the page, then the last sequence with no literals. At level 1 the page has
{{letters.len}} bytes, at level 2 {{letters.coded.len}}, and at level 3 the same, as level 3 codes
it with a fixed table too: {{ch11.n}} literals are too few for a table of their own.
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

The offsets under the second row are `q[0]` to `q[8]` for this page, from `d`. Bytes
{{letters.coded.len}} to {{ch11.raw.last}} keep what they held, but are no longer part of the page.
The next panel has its bytes and the sample's prices. The panels of the blocks follow it step by
step: [the width](#ch-literals-enc--width), [stream 0's codes](#ch-literals-enc--lit_put-one-code-into-an-accumulator),
[its first flush](#ch-literals-enc--lit_flush-whole-bytes-to-memory-big-endian),
[the tail](#ch-literals-enc--the-tail-at-most-4-literals-per-stream-one-switch),
[the sizes](#ch-literals-enc--sizes) and [the header](#ch-literals-enc--header).
@end
@more {#ch-literals-enc--bytes} The page of letters, byte by byte
The {{letters.coded.len}} bytes of [the page of letters](#ch-literals-enc--example) at level 2:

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

- `{{ch11.u16}}` is `{{ch11.u16hex}}`: coded literals, `{{ch11.u16hex}} & 0x7fff = {{ch11.n}}` of
  them.
- `{{ch11.byte2}}` is code `0x{{ch11.byte2}} & 15 = {{ch11.set}}`, table {{ch11.set}}, and width
  `5 + (0x{{ch11.byte2}} >> 4 & 7) = {{ch11.width}}`. Table {{ch11.set}} is one of the two tables for
  text: `e` {{lit.0.len.101}} bits, the space {{lit.0.len.32}}.
@assert ch11.set == 0 and lit[3].len[0x65] == 4 and lit[0].len[0x65] == 4 and letters.l3.len == letters.coded.len and ch11.n < own.enc.min_lits
- `{{ch11.sizes.hex}}` are the 8 sizes, {{ch11.sizes_comma}}, {{ch11.coded}} bytes in all. The
  streams start at byte {{ch11.q.0}} and end at {{ch11.q.8}}, `{{ch11.q8hex}}`.
- Stream 0 begins `{{ch11.s0.head4}}`, `{{ch11.s0.head4bin}}`, which table {{ch11.set}}'s codes cut
  into {{ch11.s0.codes5}}: literals 0, 8, 16, 24 and 32. It has {{ch11.s0.bits}} bits, so its last
  byte, `{{ch11.s0.lasthex}}`, holds `{{ch11.s0.lastbits}}` and {{ch11.s0.zeros}} zero bits.
- `{{letters.b.hex}}` from byte {{ch11.q.8}} on is the sequences' bitstream, the same {{ch11.bs}}
  bytes that followed the raw literals.

The pricing, on every {{ch11.sample.step}}th literal, {{ch11.sample.n}} of the {{ch11.n}}, one sum per
table ([the sample](#b273)):

| table | bits of the sample | times {{ch11.sample.step}}, in bytes |
| --- | --- | --- |
| {{ch11.rank.0.table}} | {{ch11.rank.0.bits}} | {{ch11.rank.0.est}} |
| {{ch11.rank.1.table}} | {{ch11.rank.1.bits}} | {{ch11.rank.1.est}} |
| {{ch11.rank.2.table}} | {{ch11.rank.2.bits}} | {{ch11.rank.2.est}} |
| others | {{ch11.others.min}} to {{ch11.others.max}} | |

Tables {{ch11.rank.0.table}} and {{ch11.rank.1.table}} tie, and the tie keeps the lower number. Priced
on every literal, table {{ch11.full.set}} would have won, {{ch11.full.bits}} bits against
{{ch11.full.set_bits}}: that is what the sample costs here. With the margin, `{{ch11.rank.0.est}} + {{ch11.coded_min}} = {{ch11.sample.lhs}}` is below
`{{ch11.n}} - {{ch11.n}} / 16 + {{ch11.sample.margin}} = {{ch11.sample.rhs}}`, so the streams are
written. On their real sizes, `{{ch11.coded}} + {{ch11.coded_min}} = {{ch11.rule.lhs}}` is less than
`{{ch11.n}} - {{ch11.n}} / 16 = {{ch11.rule.rhs}}`, by {{ch11.rule.gap}} bytes ([the rule](#b209)). It
saves {{ch11.saves}} bytes, {{ch11.saves_pct}}% of the {{letters.len}} bytes with raw literals.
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

Build it with `gcc -O2 -I$R/src ex.c $R/src/seqlz_*.c seqlz_tables.c`, the tables from `$R/tools/gen-tables/gen-tables.sh seqlz_tables.c`.
It prints the page above, 16 bytes to a line, and ends with:

@output ch11-letters 10-11

With {{ch11.lraw}} letters instead of 200 the literals stay raw, with one more they are coded.
@assert ch11.lraw < 200 and ch11.lraw_coded == 1
:::
@end
@more {#ch-literals-enc--cost} What coding the literals costs, measured
The pricing is cheap, writing the streams is not, and a page that keeps its raw literals has paid for
the pricing too. On the Cortex-A55, the literal coder, then a function `code_literals()`, took about 5400 cycles, 3 µs, per page in the
hot loop of the userspace benchmark in October 2026: `seqlz-2` compressed a page in 47 640 cycles,
`seqlz-1` in 42 241. Most pages paid part of that even when they stayed raw: in that sample 14 582 of
19 387 pages kept their raw literals, about 404 literals each, all priced in all 8 tables first. Pricing only
every 8th literal first, to send hopeless pages back early, made compression slower, because the
literals of most raw pages come close to paying, and the coded ones still needed the pass over every
literal for their sizes
([item 8 of "Six choices"](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#8-coded-literals-on-the-a55-78-instructions-per-literal-at-one-per-cycle)).
Since 31st October 2026 level 2 has no such pass: the table comes from every
{{ch11.sample.step}}th literal and the sizes from the streams themselves, written into slots; measured
with every 5th literal, level 2 wrote a page 1.4% to 1.8% faster on the Mi 9T for 0.5 bytes per page
([the sample](#ch-literals-enc--sample)).
This is where `seqlz-1`, which never codes its literals, gains on the phone: in an earlier
measurement on the Mi 9T's little core, `seqlz-2` stored 55 bytes per page less and took
4.2 µs more per page written, with 0.34 reads per write
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#a-second-phone-dump-after-12-hours-of-use-seqlz-fast-reads-faster-than-lzo-rle-at-p99)).
Which of the two a phone should use depends on how it values a byte against a µs, and that is not
settled; level 3 is [a third choice](#ch-literals-enc--cost3).
@end
@intro 3
Level 3's literals, the block from line 410 to the end. Before level 3 codes the literals as level 2 does,
it may turn them into deltas to earlier bytes of the page, and it may build a literal table for this page
alone. A reading order that follows the call:

1. Right after matching, [`seqlz_delta_literals()`](#b584) picks a delta with
   [`pick_delta()`](#b521), from the records the encoder wrote behind the literals, and where a delta
   pays, writes the deltas into the matcher's state.
2. [`seqlz_code_own()`](#b990), level 3's entry point, picks the best fixed table from a sample, every
   {{own.enc.sample_step}}th literal. From {{own.enc.min_lits}} literals on it also
   [counts the bytes](#b619) and tries [a table of the page's own](#b887), and it takes the cheaper of
   the two.
3. [`code_slots()`](#b310), the one that level 2 uses, writes the page. Only the place of the slots
   differs [if the matcher's state is full of deltas](#b1015).
@more {#ch-literals-enc--cost3} What level 3's literals cost, measured
On 22nd December 2026, in the Mi 9T's own kernel and with 0.73 reads per page written, level 3 stored a
page of a phone session in 897.5 bytes and took 20.36 µs for it on the Cortex-A76, where level 2 took
16.81 µs for 994.5 bytes and `zstd` 3 52.20 µs for 951.4
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)).
So the deltas and the page's own table, nearly all of the difference between the two levels, save about
27 bytes per µs, less than half of what level 2 saves per µs over level 1.

Level 3 was slower before, and most of what it lost was work that did not pay. In December 2026 it stopped
trying a table of its own on pages with fewer than {{own.enc.min_lits}} literals, prices deltas and tables
on a sample instead of on every literal, takes a delta only if it saves about {{delta.saves_bytes}} bytes,
and has the matcher of the other levels. The first of these steps made it 5.9% faster per page written in
the kernel VM for 1.1% more memory ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3s-own-table-from-1280-literals-its-deltas-priced-on-every-29th-59-less-time-per-page-in-the-vm-for-11-more-memory-kept)), the others together 12% on the
A76 and 8% on the A55, with warm reads, for 2.1% more bytes ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)). The price of
all of it: 882.9 bytes per page on ten samples of 20 000 pages, where it was 856.3.

Where the bytes come from: the deltas saved 5.0% of them when they came in, on 22nd October 2026 with one
rule for all three ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#one-rule-for-which-literals-are-deltas-045-fewer-bytes-a-simpler-spec-kept)).
@assert own.enc.min_lits == 1280 and delta.saves_bytes == 58
@end

## Three ways to store the literals

@@ 1-20
The includes are the kernel's own headers: `static_assert()` from `build_bug.h`, `div_u64()` from
`math64.h`, `min()`, `sizeof_field()`, `memmove()` and `memcpy()`, `swab64()`, and `BIT()`, `U16_MAX`, the
unaligned loads and stores. Outside the kernel, `src/linux/` has stand-ins of the same names. Everything after them is
under `#if SEQLZ_LEVELS >= 2`: a build of level 1 compiles the file to nothing.

## Lanes of 8 tables

@@ 21-42
The one reader of the 16-bit lanes: 4 tables in `even`, 4 in `odd`, e.g. table 5 is bits 32 to 47 of
`odd`. The sample of [`lit_sample()`](#b273) goes through it, and at level 3 also the four sums of
[`pick_delta()`](#b521), which wants only the bits.
@more {#ch-literals-enc--lit-bits} Table 5's sum of 4 literals, read out
Table 5 is odd, so its sum is in `odd`, in lane `5 / 2 = 2`, bits 32 to 47. For [the 4 literals `e`, space,
`e` and a zero](#ch-literals-enc--lanes), `odd` shifted right by 32 is `{{ch11.odd32}}`, and `& U16_MAX`
gives `0x{{ch11.sum.5.hex}} = {{ch11.sum.5.dec}}`, table 5's sum.
@end

@@ 43-55
The sums of the code lengths start in 8-bit lanes, 8 tables in one `u64`, one add per literal. Before
an 8-bit lane can overflow, `lanes_spill()` adds them into 16-bit lanes: `x & lanes` keeps the even
bytes in place, `x >> 8 & lanes` moves the odd ones down by a byte.
@more {#ch-literals-enc--lanes} `e`, space, `e`, zero: 4 adds instead of 32
To price a literal in all 8 tables, the obvious loops are 8 loads and 8 adds per literal; the first
version in the project, a histogram followed by 8 times 256 products, cost 1400 ns on pages with few
literals ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#seqlz-fast-lit-one-of-8-literal-tables-per-page)).
[`lit_cost`](seqlz_tables.h.html#b159) has one `u64` per byte value, with its code length in table
`k` in byte lane `k`, so one add prices a literal in all 8 tables ([SWAR](#ch-cpu--swar)). The
kernel may not use vector registers here. A lane holds at most 255: 25 codes of at most 10 bits,
`LIT_COST_RUN`, sum to at most 250, and a 26th could overflow into the next lane. So after 25 adds
`lanes_spill()` moves the 8 byte lanes into the 16-bit lanes of `even`, tables 0, 2, 4 and 6, and
`odd`, tables 1, 3, 5 and 7.

The 4 literals `65 20 65 00`, `e`, a space, `e` and a zero byte, have these `lit_cost` entries, table
7 in the top byte:

```text
{{ch11.cost.65}}
{{ch11.cost.20}}
{{ch11.cost.00}}
```

`x` after the 4 adds, and the split:

```text
x                = {{ch11.x}}
x & lanes        = {{ch11.even}}    even: tables 6, 4, 2, 0 = {{ch11.sum.6.dec}}, {{ch11.sum.4.dec}}, {{ch11.sum.2.dec}}, {{ch11.sum.0.dec}}
x >> 8 & lanes   = {{ch11.odd}}    odd:  tables 7, 5, 3, 1 = {{ch11.sum.7.dec}}, {{ch11.sum.5.dec}}, {{ch11.sum.3.dec}}, {{ch11.sum.1.dec}}
```

4 adds instead of 32. Both levels do this for [their sample](#b273), and level 3 for
[its deltas](#b480), four sums side by side.
@end

## Codes into streams

@@ 56-73
Coding one literal is two loads, a shift, an OR and an add. `*bits += e` adds the whole entry, not
`e & 63`: the code lands in bits 8 and up, where nothing reads it, and the low byte keeps counting, so
the mask is paid once per flush, in `lit_flush()`, not once per literal. `acc` is never cleared
either: the bits a flush wrote stay in it and fall off the top as later codes shift in. Until 10th
November 2026 each stream had two counts, `cnt` and `sum`.
@more {#ch-literals-enc--lit_put-one-code-into-an-accumulator} Stream 0 of the page of letters, code by code
`e & 63U` is the code's length: the low byte holds at most 10, and the mask lets the compiler see a
shift below 64, for UBSan ([the masks](#ch-internal--masks)). In `*bits += e` the codes add only into
bits 8 and up, and a carry never goes down, so the low byte stays the count; between two flushes it
is at most $7 + {{ch11.run}} \times 10 = 57$, and `lit_flush()` reads `*bits & 255U`. Stream 0 of [the page of letters](#ch-literals-enc--example), in
table {{ch11.set}}, gets literals 0, 8, 16, 24 and 32 in its first run:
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
Writes the last bytes of the last stream when [it goes into place](#b362): behind it is the bitstream,
which an 8-byte store could run into. A loop of up to 7 stores is fine, as it runs once per page.

@@ 88-112
Writes the whole bytes of a stream's accumulator, like level 1's
[`enc_flush()`](seqlz_encoder.h.html#b117) but forwards. The shift puts the `n` bits not yet in memory
on top, with zeros below, and a byte swap followed by a little-endian store is a big-endian store: the
stream's first bit is the top bit of its first byte. The zeros are also what the format wants after a
stream's last code ([how a page ends](book:#ch-format--end)).

It always stores 8 bytes and has no test for room, as each stream has a slot with room for them
([`LIT_SLOT()`](#b225)).
@more {#ch-literals-enc--lit_flush-whole-bytes-to-memory-big-endian} The first flush of stream 0, step by step
`swab64()` followed by a little-endian store is a big-endian store, the order the decoder reads. With
8 bytes of room the flush writes all 8, the zeros past the bits landing in the stream's own room for
later flushes to overwrite. A partial last byte is written again by the next flush. The byte swap and the
little-endian store are two steps, not one `put_unaligned_be64()`; on a big-endian machine
`put_unaligned_le64()` swaps the bytes itself, so the bytes in memory are the same on every machine, which
CI checks on s390x.

The mask in the shift matters only for `n = 0`: at a stream's last flush, when no bits came since the
flush before and those ended on a byte boundary. The store of 8 then lands past the stream's end, on
bytes the copy into place does not keep.

For stream 0 of [the page of letters](#ch-literals-enc--example), the first flush:

```text
n        = bits & 255 = {{ch11.flush.n}}
acc<<{{ch11.flush.shift}}  = {{ch11.flush.sh}}        the {{ch11.flush.n}} bits on top, zeros below
w        = {{ch11.flush.w}}        bswap64
stored   = {{ch11.flush.stored}}   at q[0], byte {{ch11.q.0}} of the page
p       += {{ch11.flush.n}} >> 3 = {{ch11.flush.moved}}               bits = {{ch11.flush.n}} & 7 = {{ch11.flush.cnt}}
```

The bytes `{{ch11.flush.final}}` are final; `{{ch11.flush.part}}` holds {{ch11.flush.cnt}} bits of
stream 0, `{{ch11.flush.partbits}}`, and the next flush writes that byte again, with the next codes
below those bits.
@assert ch11.flush.cnt == 3 and ch11.flush.moved == 3
@end
@more {#ch-literals-enc--in-place-before} What the slots removed: a test at every flush, measured
Until 22nd December 2026 level 3 wrote its streams straight to their final place, each right behind the one
before, and near a stream's end an 8-byte store would have reached into the next one. So each flush there
asked whether 8 bytes were free. Level 2 has had slots since 31st October, and when its copy of the flush
lost that test on 10th November, clang 9 for the Mi 9T ran 138 instructions per 16 literals instead of
195, and level 2 wrote 0.7% faster on the A76 and 1.1% on the A55, in zram in the phone's kernel
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-2s-streams-without-the-test-for-room-one-bit-count-per-stream-5-literals-per-flush-level-2-writes-07-and-11-faster-on-the-mi-9t-level-3-06-and-10-kept-the-bit-readers-refill-inlined-and-a-matcher-on-a-pointer-not-kept)).
With both levels in slots there is one flush and no test.
@end

## Four streams at a time

@@ 113-137
Called by [`code_slots()`](#b310), the one caller, so there is one copy of these loops for both levels.
Literal `k` goes into stream `k % 8` so that the decoder can take one literal from each of the 8 streams
per round and still write them in order ([the decoder](seqlz_decompress_literals.c.html)). On this side
a stream is one chain, each code waiting for the shift before it, so 4 accumulators run side by side,
twice; one stream after the other cost about 3.5 cycles per literal
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#numbers-that-were-only-in-the-codecs-comments-until-10th-october-2026)).
`ends[]` says how long each stream became, which nobody knows before it is written.
@more {#ch-literals-enc--streams} Why 4 streams at a time, measured
Appending a code is `acc = acc << len | code`, and the next code of the same stream needs the result:
one stream is one chain where every step waits for the one before. Written one stream after the
other, that cost about 3.5 cycles per literal, measured with commit `34080eb`
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#numbers-that-were-only-in-the-codecs-comments-until-10th-october-2026)).
With 4 accumulators, 4 chains run side by side on an out-of-order CPU
([dependency chains](#ch-cpu--chains)). The outer loop runs twice, streams 0 to 3 and 4 to 7. Each
stream has 3 live values, `p`, `a` and `b`, and `l` walks this half's literals so that the loop indexes
from one pointer.

Why not 8 streams at once is not written down. A guess, not measured: 8 streams of 3 live values
each would be 24, and x86-64 has 16 general registers. In the kernel, "8 streams, 4 in one loop, twice" wrote a page in 7590 ns at p50 and
12 030 ns at p99 on a desktop's zram pages, against 7530 and 12 030 ns with the 4 streams of the
format before in one loop
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#seqlz-fast-lit-one-of-8-literal-tables-per-page)).
@end

@@ 138-154
One pass of the outer loop is a run: {{ch11.run_lits}} literals of the page, {{ch11.run}} per stream.
This half's 4 streams take theirs, `l[j]` to `l[j + 3]` for every 8th `j`, then each is flushed once.
`LIT_FLUSH_RUN` is the most that the `static_assert` lets through, and more literals per flush means
fewer flushes per page ([measured](#ch-literals-enc--runs-of-32-literals)).
@more {#ch-literals-enc--runs-of-32-literals} Which literals a run takes, and why 5 per stream
A run is `run`, {{ch11.run_lits}} literals of the page, {{ch11.run}} for each stream of this half: for
`half = 0` and `k = 0`, stream 0 gets literals 0, 8, 16, 24 and 32, stream 1 gets 1, 9, 17, 25 and 33;
for `half = 4`, `k` starts at 4 and `l` points 4 literals further. The highest literal of a run is
`k + run - 5`, and the condition `k + run - 4 < n_literals` asks for one more, so after the loop each
stream of this half has at most {{ch11.run}} literals left.

Until 10th November 2026 a run was 4 per stream. A flush is a shift, a byte swap, a store and an
update of `p` and the count, so fewer flushes per literal pay a little: on the Mi 9T, in zram in the
phone's kernel, one module each, 5 instead of 4 left level 2's writes on the A76 at 11.24 µs per page
and took the A55's from 30.96 to 30.79 µs, with about 800 kernel instructions per page fewer
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-2s-streams-without-the-test-for-room-one-bit-count-per-stream-5-literals-per-flush-level-2-writes-07-and-11-faster-on-the-mi-9t-level-3-06-and-10-kept-the-bit-readers-refill-inlined-and-a-matcher-on-a-pointer-not-kept)). 6 would not fit: $7 + 60 = 67$ bits.
@assert ch11.run_lits == 40
@end

@@ 155-190
Fewer literals than a run are left, so they go in without a flush in between. Cases 0 and 4 share
`a0`, which is stream 0 in the first half and stream 4 in the second, and `k += 4` after every fourth
literal jumps over the other half's. The last flushes can leave a partly filled byte, already in
memory with zeros below its bits; `p` stays on it, and the `+ (b0 != 0)` counts it.
@more {#ch-literals-enc--the-tail-at-most-4-literals-per-stream-one-switch} The tail of the page of letters
Cases 0 and 4 both go to `a0`, which is stream 0 for `half = 0` and stream 4 for `half = 4`, so one
switch serves both halves. [The page of letters](#ch-literals-enc--example), {{ch11.n}} literals,
has a tail of one literal, so take a page of `n = {{ch11.tail_n}}`. For `half = 0` the runs end at
`k = {{ch11.tail0}}`, and the tail takes:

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

For `half = 4` the tail starts at `k = {{ch11.tail4}}`, stream 4, and after {{ch11.tr4.last}} the
skip makes `k` {{ch11.tr4.jump}}, past the end, where the loop condition stops it.
@assert ch11.tail4 % 8 == 4 and ch11.tr4.jump > ch11.n
@end

@@ 191-208
Called by `code_slots()` for the header. With exactly 8 sizes, their `8 * width` bits are always
`width` whole bytes: the loop ends with nothing left in `acc`, so no last partial byte needs a store.
The decoder's `lit_stream_sizes()` reads them back
([the decoder](seqlz_decompress_literals.c.html#b71)).
@more {#ch-literals-enc--sizes} The 8 sizes of the page of letters in 5 bytes
The 8 sizes are one number of `8 * width` bits, little endian, size 0 in the lowest `width` bits
([format.md](https://github.com/martinus/seqlz/blob/main/docs/format.md#layout-of-a-compressed-block)).
`acc` holds at most $7 + 12 = 19$ bits, and after 8 sizes `8 * width` bits, whole bytes, have gone out,
exactly `width` bytes. The sizes of [the page of letters](#ch-literals-enc--example), {{ch11.sizes}}
with `width = {{ch11.width}}`, become the {{ch11.width}} bytes `{{ch11.sizes.hex}}`: in binary, little
end first, `10010` (18), `10001` (17), and so on.
@assert ch11.width == 5 and F("ch11.sizes").startswith("18, 17,")
@end

## The rule, the sample and the slots

@@ 209-224
The rule: the literals are coded only where that saves more than 1/16 of them plus `coded_min` bytes,
{{ch11.coded_min}} at level 2 and {{ch11.coded_min_own}} at level 3, not counting the header.
zsmalloc's size classes are 16 bytes apart, so a few bytes less often save nothing, while every read
of a page with coded literals pays a fixed time for the literal table and the decode.

It is asked twice: with the sample's estimate and a `margin`, before any stream is written, and with the
streams' real sizes and no margin.
@more {#ch-literals-enc--rule} What the rule saves, and why 1/16 of the literals
The page with raw literals has `2 + n` bytes before the bitstream, the coded one `3 + w + e + desc +
coded`, with `e` 1 with deltas, else 0, and `desc` 0 for a fixed table. If the rule holds, the page
shrinks by more than {{ch11.save_min}} bytes at level 2 and {{ch11.save_min_own}} at level 3, plus
$\frac{1}{16}$ of the literals, with the largest `w` of 12 and no deltas, and by one byte less with
deltas. For `n = 0` the right side is 0 and the page stays raw.

zsmalloc stores a page in a size class, and classes are at least 16 bytes apart
([zram](#ch-zram)). A page a few bytes smaller often lands in the same class and saves nothing, while
every read of it pays for decoding the literals. Coding the literals wherever they save anything at
all gave less than 0.1 points more on a desktop's zram pages of September 2026, in userspace
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#seqlz-fast-lit-one-of-8-literal-tables-per-page)).
@end
@more {#ch-literals-enc--51} Why {{ch11.coded_min}} and {{ch11.coded_min_own}} bytes, measured on the Mi 9T and the PC
A page with coded literals costs a fixed time to read, whatever the number of literals: the decoder
brings the page's 2 KiB literal table into the cache and decodes the literals into a buffer first
([the decoder](#ch-literals-dec)). On a phone's little core, which has few cache misses in flight,
that is several µs.

::: measured 51 bytes instead of 19, on the Mi 9T and on the PC, 5th October 2026
Before 5th October 2026 the minimum was 19 bytes. In the Mi 9T's own kernel, 20 000 of the phone's
zram pages, clocks fixed, a minimum of 51 coded 24.9% instead of 38.8% of the pages. Pages
got 7.9 bytes larger on average, and the time per page written ($\text{write} + 0.34 \times \text{cold read}$, the reads per write of then) got 2.7 µs
shorter on the Cortex-A55 and 1.1 µs shorter on the Cortex-A76. $\frac{2}{16}$ of the literals instead of $\frac{1}{16}$
coded about as few pages, for 12.3 bytes and less time saved. On desktop pages 51 costs 9 bytes per
page, for 0.1 µs in the kernel VM on a Ryzen 9 7950X, within what two boots of the same build
differ. 51 is the best of the three minimums measured, 19, 51 and 115, not a measured optimum.
Measured again with the prefetches of items 4 and 7 of "Six choices", 51 saved 0.8 µs on the A55 and
0.4 µs on the A76, both within the noise there; it stayed. Sources:
[explored-designs.md, "Coded literals only where they save 51
bytes"](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#coded-literals-only-where-they-save-51-bytes-27-µs-per-page-written-less-on-the-a55-kept)
and [item 9 of "Six
choices"](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#9-the-51-bytes-of-coded-literals-only-where-they-save-51-bytes-again-with-item-4s-and-7s-prefetches).
:::

51 was chosen for level 2's reads, and level 3 took it as it was. On 31st October 2026 each level got
its own: 35 at level 2 stores 3.27 bytes per page less on ten samples of 20 000 pages, -0.33%, for the
same time on the Mi 9T's A76 and writes 0.12 µs slower on its A55; 19 at level 3, together with the 32
bytes of `OWN_SAVES_MIN`, 4.92 bytes less, -0.55%, for writes 0.07 to 0.14 µs faster and warm reads
0.13 µs slower on the A76 and 0.25 µs on the A55, two copies of each build against two of the one
before ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-literal-coding-thresholds-per-level-35-bytes-at-level-2-19-at-level-3-own-tables-from-32-33-and-49-bytes-per-page-less-kept)).
@assert ch11.coded_min == 35 and ch11.coded_min_own == 19
@end
@more {#ch-literals-enc--no-header} Why the rule does not count the header, measured
The rule does not count the header of `3 + w` bytes, nor the delta's byte, on purpose. When the sizes
shrank from 2 bytes to `w` bits, counting the smaller header would have coded 64.7% instead of 56.3% of
a desktop's pages, and on the phone's pages saved 2 bytes per page for 251 ns more per page written on
the A55, with 0.34 reads per write
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#stream-sizes-in-as-many-bits-as-the-largest-needs-kept)).
So the rule kept the old 19 bytes as its constant, which 51 replaced on 5th October 2026, and
{{ch11.coded_min}} and {{ch11.coded_min_own}} per level on 31st October.
@end

@@ 225-259
@anchor ch-literals-enc--slots
The constants of the sample and of the slots. A stream's size is not known before it is written, so each
stream gets a slot of `LIT_SLOT()` bytes: room for the longest stream these literals can have, every one
with a code of 10 bits, plus 9 bytes, 1 for the rounding down of `/ 8U` and 8 for `lit_flush()`'s 8-byte
stores. On a 4 KiB page of literals only, that is {{ch11.slot}} bytes a slot, {{ch11.slots_bytes|grp}} for
all 8, in the {{ch11.state_bytes|grp}} bytes of the matcher's state. `LIT_SLOTS_LOW` is for level 3, where
the deltas may already fill half of that state.
@more {#ch-literals-enc--asserts} What the asserts rely on, in numbers
The first assert is the size of the slots against the matcher's state, {{ch11.slots_bytes|grp}} bytes
against {{ch11.state_bytes|grp}}. The second is the step of
[why the streams never reach the bitstream](#ch-literals-enc--in-place) that the compiler can check: the
largest header, {{ch11.header_max}} bytes, against the u16 plus level 2's minimum, {{ch11.coded_min_h}}.
The third: `struct seqlz_state` is a union of the matcher's table, `u8 literals[SEQLZ_BLOCK_SIZE]` and
`work`, and with the table at least a page, {{ch11.hash_bytes}} bytes, `literals` costs no byte of work
memory. The fourth is the bound of the sample's sums: one table over every {{ch11.sample.step}}th literal
is at most {{ch11.sample.max_bits|grp}} bits, which a 16-bit lane holds. Level 3 has
[asserts of its own](#b966).
@end

@@ 260-272
The width of the stream sizes from one count of leading zeros of their OR. Setting bit 4 makes the
width at least 5 and keeps the OR from being 0, for which `__builtin_clz()` is undefined.
@more {#ch-literals-enc--width} Two widths, worked, and why not 2 bytes per size
`all`, the OR of the sizes, has the highest set bit of the largest one, which is all the width needs, without
a compare per stream. `32 - clz` is the bit width:

| largest size | `all`, the sizes ORed, with bit 4 set | `clz` | `width` | header bytes |
| --- | --- | --- | --- | --- |
| {{ch11.s0.bytes}} bytes, [the page of letters](#ch-literals-enc--example) | `{{ch11.max.bin}}` = {{ch11.max.all}} | {{ch11.max.clz}} | {{ch11.width}} | {{ch11.header}} |
| {{ch11.lit_stream_max}} bytes, the largest a 4 KiB page can have | `0b1010010000` | 22 | 10 | 13 |
@assert ch11.lit_stream_max == 640 and ch11.max.all >= ch11.s0.bytes and 0b1010010000 == 640 | 16

Until 5th October 2026 every size had 2 bytes, a header of 19 bytes ([the format](#ch-format--coded)).
On a desktop's zram pages the largest stream of a page with coded literals was below 128 bytes on 77%
of the pages, the mean over the dumps, so the header is now mostly 9 to 11 bytes
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#stream-sizes-in-as-many-bits-as-the-largest-needs-kept)).
@end

@@ 273-299
The table from a sample: every `step`th literal adds its
[`lit_cost`](seqlz_tables.h.html#b119) entry, its code length in all 8 tables in one add. After
`LIT_COST_RUN`, 25, of them [`lanes_spill()`](#b43) moves the 8-bit lanes into 16-bit ones
([4 adds, worked](#ch-literals-enc--lanes)). The table with the fewest bits wins; a tie keeps the lower
number. Times `step`, its bits estimate the coded bytes of all literals.

`step` is {{ch11.sample.step}} at level 2 and {{own.enc.sample_step}} at level 3, a constant at each of the
two calls, and the function is inlined into both.
@anim pricing The sums of the sample, one add per literal, and their move into the 16-bit lanes
@more {#ch-literals-enc--sample} Why a sample of every {{ch11.sample.step}}th literal, and the margin, measured
Until 31st October 2026 level 2 priced every literal, one `u64` add per literal, one sum per stream,
and that pass was 34% of the coder's instructions at level 2 on x86-64; the pass was needed
for the header, which wants each stream's size before the first stream is written in place. A sample
before the pass did not help: the pass still ran on every coded page. A sample alone picks the table
well, 0.06 to 0.14 bytes per page worse than every literal, so level 2 now takes the table from the
sample and the sizes from the streams, which it writes into [slots](#b310) first. With every 5th
literal that saved 1.6% of level 2's compress instructions for 0.51 bytes per page on ten samples of
20 000 pages; on the Mi 9T level 2 then wrote a page 0.46 µs faster on the A55, 1.4%, and 0.21 µs on
the A76, 1.8%, where two copies of the same build differed by 0.08 and 0.06 µs. The step is a prime,
so that it is not the same byte of each 4- or 8-byte field: every 4th cost 5.3 bytes per page. 7
saves 2.0% of the instructions for 0.67 bytes; 11 and 13 cost more bytes per instruction saved
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-literal-table-from-a-sample-the-streams-into-slots-level-2-writes-14-to-18-faster-on-the-mi-9t-for-05-bytes-per-page-kept-the-sample-before-the-pass-level-3-from-the-counts-and-four-counts-not-kept)).

Most pages that stay raw are far from the rule, so the sample sends them back before any stream is
written. Without that exit, the streams of two thirds of the pages were written for nothing, 6.8%
more instructions than with it; a margin of 16 bytes instead of {{ch11.sample.margin}} saved 0.6% of
the instructions instead of 1.6%, for 0.30 bytes per page instead of 0.51. A page the sample misjudges
by more than the margin stays raw although it would have paid; that is part of the 0.51 bytes.

Level 3 priced every literal until 22nd December 2026, then looked each one up again for the sizes with a
table of its own. With this sample and the slots it needs 4.2% fewer arm64 instructions per page written,
with 0.73 reads, for 0.9 bytes per page more on ten samples ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)).
@end

## code_slots()

@@ 300-309
What the two levels decide differently, in one struct, so that one function writes the page for both. At
level 2 only the first three have a value, the rest is 0.

@@ 310-344
Streams 0 to 2 go to `low` and 3 to 7 to `high`, which are neighbours unless
[level 3 has deltas in the way](#b1015). After `lit_streams()` a stream's size is where it ended, and on those
real sizes [the rule](#b209) decides for good; a description of the page's own table counts too. Up to
here no byte of `d` has changed, so a page that stays raw is returned as it is.
@more {#ch-literals-enc--overview} Where the streams go, and why the raw literals need no copy
The coded literals go where the raw ones were, so the streams are written somewhere else first, or the
raw literals are read from somewhere else. `code_slots()` does the first: the slots are in the per-CPU
matcher's hash table, which is no longer needed once the matcher is done, and the streams go over the raw
literals once all are read. Level 3 did the second until 22nd December 2026, from a copy of the raw
literals in the matcher's table, and needed every stream's size before the first store for it.
@end
@more {#ch-literals-enc--inline} One copy for two levels, and what it was before, measured
The comment says why it is `noinline`: one copy of the largest loops of the coder, and its arrays are not
in the stack frame of `seqlz_code_own()`.

It took some time to get there. Until 4th November 2026 the coder was one function for levels 2 and 3 with
level 2's arguments as constants. Until 23rd October the compilers built one copy of it, and level 2,
zram's default, ran level 3's code with a check at run time; made `__always_inline`, one copy per level,
level 2 took 2.0% fewer instructions to compress a page, 2000 pages of a desktop dump with gcc 16.2 on
x86-64, and the kernel module got about 10 KiB more code (commit `c18ccf0`). On 1st November the pricing of
every literal went from level 2's copy, which halved the coder's text and made level 2 write 1.3% faster on
the Mi 9T's A76
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-2s-coder-without-the-pricing-of-every-literal-the-stream-sizes-without-memcpy-half-the-coders-text-level-2-writes-13-faster-on-the-a76-the-same-in-the-vm-kept)),
and since 4th November level 2 had a coder of its own
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-levels-in-one-block-per-file-level-2s-coder-apart-from-level-3s-68-guards-to-43-the-same-speed-in-the-vm-the-a55s-cold-reads-14-µs-slower-from-where-the-code-lies-kept)).
Now that level 3 samples and uses slots too, both levels need the same steps, and it is one function again.
@end

@@ 345-361
The header, written over the first raw literals, which nobody reads any more: the u16 keeps the count of
literals, now with `SEQLZ_LIT_CODED`, then byte 2, the delta's byte if there is one, the 8 sizes, and the
description if the page has a table of its own.
@more {#ch-literals-enc--header} The u16 and byte 2 of three pages
The u16 gets `SEQLZ_LIT_CODED`: the {{ch11.n}} literals of [the page of letters](#ch-literals-enc--example)
are `{{ch11.u16hex}}`, the bytes `{{ch11.u16}}`. Byte 2 is the literals' code in bits 0 to 3,
`width - 5` in bits 4 to 6, and in bit 7 whether they are deltas, e.g. table 3 with width 7 is
`3 | 2 << 4 = 0x23`. At level 2 the sizes follow byte 2, at `SEQLZ_LIT_HEADER(0)`, byte 3.

Level 3 adds code 8 and bit 7: the page's own table with width {{own.text.w}} is
`8 | {{own.text.w5}} << 4 = {{own.text.t}}`, and the page of pointers, table {{delta.ptr.l3.code}}, width
{{delta.ptr.l3.w}} and deltas, `1 | 1 << 4 | 1 << 7 = {{delta.ptr.l3.t}}`. The delta's byte goes right
behind byte 2, at byte 3, and the sizes one byte later. The description comes after the sizes.
@assert delta.ptr.l3.w == 6 and delta.ptr.l3.code == 1
@end

@@ 362-381
The one extra pass that the slots cost: the streams move over the raw literals, which are all read by now.
Stream `j + 1` goes after stream `j`, so what a copy writes past a stream's end is written again. The last
stream has no next one, only the bitstream, so its last bytes go through [`store_tail()`](#b74). Then the
bitstream itself moves down behind it.
@anim slots The streams written into slots, then copied over the raw literals
@more {#ch-literals-enc--in-place} Why writing over the raw literals is safe
The raw literals are all read before the first byte of `d` changes. What is left to check is the
bitstream, which lies behind them and has not moved yet. The [`static_assert`](#b225) on the header, and
level 3's with [the delta's byte](#b966), make the argument a compile-time fact:

```text
streams end at     d + header + coded,  header = 3 + w + e + desc
3 + w + e        <= {{ch11.header_max}} + 1 <= 2 + {{ch11.coded_min_own}} <= 2 + coded_min      (the static_assert)
desc + coded + coded_min < n - n/16 <= n                  (the rule, since the page is coded)
so header + coded < 2 + coded_min + n - coded_min = 2 + n,  and d + 2 + n is where the bitstream starts
```

So no stream byte lands on the bitstream: on [the page of letters](#ch-literals-enc--example) the streams
end at byte {{ch11.q.8}} and the bitstream starts at byte {{ch11.raw.bs}}. `w` is the width, `e` is 1 with
deltas and `desc` the bytes of the description of a table of the page's own.

The loads of 8 bytes read past a stream's end in its slot, where the last flush wrote; the slot has the
room, and those bytes are written over or cut off by `store_tail()`.
@end
@more {#ch-literals-enc--memmove} Why `memmove()`, and why the bitstream is copied twice, measured
`memmove()`, as the bitstream moves down by more than {{ch11.save_min}} bytes and is often longer than
that, so source and destination overlap. On [the page of letters](#ch-literals-enc--example),
{{ch11.bs}} bytes move from byte {{ch11.raw.bs}} to byte {{ch11.q.8}}, and the page goes from
{{letters.len}} to {{letters.coded.len}} bytes. The encoder copied the bitstream once already, from
the back of `dst`. Copying it only once, to behind the coded literals, made writes 0.2 µs slower in the
kernel VM and 0.8 µs on the A55, `seqlz-1` too, because gcc laid out the matcher's loop differently
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-bitstream-copied-once-behind-the-literals-raw-or-coded-writes-up-to-03-µs-slower-in-the-vm-and-08-µs-on-the-a55-not-kept)).
The copy of 400 to 600 bytes on a third of the pages stayed.
@end
@more {#ch-literals-enc--why-spare} Why the matcher's state, and not a second buffer or the end of `dst`, measured
The first version of the coder moved the raw literals and the bitstream to the end of `dst` and wrote the coded
literals from its front, so all three had to fit at once. zram gives the compressor two pages, which
is plenty; zswap gives exactly one page, and there pages with coded literals failed to fit more
often, which cost 2.0% more memory. With the raw literals in the matcher's table, where the streams' slots are now, it cost
0.23%, and in the kernel VM writes got 0.12 µs faster. In zram's two pages the output is the same byte for byte,
checked on 80 000 desktop and phone pages
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#coded-literals-from-the-matchers-table-a-buffer-of-one-page-costs-01-to-05-instead-of-16-to-29-kept)).
@end

## seqlz_code_literals()

@@ 382-409
@anchor ch-literals-enc
Level 2's entry point, called after `compress_block()` has written the page with raw literals. `slots` is
the matcher's state, `st->literals`; `seqlz_encode()` of the harness passes a static buffer of that size.
Where the sample's estimate misses the rule by `LIT_SAMPLE_MARGIN`, {{ch11.sample.margin}} bytes, or more, the
page stays raw and no stream is written: that is where most of the pages with raw literals leave. The header of 8 to
15 bytes in the comment is `SEQLZ_LIT_HEADER(width)`, `3 + width`, for a width from
`SEQLZ_SIZE_BITS_MIN` to `SEQLZ_SIZE_BITS_MAX` bits.

## Deltas

@@ 410-425
The deltas are priced on every {{delta.step}}th literal, coarser than [the tables](#b225), as four prices
are paid for each. `DELTA_SAVES_BITS` is the bar: {{delta.penalty}} bits of the sample, about
{{delta.saves_bytes}} bytes of the page. A delta's own byte in the header would be a fraction of one bit
here; the rest is for time, as a page with deltas costs both sides an extra pass.
@more {#ch-literals-enc--delta-step} Why every {{delta.step}}th literal, and why {{delta.saves_bytes}} bytes, measured
The step went from 5 to 11 and to {{delta.step}}. Every 11th instead of every 5th made pages 0.08% larger on
ten samples of 20 000 pages, and level 3's writes on the Mi 9T 2.5% faster on the A55 and 3.1% on the A76,
on 31st October 2026
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-deltas-priced-on-every-11th-literal-instead-of-every-5th-008-more-bytes-level-3-writes-25-and-31-faster-on-the-mi-9t-kept)).
{{delta.step}} came on 20th December, together with fewer tables of the page's own
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3s-own-table-from-1280-literals-its-deltas-priced-on-every-29th-59-less-time-per-page-in-the-vm-for-11-more-memory-kept)). All are primes: every 4th had made pages 1.0 byte larger than every 5th,
because in fields of 4 or 8 bytes it sees the same byte of each field every time, on 21st October 2026
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3-xors-its-literals-with-an-earlier-byte-of-the-page-38-fewer-bytes-than-seqlz-3-of-15-october-kept)).

Until 22nd December 2026 a delta was taken if it saved 1 bit of the sample, about 4 bytes of the page, which
is mostly the sample's error, while a page with deltas costs about 4000 arm64 instructions more to write
and to read. With {{delta.penalty}} bits level 3 needs 2.9% fewer instructions per page written, with 0.73
reads, for 1.4 bytes per page more, 0.17%, on ten samples ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)).
@assert delta.penalty == 16 and delta.step == 29
@end

@@ 426-436
[`lanes_spill()`](#b43) for the 4 sums, one per choice: index 0 for no delta and 1 to 3 for
`SEQLZ_DELTA_4`, `SEQLZ_DELTA_8` and `SEQLZ_DELTA_LAST`. They are cleared here, as `delta_sums()` goes on
adding to them.

@@ 437-447
8 byte subtractions in one word, without a borrow from one byte into the next. Setting bit 7 of every
byte of `a` and clearing it in `b` stops every borrow at bit 7 of its own byte; the XOR then puts the
right bit 7 back. The decoder's `add8()` is the same trick for an addition.
@more {#ch-literals-enc--sub-bytes} Why bit 7 comes out right, on `00 01` minus `10 00`
The deltas are written 8 at a time, and a plain subtraction of two `u64` is not 8 subtractions of
bytes: where a byte of the first word is smaller than the byte of the second, the subtraction borrows
1 from the byte above, and that byte comes out 1 too small. The format wants each byte on its own,
the same as a byte loop writes.

`a | high` sets the top bit of every byte of `a`, and `b & ~high` clears it in every byte of `b`. Now
each byte of the first word is at least `0x80` and each byte of the second at most `0x7f`, so no byte
can borrow from the one above, and the low 7 bits of each byte of the difference are those of the
byte's own difference: a borrow out of bit 6 only ever reaches bit 7 of the same byte. Bit 7 is wrong,
though. In a subtraction bit 7 of the result is bit 7 of `a`, XOR bit 7 of `b`, XOR the borrow out of
bit 6; the code used 1 and 0 in place of `a`'s and `b`'s bit, so it has 1 XOR the borrow. XOR with 1,
`a`'s bit and `b`'s bit fixes that, and `(a ^ ~b) & high` is exactly those three in bit 7 of each
byte: `a ^ ~b` is `a ^ b ^ 1` bit by bit. Two words whose low byte borrows, the bytes `00 01` minus
`10 00`:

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

Compiled for arm64 by clang with `-O2`, `sub_bytes()` is 7 instructions where the XOR was 1, the
masks as immediates of `orr`, `and` and `eor`. The decoder's `add4()` and `add8()` are the same trick
for an addition ([the decoder's deltas](#ch-literals-dec--undelta)).
@end
@more {#ch-literals-enc--sub-bytes-word} A word of the page of counters, byte by byte
The figure shows all 8 bytes of a word lane by lane, on a word that `seqlz_delta_literals()`
subtracts with `SEQLZ_DELTA_4` on [the page of counters](#ch-literals-dec--counters): the 8 bytes at byte
{{delta.lane.at}} minus the 8 bytes {{delta.lane.dist}} before.
Only byte 0 borrows. The borrow clears bit 7 of byte 0 of the difference, which `a | high` had set,
and stops there; in the other bytes bit 7 stays 1, and `(a ^ ~b) & high` turns it into their true 0.
The plain `a - b` takes the borrow from byte 1.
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
A record, 3 `u16` that `encode_seq()` wrote for a sequence's literals: where they start in the page,
how many there are, and the offset before them. `read_rec()` turns that offset into the distance of
`SEQLZ_DELTA_LAST` right away with `seqlz_delta_last()`, so the deltas get the distance the decoder will
use, not the raw offset.

@@ 461-479
The four prices of a sampled literal: as it is and with each of the 3 deltas, each in all 8 fixed tables at
once, as [the sample](#b273) prices the tables. `s`, `even` and `odd` hold one sum per choice, so the 4
choices of a literal are 4 independent adds.

@@ 480-520
For each sampled literal: the byte, and the bytes 4, 8 and `last` back, where the literal is that far
into the page, else 0: the format's one rule for all three. The cast to `u8` is the difference modulo
256, and keeps the index inside `lit_cost`.

`j` carries the step over to the next sequence, so the sampled literals are every {{delta.step}}th of
the page, not of each sequence. Most sequences have fewer literals than that, and leave at the first `if`
after two loads.
@more {#ch-literals-enc--delta-loop} The loop on the page of pointers, step by step
The loop walks the records, {{delta.rec}} bytes apart; each names where its literals are in the page.
For each sampled literal at position `at` it loads the byte, and the byte each delta would be
to: 4, 8 or `last` back, where the literal is at least that far into the page, else 0, which leaves
the byte as it is. That is the one rule of the format, `p >= x` for all three, so the price is of the
literals the decoder would get; the first literals of a sequence are deltas too, to bytes of the match
or the sequences before. One test covers all three for every literal but those at the page's start,
where the `else` asks one by one.

`b - b4` wraps where `b4` is the larger byte; the cast to `u8` keeps its low 8 bits, which is the difference
modulo 256, e.g. `0x00 - 0x56` is `0xaa`. Then 4 adds, one per choice, each an add of all 8 tables in one
`u64`. `n` counts the literals in the 8-bit lanes: after `LIT_COST_RUN`, 25, of at most 10 bits a lane could
overflow, so they move to the 16-bit lanes first.

`j` is how many literals away the next sample is. A sequence that ends before it only takes its `ll` off
`j`; after a sequence with samples it is `k - ll`, what is left of the last step. [The page
of pointers](#ch-matcher--back), whose {{delta.ptr.n_lit}} literals at level 3 are mostly the low byte of a
pointer right after a match at offset 8, has {{delta.ptr.sampled}} sampled literals, so nearly all of its
{{delta.ptr.recs}} records leave at the first `if`.
@assert delta.ptr.sampled == (delta.ptr.n_lit + delta.step - 1) // delta.step

The early exit came on 21st December 2026: with it, and one load less after a match, level 3 writes 2.3%
faster on the Mi 9T's A55 and 0.9% on its A76, for the same bytes ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3-faster-its-deltas-priced-per-record-one-load-less-after-a-match-level-3-writes-23-faster-on-the-mi-9ts-a55-kept-4-positions-from-two-loads-and-ten-more-not-kept)).
@end

@@ 521-552
The cheapest of 4 choices, each with its own best table. A delta wins only if it is {{delta.penalty}}
bits of the sample below no delta; between two deltas a tie keeps the lower number.
@more {#ch-literals-enc--delta-prices} The four prices of the page of pointers
For [the page of pointers](#ch-matcher--back), in bits of the {{delta.ptr.sampled}} sampled literals, each
choice with its best fixed table:

| choice | none | `SEQLZ_DELTA_4` | `SEQLZ_DELTA_8` | `SEQLZ_DELTA_LAST` |
| --- | --- | --- | --- | --- |
| bits, with {{delta.penalty}} added for a delta | {{delta.ptr.price.0}} | {{delta.ptr.price.1}} | {{delta.ptr.price.2}} | {{delta.ptr.price.3}} |
@assert delta.ptr.pick == ch06.DELTA_8 and delta.ptr.price[2] == delta.ptr.price[3] < min(delta.ptr.price[0], delta.ptr.price[1]) and delta.ptr.recs_last8 == delta.ptr.recs - 1 and delta.ptr.rec[0].dist == 4

`SEQLZ_DELTA_8` and `SEQLZ_DELTA_LAST` cost the same, and the tie keeps the lower number,
`SEQLZ_DELTA_8`. From the second sequence on both take the byte 8 back, as every offset before is 8;
they differ only in the first sequence, which `SEQLZ_DELTA_LAST` takes 4 back, as its `last` is 1. The
deltas are {{delta.ptr.distinct.deltas}} values instead of {{delta.ptr.distinct.plain}},
{{delta.ptr.h.10}} of them `0x10`, and the page takes {{delta.ptr.l3.len}} bytes with them,
{{delta.ptr.l3plain.len}} without ([the page of pointers](#ch-header--deltas)). A table of the page's own
would code the one frequent value in 1 bit, but {{delta.ptr.n_lit}} literals are too few for
[one](#b639).
@end

@@ 553-583
The deltas of one sequence's literals, 8 at a time with `sub_bytes()`. The byte loop is for a page's first
and last sequences: near the start some literals have no byte `x` back and stay as they are, near the end a
load of 8 would leave the page. The encoder subtracts bytes of the page as it is, so a distance of 4 is no
problem for a word of 8; the decoder, which has only what it restored so far, needs words of 4 there.
@more {#ch-literals-enc--delta-write} The first 12 literals of the page of pointers, as deltas
`x` is the distance of the delta, 4, 8 or the `last` of the record. The stores may go up to 7 bytes past the
sequence's last literal. `out - deltas <= pos`, as the comment says, because `out - deltas` is the number of
literals of the sequences before, which all lie in the page before this one's; so where the loads stay
in the page, the stores stay below `deltas + SEQLZ_BLOCK_SIZE`, half of the matcher's state.

The first 12 literals of [the page of pointers](#ch-matcher--back), as they are and as deltas with
`SEQLZ_DELTA_8`:

```text
as they are   {{delta.ptr.plain}}
deltas        {{delta.ptr.deltas}}
```

The first sequence's 9 literals start at byte 0 and go through the byte loop: the first 8 stay, and the
9th, `20` at byte 8, becomes `20 - 10 = 10`. From the second sequence on, each literal, the first of
its sequence, is the low byte of a pointer minus the one 8 bytes before: `30 - 20 = 10`, `40 - 30 = 10`,
`50 - 40 = 10`. The low bytes go up by `0x10`, so the delta of every low byte is `0x10`, also from
`0xf0` to `0x00`, where `0x00 - 0xf0` is `0x10` modulo 256. A XOR of the same bytes was `0x10` only
every second time, `0x30` every fourth, `0x70` every eighth: the bits that change when a counter in
the top 4 bits counts up by one. Of the page's {{delta.ptr.n_lit}} literals, {{delta.ptr.xor.h.10}}
XORed were `0x10` and {{delta.ptr.h.10}} deltas are.
@assert delta.ptr.plain == "10 00 56 34 12 7f 00 00 20 30 40 50" and delta.ptr.deltas == "10 00 56 34 12 7f 00 00 10 10 10 10" and delta.ptr.pick == ch06.DELTA_8 and delta.ptr.rec[0].ll == 9 and F("delta.ptr.xor.h.10") > F("delta.ptr.xor.h.30") > F("delta.ptr.xor.h.70") and F("delta.ptr.h.10") > F("delta.ptr.xor.h.10")
@end

@@ 584-598
Level 3's first step on the literals, called by `compress_own()` in
[`seqlz_compress.c`](seqlz_compress.c.html) right after matching. With a delta, the deltas of all sequences
go one after the other into the matcher's state, in the order the literals have in `dst`, so that
`seqlz_code_own()` can code them in place of the literals. A page that gets no delta is done after the
pricing: its literals are in `dst` already, in one piece.
@more {#ch-literals-enc--deltas} What the deltas are, and when they are chosen
The format lets a page store each literal as its delta to an earlier byte, the literal minus that
byte modulo 256, one of three ways for the whole page ([the deltas](#ch-header--deltas)). Which way
codes a page's literals in the fewest bits is a question of the same kind as which fixed table does,
and [`pick_delta()`](#b521) answers it the same way, with
[the sums of `lit_cost`](#ch-literals-enc--lanes). It runs once the page is matched, on the records that
`encode_seq()` wrote behind the literals ([the records](#ch-encoder--records)), and before
[`seqlz_code_own()`](#b990), which then codes the deltas.

Neither pass reads the literals in `dst`: a record says where its literals are in the page itself,
`block + pos`, and the deltas need the bytes before them there anyway.
@end
@more {#ch-literals-enc--delta-copy} The pass that is gone: moving the literals
Until 10th November 2026 the records sat between the literals in `dst`, each right before its
sequence's literals, and this function first moved every sequence's literals down over the records,
8 bytes at a time, also on a page that then got no delta. On x86-64 that copy was most of the
function: about 14 instructions per sequence on a page without deltas, 50 on one with. The records
now go behind the literals ([`ENC_REC_AT`](seqlz_encoder.h.html#b234)), the copy is gone, and level 3
compresses with 5.6% fewer instructions with gcc on a Ryzen 9 7950X and writes 4.2% faster on the
Mi 9T's A76 and 2.0% on its A55
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3s-records-behind-the-literals-not-between-them-level-3-writes-42-faster-on-the-mi-9ts-a76-and-20-on-its-a55-002-bytes-per-page-more-kept)).
@end

@@ 599-618
One loop per delta. In the first two the distance is a constant, and [`delta_record()`](#b553) is inlined
into each, so its tests against `x` are tests against 4 and 8.

## A table of the page's own

@@ 619-638
Counts how often each byte is a literal, for the pages that try a table of their own. One load brings 8
literals, and each count is a shift, a mask and an increment.
@more {#ch-literals-enc--histograms} Two histograms, even and odd literals
Text repeats bytes, `ee` or a run of spaces, and two increments of the same counter in a row are a chain:
the second load waits for the first store. With the even literals in one histogram and the odd ones in the
other, two neighbours never share a counter; [`own_present()`](#b862) adds them up later. The counts are
`u16`: a page has at most as many literals as bytes, 4096.

Until 22nd December 2026 the counts were made in the same pass that priced every literal in the 8 fixed
tables. That pass is gone: a sample picks the table and the streams' sizes come from [the slots](#b225), so
only the pages with {{own.enc.min_lits}} literals or more still look at every literal before they write
the streams.
@end

@@ 639-708
The memory plan of a page's own table: the matcher's state, free once the page is matched, holds the
deltas of the literals, if there are any, in its first `OWN_LITERALS_MAX` bytes, {{own.enc.max_lits|grp}},
and `struct own_work`, {{own.enc.work_size|grp}} bytes, behind them, so the table costs no work
memory. Three thresholds pick the pages that get one: {{own.enc.min_lits}} literals to try,
{{own.enc.est_saves_min}} bytes saved by an estimate to build the code, and {{own.enc.saves_min}} by the
code itself to keep it. All are measured, under the note.
@more {#ch-literals-enc--the-work-memory} Which pages may try, measured, and why 256 bytes of description at most
A table of the page's own needs counts, lengths, codes and room for the description,
{{own.enc.work_size|grp}} bytes in `struct own_work`. The compressor's work memory is the 8 KiB of the
matcher's table, and nothing else is free per CPU, so [`state_own_work()`](#b984) puts the struct at byte
{{own.enc.work_at}} of it. The streams' slots need room in the same state, and
[they may go over](#b966) the counts, the lists and the lengths, which are no longer needed when the
streams are written. The codes and the description are, so they come last.

Until 20th December 2026 a page tried a table from 512 literals on. Of the pages with 512 to 1535
literals, 41% built one and then did not keep it: the estimate had said that it saves enough, and the
code itself did not. So now a page needs {{own.enc.min_lits}} literals, and the estimate has to say
`OWN_EST_MARGIN`, {{own.enc.est_margin}}, bytes more than the code then has to save. Together with the
deltas' step of {{delta.step}}, level 3 takes 9.0% fewer instructions to compress a page on arm64, and
5.9% less time per page written in the kernel VM, for 1.1% more bytes
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3s-own-table-from-1280-literals-its-deltas-priced-on-every-29th-59-less-time-per-page-in-the-vm-for-11-more-memory-kept)).
`OWN_SAVES_MIN` was 16 bytes until 31st October 2026: 32 stores 1.07 bytes per page more on the ten
samples and makes level 3's writes 0.19 µs faster on the Mi 9T's Cortex-A76 and 0.47 µs on its A55
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-literal-coding-thresholds-per-level-35-bytes-at-level-2-19-at-level-3-own-tables-from-32-33-and-49-bytes-per-page-less-kept)).

The description takes at most 256 bytes, 8 bits for each of the 256 byte values, as the comment
counts: a byte with a code is a symbol of at most 8 bits, and a run of $r$ bytes before it takes
$8 + \lfloor \log_2 r \rfloor$ bits, at most 8 for each of the $r + 1$ bytes. Its room is 512 bytes, a
power of 2 above that, and 8 more for the last 8-byte store of [`own_put()`](#b804).
@assert own.enc.work == 4096 and own.enc.work_size <= own.enc.work and own.enc.max_lits == 4096 and own.enc.min_lits == 1280 and own.enc.desc_room == 512 and own.enc.est_margin == 48
@end

@@ 709-758
Shannon's code lengths and a repair, instead of a Huffman code, which needs the bytes sorted by count
and a tree. Each byte first gets $\lceil -\log_2 (f / n) \rceil$ bits, lengths that never overfill the
code space; only the cut to 10 bits can, for a byte that occurs fewer than $n / 2^{10}$ times, so at
most 3 times even on a page of {{own.enc.max_lits}} literals. A byte whose $f \cdot 2^l / n$ is near 2
almost earned a bit less: that ratio, in 16 steps, is its bucket, and the counting sort lists the
bytes by it for the repair below, without sorting them by count.
@anim ownlens own_lengths() on two real pages, bucket by bucket
@more {#ch-literals-enc--own_lengths-close-to-huffman-without-sorting} The first lengths and the buckets of the text page
A Huffman code gets the code lengths right, but it needs the bytes sorted by count, and a tree. The
comment's way is cheaper: start with lengths that are about right, then repair them in an order that
a counting sort gives.

A byte that is a fraction $p = f / n$ of the literals would ideally get $-\log_2 p$ bits. The first
loop gives it the shortest `l` with $f \cdot 2^l \ge n$, which is $\lceil -\log_2 p \rceil$: the count
of leading zeros gives `l` within one, `(f << l) < n_literals` corrects it, `l += !l` would keep a
byte that is all the literals from 0 bits, which `own_code()`'s test for 2 bytes or more rules out
before, and lengths above 10 bits are cut to 10. Since each $2^{-l} \le p$, the lengths sum to at most
1, and only the cut can overfill the code.

$f \cdot 2^l / n$ is then between 1 and 2, and it is what the code calls the gain: shortening the byte
to `l - 1` bits saves `f` bits and takes $2^{-l}$ more of the code space, so $f \cdot 2^l$ is the bits
saved per code space. `inv` turns the division into a multiply, computed once with `div_u64()`
([`div_u64()`](#ch-compat--min)), and `q` is 16 times the ratio, 16 to 31, so `q - 16` is a
bucket from 0 to 15. Bytes cut to 10 bits get bucket 0. Then a counting sort, `at[]`, lists the bytes
by bucket in `by_gain[]`, within a bucket by byte value. For [the text page](#ch-literals-enc--own):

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

For the space, `clz({{own.enc.b.20.freq}}) - clz({{own.enc.n_lit}})` is ${{own.enc.clz_space}} - {{own.enc.clz_n}} = 2$,
and ${{own.enc.b.20.freq}} \cdot 4 < {{own.enc.n_lit}}$ makes it {{own.enc.b.20.l0}}. The 13 first
lengths, one of 3 bits and 12 of 4, fill {{own.enc.space0}} of the 1024 units of a 10-bit code space:
{{own.enc.room0}} are left, which [the repair](#ch-literals-enc--repair) hands out.

The animation under the note puts each byte's share of the literals, $f / n$, next to the share of the
code space its code takes, $2^{-l}$: the first loop keeps the second at or below the first, and the gain
is how far below. As a choice it runs on the base64 page that [`read_own_table()`'s
animation](#f-seqlz_decompress_literals-c-b183) reads too, where the second loop has more to do.
@end

@@ 759-782
An overfull code lengthens bytes from bucket 0 up, where one bit more costs the fewest bits per unit
of code space it frees. Room left goes to the top buckets first, from the end of `by_gain[]`. On the
text page nothing is overfull and {{own.enc.room0}} units are free, which `l` and `u` take
([worked](#ch-literals-enc--repair)). Within a bucket the order is by byte value, not by count, and
that is where a Huffman code can be a few bits better.
@more {#ch-literals-enc--repair} The repair on the text page: `l` and `u` get 3 bits
An overfull code gets longer codes from bucket 0 up: lengthening a byte frees the least room where it
costs the fewest bits per room. Room left is handed out from the top bucket down, while a byte's
shorter code still fits. On [the text page](#ch-literals-enc--own_lengths-close-to-huffman-without-sorting)
the code is not overfull, and the second loop runs once through `by_gain[]` from its end: `l`, the
last byte of bucket 3, gets 3 bits and takes 64 of the 128 units, the space has 3 already and would
need 128 for 2, and `u`, the last byte of bucket 2, takes the other 64. That fills the code. `n`
occurs {{own.enc.nu_diff}} times more than `u` and stays at 4 bits: both are in bucket 2, and within a
bucket the loop goes by byte value, from the top. A Huffman code would not leave those
{{own.enc.nu_diff}} bits; the buckets save the sort. The comment above the second loop is about a byte
that just got shorter and is then among the longest: the room left is always a multiple of the
longest code's, so another round of the `while` fills it.
@end

@@ 783-797
Only the entropy estimate of [`own_code()`](#b887) uses it, and 1/50 bit is plenty there: the estimate
decides whether to build a code, with {{own.enc.est_margin}} bytes of margin, and never prices the
page. The top bit's position is the integer part, the next 5 bits look up the fraction: no division
and no floating point, which kernel code avoids.
@more {#ch-literals-enc--log2} `log2_256(608)`, step by step
For $f \ge 1$, `e` is the position of the top bit, the integer part of $\log_2 f$. `f << (31 - e)` moves
the top bit to bit 31, and the 5 bits below it, `>> 26 & 31`, say where $f / 2^e$ lies between 1 and
2, in 32 steps; `log2_frac[]` has $\log_2$ of the middle of each step, in 1/256. For the space's
{{own.enc.b.20.freq}} on [the text page](#ch-literals-enc--own): `e = {{own.enc.log.e}}`,
`f << 22 = {{own.enc.log.shifted}}`, the 5 bits are {{own.enc.log.idx}},
`log2_frac[{{own.enc.log.idx}}] = {{own.enc.log.frac}}`, so `log2_256()` gives
${{own.enc.log.e}} \cdot 256 + {{own.enc.log.frac}} = {{own.enc.b.20.log}}$, where $256 \log_2 608$ is
{{own.enc.b.20.log_exact}}.
@assert own.enc.b["20"].freq == 608 and own.enc.log.e == 9
@end

@@ 798-803
For [`own_present()`](#b862), which adds the even and odd counts of 4 byte values in one add.

@@ 804-819
Appends bits to the description, like level 1's [`enc_put()`](seqlz_encoder.h.html#b89) but
forwards. Once 32 bits wait, 8 bytes go out big-endian and the position moves on by 4; the other 4
bytes are written again by the next store. A put adds at most 16 bits to fewer than 32, so 48 bits
fit. `& 63` changes nothing for `cnt` from 32 on, and `& (OWN_DESC_ROOM - 1)` keeps the store inside
`desc[]` for any input, with 8 bytes of room behind it.

@@ 820-861
The decoder needs only the code lengths, as the codes follow from them as for the fixed tables, and
only for the bytes that occur: so the description is runs of byte values to skip and lengths, as
symbols of the fixed code `OWN` ([the format](book:#ch-format--own)). A run goes out as Elias gamma
does it, but with its width as a symbol: the width, then the bits below its top bit. On the text page,
{{own.enc.n}} lengths and their runs take {{own.enc.d}} bytes. `prev` starts at `~0U`, so the first
run is from byte 0.
@more {#ch-literals-enc--canonical-codes-and-the-description} The description of the text page, run by run
The symbols are those of `OWN` from `seqlz_tables.own.enc`. For the first byte `b - prev - 1` wraps to
`b`, the run from byte 0. A run of `run` is `nb = 32 - clz(run)` bits wide, symbol
`SEQLZ_OWN_RUN + nb`, and its code goes out together with the `nb - 1` bits below the run's top bit,
one put: for the run of 32 before the space, `nb = 6`, the code `{{own.code.15}}` and `00000`. At the
end the bits left in `acc` go out as whole bytes, the last one filled with zeros. On
[the text page](#ch-literals-enc--own) that is {{own.enc.d}} bytes, the ones
[the format](#ch-format--own) reads symbol by symbol. With these bytes and `bits`, the last lines of
`own_code()` make [the check](#ch-literals-enc--own), which the text page passes with
{{own.enc.first_lhs}} bytes against {{own.enc.limit}}.
@assert own.enc.d == own.text.dbytes
@end

@@ 862-886
Adds the even and odd counts, 4 at a time, and records which bytes occur as a set of 256 bits, without a
branch per byte value. The loops of `own_code()` then visit only the bytes that occur, {{own.enc.n}} on
[the text page](#ch-literals-enc--own).
@more {#ch-literals-enc--own_code-which-bytes-and-what-the-entropy-promises} The presence test on bytes `0x60` to `0x63`, step by step
`w->freq[0]` and `w->freq[1]` are the even and the odd literals' counts, and this loop adds them, 4
bytes at a time: [`own_lanes()`](#b798) loads 4 counts as the 16-bit lanes of a `u64`, one add sums 4
pairs, and the sums go back into `freq[0]`. In the same step it marks which of the 4 bytes occur, in
`present[4]`, 256 bits. The comment's trick, for the bytes `0x60` to `0x63`, the backtick and `a` to
`c`, of [the text page](#ch-literals-enc--own), where only `a` occurs:

```text
c                    = {{own.enc.pr.c}}   the 4 sums, a in lane 1
(c & low) + low      = {{own.enc.pr.plus}}   bit 15 of a lane set where its low 15 bits are not 0
(c | ...) & ~low >> 15 = {{own.enc.pr.tops}}   one bit per lane that is not 0, at 0, 16, 32 or 48
* 0x0001000200040008 = {{own.enc.pr.mul}}
>> 48 & 15           = {{own.enc.pr.nibble}}               bit 1: byte 0x61, a
```

The multiplier is $2^{48} + 2^{33} + 2^{18} + 2^3$, and it moves the bit of lane $j$, at $16j$, to
$48 + j$: the 4 products that land in bits 48 to 51 are the 4 lane bits, and the other 12 products
land at other bits, never two on one, so no carry reaches bits 48 to 51. The `c |` covers a lane whose
bit 15 is set by the count itself, which a page of at most 4096 literals never has.
@end

@@ 887-931
`own_code()` builds the page's own code from the counts: which bytes occur, a cheap estimate, the
lengths, the codes and the description. It returns the description's bytes, or 0 where the table
cannot pay, after the cheapest step that shows it.

`m &= m - 1` clears the lowest set bit, so the inner loop runs once per byte that occurs, in order of
value, the order the description and the canonical codes need. `sum_flogf` sums `f * log2(f)` on the way,
for the estimate below.

@@ 932-944
The cheap test before any code is built: `n log2 n - sum f log2 f` is the entropy, the bits no prefix
code can beat, plus about 0.45 bytes of description per byte. If that is not {{own.enc.est_saves_min}}
bytes below the fixed table, or the page would stay raw anyway with level 3's minimum,
`SEQLZ_LIT_CODED_MIN_OWN`, {{ch11.coded_min_own}}, the page is done here.
@more {#ch-literals-enc--entropy} The estimate on the text page
With $n$ literals and $f_b$ of byte $b$, $n \log_2 n - \sum_b f_b \log_2 f_b$ is $n$ times the
entropy, the bits per literal that no prefix code can beat ([entropy](#ch-compression--entropy)).
`entropy / 2048` turns 1/256 bits into bytes, and `n * 115 / 256` adds 0.45 bytes of description for each
byte with a code. Both sides are estimates: `*coded` is the fixed table's bytes by
[the sample](#b273). On [the text page](#ch-literals-enc--own), `entropy` is {{own.enc.h}},
{{own.enc.h_bits}} bits per literal, {{own.enc.h_bytes}} bytes, plus
{{own.enc.desc_est}} for {{own.enc.n}} bytes with a code: `est` = {{own.enc.est}}, and
${{own.enc.est}} + {{own.enc.est_saves_min}} = {{own.enc.est_lhs}}$ is far below `*coded` =
{{own.enc.limit}}.
@assert own.enc.est_lhs < own.enc.limit and own.enc.n == 13
@end

@@ 945-957
Canonical codes from the lengths, as for the fixed tables, and on the way the exact bits of all
literals. `enc[]` has the layout of the fixed tables' `enc[]`, so `lit_streams()` takes either.

The `& 15U` and `& 255U` masks change no valid value; they keep every index inside its array whatever
the value, at the cost of an `and`.
@more {#ch-literals-enc--own-bits} The text page's bits, against the entropy
The [canonical codes](#ch-compression--canonical-codes) are made as
[`first_codes()`](#ch-codes--first-codes) makes them for the fixed tables. `bits` on
[the text page](#ch-literals-enc--own) is {{own.enc.bits}}, {{own.enc.bits_per_lit}} bits per literal:
close to the entropy's {{own.enc.h_bits}}. With the 8 streams rounded up to whole bytes they take
{{own.enc.own_coded}} bytes, against {{own.enc.set_coded}} with table {{own.enc.set}}.
@end

@@ 958-965
The one check on the code that was built: `bits / 8` are the bytes of the literals, a few less than the 8
streams will have, each rounded up. It has to save `OWN_SAVES_MIN` bytes against the fixed table's
estimate. `*coded` then says what the page takes with its own table, so that
[the caller's rule](#b1037) can go on with either.
@more {#ch-literals-enc--own} The text page: the check, and what the page saves
A table of the page's own has Huffman-like code lengths for exactly the bytes this page has, and goes in front of the streams
([the format](#ch-format--own)). The panels of this file follow it on the text page of the format
chapter, {{own.enc.n_lit}} literals of 12 letters and the space, whose best fixed table is table
{{own.enc.set}}, at {{own.enc.set_bits_per_lit}} bits per literal.
@assert own.enc.set == ch04.text.set and own.enc.n_lit == ch04.text.n

`own_code()` gets the estimate of the fixed table in `*coded`: {{own.enc.limit}} bytes from every
{{own.enc.sample_step}}th literal, where all of them take {{own.enc.set_coded}}. Its own code takes
${{own.enc.d}} + {{own.enc.bits_bytes}}$ bytes, description and literals, and
${{own.enc.d}} + {{own.enc.bits_bytes}} + {{own.enc.saves_min}} = {{own.enc.first_lhs}}$ is below
{{own.enc.limit}}. So the page takes its own table: header, description and streams are {{own.enc.total}}
bytes instead of {{own.enc.fixed_total}}.
@assert own.enc.first_lhs <= own.enc.limit and own.enc.saves_min == 32 and own.enc.total < own.enc.fixed_total

The headers are not in the check. They are the same for both tables but for the width of the sizes, and
the delta's byte is needed with either. Until 22nd December 2026 a second, exact check followed, on the streams' sizes with
the page's own table, which took one more pass over all literals.
@end

## seqlz_code_own()

@@ 966-983
Level 3's own bounds. The first two are the twins of [level 2's asserts](#b225), with the delta's byte and
the smaller minimum, and with this level's step. The third and fourth keep the slots away from what
`code_slots()` still reads in `struct own_work`: they may go over everything before `enc`. The last two
are for the 16-bit lanes of `delta_sums()` and for bit 15 of a count, which `own_present()` borrows.
@more {#ch-literals-enc--asserts3} What lies where in the matcher's state, in numbers
With 4096 literals and no delta, the 8 slots are the first {{ch11.slots_bytes|grp}} bytes of the state, so
they reach into `struct own_work`, which starts at byte {{own.enc.work_at|grp}}. By then the counts and the
lists that lie there have done their work. `enc` and `desc` start behind the slots' end.

With a delta, the first {{own.enc.max_lits|grp}} bytes hold the deltas. `LIT_SLOTS_LOW`, 3, slots of at most
{{ch11.slot}} bytes fit between them and `enc`, and the other 5 go [behind the page](#b1015) in `dst`.
@assert ch11.slots_bytes > own.enc.work_at
@end

@@ 984-989
`st->work` counts in `u64`, hence the cast: the struct starts at byte {{own.enc.work_at|grp}}.
@more {#ch-encoder--own-work} Where `struct own_work` lies in the matcher's state
For a table of the page's own, the coder needs `struct own_work`, {{own.enc.work_size|grp}} bytes of
counts, lengths, codes and the table's description ([own table](#ch-literals-enc--own)), and
`state_own_work()` puts it into the matcher's state at byte {{own.enc.work_at}}. Below it are the literals'
deltas, if there are any ([what lies where](#ch-header--state)).
@end

@@ 990-1014
@anchor ch-literals-enc--code-own-entry
Level 3's entry point. It does what [`seqlz_code_literals()`](#b382) does, with two more choices before it:
which literals, as they are or the deltas that `seqlz_delta_literals()` left in the matcher's state, and
which table, a fixed one or the page's own. Both end in the `struct lit_code` that `code_slots()` takes.

If the deltas stay raw, the page keeps the literals as they are, which `d` still has: the format has
no way to say raw deltas, as only coded literals have a byte 2. The literals as they are are not tried
again; that second try coded 1.4% of the pages it ran on, for 0.71 bytes per page
([measured](#ch-literals-enc--code-own)).
@more {#ch-literals-enc--code-own} The second try of the plain literals, and why it went, measured
Until 24th October 2026 the literals as they are got a second try where the deltas stayed raw, with
the fixed tables and a table of the page's own. It coded few pages and saved
little: on the ten samples it ran on 26% of the pages and coded 1.4% of its tries, the means. Without
it level 3 stores 0.71 bytes per page more in zsmalloc memory, 0.079%, the mean of the ten samples,
and on the Mi 9T, zram in the phone's own kernel with 19 775 pages of a phone session, writes a page
0.39 µs faster on the A76 and 0.93 µs on the A55. That is about 2 bytes per µs on the A76, where the
deltas themselves gave about 22
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3-without-its-second-try-of-the-plain-literals-071-bytes-per-page-more-writes-18-and-20-faster-on-the-mi-9t-kept),
commit `2fc645d`).
@end

@@ 1015-1024
With deltas, the matcher's state has room for only 3 of the 8 slots, and the other 5 go into
`dst` behind the page. zram gives the compressor a buffer of two pages, which always has that room. A
caller with a smaller `dst` may not, and then the deltas are given up and the page is coded without them,
a few bytes larger but still valid.

@@ 1025-1036
@anchor ch-literals-enc--choice
The table: the best fixed one by the sample, and from {{own.enc.min_lits}} literals on the page's own, if
[`own_code()`](#b887) says that it pays. `own->freq` has to start at 0, as the matcher left its table there.
`coded` is the estimate for whichever table won.

The choice compares estimates, so now and then the other table would have been a few bytes smaller. The
decoder takes whatever table byte 2 names.

@@ 1037-1047
[The rule](#b209) on the estimate, with level 3's minimum, {{ch11.coded_min_own}}: most pages that stay raw leave
here, before a stream is written. Then [`code_slots()`](#b310) writes the page, with the slots from the
state's first byte, or with deltas from `struct own_work` on and behind the page. The two `#endif` end the
blocks of level 3 and level 2.
