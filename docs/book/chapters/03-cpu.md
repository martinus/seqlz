# What makes code slow on a CPU {#ch-cpu}

seqlz's decoder runs about twice as many instructions per page as `lz4`'s. If time were instructions, it would
take twice as long. But a whole swap-in takes only 17% longer in a virtual machine on a Ryzen 9 7950X
([`docs/why.md`](https://github.com/martinus/seqlz/blob/main/docs/why.md#5-objections), 1st January 2027). Some of that is the
kernel's own work, which is the same for both. Where does the rest go?

The answer is that a CPU spends a large part of its time waiting, and there are three things it waits for:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 212" role="img" aria-label="Three timelines. A cache miss: a short piece of work, a long wait for memory, more work. A wrong guess: work that is thrown away, then the right work. A chain: three steps that each wait for the one before.">
  <g font-size="12" font-weight="700">
    <text x="10" y="36">memory</text><text x="10" y="102">a wrong guess</text><text x="10" y="168">a chain</text>
  </g>
  <g fill="none" stroke="currentColor" stroke-width="1">
    <rect x="150" y="20" width="60" height="24" class="fill-sheet"/><rect x="560" y="20" width="60" height="24" class="fill-sheet"/>
    <rect x="150" y="86" width="60" height="24" class="fill-sheet"/><rect x="330" y="86" width="84" height="24" class="fill-sheet"/>
    <rect x="150" y="152" width="70" height="24" class="fill-sheet"/><rect x="250" y="152" width="70" height="24" class="fill-sheet"/><rect x="350" y="152" width="70" height="24" class="fill-sheet"/><rect x="450" y="152" width="70" height="24" class="fill-sheet"/>
    <path d="M220,164 H246 M320,164 H346 M420,164 H446"/>
    <path d="M241,160 L246,164 L241,168 M341,160 L346,164 L341,168 M441,160 L446,164 L441,168"/>
  </g>
  <g class="acc" fill="none" stroke="currentColor" stroke-width="1" stroke-dasharray="4 3">
    <rect x="210" y="20" width="350" height="24" class="fill-acc" fill-opacity="0.2"/><rect x="210" y="86" width="120" height="24" class="fill-acc" fill-opacity="0.2"/>
  </g>
  <g font-size="11" text-anchor="middle">
    <text x="180" y="36">load</text><text x="385" y="36">the bytes come from RAM: hundreds of cycles</text><text x="590" y="36">use</text>
    <text x="180" y="102">branch</text><text x="270" y="102">wrong path</text><text x="372" y="102">right path</text>
    <text x="185" y="168">lookup</text><text x="285" y="168">lookup</text><text x="385" y="168">lookup</text><text x="485" y="168">lookup</text>
  </g>
  <g font-size="11">
    <text x="424" y="102">15 to 20 cycles thrown away</text><text x="530" y="168">each needs the one before</text>
    <text x="150" y="62">the decoder asks for its tables early</text><text x="150" y="128">the decoder avoids branches that nobody can guess</text>
    <text x="150" y="194">the literals are split into 8 chains that run side by side</text>
  </g>
</svg>
</div>
<figcaption>The three things a CPU waits for, and what seqlz does about each. A schematic, not to scale.</figcaption>
</figure>

Most of what looks odd in `src/` at first is there because of one of the three: a table of exactly
{{ch03.tok_dec.entries}} entries, 8 streams of literals, a copy of 16 bytes where 3 are needed. This chapter explains the
three, and then a few smaller things that the code depends on.

## Instructions are not time {#ch-cpu--ipc}

A modern core does not run one instruction after the other. It reads far ahead, finds the instructions that have all
their inputs, and starts several of them in the same cycle. How many it gets done per cycle on average is
the **IPC**, instructions per cycle.

On the Ryzen, `lz4`'s decoder gets 2.4 and seqlz's 3.3
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/score.md#the-numbers-again-on-1st-january-2027-with-the-deltas-seqlz-2-stores-30-less-than-lz4-in-7-more-time-in-the-vm-08-more-than-zstd-3-in-half-its-time), 1st January 2027).
So seqlz has more to do, but more of it can be done at the same time. That does not happen by itself. The format was made that way:
the 8 streams of literals do not need anything from each other, and the lookup of the next token does not have to wait for the
copies of the current one.

## Memory comes in cache lines {#ch-cpu--cache}

A load from RAM takes about 100 ns, and a fast core could have run more than 1000 instructions in that time. So a
CPU keeps copies of recently used memory close by. The smallest and fastest of these caches is **L1**. It has a few dozen KiB
and answers in about 1 ns. Memory moves in units of 64 bytes, **cache lines**. Whoever loads one byte gets the
63 around it for free.
<!-- undated: typical latencies of any PC, not this project's measurement -->

In a swap-in nothing is in the cache. The compressed page is not, because it was not used for a while. And the decoder's
tables may have been pushed out by whatever ran since the last page fault. So for the tables there are two rules,
and they pull in the same direction:

- **Small, so that they fit into L1** next to everything else. A table for codes of up to $L$ bits has $2^L$
  entries, so one more bit of code length makes the pages a little smaller and the table twice as large. This is what decides the limits on
  code lengths: {{ch03.tok_bits}} bits for tokens, {{ch03.lit_bits}} for literals, {{ch03.len_bits}} for length values.
- **Few cache lines touched per page**, because each one may be a trip to RAM.

These are the tables, for one page:

| table | bytes | cache lines | read |
| --- | ---: | ---: | --- |
| tokens | {{ch03.tok_dec.bytes}} | {{ch03.tok_dec.lines}} | once per sequence |
| length values | {{ch03.len_dec.bytes}} | {{ch03.len_dec.lines}} | only for long lengths |
| literals, one of 8 tables | {{ch03.lit_dec.bytes}} | {{ch03.lit_dec.lines}} | once per literal, when they are coded |

An early version of the format had a larger token table, 8 KiB of short entries for codes of up to 12 bits. The pages got smaller, and the slowest
reads got slower by more than half a microsecond. Going back by one bit of code length fixed it
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#second-round-branches-tails-and-table-sizes)).
@assert ch03.tok_dec.bytes == 8192 and ch03.tok_dec.entries == 2048

The table of today has 8 KiB again, but with half as many entries of twice the size. The same bytes, and yet a different trade: larger
entries save work after the lookup ([the entry](#ch-internal--token-entry)).

## Prefetching: many misses at once {#ch-cpu--prefetch}

One miss costs 100 ns, but ten do not have to cost 1000. A core can wait for several cache lines at the same time. If all ten loads
start together, they are done after little more than 100.
<!-- undated: a typical latency of any PC, and arithmetic on it -->

The question is only whether the core knows early enough what it will need. In a decoder it does not: which entry of the
table is next depends on the bits after the current code. So the misses would come one after the other. The way out is a
**prefetch**, an instruction that says "this line will be needed" and does not wait for it.

<!-- undated: the animation is a model with round numbers, not a measurement -->
@anim misses A model, not a measurement: 8 lookups in lines that are in no cache, about 100 ns per miss, and 20 ns of work on each entry. The out-of-order core sees 3 lookups ahead. One step is 20 ns.

seqlz's decoder does not know which lines it will need, but it knows that it will need many of them, and the
tables are small. So before it needs the first entry, it asks for **all** lines of its tables. On the small core of a phone
this matters a lot: without it, a cold read takes more than 20% longer
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/phones.md#4-prefetching-the-tables-the-a55-needs-it-the-a76-is-faster-without)).
But it asks only for tables that the page really uses, as every other line would be a load for nothing. So of the 8 literal tables only the one that the page names is loaded. And a core cannot wait for any number of lines at once. So
on a page with coded literals the decoder asks for the tables of the sequences in small steps, while it is still busy with the literals.

[`seqlz_prefetch_lines()`](#ch-dec-basics--prefetch) has the loop.

## The order of the bits decides which lines are touched {#ch-cpu--msb-first}

In [chapter 2](#ch-compression--msb) we saw that the entries of a code lie next to each other when bits are read from the top, and are
spread over the table when they are read from the bottom. Now we can see what that is worth. Here are two codes
in the token table, a frequent short one and a rare longer one, drawn as the 128 cache lines of the table:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 230" role="img" aria-label="Two grids of the 128 cache lines of the token table. Read most significant bit first, the 3-bit code of token 49 fills lines 0 to 15 and token 4 one line, 54; read least significant bit first, token 49 has an entry in every line and token 4 in 16 lines" font-size="12">
  <text x="186" y="28" text-anchor="middle" font-weight="bold">most significant bit first</text>
  <rect x="50" y="40" width="272" height="120" class="fill-paper"/>
  <g class="acc"><rect x="50" y="40" width="272" height="15" class="fill-acc" fill-opacity="0.3"/></g>
  <g class="mark"><rect x="152" y="85" width="17" height="15" class="fill-mark" fill-opacity="0.75"/></g>
  <path d="M67,40 V160 M84,40 V160 M101,40 V160 M118,40 V160 M135,40 V160 M152,40 V160 M169,40 V160 M186,40 V160 M203,40 V160 M220,40 V160 M237,40 V160 M254,40 V160 M271,40 V160 M288,40 V160 M305,40 V160 M50,55 H322 M50,70 H322 M50,85 H322 M50,100 H322 M50,115 H322 M50,130 H322 M50,145 H322" fill="none" stroke="currentColor" stroke-width="0.5"/>
  <rect x="50" y="40" width="272" height="120" fill="none" stroke="currentColor" stroke-width="0.5"/>
  <text x="44" y="51" text-anchor="end" class="mut" font-size="11">0</text>
  <text x="44" y="66" text-anchor="end" class="mut" font-size="11">16</text>
  <text x="44" y="81" text-anchor="end" class="mut" font-size="11">32</text>
  <text x="44" y="96" text-anchor="end" class="mut" font-size="11">48</text>
  <text x="44" y="111" text-anchor="end" class="mut" font-size="11">64</text>
  <text x="44" y="126" text-anchor="end" class="mut" font-size="11">80</text>
  <text x="44" y="141" text-anchor="end" class="mut" font-size="11">96</text>
  <text x="44" y="156" text-anchor="end" class="mut" font-size="11">112</text>
  <text x="546" y="28" text-anchor="middle" font-weight="bold">least significant bit first</text>
  <g class="acc"><rect x="410" y="40" width="272" height="120" class="fill-acc" fill-opacity="0.3"/></g>
  <g class="mark"><rect x="461" y="40" width="17" height="120" class="fill-mark" fill-opacity="0.75"/><rect x="597" y="40" width="17" height="120" class="fill-mark" fill-opacity="0.75"/></g>
  <path d="M427,40 V160 M444,40 V160 M461,40 V160 M478,40 V160 M495,40 V160 M512,40 V160 M529,40 V160 M546,40 V160 M563,40 V160 M580,40 V160 M597,40 V160 M614,40 V160 M631,40 V160 M648,40 V160 M665,40 V160 M410,55 H682 M410,70 H682 M410,85 H682 M410,100 H682 M410,115 H682 M410,130 H682 M410,145 H682" fill="none" stroke="currentColor" stroke-width="0.5"/>
  <rect x="410" y="40" width="272" height="120" fill="none" stroke="currentColor" stroke-width="0.5"/>
  <text x="404" y="51" text-anchor="end" class="mut" font-size="11">0</text>
  <text x="404" y="66" text-anchor="end" class="mut" font-size="11">16</text>
  <text x="404" y="81" text-anchor="end" class="mut" font-size="11">32</text>
  <text x="404" y="96" text-anchor="end" class="mut" font-size="11">48</text>
  <text x="404" y="111" text-anchor="end" class="mut" font-size="11">64</text>
  <text x="404" y="126" text-anchor="end" class="mut" font-size="11">80</text>
  <text x="404" y="141" text-anchor="end" class="mut" font-size="11">96</text>
  <text x="404" y="156" text-anchor="end" class="mut" font-size="11">112</text>
  <g class="acc"><rect x="50" y="186" width="14" height="14" class="fill-acc" fill-opacity="0.3" stroke="currentColor"/></g>
  <text x="70" y="198" text-anchor="start">lines with an entry of token 49, code {{tok.code.49}}</text>
  <g class="mark"><rect x="50" y="206" width="14" height="14" class="fill-mark" fill-opacity="0.75" stroke="currentColor"/></g>
  <text x="70" y="218" text-anchor="start">lines with an entry of token 4, code {{tok.code.4}}</text>
</svg>
</div>
<figcaption>The 128 cache lines of the token table, 16 per row. Most significant bit first, a code&#39;s entries are one range; least significant bit first, they are spread over the table.</figcaption>
</figure>
@assert (ch03.t49.line_first, ch03.t49.line_last, ch03.t4.line_first, ch03.t49.lsb.lines, ch03.t4.lsb.line[0], ch03.t4.lsb.step, ch03.t4.lsb.lines) == (0, 15, 54, 128, 3, 8, 16)
@assert tok.len[49] == 3 and ch03.t4.line_first == ch03.t4.line_last

Read from the top, all uses of the frequent token come back to the same 16 lines. Read from the bottom, each use can
hit any of the 128, depending on what follows. This is a real page:

@anim lines wide The token lookups of chapter {{chapter:ch-trace}}'s page, found with the real codec, and the line of the token table each one reads: most significant bit first as seqlz reads, and the same bits reversed.

So a page touches fewer lines this way, for the same compressed bytes. The bigger win is one that
does not show there: with the spread codes, the speed of the decoder depended on where in memory the tables happened to be. Two builds of the same
code differed by more than 10% on the phone. With the codes in one range they do not
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#the-sequences-bitstream-most-significant-bit-first-the-token-tables-codes-in-one-range-on-every-cpu-kept)).

## A branch is a guess {#ch-cpu--branches}

The core reads far ahead, but what does it do when it comes to an `if` whose condition is not computed yet? It guesses. A **branch
predictor** remembers how each branch went before, and also how the branches before it went. When the guess
is right, the branch is nearly free. When it is wrong, everything done since then is thrown away, 15 to
20 cycles of work.
<!-- undated: a typical cost on current cores, not this project's measurement -->

So a branch that always goes the same way costs nothing, and one that depends on the data like a coin flip is expensive. In a
compressor, almost everything depends on the data. The lengths of the codes, of the matches, of the literals: there is no pattern
to learn, since any pattern would have been compressed away.

### The predictor learns your benchmark

Here is a trap that the project fell into itself. Branch predictors have become very good. They can learn a whole page of
4 KiB, all of its branches, from decoding it a single time. So when a benchmark decodes the same page twice, the second time
is not the time of a decoder. It is the time of a decoder that knows the answer.

When this was found, a page that came for the first time cost seqlz about 200 wrong guesses on the
Ryzen, and right after that only 90. At 17 cycles each, this explained nearly the whole difference
between the benchmark and the real page fault, which had been a riddle for a while
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/page-fault.md#the-decoder-in-a-fault-found-110-branch-mispredictions-per-page-that-a-decode-of-the-same-page-before-hides)).
A swap-in sees every page once. Since then the project measures it that way: 20 000 different pages, one
after the other.

### Three ways to get rid of a branch

**Make it predictable.** After every sequence the decoder might need more bits. Whether it does depends on how long the last
codes were, and nobody can guess that. This one question was the most expensive branch of the decoder. But a refill gives at least 56 bits, and
two normal sequences never need more than {{ch03.two_fast}}. So the decoder now refills after every second one, without asking. The branch is still there, but it goes
yes, no, yes, no, and every predictor learns that ([how](#ch-decode--refill-branch)).

**Ask two questions at once.** At each position the matcher wants to know whether there is a match at the candidate of the hash table, and whether
there is one at the repeat offset, one byte further on. Both answers look random. So it computes both, and branches once on "is there any"
([how](#ch-matcher--position)). That is one guess per position and not two.

**Compute instead of branching.** Sometimes the result can be put together from comparisons, without any `if`. The offset class of
a match is found like that ([how](#ch-header--off-class)). This is no free lunch: the work of all cases is done every time.
A version of the decoder that did it everywhere had half as many wrong guesses, and was slower by a quarter, because it ran so many
more instructions
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#second-round-branches-tails-and-table-sizes)).
So it depends, and each case was measured.

## Chains: when each step needs the one before {#ch-cpu--chains}

A core that can start 4 or more instructions per cycle is of no use if each of them waits for the result of the one before.
Such a **chain** takes the sum of its steps, however wide the core is.

Decoding codes of different lengths is the perfect chain. Where the next code starts is known only when the current one has been
looked up. Look up, shift, look up, shift: a few cycles each time, and nothing else can help. For a page
with 1000 literals these are 1000 steps in a row, and most of the core has nothing to do.

seqlz breaks the chain in the format. The literals are dealt to **8 streams** like cards: the first literal goes to stream 0, the second to
stream 1, the ninth to stream 0 again. Each stream is still a chain, but the 8 chains know nothing of
each other. While one waits for its lookup, the other 7 can start theirs:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 296" role="img" aria-label="A schematic timeline: one stream decodes literal after literal, each lookup waiting for the shift before it; 8 streams run 8 such chains side by side, so 16 literals take the time of 2 steps" font-size="12">
  <text x="20" y="30" text-anchor="start" font-weight="bold">one stream</text>
  <g class="acc"><rect x="120" y="18" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="152.0" y="32" text-anchor="middle" font-size="11">load 0</text>
  <rect x="184" y="18" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <g class="acc"><rect x="200" y="18" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="232.0" y="32" text-anchor="middle" font-size="11">load 1</text>
  <rect x="264" y="18" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <g class="acc"><rect x="280" y="18" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="312.0" y="32" text-anchor="middle" font-size="11">load 2</text>
  <rect x="344" y="18" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <g class="acc"><rect x="360" y="18" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="392.0" y="32" text-anchor="middle" font-size="11">load 3</text>
  <rect x="424" y="18" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <g class="acc"><rect x="440" y="18" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="472.0" y="32" text-anchor="middle" font-size="11">load 4</text>
  <rect x="504" y="18" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <g class="acc"><rect x="520" y="18" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="552.0" y="32" text-anchor="middle" font-size="11">load 5</text>
  <rect x="584" y="18" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <text x="608" y="32" text-anchor="start">...</text>
  <text x="20" y="74" text-anchor="start" font-weight="bold">8 streams</text>
  <text x="110" y="74" text-anchor="end" class="mut" font-size="11">0</text>
  <g class="acc"><rect x="120" y="60" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="152.0" y="74" text-anchor="middle" font-size="11">load 0</text>
  <rect x="184" y="60" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <g class="acc"><rect x="200" y="60" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="232.0" y="74" text-anchor="middle" font-size="11">load 8</text>
  <rect x="264" y="60" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <text x="110" y="98" text-anchor="end" class="mut" font-size="11">1</text>
  <g class="acc"><rect x="126" y="84" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="158.0" y="98" text-anchor="middle" font-size="11">load 1</text>
  <rect x="190" y="84" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <g class="acc"><rect x="206" y="84" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="238.0" y="98" text-anchor="middle" font-size="11">load 9</text>
  <rect x="270" y="84" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <text x="110" y="122" text-anchor="end" class="mut" font-size="11">2</text>
  <g class="acc"><rect x="132" y="108" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="164.0" y="122" text-anchor="middle" font-size="11">load 2</text>
  <rect x="196" y="108" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <g class="acc"><rect x="212" y="108" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="244.0" y="122" text-anchor="middle" font-size="11">load 10</text>
  <rect x="276" y="108" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <text x="110" y="146" text-anchor="end" class="mut" font-size="11">3</text>
  <g class="acc"><rect x="138" y="132" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="170.0" y="146" text-anchor="middle" font-size="11">load 3</text>
  <rect x="202" y="132" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <g class="acc"><rect x="218" y="132" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="250.0" y="146" text-anchor="middle" font-size="11">load 11</text>
  <rect x="282" y="132" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <text x="110" y="170" text-anchor="end" class="mut" font-size="11">4</text>
  <g class="acc"><rect x="144" y="156" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="176.0" y="170" text-anchor="middle" font-size="11">load 4</text>
  <rect x="208" y="156" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <g class="acc"><rect x="224" y="156" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="256.0" y="170" text-anchor="middle" font-size="11">load 12</text>
  <rect x="288" y="156" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <text x="110" y="194" text-anchor="end" class="mut" font-size="11">5</text>
  <g class="acc"><rect x="150" y="180" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="182.0" y="194" text-anchor="middle" font-size="11">load 5</text>
  <rect x="214" y="180" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <g class="acc"><rect x="230" y="180" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="262.0" y="194" text-anchor="middle" font-size="11">load 13</text>
  <rect x="294" y="180" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <text x="110" y="218" text-anchor="end" class="mut" font-size="11">6</text>
  <g class="acc"><rect x="156" y="204" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="188.0" y="218" text-anchor="middle" font-size="11">load 6</text>
  <rect x="220" y="204" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <g class="acc"><rect x="236" y="204" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="268.0" y="218" text-anchor="middle" font-size="11">load 14</text>
  <rect x="300" y="204" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <text x="110" y="242" text-anchor="end" class="mut" font-size="11">7</text>
  <g class="acc"><rect x="162" y="228" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="194.0" y="242" text-anchor="middle" font-size="11">load 7</text>
  <rect x="226" y="228" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <g class="acc"><rect x="242" y="228" width="64" height="20" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/></g>
  <text x="274.0" y="242" text-anchor="middle" font-size="11">load 15</text>
  <rect x="306" y="228" width="16" height="20" class="fill-sheet" stroke="currentColor"/>
  <line x1="120" y1="266" x2="690" y2="266" stroke="currentColor" marker-end="url(#ch-cpu-arrow)"/>
  <text x="690" y="284" text-anchor="end" class="mut">time</text>
  <defs><marker id="ch-cpu-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto"><path d="M0 0 L10 5 L0 10 z" fill="currentColor"/></marker></defs>
  <g class="acc"><rect x="400" y="62" width="14" height="14" class="fill-acc" fill-opacity="0.3" stroke="currentColor"/></g>
  <text x="420" y="74" text-anchor="start">table lookup of a literal</text>
  <rect x="400" y="86" width="14" height="14" class="fill-sheet" stroke="currentColor"/>
  <text x="420" y="98" text-anchor="start">shift the stream by its code length</text>
</svg>
</div>
<figcaption>Schematic, not to scale: one stream is one chain, lookup then shift then the next lookup. 8 streams are 8 chains that start one or two cycles apart.</figcaption>
</figure>

What does it cost? The decoder must know where each stream starts, so there are 8 sizes in front of the streams, at most {{ch04.width.4096.w}} bytes per
page. This is the kind of trade from [chapter 1](#ch-zram--size-classes): a few bytes that make the decoder faster. 4 streams need about half of these bytes and are a bit slower to
read, so it stayed at 8 ([measured](#ch-literals-dec--cost)).

The sequences are a chain too, and here splitting does not help, because each sequence copies bytes that the ones before have written. So the goal is
a chain with as few steps as possible: one lookup per sequence, and nothing else on the way to the next one. That is a second reason
for the token. When the offset class was a symbol of its own, there were two lookups per sequence, and the decoder took
7% more cycles
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#seqlz-third-decoder-round-one-repeat-offset-offset-class-in-the-token-and-why-cold-is-slow)).

## Small cores cannot look ahead {#ch-cpu--in-order}

All of this was about big cores. A phone also has small ones, e.g. the Cortex-A55 of the project's test phone, and a page fault can
happen on any of them. They are **in order**: they start at most two instructions per cycle, in the order of the program, and when one of
them has to wait, everything behind it waits too.

Three consequences for the code:

- **Each instruction counts.** There is little to do in parallel, so fewer instructions mean less time, almost one for one. This is why
  a token's table entry has everything taken apart already. To compute the two lengths and the shifts from the number of the token
  took about a third of the instructions per sequence.
- **Loads have to start early.** A value that is loaded right before it is used makes the core wait. A value that was loaded a few
  instructions earlier is there in time. So the matcher loads what it needs for the next position while it still
  looks at this one ([one position ahead](#ch-matcher--ahead)). And the decoder looks up the next token *before* it copies the bytes of the current
  sequence ([next token](#ch-decode--next-token)). Read the code with that in mind, otherwise its order looks strange.
- **No miss is hidden.** A big core notices by itself that some later lookup will miss, and starts it. A small core has no idea until it gets there.
  The prefetches are mainly for this one.

There is only one source for all of them. Until October 2026 the decoder had a second loop for small cores, and it was faster there. It
was removed, as no other code in the kernel's `lib/` asks which CPU it runs on
([chapter 6](#ch-decisions--one-loop-for-all-cores) has what it costs).

## Bits are read through one register {#ch-cpu--registers}

A CPU cannot load "the next 11 bits". So the decoder keeps a `u64` with the next bits at the top, takes codes from there by
shifting, and loads more when it runs low. Such a **bit register** makes one load do for several codes:
after a refill there are at least 56 bits in it, and a normal sequence takes at most {{ch03.tok_bits}} for its token and {{ch03.off_max}} for its
offset ([the bit reader](#ch-dec-basics--bit-reader)).

With 8 streams there are 8 of these registers, 8 pointers, and one count for each of how many bits are left. That is 24 values, and x86-64 has
16 registers. What does not fit goes to the stack, and then the chain has loads in it that nobody wanted. So the count had to go. It is hidden in the register
itself: a single 1 bit marks the end of the real bits, and its position is the count ([the
sentinel](#ch-literals-dec--sentinel)).

## Eight sums in one register {#ch-cpu--swar}

The kernel does not allow vector registers, but a normal one can hold 8 small numbers next to each other. One addition then adds all 8, as
long as none gets so large that it runs into its neighbour. This is called **SWAR**, SIMD within a register.

seqlz has a use for this that fits perfectly. The compressor has to find out which of 8 tables codes the literals of a page best. That would be 8 sums over
the literals it looks at. But a table has for each byte value one `u64` with the 8 code lengths in its 8 bytes. So one load and one addition
per literal give all 8 sums ([the pricing](#ch-literals-enc--lanes)).

## Copying too much on purpose {#ch-cpu--wild-copy}

Most literals and matches are short, and each one has a different length. A loop that copies exactly `ll` bytes ends after a
different number of rounds each time. That is a branch nobody can guess.

So the decoder does not care about the length when it copies. It copies 16 bytes, always, and then moves on by the real length. The
bytes behind it are garbage, and the next sequence writes over them:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 198" role="img" aria-label="A copy of 16 literal bytes for a sequence with 3 literals: the decoder moves on by 3 and the next sequence overwrites the 13 extra bytes" font-size="12">
  <text x="20" y="56" text-anchor="start" font-weight="bold">before</text>
  <text x="20" y="136" text-anchor="start" font-weight="bold">after</text>
  <rect x="90" y="40" width="72" height="22" class="fill-sheet"/>
  <g class="acc"><rect x="162" y="40" width="288" height="22" class="fill-acc" fill-opacity="0.3"/></g>
  <rect x="450" y="40" width="216" height="22" class="fill-paper"/>
  <path d="M108,40 v22 M126,40 v22 M144,40 v22 M162,40 v22 M180,40 v22 M198,40 v22 M216,40 v22 M234,40 v22 M252,40 v22 M270,40 v22 M288,40 v22 M306,40 v22 M324,40 v22 M342,40 v22 M360,40 v22 M378,40 v22 M396,40 v22 M414,40 v22 M432,40 v22 M450,40 v22 M468,40 v22 M486,40 v22 M504,40 v22 M522,40 v22 M540,40 v22 M558,40 v22 M576,40 v22 M594,40 v22 M612,40 v22 M630,40 v22 M648,40 v22" fill="none" stroke="currentColor" stroke-width="0.5"/>
  <rect x="90" y="40" width="576" height="22" fill="none" stroke="currentColor" stroke-width="0.5"/>
  <rect x="90" y="120" width="126" height="22" class="fill-sheet"/>
  <g class="mark"><rect x="216" y="120" width="234" height="22" class="fill-mark" fill-opacity="0.3"/></g>
  <rect x="450" y="120" width="216" height="22" class="fill-paper"/>
  <path d="M108,120 v22 M126,120 v22 M144,120 v22 M162,120 v22 M180,120 v22 M198,120 v22 M216,120 v22 M234,120 v22 M252,120 v22 M270,120 v22 M288,120 v22 M306,120 v22 M324,120 v22 M342,120 v22 M360,120 v22 M378,120 v22 M396,120 v22 M414,120 v22 M432,120 v22 M450,120 v22 M468,120 v22 M486,120 v22 M504,120 v22 M522,120 v22 M540,120 v22 M558,120 v22 M576,120 v22 M594,120 v22 M612,120 v22 M630,120 v22 M648,120 v22" fill="none" stroke="currentColor" stroke-width="0.5"/>
  <rect x="90" y="120" width="576" height="22" fill="none" stroke="currentColor" stroke-width="0.5"/>
  <text x="306" y="32" text-anchor="middle" font-size="11">copy16(): 16 bytes from d</text>
  <path d="M162 62 V70" stroke="currentColor"/>
  <text x="162" y="84" text-anchor="middle" font-weight="bold">d</text>
  <text x="333.0" y="112" text-anchor="middle" font-size="11">the 13 bytes past ll</text>
  <path d="M216 142 V150" stroke="currentColor"/>
  <text x="216" y="164" text-anchor="middle" font-weight="bold">d + 3</text>
  <text x="90" y="188" text-anchor="start">The next sequence writes from d + 3 on, over the 13 bytes.</text>
</svg>
</div>
<figcaption>The fixed copy for <code>ll = 3</code>: 16 bytes written, 3 of them kept. Grey are bytes of the page written before.</figcaption>
</figure>

Such a **wild copy** needs no branch at all, and 16 bytes are only two loads and two stores. But it writes behind the end of what it should
write, and it reads behind the end of what it should read. Near the end of the page this would be fatal. This is why the decoder has a fast path and a
slow one: the fast path is taken only where there is enough room for all of its wild copies, and one comparison per buffer decides that
([the rooms](#ch-decode--rooms)).

Why 16 and not 32? Longer copies get more sequences done in one go. But pages with many short matches pay for bytes that nobody needs, and those
are the slow pages already ([16 bytes first](#ch-dec-basics--first16)).

## Loads at any address, in both byte orders {#ch-cpu--endian}

A sequence starts at any byte, so the code loads 4 and 8 bytes from addresses that are not a multiple of anything. The kernel has
functions for it, e.g. `get_unaligned_le64()`. On x86-64 and arm64 each of them is one plain load. The name also says the byte order,
`le` for little endian and `be` for big endian. The code uses both, and it is not a matter of taste:

- **Little endian to compare bytes.** Load 8 bytes of two strings and XOR them. In little endian the first byte in memory is the lowest one,
  so the first difference is the lowest 1 bit. There is an instruction that counts the zeros below it, and this gives
  the length of a match without a loop over bytes ([`seqlz_match_len()`](#ch-matcher--match-len)).
- **Big endian to read bits.** seqlz takes codes from the top of the register, and in big endian the first byte lands there.

Because the code always says which order it means, a page has the same compressed bytes on every machine. CI
checks that on a big-endian s390x.

## Shifts by 64, and why there are masks everywhere {#ch-cpu--ubsan}

In C, `x << 64` is undefined for a `u64`, and x86-64 shifts by 0 then. Bit readers run into this all the time, because "the
next `n` bits" is a shift by `64 - n`, and `n` can be 0. You will see several small detours around it, e.g. a shift by 1 and then one by `63 - n`
([`seqlz_br_value()`](#ch-dec-basics--value)).

The kernel can also be built to check for such mistakes while it runs, with **UBSan**. Fedora does this in its normal
kernels. Then each shift and each array index gets a comparison and a branch, unless the compiler can prove that it is not
needed. In a loop that is all shifts and table lookups this is a real cost.

That is what the masks are for that look useless at first:

```c
u64 put(u64 acc, unsigned int n)        { return acc << n; }
u64 put_masked(u64 acc, unsigned int n) { return acc << (n & 63U); }
```

`n` is never 64 here, but the compiler does not know this. With `& 63U` it does, and leaves out the check. The mask itself
costs nothing, because the shift instruction of x86-64 looks only at the low 6 bits anyway, so the compiler drops it. The same goes
for `table[i & (SIZE - 1U)]` ([the masks](#ch-internal--masks)).

## What to look for in the code {#ch-cpu--summary}

| when you see ... | it is because ... |
| --- | --- |
| a limit on code lengths, or a table size | the tables must fit into L1 |
| prefetches at the start of the decoder | many misses at once cost as much as one |
| arithmetic where an `if` would be clearer | the predictor cannot guess the data |
| 8 of something | 8 independent chains, or 8 lanes in a register |
| the next token loaded before the copies | a small core waits for a load that starts late |
| a copy of 16 bytes for a length of 3 | a loop would end at a different round each time |
| room checks before the fast path | the wild copies need them |
| `& 63U` on a shift that is never 64 | the compiler can leave out UBSan's check |
