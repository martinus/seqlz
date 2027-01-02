# Rules that make a compressed block invalid

Taken from format.md only. The files in `tables/` were not opened and nothing was run: the blocks below were
worked out by hand. "l. 132" is a line of format.md.

## Names and base blocks

`left = n - used` is the number of literals not copied yet, `room = BLOCK - |out|` the number of bytes the block still needs.
The changes start from these valid blocks (4 KiB unless stated):

- **A**, the file's example: `02 00 61 62 33 f2 fe fb 60`. Bits of `B`: `0011` escape, `001111110010` token 1010
  (`ll` 2, `mlf` 31, class 1), `1` offset 2, `1111110` `VAL` symbol 23, `11111011011` = 2011, `00000` padding.
- **L**, literals only, raw: `00 10`, then 4096 literals. `B` is empty, `len = 4098`.
- **LC**, literals only, coded: `00 90`, `t`, 10 bytes of sizes, 8 streams. `B` is empty.
- **C**, a block of zeros with coded literals, `len = 17`: `07 80 0k 55 15 z z z z z z z 31 f7 fd f5 80`.
  `n = 7`, `w = 2`, `s` = 1,1,1,1,1,1,1,0. `z` is the code of byte 0 in literal table `k`, filled up with 0 bits. `B` is the escape,
  token 503 (`ll` 7, `mlf` 31, class 0, so offset 1), `VAL` symbol 23, `read(11)` = 2006, so `ml = 4089`.
  *Assumption:* some literal table `k` has a code of at most 7 bits for byte 0. If none has, use another byte
  that has one; the rest of the block stays the same.

The code `0011` for the escape and `1111110` for `VAL` symbol 23 are from the example in format.md, not from the tables.

"Breaks no other" means: a decoder without this one check, and with all the others, would accept the block.
Where no such block exists, the row says so.

## Stated rules

| ID | section | sentence | condition on the bytes: invalid if | smallest change that breaks only this rule |
| --- | --- | --- | --- | --- |
| R1 | Layout of a compressed block (l. 132) | "`len < 2`, or `n > BLOCK`;" | `len` is 0 or 1 | Cut A to its first byte, `02`. (No header can be read, so no other rule can be evaluated.) |
| R2 | Layout of a compressed block (l. 85, 132) | "`n > BLOCK` is invalid in both layouts" | `(byte0 + 256 * byte1) & 0x7fff > BLOCK` | L with header `01 10` (`n` = 4097) and one more literal at the end. **Cannot be isolated:** with `n > BLOCK`, `left > room` from the start, so I4 is broken too. R2 is the first check that fails. The same for 16 KiB: `01 40`. |
| R3 | Layout of a compressed block (l. 133) | "with raw literals `2 + n > len`;" | bit 7 of byte 1 is 0 and `2 + n > len` | L without its last byte: `n` = 4096, `len` = 4097. |
| R4 | Layout of a compressed block (l. 134) | "with coded literals `len < 17`, [...]" | bit 7 of byte 1 is 1 and `len < 17` | C written with 6 literals instead of 7, 16 bytes: `06 80 0k 55 05 z z z z z z 31 f6 fd f5 c0` (token 502, `read(11)` = 2007, `ml` = 4090). All else is right. |
| R5 | Layout of a compressed block (l. 107, 134) | "`t` above 15 is invalid." | coded, and byte 2 > 15 | C with bit 4 of byte 2 set: `0k` becomes `1k`. Likewise bits 5, 6, 7. |
| R6 | Layout of a compressed block (l. 134) | "or `3 + w + s[0] + ... + s[7] > len`" | coded, and the streams end after `len` | LC without its last byte: the sum is `len + 1`. (Raising a size instead also breaks R17.) |
| R7 | Tokens (l. 305) | "if token >= 3072: the block is invalid" | the 12 bits after an escape are a number >= 3072 | A with byte 4 `33` -> `3f`: the number becomes 4082, class 7. The boundary is 3072, bits `110000000000`; class 6 is the other half of the range. |
| R8 | Decoding (l. 346) | "if ll > n - used or ll > BLOCK - \|out\|: invalid" | first half: `ll > left` | A with `ll` 3 and `ml` 4093, so that the sum still fits: `02 00 61 62 33 f3 fe fb 40`. A decoder without the check would take the first byte of `B` as a literal. |
| R9 | Decoding (l. 346) | the same sentence | second half: `ll > room` | **Cannot be isolated:** `left >= ll > room` breaks I4 already, and without R9 the next check, R12, fails (if `room` may go negative). To make it the first check that fails: A with a third literal (`n` = 3) and, directly after the bits of the match, an escaped token with `ll` = 1 and its offset bits. At that point `left` = 1, `room` = 0. A decoder needs the check so as not to write past `out`. |
| R10 | Offsets (l. 325), Decoding (l. 351) | "if off == 0 or off > \|out\| or ml > BLOCK - \|out\|: invalid" | first part: the offset bits of a class 1 to 5 are all 0 | A with its offset bit 0: byte 6 `fe` -> `7e`. Should be tried for each of the classes 1 to 5. |
| R11 | Offsets (l. 326), Decoding (l. 351) | the same sentence | second part: `off > \|out\|`, after this sequence's literals are copied | A with one literal instead of two: `01 00 61 33 f1 fe fb 80` (`ll` 1, `off` 2, `ml` 4095). Should also be tried for class 0, see I2. |
| R12 | Decoding (l. 351) | the same sentence | third part: `ml > room`, after this sequence's literals are copied | A with `read(11)` = 2012, `ml` = 4095: last bytes `fb 60` -> `fb 80`. With one bit changed: `fb e0`, `ml` = 4098. |
| R13 | The bitstream of the sequences (l. 254), Decoding (l. 354) | "A block that needs a bit past the end of `B` is invalid." | a bit that a code, `read()` or `value()` needs has an index `i >= 8 * \|B\|` | `05 00 61 62 61 62 61 33 f5 fe fb 00` is valid (`ll` 5, `read(11)` = 2008, `ml` 4091). Drop its last byte: the 3 missing bits are 0, so a decoder that reads zeros there and does not check accepts it. (A without its last byte is invalid too, but read with zeros it fails elsewhere as well.) |
| R14 | The bitstream of the sequences (l. 253), Decoding (l. 354) | "after the last bit it needs, fewer than 8 bits of `B` are left" | 8 or more bits of `B` are left at the stop | A with a byte `00` appended: 13 bits left, all 0. And L with a byte `00` appended: 8 bits left, the boundary. |
| R15 | The bitstream of the sequences (l. 253), Decoding (l. 354) | "all in its last byte, and they are 0" | one of the bits left is 1 | A with its last byte `60` -> `61`. Also `70`, the first bit left. |
| R16 | Coded literals (l. 381) | "has literals whose codes take `bits` bits, and not `8 * s[j] - 8 < bits <= 8 * s[j]`" | upper half: `bits > 8 * s[j]` for a stream `j` with literals | In a coded block of 18 bytes or more with a stream of `s[j] >= 2`: lower `s[j]` by 1 and take out that stream's last byte. |
| R17 | Coded literals (l. 381) | the same sentence | lower half: `bits <= 8 * s[j] - 8` for a stream `j` with literals | C with `s[0]` = 2 and a byte `00` after the first `z`: `55 15` -> `56 15`, `len` = 18. |
| R18 | Coded literals (l. 383) | "has literals, and a bit after the last code in the stream's last byte is not 0;" | such a bit is 1 | C with the lowest bit of one `z` set. |
| R19 | Coded literals (l. 384) | "has no literals, which are streams `n` to 7 when `n < 8`, and `s[j]` is not 0." | `n < 8`, and `s[j] != 0` for a `j >= n` | C with `s[7]` = 1 and a byte `00` after the last `z`: `55 15` -> `55 55`, `len` = 18. |

