# Questions about format.md

Each entry is either **choice** (two readings, or the text does not say) or **slow** (right, but it took
a second look). "Decided by" says whether other text in format.md settles it.

## 1. choice: `w` when `n` is 0

- Section: Layout of a compressed block
- Sentence: "`w` = the smallest number with 2^w > m"
- Readings: with `n = 0`, `m = 0`, so `w = 0` (2^0 = 1 > 0) if 0 counts as a number here, or `w = 1` if a
  field must have at least one bit.
- Taken: `w = 0`, the literal reading. The tests can't tell: a block with `n = 0` is never valid.
- Decided by: no text, but "a valid block has `n >= 1`" (Decoding) makes it harmless.

## 2. choice: class 0 in the first sequence

- Section: Offsets
- Sentence: class 0 can send "the offset of the sequence before"
- Readings: the first sequence has no sequence before it, so class 0 there is invalid; or it means offset 1.
- Taken: offset 1, valid if `ll >= 1`.
- Decided by: yes, "The last offset starts as 1 for each block" under the table, and `last` is 1 in Decoding.

## 3. choice: is a sequence sent in a longer way than needed valid?

- Sections: Tokens, Offsets
- Sentence: "Any token can be sent escaped, also one that has a code of its own; it means the same."
- Readings: that permission is given for the escape only. For offsets nothing similar stands next to the table
  of classes: offset 2 by class 2, offset 8 by class 3, or an offset equal to the last one by class 1 to 5
  could be valid or not.
- Taken: all valid.
- Decided by: yes, but elsewhere: the column "offsets it can send" overlaps between classes, Decoding has no
  such check, and "What the compressor writes" says "any block that decodes is fine, and one block can be
  written in many ways". That last section is "not part of the format", so a sentence at Offsets would help.

## 4. choice: order of the extra fields of a token

- Section: Tokens, Offsets, Length values
- Sentence: "each class reads its **offset bits** and turns them into the offset"
- Readings: these sections do not say in which order the offset bits, the value of `ll` and the value of `ml`
  follow the token. The natural guess from "`ll`, `ml` and `off`" (The idea) is the offset last.
- Taken: token, offset bits, `value()` of `ll`, `value()` of `ml`.
- Decided by: yes, only by the pseudocode in Decoding. The example confirms offset before `ml`, but has no
  `value()` for `ll`, so nothing but the pseudocode confirms that place.

## 5. choice: may the literals left exceed the bytes left?

- Section: Decoding
- Sentence: "if n - used == BLOCK - |out|: the last sequence"
- Readings: only equality is named. If more literals are left than bytes, that could be invalid at once, or
  decoding goes on.
- Taken: go on, as the pseudocode does. The result is the same: a sequence uses up as many literals as it
  writes literal bytes, and its match only makes the gap larger, so the two never become equal and some
  check fails.
- Decided by: yes, the pseudocode.

## 6. choice: a token after the point where the last sequence starts

- Section: Decoding
- Sentence: "once the literals left are as many as the bytes the block still needs, no match can follow"
- Readings: a consequence of the rules, or a check of its own, e.g. if more tokens follow in `B`.
- Taken: no extra check. Decoding stops there, and what follows is judged by "fewer than 8 bits of `B` are
  left, all in its last byte, and they are 0".
- Decided by: yes, the pseudocode's line "at the stop". So a block of literals only with a single byte 0 in
  `B` is invalid, which "no bits in `B`" also says.

## 7. choice: a stream that has literals, and `s[j] = 0`

- Section: Coded literals
- Sentence: "has literals whose codes take `bits` bits, and not `8 * s[j] - 8 < bits <= 8 * s[j]`"
- Readings: with `s[j] = 0` the left side is -8, or a huge number in the unsigned arithmetic of C.
- Taken: ordinary integers, as everywhere in the file.
- Decided by: no text, but it does not matter: `bits >= 1` fails `bits <= 0` in any case.

## 8. slow: `w` is bytes in one column and bits in the next

- Section: Layout of a compressed block
- Sentence: "| 3 | `w` | `s[0]` to `s[7]`, the size of each literal stream, `w` bits each |"
- It looks like an error at first. It is right: 8 sizes of `w` bits are `w` bytes, as a later paragraph
  says. That `s[j]` itself counts bytes follows only from "Sizes are in bytes unless they say bits".

## 9. slow: coded blocks shorter than 17 bytes that are otherwise right

- Section: Layout of a compressed block
- Sentence: "with coded literals `len < 17`"
- It reads like a hint for the implementation, because its "Why" speaks of 4-byte loads, but it is a rule: a
  block with 1 coded literal and a few matches can be complete in fewer bytes, and is invalid. My own
  writer of random test blocks made such blocks and expected them to be valid. The list under "A block is
  invalid if" decides it. "Also if everything else is right" would help there.

## 10. slow: which `last` the deltas use

- Section: Literals as deltas
- Sentence: "`last` the offset of the sequence before, 1 for the first"
- Right, and the same section explains it, but this sequence's offset is read before `copy(ll)` and becomes
  `last` after it. A decoder that sets `last` when it reads the offset is wrong. The pseudocode decides it.

## 11. slow: a sequence that starts before byte 8 and has more than 16 literals

- Section: Literals as deltas
- Sentence: "the stored byte as it is, if `q < 8` and `p < q + 16`"
- The bound is relative to `q`, not to the block, and it is 16 although 8 would be enough to have a byte to
  refer to. With `q = 7`, bytes 7 to 22 are as they are and byte 23 is a delta to byte 15. "its first 16 are
  stored as they are" confirms it, but stands in a "Why", so it is not part of the format. Both examples
  have raw literals; one with coded literals and deltas would help most.

# Not about format.md but about BRIEF.md (not counted)

- `p` other than 12 or 14 is not specified. `cr_decode()` returns -1.
- "at least ten thousand blocks per second": not said for which blocks, or in which of the builds.
  `make test` prints the numbers. Under MemorySanitizer, a mix of valid and damaged blocks is faster than
  that, large valid blocks alone are slower.
