# Places in format.md that can be read two ways

From format.md only. "Meant" is the reading that the rest of the file supports. No place was found where both readings
survive the rest of the file **and** change which blocks are valid or what they decode to; Q1 to Q7 would do so
for a reader who sees only that place. The others concern explanations or the compressor.

## About the format

| ID | section | quoted | readings | meant, and why |
| --- | --- | --- | --- | --- |
| Q1 | Layout (l. 94, 104) | "`2 + n` \| up to `len` \| `B`, the bitstream of the sequences" | (a) `B` ends at byte `len`. (b) The column is "size", so `B` has any size up to `len` bytes, and bytes may follow it. | (a): "`B` is all bytes from its start up to `len`" (l. 237). Better: size `len - 2 - n`. |
| Q2 | Bitstream (l. 241), Layout, Decoding | "`read(n)`: the next `n` bits as a number" | (a) `n` is a parameter. (b) `n` is the number of literals, as everywhere else. | (a). Other names with two meanings: `s` (stream sizes; the `VAL` symbol), `x` (offset bits in Decoding; the delta distance), `k` (literal table; the argument of `copy`), and `c` (offset class; the condition in `c ? a : b`). `x` is the risky one: both are used around the same `copy(ll)`. |
| Q3 | Coded literals (l. 374), Literals as deltas (l. 394) | "the block's byte `start[j] + i div 8`" and "writes to byte `p` of the block" | "the block" is (a) the compressed block, (b) the uncompressed one. | The first is (a), the second (b). "Invalid block" always means the compressed one, "the block size" and "the bytes the block still needs" the uncompressed one. Only the context says which. |
| Q4 | Bitstream (l. 253) | "fewer than 8 bits of `B` are left, all in its last byte, and they are 0" | If `B` is empty (`n = BLOCK`): (a) 0 bits are left, the rule holds. (b) There must be a last byte, so `B` has at least one. | (a): "no bits in `B`" (l. 364), and a byte `00` would leave 8 bits. It is not said outright that `B` is then empty and `len = 2 + n`. |
| Q5 | Bitstream (l. 254) | "A block that needs a bit past the end of `B` is invalid." | "Needs" is (a) a bit that belongs to a code or a `read()`. (b) Any bit a decoder looks at, e.g. the 11 bits it takes for a table lookup. | (a): "may read zeros past the end [...] and check at the end that it did not need them". |
| Q6 | Offsets (l. 317) | class 0: "the offset of the sequence before" | In the first sequence: (a) there is none, so class 0 is invalid. (b) It is 1. | (b): "The last offset starts as 1 for each block." It is then valid if `ll >= 1`. |
| Q7 | Literals as deltas (l. 393) | "`last` the offset of the sequence before, 1 for the first" | (a) The offset used by the match before, also if it was sent as class 0. (b) The last offset that was sent in bits. | (a), and both give the same number, as class 0 repeats it. |
| Q8 | Offsets (l. 324) | "The last column has the offsets of a valid block", with "1 to `BLOCK - 1`" for class 3 | (a) Exactly the offsets that valid blocks can have. (b) What the bits can send, without 0. | (b). By (a) the top would be `BLOCK - 4`, see C50. The column's own title, "offsets it can send", also says (b). Nothing to add to a decoder. |
| Q10 | Length values (l. 275) | "In a block of 4 KiB they are no error of their own, but the length they give is longer than the block, which makes it invalid" | (a) A 4 KiB decoder must read the 12 or 13 bits, then fail. (b) It may refuse the symbols at once. | Both are fine, the block is invalid either way. |
| Q11 | Layout (l. 134) | "with coded literals `len < 17`" | (a) Invalid always. (b) Only a help for decoders ("*Why 17:*"), so a shorter block that is right otherwise may be decoded. | (a): it is in the list "A block is invalid if"; only the reason is a *Why*. |
| Q12 | Layout (l. 111) | "`w` = the smallest number with `2^w > m`", for `n = 0` | (a) `w = 0`, sizes of 0 bits. (b) `w` is at least 1. | Does not matter: `n = 0` is invalid (I1). For `n >= 1`, `w` is 2 to 12. |
| Q13 | Prefix codes (l. 149) | "`count[0]` is taken as 0" | (a) Rule 2 uses `count[0]` somewhere. (b) It is a leftover from the version in deflate, where the loop starts at length 1. | (b): `first[1] = 0` is given, and `l >= 2` uses `count[1]` and up. No effect. |

