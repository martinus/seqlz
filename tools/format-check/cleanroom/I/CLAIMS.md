# Numbers and statements in format.md that could be wrong

Taken from format.md only; `tables/` was not opened and nothing was run. "l. 86" is a line of format.md.

The last column says how to check a claim and, where the file alone is enough, what came out by hand:

- **holds**: follows from the rules, derived by hand.
- **WRONG** / **loose**: does not follow as written / true, but not exact.
- **tables**: needs the table files. **outside**: needs the source, the training data or a measurement.

Found wrong or loose: **C14, C23, C35, C43, C50, C55, C59, C88**. Worth checking first of the open ones: **C18**.

## The idea, Notation, Block size

| ID | section | sentence | how to check |
| --- | --- | --- | --- |
| C1 | Status (l. 35) | "`src/` does blocks of 4 KiB only, with any page size, and the zram backend is for 4 KiB pages only." | outside: source |
| C2 | Status (l. 36) | "Blocks of 16 KiB are read by the two reference decoders, and a prototype of the codec wrote and read them" | outside: give the reference decoders the 16 KiB example |
| C3 | Status (l. 36, in the link) | "nothing lost at 4 KiB, 16 KiB 6 to 10% smaller than four blocks" (from the link's anchor) | outside: measurement |
| C4 | The idea (l. 43) | "The last sequence has literals only, the ones left, and no bits" | holds: the stop comes before any read |
| C5 | The idea (l. 46) | "*Why:* a block is too small to carry tables of its own." | outside: measure blocks with their own tables |
| C6 | Notation (l. 57) | "`read(3)` of the bits 1, 1, 0 is the number 6" | holds: 4 + 2 + 0 |
| C7 | Block size (l. 65) | "Both have the same layout and the same tables." | holds, no rule depends on the block size except through `BLOCK` and `P` |
| C8 | Block size (l. 68) | "Two numbers in this document depend on it" | holds for the rules. Other numbers that differ come from these two (the largest `w`, the example) |
| C9 | Block size (l. 72) | "`P` \| 12 \| 14 \| log2 of the block size", "`BLOCK` \| 4096 \| 16384" | holds: 2^12 = 4096, 2^14 = 16384 |
| C10 | Block size (l. 75) | "tables trained on blocks of 16 KiB made those only 0.6% to 1.6% smaller" | outside: measurement |

## Layout of a compressed block

| ID | section | sentence | how to check |
| --- | --- | --- | --- |
| C11 | Layout (l. 84) | "15 bits could count up to 32767, but a block has at most `BLOCK` literals" | holds: 2^15 - 1 |
| C12 | Layout (l. 86) | "So 16 KiB is the largest block size that this header can hold." | holds for powers of two: a block of 32 KiB of literals needs `n` = 32768, one more than fits. It follows from the 15 bits, not from the sentence before it about `n > BLOCK`, as "So" suggests |
| C13 | Layout (l. 83) | "`h & 0x8000` (bit 7 of byte 1)" | holds: little endian, bit 15 |
| C14 | Layout (l. 94, 104) | size of `B`: "up to `len`" | loose: as a size it is `len - 2 - n`, or `len - 3 - w - s[0] - ... - s[7]`. "up to `len`" is where it ends. See Q1 |
| C15 | Layout (l. 109) | "A stream has at most every 8th literal, rounded up, of at most 10 bits each" | holds if C29 does: stream 0 has `(n + 7) div 8` literals, the others no more |
| C16 | Layout (l. 110) | "`w` is the number of bits of the largest size that gives" | holds: the smallest `w` with `2^w > m` is the bit length of `m` |
| C17 | Layout (l. 117) | "1000 literals are at most 125 per stream, `m = 157` bytes, `w = 8`"; "4096 literals has `m = 640`, `w = 10`, one of 16384 literals `m = 2560`, `w = 12`" | holds: 1257 div 8 = 157 < 256; 5127 div 8 = 640 < 1024; 20487 div 8 = 2560 < 4096; one bit less is too few each time |
| C18 | Layout (l. 135) | "The compressor never writes one that short." | outside: source. By hand it depends on what "35 bytes less" counts. A block with `n >= 8` has 8 streams of at least 1 byte, and a 4 KiB block with so few literals needs 2 bytes or more of `B`. If the estimate counts byte 2, the sizes and whole stream bytes, then `n >= 47`, `w` = 4, and the shortest is 3 + 4 + 8 + 2 = 17, exactly the limit. If it counts only the bits of the codes, `n` = 40 with codes of 1 bit saves 35, and 3 + 3 + 8 + 2 = **16 would be possible**. And it is an estimate from every 7th literal, which "can be wrong". Look for an explicit check in the source, and for 1-bit codes in `LIT` |
| C19 | Layout (l. 134) | "*Why 17:* a decoder can then load each size with a 4-byte load and no other check; with `w = 12` the last load ends at byte 17" | holds: `s[7]` starts at bit 84, byte 3 + 10 = 13, the load takes bytes 13 to 16. It ends before byte 17. Smaller `w` end earlier (`w` = 10: bytes 11 to 14), and a size never spans more than 4 bytes |
| C20 | Layout (l. 118) | "the `w` that fits the sizes a block really has would be 0.6 bits less on average, so 0.6 bytes per block" | the step from bits to bytes holds: 8 sizes, 1 bit each, 1 byte. 0.6 itself: outside, measurement |
| C21 | Layout (l. 122) | "8 sizes of `w` bits fill exactly `w` bytes" | holds: `8 * w` bits |
| C22 | Layout (l. 127) | "so `start[0] = 3 + w`" | holds: an empty sum |
| C23 | No version in the block (l. 468) | "The values of byte 2 above 15 are invalid now and free for a format that has to tell itself apart." | WRONG as written: only with coded literals. In a raw block byte 2 is the first literal, and any value is valid (A has `61`) |
| C24 | Layout (l. 127) | "8 streams are 8 chains, which a CPU works on side by side" | outside: measure 1 stream against 8 |

## Prefix codes and tables

| ID | section | sentence | how to check |
| --- | --- | --- | --- |
| C25 | Prefix codes (l. 142) | "with the three symbols A, B, C and the codes `0`, `10`, `11`, the bits `0 11 10` are A C B" | holds |
| C26 | Prefix codes (l. 156) | "the lengths A 1, B 2, C 2 give A the number 0, B 2 and C 3" | holds: `first[2] = (0 + 1) * 2 = 2` |
| C27 | Prefix codes (l. 145) | "follow from the lengths, as in deflate (RFC 1951, section 3.2.2)" | compare with the RFC (not done, the brief excludes other texts). Within the file, "`count[0]` is taken as 0" has no effect: `first[l]` starts from `first[1] = 0` and uses `count[1]` and up |
| C28 | Prefix codes (l. 159) | "Every table is **complete**: [...] `2^-l` summed over all codes is exactly 1." | tables: sum for `TOK`, `VAL` and each of the 8 literal tables |
| C29 | The tables (l. 179) | "`TOK` \| 3073 \| 11 bits", "`VAL` \| 26 \| 8 bits", "literal tables 0 to 7 \| 256 each \| 10 bits" | tables: file sizes 3073, 26 and 2048, and the largest length in each. The symbol counts agree with the rules: 3072 tokens + escape; 16 + 10 value symbols |
| C30 | Prefix codes (l. 160) | "Then every long enough string of bits starts with exactly one code, and a decoder never meets bits that are no code." | holds if C28 does. At the end of `B` or of a stream a code can be cut off: R13, R16 |
| C31 | The tables (l. 185) | "with one each, blocks were 0.03% smaller, and a decoder has 512 bytes more of tables" | 0.03%: outside. 512 agrees with 2^8 entries of 2 bytes; check the entry size in the source |
| C32 | The tables (l. 184) | "`VAL` codes the lengths `ll` and `ml` of a sequence when they are too large for a token." | holds, but it codes `ll - 15` and `ml - 35`, not the lengths themselves |
| C33 | Where the tables come from (l. 223) | the three SHA-256 of `TOK`, `VAL`, `LIT` | tables: `sha256sum` of the three files |
| C34 | Where the tables come from (l. 210) | "counted on 1 091 983 pages", "200 000 pages of its zram dump of 28th September 2026", "each literal table's over 11 727 pages or more" | outside: training data. No contradiction: 8 * 11 727 < 1 091 983 |
| C35 | Where the tables come from (l. 212) | "The counts can't give those back: they are sums over all pages" | loose: a page can't be rebuilt from sums, but "over all pages" is true only for the tokens and value symbols; each literal table's counts cover only its own pages, as the same sentence goes on to say |
| C36 | Where the tables come from (l. 204) | "turns the counts into the tables in `src/`, and `tools/seqlz-ref/check.sh` checks in CI that they are its output, byte for byte" | outside: run the generator, compare |

## Bitstream, length values, tokens

| ID | section | sentence | how to check |
| --- | --- | --- | --- |
| C37 | The bitstream (l. 255) | "the result is the same as checking at every read" | holds for valid or invalid: a block that needed such a bit fails at the end or before. Test: two decoders, one of each kind, on cut blocks |
| C38 | The bitstream (l. 249) | "in a table indexed by them each code's entries are one range [...]; read the other way round, the entries of a code are spread over the whole table" | holds: a code of `l` bits is the top bits of `2^(max - l)` indexes in a row; in the other order they are `2^l` apart |
| C39 | The bitstream (l. 253) | "fewer than 8 bits of `B` are left, all in its last byte" | holds, if `B` is not empty. See Q4 for an empty one |
| C40 | Length values (l. 262) | "a number from 0 up to 16383" | holds: symbol 25 gives at most 2^13 + 8191 |
| C41 | Length values (l. 271) | "The symbols 16 to 25 stand for the ranges `[2^b, 2^(b+1))` with `b = s - 12`, i.e. 16 to 31, 32 to 63, and so on up to 8192 to 16383" | holds: `b` from 4 to 13, no gap after value 15 |
| C42 | Length values (l. 272) | "100 is in `[64, 128)`, so `b = 6`, the symbol is 18, and `read(6)` gives `100 - 64 = 36`" | holds |
| C43 | The bitstream (l. 257) | "this is what tells a damaged block from a valid one, at one compare per block" | WRONG as a general statement: many damaged blocks stay valid, e.g. A with a literal changed, `61` -> `63`. It finds some of the damage. To check: flip each bit of many blocks and count how many still decode |
| C44 | Length values (l. 273) | "The largest value a block needs is `ll - 15` of `BLOCK - 4` literals before a block's only match, `BLOCK - 19`." | holds: 4077 and 16365. For `ml` it is less: `BLOCK - 1 - 35` = `BLOCK - 36` |
| C45 | Length values (l. 274) | "So the symbols 24 and 25, for 4096 and more, only occur in blocks of 16 KiB." | holds: 4077 < 4096. And both can occur in 16 KiB |
| C46 | Length values (l. 276) | "the length they give is longer than the block, which makes it invalid" | holds: at least 15 + 4096 |
| C47 | Tokens (l. 289) | "16 * 32 * 6 = 3072 tokens"; `c` is "0 to 5" | holds: 3071 >> 9 = 5; with the escape 3073 symbols |
| C48 | Tokens (l. 294) | "*Why:* there are only 2048 codes of 11 bits, fewer than the 3072 tokens, and most tokens are rare, so only the frequent ones have a code." | 2^11 = 2048 holds. tables: count the lengths above 0 in `TOK`, it must be at most 2048, and the escape must have one |
| C49 | Tokens (l. 291) | "matches of 3 bytes at the last offset would make a block about 1.5% smaller for 8% more sequences" | outside: measurement |

## Offsets, decoding

| ID | section | sentence | how to check |
| --- | --- | --- | --- |
| C50 | Offsets (l. 320, 324) | class 3: "1 to `BLOCK - 1`", with "The last column has the offsets of a valid block" | WRONG at the top end: a match has at least 4 bytes, so `\|out\| <= BLOCK - 4` when it starts, and `off <= \|out\|`. A valid block has at most `BLOCK - 4` (4092, 16380). `BLOCK - 1` is what the bits can send |
| C51 | Offsets (l. 318) | class 1: "2"; class 2: "1 to 255"; class 4: "8 to 248, multiples of 8"; class 5: "8 to 2040, multiples of 8" | holds: 31 * 8 = 248, 255 * 8 = 2040, without 0. All fit in a 4 KiB block |
| C52 | Offsets (l. 325) | "an offset of 0, which classes 1 to 5 give for offset bits of 0" | holds. Class 0 never gives 0: `last` starts as 1 and is only used again after R10 |
| C53 | Offsets (l. 311) | "Offset 2, at which 16-bit values repeat, is with 8 the most frequent offset other than the last one" | outside: count the offsets on the training pages |
| C54 | Decoding (l. 358) | "with `off = 1` and `ml = 10` it repeats the last byte 10 times" | holds |
| C55 | Decoding (l. 358) | "A block copy like `memcpy` gives other bytes when `off < ml`." | loose: it can give other bytes. It need not, when the bytes in `out` are already there by chance or `memcpy` copies forward in small steps |
| C56 | Decoding (l. 361) | "once the literals left are as many as the bytes the block still needs, no match can follow" | holds: a match of 4 or more would leave too little room for the literals (I4) |
| C57 | Decoding (l. 364) | "a block of literals only has `n = BLOCK` and no bits in `B`" | holds: and with `n < BLOCK` there must be a match |
| C58 | Decoding (l. 364) | "Every sequence before the last writes at least 4 bytes" | holds; the first one at least 5, it needs a literal |
| C59 | Decoding (l. 365) | "a decoder stops after at most `BLOCK / 4 + 1` sequences, also on blocks that are not valid" | loose, by one: the first sequence writes at least 5 bytes, so at most `BLOCK / 4 - 1` complete sequences fit, and with the one after them it is `BLOCK / 4` (1024, 4096) |
| C60 | Decoding (l. 366) | "a token for the last sequence would only say what the decoder knows already, in about 1.2 bytes per block" | first half holds. 1.2: outside, measurement |
| C61 | Decoding (l. 369) | "a valid block has `n >= 1`, because the first match needs a byte before it" | holds: I1. A block of literals only has `n = BLOCK` |
| C62 | Decoding (l. 370) | "the first match's offset is at most that sequence's `ll`" | holds: I2 |

## Coded literals, deltas

| ID | section | sentence | how to check |
| --- | --- | --- | --- |
| C63 | Coded literals (l. 381) | "`8 * s[j] - 8 < bits <= 8 * s[j]`: the codes end in the stream's last byte" | holds |
| C64 | Coded literals (l. 384) | "has no literals, which are streams `n` to 7 when `n < 8`" | holds: stream `j` is empty exactly if `j >= n` |
| C65 | Coded literals (l. 386) | "A decoder may read past the end of a stream, the next stream's bytes or zeros, if it checks these rules; the result is the same." | holds: if the codes pass the end, `bits > 8 * s[j]`, whatever was read there. Test with R16 |
| C66 | Literals as deltas (l. 400) | "`copy(ll)` comes before `last = off`, so a sequence's literals use the offset of the sequence before" | holds from the pseudocode |
| C67 | Literals as deltas (l. 401) | "the last sequence's literals the offset of the last match, 1 in a block without one" | holds |
| C68 | Literals as deltas (l. 402) | "In a valid block `last` is never 0 and never more than `q`, or it is the 1 of the start, so the byte `x` before `p` is always there." | holds: `q >= 8`: `x` is 8 or `last`, both at most `q`. `q < 8`: deltas only from `p >= q + 16`, and `last <= q < 8` is no multiple of 8, so `x = 8` |
| C69 | Literals as deltas (l. 411) | "With `x` at least 8, the bytes that 8 deltas are to are all written before them" | holds: `p + 7 - x < p` |
| C70 | Literals as deltas (l. 412) | "It can also undo 16 for every sequence, however many literals that has." | holds in the sense that no byte before the block is read (`q >= 8`, `x <= q`), in two steps of 8 if `x = 8`. The buffers need room past their ends. See Q9 |
| C71 | Literals as deltas (l. 412) | "For a sequence that starts before byte 8 some of them would need a byte before the block" | holds: with `x = 8` the literals at `p < 8`, and every such sequence has one. `q` can only be 0, 5, 6 or 7 |
| C72 | Literals as deltas (l. 407) | "As deltas, such literals are many zeros and few other values, which the literal tables code in fewer bits." | outside: measurement. tables: some table should have a short code for byte 0 |

## Example

Every row was worked out by hand from the bytes; the codes themselves need the tables.

| ID | section | sentence | how to check |
| --- | --- | --- | --- |
| C73 | Example (l. 418) | "The 9 bytes `02 00 61 62 33 f2 fe fb 60` are a 4 KiB block of `ab` 2048 times" | holds, if C76 and C78 do: 2 + 4094 = 4096. Test: decode |
| C74 | Example (l. 420) | "`h = 2`, raw literals, `n = 2`; then the literals `61 62`, `a` and `b`" | holds |
| C75 | Example (l. 421) | "40 bits" | holds: 5 bytes; 4 + 12 + 1 + 7 + 11 + 5 = 40 |
| C76 | Example (l. 425) | "`0011` \| `symbol(TOK)` = 3072" | tables: `TOK[3072]` = 4 and its code is number 3. As 3072 is the last symbol, the codes of up to 4 bits must fill exactly 4 of the 16 bit strings of 4 bits |
| C77 | Example (l. 425) | "the token has no code of its own" | tables: `TOK[1010]` = 0 |
| C78 | Example (l. 429) | "`1111110` \| `symbol(VAL)` = 23, `b = 11`" | tables: `VAL[23]` = 7, code number 126. 23 - 12 = 11 holds |
| C79 | Example (l. 426) | "`001111110010` \| `read(12)` = 1010 \| `ll = 2`, `mlf = 31`, class 1" | holds: 2 + 31 * 16 + 1 * 512 = 1010 = 0x3f2 |
| C80 | Example (l. 427) | "`read(1)` = 1 \| `off = 1 * 2 = 2`" | holds |
| C81 | Example (l. 430) | "`11111011011` \| `read(11)` = 2011 \| `ml = 35 + 2^11 + 2011 = 4094`" | holds: 2047 - 32 - 4 = 2011; 35 + 2048 + 2011 = 4094 |
| C82 | Example (l. 434) | "A 16 KiB block of `ab` 8192 times is `02 00 61 62 33 f2 ff ff 6c`. It differs from the match's length on" | holds, if C83 does: 2 + 16382 = 16384; the first bit that differs is the last one of byte 6, in the symbol |
| C83 | Example (l. 435) | "`11111111` is `symbol(VAL)` = 25, `b = 13`" | tables: `VAL[25]` = 8, code number 255. With C78 and C28 exactly two symbols then have 8 bits |
| C84 | Example (l. 435) | "`1111111011011` is `read(13)` = 8155, so `ml = 35 + 2^13 + 8155 = 16382`, and 2 bits are left, `00`" | holds: 8191 - 32 - 4 = 8155; 35 + 8192 + 8155 = 16382; 4 + 12 + 1 + 8 + 13 + 2 = 40 |

## What the compressor writes, No version, How this file was checked

| ID | section | sentence | how to check |
| --- | --- | --- | --- |
| C85 | What the compressor writes (l. 445) | "each offset with class 0 when it is the last one, else the class with the fewest offset bits that holds it"; "the escape only for a token without a code" | outside: parse its blocks. Classes 2 and 5 both have 8 bits, but class 4 comes before both for the offsets they share (8 to 248), so there is no tie |
| C86 | What the compressor writes (l. 448) | "at least 1/16 of `n` and 35 bytes less than raw ones, by an estimate from every 7th literal"; deltas at "more than 12 bytes less" | outside: source; blocks on both sides of each limit |
| C87 | What the compressor writes (l. 454) | "a block with more than 3824 literals without its matches: all its bytes as one run of literals" | outside: blocks with 3824 and 3825 literals. Then `n` is never 3825 to 4095 in its blocks |
| C88 | What the compressor writes (l. 450) | "The estimate can be wrong, the few blocks where it is stay as they are" | loose together with "coded literals only where they take at least 1/16 of `n` and 35 bytes less": the "only" is about the estimate, not about the bytes written |
| C89 | What the compressor writes (l. 456) | "The compressor needs a buffer of two blocks, which every compressed block fits, and never fails." | the bound holds for every valid block: a literal costs at most 10 bits, a match of 4 bytes at most 30 (escape 4 + 12, offset 14), with long lengths spread over more bytes, always below 16 bits per byte written, and the header and padding are about 20 bytes. "never fails": outside |
| C90 | No version in the block (l. 462) | "zram keeps its pages only while the kernel that wrote them runs"; "which zram does not do" | outside: kernel source, for the version it goes into |
| C91 | How this file was checked (l. 486) | "On 2nd November 2026 [...] 25 billion inputs on x86-64, 32-bit x86 and s390x, no difference. On the way 26 places of this file changed" | outside: format-check-results.md. It is about an older format, as the file says |
| C92 | How this file was checked (l. 478) | "`test/seqlz_ref_test.cpp` checks the examples above, [...]"; "has a valid and an invalid block for each rule of the clean-room list of rules" | outside: compare the tests with RULES.md. R2 and R9 can't be broken alone |
| C93 | How this file was checked (l. 491) | "the length values got two more symbols, for blocks of 16 KiB" | agrees with C45: symbols 24 and 25, 26 in all |
