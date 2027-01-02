# Compression from zero: matches, literals and codes {#ch-compression}

A compressor can do two things to make data smaller. It can say "the same as before" instead of repeating
bytes. And it can write frequent things with few bits and rare things with many. Almost every fast compressor is built
from these two ideas, and what tells them apart is how far they go with the second one.

`lz4` uses only the first idea. `zstd` uses both, and works out the best codes for each input. seqlz
uses both too, but its codes are fixed. This chapter builds the two ideas up from examples that are small enough
to check by hand, and at the end it is easy to see why fixed codes are the right choice for a page.

## The same as before: literals and matches {#ch-compression--lz77}

The first idea is from Lempel and Ziv, 1977, so compressors of this kind are called **LZ77** or just LZ.
The compressor goes through the data from start to end. Where the next bytes were seen before, it writes a **match**: copy
`ml` bytes from `offset` bytes back. Where they were not, it keeps the byte as it is, a **literal**. The
result is a list of **sequences**. Each one is `ll` literals, possibly none, and then one match. Only the last
sequence has no match.

Here are 24 bytes with two records of the same shape:

```text
position  0         1         2
          012345678901234567890123
          cat=1,dog=2;cat=3,dog=4;
```

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 178" role="img" aria-label="The 24 bytes cat=1,dog=2;cat=3,dog=4; as cells: 12 literals, a match of 4 bytes from 12 back, 1 literal, a match of 5 bytes from 12 back, 2 literals.">
  <g fill="none" stroke="currentColor" stroke-width="1">
    <rect x="24" y="44" width="336" height="32" class="fill-sheet"/>
    <rect x="472" y="44" width="28" height="32" class="fill-sheet"/>
    <rect x="640" y="44" width="56" height="32" class="fill-sheet"/>
  </g>
  <g class="acc" fill="none" stroke="currentColor" stroke-width="1">
    <rect x="360" y="44" width="112" height="32" class="fill-acc" fill-opacity="0.25"/>
    <rect x="500" y="44" width="140" height="32" class="fill-acc" fill-opacity="0.25"/>
  </g>
  <g fill="none" stroke="currentColor" stroke-width="0.6">
    <path d="M52,44 V76 M80,44 V76 M108,44 V76 M136,44 V76 M164,44 V76 M192,44 V76 M220,44 V76 M248,44 V76 M276,44 V76 M304,44 V76 M332,44 V76 M388,44 V76 M416,44 V76 M444,44 V76 M528,44 V76 M556,44 V76 M584,44 V76 M612,44 V76 M668,44 V76"/>
  </g>
  <g font-size="13" text-anchor="middle">
    <text x="38" y="65">c</text><text x="66" y="65">a</text><text x="94" y="65">t</text><text x="122" y="65">=</text>
    <text x="150" y="65">1</text><text x="178" y="65">,</text><text x="206" y="65">d</text><text x="234" y="65">o</text>
    <text x="262" y="65">g</text><text x="290" y="65">=</text><text x="318" y="65">2</text><text x="346" y="65">;</text>
    <text x="374" y="65">c</text><text x="402" y="65">a</text><text x="430" y="65">t</text><text x="458" y="65">=</text>
    <text x="486" y="65">3</text><text x="514" y="65">,</text><text x="542" y="65">d</text><text x="570" y="65">o</text>
    <text x="598" y="65">g</text><text x="626" y="65">=</text><text x="654" y="65">4</text><text x="682" y="65">;</text>
  </g>
  <g class="acc" fill="none" stroke="currentColor" stroke-width="1.4">
    <path d="M416,42 C416,10 80,10 80,42"/><path d="M76,36 L80,42 L84,36"/>
    <path d="M570,78 C570,104 234,104 234,78"/><path d="M230,84 L234,78 L238,84"/>
  </g>
  <g class="acc" font-size="11" text-anchor="middle">
    <text x="248" y="15" class="halo">match: 4 bytes from 12 back</text>
    <text x="402" y="116">match: 5 bytes from 12 back</text>
  </g>
  <g fill="none" stroke="currentColor" stroke-width="1">
    <path d="M26,138 V144 H470 V138"/><path d="M474,138 V144 H638 V138"/><path d="M642,138 V144 H694 V138"/>
  </g>
  <g font-size="11" text-anchor="middle">
    <text x="248" y="162">sequence 1: ll 12, ml 4, offset 12</text>
    <text x="556" y="162">2: ll 1, ml 5, off 12</text>
    <text x="668" y="162">3: ll 2</text>
  </g>