## Implied rules

None of these needs a check of its own in a decoder that has R1 to R19. They are cases to test, and a writer must keep them.

| ID | section | sentences it follows from | the rule: invalid if | example |
| --- | --- | --- | --- | --- |
| I1 | Decoding | implied: "if n - used == BLOCK - \|out\|", R8, R11, "`last` is 1". Stated as a consequence in l. 369: "a valid block has `n >= 1`" | `n = 0` in either layout. `ll > 0` breaks R8; `ll = 0` leaves `\|out\| = 0`, and every offset breaks R10 or R11, class 0 too (1 > 0) | `00 00` and any `B`, e.g. `00 00 33 f0 fe fb a0` |
| I2 | Decoding | implied: R10, R11, `\|out\| = ll` in the first sequence. Partly stated in l. 370: "the first match's offset is at most that sequence's `ll`" | `n < BLOCK` and the first sequence has `ll = 0`, or an offset above its `ll` | `02 00 61 62`, then an escaped token with `ll` = 0, class 0 |
| I3 | Decoding | implied: `ml >= 4` ("ml = mlf + 4"), R8, R12, all literals are needed (I4) | `BLOCK - 4 < n < BLOCK`: 4093 to 4095, or 16381 to 16383. Not the last sequence at the start, but no room for a match and all literals | `ff 0f`, 4095 literals, any `B` |
| I4 | Decoding | implied: the stop condition is an equality; `copy()` lowers `left` and `room` by the same number, a match lowers only `room`; R8, R9, R12 | `left > room` at any time, i.e. a match with `ml > room - left`. Every literal must end up in the block. R12 alone does not see it; the block fails later, at R9, R12 or R13 | A with a third literal: `03 00 61 62 63 33 f2 fe fb 60`. The match fills the block and one literal is left |
| I5 | Length values, Decoding | implied: R8, R12, `ll = 15 + value()`, `ml = 35 + value()`, I2, I3. Partly stated in l. 275 | `value()` for `ll` above `BLOCK - 19` (4077, 16365), or for `ml` above `BLOCK - 36` (4060, 16348). In 4 KiB so every `VAL` symbol 24 or 25, whatever its bits | A with `VAL` symbol 24 or 25 and its 12 or 13 bits in place of symbol 23 |
| I6 | Decoding, The bitstream of the sequences | implied: the stop comes before the first token if `n = BLOCK`; R14. And R13 if `n < BLOCK` | `n = BLOCK` and `B` is not empty; or `n < BLOCK` and `B` is empty | L with any one byte appended; `02 00 61 62` |
| I7 | Layout, The bitstream of the sequences | implied: R3, R6, R13, R14 | `len` is not exactly: start of `B` + (bits used in `B`, divided by 8 and rounded up). So neither a valid block with bytes appended nor one cut short is valid, for the same block size | A with any byte appended |
| I8 | Coded literals, Layout | implied: R16, R17, every code has 1 to 10 bits | with `c` literals in stream `j`, `c > 0`: `s[j] = 0`, or `s[j] > (10 * c + 7) div 8`. The field of `w` bits can hold larger numbers than `m`, e.g. 641 to 1023 for `n` = 4096: always invalid | `s[0]` = 3 in C, with two bytes `00` added |
| I9 | Offsets, Decoding | implied: R11, R12, `ml >= 4` | `off > BLOCK - 4`: `\|out\|` is at most `BLOCK - 4` when a match starts. Class 3 can write `BLOCK - 3` to `BLOCK - 1`, but never validly (see C50 in CLAIMS.md) | class 3 with `read(P)` = `BLOCK - 1`, anywhere |
| I10 | Coded literals | implied: the rules for the streams do not depend on the sequences | a fault in any stream makes the block invalid, also where the decoder has not copied that literal yet, or stops earlier for another reason | C with a padding bit of the last `z` set |
| I11 | Block size | implied: "The block size is not stored in the compressed block", and the rules with `BLOCK` and `P` | a block is valid or not only for a given block size. A read as 16 KiB is invalid (the match leaves 12288 bytes of room and the 5 bits left are far too few to fill it) | A read with `BLOCK` = 16384 |

