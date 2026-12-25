# Level 3's bytes: deltas, a table of the page's own {#ch-format3}

Level 3 has the same matches as level 2 and the same streams. What it does better are the literals, and it has two ideas for that. Some literals look random and
are not, because they are close to a byte that was there before: those are stored as **deltas**. And on a page with many
literals, a code made for exactly this page can be worth its description: that is the **own table**.

Both are optional, and both are in the header of the coded literals. The compressor decides for each page. The sequences do not change at all.

## Literals as deltas {#ch-format--deltas}

Think of an array of pointers to objects of 16 bytes. Each pointer is 16 more than the one before. The upper 7 bytes are the same and become
a match. The lowest byte is different every time, so it is a literal:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 190" role="img" aria-label="Four pointers of 8 bytes, lowest byte first: 10, 20, 30, 40. The upper 7 bytes are a match. The lowest bytes are literals, and as deltas to the byte 8 before they are all 10." font-size="12">
  <g font-size="11"><text x="20" y="24">the page, 8 bytes per row</text><text x="420" y="24">the literal</text><text x="560" y="24">its delta</text></g>
  <g stroke="currentColor" fill="none">
    <rect x="20" y="36" width="44" height="26" class="fill-acc" fill-opacity="0.35"/><rect x="64" y="36" width="308" height="26" class="fill-sheet"/>
    <rect x="20" y="68" width="44" height="26" class="fill-acc" fill-opacity="0.35"/><rect x="64" y="68" width="308" height="26" class="fill-sheet"/>
    <rect x="20" y="100" width="44" height="26" class="fill-acc" fill-opacity="0.35"/><rect x="64" y="100" width="308" height="26" class="fill-sheet"/>
    <rect x="20" y="132" width="44" height="26" class="fill-acc" fill-opacity="0.35"/><rect x="64" y="132" width="308" height="26" class="fill-sheet"/>
  </g>
  <g text-anchor="middle" font-weight="700"><text x="42" y="54">10</text><text x="42" y="86">20</text><text x="42" y="118">30</text><text x="42" y="150">40</text></g>
  <g font-size="11"><text x="80" y="54">7 more bytes, new</text><text x="80" y="86">the same 7 bytes: a match</text><text x="80" y="118">the same 7 bytes: a match</text><text x="80" y="150">the same 7 bytes: a match</text></g>
  <g><text x="440" y="86">20</text><text x="440" y="118">30</text><text x="440" y="150">40</text></g>
  <g class="acc" font-weight="700"><text x="560" y="86">20 - 10 = 10</text><text x="560" y="118">30 - 20 = 10</text><text x="560" y="150">40 - 30 = 10</text></g>
  <text x="420" y="180" font-size="11">all different</text><text x="560" y="180" font-size="11" class="acc">all the same</text>
</svg>
</div>
<figcaption>Bytes in hex, lowest byte first. As they are, the literals have nothing in common. As differences to the byte 8 before, there is only one value.</figcaption>
</figure>

A Huffman code cannot do anything with 10, 20, 30, 40, as each comes up once. But if the literal is stored as the difference to the byte 8 places
before it, all of them are 10, and the code gets very short. Counters, sizes, addresses: memory is full of fields that differ only a
little from their neighbour.

The decoder reverses it when it writes the literal: it adds the byte that is $x$ places before, modulo 256. That byte is already there. The question is only which $x$. One
byte in the header says it for the whole page, and there are 3 choices:

| value | distance $x$ | for |
| --- | --- | --- |
| 1 | 4 | 32-bit fields |
| 2 | 8 | 64-bit fields and pointers |
| 3 | the last offset, or the smallest multiple of it that is at least 4 | records of any size |

The third one is the most interesting. If the matches come from 24 bytes back, then the page most likely has records of 24 bytes, and a literal is most
similar to the byte 24 before. The match that ended just before the literal copied from there, and the byte that it would have copied next is exactly that
one. So the best guess for the byte is known, and it was wrong, or the match would have been longer. But often it was only a little wrong.

The distance is at least 4 for a practical reason. The decoder wants to add 4 bytes at once, and that works only when the 4 bytes before are
finished.

Only literals in the first $x$ bytes of the page have nothing before them, and are stored as they are.

::: why Why a difference and not an XOR
XOR is the first idea for "what has changed", and it was also the first version. But it does badly with counting. From `0x0f` to
`0x10` is a difference of 1, while the XOR is `0x1f`, as the carry flips 5 bits. Differences of small steps are small, XORs are not.
:::

