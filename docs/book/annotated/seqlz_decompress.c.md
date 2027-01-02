# src/seqlz_decompress.c

This is what runs when a program touches a page that was swapped out. The program stands still until the
page is back, so this is the code where time matters most.

The work itself is simple. For each sequence, look up a token, copy a few literals, copy a match. Doing
this is fast. What takes time is waiting: for a branch that was guessed wrong, for memory that is not in
the cache. So most decisions in this file are about not having to wait, and three ideas come up again
and again:

- **Copy too much.** Copying exactly 3 bytes needs a branch that depends on the data. Copying 16 bytes
  doesn't, and the 13 bytes too many get overwritten by what comes next.
- **Check once.** The loop has a [fast path](#b506) and a [slow path](#b566). The fast path is only
  taken when there is enough room for the most it could possibly do, and it checks that for two sequences
  at a time.
- **Start loading early.** The tables are prefetched before they are needed, and the next token is
  looked up before the copies of the current one.

C wants a function to be defined before it is used, so the file is upside down. To read it from the top:

1. [`seqlz_decompress()`](#b610), the function zram calls.
2. [`decode_block()`](#b397): the header, [the literals](#b428), and [the limits](#b451) of the fast path.
3. The loop: [escape](#b477), [offset](#b494), [fast path](#b506), [slow path](#b566), [end](#b591).
4. The helpers: [`copy_match_fast()`](#b255), [`fast_room()`](#b336), [`next_token()`](#b369),
   [`copy_literals()`](#b37), [`copy_match()`](#b96), the [deltas](#b208), and the [bit reader](#b138).

If you prefer to see it running: the step-through at [the loop](#b477) shows the real `decode_block()`
on two pages, one statement at a time.
@more {#ch-decode--safety} Why no input can make it read or write out of bounds
A decoder in the kernel must be safe for any input, not only for what the compressor writes. Memory can
be damaged, and somebody may try to construct a page that does harm. Such a page may decode to garbage
or be rejected, but it must never touch memory outside its buffers, and never take forever.

Here is the argument, for any bytes and any `src_len`:

- **Reading the input.** The header is read after `src_len >= 2` was checked, raw literals after
  `2 + n_lit <= src_len`. The bit reader loads 8 bytes only when 8 are left, and otherwise goes byte by
  byte. Coded literals have [their own argument](#ch-literals-dec--safety).
- **Reading the literals.** The fast path always reads 16 bytes, and is taken only when at least 16 are
  readable. The slow path checks first.
- **Reading the tables.** There is nothing to check. 11 bits can only be an index below 2048, and that's
  how large the table is. An escaped token's number is checked before it is used.
- **Reading the page, for a match.** Each match is checked for `1 <= off <= d - dst`, so it starts
  inside of what is already written.
- **Writing the page.** The fast path writes at most {{ch14.cmf.max_write}} bytes and needs
  {{ch14.room.page}} bytes of room to be taken ([the rooms](#ch-decode--rooms)). The slow path checks
  the length of each copy.
- **Time.** Each round of the loop writes a match of at least 4 bytes, so after {{ch14.max_rounds}}
  rounds the page is full.
- **Things C does not define.** No shift is by 64 or more, and no pointer is ever made that points
  outside of its buffer, also not one that is only compared.
@assert ch14.max_rounds == 1024

An argument like this can be wrong, so there are other checks too. [Fuzzers](#ch-zram-glue--fuzzing) ran
for billions of inputs with sanitizers that report each wrong access. They also compare the result with
a second decoder, which was written only from the text of the format's specification
([plan.md](https://github.com/martinus/seqlz/blob/main/docs/plan.md#phase-4-reference-implementation-format-spec-fuzzing-20-weeks)).

And what is the slowest page somebody could make? One with very short matches, where each token is
escaped. How much slower it is than normal pages was searched for with a program, for `lz4` as well, and
for both it is about the same factor
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#the-worst-case-the-slowest-pages-found-cost-13-times-the-p99-of-real-ones-as-for-lz4)).
@end
@more {#ch-decode--limits} Where time is still lost
Mostly in mispredicted branches. A benchmark that decodes the same page twice in a row does not show
them, because the CPU has just learned this page. In a swap-in each page is new
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/page-fault.md#the-decoder-in-a-fault-found-110-branch-mispredictions-per-page-that-a-decode-of-the-same-page-before-hides)).

The two largest that are left:

- [The condition of the fast path](#b506). It goes wrong for sequences with a length value, and which
  ones have it depends on the data. Four ways around it were tried, all were slower
  ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#the-fast-paths-condition-its-22-misses-per-page-are-the-length-values-four-ways-around-them-slower-not-kept)).
- [The test `off >= 8`](#b255) when a match is copied. One copy that works for all offsets has no
  branch, but it needs so many more instructions that it takes longer
  ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#the-offset-below-8-one-copy-for-every-offset-saves-12-misses-per-page-and-costs-more-not-kept)).
@end

## Copies

@@ 1-10
The whole file has just one function that is visible from outside, `seqlz_decompress()` at the end. All
others are inlined into it.

@@ 11-36
@anchor ch-dec-basics
Two ways to copy a few bytes, and it matters which one is used where.

A match can overlap with itself. With offset 10 and length 16, the last 6 bytes to copy are bytes that
this same match has just written. `copy8()` loads and then stores, so two of them in a row do the right
thing: the second one sees what the first has written. `copy16()` loads everything first. That's fine
for literals, which come from another buffer, and wrong for such a match.
@more {#ch-dec-basics--copies} The match with offset 10, both ways
The page has `0123456789`, and the match with offset 10 and length 16 has to add `0123456789012345`.

| copy | loads | stores at | gives |
| --- | --- | --- | --- |
| first `copy8()` | `d - 10` to `d - 3`: `01234567` | `d` | `01234567` |
| second `copy8()` | `d - 2` to `d + 5`: `89` and the `012345` just stored | `d + 8` | `89012345`, right |
| one `copy16()` instead | `d - 10` to `d + 5`, before anything is stored | `d` | its last 6 bytes are what was at `d` to `d + 5` before: wrong |

**Why not use `copy16()` when the offset is 16 or more?** Then nothing overlaps, and it would be
correct. But it would not be faster. In C it is two loads and two stores either way. And one would have
to check the offset first, a branch that depends on the data, and often guessed wrong ([chapter
3](#ch-cpu--branches)).

::: cpu A load right after a store to the same bytes
A store does not go into the cache immediately. It first waits in a small buffer. When the next load
wants exactly these bytes, the CPU can hand them over directly from there, this is called **store
forwarding**. But for offsets from 9 to 15 the load wants a few bytes from the last store and a few
older ones. Most CPUs can't put that together and wait until the store is done. `lz4` has the same
problem
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#zram-prefetch-the-compressed-data-before-decompression)).
For offsets below 8 there is a better way, [`repeat_pattern()`](#b75).
:::
@end

@@ 37-68
This is the copy of the literals in the slow path. The fast path has a single `copy16()` instead.

If there is room it copies 16 bytes at a time, also when fewer are needed, a [wild
copy](book:#ch-cpu--wild-copy). Only at the very end of a buffer it goes byte by byte.

There are two ends to watch. `d_end` is the end of the page we write to. `lit_bound` is how far we are
allowed to read, and this is more than there are literals: behind them there is either the bitstream or
[16 bytes of zeros](#ch-decode--lit-bound). Reading them does no harm, as they get overwritten.
@more {#ch-dec-basics--literals} Why copying 16 bytes is faster than copying 3
To copy exactly 3 bytes you need a loop that runs 3 times. For the next sequence it's 1, then 7, then 2.
The CPU has to guess each time when the loop ends, and it will often be wrong. A wrong guess costs much
more than copying a few bytes too many.

`copy16()` is always two loads and two stores. There is nothing to guess. Most sequences have fewer than
16 literals, so for them this is all.
@end

@@ 69-74
How far can we go with a register that has a repeated pattern? With offset 3 the register has
`abcabcab`. Written at `d`, it fits again at `d + 6`, where the pattern starts with `a` again. At
`d + 8` it does not fit, there a `c` is needed.

So it is the largest multiple of the offset that is not above 8. One could calculate it, but a division
is slow and the table has only 8 bytes.

@@ 75-95
Offsets below 8 need something else, because even 8 bytes at a time would overlap. They are important: a
run of zeros is a match with offset 1.

The idea is to build 8 bytes of the pattern in a register, without a loop. Load the bytes before `d`,
use a mask to keep just the pattern, and then use a multiplication to place copies of it next to each
other.
@anim overlap What a match with offset 1, 2 or 3 writes
@more {#ch-dec-basics--pattern} `abc` with offset 3, step by step
How can a multiplication copy bytes? Multiplying by 1000 moves a decimal number by 3 digits, so
`123 × 1001001` is `123123123`. It is the same here, only with bytes instead of digits.

1. Load 8 bytes from `d - 3`. The first 3 are `abc`. The other 5 have not been written yet, whatever is
   there is garbage.
2. The mask `{{ch12.rep.3.mask}}` keeps the first 3. Little endian, that is the number `0x636261`.
3. Multiply by `{{ch12.rep.3.mul}}`, which has a 1 in bytes 0, 3 and 6. This gives
   `{{ch12.rep.3.prod}}`, the bytes `a b c a b c a b`. For the last copy only two bytes fit, the third
   falls off at the top.

The same for a few other offsets:

| `off` | pattern | `repeat[off]` | bytes at `d` | `repeat_step[off]` |
| --- | --- | --- | --- | --- |
| 1 | `{{ch12.rep.1.pat}}` | `{{ch12.rep.1.mul}}` | `{{ch12.rep.1.bytes}}` | {{ch12.rep.1.step}} |
| 3 | `{{ch12.rep.3.pat}}` | `{{ch12.rep.3.mul}}` | `{{ch12.rep.3.bytes}}` | {{ch12.rep.3.step}} |
| 5 | `{{ch12.rep.5.pat}}` | `{{ch12.rep.5.mul}}` | `{{ch12.rep.5.bytes}}` | {{ch12.rep.5.step}} |
| 7 | `{{ch12.rep.7.pat}}` | `{{ch12.rep.7.mul}}` | `{{ch12.rep.7.bytes}}` | {{ch12.rep.7.step}} |
@assert ch12.rep[3].step == 6 and [ch12.rep[k].step for k in (1, 2, 4)] == [8, 8, 8]

Now the register can be stored again and again, `repeat_step[off]` bytes apart. No more loads are
needed, and so nothing has to wait for the store before.

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 300" role="img" aria-label="A match with offset 3 and length 20: the register abcabcab is stored at d, d plus 6, d plus 12 and d plus 18, each store overlapping the one before by 2 bytes">
  <g font-size="12">
    <text x="10" y="34">page</text>
    <rect x="100" y="20" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="106" y="34">a</text><rect x="120" y="20" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="126" y="34">b</text><rect x="140" y="20" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="146" y="34">c</text>
    <rect x="160" y="20" width="520" height="20" fill="none" stroke="currentColor" stroke-dasharray="3 3"/><text x="300" y="34">not written yet</text>
    <text x="96" y="14" font-size="11">d - 3</text><text x="160" y="14" font-size="11">d</text>
    <text x="10" y="78">pat</text>
    <g class="acc"><rect x="160" y="64" width="20" height="20" class="fill-acc" stroke="currentColor"/><text class="on-fill" x="166" y="78">a</text><rect x="180" y="64" width="20" height="20" class="fill-acc" stroke="currentColor"/><text class="on-fill" x="186" y="78">b</text><rect x="200" y="64" width="20" height="20" class="fill-acc" stroke="currentColor"/><text class="on-fill" x="206" y="78">c</text><rect x="220" y="64" width="20" height="20" class="fill-acc" stroke="currentColor"/><text class="on-fill" x="226" y="78">a</text><rect x="240" y="64" width="20" height="20" class="fill-acc" stroke="currentColor"/><text class="on-fill" x="246" y="78">b</text><rect x="260" y="64" width="20" height="20" class="fill-acc" stroke="currentColor"/><text class="on-fill" x="266" y="78">c</text><rect x="280" y="64" width="20" height="20" class="fill-acc" stroke="currentColor"/><text class="on-fill" x="286" y="78">a</text><rect x="300" y="64" width="20" height="20" class="fill-acc" stroke="currentColor"/><text class="on-fill" x="306" y="78">b</text></g>
    <text x="330" y="78" font-size="11">repeat_pattern(d, 3) = {{ch12.rep.3.prod}}</text>
    <text x="10" y="122">k = 0</text><rect x="160" y="108" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="166" y="122">a</text><rect x="180" y="108" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="186" y="122">b</text><rect x="200" y="108" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="206" y="122">c</text><rect x="220" y="108" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="226" y="122">a</text><rect x="240" y="108" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="246" y="122">b</text><rect x="260" y="108" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="266" y="122">c</text><rect x="280" y="108" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="286" y="122">a</text><rect x="300" y="108" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="306" y="122">b</text>
    <text x="10" y="152">k = 6</text><rect x="280" y="138" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="286" y="152">a</text><rect x="300" y="138" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="306" y="152">b</text><rect x="320" y="138" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="326" y="152">c</text><rect x="340" y="138" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="346" y="152">a</text><rect x="360" y="138" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="366" y="152">b</text><rect x="380" y="138" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="386" y="152">c</text><rect x="400" y="138" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="406" y="152">a</text><rect x="420" y="138" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="426" y="152">b</text>
    <text x="10" y="182">k = 12</text><rect x="400" y="168" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="406" y="182">a</text><rect x="420" y="168" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="426" y="182">b</text><rect x="440" y="168" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="446" y="182">c</text><rect x="460" y="168" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="466" y="182">a</text><rect x="480" y="168" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="486" y="182">b</text><rect x="500" y="168" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="506" y="182">c</text><rect x="520" y="168" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="526" y="182">a</text><rect x="540" y="168" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="546" y="182">b</text>
    <text x="10" y="212">k = 18</text><rect x="520" y="198" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="526" y="212">a</text><rect x="540" y="198" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="546" y="212">b</text><rect x="560" y="198" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="566" y="212">c</text><rect x="580" y="198" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="586" y="212">a</text><rect x="600" y="198" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="606" y="212">b</text><rect x="620" y="198" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="626" y="212">c</text><rect x="640" y="198" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="646" y="212">a</text><rect x="660" y="198" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="666" y="212">b</text>
    <text x="10" y="262">result</text>
    <rect x="160" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="166" y="262">a</text><rect x="180" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="186" y="262">b</text><rect x="200" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="206" y="262">c</text><rect x="220" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="226" y="262">a</text><rect x="240" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="246" y="262">b</text><rect x="260" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="266" y="262">c</text><rect x="280" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="286" y="262">a</text><rect x="300" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="306" y="262">b</text><rect x="320" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="326" y="262">c</text><rect x="340" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="346" y="262">a</text><rect x="360" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="366" y="262">b</text><rect x="380" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="386" y="262">c</text><rect x="400" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="406" y="262">a</text><rect x="420" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="426" y="262">b</text><rect x="440" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="446" y="262">c</text><rect x="460" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="466" y="262">a</text><rect x="480" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="486" y="262">b</text><rect x="500" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="506" y="262">c</text><rect x="520" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="526" y="262">a</text><rect x="540" y="248" width="20" height="20" class="fill-sheet" stroke="currentColor"/><text x="546" y="262">b</text>
    <g class="mark"><rect x="560" y="248" width="20" height="20" class="fill-mark" stroke="currentColor"/><text class="on-fill" x="566" y="262">c</text><rect x="580" y="248" width="20" height="20" class="fill-mark" stroke="currentColor"/><text class="on-fill" x="586" y="262">a</text><rect x="600" y="248" width="20" height="20" class="fill-mark" stroke="currentColor"/><text class="on-fill" x="606" y="262">b</text><rect x="620" y="248" width="20" height="20" class="fill-mark" stroke="currentColor"/><text class="on-fill" x="626" y="262">c</text><rect x="640" y="248" width="20" height="20" class="fill-mark" stroke="currentColor"/><text class="on-fill" x="646" y="262">a</text><rect x="660" y="248" width="20" height="20" class="fill-mark" stroke="currentColor"/><text class="on-fill" x="666" y="262">b</text></g>
    <text x="160" y="290" font-size="11">d .. d + 19: the match, 20 bytes</text><text x="680" y="290" font-size="11" text-anchor="end">d + 20 .. d + 25: past it</text>
  </g>
</svg>
</div>
<figcaption>A match of offset 3 and length 20: one register, stored 4 times 6 bytes apart; the stores overlap by 2 bytes, and the last one writes 6 bytes past the match, which the next sequence overwrites.</figcaption>
</figure>
@end

@@ 96-124
The match copy of the slow path. It gets the long matches, up to a whole page, and all those near the
end of the page.

`stop` is where 16 bytes don't fit any more, or the end of the match if that comes first. Until then it
goes in steps of 16, and for offsets of 8 and more two `copy8()` are all it takes.
@more {#ch-dec-basics--first16} Why 16 bytes per step, and not 32
With 32 bytes even more matches would be done in one step. The normal page got faster with this. But the
slowest pages got slower, as these have a lot of very short matches, and for each of them 32 bytes are
copied for nothing
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#second-round-branches-tails-and-table-sizes)).

Today it hardly matters. This function gets mostly matches of {{ch12.ml_tok}} bytes and more, because
the fast path takes the short ones. It was measured again with a real swap-in, the difference was within
the noise, and it stayed at 16
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#a-branch-or-more-work-again-in-a-swap-in-the-old-choices-hold-and-loops-over-2000-pages-were-never-trained)).
@assert ch12.ml_tok == ch03.token_ml_max + 1
@end

@@ 125-137
The offsets below 8: make the pattern once, then only store it. Imagine a page that ends with a long run
of zeros. Copied byte by byte, each load would have to wait for the store just before it, thousands of
times. The very first version of seqlz did this at the end of a page, and those pages were more than ten
times slower than with `lz4`
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#seqlz-lz4s-matches-huffman-coded-sequences-with-static-tables)).

The byte by byte loop at the end is only for the last 15 bytes of the page.
@more {#ch-dec-basics--copy-match} Two matches as examples
With offset 3 and length 20, the register is stored at 0, 6, 12 and 18, as in [the
figure](#ch-dec-basics--pattern).

The page of `abab...` from [chapter 4](#ch-format--example) has a single match with offset 2 and length
4094. Steps of 16 bytes write the first 4080 bytes of it. After that there are only 14 bytes left in the
page, too few for another step, so these are copied one by one.
@assert ch10.ab.s1.ml == 4094 and ch10.ab.s1.off == 2
@end

## The bit reader

@@ 138-153
@anchor ch-dec-basics--bit-reader
Codes have any number of bits, but a CPU can only load whole bytes. So `bits` is a small stock of up to
64 bits, with the next one always [at the top](#ch-compression--msb). To use 11 bits as an index one
shift is enough: `bits >> 53`.

`count` is how many of these bits are real. It is signed for a reason. If a damaged page wants more bits
than there are, the reader just delivers zeros, and `count` gets negative. Nobody has to check that for
each read. It is enough to look [once at the end of the page](#b383). Until then the decoder may work
with wrong lengths and offsets, but each of these is checked anyway before it is used.

@@ 154-167
Fill up the stock: load 8 bytes, shift them behind the bits that are still there, and move `p` forward
by the bytes that fit completely.

A simple version would have a loop, "while there is room for a byte, add a byte". That would be a branch
that depends on the data. This one always does the same few operations. After it there are at least 56
bits, enough for two sequences of the fast path.
@anim refill One refill, one operation per step
@more {#ch-dec-basics--or56} Why `count |= 56`
Say there are 19 bits left. The 8 loaded bytes are placed right behind them, and there is room for 45
bits: 5 complete bytes, and 5 bits of the next one. So `p` moves on by 5, and the new count is
`19 + 5 * 8 = 59`.

The code writes `19 | 56`, and this is 59 too. Is this always the same? A count is a number of whole
bytes and a few bits left over, here `2 * 8 + 3`. Adding whole bytes until no more fit gives
`7 * 8 + 3`: the 2 becomes a 7, and the 3 stays. In binary, the 2 is stored in bits 3 to 5, and 56 is
`0b111000`. The OR sets exactly these bits to 7.

What about the 5 bits of the byte that did not fit? They are already in the register, but are not
counted. The next refill loads the same byte again and puts it into the same place, so the OR writes the
same bits a second time. No need to clear them.

::: try Check it for every count
This program compares the two ways for all 64 counts. The book runs it when it is built:

```c
#include <stdio.h>

int main(void)
{
	static const int some[] = { 0, 13, 40, 57, 63 };
	int k, c, bad = 0;

	printf("count  bytes in whole  count + 8 * bytes  count | 56\n");
	for (k = 0; k < 5; k++) {
		c = some[k];
		printf("%5d  %14d  %17d  %10d\n", c, (63 - c) >> 3,
		       c + 8 * ((63 - c) >> 3), c | 56);
	}
	for (c = 0; c < 64; c++)
		bad += (c | 56) != c + 8 * ((63 - c) >> 3);
	printf("counts 0 to 63: %d differ\n", bad);
	return 0;
}
```
@program ch12-or56

It prints:

@output ch12-or56
:::

And here are three refills with a made-up stream, `dc 65 ef db 8a 11 22 33 44 55 66 77 88 99 aa bb ...`.
The animation next to the code runs the same one:

| step | `bits` | `count` | `p` |
| --- | --- | --- | --- |
| start | `0x0000000000000000` | 0 | 0 |
| refill: `v = {{ch12.br.1.v}}`, `v >> {{ch12.br.1.c0}}` | `{{ch12.br.1.bits}}` | {{ch12.br.1.c0}} \| 56 = {{ch12.br.1.count}} | {{ch12.br.1.p0}} + {{ch12.br.1.num}} / 8 = {{ch12.br.1.p}} |
| drop 15 bits | `{{ch12.br.drop1.bits}}` | {{ch12.br.drop1.count}} | {{ch12.br.drop1.p}} |
| refill: `v = {{ch12.br.2.v}}`, `v >> {{ch12.br.2.c0}} = {{ch12.br.2.vs}}` | `{{ch12.br.2.bits}}` | {{ch12.br.2.c0}} \| 56 = {{ch12.br.2.count}} | {{ch12.br.2.p0}} + {{ch12.br.2.num}} / 8 = {{ch12.br.2.p}} |
| drop 23 bits | `{{ch12.br.drop2.bits}}` | {{ch12.br.drop2.count}} | {{ch12.br.drop2.p}} |
| refill: `v = {{ch12.br.3.v}}`, `v >> {{ch12.br.3.c0}}` | `{{ch12.br.3.bits}}` | {{ch12.br.3.c0}} \| 56 = {{ch12.br.3.count}} | {{ch12.br.3.p0}} + {{ch12.br.3.num}} / 8 = {{ch12.br.3.p}} |

Look at the byte `0x33`. After the first refill it is in the register but not counted. The second refill
starts with it again, and it lands in the same place.
@assert ch12.br[1].p == 7 and ch12.br.drop1.low == "0x198000" and ch12.br[2].vs == "0x19a22a" and ch12.br[2].p == 9
@end

@@ 168-179
Near the end of the input we can't load 8 bytes any more. zram gives the decoder a buffer with exactly
the compressed size, and what follows might belong to somebody else. So the last few bytes are loaded
one at a time.
@more {#ch-dec-basics--byte-loop} Why not simply load zeros at the end?
One could copy the last bytes into a small buffer with zeros behind them, and always load 8. The decoder
for the literals [does something like that](#ch-literals-dec--tail). Here it would hide an error: the
zeros would be counted as real bits, and a page that was cut off would look complete. With the loop only
bytes that exist are counted, so [at the end](#ch-decode--end) the decoder knows exactly if the page had
too few bits.

The three conditions of the loop:

- `p < end`: there is another byte.
- `count <= 56`: there is room for it.
- `count >= 0`: no more bits were taken than there are. Otherwise the shift could be by 64 or more, and
  C does not define what this does.

The branch that selects between the two ways is no problem. It goes the same way for the whole page,
except for the last few refills. For the 9-byte page of [chapter 4](#ch-format--example) it is the other
way round. The bitstream has only {{ab.b.bytes}} bytes, so a single refill byte by byte gets everything.
@assert ab.b.bytes < 8 and ch12.ab.at_end == 1
@end

@@ 180-186
Taking bits is a shift and a subtraction. `count` is an `int`, so it can go below zero.

@@ 187-207
A token can only say "15 literals or more". How many more follows as a [length
value](book:#ch-format--length-values), and this function reads it.

The code gives a size class, e.g. "16 to 31", and a few extra bits tell which one it is exactly. The
class always starts at a power of 2, so the value in binary is a 1 and then the extra bits. That's why
the code puts a 1 on top of them, instead of adding the start of the class.

It also gets rid of a special case. Small values have no extra bits, `x` is 0, and `>> (64 - x)` would be
a shift by 64, which C does not define. With the 1 on top, it is a shift by `63 - x`.
@more {#ch-dec-basics--value} Example: the match length of the `abab...` page
The match has {{ch12.ab.match}} bytes. The token can say at most {{ch12.ml_tok}}, so the value to read
is {{ch12.ab.value}}.

The register is `{{ch12.ab.bits2}}`:

- The top 8 bits are the index {{ch12.ab.idx}}. The entry there is `{{ch12.ab.entry}}`, which means: the
  code has {{ch12.ab.n}} bits, {{ch12.ab.x}} extra bits follow, and add {{ch12.ab.add}}.
- Shift out the code, and put the 1 on top: `{{ch12.ab.or}}`.
- Shift down by {{ch12.ab.shr2}}. What is left is the 1 and {{ch12.ab.x}} bits,
  `{{ch12.ab.base}} + {{ch12.ab.xval}} = {{ch12.ab.value}}`.
- Add {{ch12.ab.add}}, subtract 1: still {{ch12.ab.value}}.
@assert ch12.ab.code == val.code[ch12.ab.sym] and ch12.ab.base == 2 ** ch12.ab.x and ch12.ab.add == 1 and ch12.ab.count3 == ab.b.pad and ch12.ab.escaped == 1

Why add 1 and subtract it again? It is for the small values, 0 to 15. They have a code each and no extra
bits, so what is left after the shift is only the 1. The entry has the value itself, and
`1 + value - 1` is the value. Both kinds take the same instructions, and there is nothing to guess.
@assert ch12.ml0.x == 0 and val.code[ch12.ml0.base] == ch12.ml0.code and ch12.ab.match == 4094
@assert F("ch12.base_max") < 65536
@end

## Undoing the deltas

@@ 208-218
@anchor ch-literals-dec--undelta
The literals of a page can be stored as [deltas](book:#ch-format--deltas): not the byte itself, but what
is different to a byte a few positions before it in the page. To get the byte back, that earlier byte is
needed.

The delta is an exclusive or, so undoing it is the same operation again, and 8 bytes are one instruction.
For this the 8 earlier bytes must be finished, and this is why `dist` is never below 8.
@more {#ch-literals-dec--where} Why not undo them while the literals are decoded?
There it would be out of the way of the loop. But it is not possible. The earlier byte is an earlier byte
*of the page*, and it may well come from a match. It is only there once the loop has got that far. So
the deltas are undone in the loop, for each sequence: after the literals are copied, and before the
match, as the match may copy from them.
@end
@more {#ch-literals-dec--xor} Why an exclusive or, and not a difference?
A difference compresses a bit better. Take a counter that goes from `7f` to `80`: the difference is 1,
but the exclusive or is `ff`. Small steps should give small numbers, and with XOR they sometimes don't.

But it has to be a difference for each byte on its own, and a carry must not run into the next byte. There
is no instruction for that in plain C, so it takes several. XOR has no carry. It keeps nearly all of what
the deltas save, and writing and reading both get cheaper
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).
@end

@@ 219-237
For the slow path. The literals are already copied into the page, and are now changed in place.

At the start of a page there is nothing 8 bytes before. So when a sequence starts there, its first
{{delta.plain}} literals are stored as they are, and `k` starts behind them.

It never writes past the last literal: 8 bytes at a time while 8 are left, then one by one.
@more Why does the distance depend on the offset before?
After a match at offset 32 the page most likely has records of 32 bytes. The literal is where the match
did not fit any more, so the byte 32 before it is the one that the match would have copied. It is often
similar, e.g. a pointer with another low byte. But this only makes sense if both are at the same place of
an 8-byte field. So if the offset is not a multiple of 8, the distance is 8, the field before.
@assert delta.plain == 16 and F("delta.from") == 8
@assert delta.dist["32"] == 32 and delta.dist["4"] == 8 and delta.dist["12"] == 8
@end
@more Steps of 16 bytes would need no loop for the rest
For most sequences a single step would do, as in `copy_literals()`, and there would be less to guess. It
was tried. It was within the noise, and it needs more code, because near the end of the page it must not
write too far
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).
@end

@@ 238-254
The same for the fast path, and here copying and undoing are one step. There are at most
{{ch14.fast_nl}} literals, so 16 bytes are always enough: no loop, and it does not matter how many
literals there are.

A sequence that starts in the first 8 bytes of the page has no deltas here at all, as its first
{{delta.plain}} literals are stored as they are. So that is a plain copy.
@more Example: the second sequence of a page of pointers
The [page of pointers](#ch-matcher--back) has 8-byte pointers, each a bit larger than the one before. Its
second sequence has {{delta.ptr.seq.1.ll}} literal, at byte {{delta.ptr.seq.1.pos}}. The offset before
was {{delta.ptr.seq.1.last}}, so the distance is {{delta.ptr.seq.1.dist}}:

| bytes at `lit` | the 8 bytes at `d - 8` | at `d` after the first `undelta8()` |
| --- | --- | --- |
| `{{delta.ptr.fast.before}}` | `{{delta.ptr.fast.ref}}` | `{{delta.ptr.fast.after}}` |

Only the first byte is a literal, `10 ^ 20 = 30`, the start of the third pointer. The others are garbage.
The match with {{delta.ptr.seq.1.ml}} bytes comes next and writes the rest of the pointer over them.
@assert ch14.fast_nl < delta.plain
@assert delta.ptr.seq[1].ll == 1 and delta.ptr.seq[1].pos == 16 and delta.ptr.seq[1].ml == 7 and delta.ptr.fast.before[:2] == "10" and delta.ptr.fast.ref[:2] == "20" and delta.ptr.fast.after[:2] == "30"
@end
@more {#ch-literals-dec--counters} Animation: a page of counters
Here the page has counters of 4 bytes, each a little larger than the one before. You can see the first
sequence go through `undelta_literals()` and the second one through `copy_undelta_fast()`.

@anim undelta The first bytes of the page of counters, one copy, `undelta8()`, byte or match per step: the deltas copied into the page, the first 16 kept as they are, the bytes 8 before put back with an exclusive or, then the fast path's 16 bytes, read from the scratch. Every byte is one the real `seqlz_decompress()` had in the page at that step, recorded with a hook on its `undelta8()`, or a delta still in the scratch.
@end
@more {#ch-literals-dec--undelta-cost} What the deltas cost
In the fast path it is one more load, an XOR for each 8 bytes, and finding the distance. And it is always
done for 16 bytes, also when there is just one literal.

But the larger part is somewhere else. With deltas more pages are worth coding, so more pages have coded
literals. Each of these needs [the other decoder](seqlz_decompress_literals.c.html) and a literal table,
and both are most likely not in the cache
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#literals-as-xor-deltas-to-the-last-offset-or-8-bytes-back-at-level-2-too-the-swap-cost-31-lower-in-the-vm-and-32-to-59-on-the-mi-9t-5-to-9-more-time-there-kept)).
@end

## Helpers of the fast path

@@ 255-280
A match in the fast path has 4 to {{ch14.fast_len}} bytes, and there is room for {{ch14.cmf.room}}. So no
byte by byte loop is needed, just a few `copy8()`.

But why not always copy 40 bytes, and have no branch at all? It was tried. There are fewer wrong
guesses, and it is still slower. The additional loads often need what the store just before them has
written, and have to wait for it
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#a-branch-or-more-work-again-in-a-swap-in-the-old-choices-hold-and-loops-over-2000-pages-were-never-trained)).
The two branches here are also not that hard to guess, as most matches are short.

@@ 281-301
For offsets below 8, store [the pattern](#b75) five times. This is enough for nearly all the matches,
and there is no loop to guess. Stores without loads are cheap, so here doing too much is the better
choice.

An offset of 0 is an error, and it is found here and not in the loop. Here it is already known that the
offset is small, so most matches never pay for this check.
@more When are five stores not enough?
The smallest step is {{ch14.cmf.min_step}}, for offset {{ch14.cmf.min_step_off}}. Then the five stores
cover {{ch14.cmf.five_stores}} bytes, so a match of 34 bytes needs the loop after them. With a step of 8
they cover {{ch14.cmf.five_stores_8}}.
@assert ch14.fast_len == 34 and ch14.cmf.room == 40
@assert ch14.cmf.min_step == 5 and ch14.cmf.min_step_off == 5 and ch14.cmf.step1 == ch14.cmf.step2 == ch14.cmf.step4 == 8 and ch14.cmf.room == 40

When the book is built, a program tries all offsets and all lengths. The last byte written is always
inside the {{ch14.cmf.room}} bytes of room.
@end

@@ 302-307
Get the next token: use the top 11 bits as an index, done. There is no "code not found". The code is
[complete](book:#ch-compression--complete), so any 11 bits start with a valid code.

@@ 308-335
How much room does the fast path need? Once this is known, a single comparison for each buffer is
enough, and no copy has to check anything.

The price is that everything near the end of the page has to go through the slow path. That's only the
last few sequences.

The `static_assert` connects two things that are far apart. How long a match can be in a token is
decided by the format. How much room there is, is decided here. If someone changes the format and
forgets about this, it doesn't compile. Without it one would have a decoder that sometimes writes past
the end of the page.
@more {#ch-decode--rooms} The three rooms in a figure
At most {{ch14.fast_nl}} literals and {{ch14.cmf.room}} bytes of match are {{ch14.cmf.max_write}} bytes.
It is rounded up to {{ch14.room.page}}.
@assert ch14.fast_seq_max == ch14.fast_nl + ch14.fast_len and ch14.room.one - ch14.room.two == ch14.fast_seq_max
@assert ch14.room.page == 64 and ch14.room.lit == 16 and ch14.room.input == 8 and ch14.cmf.max_write == 54 and ch14.fast_nl == 14
@assert ch14.fast_nl + 40 <= ch14.room.page and ch14.fast_nl + ch14.fast_len + 7 <= ch14.room.page and ch14.fast_len <= 40

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 330" role="img" aria-label="The three rooms of the fast path: in the page it starts no later than 64 bytes before the end and writes at most 54 bytes; in the literals it reads 16 bytes and starts no later than 16 bytes before lit_bound; in the input a refill loads 8 bytes and starts no later than 8 bytes before the end">
  <g font-size="12">
    <text x="10" y="20" font-weight="bold">the page, dst to d_end</text>
    <rect x="20" y="30" width="420" height="24" class="fill-sheet" stroke="currentColor"/>
    <text x="30" y="47">written so far, and room</text>
    <g class="mark"><rect x="440" y="30" width="240" height="24" class="fill-mark" stroke="currentColor"/></g>
    <text x="450" y="47" class="on-fill">last 64 bytes: slow path only</text>
    <text x="440" y="70" font-size="11">d_end - 64</text>
    <text x="680" y="70" font-size="11" text-anchor="end">d_end</text>
    <g class="acc"><rect x="440" y="80" width="60.0" height="18" class="fill-acc" stroke="currentColor"/>
    <rect x="492.5" y="100" width="150.0" height="18" class="fill-acc" stroke="currentColor"/></g>
    <text x="434" y="94" font-size="11" text-anchor="end">copy16() of the literals, 16 bytes at d</text>
    <text x="434" y="114" font-size="11" text-anchor="end">copy_match_fast() at d + nl, nl &lt;= 14: up to 40 bytes</text>
    <text x="648.5" y="114" font-size="11">d + 54</text>
    <text x="10" y="150" font-weight="bold">the literals, lit to lit_bound</text>
    <rect x="20" y="160" width="520" height="24" class="fill-sheet" stroke="currentColor"/>
    <text x="30" y="177">literals not copied yet</text>
    <rect x="540" y="160" width="80" height="24" fill="none" stroke="currentColor" stroke-dasharray="3 3"/>
    <text x="546" y="177" font-size="11">readable</text>
    <g class="mark"><rect x="620" y="160" width="60" height="24" class="fill-mark" stroke="currentColor"/></g>
    <text x="540" y="200" font-size="11">lit_end</text>
    <text x="620" y="214" font-size="11" text-anchor="end">lit_fast = lit_bound - 16</text>
    <text x="680" y="200" font-size="11" text-anchor="end">lit_bound</text>
    <text x="20" y="232" font-size="11">behind lit_end: the bitstream (raw literals), or 16 zero bytes (coded ones)</text>
    <text x="10" y="262" font-weight="bold">the bitstream, br.p to s_end</text>
    <rect x="20" y="272" width="630" height="24" class="fill-sheet" stroke="currentColor"/>
    <text x="30" y="289">bytes not yet in the register</text>
    <g class="mark"><rect x="650" y="272" width="30" height="24" class="fill-mark" stroke="currentColor"/></g>
    <text x="650" y="314" font-size="11" text-anchor="end">in_fast = s_end - 8</text>
    <text x="680" y="326" font-size="11" text-anchor="end">s_end</text>
  </g>
</svg>
</div>
<figcaption>Where the fast path may start: a sequence starts at least 64 bytes before the end of the page, of which it writes at most 54; at least 16 readable bytes of literals; at least 8 bytes of bitstream.</figcaption>
</figure>
@end

@@ 336-348
The same check for one sequence, or for two at once. The second one starts at most
{{ch14.fast_seq_max}} bytes later in the page and {{ch14.fast_nl}} literals later, so the limits just move
back by that.

A sequence may start up to byte {{ch14.room.one}} of the page if it is the only one, and up to
{{ch14.room.two}} if the next one should not have to check any more.

@@ 349-368
Now the same question for the bits: how often do we have to refill?

A sequence needs at most 11 bits for the token and 12 for the offset. A refill gives at least 56, so it
is enough for two sequences. Both checks, the room and the bits, can be made for every second sequence
only.
@more {#ch-decode--bits-left} Why there are always enough bits
| most offset bits | one fast sequence | two | left of 56 |
| --- | --- | --- | --- |
| {{ch14.max_off_bits}}, class 3 | {{ch14.fast_seq_bits}} | {{ch14.fast_two_bits}} | {{ch14.fast_left}} |
@assert ch14.class3_bits == ch14.max_off_bits

An escaped token needs 12 bits more, but it does its own refill. Afterwards it takes the 12 bits of the
token and up to 12 of the offset, {{ch14.esc_bits}} together, and so {{ch14.esc_left}} are left. This is
more than the {{ch14.fast_seq_bits}} that the next sequence can need. Near the end of the input a refill can
bring fewer. Then the next check of `in_fast` fails, and the slow path takes over.

After a slow sequence we can't be sure about the 56 bits. So the slow path sets `room_for_next` to false,
and the next fast sequence checks and refills again. The bits of that sequence itself are there, because
`next_token()` has checked for them.
@assert ch14.esc_bits == 24 and ch14.esc_left >= ch14.fast_seq_bits
@end
@more {#ch-decode--refill-branch} A branch that only looks harmless
Why not ask "are there still 23 bits left" each time, and refill only when needed? This saves a load. It
was like that once. Then the branches were counted one by one, for pages that the CPU sees for the first
time, and this check was the worst one of the whole decoder
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#which-branches-three-in-the-sequence-loop-are-58-of-the-130-misses-of-a-page-seen-once)).

Refilling for every second sequence, no matter what, is sometimes not necessary. This costs a few
instructions, and that is much less than a wrong guess. And a branch that alternates is something each
CPU can guess. It got faster on the PC and on the big core of the phone. The small core got a bit slower,
most likely because it can't do the unneeded work on the side
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#the-refill-without-its-branch-every-second-fast-sequence-63-ns-less-per-swap-in-on-x86-64-and-the-a76-kept)).
For one loop on all CPUs [that was accepted](#ch-decisions--one-loop-for-all-cores).

Once the refill alternated anyway, the check of the room could go along with it
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#the-decoder-checks-its-room-for-two-sequences-at-once-and-prefetches-in-steps-the-swap-cost-23-lower-in-the-vm-and-53-to-57-on-the-mi-9t-the-same-format-kept)).
@end

@@ 369-382
This one is for the first sequence and for the one after a slow one. There nothing is known about the
bits that are left, so here the refill does have a condition.
@more {#ch-decode--next-token} Why it does not always refill
A refill is a load, and the lookup needs its result. So refilling each time means each lookup has to
wait for a load that comes before it. Often there are still enough bits from the last time: a token
and its offset need at most {{ch14.need}}, and a refill gives 56 or more. Then the lookup can start
immediately
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#zram-prefetch-the-compressed-data-before-decompression)).
@end

@@ 383-396
All bytes of the page are written. Is that good enough? The decoder is strict here: the bitstream has to
end at exactly this point, with nothing left except the zeros that fill the last byte.

There is no checksum in zram. So this is one of the few chances to find out that a page is damaged
([more](book:#ch-format--end)).
@more {#ch-decode--end} What each check finds
| check | rejects |
| --- | --- |
| `(unsigned int)br->count >= 8U`, `count` negative | a page cut short: the reader filled in zeros |
| `(unsigned int)br->count >= 8U`, `count` 8 or more | a whole byte after the last code, also a zero byte |
| `br->p != br->end` | bytes of the bitstream never read |
| `br->end[-1] & ((1U << br->count) - 1U)` | a bit 1 in the padding of the last byte |

`(unsigned int)br->count >= 8U` checks both directions at once. A negative number becomes a very large
one.
@end

## decode_block(): before the loop

@@ 397-417
@anchor ch-decode
Now the main function. It decodes one page. The panel below has it as a flowchart.

`deltas` is always a constant, `true` or `false`, see [the end of the file](#b610).

`last` is the offset of the previous sequence. The first sequence has none before it, so [the
format](book:#ch-format--offsets) says it is 1. This is quite useful: a page that starts with a run of
the same byte can use it.
@anchor ch-decode--setup
@more {#ch-decode--paths} The loop as a flowchart
The **fast path** takes all sequences with short lengths that are not near an end. On [the page of the
step-through](#ch-decode--example) these are {{ch14.fast}} of {{ch14.seqs}}. The **slow path** takes the
rest and checks everything.

<pre class="mermaid">
flowchart TB
S["decode_block():<br/>header, literals raw or decoded"] --> N0["tok = next_token()"]
N0 --> E{"escape?"}
E -->|yes| X["refill, read 12 bits,<br/>tok = token_entry(idx, 0)"]
E -->|no| O
X --> O["offset from the entry,<br/>drop code and offset bits"]
O --> C{"no length value,<br/>and room?"}
C -->|"yes: fast path"| F["every second time:<br/>refill"]
F --> T["next token first"]
T --> FC["copy16() or<br/>copy_undelta_fast(),<br/>check off,<br/>copy_match_fast()"]
FC --> E
C -->|"no: slow path"| L["ll value if any,<br/>check nl, copy_literals(),<br/>undelta_literals() if deltas"]
L --> M["ml value if any,<br/>check off and len,<br/>copy_match()"]
M --> D{"literals left =<br/>bytes left?"}
D -->|yes| END["last sequence:<br/>the literals left,<br/>then check_block_end()"]
D -->|no| NT["tok = next_token(),<br/>room_for_next = false"]
NT --> E
</pre>

Only the slow path can leave the loop. The last match of a page always ends up there, because after it
there are no 8 bytes of input left.
@end

@@ 418-427
The header has 15 bits for the number of literals, and one that says if they are coded. 15 bits can count
much further than a page has bytes, so this is the first thing that is checked.

@@ 428-435
All literals are decoded now, before the loop, into the buffer `scratch`. Why not one by one, when they
are needed? Because in one go they can be [decoded 8 at a time](book:#ch-literals-dec), and this is a
lot faster. The price is this buffer for each CPU, as large as a page.

It returns the position where the bitstream starts. From here on the loop doesn't see a difference, the
literals are plain bytes in a buffer.
@more {#ch-decode--lit-bound} Why `lit_bound` is 16 bytes behind the literals
The loop copies 16 bytes at a time, so it reads past the last literal. `seqlz_decode_literals()` has
written 16 zeros there for this.

The buffer can be larger than that, so why not allow reading up to its end? Because it still has the
literals of the page that was decoded before. A damaged page could then copy bytes of another page,
maybe one of another program, into its output before the error is noticed. With this limit it can only
get zeros.
@end

@@ 436-450
Raw literals don't have to be copied anywhere. They are read directly from the compressed page. Behind
them there is the bitstream, so if the loop reads a few bytes too many it is still inside the input.

But first, ask for the tables. When a page is swapped in, they are most likely not in the cache any more.
Without this, the loop would run into one cache miss after the other and wait for each. Now they are all
on their way at the same time ([more about this](book:#ch-dec-basics--prefetch)). With coded literals
there is something useful to do until they arrive, so there it is done [step by
step](seqlz_decompress_literals.c.html#b180).
@anim misses A model of 8 cache misses, one after another or overlapped
@anim abbits The 9-byte example page, one field per step

@@ 451-464
The limits for the fast path, calculated once.

Why are two of them numbers and not pointers? The input can be shorter than 8 bytes, and then
`s_end - 8` would point to somewhere before the buffer. In C even creating such a pointer is undefined,
also if it is never used. A number doesn't have this problem. It is smaller than the position of the
reader, so the comparison is false and the fast path is not taken.

@@ 465-476
When does the loop end? The format does not store the number of sequences. It doesn't have to: when
exactly as many literals are left as there are bytes missing in the page, no match can follow any more
([the end](book:#ch-format--end)).

This would be two subtractions and a comparison for each check. It is rearranged here so that one side
is a constant, and `d - lit` is all that is left to calculate.

A page without any match is the one case where this is already true before the first token.

## decode_block(): the loop

@@ 477-493
Rare tokens have no code of their own. Instead there is the escape, followed by the token as a plain
12-bit number. For these the entry has to be built now, the same one that the table would have. After
that it does not matter any more how the token was stored.
@stepper decode The real decode_block() on two pages, statement by statement
@more {#ch-internal--the-escape} Example: token 1797
It means 5 literals and a match of 20 bytes, and is too rare for a code. In the bitstream there is the
escape `{{tok.code.3072}}`, then `{{ch07.esc1797.bits}}`, which is 1797, and then the offset.

The decoder's lookup finds the entry of the escape, `{{ch07.tok.3072.entry}}`. The top bit is set, and
this is how it knows. It drops the escape's {{ch07.tok.3072.DROP}} bits, reads 1797, and calls
`token_entry(1797, 0)`. The 0 is the length of the code, as there is nothing left to drop.
@end
@more {#ch-decode--escape} How many tokens have no code?
Most of them. Of {{const.TOKEN_SYMBOLS}} tokens only {{ch14.tokens_coded}} have a code. But the others
are so rare that it does not matter much. [Chapter 4](#ch-format--token) explains why it's done that
way.

12 bits can have 4096 values, and {{ch14.no_token}} of them are no token. The compressor never writes
these, so the page must be damaged, and it is rejected.
@assert tok.len[513] == 0 and ch14.t513.N == 0
@end
@more {#ch-decode--example} The two pages of the step-through
They were recorded with the real `seqlz_decompress()` when the book was built. You can use the arrow
keys, and with shift you go to the next sequence.

**The page of `abab...`** has {{ab.len}} bytes. There are {{ab.lits}} raw literals, and one sequence. It
takes the slow path, for several reasons: the match has a length value, and the input is much too short
for the fast path. After the match the page is full and no literals are left, so the loop ends.
@assert ab.len == 9 and ab.lits == 2 and ab.b.bytes == 5 and ch14.ab.escaped == 1 and ch14.ab.value_bit == 1 and ch14.ab.ml == 35 and ch14.ab.count3 == ab.b.pad and ch14.ab.raw == 2

**The page of [chapter 6](#ch-trace)** is more normal. {{ch14.fast}} of its {{ch14.seqs}} sequences take
the fast path. This is how it starts and how it ends:

```text
{{ch14.trace.0}}
{{ch14.trace.1}}
{{ch14.trace.2}}
{{ch14.trace.3}}
{{ch14.trace.4}}
{{ch14.trace.5}}
{{ch14.trace.6}}
{{ch14.trace.7}}
...
{{ch14.trace.8}}
{{ch14.trace.9}}
{{ch14.trace.10}}
{{ch14.trace.11}}
{{ch14.trace.12}}
{{ch14.trace.13}}
```

The slow ones have a length value, or are so close to the end of the input that 8 bytes can't be loaded
any more.
@assert ch14.seqs == slab.tokens and ch14.fast + ch14.slow == ch14.seqs and ch16.slow_novalue_past_in == 1
@end

@@ 494-505
The offset, without a single branch. [The entry](book:#ch-internal--token-entry) of the token knows how
many bits the offset has, so three shifts are enough: one removes the code, one brings the bits down,
one multiplies by 2 or 8 for the offset classes that need it.

`off = back ? raw : last` looks like a branch, but the compiler makes a conditional move out of it. Both
values are there and one is picked. Nothing to guess.
@more {#ch-internal--token-2098-two-literals-a-match-of-7-16-bytes-back} Example: offset 16, shift by shift
Token 2098 means 2 literals, 7 bytes of match, and an offset below 256 that is a multiple of 8. For the
offset 16, the bitstream has $16 / 8 = 2$ in 5 bits.

The register has the code `{{tok.code.2098}}`, then `{{ch07.reg_raw_bits}}`, then whatever comes next:

```text
br.bits                   {{ch07.reg_bin}} ... {{ch07.reg_low}}    {{ch07.reg}}
br.bits << TOK_N   ({{ch07.tok.2098.N}})    {{ch07.reg_shl_bin}} ... {{ch07.reg_shl_low}}    {{ch07.reg_shl}}
             >> TOK_BACK  ({{ch07.tok.2098.BACK}})                         {{ch07.reg_raw_bits}}   {{ch07.reg_raw}}
             << TOK_SHIFT ({{ch07.tok.2098.SHIFT}})                                  {{ch07.reg_off}}
seqlz_br_drop(&br, TOK_DROP) moves on by {{ch07.tok.2098.DROP}} bits, to the next sequence
```

All the shifts come from the entry, `{{ch07.tok.2098.entry}}`.
@end
@more {#ch-decode--offset} Three offset classes side by side
A class that multiplies by 2, one that multiplies by 8, and the repeat offset, which has no bits at all.
The bits after the code are made up.

| | class {{ch14.tk.a.cls}}: token {{ch14.tk.a.s}} | class {{ch14.tk.b.cls}}: token {{ch14.tk.b.s}} | class {{ch14.tk.c.cls}}: token {{ch14.tk.c.s}} |
| --- | --- | --- | --- |
| sequence | `ll` {{ch14.tk.a.ll}}, `ml` {{ch14.tk.a.ml}}, offset {{ch14.tk.a.off}} | `ll` {{ch14.tk.b.ll}}, `ml` {{ch14.tk.b.ml}}, offset {{ch14.tk.b.off}} | `ll` {{ch14.tk.c.ll}}, `ml` {{ch14.tk.c.ml}}, the last offset |
| code, offset bits | `{{ch14.tk.a.code}}`, `{{ch14.tk.a.ob}}` | `{{ch14.tk.b.code}}`, `{{ch14.tk.b.ob}}` | `{{ch14.tk.c.code}}`, none |
| `TOK_N` / `TOK_BACK` / `TOK_SHIFT` / `TOK_DROP` | {{ch14.tk.a.N}} / {{ch14.tk.a.BACK}} / {{ch14.tk.a.SHIFT}} / {{ch14.tk.a.DROP}} | {{ch14.tk.b.N}} / {{ch14.tk.b.BACK}} / {{ch14.tk.b.SHIFT}} / {{ch14.tk.b.DROP}} | {{ch14.tk.c.N}} / {{ch14.tk.c.BACK}} / {{ch14.tk.c.SHIFT}} / {{ch14.tk.c.DROP}} |
| `br.bits` | `{{ch14.tk.a.bits}}` | `{{ch14.tk.b.bits}}` | `{{ch14.tk.c.bits}}` |
| `<< TOK_N` | `{{ch14.tk.a.shl}}` | `{{ch14.tk.b.shl}}` | `{{ch14.tk.c.shl}}` |
| `>> back` | `{{ch14.tk.a.shr}}` | `{{ch14.tk.b.shr}}` | `{{ch14.tk.c.shr}}` |
| `off` | {{ch14.tk.a.ob_val}} << {{ch14.tk.a.SHIFT}} = {{ch14.tk.a.off}} | {{ch14.tk.b.ob_val}} << {{ch14.tk.b.SHIFT}} = {{ch14.tk.b.off}} | `last` |
@assert ch14.tk.a.SHIFT == 1 and ch14.tk.a.raw_bits == 1 and ch14.tk.b.SHIFT == 3 and ch14.tk.c.BACK == 0

For the repeat offset the shifts give nonsense. That's fine, as `last` is used instead.
@end

@@ 506-533
The fast path. The condition asks if everything that could go wrong can't: no length values, enough room
in the page, enough literals, enough input. If this is the case the rest runs with hardly any check.

A length value can follow for the literals, or for the match. The fast path wants neither. This was
turned into a single bit when the table was built, so it is one test and not two comparisons.

All the rest is asked for two sequences at once. If there is room for both, `room_for_next` says so, and
the next one skips the checks and the refill.
@more {#ch-decode--fast} What each part of the condition is good for
- bit `TOK_VALUE_AT` is 0: no length value, so there are at most {{ch14.fast_nl}} literals and the match
  has at most {{ch14.fast_len}} bytes.
- `at`: with these lengths, all copies fit into the page.
- `l`: 16 bytes can be read from the literals.
- `br.p <= in_fast`: 8 bytes can be loaded for the refill.

And why ask again for one sequence when there is no room for two? Otherwise the last sequences that still
fit would all take the slow path. `fast_room()` with 1 is only evaluated there, so it costs nothing in the
middle of the page.
@end

@@ 534-540
The lookup of the next token comes **before** the copies of the current sequence. It is a load, which
takes a few cycles, and a small core that runs everything [in order](book:#ch-cpu--in-order) can use that
time for the copies
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#the-next-token-before-the-copies-reads-faster-on-both-phone-cores-kept)).

@@ 541-557
Copy 16 bytes. How many of them are literals doesn't matter here. With deltas they are undone in the same
step.

The comment explains why the number of literals is not checked. It is not obvious, so there is a panel
about it.
@more {#ch-decode--nl-unchecked} Why it is safe not to check the number of literals
A damaged page could say "14 literals" when only 3 are left. The fast path copies them anyway. This is
no problem for memory, as it stays below `lit_bound`. But the bytes it copies are not literals.

Why is this noticed later for sure? Only the slow path can end the loop, and it starts with the check
`lit > lit_end`. Each page with a match has to go through there at least once. The page is rejected, and
the caller throws away what was written.

::: warn This check is important
The first version had this check in the fast path, but no test for it. Without any check the slow path
calculates `lit_end - lit`, gets a negative number, and as an unsigned one it is huge. So any number of
literals is fine, and it reads far behind the input
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#zram-prefetch-the-compressed-data-before-decompression)).
Now there is a test that has such a page, and the slow path compares `lit` first.
:::
@end

@@ 558-565
Check the offset, copy the match, and go on with the token that was loaded at the start. `last` changes
only now, because the deltas above depend on the offset of the sequence *before*.

An offset that is too large is found with one comparison. `(unsigned long)d - off` is a number, because
as a pointer it might be outside of the page. An offset of 0 passes this test, and [`copy_match_fast()`
finds it](#b281).

`continue` skips the check for the end, because the last match can never be here.

@@ 566-579
The slow path: length values, long copies, and everything near an end. Here each thing is checked before
it is done.

`lit > lit_end` has to be first. If `lit` is already too far, the subtraction after it would wrap
around, and the check would [let everything pass](#ch-decode--nl-unchecked).

The deltas are undone before the match, which might copy from these literals.
@more {#ch-decode--slow} Why it is fine that this path is slow
It is only slow in comparison. When there is a length value, the sequence has many literals or a long
match, and so it creates many bytes at once. A bit more work per sequence does not matter much then. The
fast path is for those that create only a few bytes.
@end

@@ 580-590
The same for the match. A length value could make it longer than the page. `len > d_end - d` finds that.

`off - 1U >= d - dst` does two checks at once. Is the offset too large, or is it 0? For 0 the subtraction
wraps around to the largest number there is, and this is certainly too large.

@@ 591-600
Is this the end? If not, the next token is needed, and nothing is known any more about the room and the
bits. So `room_for_next` is false, and the next fast sequence starts with the checks.

@@ 601-609
The rest of the literals, which fill the page exactly. They can be deltas as well.
@more {#ch-decode--last-copy} Why there is no check
There are two ways to get here, and both have already compared the literals left with the room left.
Either the loop ended because the two are equal, or the whole page has only literals and the header says
there are 4096.
@end

## seqlz_decompress()

@@ 610-621
This is what zram calls.

When the literals are coded, a single bit in the third byte of the page tells if they are deltas. Then
one of two versions of the loop is called. In the source it is one function, but the compiler creates
two copies of it: one where all the `if (deltas)` are always true, and one where they do not exist.
@more {#ch-decode--deltas} Why two copies of the loop
The first try was one loop with a test for each sequence. The test always has the same result, so the
CPU guesses it right each time. Still it made pages *without* deltas slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3-xors-its-literals-with-an-earlier-byte-of-the-page-38-fewer-bytes-than-seqlz-3-of-15-october-kept)).
Most likely it is the registers: what the deltas need has to be kept somewhere, and then there are not
enough for the rest.

The kernel gets a bit larger because of that.
@end

@@ 622-625
`EXPORT_SYMBOL_GPL()` lets [a module](book:#ch-zram-glue--api) call the function. The licence and the
description are for the whole seqlz module, which has them once, here.
