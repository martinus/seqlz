# Questions about format.md

Every place where I had to choose between two readings, or where format.md does not say whether a block
is valid. Numbered in the order they came up. Each ends with the reading taken and why.

## 1. Must an offset use the smallest class that holds it?

Section: **Offsets**. Sentence: "The offset's class says how it is stored: each class reads its
**offset bits** and turns them into the offset."

Most offsets fit several classes: 2 fits 1, 2 and 3; 8 fits 2, 3, 4 and 5; the last offset fits class 0
and others. For tokens the file says that a needless escape is fine ("Any token can be sent escaped, also
one that has a code of its own"); for classes it says nothing of the kind.

- (a) Any class that can hold the offset is valid.
- (b) Only the cheapest class is valid, and class 0 is a must when the offset is the last one.

Taken: (a). "Decoding" lists what makes a sequence invalid and has no such rule, the column "offsets it can
send" overlaps on purpose (2 is listed in classes 1, 2 and 3), and the smallest class is described only in
"What the compressor writes", which is not part of the format.

## 2. Can the first sequence use class 0?

Section: **Offsets**. Sentence: "the offset of the sequence before" (table, class 0), against "The last
offset starts as 1 for each block."

- (a) Yes, it means offset 1.
- (b) No, there is no sequence before.

Taken: (a). The start value would have no use for class 0 otherwise, and the pseudocode sets `last` to 1
and has no check. (The start value is also used by the deltas, so (b) is not absurd.)

## 3. Is an empty bitstream valid?

Section: **The bitstream of the sequences**. Sentence: "after the last bit it needs, fewer than 8 bits of
`B` are left, all in its last byte, and they are 0."

A block of literals only needs no bits. An empty `B` has no last byte and no last bit that it needs.

- (a) `|B| = 0` is valid, and the only valid length there.
- (b) There has to be a last byte, so one zero byte.

Taken: (a). One zero byte leaves 8 bits, which is not fewer than 8, and "Decoding" says "a block of literals
only has `n = BLOCK` and no bits in `B`".

## 4. Is a compressed block longer than the block, or than some limit, valid?

Section: **Layout of a compressed block**. Sentence: "| `2 + n` | up to `len` | `B`, the bitstream of the
sequences |". Also "What the compressor writes": "The compressor needs a buffer of two blocks, which every
compressed block fits".

No upper limit for `len` is given.

- (a) No limit: a compressed block may be longer than `BLOCK`.
- (b) At most `2 * BLOCK`, or less than `BLOCK` because zram would not store it.

Taken: (a). The list of invalid blocks has no upper limit. `2 * BLOCK` needs no rule, because no valid block
is that long (proof in the comment of `cr_write`), so only "longer than `BLOCK`" makes a difference; the
writer makes such blocks.

## 5. Is a split or wasteful list of sequences valid?

Section: **Decoding**. Sentence: "Every match is at least 4 bytes, so once the literals left are as many as
the bytes the block still needs, no match can follow".

The file does not say whether a sequence with `ll = 0` may follow a match at the same offset (one match
written as two), or whether a match may be shorter than it could be.

- (a) Valid, as nothing forbids it.
- (b) Only maximal matches.

Taken: (a). The pseudocode has no check, and "any block that decodes is fine, and one block can be written in
many ways".

## 6. Is `e = 1` valid when no literal is a delta?

Section: **Literals as deltas**. Sentence: "the stored byte as it is, if `q < 8` and `p < q + 16`".

With few literals, all at the start, `e = 1` and `e = 0` give the same bytes.

- (a) Both are valid.
- (b) `e = 1` needs at least one delta.

Taken: (a). Only `t > 15` is called invalid.

## 7. What does the column "size" mean for `B`?

Section: **Layout of a compressed block**. Sentence: "| `2 + n` | up to `len` | `B`, the bitstream of the
sequences |" (the same in the table of the other layout).

- (a) `B` goes from there to the end of the compressed block: its size is `len - 2 - n`.
- (b) As the column's title says, a size: of up to `len` bytes.

Taken: (a). "`B` is all bytes from its start up to `len`" in "The bitstream of the sequences" settles it.

## 8. Which offsets can class 3 send?

Section: **Offsets**. Sentence: "1 to `BLOCK - 1`", with "The last column has the offsets of a valid block".

- (a) Every one of them occurs in some valid block.
- (b) It is only the range of `read(P)` without 0.

Taken: (b). A match needs `off <= |out|` and 4 bytes of room, so `|out| <= BLOCK - 4`, and the offsets
`BLOCK - 3` to `BLOCK - 1` are in no valid block. The writer goes up to `BLOCK - 4`.

## 9. Which sentences belong to a "Why"?

Section: **Notation**. Sentence: "A *Why:* runs to the end of its paragraph: what follows it there is not part
of the format either."

Some are not written `Why:`: "*Why 17:*", "*Why one table for both:*", "*Why one set of tables:*".

- (a) They are the same thing as `Why:`.
- (b) They are text of the format.

Taken: (a). It makes no difference to the writer: none of them has a rule that is not also given elsewhere
(the 17 itself is before its "Why").

# About BRIEF.md

Not questions about the format, and not counted as such:

- "each byte it reads decides one choice": a position in a range of more than 256 values needs two bytes. No
  byte decides two choices, and none is read where the format leaves no choice.
- "Any choice bytes must give a valid block": coded literals in less than 17 bytes are invalid. If the choices
  lead there, the same block is written with raw literals.
