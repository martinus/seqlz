# Coded literals: 8 tables, 8 streams, deltas {#ch-format2}

With the sequences in short codes, most of what is left in a compressed page is literals, and each one still takes 8 bits. That is
a lot for bytes that are far from random. Text uses a few dozen different characters. Binary data has many zeros and small numbers. So the
literals can get a Huffman code too.

This is a larger step for the decoder than it looks. A page has several times more literals than sequences, and each one
now needs a lookup, where plain literals are copied 16 at once. Three decisions keep the cost low: the code is
one of **8 fixed tables**, the literals are in **8 streams**, and they are coded **only when it pays**. And there is one trick that makes some literals much easier to code, the **deltas**.

## A choice of 8 tables {#ch-format--tables2}

One fixed table for all literals would be a bad compromise, as the literals of a text and those of machine code have little in common. A table made
for each page fits best, but the page has to describe it, which takes 40 bytes or more, and the decoder has to build it before it can read the first literal. In between are 8 trained tables, and the page says in 3
bits which one it uses.

The tables were trained in groups: pages whose literals look alike went into one group, and each group got the best code for all of its literals. So there is one that is good for
text, one for data with many zeros, and so on. Nobody decided that by hand. The compressor tries them all and takes the one with the fewest bits, and thanks to a
trick this costs about as much as trying one ([the pricing](#ch-literals-enc--lanes)).

Why not 16 tables? They would fit a bit better. But they take twice the memory, and in a swap-in the table of the page is less likely to be in the cache
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#seqlz-fast-lit-by-the-score-no-budget-offsets-in-steps-of-8)).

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
    <text x="20" y="76">2 bytes</text><text x="100" y="76">1 byte:</text><text x="100" y="91">which table,</text><text x="100" y="106">deltas or not</text>
    <text x="216" y="76">8 streams, literal k in stream k mod 8</text>
    <text x="544" y="76">the same as always</text>
  </g>
</svg>
</div>
<figcaption>A page with coded literals. Only the part between the count and the sequences is new.</figcaption>
</figure>

**Byte `t`** has the number of the table in its low 3 bits, and one bit that says that the literals are [deltas](#ch-format--deltas):

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 134" role="img" aria-label="Byte 2 of a page with coded literals, 0x0b: bits 4 to 7 are 0, bit 3 is the delta bit, bits 0 to 2 the number of the table" font-size="12">
  <text x="222" y="30" text-anchor="middle" class="mut">bit 7</text>
  <rect x="200" y="40" width="44" height="30" class="fill-sheet" stroke="currentColor"/>
  <text x="222" y="60" text-anchor="middle" font-weight="bold">0</text>
  <text x="266" y="30" text-anchor="middle" class="mut">bit 6</text>
  <rect x="244" y="40" width="44" height="30" class="fill-sheet" stroke="currentColor"/>
  <text x="266" y="60" text-anchor="middle" font-weight="bold">0</text>
  <text x="310" y="30" text-anchor="middle" class="mut">bit 5</text>
  <rect x="288" y="40" width="44" height="30" class="fill-sheet" stroke="currentColor"/>
  <text x="310" y="60" text-anchor="middle" font-weight="bold">0</text>
  <text x="354" y="30" text-anchor="middle" class="mut">bit 4</text>
  <rect x="332" y="40" width="44" height="30" class="fill-sheet" stroke="currentColor"/>
  <text x="354" y="60" text-anchor="middle" font-weight="bold">0</text>
  <text x="398" y="30" text-anchor="middle" class="mut">bit 3</text>
  <rect x="376" y="40" width="44" height="30" class="fill-mark" stroke="currentColor" fill-opacity="0.3"/>
  <text x="398" y="60" text-anchor="middle" font-weight="bold">1</text>
  <text x="442" y="30" text-anchor="middle" class="mut">bit 2</text>
  <rect x="420" y="40" width="44" height="30" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/>
  <text x="442" y="60" text-anchor="middle" font-weight="bold">0</text>
  <text x="486" y="30" text-anchor="middle" class="mut">bit 1</text>
  <rect x="464" y="40" width="44" height="30" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/>
  <text x="486" y="60" text-anchor="middle" font-weight="bold">1</text>
  <text x="530" y="30" text-anchor="middle" class="mut">bit 0</text>
  <rect x="508" y="40" width="44" height="30" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/>
  <text x="530" y="60" text-anchor="middle" font-weight="bold">1</text>
  <path d="M203 78 V84 H373 V78 M379 78 V84 H417 V78 M423 78 V84 H549 V78" fill="none" stroke="currentColor"/>
  <text x="288" y="102" text-anchor="middle" font-weight="bold">must be 0</text>
  <text x="398" y="102" text-anchor="middle" font-weight="bold">deltas</text>
  <text x="486" y="102" text-anchor="middle" font-weight="bold">table 3</text>
  <text x="398" y="119" text-anchor="middle">t &amp; 8</text>
  <text x="486" y="119" text-anchor="middle">t &amp; 7</text>
  <text x="190" y="60" text-anchor="end">t = {{delta.ctr.t}}</text>
</svg>
</div>
<figcaption>Byte 2 of the page of counters further down: literal table {{delta.ctr.table}}, and the literals are deltas.</figcaption>
</figure>
@assert delta.ctr.t == "0x0b" and delta.ctr.table == 3 and ch06.LIT_DELTA == 8

**The sizes.** The decoder wants to start on all 8 streams at once, so it must know where each begins. The streams are written one behind the other, and 8
sizes in bytes are enough. 2 bytes for each would be wasteful, as most are far below 256. So a size takes only `w` bits, and 8 numbers of `w` bits are
exactly `w` bytes.

The page does not say what `w` is, because both sides can compute it from the number of literals. E.g. with 1000 literals a stream has {{ch04.width.1000.per_stream}} of them, and a code has at most {{ch06.LIT_BITS}} bits. So a
stream has at most {{ch04.width.1000.m}} bytes, and {{ch04.width.1000.w}} bits are enough. A page with 4096 literals needs {{ch04.width.4096.w}}. One could often do with a bit less by looking at the real
sizes, but then the page would have to say how many bits it is, and nothing is saved.

**The streams.** The literals are dealt like cards. Stream 0 has the literals 0, 8, 16 and so on, stream 1 has 1, 9, 17. Each
stream is a string of codes, all from the same table, and it ends at a full byte. The bits after its last code must be 0, for the same reason as at the
[end of a page](#ch-format--end): this is how damage is found.

That there are 8 tables and 8 streams has no deeper reason. The streams could be 4 and the tables still 8.

<span class="anchor" id="ch-format3"></span>

## Literals as deltas {#ch-format--deltas}

Some literals look random and are not. Think of an array of pointers to objects of 16 bytes. Each pointer is 16 more than the one before. The upper 7 bytes are the same and become
a match. The lowest byte is different every time, so it is a literal:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 218" role="img" aria-label="Five pointers of 8 bytes, lowest byte first: 20, 30, 40, 50, 60. The upper 7 bytes are a match. The lowest bytes are literals, and XORed with the byte 8 before they are 10, 70, 10, 30." font-size="12">
  <g font-size="11"><text x="20" y="24">the page, 8 bytes per row</text><text x="420" y="24">the literal</text><text x="540" y="24">stored as its delta</text></g>
  <rect x="20" y="36" width="44" height="26" class="fill-acc" fill-opacity="0.35" stroke="currentColor"/><rect x="64" y="36" width="308" height="26" class="fill-sheet" stroke="currentColor"/>
  <text x="42" y="54" text-anchor="middle" font-weight="700">20</text><text x="80" y="54" font-size="11">the same 7 bytes as before: a match</text>
  <rect x="20" y="68" width="44" height="26" class="fill-acc" fill-opacity="0.35" stroke="currentColor"/><rect x="64" y="68" width="308" height="26" class="fill-sheet" stroke="currentColor"/>
  <text x="42" y="86" text-anchor="middle" font-weight="700">30</text><text x="80" y="86" font-size="11">the same 7 bytes as before: a match</text>
  <text x="440" y="86">30</text><g class="acc"><text x="540" y="86" font-weight="700">30 ^ 20 = 10</text></g>
  <rect x="20" y="100" width="44" height="26" class="fill-acc" fill-opacity="0.35" stroke="currentColor"/><rect x="64" y="100" width="308" height="26" class="fill-sheet" stroke="currentColor"/>
  <text x="42" y="118" text-anchor="middle" font-weight="700">40</text><text x="80" y="118" font-size="11">the same 7 bytes as before: a match</text>
  <text x="440" y="118">40</text><g class="acc"><text x="540" y="118" font-weight="700">40 ^ 30 = 70</text></g>
  <rect x="20" y="132" width="44" height="26" class="fill-acc" fill-opacity="0.35" stroke="currentColor"/><rect x="64" y="132" width="308" height="26" class="fill-sheet" stroke="currentColor"/>
  <text x="42" y="150" text-anchor="middle" font-weight="700">50</text><text x="80" y="150" font-size="11">the same 7 bytes as before: a match</text>
  <text x="440" y="150">50</text><g class="acc"><text x="540" y="150" font-weight="700">50 ^ 40 = 10</text></g>
  <rect x="20" y="164" width="44" height="26" class="fill-acc" fill-opacity="0.35" stroke="currentColor"/><rect x="64" y="164" width="308" height="26" class="fill-sheet" stroke="currentColor"/>
  <text x="42" y="182" text-anchor="middle" font-weight="700">60</text><text x="80" y="182" font-size="11">the same 7 bytes as before: a match</text>
  <text x="440" y="182">60</text><g class="acc"><text x="540" y="182" font-weight="700">60 ^ 50 = 30</text></g>
  <text x="420" y="210" font-size="11">all different</text><text x="540" y="210" font-size="11" class="acc">only a few values</text>
</svg>
</div>
<figcaption>Pointers from the middle of an array, bytes in hex, lowest byte first. Each literal is XORed with the byte 8 before it.</figcaption>
</figure>

A Huffman code cannot do anything with 30, 40, 50, 60, as each comes up about as often as the others. But when each literal is XORed with the byte 8 places before it, the
bits that both have in common become 0. Only a few values are left, and half of them are `10`. Counters, sizes, addresses: memory is full of fields that differ only a
little from their neighbour. The result is called a **delta**, and it is the delta that gets a code.

The decoder reverses it when it writes the literal into the page: it XORs it with the same byte, which is already there. The question is only how far back that byte is. There are two
answers, and the decoder knows which one without being told:

| the last offset | distance | because |
| --- | ---: | --- |
| a multiple of 8, e.g. 24 | the same, {{delta.dist.24}} | the page has records of that size, and the same field of the record before is the best guess |
| anything else, e.g. 1, 4 or 12 | {{delta.dist.4}} | most fields are 8 bytes, or 4 or 2 |
@assert delta.dist["1"] == delta.dist["4"] == delta.dist["12"] == 8 and delta.dist["24"] == 24

The first one is the more interesting. The match that ended just before the literal copied from there, and the byte that it would have copied next is exactly the one
24 before. So the best guess for the literal is known, and it was wrong, or the match would have been longer. But often it was only a little wrong.

Nothing closer than 8 is used, because the decoder undoes 8 bytes at once, and for that the 8 bytes before have to be finished ([how](#ch-decode--deltas)). And at the
start of a page there is nothing to look back to. So when a sequence starts in the first {{delta.from}} bytes of a page, its first {{delta.plain}} literals are stored as they are.

::: why Why XOR, and not a difference
A difference is better for everything that counts. From `0x0f` to `0x10` it is 1, while the XOR is `0x1f`, as the carry flips 5 bits. But a CPU has no instruction that
subtracts 8 separate bytes without vector registers. It can be done, with several instructions that keep the carries apart, while XOR has no carries and does all 8 bytes in one. On the pages
of a phone XOR keeps nearly all of what differences saved, and it is faster on both sides
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).
:::

Two made-up pages show how different the gain is:

| page | raw literals | coded | coded as deltas | different values, before and after |
| --- | ---: | ---: | ---: | ---: |
| [512 pointers](#ch-matcher--back), each 16 more than the last | {{delta.ptr.raw_len}} bytes | {{delta.ptr.plain_len}} | {{delta.ptr.len}} | {{delta.ptr.distinct.plain}}, {{delta.ptr.distinct.deltas}} |
| 1024 counters of 4 bytes, each a small random step more than the last | {{delta.ctr.raw_len|grp}} bytes | {{delta.ctr.plain_len|grp}} | {{delta.ctr.len|grp}} | {{delta.ctr.distinct.plain}}, {{delta.ctr.distinct.deltas}} |
@assert delta.ptr.plain[24:38] == "20 30 40 50 60" and delta.ptr.deltas[24:38] == "20 10 70 10 30" and delta.ptr.seq[1].dist == 8 and delta.ptr.top.deltas[0].byte == "10"

A text has nothing to gain from deltas, they would only spread its letters over more values. So it is a choice, one bit in the header for the whole page. The
compressor prices the sample both ways and takes the deltas when they save more than {{delta.saves}} bytes, since undoing them takes a bit of time.

## When the literals stay as they are {#ch-format--raw2}

A page with coded literals takes longer to read, also when it has only a few of them. The table has to be loaded, and the literals make a detour through a
buffer. So coding must save a minimum: $\frac{1}{16}$ of the literals plus {{ch11.coded_min}} bytes. If not, the compressor writes the
literals raw. This minimum was not calculated but measured ([the rule](#ch-literals-enc--rule)).

## A page of text, byte by byte {#ch-format--text}

As an example, take 4096 bytes of made-up words: 2 to 9 letters each, picked at random from the 12 letters `etaoinshrdlu`, with
spaces between them. There is little to match in random words, so nearly everything is literals. With plain literals this page takes {{ch04.text.raw|grp}} bytes, with coded ones
{{ch04.text.len|grp}}. It starts with

```text
{{ch04.text.hdr}}  {{ch04.text.t_hex}}  {{ch04.text.sizes_hex}}
```

- **The count** is `{{ch04.text.h}}`. The top bit says coded, the rest is {{ch04.text.n}} literals, {{ch04.text.per_stream}} per stream.
- **`t`** is {{ch04.text.t}}: table {{ch04.text.set}}, no deltas.
- **The sizes** have {{ch04.text.w}} bits each, because of the number of literals. They are {{ch04.text.s.0}}, {{ch04.text.s.1}}, {{ch04.text.s.2}}, {{ch04.text.s.3}}, {{ch04.text.s.4}},
  {{ch04.text.s.5}}, {{ch04.text.s.6}} and {{ch04.text.s.7}} bytes. They are nearly equal, because dealing the literals like cards spreads
  everything evenly.
- **The streams** start at byte {{ch04.text.streams_at}}. Behind them, the last {{ch04.text.b_bytes}} bytes are the sequences.
@assert ch04.text.best == ch04.text.set and ch04.text.set < 8 and ch04.text.t_bit[3] == 0

A literal takes {{ch04.text.bits_per_lit}} bits here, instead of 8. For 12 letters and a space, a perfect code would need less than 4. That is what
one gives up with a table made for all kinds of text.

What makes a page with coded literals invalid is again a short list: a `t` with one of the upper 4 bits set, a page shorter than {{ch06.LIT_BLOCK_MIN}} bytes, sizes that go past the
end of the page, and a stream that does not end exactly in its last byte.

How the compressor picks the table and writes 8 streams at once is in [`seqlz_code_literals()`](#ch-literals-enc), and how they are read in
[`seqlz_decode_literals()`](#ch-literals-dec).
