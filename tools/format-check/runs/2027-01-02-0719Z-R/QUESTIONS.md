# Questions on seqlz.rst

**Q** = a place where I had to choose between two readings, or where seqlz.rst does not say what to do.
**H** = a place that is right, but took long to understand.

## Q1. Layout of a compressed block: the minimum of 17 bytes

> "with coded literals ``len < 17``, ``t > 15``, or ``3 + w + s[0] + ... + s[7] > len``."

- (a) `len < 17` is a rule of the format: such a block is invalid even if every other rule holds.
- (b) It is only a guard for a decoder that reads a fixed number of header bytes, and a short block that
  is otherwise consistent is still valid.

**Taken: (a).** It stands in the list under "A block is invalid if". It does change the result: nothing
else forbids a coded block of 2 literals and one long match, which is about 12 bytes. The number does
not follow from the layout (the header is at most 3 + 12 = 15 bytes), and no "Why:" explains it. No
other text, and not the example (raw literals), bears on it. The author may want to confirm it.

## Q2. (no heading in seqlz.rst covers it): `p` other than 12 or 14

> "seqlz is defined for blocks of 4 KiB and of 16 KiB, whatever the page size is." (Block size)

- (a) Other `p` cannot happen, so the behavior is free. (b) `cr_decode` must reject it.

**Taken: return -1** without touching `src` or `out`. BRIEF.md says `p` is 12 or 14; no block of another
size is defined by the format, and rejecting is the only choice that cannot write outside `out`.

## Q3. Interface: the directive to a file that is not here

> ".. kernel-doc:: include/linux/seqlz.h"

The section consists of this directive only. Whether that header states further conditions on a block
(e.g. a largest `len`) cannot be known from here.

**Taken: no further conditions**, as BRIEF.md says the linked files are not needed. A `len` that is too
large is already invalid by the end-of-bitstream rule.

## H1. Layout of a compressed block: `w`

> "A stream has at most every 8th literal, rounded up, of at most 10 bits each, and ``w`` is the number
> of bits of the largest size that gives"

It means: a stream holds at most `ceil(n / 8)` literals, so it is at most `m = ceil(ceil(n / 8) * 10 / 8)`
bytes, and `w` is the bit length of `m`. The formula below the sentence settles it. Two consequences:
`n = 0` gives `w = 0` (allowed here, invalid later in Decoding), and a size `s[j]` between `m + 1` and
`2^w - 1` can be written but needs no rule of its own, the stream rules of "Coded literals" reject it.

## H2. Literals as deltas: which literals are stored as they are

> "the stored byte as it is, if ``q < 8`` and ``p < q + 16``"

`q` is fixed for the whole run of literals and `p` moves, so a run that starts in the first 8 bytes has
its first 16 literals plain and the rest deltas, and a run that starts at byte 8 or later is all deltas.
For `q < 8`, `last <= q` can't be a multiple of 8, so from byte `q + 16` on `x` is 8.

## H3. Decoding: more literals left than bytes left

> "if n - used == BLOCK - |out|:                the last sequence"

A match can leave fewer bytes in the block than there are literals left. The test is `==`, so the loop
goes on to read a token. Such a block can never become valid (`ll` is bounded by both, and every match
only widens the gap), so the pseudocode is right as written.