</svg>
</div>
<figcaption>Three sequences for 24 bytes: literals are plain cells, matches are shaded, and the arrows point to where each match copies from.</figcaption>
</figure>

Decoding is almost trivial, and this is what makes LZ so fast to read. There is no searching and no decision, only
copies:

```c
memcpy(out + pos, lit, ll);
pos += ll;
lit += ll;
for (i = 0; i < ml; i++)
	out[pos + i] = out[pos + i - off];
pos += ml;
```

Look at the two matches once more. Both have offset 12, the length of a record. This is typical for memory: it is full
of arrays of structs and of 8-byte values, so when one match has offset 12, the next one often has it too. seqlz
makes use of that with the **repeat offset**: "the same offset as last time" costs nothing beyond saying so.

### Why a match has at least 4 bytes

A match is not free. Its length and its offset have to be stored, and they replace the bytes that it copies. If
a match is too short, describing it takes more than the bytes themselves. `lz4` needs at least 3 bytes for a
match, so it does not bother with matches of 3. In seqlz's format a match is cheaper, but so are its
literals. In the end it comes out at the same limit, 4 bytes. That is convenient, as 4 bytes are one load and one comparison
for the matcher.

## A match can copy what it is just writing {#ch-compression--overlap}

The offset can be smaller than the length. This looks like an error at first: a match of 10 bytes from 2
back would read 8 bytes that do not exist yet. But when you copy byte by byte from the front, they exist
by the time you need them. The match repeats the last 2 bytes over and over. That is how every LZ
format stores runs: a page of `ab` 2048 times is 2 literals and one match of 4094 bytes at offset 2.
@assert ab.lits == 2 and ab.tokens == 1

@anim overlap A match of 10 bytes at offset 1, 2 or 3, one byte per step. The byte loop copies what it wrote itself a moment before. memmove() copies the source as it was before the copy, and gets bytes that were not written yet.

