# Why seqlz is shaped this way {#ch-decisions}

Parts II to IV explain each decision where the code makes it. This chapter puts them in a row, as one
argument: what the problem was, what else we could have done, and why it is the way it is. It has few
numbers. Each links to its entry in
[`docs/explored-designs.md`](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md), the
log of every design that was built and measured, also the ones that lost.

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 282" role="img" aria-label="Four facts about zram and the decisions that follow from each">
<defs><marker id="dec-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto"><path d="M0 0 L10 5 L0 10 z" fill="currentColor"/></marker></defs>
<text x="20" y="18" font-size="11.5" text-anchor="start">what zram is like</text>
<text x="330" y="18" font-size="11.5" text-anchor="start">what follows for the codec</text>
<rect class="fill-acc" x="20" y="30" width="250" height="48" rx="4" stroke="currentColor"/>
<text x="145" y="59" font-size="12.5" text-anchor="middle" class="on-fill" font-weight="700">A page is compressed alone</text>
<line x1="272" y1="54" x2="326" y2="54" stroke="currentColor" marker-end="url(#dec-arrow)"/>
<rect class="fill-paper" x="330" y="30" width="370" height="48" rx="4" stroke="currentColor"/>
<text x="342" y="50" font-size="12" text-anchor="start">tables in the format, not in the page</text>
<text x="342" y="68" font-size="12" text-anchor="start">a cheap matcher in 8 KiB</text>
<rect class="fill-acc" x="20" y="92" width="250" height="48" rx="4" stroke="currentColor"/>
<text x="145" y="121" font-size="12.5" text-anchor="middle" class="on-fill" font-weight="700">A program waits for the read</text>
<line x1="272" y1="116" x2="326" y2="116" stroke="currentColor" marker-end="url(#dec-arrow)"/>
<rect class="fill-paper" x="330" y="92" width="370" height="48" rx="4" stroke="currentColor"/>
<text x="342" y="112" font-size="12" text-anchor="start">one lookup per sequence, 8 literal streams</text>
<text x="342" y="130" font-size="12" text-anchor="start">tables small enough for the L1 cache, prefetched</text>
<rect class="fill-acc" x="20" y="154" width="250" height="48" rx="4" stroke="currentColor"/>
<text x="145" y="183" font-size="12.5" text-anchor="middle" class="on-fill" font-weight="700">zsmalloc has size classes</text>
<line x1="272" y1="178" x2="326" y2="178" stroke="currentColor" marker-end="url(#dec-arrow)"/>
<rect class="fill-paper" x="330" y="154" width="370" height="48" rx="4" stroke="currentColor"/>
<text x="342" y="174" font-size="12" text-anchor="start">coded literals only when they save enough</text>
<text x="342" y="192" font-size="12" text-anchor="start">what counts is zsmalloc's memory, not our bytes</text>
<rect class="fill-acc" x="20" y="216" width="250" height="48" rx="4" stroke="currentColor"/>
<text x="145" y="245" font-size="12.5" text-anchor="middle" class="on-fill" font-weight="700">The kernel, on every CPU</text>
<line x1="272" y1="240" x2="326" y2="240" stroke="currentColor" marker-end="url(#dec-arrow)"/>
<rect class="fill-paper" x="330" y="216" width="370" height="48" rx="4" stroke="currentColor"/>
<text x="342" y="236" font-size="12" text-anchor="start">no input can break the decoder</text>
<text x="342" y="254" font-size="12" text-anchor="start">plain C, one format, little work memory</text>
</svg>
</div>
<figcaption>Most of the decisions in this chapter come from one of four facts.</figcaption>
</figure>

## How a decision gets made {#ch-decisions--score}

A codec for zram trades memory against time, so nearly every idea has the same form: it saves some bytes
and costs some time, or the other way round. Is it worth it?