In a real page it looks like this. [The page of 512 pointers](#ch-matcher--back) at level 3 starts with `{{delta.ptr.l3.head}}`. The third byte is `t`, and its top bit says that there are deltas. The byte after it is
{{delta.ptr.l3.dt}}, a distance of 8. Its first literals are `{{delta.ptr.plain}}`, and they are stored as `{{delta.ptr.deltas}}`.
@assert delta.ptr.l3.w == 6 and delta.ptr.l3.dt == ch06.DELTA_8 and delta.ptr.rec[0].pos == 0 and delta.ptr.rec[1].ll == 1 and delta.ptr.rec[1].pos == 16 and delta.ptr.plain[:2] == "10" and delta.ptr.plain[24:26] == "20" and delta.ptr.deltas[24:26] == "10" and delta.ptr.plain[:23] == delta.ptr.deltas[:23] and delta.ptr.fast.before[:2] == "10" and delta.ptr.fast.ref[:2] == "20" and delta.ptr.fast.after[:2] == "30"

## A literal table of the page's own {#ch-format--own}

[Chapter 2](#ch-compression--formats) said that a page is too small to describe its own codes. That is true for the average page. It is not true for a page that
has 3000 literals and is unlike anything in the training. There, 80 bytes of description can save 200.

So level 3 may do it for the literals, and only for them. The tokens stay with the fixed table. Table number 8 in `t` says that the page brings its own, and the description stands
right behind the stream sizes.

### Describing a table in few bits

What has to be described are 256 code lengths, one for each byte value. The codes follow from them [as always](#ch-compression--canonical-codes). As
plain numbers of 4 bits that would be 128 bytes. The description gets it down to about half a byte for each byte value that has a code, and it does so with the same means as the rest of
the format: a small fixed Huffman code, called `OWN`. It walks through the byte values from 0 to 255, and each symbol says one of two things:

- **"The next byte value has a code of $l$ bits"**, for $l$ from 1 to 10.
- **"The next so many byte values have no code"**, a run. A text page e.g. has none of the control characters, and no byte above 127.

The lengths come up most, and most of them are 7 to 10, so these get codes of 2 and 3 bits.
@assert own.len[8] == own.len[9] == 2 and own.len[6] == own.len[7] == 3 and own.symbols == 19

A run can have any length up to 255. It is sent like the [long lengths](#ch-format--length-values) of the bitstream: the symbol says how many bits the number has, and the bits
below the top one follow. E.g. a run of 5, `101` in binary, is the symbol for "3 bits" and then `01`.

::: why Not a new idea
Sending a number as its width and then its bits is the
[Elias gamma code](https://en.wikipedia.org/wiki/Elias_gamma_coding). That one writes the width with as many zeros. Here the width is
a symbol of the Huffman code, together with the code lengths. So one symbol says both that this is a run and how wide it is, and nothing has to
be spent on telling the two apart.
:::

### The end needs no mark

How does the decoder know that the list is over? From the [complete code](#ch-compression--complete). Each length $l$ takes
$2^{-l}$ of the space of all codes. When the sum reaches exactly 1, there is no space for another code. So the table must be complete, and all byte values after
this one have no code. It is the same thought as at [the end of a page](#ch-format--end): what can be known is not sent.

It is also a check. If the sum goes over 1, or the byte values run past 255, the page is damaged.

### The text page with its own table

The page of random words from [level 2](#ch-format--text) uses 12 letters and the space. With a table of its own it takes {{own.text.len}} bytes instead of {{ch04.text.len}}. Its description
is only {{own.text.dbytes}} bytes:

@anim owndesc wide The {{own.text.dbytes}} bytes, one symbol of `OWN` per step. The byte values get their lengths or a run skips them, and the lengths fill the code space until the code is complete. Then the canonical codes. From the real compressor at level 3.
@assert own.text.rows == 20 and own.text.last_row == 19 and own.text.d[19].space == 1024 and own.text.d[18].space < 1024 and own.text.with_code == 13

The space, `l` and `u` get 3 bits, the other letters 4. A literal takes {{own.enc.bits_per_lit}} bits now, where the best fixed table needed {{own.enc.set_bits_per_lit}}.
@assert own.text.clen["20"] == own.text.clen["6c"] == own.text.clen["75"] == 3 and own.text.b_bytes == ch04.text.b_bytes

This page is an ideal case. A real page with a table of its own mostly has a description of 40 to 100
bytes.

### What it costs to read

The decoder cannot use the lengths directly. It needs a decode table with 1024 entries, and it has to build it for this one page and throw it away after. That takes time, and it is the reason why
not every page of level 3 gets a table. The compressor asks for a minimum number of literals and a minimum saving ([which pages](#ch-literals-enc--own)). How the table is built quickly, without looking at any entry twice, is in
[`read_own_table()`](#ch-literals-dec--own).

A description can be damaged as well, so it can run past the end of the compressed page. The decoder reads zeros there. Zeros are a valid symbol, a
length. So the list still fills up the space and ends, and the check afterwards sees that it was too long.