For the decoder this is a problem, because it does not want to copy byte by byte. It wants to copy 8 or 16
bytes at once, and then a small offset would read bytes that are not there yet. How to get out of that is in the
[copies of the decoder](#ch-dec-basics--copies).

## Finding matches: remember one place per hash {#ch-compression--hash}

The decoder has it easy because the compressor did the work. For each position it has to find out whether the
next bytes appeared before, and it must not take long. Comparing with every earlier position would take
millions of steps per page.

So fast compressors guess. They keep a table of positions. At each position they compute a hash of the next few
bytes and look into the table at that slot. There is the place where the same hash was seen last, the
**candidate**. If the bytes there are really the same, it is a match. Then the current position goes into
the slot, for later.

@anim hash wide The three steps on a short text. This is a model, not seqlz's matcher: the table has 16 slots instead of {{ch02.HASH_SLOTS}}, the hash is seqlz's hash of 5 bytes cut to 4 bits, and there is no repeat offset. Every number is computed from the text.

There is no list of all earlier places, only the last one for each hash. Two different strings can also share a slot, and then the
newer one pushes the older one out. So the compressor misses matches now and then. It never makes a wrong one, as each candidate is
compared before it is used. This is a trade, and a very good one: each position costs one read and one
write of a small table, however the page looks like. `lz4` works the same way.

seqlz's table has {{ch02.HASH_SLOTS}} slots of 2 bytes. Together they are the 8 KiB of work memory from
[chapter 1](#ch-zram--work-memory).
@assert size.state == 2 * ch02.HASH_SLOTS == 8192 and ch02.hash.dog == ch02.hash.dog17
Its hash covers 5 bytes, though a match can have 4. That sounds wrong, but a match of
only 4 bytes at a new offset saves nearly nothing, and in the table it would push out a position that is good for a
longer one. Where a match of 4 bytes does pay is at the repeat offset, and that one needs no table: there is only one place to
look at. [The matcher](#ch-matcher--plan) is built around these two candidates.

::: try The real matcher on the example
On a page that starts with `cat=1,dog=2;cat=3,dog=4;` and is zeros after, seqlz's matcher finds the
first two sequences exactly as in the figure.
@assert (ch02.cat[0].ll, ch02.cat[0].ml, ch02.cat[0].off, ch02.cat[1].ll, ch02.cat[1].ml, ch02.cat[1].off) == (12, 4, 12, 1, 5, 12)
For the first one it is lucky. The hash of 5 bytes, `cat=3`, never appeared before. But an empty slot
holds 0, so it is a candidate too, for position 0, and there the page starts with `cat=`. Put a `#` in
front, and the match is gone: the matcher then writes {{ch02.hash.sharp.ll}} literals and finds only
`,dog=`.
@assert ch02.hash.sharp.ml == 5 and ch02.hash.sharp.n == 3 and ch02.cat.n == 4 and ch02.cat[2].ll == 3 and ch02.cat[2].off == 1 and ch02.cat[3].ll == 0
[The page of pointers](#ch-matcher--back) has a program that prints every sequence the matcher finds.
Give it this page, and others.
:::

The compressor here is **greedy**: it takes the first match it gets and continues behind it. One can search
longer, compare several candidates, or look whether the next position has a better match. That makes
pages smaller and each write slower. seqlz tried several of these and stays with the greedy one
([chapter 6](#ch-decisions--matcher) has why).

## How many bits does a number need? {#ch-compression--entropy}

Now the page is a list of sequences, and each one has to say its `ll`, its `ml` and its offset. `lz4` uses whole
bytes for that, e.g. always 2 bytes for the offset. That is generous: in a 4 KiB page an offset
has at most 12 bits, and most are a lot smaller.

How many bits does a number need, then? It depends on how often each value occurs. If one value comes up half the time, 1
bit is enough to say "that one again". If a value comes up once in 1000 times, it does not matter much if it
takes 10 bits. Put into a formula, a value with probability $p$ is worth $-\log_2 p$ bits. The average of this
over all values is the **entropy**, and no code can do better than that on average.

An example from seqlz. It sorts every offset into one of 6 **offset classes**, and on the
{{ch02.train_pages|grp}} pages that its codes were trained on, they came up this often:
@assert ch02.OFF_CLASSES == 6

| class | offset | share of the sequences | worth, in bits |
| --- | --- | ---: | ---: |
| 0 | the repeat offset | {{ch02.cls.0.share}}% | {{ch02.cls.0.info}} |
| 1 | exactly 2 | {{ch02.cls.1.share}}% | {{ch02.cls.1.info}} |
| 2 | below 256 | {{ch02.cls.2.share}}% | {{ch02.cls.2.info}} |
| 3 | below 4096 | {{ch02.cls.3.share}}% | {{ch02.cls.3.info}} |
| 4 | multiple of 8, 8 to 248 | {{ch02.cls.4.share}}% | {{ch02.cls.4.info}} |
| 5 | multiple of 8, 256 to 2040 | {{ch02.cls.5.share}}% | {{ch02.cls.5.info}} |

A fixed width needs 3 bits for 6 values. The entropy is {{ch02.cls.entropy}} bits. So there is something to
gain when class 0 gets less than 3 bits, and for that the rare classes may take more.
@assert ch02.cls[0].info < "2" and "3" < ch02.cls[5].info < ch02.cls[1].info

## Codes of different lengths need no separator {#ch-compression--prefix-codes}

When each value has a code of a different length, how does the decoder know where one ends? The trick is that no
code is the start of another one. This is called a **prefix code**. Take A = `0`, B = `10`, C = `110` and D
= `111`. The bits `01001110` can only be A B A D A, there is no other way to cut them.

The thing that gets a code is called a **symbol**. It can be anything: an offset class here, a byte value, or, as we will
see soon, a whole sequence.

## Huffman: the two rarest go together {#ch-compression--huffman}

David Huffman found in 1952 how to get the best prefix code for given frequencies, and it is surprisingly simple.
Take the two rarest symbols and join them into one, with the sum of their weights. Do it again with what is
left, until there is only one. This builds a binary tree from the leaves up. The path from the root to a symbol is its
code, and the depth is the **code length**. Rare symbols are joined early, so they end up deep in the tree.

@anim huffman facts=ch02.cls One join per two steps, then the codes read off the tree. The shares are those of the offset classes above, and the average is computed from them.

Class 0 gets a single bit, classes 2, 3 and 4 get 3, and the two rarest 4.
@assert [ch02.cls[k].len for k in "012345"] == [1, 4, 3, 3, 3, 4]
On average that is {{ch02.cls.avg}} bits, close to the {{ch02.cls.entropy}} of the entropy. The rest is lost because a
code has a whole number of bits. A symbol that comes up 90% of the time is worth 0.15 bits, and Huffman still has to spend a
full one.

Other coders can use fractions of a bit, e.g. the one that `zstd` uses for its sequences. Their decoders do
more work for each symbol. For seqlz it would not pay: on real pages Huffman codes are within 0.3% of the entropy
([explored-designs.md, "How tight the bits are"](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#how-tight-the-bits-are-ans-would-give-03-at-most-the-offsets-have-2-16-literal-tables-01-to-2)).

### One symbol for the whole sequence

The loss from whole bits is also an argument against small alphabets. If `ll`, `ml` and the offset
class each had a code of their own, each would be rounded up to whole bits, and nothing would be gained from the
fact that they go together, e.g. that one literal and a match of 7 bytes is what an array of pointers looks like.

So seqlz does not code them one by one. It puts all three into one symbol, the **token**. There are
{{const.TOKEN_SYMBOLS}} of them, and they get one Huffman code. A frequent combination gets a short code, down to
{{tok.len.49}} bits for all three together. And the decoder has one symbol to look up per sequence and not
three. This is the central decision of the format, and [chapter 4](#ch-format--token) has the details.

A drawback of many symbols is that the rarest ones get very long codes. The next sections show why
that is bad for the decoder. So the codes are limited to {{ch02.TOKEN_BITS}} bits, and the rarest tokens
have none at all. They are written as one special code, the **escape**, followed by the plain number of the token.

## Only the lengths are stored {#ch-compression--canonical-codes}

If you swap 0 and 1 at some node of the tree, you get different codes, but the same lengths, and so the same size. Only
the lengths matter. That gives us the freedom to choose the codes in a way that needs no tree at all: go through the
lengths from short to long, and just count up. The rule is the same as in deflate:

- The first code is all zeros, with the shortest length there is.
- The next symbol of the same length gets the next number.
- When the length goes up, append zeros to the next number until it has that length.

For the offset classes, with lengths 1, 4, 3, 3, 3 and 4:

| length | symbols, in order | codes |
| --- | --- | --- |
| 1 | class 0 | `0` |
| 3 | class 2, class 3, class 4 | `100`, `101`, `110` |
| 4 | class 1, class 5 | `1110`, `1111` |

This is a **canonical code**. Whoever has the 6 lengths can compute all codes, and gets the same ones as everybody else.
So seqlz's tables are just lists of lengths, one byte per symbol, and everything else is built from them. In
`src/` this is [`first_codes()`](#ch-codes--first-codes).

## A complete code cannot be wrong {#ch-compression--complete}

A code of 1 bit takes half of all possible bit strings for itself, one of 2 bits a quarter, and so on. If
the shares of all codes add up to exactly 1, the code is **complete**: whatever bits come next, they are the
start of some code. If they add up to less, there are bits that mean nothing. With only A = `0` and B = `10`,
a decoder that sees `11` has to notice it, and that is a check for every symbol.

Huffman codes are complete by themselves, and seqlz insists on it for every table. This buys the decoder something:
there is no invalid code, so **there is nothing to check**. With damaged input it decodes wrong symbols, but it
decodes. The damage is noticed elsewhere, e.g. when an offset points before the start of the page, and those checks are
needed anyway ([the decoder's safety](#ch-decode--safety)).

## Decoding with one lookup {#ch-compression--table-decoding}

A decoder that walks the tree bit by bit would take one step, and one hard to predict branch, for each bit. Nobody does it that
way. If the longest code has $L$ bits, take the next $L$ bits as a number, whatever they are, and use it as
the index into a table with $2^L$ entries. The entry says which symbol it is and how many bits its code really has. Then drop
that many bits and look again.

This works because a shorter code simply has several entries. Here $L$ is 4. Class 4 has the code `110`, and
the bit after it can be anything. So both `1100` and `1101` say "class 4, 3 bits". And the 8 entries that start with `0` all say "class 0, 1 bit".

@anim table From the code lengths to a decode table and back to symbols: the canonical codes, the 16 entries filled code by code, then four lookups. Every number is computed from the lengths 1, 4, 3, 3, 3, 4.

The table costs memory, $2^L$ entries, and it doubles with every bit that the longest code may have. seqlz's token table has
{{ch02.tok_entries}} entries of {{ch02.tok_entry_bytes}} bytes, {{ch02.tok_table_kib}} KiB, for codes of up
to {{ch02.TOKEN_BITS}} bits. This is the reason for the limit on code lengths: the table has to fit into the
CPU's fastest cache, or each lookup has to wait ([chapter 3](#ch-cpu--cache)).

An entry can hold more than the symbol. In seqlz it is not the number of the token but what the decoder wants to know from
it: how many literals, how long the match is, how many offset bits follow. So no work is left after the
lookup ([the token's entry](#ch-internal--token-entry)).

## The first bit is the top bit {#ch-compression--msb}

One more choice, and it does not change the size by a single bit. When codes are packed into bytes, does the first
code go into the top bits of the first byte, or into the bottom bits? Deflate starts at the bottom. seqlz
starts at the top, **most significant bit first**.

The difference shows in the decode table. When the first bit of a code is the top bit of the index, all entries of
a code are next to each other. When it is the lowest bit, they are spread over the whole table:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 214" role="img" aria-label="The 16-entry decode table of the offset classes, filled for bits read most significant first, where the 8 entries of class 0 are one range, and least significant first, where every second entry is class 0.">
  <g font-size="12">
    <text x="10" y="56">MSB first</text><text x="10" y="72" font-size="11">seqlz</text>
    <text x="10" y="144">LSB first</text><text x="10" y="160" font-size="11">deflate</text>
  </g>
  <g fill="none" stroke="currentColor" stroke-width="1">
    <rect x="430" y="40" width="35" height="36" class="fill-sheet"/><rect x="465" y="40" width="35" height="36" class="fill-sheet"/><rect x="500" y="40" width="35" height="36" class="fill-sheet"/>
    <rect x="535" y="40" width="35" height="36" class="fill-sheet"/><rect x="570" y="40" width="35" height="36" class="fill-sheet"/><rect x="605" y="40" width="35" height="36" class="fill-sheet"/>
    <rect x="640" y="40" width="35" height="36" class="fill-sheet"/><rect x="675" y="40" width="35" height="36" class="fill-sheet"/><rect x="185" y="128" width="35" height="36" class="fill-sheet"/>
    <rect x="255" y="128" width="35" height="36" class="fill-sheet"/><rect x="325" y="128" width="35" height="36" class="fill-sheet"/><rect x="395" y="128" width="35" height="36" class="fill-sheet"/>
    <rect x="465" y="128" width="35" height="36" class="fill-sheet"/><rect x="535" y="128" width="35" height="36" class="fill-sheet"/><rect x="605" y="128" width="35" height="36" class="fill-sheet"/>
    <rect x="675" y="128" width="35" height="36" class="fill-sheet"/>
  </g>
  <g class="acc" fill="none" stroke="currentColor" stroke-width="1.6">
    <rect x="150" y="40" width="35" height="36" class="fill-acc" fill-opacity="0.3"/><rect x="185" y="40" width="35" height="36" class="fill-acc" fill-opacity="0.3"/><rect x="220" y="40" width="35" height="36" class="fill-acc" fill-opacity="0.3"/>
    <rect x="255" y="40" width="35" height="36" class="fill-acc" fill-opacity="0.3"/><rect x="290" y="40" width="35" height="36" class="fill-acc" fill-opacity="0.3"/><rect x="325" y="40" width="35" height="36" class="fill-acc" fill-opacity="0.3"/>
    <rect x="360" y="40" width="35" height="36" class="fill-acc" fill-opacity="0.3"/><rect x="395" y="40" width="35" height="36" class="fill-acc" fill-opacity="0.3"/><rect x="150" y="128" width="35" height="36" class="fill-acc" fill-opacity="0.3"/>
    <rect x="220" y="128" width="35" height="36" class="fill-acc" fill-opacity="0.3"/><rect x="290" y="128" width="35" height="36" class="fill-acc" fill-opacity="0.3"/><rect x="360" y="128" width="35" height="36" class="fill-acc" fill-opacity="0.3"/>
    <rect x="430" y="128" width="35" height="36" class="fill-acc" fill-opacity="0.3"/><rect x="500" y="128" width="35" height="36" class="fill-acc" fill-opacity="0.3"/><rect x="570" y="128" width="35" height="36" class="fill-acc" fill-opacity="0.3"/>
    <rect x="640" y="128" width="35" height="36" class="fill-acc" fill-opacity="0.3"/>
  </g>
  <g text-anchor="middle">
    <text x="167.5" y="32" font-size="11">0000</text><text x="167.5" y="63" font-size="13">0</text><text x="202.5" y="32" font-size="11">0001</text><text x="202.5" y="63" font-size="13">0</text>
    <text x="237.5" y="32" font-size="11">0010</text><text x="237.5" y="63" font-size="13">0</text><text x="272.5" y="32" font-size="11">0011</text><text x="272.5" y="63" font-size="13">0</text>
    <text x="307.5" y="32" font-size="11">0100</text><text x="307.5" y="63" font-size="13">0</text><text x="342.5" y="32" font-size="11">0101</text><text x="342.5" y="63" font-size="13">0</text>
    <text x="377.5" y="32" font-size="11">0110</text><text x="377.5" y="63" font-size="13">0</text><text x="412.5" y="32" font-size="11">0111</text><text x="412.5" y="63" font-size="13">0</text>
    <text x="447.5" y="32" font-size="11">1000</text><text x="447.5" y="63" font-size="13">2</text><text x="482.5" y="32" font-size="11">1001</text><text x="482.5" y="63" font-size="13">2</text>
    <text x="517.5" y="32" font-size="11">1010</text><text x="517.5" y="63" font-size="13">3</text><text x="552.5" y="32" font-size="11">1011</text><text x="552.5" y="63" font-size="13">3</text>
    <text x="587.5" y="32" font-size="11">1100</text><text x="587.5" y="63" font-size="13">4</text><text x="622.5" y="32" font-size="11">1101</text><text x="622.5" y="63" font-size="13">4</text>
    <text x="657.5" y="32" font-size="11">1110</text><text x="657.5" y="63" font-size="13">1</text><text x="692.5" y="32" font-size="11">1111</text><text x="692.5" y="63" font-size="13">5</text>
    <text x="167.5" y="120" font-size="11">0000</text><text x="167.5" y="151" font-size="13">0</text><text x="202.5" y="120" font-size="11">0001</text><text x="202.5" y="151" font-size="13">2</text>
    <text x="237.5" y="120" font-size="11">0010</text><text x="237.5" y="151" font-size="13">0</text><text x="272.5" y="120" font-size="11">0011</text><text x="272.5" y="151" font-size="13">4</text>
    <text x="307.5" y="120" font-size="11">0100</text><text x="307.5" y="151" font-size="13">0</text><text x="342.5" y="120" font-size="11">0101</text><text x="342.5" y="151" font-size="13">3</text>
    <text x="377.5" y="120" font-size="11">0110</text><text x="377.5" y="151" font-size="13">0</text><text x="412.5" y="120" font-size="11">0111</text><text x="412.5" y="151" font-size="13">1</text>
    <text x="447.5" y="120" font-size="11">1000</text><text x="447.5" y="151" font-size="13">0</text><text x="482.5" y="120" font-size="11">1001</text><text x="482.5" y="151" font-size="13">2</text>
    <text x="517.5" y="120" font-size="11">1010</text><text x="517.5" y="151" font-size="13">0</text><text x="552.5" y="120" font-size="11">1011</text><text x="552.5" y="151" font-size="13">4</text>
    <text x="587.5" y="120" font-size="11">1100</text><text x="587.5" y="151" font-size="13">0</text><text x="622.5" y="120" font-size="11">1101</text><text x="622.5" y="151" font-size="13">3</text>
    <text x="657.5" y="120" font-size="11">1110</text><text x="657.5" y="151" font-size="13">0</text><text x="692.5" y="120" font-size="11">1111</text><text x="692.5" y="151" font-size="13">5</text>
  </g>
  <text x="10" y="188" font-size="11">In each cell its class. Shaded: class 0, code 0. The index above it is the next 4 bits as a number:</text><text x="10" y="204" font-size="11">the first bit read is its left digit (MSB first) or its right digit (LSB first).</text>
</svg>
</div>
<figcaption>The same canonical code in a decode table: read most significant bit first, each code is one range; read least significant bit first, its entries are spread.</figcaption>
</figure>

With 16 entries nobody cares. But the token table has {{ch02.tok_entries}}, and most sequences use a few
short codes. When their entries lie together, a page needs only a small part of the table, and when the
table is not in the cache, that means fewer waits for memory ([chapter 3](#ch-cpu--msb-first)).

## How lz4, zstd and seqlz write the same thing {#ch-compression--formats}

Now everything is there to compare the three. Take one sequence from an array of pointers: 1 literal, then a match
of 7 bytes from 8 bytes back, the same offset as before.

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 210" role="img" aria-label="One sequence in two formats, without its literal: lz4 takes 8 bits for the token and 16 bits for the offset. seqlz takes 3 bits for one token when the offset repeats, and 5 bits and 5 offset bits when it is new.">
  <g font-size="12">
    <text x="10" y="30" font-weight="700">lz4</text>
    <text x="10" y="92" font-weight="700">seqlz</text><text x="10" y="108" font-size="11">offset as before</text>
    <text x="10" y="156" font-weight="700">seqlz</text><text x="10" y="172" font-size="11">a new offset of 8</text>
  </g>
  <g fill="none" stroke="currentColor" stroke-width="1">
    <rect x="150" y="14" width="176" height="34" class="fill-sheet"/><rect x="326" y="14" width="352" height="34" class="fill-sheet"/>
    <path d="M172,42 V48 M194,42 V48 M216,42 V48 M238,42 V48 M260,42 V48 M282,42 V48 M304,42 V48 M348,42 V48 M370,42 V48 M392,42 V48 M414,42 V48 M436,42 V48 M458,42 V48 M480,42 V48 M502,42 V48 M524,42 V48 M546,42 V48 M568,42 V48 M590,42 V48 M612,42 V48 M634,42 V48 M656,42 V48" stroke-width="0.7"/>
  </g>
  <g class="acc" fill="none" stroke="currentColor" stroke-width="1.2">
    <rect x="150" y="78" width="66" height="34" class="fill-acc" fill-opacity="0.3"/>
    <rect x="150" y="142" width="110" height="34" class="fill-acc" fill-opacity="0.3"/><rect x="260" y="142" width="110" height="34" class="fill-sheet"/>
    <path d="M172,106 V112 M194,106 V112 M172,170 V176 M194,170 V176 M216,170 V176 M238,170 V176 M282,170 V176 M304,170 V176 M326,170 V176 M348,170 V176" stroke-width="0.7"/>
  </g>
  <g font-size="11" text-anchor="middle">
    <text x="238" y="34">ll and ml, 1 byte</text><text x="502" y="34">offset, 2 bytes</text>
    <text x="183" y="98">token</text><text x="205" y="162">token</text><text x="315" y="162">offset / 8</text>
  </g>
  <g font-size="11">
    <text x="678" y="62" text-anchor="end">24 bits</text><text x="224" y="99">{{tok.len.49}} bits: 1 literal, 7 bytes of match, the same offset</text>
    <text x="378" y="163">{{tok.len.2097}} + 5 bits</text>
    <text x="150" y="200">one mark per bit; the literal itself comes on top in all three</text>
  </g>
</svg>
</div>
<figcaption>What it takes to say "1 literal, then 7 bytes from 8 back". lz4 has fixed fields of whole bytes, seqlz one short code for the combination.</figcaption>
</figure>
@assert tok.len[49] == 3 and tok.len[2097] == 5

**`lz4` writes bytes.** One byte has `ll` and `ml`, two bytes have the offset, and more follow when a
length is long. Every field is at a known place, and the decoder just reads it. That is why `lz4` is fast, and
why no match costs less than 3 bytes.

**`zstd` writes bits, and brings its own tables.** It counts what is frequent in this input, makes codes for exactly that,
and stores the description of the codes in front. `ll`, `ml` and the offset are three symbols of three
codes. For large inputs this is hard to beat. On a page of 4 KiB the description has little
to pay for it: the code for the literals alone takes about 64 bytes to describe, and that is often more than it saves.

**seqlz writes bits, and both sides have the tables already.** They were made once, from the counts of more than
a million pages, and they are compiled into the code. So a page has nothing to describe, and everything the
codes save is saved. The price is that they fit the average page and not this one.

How much is there to gain? The project estimated it before the format existed. It took the same matches and
priced them in several ways:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 176" role="img" aria-label="Bars from 0: the same matches take 30.7 percent of a page in lz4's format, 25.8 percent with entropy coded sequences, 25.1 with repeat offsets too, 23.6 with entropy coded literals too.">
  <g fill="none" stroke="currentColor" stroke-width="1">
    <rect x="300" y="14" width="307" height="22" class="fill-sheet"/><rect x="300" y="44" width="258" height="22" class="fill-acc" fill-opacity="0.35"/>
    <rect x="300" y="74" width="251" height="22" class="fill-acc" fill-opacity="0.35"/><rect x="300" y="104" width="236" height="22" class="fill-acc" fill-opacity="0.35"/>
    <line x1="300" y1="8" x2="300" y2="136"/><line x1="300" y1="136" x2="650" y2="136"/>
  </g>
  <g font-size="11" text-anchor="end">
    <text x="292" y="29">all in bytes, as lz4</text><text x="292" y="59">+ ll, ml and offset in short codes</text>
    <text x="292" y="89">+ repeat offsets</text><text x="292" y="119">+ literals in short codes</text>
  </g>
  <g font-size="11">
    <text x="613" y="29">30.7</text><text x="564" y="59">25.8</text><text x="557" y="89">25.1</text><text x="542" y="119">23.6</text>
    <text x="300" y="150" text-anchor="middle">0</text><text x="400" y="150" text-anchor="middle">10</text><text x="500" y="150" text-anchor="middle">20</text><text x="600" y="150" text-anchor="middle">30</text>
    <text x="475" y="168" text-anchor="middle">memory in zsmalloc, % of the pages</text>
  </g>
</svg>
</div>
<figcaption>The same matches, priced in four formats, on the zram pages of a desktop. The codes are fitted to the pages they are measured on, so these are optimistic numbers (<a href="https://github.com/martinus/seqlz/blob/main/docs/explored-designs/other-codecs.md#where-the-ratio-of-zstd-comes-from">explored-designs.md, "Where the ratio of zstd comes from"</a>).</figcaption>
</figure>

The largest step is not better matches and not the literals. It is just writing the sequences down in short codes. This is also
the cheapest step for a decoder, one lookup per sequence, and there are far fewer sequences than
literals. So seqlz does this on every page. It gives the literals short codes too, but only on the pages where
this saves enough to pay for the time ([chapter 5](#ch-format2)).

### The example page in both formats

A page that starts with `cat=1,dog=2;cat=3,dog=4;` and has zeros after it takes {{cat.len}} bytes in
seqlz: {{ch02.HEADER}} for the number of literals, {{cat.lits}} literals, and {{cat.b.bytes}} bytes of bits
for all sequences. `lz4`'s format needs {{ch02.lz4.bytes}} bytes besides the same literals. Most of them,
{{ch02.lz4.ml_bytes}}, only say how long the last match is, since `lz4` counts long lengths in bytes of
255.
@assert cat.seqs == 4 and cat.coded.len == cat.len
@assert [ch02.cat[k].escaped for k in "012"] == [1, 0, 0] and ch02.cat[1].cls == 0 and ch02.cat[2].tml == 31

[Chapter 4](#ch-format--byte-by-byte) takes such pages apart bit by bit.

## The open question of fixed tables {#ch-compression--fixed}

Fixed codes are a bet that other pages look like those they were trained on. On pages from other programs and devices that the training never saw, tables of their own would save about
1%
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/tables.md#the-tables-on-five-new-page-populations-tables-of-their-own-12-smaller-at-level-2-07-at-level-3-kept-as-they-are)).
So far the bet looks good. A workload that looks like none of them was not measured.
