# The format on one page {#ch-format}

A format is an agreement between two programs that want different things. The compressor wants to write as few bits as
possible, in one go, without knowing in advance how the page will continue. The decompressor wants to find everything with one look, copy in large
pieces, and never be surprised. This chapter is about the bytes that both agreed on.

It has the page as level 1 writes it. Levels 2 and 3 change only how the literals are stored, and
[Part III](#ch-format2) and [Part IV](#ch-format3) add that. If you want every rule in its exact form, the specification is
[`docs/format.md`](https://github.com/martinus/seqlz/blob/main/docs/format.md). It is complete enough that two decoders were written
from it alone, without a look at the code.

## A count, the literals, the bits {#ch-format--layout}

A compressed page has three parts:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 150" role="img" aria-label="The layout of a page at level 1: 2 bytes with the number of literals, then all literals of the page, then the bitstream with one token per sequence" font-size="12">
  <rect x="20" y="20" width="90" height="38" class="fill-sheet" stroke="currentColor"/>
  <text x="65" y="43" text-anchor="middle">n, 2 bytes</text>
  <rect x="110" y="20" width="350" height="38" class="fill-paper" stroke="currentColor"/>
  <text x="285" y="43" text-anchor="middle">all n literals of the page, one after the other</text>
  <rect x="460" y="20" width="240" height="38" class="fill-acc" stroke="currentColor" fill-opacity="0.35"/>
  <text x="580" y="43" text-anchor="middle">the bitstream: the sequences</text>
  <g font-size="11">
    <text x="20" y="84">how many literals:</text><text x="20" y="99">tells where the bits</text><text x="20" y="114">start</text>
    <text x="180" y="84">bytes, read from the front:</text><text x="180" y="99">copied 16 at a time,</text><text x="180" y="114">straight from here</text>
    <text x="460" y="84">bits, read from the front:</text><text x="460" y="99">for each sequence a token,</text><text x="460" y="114">offset bits, and rarely a long length</text>
  </g>
</svg>
</div>
<figcaption>A page at level 1. The literals of all sequences are together, and so is everything that is not a literal.</figcaption>
</figure>

`lz4` does it differently. There the literals of a sequence stand right behind its token, so the decoder reads a token, some
literals, an offset, the next token. That is natural when everything is a byte. But seqlz's tokens are bits, and mixing bits and
bytes would mean that either the literals are at odd bit positions, where they cannot be copied, or bits are wasted before each run of them.

Separating the two solves this, and it gives more:

- **The decoder copies literals from where they are.** No work memory is needed, and copying 16 bytes at a time is fine, as behind the literals of this
  sequence come those of the next.
- **Two independent readers.** One pointer walks through the literals and one through the bits, and neither has to wait
  for the other.
- **Levels 2 and 3 can replace the literals** and leave the rest as it is. The decoder first turns their literals into plain bytes in a buffer, and
  then runs the very same loop over the sequences.

The price is on the side of the compressor. It finds literals and sequences at the same time, but the bits belong behind the last literal, and it does
not know yet where that will be. How it gets around that is in [the encoder](#ch-encoder--layout).

The count comes first because the decoder needs it to find the bitstream. It is a 16-bit number, little endian. A page has at most 4096 literals, so the top bit is
free, and it says that the literals are coded, which is what level 2 does. The length of the whole thing is not stored. zram knows
it anyway.

## A page to look at {#ch-format--example2}

The rest of the chapter explains the bitstream, and it is easier with an example. This is a page made up for the purpose:

```text
bytes 0 to 11:   abcdefghijkl
bytes 12 to 15:  llll
bytes 16 to 17:  xy
bytes 18 to 24:  cdefghi       the same 7 bytes as at 2 to 8, 16 bytes back
bytes 25 to 4095: z, 4071 times
```

seqlz writes it in {{second.len}} bytes. The first 2 are the count, {{second.lits}}. Then come the {{second.lits}} literals, `{{ch04.second.litstr}}`. And
the last {{second.b.bytes}} bytes are the bits, with these three sequences in them:
@assert second.coded.len == second.len and second.seqs == 4 and second.escapes == 0

| sequence | literals | match |
| --- | --- | --- |
| 1 | `abcdefghijkl` | {{ch04.second.s.0.ml}} bytes from {{ch04.second.s.0.off}} back: `llll` |
| 2 | `xy` | {{ch04.second.s.1.ml}} bytes from {{ch04.second.s.1.off}} back: `cdefghi` |
| 3 | `z` | {{ch04.second.s.2.ml}} bytes from {{ch04.second.s.2.off}} back: all other `z` |

## The token: one symbol says it all {#ch-format--token}

Each sequence starts with its **token**. It holds the literal length `ll`, the match length `ml`, and the **offset class**, which says what kind of offset
follows. All three are packed into one number, and this number is what gets a Huffman code:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 134" role="img" aria-label="Token 2098 in binary, 100 00011 0010: offset class 4, ml minus 4 equal to 3, ll equal to 2" font-size="12">
  <text x="158.0" y="30" text-anchor="middle" class="mut">11</text>
  <text x="194.0" y="30" text-anchor="middle" class="mut">10</text>
  <text x="230.0" y="30" text-anchor="middle" class="mut">9</text>
  <text x="266.0" y="30" text-anchor="middle" class="mut">8</text>
  <text x="302.0" y="30" text-anchor="middle" class="mut">7</text>
  <text x="338.0" y="30" text-anchor="middle" class="mut">6</text>
  <text x="374.0" y="30" text-anchor="middle" class="mut">5</text>
  <text x="410.0" y="30" text-anchor="middle" class="mut">4</text>
  <text x="446.0" y="30" text-anchor="middle" class="mut">3</text>
  <text x="482.0" y="30" text-anchor="middle" class="mut">2</text>
  <text x="518.0" y="30" text-anchor="middle" class="mut">1</text>
  <text x="554.0" y="30" text-anchor="middle" class="mut">0</text>
  <rect x="140" y="40" width="36" height="30" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/>
  <text x="158.0" y="60" text-anchor="middle" font-weight="bold">1</text>
  <rect x="176" y="40" width="36" height="30" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/>
  <text x="194.0" y="60" text-anchor="middle" font-weight="bold">0</text>
  <rect x="212" y="40" width="36" height="30" class="fill-acc" stroke="currentColor" fill-opacity="0.3"/>
  <text x="230.0" y="60" text-anchor="middle" font-weight="bold">0</text>
  <g class="acc"><path d="M143 78 V84 H245 V78" fill="none" stroke="currentColor" stroke-width="1.5"/>
  <text x="194.0" y="102" text-anchor="middle" font-weight="bold">class = 4</text></g>
  <text x="194.0" y="119" text-anchor="middle">token &gt;&gt; 9</text>
  <rect x="248" y="40" width="36" height="30" class="fill-mark" stroke="currentColor" fill-opacity="0.3"/>
  <text x="266.0" y="60" text-anchor="middle" font-weight="bold">0</text>
  <rect x="284" y="40" width="36" height="30" class="fill-mark" stroke="currentColor" fill-opacity="0.3"/>
  <text x="302.0" y="60" text-anchor="middle" font-weight="bold">0</text>
  <rect x="320" y="40" width="36" height="30" class="fill-mark" stroke="currentColor" fill-opacity="0.3"/>
  <text x="338.0" y="60" text-anchor="middle" font-weight="bold">0</text>
  <rect x="356" y="40" width="36" height="30" class="fill-mark" stroke="currentColor" fill-opacity="0.3"/>
  <text x="374.0" y="60" text-anchor="middle" font-weight="bold">1</text>
  <rect x="392" y="40" width="36" height="30" class="fill-mark" stroke="currentColor" fill-opacity="0.3"/>
  <text x="410.0" y="60" text-anchor="middle" font-weight="bold">1</text>
  <g class="mark"><path d="M251 78 V84 H425 V78" fill="none" stroke="currentColor" stroke-width="1.5"/>
  <text x="338.0" y="102" text-anchor="middle" font-weight="bold">ml - 4 = 3</text></g>
  <text x="338.0" y="119" text-anchor="middle">(token &gt;&gt; 4) &amp; 31</text>
  <rect x="428" y="40" width="36" height="30" class="fill-sheet" stroke="currentColor"/>
  <text x="446.0" y="60" text-anchor="middle" font-weight="bold">0</text>
  <rect x="464" y="40" width="36" height="30" class="fill-sheet" stroke="currentColor"/>
  <text x="482.0" y="60" text-anchor="middle" font-weight="bold">0</text>
  <rect x="500" y="40" width="36" height="30" class="fill-sheet" stroke="currentColor"/>
  <text x="518.0" y="60" text-anchor="middle" font-weight="bold">1</text>
  <rect x="536" y="40" width="36" height="30" class="fill-sheet" stroke="currentColor"/>
  <text x="554.0" y="60" text-anchor="middle" font-weight="bold">0</text>
  <g><path d="M431 78 V84 H569 V78" fill="none" stroke="currentColor" stroke-width="1.5"/>
  <text x="500.0" y="102" text-anchor="middle" font-weight="bold">ll = 2</text></g>
  <text x="500.0" y="119" text-anchor="middle">token &amp; 15</text>
  <text x="124" y="60" text-anchor="end">2098 =</text>
</svg>
</div>
<figcaption>Token 2098 as 12 bits: the class in the top 3, <code>ml - 4</code> in the middle 5, <code>ll</code> in the low 4.</figcaption>
</figure>

This is token 2098, the second sequence of the example: 2 literals, 7 bytes of match, and an offset that is a small multiple of 8. As a plain
number it would take 12 bits. Its code has {{tok.len.2098}}, because this is what memory looks like.

Why one number, when three separate codes would be simpler? Because the three are not independent. When one literal comes before a
match of 7 bytes, this is most likely an array of pointers, and then the offset is most likely 8. A code
for the combination knows that. And as we saw in [chapter 3](#ch-cpu--chains), the time between one sequence and the
next is the time of the lookups between them, so one lookup is better than three.

The shortest codes show what the training pages were full of:

| token | `ll` | `ml` | offset | code | what it is |
| --- | --- | --- | --- | --- | --- |
| 49 | 1 | 7 | as before | {{tok.len.49}} bits | the next pointer in an array, when only its lowest byte differs |
| 2097 | 1 | 7 | multiple of 8 | {{tok.len.2097}} bits | the first of such an array |
| 34 | 2 | 6 | as before | {{tok.len.34}} bits | a pointer whose lowest two bytes differ |
@assert F("ch04.syms.4") == [49, 2097, 3072] and tok.len[34] == tok.len[49] + 1 and tok.codes_of[1] + tok.codes_of[2] + tok.codes_of[3] == 0

An 8-byte pointer in {{tok.len.49}} bits plus one literal, that is most of what level 1 is about.

### The limits: 15 literals, 31 for the match

The token has 4 bits for `ll` and 5 bits for `ml - 4`, since a match has at least 4 bytes. Both have a last value that
means "or more". So up to 14 literals and a match of up to 34 bytes fit into the token alone, and longer ones have the rest
behind it, as a [length value](#ch-format--length-values).

One more bit for `ml` would make longer matches fit and the number of tokens twice as large, and then each token is seen half as often in the training
and more of them are too rare for a code. With 5 bits, one match in 12 needs a length value. With 4 it would be more
than twice as many.

### The escape: rare tokens have no code

There are {{const.TOKEN_SYMBOLS}} tokens, but codes of at most {{ch06.TOKEN_BITS}} bits have room for 2048 at the very most. So only the
{{ch04.tok_coded}} most frequent ones have a code. All others share the **escape**: a code of {{tok.len.3072}} bits, and then the number of the token in 12 plain bits.

It looks wasteful that the escape has one of the shortest codes. But all rare tokens together are frequent. This also
answers what happens with pages that look like nothing the training has seen: their tokens cost {{ch04.esc_bits}} bits instead
of a few, and they still decode.

## The offset: the class says how to read it {#ch-format--offsets}

A 4 KiB page needs 12 bits for any offset. But offsets in memory are not random. Many are the same as the one before, and most of the others are
multiples of 8, because pointers and `long`s are 8 bytes. So there are 6 classes, and each sends an offset in as few bits
as its kind needs:

| class | used for | bits that follow |
| --- | --- | ---: |
| 0 | the same offset as the match before | {{ch04.raw.0}} |
| 1 | exactly 2: arrays of 16-bit values | {{ch04.raw.1}} |
| 2 | anything up to 255 | {{ch04.raw.2}} |
| 3 | anything | {{ch04.raw.3}} |
| 4 | multiples of 8 up to 248, sent divided by 8 | {{ch04.raw.4}} |
| 5 | multiples of 8 up to 2040, sent divided by 8 | {{ch04.raw.5}} |
@assert ch04.raw[1] == 1 and ch04.raw[5] == 8

These bits are plain. They have no Huffman code, because within a class there is not much left to learn, and because the decoder can then cut them out with
one shift: once it has the token, it knows how many there are and where they end.

The **repeat offset** of class 0 costs nothing at all beyond the token. At the start of a page it is 1, so that a run of
one byte can use it right away. That is what happened with `llll` in the example. The third sequence has offset 1
too, but by then the last offset was 16, so it has to say so.

Class 1 looks odd: one bit to send an offset that is always 2. The bit is not needed. But a class with 0 bits already means "as before", and with 1
bit the decoder can treat all classes the same. If the bit is 0, the offset would be 0, and the page is invalid.

An offset can often be written in more than one class, e.g. 8 fits classes 2, 3, 4. A decoder accepts them all. The
compressor takes the one with the fewest bits ([how](#ch-header--off-class)).

::: measured The classes came from counting
The multiples of 8 were added after the project looked at which offsets real pages have. Later, a search through 29 539 other ways to cut the offsets into
classes found nothing that would be worth a change
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#offset-classes-from-a-histogram-todays-are-close-two-more-give-01-points-at-most)).
:::

## Long lengths: the size of the number first {#ch-format--length-values}

A long run of zeros has a match of hundreds or thousands of bytes. Such lengths do not repeat, so there is no point in a code for each. But their *size* is
predictable: small ones are more frequent than large ones. So a length value is sent in two parts. First comes a symbol that says how many bits the number
has, with a Huffman code. Then these bits follow, plain. Only the top bit is left out, as it is always 1.

```text
s = symbol(table)
if s < 16:  value = s                        small values have a symbol of their own
else:       b = s - 12;  value = 2^b + the next b bits
```

E.g. 100 is between 64 and 127, so $b = 6$ and the symbol is 18. The 6 bits after it are $100 - 64 = 36$. There are two tables for these symbols, one
for literal lengths and one for match lengths, and their codes have at most {{ch06.MAX_BITS}} bits.
@assert ll.symbols == ml.symbols == 24

If a sequence has both, the literal length comes first.

## How a page ends {#ch-format--end}

The page does not say how many sequences it has. The decoder finds out by itself, and the rule is a nice one. The last sequence is the one with only
literals and no match. So when the literals that are left are **exactly as many as the bytes that the page still needs**, this must
be it: a match is at least 4 bytes, and there would be no room for one. The decoder copies the literals and is done. The last
sequence needs no token, and a page of nothing but literals has no bitstream at all.

In the example it is 0 literals for 0 bytes: the match of `z` reached the end of the page.

There is a second rule for the end. The bits have to end where the bytes of the page end: fewer than 8 bits may be left over, all of them 0. This is
not needed to decode anything. It is there because zram has no checksum. When a page was damaged, the decoder reads wrong tokens, and it is very
unlikely that it then uses up exactly all literals, fills exactly 4096 bytes, and stops exactly at the last bit. So the strict end finds a good part
of the damage to the tokens, with one comparison per page and no additional byte. It is no checksum, though: a wrong literal is just a wrong byte in
the page, and nobody notices.

## The example, bit by bit {#ch-format--byte-by-byte}

These are the {{second.len}} bytes of the example, the count, the literals and the bits:

```text
{{ch04.second.hdr}}  {{ch04.second.lithex}}  {{second.b.hex}}
```

Bits are read from the top of each byte. The {{second.b.bytes}} bytes at the end say:

| bits | read as | means |
| --- | --- | --- |
| `{{ch04.second.s.0.code}}` | token {{ch04.second.s.0.tok}} | 12 literals, 4 bytes of match, class {{ch04.second.s.0.cls}}: offset as before, which is 1 at the start |
| `{{ch04.second.s.1.code}}` | token {{ch04.second.s.1.tok}} | {{ch04.second.s.1.llf}} literals, 7 bytes of match, class {{ch04.second.s.1.cls}} |
| `{{ch04.second.s.1.offbits}}` | {{ch04.second.s.1.offread}} | class {{ch04.second.s.1.cls}} is divided by 8, so the offset is {{ch04.second.s.1.off}} |
| `{{ch04.second.s.2.code}}` | token {{ch04.second.s.2.tok}} | {{ch04.second.s.2.llf}} literal, class {{ch04.second.s.2.cls}}, and a match too long for the token |
| `{{ch04.second.s.2.offbits}}` | {{ch04.second.s.2.offread}} | the offset, {{ch04.second.s.2.off}} |
| `{{ch04.second.s.2.mlcode}}` | symbol {{ch04.second.s.2.mlsym}} | the rest of the length has $b = {{ch04.second.s.2.mlb}}$ bits |
| `{{ch04.second.s.2.mlbits}}` | {{ch04.second.s.2.mlread}} | $35 + 2^{ {{ch04.second.s.2.mlb}} } + {{ch04.second.s.2.mlread}} = {{ch04.second.s.2.ml}}$ bytes of match |
| | | 0 literals left for 0 bytes of the page: the end |
| `{{ch04.second.padbits}}` | | {{second.b.pad}} bits left over, all 0: valid |
@assert ch04.second.s[0].cls == 0 and ch04.second.s[1].cls == 4 and ch04.second.s[2].cls == 2 and ch04.second.s[0].mlf < 31 and ch04.second.s[1].mlf < 31 and ch04.second.s[2].mlf == 31 and ch04.second.s[2].llf < 15 and tok.len[12] == ch06.TOKEN_BITS

The first token has the longest code there is, {{tok.len.12}} bits. 12 literals and then a match of only 4 is rare. The second one is
common, and with its offset it takes {{ch04.second.s.1.bits}} bits, where `lz4` needs 24.

## The smallest interesting page {#ch-format--example}

A page of `ab` 2048 times is 2 literals and one match, and it takes {{ab.len}} bytes: `{{ab.hex}}`. We will meet these {{ab.len}} bytes again
in the decoder. Here they are read one field after the other:

@anim abbits The {{ab.len}} bytes read as the specification reads them, one field per step, with the codes of the real tables. The page fills up below.
@assert ab.seqs == 2 and ab.escapes == 1 and ch04.ab.s[0].escaped == 1 and ch04.ab.s[0].ll == 2 and ch04.ab.s[0].mlf == 31

Its token has no code. No real page is 2 literals and then a match for the rest, so it was never seen in the training, and
it takes the escape.

::: try Decode it with the specification's decoder
Write the {{ab.len}} bytes to a file and give it to the reference decoder. It prints whether the page
is valid and the SHA-256 of the result, which is that of `ab` 2048 times:

```text
printf '{{ch04.ab.printf}}' > /tmp/ab.seqlz
python3 tools/seqlz-ref/seqlz_ref.py /tmp/ab.seqlz
/tmp/ab.seqlz valid 2c888a3809c425e853a6ac08e1c1ffd9393fe3e49419e8f71ac23ab0362617a3
python3 -c "import hashlib; print(hashlib.sha256(b'ab' * 2048).hexdigest())"
2c888a3809c425e853a6ac08e1c1ffd9393fe3e49419e8f71ac23ab0362617a3
```

Then flip any bit and run it again. Most flips make the page invalid. The same bytes go through the real
`seqlz_decompress()` one statement at a time in [the decoder's step-through](#ch-decode--example).
:::

## The whole decoder in 20 lines {#ch-format--decode}

Now we have everything, and the decoder as the specification has it is short. `n` is the number of literals and `used` how many of them were copied. `out`
is the page as far as it is written.

```text
last = 1
loop:
    if n - used == 4096 - |out|:              the last sequence
        copy the literals that are left, stop
    t = symbol(TOK)
    if t is the escape:  t = the next 12 bits
    ll = t & 15;  mlf = (t >> 4) & 31;  class = t >> 9
    x = the offset bits of this class
    off = (class == 0) ? last : x, times 2 or 8 as the class says
    if ll == 15:   ll = 15 + value(LL)
    copy ll literals
    ml = 4 + mlf
    if mlf == 31:  ml = 35 + value(ML)
    ml times:      append the byte that is off places before the end of out
    last = off
```

`seqlz_decompress()` does the same, but it looks quite different, and most of [Part II](#ch-decode) is about the reasons. It looks up 11 bits at
once and does not read them one by one. It copies 16 bytes and not one. And it looks up the next token before it copies.

## What can be wrong with a page {#ch-format--validity}

The pseudocode trusts its input. A real decoder must not. These are the ways in which a page can be wrong, and a decoder that
checks all of them is safe:

1. The literals do not fit into the compressed page, or there are more than 4096.
2. An escaped token has a number of {{const.TOKEN_SYMBOLS}} or more.
3. A sequence wants more literals than are left, or more than the page has room for.
4. A match points before the start of the page, or its offset is 0.
5. A match goes past the end of the page.
6. At the end, bits are missing, more than 7 are left, or one of them is not 0.

Coded literals add their own list ([Part III](#ch-format--coded)). There is nothing here about codes, because
[a complete code cannot be wrong](#ch-compression--complete). There is also nothing about endless input: each
sequence writes at least 4 bytes, so after {{const.MAX_SEQUENCES}} sequences the page is full, whatever the input is.

A fuzzer runs the real decoder against a second one that was written from the specification. For any input they have to agree on
whether it is valid, and on the bytes.

## What levels 2 and 3 change {#ch-format--levels}

Only the literals. When the top bit of the count is set, they are not plain bytes but Huffman codes in 8 streams, and a few more fields in
front of them say how to read them. Level 2 names one of 8 fixed tables. Level 3 can bring a table of its own, and it can store
the literals as differences to earlier bytes. In every case the compressor first finds out whether it is worth it, and if not, it writes the literals as they
are. So a page at level 3 can look exactly like one at level 1:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 400" role="img" aria-label="The three levels as steps from left to right and the five layouts on the right: seqlz-1 always writes raw literals; seqlz-2 writes a fixed table where coding saves enough, else raw literals; seqlz-3 picks a delta and a fixed table or one of the page's own and can end in any of the five layouts.">
<defs><marker id="ch-format-lv-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto"><path d="M0 0 L10 5 L0 10 z" fill="currentColor"/></marker></defs>
<text x="647" y="28" font-size="11" text-anchor="middle" font-weight="700">the layouts</text>
<rect x="580" y="40" width="135" height="40" rx="4" class="fill-paper" stroke="currentColor"/>
<text x="647.5" y="57.5" font-size="11" text-anchor="middle">raw literals</text>
<text x="647.5" y="70.5" font-size="11" text-anchor="middle">no t</text>
<rect x="580" y="130" width="135" height="40" rx="4" class="fill-paper" stroke="currentColor"/>
<text x="647.5" y="147.5" font-size="11" text-anchor="middle">fixed table</text>
<text x="647.5" y="160.5" font-size="11" text-anchor="middle">t: 0 to 7</text>
<rect x="580" y="190" width="135" height="40" rx="4" class="fill-paper" stroke="currentColor"/>
<text x="647.5" y="207.5" font-size="11" text-anchor="middle">fixed table, deltas</text>
<text x="647.5" y="220.5" font-size="11" text-anchor="middle">t: 0 to 7, dt</text>
<rect x="580" y="250" width="135" height="40" rx="4" class="fill-paper" stroke="currentColor"/>
<text x="647.5" y="267.5" font-size="11" text-anchor="middle">own table</text>
<text x="647.5" y="280.5" font-size="11" text-anchor="middle">t: 8, own</text>
<rect x="580" y="310" width="135" height="40" rx="4" class="fill-paper" stroke="currentColor"/>
<text x="647.5" y="327.5" font-size="11" text-anchor="middle">own table, deltas</text>
<text x="647.5" y="340.5" font-size="11" text-anchor="middle">t: 8, dt, own</text>
<g class="acc"><text x="10" y="64" font-size="12" font-weight="700">seqlz-1</text></g>
<rect x="80" y="42" width="120" height="36" rx="4" class="fill-sheet" stroke="currentColor"/>
<text x="140.0" y="64.0" font-size="11" text-anchor="middle">greedy matcher</text>
<path d="M200 60 L578 60" fill="none" stroke="currentColor" stroke-width="1.2" marker-end="url(#ch-format-lv-arrow)"/>
<g class="acc"><text x="10" y="154" font-size="12" font-weight="700">seqlz-2</text></g>
<rect x="80" y="132" width="120" height="36" rx="4" class="fill-sheet" stroke="currentColor"/>
<text x="140.0" y="154.0" font-size="11" text-anchor="middle">greedy matcher</text>
<rect x="215" y="132" width="130" height="36" rx="4" class="fill-sheet" stroke="currentColor"/>
<text x="280.0" y="147.5" font-size="11" text-anchor="middle">cheapest of 8 fixed</text>
<text x="280.0" y="160.5" font-size="11" text-anchor="middle">tables, by a sample</text>
<rect x="360" y="125" width="120" height="50" rx="4" class="fill-paper" stroke="currentColor" stroke-dasharray="4 3"/>
<text x="420.0" y="141.0" font-size="11" text-anchor="middle">coded if it</text>
<text x="420.0" y="154.0" font-size="11" text-anchor="middle">saves 1/16 and</text>
<text x="420.0" y="167.0" font-size="11" text-anchor="middle">{{ch11.coded_min}} bytes</text>
<path d="M200 150 L213 150" fill="none" stroke="currentColor" stroke-width="1.2" marker-end="url(#ch-format-lv-arrow)"/>
<path d="M345 150 L358 150" fill="none" stroke="currentColor" stroke-width="1.2" marker-end="url(#ch-format-lv-arrow)"/>
<path d="M480 150 L578 150" fill="none" stroke="currentColor" stroke-width="1.2" marker-end="url(#ch-format-lv-arrow)"/>
<path d="M420 125 L420 72 L578 72" fill="none" stroke="currentColor" stroke-width="1.2" stroke-dasharray="4 3" marker-end="url(#ch-format-lv-arrow)"/>
<text x="426" y="104" font-size="10" text-anchor="start" class="mut">else</text>
<g class="acc"><text x="10" y="274" font-size="12" font-weight="700">seqlz-3</text></g>
<rect x="80" y="248" width="100" height="44" rx="4" class="fill-sheet" stroke="currentColor"/>
<text x="130.0" y="274.0" font-size="11" text-anchor="middle">greedy matcher</text>
<rect x="192" y="248" width="100" height="44" rx="4" class="fill-sheet" stroke="currentColor"/>
<text x="242.0" y="267.5" font-size="11" text-anchor="middle">delta: none</text>
<text x="242.0" y="280.5" font-size="11" text-anchor="middle">or one of 3</text>
<rect x="304" y="242" width="120" height="56" rx="4" class="fill-sheet" stroke="currentColor"/>
<text x="364.0" y="261.0" font-size="11" text-anchor="middle">cheapest fixed</text>
<text x="364.0" y="274.0" font-size="11" text-anchor="middle">table, or the</text>
<text x="364.0" y="287.0" font-size="11" text-anchor="middle">page's own</text>
<rect x="436" y="245" width="112" height="50" rx="4" class="fill-paper" stroke="currentColor" stroke-dasharray="4 3"/>
<text x="492.0" y="261.0" font-size="11" text-anchor="middle">coded if it</text>
<text x="492.0" y="274.0" font-size="11" text-anchor="middle">saves 1/16 and</text>
<text x="492.0" y="287.0" font-size="11" text-anchor="middle">{{ch11.coded_min_own}} bytes</text>
<path d="M180 270 L190 270" fill="none" stroke="currentColor" stroke-width="1.2" marker-end="url(#ch-format-lv-arrow)"/>
<path d="M292 270 L302 270" fill="none" stroke="currentColor" stroke-width="1.2" marker-end="url(#ch-format-lv-arrow)"/>
<path d="M424 270 L434 270" fill="none" stroke="currentColor" stroke-width="1.2" marker-end="url(#ch-format-lv-arrow)"/>
<path d="M548 270 L578 158" fill="none" stroke="currentColor" stroke-width="1.2" marker-end="url(#ch-format-lv-arrow)"/>
<path d="M548 270 L578 210" fill="none" stroke="currentColor" stroke-width="1.2" marker-end="url(#ch-format-lv-arrow)"/>
<path d="M548 270 L578 270" fill="none" stroke="currentColor" stroke-width="1.2" marker-end="url(#ch-format-lv-arrow)"/>
<path d="M548 270 L578 330" fill="none" stroke="currentColor" stroke-width="1.2" marker-end="url(#ch-format-lv-arrow)"/>
<path d="M500 245 L500 72" fill="none" stroke="currentColor" stroke-width="1.2" stroke-dasharray="4 3"/>
<text x="494" y="204" font-size="10" text-anchor="end" class="mut">else, the</text>
<text x="494" y="216" font-size="10" text-anchor="end" class="mut">literals as</text>
<text x="494" y="228" font-size="10" text-anchor="end" class="mut">they are</text>
<text x="80" y="372" font-size="10.5" text-anchor="start" class="mut">own table: from {{own.enc.min_lits}} to {{own.enc.max_lits}} literals, where it saves {{own.enc.saves_min}} bytes</text>
<text x="80" y="388" font-size="10.5" text-anchor="start" class="mut">delta: where a sample says that it saves about {{delta.saves_bytes}} bytes</text>
</svg>
</div>
<figcaption>The steps of each level, left to right, and the layouts they end in; the dashed boxes are
the rule of <a href="#ch-literals-enc--rule"><code>lit_stays_raw()</code></a> on whether the coded literals save enough.</figcaption>
</figure>

The decoder does not know levels. It looks at the first 3 bytes and has everything it needs.

## Why the page has no version {#ch-format--version}

There is no version number in the page, nothing that marks it as seqlz, not even the page size. For a file format this would be a mistake. But the pages of zram live
in RAM, and they are gone when the machine restarts. The kernel that reads a page is always the one that has written it. So the format can
change with any kernel release, and nobody has to convert anything.

This is what allows seqlz to have fixed tables at all: if better ones are found, the next kernel simply has them. It would change if zram's pages
ever outlived a kernel, e.g. across a `kexec`. A few values in the header are still unused and are rejected today, so there is room to tell a new format apart.

## The tables are part of the format {#ch-format--codes}

A table is a list of code lengths, one per symbol, and the codes follow from the lengths by
[the rule of chapter 2](#ch-compression--canonical-codes). There are {{ch17.tables}} of them:

| table | symbols | longest code | for |
| --- | ---: | ---: | --- |
| `TOK` | {{tok.symbols}} | {{ch06.TOKEN_BITS}} bits | the tokens and the escape |
| `LL` | {{ll.symbols}} | {{ch06.MAX_BITS}} bits | long literal lengths |
| `ML` | {{ml.symbols}} | {{ch06.MAX_BITS}} bits | long match lengths |
| literal tables 0 to 7 | 256 each | {{ch06.LIT_BITS}} bits | coded literals, from level 2 on |
| `OWN` | {{own.symbols}} | {{own.code_bits}} bits | how level 3 writes down a table of its own |
@assert ch04.longest.tok == ch06.TOKEN_BITS and ch04.longest.ll <= ch06.MAX_BITS and ch04.longest.ml <= ch06.MAX_BITS and ch04.longest.lit == ch06.LIT_BITS

### Where they come from {#ch-format--tables}

They were counted. The compressor ran over {{ch02.train_pages|grp}} real pages, from a phone and a desktop, and counted how often each symbol came up. The counts then go through
Huffman's method, with a limit on the longest code. For the 8 literal tables the pages were first sorted into 8 groups whose literals look alike, and each group
got a table.

The pages themselves are not published, as they have keys and passwords in them. The counts are in the repository. They are sums over many thousand pages, so
nothing of a single page can be found in them. Anybody can run the generator on them and gets the same tables, and CI does so for every change.

A decoder with a table that is wrong in one place would decode most pages correctly and a few to garbage. To rule that out, the specification has a hash of every table, and the reference decoder refuses to
run if one does not match.
