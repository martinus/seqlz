# Level 2's bytes: coded literals {#ch-format2}

After level 1, most of what is left in a compressed page is literals, and each one still takes 8 bits. That is
a lot for bytes that are far from random. Text uses a few dozen different characters. Binary data has many zeros and small numbers. So level 2 gives the
literals a Huffman code too.

This is a larger step for the decoder than it looks. A page has several times more literals than sequences, and each one
now needs a lookup, where level 1 copied 16 at once. Three decisions keep the cost low, and they are what this chapter is about: the code is
one of **8 fixed tables**, the literals are in **8 streams**, and they are coded **only when it pays**.

## A choice of 8 tables {#ch-format--tables2}

One fixed table for all literals would be a bad compromise, as the literals of a text and those of machine code have little in common. A table made for each page fits best, but
the page has to describe it, and that takes 60 bytes or more. In between are 8 trained tables, and the page says in 3 bits which one it uses.

The tables were trained in groups: pages whose literals look alike went into one group, and each group got the best code for all of its literals. So there is one that is good for
text, one for data with many zeros, and so on. Nobody decided that by hand. The compressor tries them all and takes the one with the fewest bits, and thanks to a
trick this costs about as much as trying one ([the pricing](#ch-literals-enc--lanes)).

Why not 16 tables? They would fit a bit better. But they take more memory, and in a swap-in the table of the page is less likely to be in the cache.

## The header of coded literals {#ch-format--coded}

When the top bit of the count `n` is set, the literals are coded, and there are more fields before them:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 126" role="img" aria-label="A page with coded literals: 2 bytes n with the top bit set, byte t, w bytes with the 8 stream sizes, the 8 streams, then the bitstream of the sequences" font-size="12">
  <rect x="20" y="16" width="80" height="36" class="fill-sheet" stroke="currentColor"/><text x="60" y="38" text-anchor="middle">n, coded</text>
  <rect x="100" y="16" width="36" height="36" class="fill-sheet" stroke="currentColor"/><text x="118" y="38" text-anchor="middle">t</text>
  <rect x="136" y="16" width="92" height="36" class="fill-sheet" stroke="currentColor"/><text x="182" y="38" text-anchor="middle">8 sizes</text>
  <g class="fill-mark" stroke="currentColor"><rect x="228" y="16" width="40" height="36" fill-opacity="0.35"/><rect x="268" y="16" width="38" height="36" fill-opacity="0.35"/><rect x="306" y="16" width="42" height="36" fill-opacity="0.35"/><rect x="348" y="16" width="38" height="36" fill-opacity="0.35"/><rect x="386" y="16" width="40" height="36" fill-opacity="0.35"/><rect x="426" y="16" width="42" height="36" fill-opacity="0.35"/><rect x="468" y="16" width="36" height="36" fill-opacity="0.35"/><rect x="504" y="16" width="40" height="36" fill-opacity="0.35"/></g>
  <g text-anchor="middle"><text x="248" y="38">0</text><text x="287" y="38">1</text><text x="327" y="38">2</text><text x="367" y="38">3</text><text x="406" y="38">4</text><text x="447" y="38">5</text><text x="486" y="38">6</text><text x="524" y="38">7</text></g>
  <rect x="544" y="16" width="156" height="36" class="fill-acc" stroke="currentColor" fill-opacity="0.35"/><text x="622" y="38" text-anchor="middle">the sequences</text>
  <g font-size="11">
    <text x="20" y="76">2 bytes</text><text x="100" y="76">1 byte:</text><text x="100" y="91">which table,</text><text x="100" y="106">how wide the sizes are</text>
    <text x="300" y="76">8 streams: literal k is in stream k mod 8</text>
    <text x="544" y="76">as at level 1</text>
  </g>
</svg>
</div>
<figcaption>A page with coded literals. Only the part between the count and the sequences is new.</figcaption>
</figure>

**Byte `t`** has the number of the table in its low 4 bits, the width of the sizes above it, and one bit for level 3:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 134" role="img" aria-label="Byte 2 of a page with coded literals, {{ch04.text.t}}: the delta bit, w minus 5 in bits 4 to 6, the literals' code in bits 0 to 3" font-size="12">
  <text x="222.0" y="30" text-anchor="middle" class="mut">bit 7</text>
  <rect x="200" y="40" width="44" height="30" class="fill-sheet" stroke="currentColor"/>
  <text x="222.0" y="60" text-anchor="middle" font-weight="bold">{{ch04.text.t_bit.7}}</text>
  <text x="266.0" y="30" text-anchor="middle" class="mut">bit 6</text>
  <rect x="244" y="40" width="44" height="30" class="fill-mark" stroke="currentColor" fill-opacity="0.3"/>
  <text x="266.0" y="60" text-anchor="middle" font-weight="bold">{{ch04.text.t_bit.6}}</text>
  <text x="310.0" y="30" text-anchor="middle" class="mut">bit 5</text>
  <rect x="288" y="40" width="44" height="30" class="fill-mark" stroke="currentColor" fill-opacity="0.3"/>
  <text x="310.0" y="60" text-anchor="middle" font-weight="bold">{{ch04.text.t_bit.5}}</text>
  <text x="354.0" y="30" text-anchor="middle" class="mut">bit 4</text>
  <rect x="332" y="40" width="44" height="30" class="fill-mark" stroke="currentColor" fill-opacity="0.3"/>
  <text x="354.0" y="60" text-anchor="middle" font-weight="bold">{{ch04.text.t_bit.4}}</text>
  <text x="398.0" y="30" text-anchor="middle" class="mut">bit 3</text>
  <rect x="376" y="40" width="44" height="30" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/>
  <text x="398.0" y="60" text-anchor="middle" font-weight="bold">{{ch04.text.t_bit.3}}</text>
  <text x="442.0" y="30" text-anchor="middle" class="mut">bit 2</text>
  <rect x="420" y="40" width="44" height="30" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/>
  <text x="442.0" y="60" text-anchor="middle" font-weight="bold">{{ch04.text.t_bit.2}}</text>
  <text x="486.0" y="30" text-anchor="middle" class="mut">bit 1</text>
  <rect x="464" y="40" width="44" height="30" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/>
  <text x="486.0" y="60" text-anchor="middle" font-weight="bold">{{ch04.text.t_bit.1}}</text>
  <text x="530.0" y="30" text-anchor="middle" class="mut">bit 0</text>
  <rect x="508" y="40" width="44" height="30" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/>
  <text x="530.0" y="60" text-anchor="middle" font-weight="bold">{{ch04.text.t_bit.0}}</text>
  <path d="M203 78 V84 H241 V78" fill="none" stroke="currentColor"/>
  <text x="222.0" y="102" text-anchor="middle" font-weight="bold">e = {{ch04.text.t_bit.7}}</text>
  <text x="222.0" y="119" text-anchor="middle">t &gt;&gt; 7</text>
  <path d="M247 78 V84 H373 V78" fill="none" stroke="currentColor"/>
  <text x="310.0" y="102" text-anchor="middle" font-weight="bold">w - 5 = {{ch04.text.w5}}</text>
  <text x="310.0" y="119" text-anchor="middle">(t &gt;&gt; 4) &amp; 7</text>
  <path d="M379 78 V84 H549 V78" fill="none" stroke="currentColor"/>
  <text x="464.0" y="102" text-anchor="middle" font-weight="bold">code = {{ch04.text.set}}</text>
  <text x="464.0" y="119" text-anchor="middle">t &amp; 15</text>
  <text x="150" y="60" text-anchor="end">t = {{ch04.text.t}}</text>
</svg>
</div>
<figcaption>Byte 2 of the made-up text page below: <code>{{ch04.text.t}}</code> is literal table {{ch04.text.set}} and stream sizes of {{ch04.text.w}} bits.</figcaption>
</figure>

**The sizes.** The decoder wants to start on all 8 streams at once, so it must know where each begins. The streams are written one behind the other, and 8
sizes in bytes are enough. A stream can have up to 640 bytes, but in most pages the largest has less than 128. So the sizes are not 2
bytes each. The header says how many bits a size takes on this page, `w`, from 5 to 12, and then come 8 numbers of `w` bits, which are
exactly `w` bytes. For most pages that saves about half of the 16 bytes.

**The streams.** The literals are dealt like cards. Stream 0 has the literals 0, 8, 16 and so on, stream 1 has 1, 9, 17. Each
stream is a string of codes, all from the same table, and it ends at a full byte. The bits after its last code must be 0, for the same reason as at the
[end of a page](#ch-format--end): this is how damage is found.

That there are 8 tables and 8 streams has no deeper reason. The streams could be 4 and the tables still 8.

## When the literals stay as they are {#ch-format--raw2}

A page with coded literals takes longer to read, also when it has only a few of them. The table has to be loaded, and the literals make a detour through a
buffer. So coding must save a minimum: $\frac{1}{16}$ of the literals plus {{ch11.coded_min}} bytes. If not, level 2 writes the
literals raw, and the result is a page like those of level 1. The minimum was not calculated but measured, on the exchange rate of the
[score](#ch-zram--score) ([the rule](#ch-literals-enc--rule)).

## A page of text, byte by byte {#ch-format--text}

As an example, take 4096 bytes of made-up words: 2 to 9 letters each, picked at random from the 12 letters `etaoinshrdlu`, with
spaces between them. There is little to match in random words, so nearly everything is literals. Level 1 stores this page in {{ch04.text.raw}} bytes, level 2 in
{{ch04.text.len}}. It starts with

```text
{{ch04.text.hdr}}  {{ch04.text.t_hex}}  {{ch04.text.sizes_hex}}
```

- **The count** is `{{ch04.text.h}}`. The top bit says coded, the rest is {{ch04.text.n}} literals, {{ch04.text.per_stream}} per stream.
- **`t`** is {{ch04.text.t}}: table {{ch04.text.set}}, and sizes of {{ch04.text.w}} bits, as in the figure.
- **The sizes** are {{ch04.text.s.0}}, {{ch04.text.s.1}}, {{ch04.text.s.2}}, {{ch04.text.s.3}}, {{ch04.text.s.4}},
  {{ch04.text.s.5}}, {{ch04.text.s.6}} and {{ch04.text.s.7}} bytes. They are nearly equal, because dealing the literals like cards spreads
  everything evenly.
- **The streams** start at byte {{ch04.text.streams_at}}. Behind them, the last {{ch04.text.b_bytes}} bytes are the sequences.
@assert ch04.text.best == ch04.text.set and ch04.text.set < 8 and ch04.text.t_bit[7] == 0

A literal takes {{ch04.text.bits_per_lit}} bits here, instead of 8. For 12 letters and a space, a perfect code would need less than 4. That is what
one gives up with a table made for all kinds of text, and it is where level 3 continues.

What makes a page with coded literals invalid is again a short list: a table number that does not exist, sizes that go past the
end of the page, and a stream that does not end exactly in its last byte.

How the compressor picks the table and writes 8 streams at once is in [`seqlz_code_literals()`](#ch-literals-enc), and how they are read in
[`seqlz_decode_literals()`](#ch-literals-dec).
