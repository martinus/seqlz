# What the format leaves open, and how the choice bytes pick it

The items have the names that `cr-gen` prints. `cr-gen` counts them from the compressed bytes, with its
own decoder (`cr_check.c`), not from what the writer meant to do. The sections are those of format.md.

## How choice bytes are read

`pick(k)` is a number below `k`:

- `k = 1`: no choice, no byte is read;
- `k <= 256`: one byte, `mod k`;
- `k > 256`: two bytes, the high one first, `mod k`. Only positions in large ranges need that.

After the end of the choices every byte is 0. 0 ends the list of sequences, so a block with few choice bytes
is finished with literals that are all the same.

The bytes are read in this order:

1. The layout: `pick(2)`, 1 for coded literals. Then, only with those, the literal table `pick(8)` and
   `e = pick(2)`.
2. The **style** of the block: `pick(8)`, see below.
3. For each sequence, as long as at least 4 bytes of the block are left:
   1. Stop? If so, 4. follows.
   2. With the style MIXED, the style of this sequence: `pick(7)`.
   3. `ll`, then `ml` (with CODES the token first).
   4. If 1 to 3 bytes would be left: `pick(2)`, 1 makes the match longer, up to the end of the block.
   5. The literals, if `ll > 0`.
   6. The offset class: `pick` of the classes that can send an offset here, in the order 0 to 5. Class 0
      always can, 1 from `|out| = 2`, 2 and 3 from 1, 4 and 5 from 8 (`|out|` after the literals). Not with
      CODES, where the token has it.
   7. The offset bits.
   8. If the token has a code: `pick(2)`, 1 for the escape all the same.
4. The literals of the last sequence, if there are any.

### Styles

FIELDS alone reaches every valid block. `cr-test` shows it on examples: it takes blocks of all styles, and
damaged ones that are still valid, works out the choice bytes for the style FIELDS, and has to get the same
compressed block. The other styles make frequent what is rare with FIELDS.

| style | what it picks | stop |
| --- | --- | --- |
| 0 FIELDS | each field of the token by itself, all values alike | a byte 0 |
| 1 CODES | the token by the length of its code, `pick` of the 10 lengths 0 (no code) and 3 to 11, then `pick` of the symbols with that length (the escape itself: `pick(3072)` for the token); a field that is not possible here is changed: `ll` and `mlf` to the nearest, the class to the next | two bytes 0 |
| 2 SHORT | `ll` up to 14 and `ml` up to 34 | two bytes 0 |
| 3 NO_LITS | `ll = 0` (1 in the first sequence), `ml` as FIELDS | two bytes 0 |
| 4 MINIMAL | the same `ll`, `ml = 4`, so as many sequences as possible | two bytes 0 |
| 5 EXTREME | `ll` and `ml`: `pick(4)`: the smallest, the largest, a length value, as FIELDS | a byte with `mod 4 = 0` |
| 6 TINY | up to 3 literals more than needed, and `pick(4) = 0` makes the match reach the end: few bits in all | two bytes 0 |
| 7 MIXED | one of the others for each sequence | a byte 0 |

## Layout

| item | choice | section | how it is picked |
| --- | --- | --- | --- |
| L1, L2 | raw or coded literals | Layout of a compressed block | the first byte. A block with coded literals that would be shorter than 17 bytes, which is invalid, is written with raw ones |
| L3 | the literal table, `t & 7` | Layout of a compressed block | `pick(8)` |
| L4 | `e`, deltas or not | Literals as deltas | `pick(2)` |
| L5 | `w` | Layout of a compressed block | no choice of its own, it follows from `n`: 2 to 10, or to 12 for 16 KiB |
| L6 | the shortest block with coded literals | Layout of a compressed block | follows from the sequences, TINY makes it frequent |
| L7 | a compressed block longer than the block | Layout of a compressed block (no limit, QUESTIONS.md 4) | follows, mostly from literals with long codes, or many escapes |
| N1 to N5, R4 | `n`: 1 to `BLOCK - 4`, and `BLOCK` | Layout of a compressed block, Decoding | the sum of all `ll`. `BLOCK - 3` to `BLOCK - 1` are not possible, a match has at least 4 bytes; 0 is not, as the first match needs a byte before it |

## Literals