## About the explanations

| ID | section | quoted | readings | meant, and why |
| --- | --- | --- | --- | --- |
| Q9 | Literals as deltas (l. 412) | "It can also undo 16 for every sequence, however many literals that has." | (a) Always undo the first 16 places without looking at `ll`, also if there are fewer literals; what is too much is overwritten later. (b) Undo 16 at a time. (c) At most 16 per sequence are deltas. | Probably (a). (b) is not possible in one step with `x = 8`, as 8 of the 16 depend on the other 8. (c) contradicts the rule. |
| Q14 | Introduction (l. 7), Notation (l. 60) | "Sentences marked *Why:* explain a choice" and "A *Why:* runs to the end of its paragraph" | (a) Only the one sentence is no rule. (b) All up to the end of the paragraph. | (b), but this line is left out of the kernel's copy, whose readers have only (a) or a guess. No rule was found that stands only behind a *Why*. |
| Q15 | Layout (l. 134), Block size (l. 75), The tables (l. 185) | "*Why 17:*", "*Why one set of tables:*", "*Why one table for both:*" | (a) The same as *Why:*. (b) Not "marked *Why:*", so part of the format. | (a). |
| Q16 | Layout (l. 135) | "the last load ends at byte 17" | (a) Byte 17 is the first one not loaded. (b) Byte 17 is loaded, so `len` would have to be 18. | (a): the load takes bytes 13 to 16. |
| Q17 | Decoding (l. 365) | "stops after at most `BLOCK / 4 + 1` sequences" | (a) With the last sequence. (b) Without it. | (a). The exact number is `BLOCK / 4`, see C59. |
| Q18 | Block size (l. 68) | "Two numbers in this document depend on it" | (a) Only `P` and `BLOCK`. (b) These two and what follows from them: the largest `w`, which `VAL` symbols can occur, the largest `n`. | (b), no rule is missing. |
| Q19 | No version in the block (l. 467) | "The values of byte 2 above 15 are invalid now" | (a) In every block. (b) Only with coded literals. | (b): in a raw block byte 2 is a literal, see C23. |

## About the compressor

"Not part of the format", so these matter only for checking the claims about it.

| ID | section | quoted | readings | meant, and why |
| --- | --- | --- | --- | --- |
| Q20 | What the compressor writes (l. 448) | "at least 1/16 of `n` and 35 bytes less than raw ones" | (a) Both limits: the saving is at least `n / 16` and at least 35. (b) Their sum: at least `n / 16 + 35`. | Open. |
| Q21 | What the compressor writes (l. 448) | the same | What is compared: (a) the whole layouts, with byte 2, the `w` bytes and the padding of the streams. (b) Only the bits of the codes against `n` bytes. | Open. It decides whether "The compressor never writes one that short" follows, see C18. |
| Q22 | What the compressor writes (l. 454) | "a block with more than 3824 literals without its matches: all its bytes as one run of literals" | The run of literals is (a) always raw. (b) Raw or coded, by the same estimate. | Open. Both are valid blocks. |
| Q23 | What the compressor writes (l. 454) | the same | For 16 KiB the limit is (a) also 3824. (b) Scaled to the block size, or not decided. | Open. `src/` does 4 KiB only, so probably (b). |
| Q24 | What the compressor writes (l. 456) | "a buffer of two blocks, which every compressed block fits" | (a) Every block the compressor writes. (b) Every valid block. | Probably (a). (b) is true too, see C89. |