## Valid, although one might expect otherwise

| ID | section | what is valid | follows from |
| --- | --- | --- | --- |
| V1 | Tokens | An escaped token that has a code of its own | "Any token can be sent escaped, also one that has a code of its own; it means the same." |
| V2 | Offsets | An offset in a longer class than needed: 2 in class 2 or 3, 8 in class 2, 3 or 5, or the last offset in a class other than 0 | No rule asks for the shortest. "one block can be written in many ways" |
| V3 | Offsets, Decoding | Class 0 in the first sequence, if `ll >= 1`: the offset is 1 | "The last offset starts as 1 for each block." |
| V4 | Decoding | A match with `off < ml`, which reads bytes it has written itself | "so it can repeat bytes it writes itself" |
| V5 | Decoding | `n = BLOCK` with an empty `B`, raw or coded: no token, no padding | "a block of literals only has `n = BLOCK` and no bits in `B`" |
| V6 | Decoding | A last sequence without literals: the last match ends the block | "A block whose last match reaches the end of the block ends with no literals left" |
| V7 | Decoding | A sequence that copies all literals left (`ll = left`) and still has a match; and sequences after it with `ll = 0` | R8 is `>`, not `>=`; the stop is only checked at the top of the loop |
| V8 | Decoding | `ll = 0` after a match, also with class 0, so one long match cut into several with the same offset | No rule against it |
| V9 | Decoding | `off = \|out\|` (a match from the first byte of the block), and `ml = room` | R11 and R12 are `>` |
| V10 | Coded literals | Coded literals with `n < 8`, the streams without literals having size 0 | R19 |
| V11 | Layout | Coded literals longer than raw ones would be, and a compressed block longer than `BLOCK` (L is 4098 bytes) | There is no upper limit for `len`; only the compressor avoids it |
| V12 | Layout | A raw block shorter than 17 bytes, e.g. A with 9 | `len < 17` is only "with coded literals" |
| V13 | Literals as deltas | `e = 1` (`t` from 8 to 15) in a block with one sequence or with at most 16 literals, where no literal is a delta | `t <= 15` is the only rule for it |
| V14 | Literals as deltas | `e = 1` after an offset that is not a multiple of 8: `x = 8`, whatever that byte is | "else `x = 8`" |
| V15 | The bitstream of the sequences | 0 to 7 bits left. 0 bits left needs no extra byte; 7 zero bits may be a code of `TOK`, but are not read | "fewer than 8 bits of `B` are left"; the stop comes before the token |
| V16 | The bitstream of the sequences, Coded literals | A decoder that looks ahead past the end of `B` or of a stream, as long as no bit there is needed | "A decoder may read zeros past the end"; "A decoder may read past the end of a stream" |
| V17 | Length values | `ll` = 15 and `ml` = 35 with `value()` = 0: these need the extra symbol, it can't be left out | "15: 15 or more", "31: 31 or more" |
| V18 | Literals as deltas | A second sequence that starts at `q` = 5, 6 or 7: its first 16 literals are also stored as they are, not only those of the first sequence | "if `q < 8` and `p < q + 16`" |