| item | choice | section | how it is picked |
| --- | --- | --- | --- |
| C1, R3 | each literal: any byte, in any table | Coded literals | for the literals of one sequence `pick(5)`: 0 one byte, for all of them; 1 a byte each; 2 a code length (`pick` of those in the table) for all, then `pick` of its symbols for each; 3 both for each; 4 a pattern, its length `2 + pick(15)`, then its bytes, repeated. With raw literals 2 and 3 use table 0 |
| C2 | streams without literals | Coded literals | follows from `n < 8` |
| C3 | the bits of padding in a stream, 0 to 7 | Coded literals | follows from the codes; they have to be 0 |
| C4, R7 | the size of a stream, 1 byte up to all codes with 10 bits | Layout of a compressed block, Coded literals | follows from the codes. One byte or a pattern gives the extremes, a pattern of 8 gives each stream another size |
| D1 to D8 | which earlier byte a literal is a delta to, or none | Literals as deltas | no choice of its own, it follows from `last` and `q`. The bytes of C1 are the **stored** ones, so every delta is as easy to get as any other, 0 too |
| D9 | `e = 1` without any delta | Literals as deltas (QUESTIONS.md 6) | follows from few literals, all at the start |

## Sequences

| item | choice | section | how it is picked |
| --- | --- | --- | --- |
| N5, S1 to S3 | the number of matches, 0 to `BLOCK / 4 - 1` | Decoding | stop or not before each sequence |
| S4 to S6 | how many literals are left for the last sequence: none, 1 to 3, more | Decoding | where the matches stop, and the choice 3.4 above |
| S7, S8 | a match right after a match, also at the same offset | Tokens, Decoding (QUESTIONS.md 5) | `ll = 0`, and the offset |
| S9 | the bits of padding in `B`, 0 to 7 | The bitstream of the sequences | follows; they have to be 0 |

## Tokens

| item | choice | section | how it is picked |
| --- | --- | --- | --- |
| T1, R1 | a token with its code, each of the 576 | Tokens | the last byte of a sequence, 0. CODES makes the short codes as frequent as the long ones |
| T2, R2 | a token without a code, escaped | Tokens | follows from the token, 2496 have no code |
| T3, R2 | a token with a code, escaped all the same | Tokens | the last byte of a sequence, 1 |
| T4 | the field `ll`, 0 to 15 | Tokens | FIELDS: `pick` of the values possible here |
| T5 | the field `mlf`, 0 to 31 | Tokens | the same |

## Length values

How a length is coded is no choice: the file has one way for each. `ll >= 15` and `ml >= 35` have to use a
length value, and each value has one symbol and one string of bits after it.

| item | choice | section | how it is picked |
| --- | --- | --- | --- |
| V1, V2 | the symbol of `VAL`, for `ll - 15` and `ml - 35` | Length values | `pick` of the symbols whose range starts at a value possible here. 24 and 25 are only possible with 16 KiB |
| V3 to V5 | where in the range of the symbol | Length values | for symbols 16 and up `pick(4)`: 0 the lowest, 1 the highest possible here, 2 and 3 any, `pick` of the range |
| V6, V7 | the longest `ll` before a match and the longest match | Length values, Decoding | the highest of the last symbol, or EXTREME |
| R5, R6 | every `ll` from 0 to `BLOCK - 4`, every `ml` from 4 to `BLOCK - 1` | Tokens, Length values | all of the above |

## Offsets

| item | choice | section | how it is picked |
| --- | --- | --- | --- |
| O1 | the class, any that can send the offset | Offsets (QUESTIONS.md 1) | 3.6 above |
| O2 | class 0 in the first sequence, offset 1 | Offsets (QUESTIONS.md 2) | the same |
| O3 | the last offset again, with another class than 0 | Offsets | offset bits, 4 below |
| O4 | an offset for which a class with fewer bits would do | Offsets | the class and the offset bits |
| O5 | the largest offset, back to the first byte | Offsets, Decoding | offset bits, 1 below |
| O6, O7 | a match that repeats its own bytes, or not | Decoding | the offset bits and `ml` |
| R8 to R13 | every offset that a class can send | Offsets | `max` is the largest value of the offset bits that is valid here. If it is 1 there is no choice, else `pick(6)`: 0 the value 1; 1 `max`; 2 `max - pick(16)`; 3 `1 + pick(32)`; 4 the last offset, if the class can send it, else as 5; 5 `1 + pick(max)`. In 2 and 3 the `pick` is of `max` if that is less |

The offsets go up to `BLOCK - 4` (QUESTIONS.md 8), with class 0 up to `BLOCK - 8`, because the match before it
has 4 bytes too.

## No choices

Invalid, so never written: `n > BLOCK`; `t > 15`; coded literals in less than 17 bytes; an escaped number of 3072 or
more; an offset of 0 or larger than `|out|`; a length past the end of the block; bits of padding that are not 0;
bytes after the last one needed.
