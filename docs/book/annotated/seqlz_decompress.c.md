# src/seqlz_decompress.c

This is what runs when a program touches a page that was swapped out. The program stands still until the
page is back, so this is the code where time matters most.

The work itself is simple. For each sequence, look up a token, copy a few literals, copy a match. Doing
this is fast. What takes time is waiting: for a branch that was guessed wrong, for memory that is not in
the cache. So most decisions in this file are about not having to wait, and three ideas come up again
and again:

- **Copy too much.** Copying exactly 3 bytes needs a branch that depends on the data. Copying 16 bytes
  doesn't, and the 13 bytes too many get overwritten by what comes next.
- **Check once.** The loop has a [fast path](#b593) and a [slow path](#b633). The fast path is only
  taken when there is enough room for the most it could possibly do, and so it does not have to check
  each copy.
- **Start loading early.** The tables are prefetched before they are needed, and the next token is
  looked up before the copies of the current one.

C wants a function to be defined before it is used, so the file is upside down. To read it from the top:

1. [`seqlz_decompress()`](#b682), the function zram calls.
2. [`decode_block()`](#b443): the header, the literals, and the three limits of the fast path.
3. The loop: [escape](#b565), [offset](#b581), [fast path](#b593), [slow path](#b633), [end](#b679).
4. The helpers: [`next_token_fast()`](#b379), [`copy_match_fast()`](#b323), [`copy_literals()`](#b36),
   [`copy_match()`](#b94), and the [bit reader](#b149).

If you prefer to see it running: the step-through at [the loop](#b565) shows the real `decode_block()`
on two pages, one statement at a time.
@more {#ch-decode--safety} Why no input can make it read or write out of bounds
A decoder in the kernel must be safe for any input, not only for what the compressor writes. Memory can
be damaged, and somebody may try to construct a page that does harm. Such a page may decode to garbage
or be rejected, but it must never touch memory outside its buffers, and never take forever.

Here is the argument, for any bytes and any `src_len`:

- **Reading the input.** The header is read after `src_len >= 2` was checked, raw literals after
  `2 + n_lit <= src_len`. The bit reader loads 8 bytes only when 8 are left, and otherwise goes byte by
  byte.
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
  rounds the page is full. A page's own table at level 3 has a
  [bound](seqlz_decompress_literals.c.html#b174) as well.
- **Things C does not define.** No shift is by 64 or more. In this file no pointer is ever made that
  points outside of its buffer, also not one that is only compared. The literal decoder is less strict:
  in a damaged page the pointer of a stream can end up behind the input, but nothing is read through it.
@assert ch14.max_rounds == 1024

An argument like this can be wrong, so there are other checks too. [Fuzzers](#ch-zram-glue--fuzzing) ran
for billions of inputs with sanitizers that report each wrong access. They also compare the result with
a second decoder, which was written only from the text of the format's specification
([plan.md](https://github.com/martinus/seqlz/blob/main/docs/plan.md#phase-4-reference-implementation-format-spec-fuzzing-20-weeks)).

And what is the slowest page somebody could make? One with very short matches, where each token is
escaped. How much slower it is than normal pages was searched for with a program, for `lz4` as well, and
for both it is about the same factor
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-worst-case-the-slowest-pages-found-cost-13-times-the-p99-of-real-ones-as-for-lz4)).
@end
@more {#ch-decode--limits} Where time is still lost
Mostly in mispredicted branches. A benchmark that decodes the same page twice in a row does not show
them, because the CPU has just learned this page. In a swap-in each page is new
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-decoder-in-a-fault-found-110-branch-mispredictions-per-page-that-a-decode-of-the-same-page-before-hides)).

The two largest that are left:

- [The condition of the fast path](#b593). It goes wrong for sequences with a length value, and which
  ones have it depends on the data. Four ways around it were tried, all were slower
  ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-fast-paths-condition-its-22-misses-per-page-are-the-length-values-four-ways-around-them-slower-not-kept)).
- [The test `off >= 8`](#b323) when a match is copied. One copy that works for all offsets has no
  branch, but it needs so many more instructions that it takes longer
  ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-offset-below-8-one-copy-for-every-offset-saves-12-misses-per-page-and-costs-more-not-kept)).
@end
@intro 2
At level 2 there is an additional step before the loop. [`seqlz_decode_literals()`](#b503) decodes all
the literals into the scratch buffer `wrkmem`. After that, [three pointers](#b522) are set so that the
loop finds them there. The loop itself is exactly the one of level 1. It copies literals from `lit`, and
does not know or care where they came from.
@intro 3
At level 3 the literals can be [deltas](book:#ch-format--deltas): not the byte itself, but the
difference to the byte a few positions before it in the page. To get the byte back, that earlier byte
has to be added.

Why isn't this done while decoding the literals, where it would be out of the way? Because it is not
possible. The earlier byte is an earlier byte *of the page*, and it may well come from a match. It is
only there once the loop has got that far. So the additions are made in the loop, for each sequence:
after the literals are copied, and before the match, as the match may copy from them.

The code for it: [adding 4 or 8 bytes at once](#b220), the [distance](#b241), one function for [the slow
path](#b271) and one for [the fast path](#b301). At the end of the file, [`seqlz_decompress()`](#b685)
selects one of two compiled versions of the loop, so pages without deltas don't pay for any of this.
@more Why the additions stay inside of the page
Both functions write in steps of 16 bytes, and so past the last literal. This is the same trick as
everywhere else in this file, and it is safe for the same reasons. The fast path has enough room, and
`undelta_literals()` takes the larger steps only where the page has 15 more bytes. What gets written
there is garbage, and the match and the next sequences overwrite it before anyone reads it.

And what about the start of the page, where nothing is `dist` bytes before? `undelta_literals()` starts
at the first literal that has such a byte, and the ones before it stay as they are.
@end

## Copies

@@ 1-10
The whole file has just one function that is visible from outside, `seqlz_decompress()` at the end. All
others are inlined into it.

@@ 11-35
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
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#zram-prefetch-the-compressed-data-before-decompression)).
For offsets below 8 there is a better way, [`repeat_pattern()`](#b73).
:::
@end

@@ 36-66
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

@@ 67-72
How far can we go with a register that has a repeated pattern? With offset 3 the register has
`abcabcab`. Written at `d`, it fits again at `d + 6`, where the pattern starts with `a` again. At
`d + 8` it does not fit, there a `c` is needed.

So it is the largest multiple of the offset that is not above 8. One could calculate it, but a division
is slow and the table has only 8 bytes.

@@ 73-93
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

@@ 94-127
The match copy of the slow path. It gets the long matches, up to a whole page, and all those near the
end of the page.

First the offsets below 8: make the pattern, then store it until the match is done. Imagine a page that
ends with a long run of zeros. Copied byte by byte, each load would have to wait for the store just
before it, thousands of times. The very first version of seqlz did this at the end of a page, and those
pages were more than ten times slower than with `lz4`
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#seqlz-lz4s-matches-huffman-coded-sequences-with-static-tables)).
@more {#ch-dec-basics--copy-match} Two matches as examples
With offset 3 and length 20, the register is stored at 0, 6, 12 and 18, as in [the
figure](#ch-dec-basics--pattern).

The page of `abab...` from [chapter 4](#ch-format--example) has a single match with offset 2 and length 4094.
Stores of 8 bytes write the first 4088 bytes of it. After that there are only 6 bytes left in the page,
too few for a store of 8, so these are copied one by one.
@assert ch10.ab.s1.ml == 4094 and ch10.ab.s1.off == 2
@end

@@ 128-148
From offset 8 on, `copy8()` works. The first 16 bytes are copied without a loop, for the same reason as
with the literals: most matches are not longer, and a loop would have to be guessed.

The byte by byte loop at the end is only for the last 7 bytes of the page.
@more {#ch-dec-basics--first16} Why 16 bytes, and not 32
Is more always better? With 32 bytes even more matches would be done without a loop. The normal page got
faster with this. But the slowest pages got slower, as these have a lot of very short matches, and for
each of them 32 bytes are copied for nothing
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#second-round-branches-tails-and-table-sizes)).

Today it hardly matters. This function gets mostly matches of {{ch12.ml_tok}} bytes and more, because
the fast path takes the short ones. It was measured again with a real swap-in, the difference was within
the noise, and it stayed at 16
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#a-branch-or-more-work-again-in-a-swap-in-the-old-choices-hold-and-loops-over-2000-pages-were-never-trained)).
@assert ch12.ml_tok == ch03.token_ml_max + 1
@end

## The bit reader

@@ 149-164
@anchor ch-dec-basics--bit-reader
Codes have any number of bits, but a CPU can only load whole bytes. So `bits` is a small stock of up to
64 bits, with the next one always [at the top](#ch-compression--msb). To use 11 bits as an index one
shift is enough: `bits >> 53`.

`count` is how many of these bits are real. It is signed for a reason. If a damaged page wants more bits
than there are, the reader just delivers zeros, and `count` gets negative. Nobody has to check that for
each read. It is enough to look [once at the end of the page](#b679). Until then the decoder may work
with wrong lengths and offsets, but each of these is checked anyway before it is used.

@@ 165-178
Fill up the stock: load 8 bytes, shift them behind the bits that are still there, and move `p` forward
by the bytes that fit completely.

A simple version would have a loop, "while there is room for a byte, add a byte". That would be a branch
that depends on the data. This one always does the same four operations. After it there are at least 56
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

@@ 179-190
Near the end of the input we can't load 8 bytes any more. zram gives the decoder a buffer with exactly
the compressed size, and what follows might belong to somebody else. So the last few bytes are loaded
one at a time.
@more {#ch-dec-basics--byte-loop} Why not simply load zeros at the end?
One could copy the last bytes into a small buffer with zeros behind them, and always load 8. The decoder
for the literals [does something like that](#ch-literals-dec--refill). Here it would hide an error: the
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

@@ 191-197
Taking bits is a shift and a subtraction. `count` is an `int`, so it can go below zero.

@@ 198-219
A token can only say "15 literals or more". How many more follows as a [length
value](book:#ch-format--length-values), and this function reads it.

The code gives a size class, e.g. "16 to 31", and a few extra bits tell which one it is exactly. A table
lookup has everything: the length of the code, how many extra bits, and the first value of the class.

The two shifts look strange. Why not `>> (64 - x)`? Because `x` can be 0, and C does not define a shift
by 64. x86 e.g. does nothing at all in this case. So it is split into a shift by 1 and one by `63 - x`.
@more {#ch-dec-basics--value} Example: the match length of the `abab...` page
The match has {{ch12.ab.match}} bytes. The token can say at most {{ch12.ml_tok}}, so the value to read
is {{ch12.ab.value}}.

The register is `{{ch12.ab.bits2}}`:

- The top 8 bits are the index {{ch12.ab.idx}}. The entry there is `{{ch12.ab.entry}}`, which means: the
  code has {{ch12.ab.n}} bits, {{ch12.ab.x}} extra bits follow, and the first value of the class is
  {{ch12.ab.base}}.
- Shift out the code, take the top {{ch12.ab.x}} bits. This gives {{ch12.ab.xval}}.
- `{{ch12.ab.base}} + {{ch12.ab.xval}} = {{ch12.ab.value}}`
@assert ch12.ab.code == ml.code[ch12.ab.sym] and ch12.ab.base == 2 ** ch12.ab.x and ch12.ab.count3 == ab.b.pad and ch12.ab.escaped == 1

Small values, 0 to 15, have a code each and no extra bits. Then `x` is 0, and the two shifts give 0.
@assert ch12.ml0.x == 0 and ml.code[ch12.ml0.base] == ch12.ml0.code and ch12.ab.match == 4094
@assert F("ch12.base_max") < 65536
@end

## Deltas, level 3 only

@@ 220-240
Eight additions with a single one. Each byte has to be added on its own, and a carry must not run into
the next byte.

So the top bit of each byte is left out of the addition. The other 7 bits can't overflow out of their
byte, the carry ends up in the free top bit. At the end the top bits are added with a XOR, because this
is an addition without a carry. The compressor [subtracts](#ch-literals-enc--sub-bytes) in the same way.
@anchor ch-literals-dec--undelta
@more {#ch-literals-dec--add8} An example, and why not simply XOR
Two bytes are enough to see it: the deltas `f0 01` plus the earlier bytes `10 00`.

```text
a, the deltas           {{delta.sub.r}}
b, the bytes before     {{delta.sub.b}}
a & low                 {{delta.add.a_lo}}
b & low                 {{delta.add.b_lo}}
sum                     {{delta.add.sum}}
(a ^ b) & ~low          {{delta.add.fix}}
add8()                  {{delta.add.r}}      bytes 00 01, the literals again
a + b                   {{delta.add.plain}}      bytes 00 02: the carry of 0xf0 + 0x10 went into byte 1
```

`f0 + 10` is `100`, and there is no room for the 1. With a normal addition it ends up in the next byte.
@assert delta.add.r == delta.sub.a and delta.add.plain == "0x0000000000000200"

The first version of the deltas used XOR instead, a single instruction. But a difference is better for
compression. Take a counter that goes from `7f` to `80`: the difference is 1, but the XOR is `ff`. Small
steps should give small numbers, and with XOR they often don't. It was worth the additional instructions
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3-stores-its-literals-as-deltas-not-xors-084-fewer-bytes-than-the-xor-kept)).
@end

@@ 241-251
How far back is the byte we have to add? Two of the three kinds of delta use a fixed distance, 4 or 8,
for the whole page. The third one takes it from the offset of the sequence before
([why](book:#ch-format--deltas)).

@@ 252-270
Add 16 bytes, in words of 8 if possible and otherwise 4.

Why not always 8? The word may only read bytes that are already done. With distance 4, a word of 8 bytes
would also need its own first 4 bytes, and those are still deltas at that time.

@@ 271-300
The additions for the slow path. The literals are already copied into the page, and are now changed in
place.

For the first few bytes of a page there is nothing before them, so they are stored as they are. `k`
starts behind them.

Then steps of 16 bytes, if there is room also past the last literal. This way there is no loop for the
remaining bytes, which would run a different number of times for each sequence.
@more Is the byte `dist` back always finished?
It has to be, otherwise we would add a delta instead of a byte. It is either before this sequence, and
then it was finished some time ago. Or it is a literal of this same sequence, and then a previous word
has just finished it, as the loop goes forward.

This is also why the distance is never below 4, the size of the smallest word.
@end
@more Example: the first pointers of a page
The [page of pointers](#ch-matcher--back) starts with {{delta.ptr.rec.0.ll}} literals. The kind of delta
is `SEQLZ_DELTA_8`, as a pointer has 8 bytes.

- The literals arrive as `{{delta.ptr.deltas}}`, the first 9 of these bytes.
- The first 8 have nothing before them. They are the first pointer, unchanged.
- Byte 8 is a delta: `10`, plus the byte 8 positions before, also `10`, is `20`. This is the start of
  the second pointer.

So `20` is written at byte 8. The other bytes of the step were garbage, and the match that follows
overwrites them with the rest of the second pointer.
@assert delta.ptr.rec[0].ll == 9 and delta.ptr.rec[0].pos == 0 and delta.ptr.pick == ch06.DELTA_8 and delta.ptr.plain == "10 00 56 34 12 7f 00 00 20 30 40 50" and delta.ptr.deltas == "10 00 56 34 12 7f 00 00 10 10 10 10"
@end

@@ 301-322
The same for the fast path, and here copying and adding are one step. There are at most 14 literals, so
16 bytes are always enough: no loop, and it does not matter how many literals there are.

Only at the start of the page, where there is no earlier byte, it does it in two steps like the slow
path.
@more Example: the second sequence of the page of pointers
It has {{delta.ptr.rec.1.ll}} literal, at byte {{delta.ptr.rec.1.pos}}:

| bytes at `lit` | plus the 8 bytes at `d - 8` | at `d` after the first `add8()` |
| --- | --- | --- |
| `{{delta.ptr.fast.before}}` | `{{delta.ptr.fast.ref}}` | `{{delta.ptr.fast.after}}` |

Only the first byte is a literal, `10 + 20 = 30`, the start of the third pointer. The others are
garbage. The match with 7 bytes comes next and writes the rest of the pointer over them.
@assert delta.ptr.rec[1].ll == 1 and delta.ptr.rec[1].pos == 16 and delta.ptr.rec[0].ll + 7 == 16 and delta.ptr.fast.before[:2] == "10" and delta.ptr.fast.after[:2] == "30"
@end
@more {#ch-literals-dec--counters} Animation: a page of counters
Here the page has counters of 4 bytes, each a little larger than the one before. Level 3 selects
`SEQLZ_DELTA_4` for it. You can see the first sequence go through `undelta_literals()` and the second
one through `copy_undelta_fast()`.

@anim undelta The first bytes of the page of counters, one copy, `add4()`, byte or match per step: the deltas copied into the page, the bytes 4 before added back word by word, then the fast path's 16 bytes, read from the scratch. Every byte is one the real `seqlz_decompress()` had in the page at that step, recorded with a hook on its `add4()`, or a delta still in the scratch.
@end
@more {#ch-literals-dec--undelta-cost} What the deltas cost
More than one would expect from so few literals. With a small distance each word needs bytes that the
word before it has just written, so the words can't run at the same time. And the additions are done for
16 bytes, also when there is just one literal.

Two changes made it better, and both removed branches: steps of 16 bytes instead of a loop over what is
left, and picking the distance once for the whole page
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-deltas-undone-16-bytes-at-a-time-their-distance-picked-once-per-block-22-to-30-fewer-branch-misses-per-page-with-deltas-level-3s-warm-reads-006-to-010-µs-faster-on-the-mi-9t-kept)).
Later `copy_undelta_fast()` was changed to add while copying, before that it was copy first, then add
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#four-level-3-changes-from-arm64-instruction-counts-054-bytes-per-page-less-09-less-time-per-page-on-the-mi-9ts-a76-and-20-on-its-a55-kept)).
@end

## Helpers of the fast path

@@ 323-346
A match in the fast path has 4 to 34 bytes, and there is room for 40. So no byte by byte loop is needed,
just a few `copy8()`.

But why not always copy 40 bytes, and have no branch at all? It was tried. There are fewer wrong
guesses, and it is still slower. The additional loads often need what the store just before them has
written, and have to wait for it
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#a-branch-or-more-work-again-in-a-swap-in-the-old-choices-hold-and-loops-over-2000-pages-were-never-trained)).
The two branches here are also not that hard to guess, as most matches are short.

@@ 347-364
For offsets below 8, store [the pattern](#b73) five times. This is enough for nearly all the matches,
and there is no loop to guess. Stores without loads are cheap, so here doing too much is the better
choice.
@more When are five stores not enough?
The smallest step is {{ch14.cmf.min_step}}, for offset {{ch14.cmf.min_step_off}}. Then the five stores
cover {{ch14.cmf.five_stores}} bytes, so a match of 34 bytes needs the loop after them. With a step of 8
they cover {{ch14.cmf.five_stores_8}}.
@assert ch14.cmf.min_step == 5 and ch14.cmf.min_step_off == 5 and ch14.cmf.step1 == ch14.cmf.step2 == ch14.cmf.step4 == 8 and ch14.cmf.room == 40

When the book is built, a program tries all offsets and all lengths. The last byte written is always
inside the {{ch14.cmf.room}} bytes of room.
@end

@@ 365-378
Get the next token: use the top 11 bits as an index, done. There is no "code not found". The code is
[complete](book:#ch-compression--complete), so any 11 bits start with a valid code.

This one is used for the first sequence and after a slow one. The fast path has its own version below.
@more {#ch-decode--next-token} Why it does not always refill
A refill is a load, and the lookup needs its result. So refilling each time means each lookup has to
wait for a load that comes before it. Usually there are still enough bits from the last time: a token
and its offset need at most {{ch14.need}}, and a refill gives 56 or more. If we refill only when needed,
most lookups can start immediately
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#zram-prefetch-the-compressed-data-before-decompression)).
@end

@@ 379-408
The version for the fast path. It does two things differently.

It is called **before** the copies of the current sequence. The lookup is a load, which takes a few
cycles, and a small core that runs everything [in order](book:#ch-cpu--in-order) can use that time for
the copies.

And it does not check if a refill is needed. It refills for every second sequence, no matter what. A
check would depend on the data. A branch that alternates is something each CPU can guess.
@more {#ch-decode--bits-left} Why there are always enough bits
After a refill there are at least 56. One sequence needs at most 11 bits for the token and 12 for the
offset:

| most offset bits | one fast sequence | two | left of 56 |
| --- | --- | --- | --- |
| {{ch14.max_off_bits}}, class 3 | {{ch14.fast_seq_bits}} | {{ch14.fast_two_bits}} | {{ch14.fast_left}} |
@assert ch14.class3_bits == ch14.max_off_bits

So two sequences always fit, with a few bits to spare. An escaped token needs 12 bits more, but it does
its own refill.

After a slow sequence we can't be sure about the 56 bits. This is why the slow path sets `skip` to 0:
the next fast sequence starts with a refill. The bits of that sequence itself are there, because
`next_token()` has checked for them.
@end
@more {#ch-decode--refill-branch} A branch that only looked harmless
The check "are there still 23 bits left" was here before. It saves a load, and in the kernel it had made
the decoder faster. Later the branches were counted one by one, for pages that the CPU sees for the
first time, and this check was the worst one of the whole decoder
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#which-branches-three-in-the-sequence-loop-are-58-of-the-130-misses-of-a-page-seen-once)).

The schedule sometimes refills when it is not necessary. This costs a few instructions, and that is much
less than a wrong guess. It got faster on the PC and on the big core of the phone. The small core got a
bit slower, most likely because it can't do the unneeded work on the side
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-refill-without-its-branch-every-second-fast-sequence-63-ns-less-per-swap-in-on-x86-64-and-the-a76-kept)).
For one loop on all CPUs [that was accepted](#ch-decisions--one-loop-for-all-cores).
@end

@@ 409-416
How much room does the fast path need? Once this is known, a single comparison for each buffer is
enough, and no copy has to check anything.

The price is that everything near the end of the page has to go through the slow path. That's only the
last few sequences.
@more {#ch-decode--rooms} The three rooms in a figure
At most {{ch14.fast_nl}} literals and {{ch14.cmf.room}} bytes of match are {{ch14.cmf.max_write}} bytes.
It is rounded up to {{ch14.room.page}}.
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
    <text x="440" y="70" font-size="11">d_fast = d_end - 64</text>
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
<figcaption>Where the fast path may start: at least 64 bytes before the end of the page, of which it writes at most 54; at least 16 readable bytes of literals; at least 8 bytes of bitstream.</figcaption>
</figure>
@end

## decode_block(): the loop

@@ 417-442
A length value can follow for the literals, or for the match. The fast path wants neither. This was
turned into a single bit when [the table was built](seqlz_codes.c.html#ch-codes--token), so it is one
test and not two comparisons.

The `static_assert` connects two things that are far apart. How long a match can be in a token is
decided by the format. How much room there is, is decided here. If someone changes the format and
forgets about this, it doesn't compile. Without it one would have a decoder that sometimes writes past
the end of the page.

@@ 443-465
@anchor ch-decode
Now the main function. It decodes one page. The panel below has it as a flowchart.

`deltas` is always a constant, `true` or `false`, see [the end of the file](#b685). `check_block_end()`
is explained [where it is used](#b679).
@more {#ch-decode--paths} The loop as a flowchart
The **fast path** takes all sequences with short lengths that are not near an end. On a normal page
these are most of them, six out of seven
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#the-fast-paths-condition-its-22-misses-per-page-are-the-length-values-four-ways-around-them-slower-not-kept)).
The **slow path** takes the rest and checks everything.

<pre class="mermaid">
flowchart TB S["decode_block():<br/>prefetch tables, header,<br/>literals raw or decoded"] --> N0["tok =
next_token()"] N0 --> E{"escape?"} E -->|yes| X["refill, read 12 bits,<br/>tok = token_entry(idx, 0)"] E -->|no|
O X --> O["offset from the entry,<br/>drop code and offset bits"] O --> C{"no length value,<br/>d &lt;=
d_fast,<br/>lit &lt;= lit_fast,<br/>br.p &lt;= in_fast?"} C -->|"yes: fast path"|
F["next_token_fast():<br/>next token first,<br/>refill every second time"] F --> FC["copy16()
literals,<br/>level 3: copy_undelta_fast(),<br/>check off,<br/>copy_match_fast()"] FC --> E C -->|"no:
slow path"| L["ll value if any,<br/>check nl, copy_literals(),<br/>level 3: undelta_literals()"] L -->
M["ml value if any,<br/>check off and len,<br/>copy_match()"] M --> D{"literals left =<br/>bytes left?"}
D -->|yes| END["last sequence:<br/>copy_literals() the literals left,<br/>then the end checks"] D -->|no|
NT["tok = next_token(), skip = 0"] NT --> E
</pre>

Only the slow path can leave the loop. The last match of a page always ends up there, because after it
there are no 8 bytes of input left.
@end

@@ 466-474
@anchor ch-decode--setup
`last` is the offset of the previous sequence. The first sequence has none before it, so [the
format](book:#ch-format--offsets) says it is 1. This is quite useful: a page that starts with a run of
the same byte can use it.

@@ 475-477
Which kind of delta the page uses. `seqlz_decode_literals()` will set it.

@@ 478-481
The distance for the deltas, 4 or 8. It stays 0 if it is different for each sequence.

@@ 482-501
Before anything else, ask for the tables. When a page is swapped in, they are most likely not in the
cache any more. Without this, the loop would run into one cache miss after the other and wait for each.
Now they are all on their way at the same time, while the header is read and the literals are decoded
([more about this](book:#ch-dec-basics--prefetch)).

The header has 15 bits for the number of literals, and one that says if they are coded.
@anim misses A model of 8 cache misses, one after another or overlapped

@@ 502-502
If this bit is set the literals are Huffman coded, which only levels 2 and 3 do.

@@ 503-511
All literals are decoded now, before the loop, into the buffer `scratch`. Why not one by one, when they
are needed? Because in one go they can be [decoded 8 at a time](book:#ch-literals-dec), and this is a
lot faster. The price is this buffer, one page for each CPU.

It returns the position where the bitstream starts.

@@ 512-521
Looking at `delta` for each sequence would be two tests each time. For two of the three kinds the
distance is the same for the whole page, so it is picked once here.

@@ 522-526
Now the literals are plain bytes in a buffer, exactly as at level 1. From here on the loop doesn't see a
difference.
@more {#ch-decode--lit-bound} Why `lit_bound` is 16 bytes behind the literals
The loop copies 16 bytes at a time, so it reads past the last literal. `seqlz_decode_literals()` has
written 16 zeros there for this.

The buffer is larger than that, so why not allow reading up to its end? Because it still has the
literals of the page that was decoded before. A damaged page could then copy bytes of another page,
maybe one of another program, into its output before the error is noticed. With this limit it can only
get zeros.
@end

@@ 527-530
A decoder built for level 1 only can't read these pages.

@@ 531-540
Raw literals don't have to be copied anywhere. They are read directly from the compressed page. Behind
them there is the bitstream, so if the loop reads a few bytes too many it is still inside the input.
@anim abbits The 9-byte example page, one field per step

@@ 541-553
The limits for the fast path, calculated once.

Why are two of them numbers and not pointers? The input can be shorter than 8 bytes, and then
`s_end - 8` would point to somewhere before the buffer. In C even creating such a pointer is undefined,
also if it is never used. A number doesn't have this problem. It is smaller than the position of the
reader, so the comparison is false and the fast path is not taken.

@@ 554-564
When does the loop end? The format does not store the number of sequences. It doesn't have to: when
exactly as many literals are left as there are bytes missing in the page, no match can follow any more
([the end](book:#ch-format--end)).

This would be two subtractions and a comparison for each check. It is rearranged here so that one side
is a constant, and `d - lit` is all that is left to calculate.

@@ 565-580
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

**The page of [chapter 5](#ch-trace)** is more normal. {{ch14.fast}} of its {{ch14.seqs}} sequences take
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

@@ 581-592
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
@assert ch14.tk.a.SHIFT == 1 and ch14.tk.a.raw_bits == 1 and ch14.tk.c.BACK == 0 and ch14.tk.c.n == 4

For the repeat offset the shifts give nonsense. That's fine, as `last` is used instead.
@end

@@ 593-616
The fast path. The condition asks if everything that could go wrong can't: no length values, enough room
in the page, enough literals, enough input. If this is the case the rest runs with hardly any check.

Then, in this order: start loading the next token, copy 16 bytes of literals, check the offset, copy the
match.

The comment explains why the number of literals is not checked. It is not obvious, so [there is a panel
about it](#ch-decode--nl-unchecked).
@more {#ch-decode--fast} What each part of the condition is good for
- `!tok_has_value(tok)`: no length value, so there are at most 14 literals and the match has at most 34
  bytes.
- `d <= d_fast`: with these lengths, all copies fit into the page.
- `lit <= lit_fast`: 16 bytes can be read from the literals.
- `br.p <= in_fast`: 8 bytes can be loaded for the refill.

What is left to check is the offset. `off - 1U >= d - dst` does two checks at once. Is the offset too
large, or is it 0? For 0 the subtraction wraps around to the largest number there is, and this is
certainly too large.
@end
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
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#zram-prefetch-the-compressed-data-before-decompression)).
Now there is a test that has such a page, and the slow path compares `lit` first.
:::
@end

@@ 617-622
With deltas, copy and add at the same time. It must be done before `last` is changed, because the
distance can depend on the offset of the sequence *before*.

@@ 623-623
Without deltas, 16 bytes are copied. How many of them are literals doesn't matter here.

@@ 624-632
Check the offset, copy the match, and go on with the token that was loaded at the start. `continue`
skips the check for the end, because the last match can never be here.

@@ 633-641
The slow path: length values, long copies, and everything near an end. Here each thing is checked before
it is done.

`lit > lit_end` has to be first. If `lit` is already too far, the subtraction after it would wrap
around, and the check would [let everything pass](#ch-decode--nl-unchecked).
@more {#ch-decode--slow} Why it is fine that this path is slow
It is only slow in comparison. When there is a length value, the sequence has many literals or a long
match, and so it creates many bytes at once. A bit more work per sequence does not matter much then. The
fast path is for those that create only a few bytes.
@end

@@ 642-645
With deltas, add the earlier bytes. This has to happen before the match, which might copy from these
literals.

@@ 646-646
The literals are done.

@@ 647-668
The same for the match. A length value could make it longer than the page. `len > d_end - d` finds that.

Then the check for the end. If more sequences follow, `skip = 0` makes sure that the fast path starts
with a refill.

@@ 669-673
The rest of the literals, which fill the page exactly.
@more {#ch-decode--last-copy} Why there is no check
There are two ways to get here, and both have already compared the literals left with the room left.
Either the loop ended because the two are equal, or the whole page has only literals and the header says
there are 4096.
@end

@@ 674-678
The last literals can be deltas as well.

@@ 679-681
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

`(unsigned int)br->count >= 8U` checks both directions at once, like the check of the offset. A negative
number becomes a very large one.
@end

## seqlz_decompress()

@@ 682-684
This is what zram calls.

@@ 685-696
When the literals are coded, a single bit in the third byte of the page tells if they are deltas. Then
one of two versions of the loop is called. In the source it is one function, but the compiler creates
two copies of it: one where all the `if (deltas)` are always true, and one where they do not exist.
@more {#ch-decode--deltas} Why two copies of the loop
The first try was one loop with a test for each sequence. The test always has the same result, so the
CPU guesses it right each time. Still it made pages *without* deltas slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md#level-3-xors-its-literals-with-an-earlier-byte-of-the-page-38-fewer-bytes-than-seqlz-3-of-15-october-kept)).
Most likely it is the registers: what the deltas need has to be kept somewhere, and then there are not
enough for the rest.

The kernel gets a bit larger because of that. [The compressor](#ch-encoder--wrappers) has the same
trade.
@end

@@ 697-702
`EXPORT_SYMBOL_GPL()` lets [a module](book:#ch-zram-glue--api) call the function. The licence and the
description are for the whole seqlz module, which has them once, here.