The project first tried to answer that with limits, e.g. "at p99 at most 1.2 times the time of `lz4`".
This did not work well. A design that saved a lot of memory failed because it was slightly over the
limit, and nobody had asked what that bit of time is worth
([plan.md](https://github.com/martinus/seqlz/blob/main/docs/plan.md#11-the-score-memory-against-time-not-bars)).
So now there is a price instead, the [score of chapter 1](#ch-zram--score): how many bytes per page does
a change save for each µs per page it costs? If that is more than what the next codec on the hull
offers, the change is good. If it is less, you are better off with the next codec, and nobody needs the
change.

A few examples show how far apart ideas can be, and that a gain in bytes alone says little:

| idea | bytes saved per µs | kept? |
| --- | ---: | --- |
| offsets that are multiples of 8 get their own classes | [65](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#seqlz-fast-lit-by-the-score-no-budget-offsets-in-steps-of-8) | yes |
| level 3 instead of level 2 | [27](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept) | yes |
| a lazy matcher at level 3 | [10](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept) | no longer |
| an optimal parser that compresses idle pages again | [0.35](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/recompression.md#recompression-measured-not-pursued) | no |

The first and the last are from the PC, the two in the middle from the big core of a Mi 9T, so compare
only the magnitude.

Three things are not in the price:

- **Safety is not for sale.** A decoder in the kernel must be safe and must finish in bounded time for
  any input. No number of saved bytes changes that.
- **Code costs too.** Each new path in the format has to be reviewed, fuzzed, specified and maintained
  by someone. A few ideas in [this list](#ch-decisions--not-kept) paid by the score and were still
  dropped, because the gain was too small for what they add.
- **p99 is a warning, not a verdict.** When the slowest 1% of the pages get slower, we look for the
  pages that cause it. The mean decides, because a burst of swap-ins after you switch to another app
  waits for all the pages and not only for the slowest one.

::: warn A fast benchmark can be a wrong benchmark
The obvious way to time a decoder is to decode a page many times and take the mean. For seqlz this gives
a number that is far too good. After the first pass the branch predictor knows the page by heart, and
the tables are in the cache. A swap-in decodes a page once, and then it is on the order of 100
mispredicted branches more expensive
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/page-fault.md#the-decoder-in-a-fault-found-110-branch-mispredictions-per-page-that-a-decode-of-the-same-page-before-hides)).
Several designs won in the loop and lost in the kernel. So a comparison between codecs comes from real
swapping, in a virtual machine or in the phone's kernel.
:::

## The bet: write the sequences in bits {#ch-decisions--bet}

`lz4` is fast and stores a lot more than `zstd`. Where does the difference come from? There are two
candidates. `zstd` finds better matches, and it writes what it found in fewer bits.

This can be separated. Take one set of matches, here from `lz4hc`, which searches well, and write them
in different ways
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/other-codecs.md#where-the-ratio-of-zstd-comes-from)):

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 268" role="img" aria-label="Memory for the same matches written in four ways: 30.7 percent in lz4's bytes, 25.8 with the sequences in bits, 25.1 with repeat offsets, 23.6 with coded literals; lz4 itself takes 34.5">
<line x1="170" y1="34" x2="170" y2="222" stroke="currentColor" stroke-opacity="0.15"/>
<text x="170" y="238" font-size="11" text-anchor="middle">0%</text>
<line x1="290" y1="34" x2="290" y2="222" stroke="currentColor" stroke-opacity="0.15"/>
<text x="290" y="238" font-size="11" text-anchor="middle">10%</text>
<line x1="410" y1="34" x2="410" y2="222" stroke="currentColor" stroke-opacity="0.15"/>
<text x="410" y="238" font-size="11" text-anchor="middle">20%</text>
<line x1="530" y1="34" x2="530" y2="222" stroke="currentColor" stroke-opacity="0.15"/>
<text x="530" y="238" font-size="11" text-anchor="middle">30%</text>
<line x1="650" y1="34" x2="650" y2="222" stroke="currentColor" stroke-opacity="0.15"/>
<text x="650" y="238" font-size="11" text-anchor="middle">40%</text>
<rect class="fill-paper" x="170" y="40" width="414" height="24" stroke="currentColor"/>
<text x="162" y="56" font-size="12" text-anchor="end">lz4 itself</text>
<text x="590" y="56" font-size="12" text-anchor="start">34.5%</text>
<rect class="fill-sheet" x="170" y="84" width="368.4" height="24" stroke="currentColor"/>
<text x="162" y="100" font-size="12" text-anchor="end">lz4's bytes</text>
<text x="544.4" y="100" font-size="12" text-anchor="start">30.7%</text>
<rect class="fill-acc" x="170" y="120" width="309.6" height="24" stroke="currentColor"/>
<text x="162" y="136" font-size="12" text-anchor="end">sequences in bits</text>
<text x="485.6" y="136" font-size="12" text-anchor="start">25.8%</text>
<rect class="fill-acc" x="170" y="156" width="301.2" height="24" stroke="currentColor"/>
<text x="162" y="172" font-size="12" text-anchor="end">+ repeat offsets</text>
<text x="477.2" y="172" font-size="12" text-anchor="start">25.1%</text>
<rect class="fill-acc" x="170" y="192" width="283.2" height="24" stroke="currentColor"/>
<text x="162" y="208" font-size="12" text-anchor="end">+ literals coded</text>
<text x="459.2" y="208" font-size="12" text-anchor="start">23.6%</text>
<text x="170" y="22" font-size="11.5" text-anchor="start">lz4's own matches first, then four ways to write the better ones of lz4hc</text>
<line x1="170" y1="34" x2="170" y2="222" stroke="currentColor"/>
<text x="410" y="258" font-size="11.5" text-anchor="middle">memory in zsmalloc, % of the pages</text>
</svg>
</div>
<figcaption>The step from bytes to bits is the largest one. A desktop's zram pages; the coded rows use ideal code lengths, so they are a bit optimistic.</figcaption>
</figure>

Better matches do help: that is the step from the first bar to the second. But the step from bytes to
bits is larger. A sequence has three small numbers, and `lz4` spends at least 3 bytes on them, while
most of them could be written in much less. And once they are written in bits, better matches hardly
matter any more. The chart uses the matches of `lz4hc` at level 9. Its level 3 searches a lot less, and
makes the last two bars only 0.3 and 0.1 points longer
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/other-codecs.md#where-the-ratio-of-zstd-comes-from)).

That is the whole bet of seqlz: keep the search as cheap as `lz4`'s, and spend the effort on how the
result is written. It is a good bet for zram for another reason. A better search costs time per
position, 4096 times per page. A better way to write costs time per sequence, and there are only a few
hundred of these.

### The tables are in the code, not in the page {#ch-decisions--fixed-tables}

To write numbers in bits you need a [code table](#ch-compression--entropy), and the decoder needs the
same one. `zstd` builds tables for the data and sends them along. This is the right thing to do for a
file. But a page of 4 KiB compresses to about 1 KiB, and there a description of a table is a noticeable
part of the output. The decoder also has to build its lookup table from it before it can decode the
first symbol, while a program is waiting.

So the tables of seqlz are fixed. They are trained once on pages of real machines, and are part of the
format, like the constants are.

The obvious objection is that fixed tables cannot fit every page. That is right, but the loss is small.
Even tables that were trained on the exact dump they are then measured on, which is cheating, make the
pages less than 2% smaller on average
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/tables.md#the-tables-trained-again-4-less-on-one-desktop-dump-the-phone-the-same)).
Memory pages are not as different from each other as files are: there are pointers, small integers,
zeros and text everywhere.

One question remains: does this also hold for machines the tables were not trained on? On five other
kinds of pages it does, tables of their own would save about 1%
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/tables.md#the-tables-on-five-new-page-populations-tables-of-their-own-12-smaller-at-level-2-07-at-level-3-kept-as-they-are)).
On your machine nobody has measured it.

### Huffman codes, not ANS {#ch-decisions--huffman}

A Huffman code spends a whole number of bits on each symbol. ANS, which `zstd` uses for its sequences,
can spend a fraction of a bit, so it gets closer to the optimum. Why not use that?

Because there is nearly nothing to get here, about 0.3%
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#how-tight-the-bits-are-ans-would-give-03-at-most-the-offsets-have-2-16-literal-tables-01-to-2)).
Huffman is bad when one symbol is very frequent, and by putting several numbers into one symbol, seqlz
avoids that ([chapter 2](#ch-compression--huffman)). And the price would be high: with ANS each symbol
changes a state that the next one needs, so the decoder has one more thing to wait for.

## The format of a sequence {#ch-decisions--format}

The format was built around the decoder. The compressor mostly runs in the background, but the decoder
runs while a program waits. So when there was a choice, the question was: what does the decoder have to
wait for?

### One token for everything {#ch-decisions--token}

The first prototype wrote three symbols per sequence: the number of literals, the length of the match,
and the kind of offset. Each one is a lookup, and each lookup has to wait for the one before, because
only then it is known where the next code starts. This is a chain of three loads per sequence, and a CPU
cannot do anything about it ([chapter 3](#ch-cpu--chains)).

So all three are now in one symbol, the token. One lookup gives everything, and the time of the decode
loop went down by more than a quarter in two steps
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#seqlz-lz4s-matches-huffman-coded-sequences-with-static-tables),
[explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#seqlz-third-decoder-round-one-repeat-offset-offset-class-in-the-token-and-why-cold-is-slow)).
It also makes the code better, because the three numbers have something to do with each other. E.g. a
match at the repeat offset often comes after one or two literals. With three separate codes we could not
use that.

The price is a large alphabet. 16 values for the literals, 32 for the match length and 6 offset classes
are {{const.TOKEN_SYMBOLS|grp}} different tokens. That leads to the next decision.
@assert const.TOKEN_SYMBOLS == 16 * 32 * 6

### An escape, so that the table stays small {#ch-decisions--escape}

The decode table has one entry for each combination of the next 11 bits. With 12 bits it would be twice
as large, and it would push other data out of the L1 cache. That made cold reads clearly slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#second-round-branches-tails-and-table-sizes)).

But with 11 bits there is not enough room for a code for each of the {{const.TOKEN_SYMBOLS|grp}} tokens.
Luckily most of them are very rare. So only {{ch17.tok_own}} tokens have a code of their own. All others
start with one special code, the escape, and then the token follows in plain bits. A rare token is a bit
longer, and in return the frequent ones are fast.

### Six offset classes {#ch-decisions--offsets}

An offset can be anything from 1 to 4095. As a plain number it would take 12 bits, more than most
tokens. A code for each offset makes no sense, but offsets in memory pages follow patterns, and each
class is made for one of them:

- **The same offset again.** When you walk through an array of records, the matches come from one record
  before, again and again. Class 0 says "as last time" and needs no bits for it.
- **Offset 2.** It comes from arrays of 16-bit values.
- **Multiples of 8.** Most data in memory is aligned to 8 bytes, so for many offsets the lowest 3 bits
  are zero. Two classes do not store these bits.
- **All others**, in 8 or 12 bits.

Why not remember three offsets, like `zstd` does? Because of the bookkeeping: whenever one of the three
is used, the order has to change. The second and third offset were used by about one match in ten, but
the reordering has to be done for all of them, and took 17% of the decoder's time
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#seqlz-third-decoder-round-one-repeat-offset-offset-class-in-the-token-and-why-cold-is-slow)).

Why not more classes? With 8 of them pages get a little bit smaller, but the decoder has to do one more
selection for each sequence, and that costs more than it gains
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#offset-2-in-1-bit-multiples-of-8-below-2048-in-8-03-to-08-smaller-at-the-same-speed-kept)).

### The most significant bit first {#ch-decisions--bit-order}

A bitstream can be read from either end of a byte, and the size is exactly the same. But it decides how
the decode table looks like. When the most significant bit comes first, all entries of one code are next
to each other. Frequent tokens have short codes, short codes have many entries, so most lookups end up
in the same few cache lines. The other way round, the entries of one code are spread over the whole
table ([chapter 3](#ch-cpu--msb-first)). It is one of the few decisions that cost nothing.

### No invalid code, and a strict end {#ch-decisions--strict}

Most of the decoder's checks are about damaged input, and a check in the inner loop is paid for every
sequence. The format helps here in two ways:

- **Each combination of 11 bits is a valid code.** So the decoder can never look up something that does
  not exist, and does not need to check for it. This is a property of the tables, and it is checked once
  when they are generated.
- **A page ends exactly where its last code ends**, and the bits after it must be zero. With that a good
  part of the damage is found, with one check per page. It is no checksum: a changed literal usually
  gives a wrong byte and no error.

There is also no version number in the page. A page in zram never lives longer than the kernel that
wrote it, so there can never be a page of an old version
([format.md](https://github.com/martinus/seqlz/blob/main/docs/format.md#no-version-in-the-block)).

## The literals {#ch-decisions--literals}

After level 1, about two thirds of the output are literals. So this is where the next bytes are. On the
other hand level 1 copies them 16 at a time, and nothing that decodes them one by one gets close to
that. This is why there is a level 1 and a level 2, and not only one of them: on a slow core you may
prefer the speed.

### 8 fixed tables, and why not 16 {#ch-decisions--literal-tables}

Text, machine code and arrays of pointers have very different bytes, so one table for all of them is a
bad compromise. More tables fit better. But how many
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#seqlz-fast-lit-one-of-8-literal-tables-per-page))?

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 274" role="img" aria-label="Savings against the number of fixed literal tables: 6.8 percent for 1, 9.2 for 4, 11.4 for 8, 11.9 for 16, 12.9 for 64">
<line x1="90" y1="230" x2="670" y2="230" stroke="currentColor" stroke-opacity="0.15"/>
<text x="82" y="234" font-size="11" text-anchor="end">0%</text>
<line x1="90" y1="165" x2="670" y2="165" stroke="currentColor" stroke-opacity="0.15"/>
<text x="82" y="169" font-size="11" text-anchor="end">5%</text>
<line x1="90" y1="100" x2="670" y2="100" stroke="currentColor" stroke-opacity="0.15"/>
<text x="82" y="104" font-size="11" text-anchor="end">10%</text>
<line x1="90" y1="35" x2="670" y2="35" stroke="currentColor" stroke-opacity="0.15"/>
<text x="82" y="39" font-size="11" text-anchor="end">15%</text>
<line x1="90" y1="230" x2="90" y2="234" stroke="currentColor"/>
<text x="90" y="247" font-size="11" text-anchor="middle">0</text>
<line x1="158.8" y1="230" x2="158.8" y2="234" stroke="currentColor"/>
<text x="158.8" y="247" font-size="11" text-anchor="middle">8</text>
<line x1="227.6" y1="230" x2="227.6" y2="234" stroke="currentColor"/>
<text x="227.6" y="247" font-size="11" text-anchor="middle">16</text>
<line x1="365.2" y1="230" x2="365.2" y2="234" stroke="currentColor"/>
<text x="365.2" y="247" font-size="11" text-anchor="middle">32</text>
<line x1="502.8" y1="230" x2="502.8" y2="234" stroke="currentColor"/>
<text x="502.8" y="247" font-size="11" text-anchor="middle">48</text>
<line x1="640.4" y1="230" x2="640.4" y2="234" stroke="currentColor"/>
<text x="640.4" y="247" font-size="11" text-anchor="middle">64</text>
<line x1="90" y1="230" x2="670" y2="230" stroke="currentColor"/><line x1="90" y1="35" x2="90" y2="230" stroke="currentColor"/>
<polyline fill="none" stroke="currentColor" stroke-dasharray="4 3" stroke-opacity="0.6" points="98.6,141.6 124.4,110.4 158.8,81.8 227.6,75.3 640.4,62.3"/>
<circle class="fill-paper" cx="98.6" cy="141.6" r="4" stroke="currentColor"/>
<circle class="fill-paper" cx="124.4" cy="110.4" r="4" stroke="currentColor"/>
<circle class="fill-acc" cx="158.8" cy="81.8" r="6" stroke="currentColor"/>
<circle class="fill-paper" cx="227.6" cy="75.3" r="4" stroke="currentColor"/>
<circle class="fill-paper" cx="640.4" cy="62.3" r="4" stroke="currentColor"/>
<text x="160.8" y="67.8" font-size="12" text-anchor="middle" font-weight="700">8 tables</text>
<text x="108.6" y="146.6" font-size="12" text-anchor="start">1</text>
<text x="134.4" y="116.4" font-size="12" text-anchor="start">4</text>
<text x="227.6" y="95.3" font-size="12" text-anchor="middle">16</text>
<text x="636.4" y="52.3" font-size="12" text-anchor="end">64</text>
<text x="380" y="266" font-size="11.5" text-anchor="middle">number of fixed literal tables</text>
<text x="20" y="132" font-size="11.5" text-anchor="middle" transform="rotate(-90 20 132)">saved, % of level 1's output</text>
</svg>
</div>
<figcaption>Each doubling gives less. The 8 tables have codes of at most 10 bits, the others 11.</figcaption>
</figure>

The first few tables help a lot, and after that each doubling gives less and less. More tables are also
not free: a page uses only one of them, and with more tables it is less likely that this one is still in
the cache from the page before. In the kernel 16 tables made cold reads slower, and saved too little for
that
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#seqlz-fast-lit-by-the-score-no-budget-offsets-in-steps-of-8)).
There is also a nice property of 8: all 8 code lengths of a byte fit into one 64-bit word, so the
compressor can [price all tables with one addition](#ch-literals-enc--lanes).

### 8 streams {#ch-decisions--streams}

Decoding a Huffman code is a chain: only when one code is decoded you know where the next one starts.
The CPU could do several lookups at the same time, but the chain does not let it. So the literals are
dealt out to 8 independent streams, and the decoder works on all of them in turn. While it waits for a
lookup in one stream, it starts the lookup in the next.

4 streams have a smaller header, and were tried several times. They were never faster and sometimes
slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#five-simplifications-measured-in-the-vm-and-on-the-phone-the-literal-streams-as-arrays-kept-four-not)).
That there are 8 streams and also 8 tables has no common reason.

### Coded only where it pays {#ch-decisions--literal-rule}

When coding the literals saves 5 bytes, should we do it? The page gets smaller, so it looks like a yes.
But each read of this page then has to load a literal table and has to decode all literals, for 5 bytes.
And because of zsmalloc's size classes, these 5 bytes most often save nothing at all.

So there is a minimum: the literals have to become at least $\frac{1}{16}$ smaller, and some bytes on
top. This threshold is a price as well. Level 2 asks for more than level 3, because who chooses level 3
wants the memory ([the rule](#ch-literals-enc--rule),
[explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#the-literal-coding-thresholds-per-level-35-bytes-at-level-2-19-at-level-3-own-tables-from-32-33-and-49-bytes-per-page-less-kept)).

### An estimate is enough {#ch-decisions--estimates}

To pick the best of the 8 tables exactly, you have to look at each literal. At level 2 that had become a
third of the work of coding them. But the compressor only needs to know which table is the best, not by
how much, and for this it is enough to look at every {{ch11.sample.step}}th literal. Sometimes the
choice is then a bit worse, or literals stay raw although coding them would have paid. Together that
costs less than 1 byte per page
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#the-literal-table-from-a-sample-the-streams-into-slots-level-2-writes-14-to-18-faster-on-the-mi-9t-for-05-bytes-per-page-kept-the-sample-before-the-pass-level-3-from-the-counts-and-four-counts-not-kept)).

This idea comes up several times in the compressor. A wrong choice never makes a wrong page, just a page
that is a bit larger. So whenever a decision is expensive, it is worth asking if a rough answer is good
enough.

## The matcher {#ch-decisions--matcher}

Most of the time to write a page goes into finding matches. It is the only part that looks at every
position, so each instruction there counts up to 4096 times.

### Take the first match {#ch-decisions--greedy}

At each position the matcher looks at just two candidates: the repeat offset, and the one position that
the hash table remembers. If one of them matches, it is taken, without checking if a better one starts
one byte later. This sounds careless, and there are many well known ways to do better. We tried most of
them: wait one position (lazy matching), remember two positions per hash, follow a chain of older
positions. All of them make the pages smaller, and all of them cost more than they save
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#seqlz-fast-lit-by-the-score-no-budget-offsets-in-steps-of-8),
[explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#levels-3-and-4-a-hash-chain-priced-by-the-tables-as-small-as-zstd-3-on-two-of-four-dumps-and-faster-to-write-and-read-not-kept)).

There are two reasons for this. First, a page has only 4 KiB of history, so there are few candidates to
choose from. Second, a deeper search does not just mean more instructions. It means more decisions that
the CPU cannot predict, as they depend on the data, and a wrong guess takes as long as several positions
of simple search.

The repeat offset is checked at each position because it is nearly free: no hash and no table is needed,
and when it matches, the offset costs no bits.

### A hash of 5 bytes {#ch-decisions--hash}

The shortest match has 4 bytes, so it seems natural to hash 4 bytes. The matcher hashes 5. It therefore
misses some matches of exactly 4 bytes, and that is an advantage: such a match at a new offset costs
about as many bits as its 4 literals do when they are coded. So it gains nothing, and because the
matcher takes the first match it sees, it would also skip a longer one that starts one byte later. The
slowest pages to write are the ones with many short matches, and these [get faster
too](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#zram-prefetch-the-compressed-data-before-decompression)
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/phones.md#5-the-matchers-hash-5-bytes-into-4096-slots-stays)).

The hash table has {{ch17.hash_slots}} entries, about one for each position of the page. A smaller one
forgets too much, and a larger one costs memory on each CPU and has to be cleared for each page.
@assert ch17.hash_slots == 4096

### Try every position {#ch-decisions--no-step}

When `lz4` finds nothing for a while it assumes that the data does not compress, and starts to skip
positions. It is a very good idea for files. For seqlz it did not pay off: the code that calculates the
step runs at every position too, and made the normal pages slower, to be faster on pages that are then
stored uncompressed anyway
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-matcher-without-its-step-writes-1-to-3-faster-kept)).

## The decoder {#ch-decisions--decoder}

The decoder of seqlz executes about twice as many instructions as `lz4`'s, and in a hot loop it takes
only about 1.5 times as long, because the CPU can do more of them at the same time
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/score.md#the-numbers-again-with-the-format-as-it-is-now-reads-03-µs-faster-than-on-29th-september)).
Everything here is about keeping it that way.

### Fetch the next token before copying {#ch-decisions--next-token}

The natural order is: decode a token, copy the literals, copy the match, then get the next token. But
the copies do not need to be finished for the next lookup. So the decoder first starts loading the next
token, and copies while the load is on its way. A big core reorders the instructions like this by
itself. A small core does not, and there it made a clear difference
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#the-next-token-before-the-copies-reads-faster-on-both-phone-cores-kept)).

### Do a bit too much instead of asking {#ch-decisions--fixed-copies}

How many bytes do we have to copy? The answer is different for each sequence, so a loop or a branch that
depends on it is often mispredicted. The fast path does not ask: it always copies 16 bytes, also when
only 3 are needed. The next sequence simply writes over what was too much. Because of that there is also
a slow path, for long copies and for the end of the page where there is no room to write too much ([the
fast path](#ch-decode)).

It is tempting to do this everywhere, and that does not work. Replacing all branches with calculations
removed half of the mispredictions and made the decoder a lot slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#second-round-branches-tails-and-table-sizes)).
Extra work is paid for every sequence, and a branch only when the guess was wrong. So it pays off only
for branches that are really unpredictable.

### Ask for the tables before they are needed {#ch-decisions--prefetch}

Between two swap-ins the kernel and the program run, and they use the cache too. So a good part of the
tables may be gone. Without a prefetch the decoder would notice this one cache line at a time, and wait
for memory each time. So it first asks for all lines of the tables at once. They then arrive while it
already works on the first sequences ([why](#ch-dec-basics--prefetch)). On the small core of the phone
this was one of the largest improvements
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/phones.md#4-prefetching-the-tables-the-a55-needs-it-the-a76-is-faster-without)).

### One loop for all cores {#ch-decisions--one-loop-for-all-cores}

For some time there were two decode loops, one for big cores and one for small ones, and the code looked
at the model of the CPU to choose. Each loop was the best for its core. It is gone, for a reason that is
not about speed: code in `lib/` of the kernel should not have a list of CPU models that someone has to
extend with each new core. The loop that stayed costs the small core about 3% per read
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#the-kernel-copys-choices-measured-in-one-boot-and-on-the-phone--o3-kept-one-decode-loop-prefetch-no-__aligned64-no-load16)).

For the same reason there is no assembly in the codec. A version of the matcher in arm64 assembly was
faster on the small core, and it was not kept: it would be a second matcher to maintain, for one kind of
CPU
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-matchers-table-with-the-bytes-its-loop-in-assembly-on-arm64-9-fewer-compress-cycles-on-the-a55-not-kept)).

### Safe for any input {#ch-decisions--safety}

A bug in a decoder in the kernel is a security hole, so each length and each offset is checked before it
is used. The interesting part is how few checks that takes. The fast path asks a single question, if
there is room for the most it could do, and all others are answered by that ([why no input can break the
decoder](#ch-decode--safety)). The time is bounded too. Each sequence has at least 4 bytes of output, so
there can never be more than about 1000 of them in a page. The slowest page we could construct for the
decoder still takes less time to read than the slowest one takes to write
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#the-worst-case-the-slowest-pages-found-cost-13-times-the-p99-of-real-ones-as-for-lz4)).

## Work memory {#ch-decisions--memory}

zram needs the work memory of a codec once per CPU, and it is taken all the time, also when nothing is
swapped. The compressor needs 8 KiB and uses them twice: as the hash table while matching, then as
buffer for the literals. This works because the two are never needed at the same time, and nothing has
to be kept from one page to the next. From level 2 on the decoder needs 8 KiB too, for the decoded
literals. In today's zram both can share one block, as a CPU never does both at once.

For most machines the difference to other codecs does not matter much, as a few KiB per CPU are nothing
when there is 1 GiB in zram. It matters when zram holds little and there are many CPUs. The score takes
it into account ([chapter 1](#ch-zram--work-memory)).

### Blocks of 4 KiB only {#ch-decisions--16k}

Some devices have pages of 16 KiB, and a larger block compresses better. For some time `src/` could do
both. But the hash table and the buffers have to grow with the block, and there was no phone with such
pages to measure on. So the support for 16 KiB blocks was removed on 1st November 2026. A page of 16 KiB
can be stored as four blocks of 4 KiB, which takes 7% to 9% more memory and needs nothing new
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/16k-pages.md#16-kib-pages-as-four-blocks-of-4-kib-70-to-86-more-memory-than-one-block-of-16-kib-measured)).

## Level 3: for those who want the memory {#ch-decisions--level3}

After level 2, how can we get smaller without a better search? What is left is again mostly literals.
Level 3 has two ideas for them, and it asks a cheap question before each expensive step:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 142" role="img" aria-label="Level 3 asks three questions about the literals of a page, each cheaper than the work it can avoid">
<defs><marker id="l3-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto"><path d="M0 0 L10 5 L0 10 z" fill="currentColor"/></marker></defs>
<rect class="fill-sheet" x="10" y="20" width="150" height="50" rx="4" stroke="currentColor"/>
<text x="85" y="41" font-size="12" text-anchor="middle">the literals</text>
<text x="85" y="58" font-size="12" text-anchor="middle">of the page</text>
<line x1="162" y1="45" x2="187" y2="45" stroke="currentColor" marker-end="url(#l3-arrow)"/>
<rect class="fill-acc" x="190" y="20" width="150" height="50" rx="4" stroke="currentColor"/>
<text x="265" y="41" font-size="12" text-anchor="middle" class="on-fill">a sample of them:</text>
<text x="265" y="58" font-size="12" text-anchor="middle" class="on-fill">does a delta help?</text>
<line x1="342" y1="45" x2="367" y2="45" stroke="currentColor" marker-end="url(#l3-arrow)"/>
<rect class="fill-acc" x="370" y="20" width="150" height="50" rx="4" stroke="currentColor"/>
<text x="445" y="41" font-size="12" text-anchor="middle" class="on-fill">enough literals</text>
<text x="445" y="58" font-size="12" text-anchor="middle" class="on-fill">for an own table?</text>
<line x1="522" y1="45" x2="547" y2="45" stroke="currentColor" marker-end="url(#l3-arrow)"/>
<rect class="fill-acc" x="550" y="20" width="150" height="50" rx="4" stroke="currentColor"/>
<text x="625" y="41" font-size="12" text-anchor="middle" class="on-fill">does the own table</text>
<text x="625" y="58" font-size="12" text-anchor="middle" class="on-fill">save enough?</text>
<line x1="265" y1="72" x2="265" y2="100" stroke="currentColor" marker-end="url(#l3-arrow)"/>
<text x="265" y="117" font-size="11.5" text-anchor="middle">no: keep the bytes</text>
<text x="265" y="132" font-size="11.5" text-anchor="middle">as they are</text>
<line x1="445" y1="72" x2="445" y2="100" stroke="currentColor" marker-end="url(#l3-arrow)"/>
<text x="445" y="117" font-size="11.5" text-anchor="middle">no: the best of the</text>
<text x="445" y="132" font-size="11.5" text-anchor="middle">8 fixed tables</text>
<line x1="625" y1="72" x2="625" y2="100" stroke="currentColor" marker-end="url(#l3-arrow)"/>
<text x="625" y="117" font-size="11.5" text-anchor="middle">no: the best of the</text>
<text x="625" y="132" font-size="11.5" text-anchor="middle">8 fixed tables</text>
</svg>
</div>
<figcaption>Level 3 asks a cheap question before each expensive step. The second question follows whatever the answer to the first one is.</figcaption>
</figure>

A single format for all levels was important here. The decoder does not know the levels, it only sees
which of the options a page has. So there is one decoder to review, and pages of all levels can be in
zram at the same time.

### A table of the page's own, but not for each page {#ch-decisions--own}

We said above that a page is too small to bring its own table, and that is still right for most of them.
But a page with many literals that fit none of the 8 tables is different: there a table of its own can
save much more than its description takes. This was built three times and dropped each time before it
was kept
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#a-literal-table-of-the-pages-own-at-levels-3-and-4-25-to-34-less-a-second-literal-path-in-the-format-not-kept),
[explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3-a-lazy-matcher-and-a-literal-table-of-the-pages-own-zstd-3s-memory-in-less-than-half-its-time-on-the-phone-kept)).
What changed is where it is used: not in level 2 where it made each write slower, but in a level that is
made for people who value memory more, and only on pages with at least {{own.enc.min_lits}} literals.

Then the description should be as short as possible. The first versions listed the bytes sorted by the
length of their code. The current one goes through all 256 bytes in order and says only the length of
each. This is shorter because the byte itself does not need to be stored, and because neighbours often
have the same length, e.g. the lowercase letters
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#a-pages-own-literal-table-in-the-order-of-the-bytes-decoded-two-lengths-at-a-time-05-smaller-than-by-code-length-reads-29-slower-on-the-a76-kept)).

### Literals as deltas {#ch-decisions--deltas}

Why are there still so many literals in a page full of records? Because the matcher only finds bytes
that are exactly the same. A counter that goes up by one in each record, or a pointer to the next
object, is almost the same, and almost is not a match.

So a literal can also be stored as the difference to an earlier byte ([level 3's
bytes](#ch-format--deltas)). The first version used XOR, which is what comes to mind when you want to
know how two bytes differ. A subtraction turned out to be
[better](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3-stores-its-literals-as-deltas-not-xors-084-fewer-bytes-than-the-xor-kept).
Going from 7 to 8 changes 4 bits, so the XOR is 15, but the difference is 1. With XOR the same small
step gives many different values, and with the subtraction always the same one, which is exactly what a
Huffman code needs
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#one-rule-for-which-literals-are-deltas-045-fewer-bytes-a-simpler-spec-kept)).

There are only 3 distances to choose from, and one choice for the whole page. Many more were tried, [131
combinations](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3-stores-its-literals-as-deltas-not-xors-084-fewer-bytes-than-the-xor-kept),
and all of them together were hardly better than these 3. A delta also makes the reads slower, as the
decoder has to add the earlier bytes again. So it is only used where it saves a noticeable amount.

### Why level 3 has no better matcher {#ch-decisions--greedy3}

You would expect that a higher level searches longer. In `zstd` this is what a level is. Level 3 had
that for two months, a lazy matcher ([what it did](#ch-matcher--lazy)). On 22nd December 2026 it was
removed: it saved 2% of the memory for a lot of time. What level 3 saves comes from the literals
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)).
Now all three levels find the same matches, and there is only one matcher to understand.

## Tried and not kept {#ch-decisions--not-kept}

Most ideas did not make it. These are the ones you may be thinking of right now, and why they lost.

**Codecs made for memory pages.** There are designs that treat a page as an array of 64-bit words, and
store for each word if it is zero, or similar to an earlier one. They look perfect for this job, and
they are faster to decode than `lz4`. But they need more than half of the page, where `lz4` needs a
third
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/other-codecs.md#word-model-wkdm-style-64-bit-words),
[explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/other-codecs.md#base--delta-per-64-byte-block-bdi)).
Most of the redundancy in a page is not inside a word or between neighbours, but in repetitions over the
whole page. You need a matcher for that.

**seqlz's matcher with a byte format.** When the literals and lengths are bytes as in `lz4`, reads get
faster. But then we are back at the first bars of [the chart above](#ch-decisions--bet), and the memory
was the point
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#bytelz-seqlz-fasts-matcher-a-byte-oriented-format)).

**A better compressor for `lz4`'s format.** It would need no new decoder in the kernel, which is a
strong argument. With twice the time to write it comes close to the memory of `lzo-rle`. Even `lz4hc`,
which searches for much longer, gets only a bit below that, and stays far above seqlz
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/other-codecs.md#lz4s-format-from-a-compressor-for-pages-measured-not-kept)).

**Several token tables.** A token depends on the one before it, so choosing the table by the previous
offset class saves memory. By the score it even pays. But it is less than 1%, for three times the token
tables and slower reads
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/tables.md#the-tokens-table-by-the-offset-before-it-3-and-12-bytes-per-page-not-kept)).

**Codes for groups of bytes.** FSST replaces frequent strings of up to 8 bytes by a single byte. After
the matcher there are no frequent strings left, that was the matcher's job. What is left is that some
bytes are more frequent than others, and this is what Huffman is for
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#seqlz-fast-lit-one-of-8-literal-tables-per-page)).

**Recompression.** zram can take pages that were not used for a long time and compress them again with a
slower codec. An optimal parser for seqlz's format was built for that. It took more than 200 µs per page
to save about 80 bytes
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/recompression.md#recompression-measured-not-pursued)).

**Several pages together.** Compressing 4 neighbouring pages as one block saves 5% to 8%, about as much
as the optimal parser above, and without its time. But then a swap-in of one page has to decode several,
and zram has to keep track of them. This is a change of zram and not of the codec
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/tables.md#the-ideas-of-29-and-31-measured)).

## How it compares to zstd {#ch-decisions--zstd}

Level 2 stores a bit more than `zstd` 3, in about half of its time per page written. Level 3 stores
about the same, on phone pages less and on desktop pages slightly more, and is still a lot faster
([why.md](https://github.com/martinus/seqlz/blob/main/docs/why.md#3-what-it-buys)). `zstd` still does
two things better: it searches longer, and it adapts the code of its sequences to the data. seqlz gave
up the first for speed, and the second because the description of a code costs too much in a page of 4
KiB. And it does two things that `zstd` does not: its literal tables are already trained for memory
pages, and it can store literals as deltas.

This is not because `zstd` is badly made. It is made for data of any size, and gets a lot better when
there is more of it. A codec that will only ever see 4 KiB of memory can assume a lot more.

## What is not known yet {#ch-decisions--unknown}

- **Your pages.** The tables are trained on one desktop and one phone. Other pages were measured and fit
  well, but these were not many machines either.
- **What a µs is worth.** The score needs an exchange rate, and nobody can tell you the right one. It
  depends on how much memory is missing and how fast the CPU is. This is why there are three levels.
- **Small cores.** On the little core of the Mi 9T a cold swap-in of `seqlz-2` takes 35% longer than
  with `lz4`, on the PC 16%
  ([why.md](https://github.com/martinus/seqlz/blob/main/docs/why.md#5-objections)). If a user can notice
  that is not measured.
- **A current phone.** There are numbers from a Pixel 9a, but not from inside its kernel, as that needs
  root.
- **Pages of 16 KiB.** Android is moving there. Four blocks of 4 KiB work, but they lose part of the
  advantage.
- **The branches in a real swap-in.** The CPU sees each page for the first time, and guesses about 100
  branches per page wrong. At levels 1 and 2 these are only a few more than with `lz4`
  ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#branch-misses-per-read-on-the-mi-9t-levels-1-and-2-miss-4-to-15-more-than-lz4-per-page-level-3-33-to-79-more-half-of-it-the-deltas)).
  But it is time that is lost, and nearly every way around it was slower.

[why.md](https://github.com/martinus/seqlz/blob/main/docs/why.md) has the objections against seqlz, and
what would make it not worth merging.

The project started with the hope for a decoder that is faster than `lz4`'s. This did not work out, in a
real swap-in it is slower. What it has is memory: about 28% less than `lz4` for a small cost in time
([why.md](https://github.com/martinus/seqlz/blob/main/docs/why.md#3-what-it-buys)).
