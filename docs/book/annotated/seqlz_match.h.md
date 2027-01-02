# src/seqlz_match.h

This is where most of the time of a write goes. The matcher walks through the page and asks at each
position: have I seen these bytes before? For most positions the answer is no, and it has to find that
out up to 4096 times. So the whole file is about one question: how do you say no quickly?

When the answer is yes, it has a sequence: some literals, and a match of `ml` bytes from `offset` bytes
back ([the format](book:#ch-format)). It gives that to `encode_seq()` right away and goes on behind the
match.

If you want to follow the code in the order it runs:

1. [`seqlz_match_block()`](#b85), the matcher, and [the state it starts with](#b101).
2. [One position](#b127), the heart of it. The step-through there runs the real function on two pages.
3. [A hit](#b170): [count how long the match is](#b39), then [hand it over](#b178).

## The hash

@@ 1-16
@anchor ch-matcher--file
Why is a matcher a header file? Because of speed, and because of the kernel. All functions are inline,
so the compiler puts the matcher and the encoder of the file that includes it into one loop ([why this
matters](#ch-matcher--emit)). There are two such files: the compressor, and `seqlz_harness.c`, which
only records the sequences for tests and tools. In the kernel there is just the compressor, so
[`port.py`](book:#ch-zram-glue--what-portpy-changes-in-the-code) pastes the matcher into it, and the
header is gone.

@@ 17-38
The hash decides which of the 4096 slots a position is stored in. It has to be cheap, as it is computed
at each position: it is one multiplication and one shift, because the compiler moves the shift by 24
into the constant.

It does not have to be perfect. When two different strings get the same slot, the matcher sees that when
it compares the bytes, and only misses a match. But the hash decides which matches are found. So with
another constant the pages would be [about as large](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-matchers-hash-with-a-40-bit-mask-and-a-64-bit-multiplier-better-avalanche-001-to-002-more-memory-not-kept), but they would have other bytes, and all the
tests that compare output bytes would have to change.
@anim hash The three steps of a hash-table matcher, as a model
@more {#ch-matcher--hash} Why the top bits, with a pointer as example
Here are 5 bytes of a pointer on their way into a slot:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 262" role="img" aria-label="The 8 bytes at p loaded as a number, shifted left by 24 so that only the 5 lowest bytes remain, multiplied by zstd's prime, and the top 12 bits of the product taken as the slot {{ch09.h1.slot}}.">
  <g font-size="11">
    <text x="276" y="30" text-anchor="middle">p+0</text><text x="328" y="30" text-anchor="middle">p+1</text><text x="380" y="30" text-anchor="middle">p+2</text><text x="432" y="30" text-anchor="middle">p+3</text><text x="484" y="30" text-anchor="middle">p+4</text><text x="536" y="30" text-anchor="middle">p+5</text><text x="588" y="30" text-anchor="middle">p+6</text><text x="640" y="30" text-anchor="middle">p+7</text>
  </g>
  <g font-size="12">
    <text x="10" y="58">bytes at p, in memory</text>
    <text x="10" y="108">v = get_unaligned_le64(p)</text>
    <text x="10" y="122" font-size="11">bit 63 left, bit 0 right</text>
    <text x="10" y="158">v &lt;&lt; 24</text>
    <text x="10" y="208">(v &lt;&lt; 24) * 889523592379</text>
    <text x="10" y="222" font-size="11">modulo 2^64</text>
  </g>
  <g fill="none" stroke="currentColor" stroke-width="1">
    <rect x="510" y="38" width="52" height="28"/><rect x="562" y="38" width="52" height="28"/><rect x="614" y="38" width="52" height="28"/>
    <rect x="250" y="88" width="52" height="28"/><rect x="302" y="88" width="52" height="28"/><rect x="354" y="88" width="52" height="28"/>
    <rect x="510" y="138" width="52" height="28"/><rect x="562" y="138" width="52" height="28"/><rect x="614" y="138" width="52" height="28"/>
    <rect x="250" y="188" width="52" height="28"/><rect x="302" y="188" width="52" height="28"/><rect x="354" y="188" width="52" height="28"/><rect x="406" y="188" width="52" height="28"/><rect x="458" y="188" width="52" height="28"/><rect x="510" y="188" width="52" height="28"/><rect x="562" y="188" width="52" height="28"/><rect x="614" y="188" width="52" height="28"/>
  </g>
  <g class="acc" stroke="currentColor" stroke-width="2">
    <rect class="fill-sheet" x="250" y="38" width="260" height="28"/>
    <rect class="fill-sheet" x="406" y="88" width="260" height="28"/>
    <rect class="fill-sheet" x="250" y="138" width="260" height="28"/>
    <line x1="302" y1="38" x2="302" y2="66"/><line x1="354" y1="38" x2="354" y2="66"/><line x1="406" y1="38" x2="406" y2="66"/><line x1="458" y1="38" x2="458" y2="66"/>
    <line x1="458" y1="88" x2="458" y2="116"/><line x1="510" y1="88" x2="510" y2="116"/><line x1="562" y1="88" x2="562" y2="116"/><line x1="614" y1="88" x2="614" y2="116"/>
    <line x1="302" y1="138" x2="302" y2="166"/><line x1="354" y1="138" x2="354" y2="166"/><line x1="406" y1="138" x2="406" y2="166"/><line x1="458" y1="138" x2="458" y2="166"/>
    <rect class="fill-sheet" x="250" y="188" width="78" height="28"/>
  </g>
  <g font-size="13" text-anchor="middle">
    <text x="276" y="57">10</text><text x="328" y="57">00</text><text x="380" y="57">56</text><text x="432" y="57">34</text><text x="484" y="57">12</text><text x="536" y="57">7f</text><text x="588" y="57">00</text><text x="640" y="57">00</text>
    <text x="276" y="107">00</text><text x="328" y="107">00</text><text x="380" y="107">7f</text><text x="432" y="107">12</text><text x="484" y="107">34</text><text x="536" y="107">56</text><text x="588" y="107">00</text><text x="640" y="107">10</text>
    <text x="276" y="157">12</text><text x="328" y="157">34</text><text x="380" y="157">56</text><text x="432" y="157">00</text><text x="484" y="157">10</text><text x="536" y="157">00</text><text x="588" y="157">00</text><text x="640" y="157">00</text>
    <text x="276" y="207">{{ch09.h1.prod.0}}</text><text x="315" y="207">{{ch09.h1.prod.1hi}}</text><text x="341" y="207">{{ch09.h1.prod.1lo}}</text><text x="380" y="207">{{ch09.h1.prod.2}}</text><text x="432" y="207">{{ch09.h1.prod.3}}</text><text x="484" y="207">{{ch09.h1.prod.4}}</text><text x="536" y="207">{{ch09.h1.prod.5}}</text><text x="588" y="207">{{ch09.h1.prod.6}}</text><text x="640" y="207">{{ch09.h1.prod.7}}</text>
  </g>
  <g class="acc" fill="none" stroke="currentColor" stroke-width="1.5">
    <path d="M 250 224 L 250 230 L 328 230 L 328 224"/>
  </g>
  <g class="acc" font-size="12"><text x="250" y="248">top 12 bits: {{ch09.h1.slot_hex}} = slot {{ch09.h1.slot}}</text></g>
</svg>
</div>
<figcaption>The 5 bytes 10 00 56 34 12 become slot {{ch09.h1.slot}}; the 3 bytes after them do not count.</figcaption>
</figure>

Why does it take the top 12 bits of the product and not the lowest? In a multiplication a carry only
goes up. So the lowest bit of the product depends only on the lowest bit of the input, and only the top
bits depend on all of it. If we took the low bits, some of the 5 bytes would have no influence on the
slot at all.

How well does it mix? The next pointer in memory starts with `20 00 56 34 12`, so only one byte is
different, and it gets slot {{ch09.h2.slot}}, far away from {{ch09.h1.slot}}. This is important, because
memory is full of values that are nearly the same, and they should not all fight for the same few slots.
@end
@more {#ch-matcher--five-bytes} Why 5 bytes and not 4
The shortest match has 4 bytes, and `lz4` hashes 4. With 5 bytes the table cannot find a repetition of
exactly 4 bytes, except by chance. That sounds like a loss.

But what is such a match worth? At a new offset it costs a token and up to 12 offset bits. The 4
literals it replaces are often coded as well, and then they are short too. So the match saves next to
nothing. And it does harm: the matcher takes it and jumps over 4 bytes, and may miss a longer match that
starts one byte later. With a hash of 4 bytes the pages got larger, not smaller ([item
5](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/phones.md#5-the-matchers-hash-5-bytes-into-4096-slots-stays)).

It is also faster, especially for the slowest pages. These are the ones with many short matches, and now
there are fewer of them. 6 bytes were tried as well, but there the pages get larger again
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-match-length-without-a-branch-in-its-first-16-bytes-14-fewer-branch-misses-in-a-write-on-x86-64-the-same-blocks-kept)).
@end

## How long is a match?

@@ 39-68
Two 8-byte words are compared with one XOR. Bytes that are equal become zero, so the number of equal
bytes is the number of zero bits at the low end, divided by 8. This is the standard way, and it needs no
loop over the bytes.

What is special is the first round. The natural way is: compare 8 bytes, if they are all equal compare
the next 8. But if a match ends in the first 8 bytes or not depends on the data, and nobody can predict
it. So this code always compares 16 bytes, and calculates in which half the first difference is. There is
only one question left, "is there a difference in the 16 bytes?", and here the answer is mostly yes. The
second comparison is often not needed, but it is a lot cheaper than a wrong guess.
@more {#ch-matcher--match-len} An example, and how the mask selects
Say `p` holds `ABCDEFGHIJKLMNOP` and `q` holds `ABCDEFGHIJKxMNOP`. The difference is in byte 11.

| | value |
| --- | --- |
| `x1`, bytes 0 to 7 | 0, all equal |
| `x2`, bytes 8 to 15 | `{{ch09.mlen.x2}}`: byte 3 of it is `'L' ^ 'x'` = `0x34` |
| `same` | all 64 bits set, as `x1` is 0 |
| <code>x = x1 &#124; (x2 &amp; same)</code> | `x2` |
| `__builtin_ctzll(x)` | {{ch09.mlen.ctz}}: bit 2 of byte 3, $3 \times 8 + 2$ |
| result | `(same & 8) + ({{ch09.mlen.ctz}} >> 3)` = {{ch09.mlen.len}} |

When `x1` is not 0, `same` is 0. Then `x` is `x1`, and no 8 is added. So the same mask does both: it
selects the half, and it is the 8 bytes that come before the second one.

`x1 ? x1 : x2` says the same and is easier to read. But gcc makes a branch of
it for x86-64, and this was a good part of all the wrong guesses in a write
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-match-length-without-a-branch-in-its-first-16-bytes-14-fewer-branch-misses-in-a-write-on-x86-64-the-same-blocks-kept)).
@end
@more {#ch-matcher--sixteen} Would 16 bytes per round be better for the rest too?
Most matches in memory pages are short: 3 of 4 had less than 12 bytes when it was measured
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#the-compressor-second-round-fewer-instructions)). So the first round is what counts.

The loop behind it runs rarely, and with 16 bytes per round it was even a bit slower on the small core
of the phone ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-matcher-on-an-in-order-core-34-fewer-compress-cycles-on-the-a55-same-output-kept)).
@end

@@ 69-84
The rest goes in steps of 8 bytes, and byte by byte only close to the end of the page, where 8 bytes
could go past the end.

A match may overlap itself, e.g. in a page of `ab` repeated all bytes from position 2 on are equal to
the ones 2 before. This function does not care, as it only reads. [The decoder](book:#ch-decode) does
have to care.

## The matcher

@@ 85-100
@anchor ch-matcher
The matcher has a cursor, `pos`, that moves through the page. At each position it makes two guesses
where the next bytes could have been before: where the hash table says, and at the repeat offset. If
both are wrong, the cursor moves one byte. If one is right, it counts the match, hands the sequence
over, and moves the cursor behind it.

The strange part is that the two guesses are not about the same position. The repeat offset is tried one
byte further on ([why](#ch-matcher--ahead-rep)).

Apart from that it's as simple as it gets. It does not look for a better match, and it does not try to be
smart on data that does not compress. Both were tried, and there is a reason for each: [why
greedy](#ch-matcher--plan), [why each position is tried](#ch-matcher--step).
@more {#ch-matcher--ahead-rep} Why the repeat offset is tried at the next byte
Think of an array of structs. The matcher has just finished a match, and it ended because one byte was
different. Trying the same offset there again can't work, or the match would have been longer. But right
behind this byte, things are often equal again. So this is where it's worth to look.

And when both guesses are right? Then the repeat offset is taken, although it starts one byte later. It
costs one literal more, but a new offset costs up to 12 bits, and the repeat offset costs none. So
mostly this is the cheaper way.

Another nice effect: the 4 bytes to compare with are needed for the next position anyway, so they are
already loaded. With tables trained for it, writes got faster and most pages a bit smaller
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-repeated-offset-tried-one-byte-further-on-and-tables-trained-for-it-the-swap-cost-39-lower-in-the-vm-and-06-to-20-on-the-mi-9t-kept)).
@end
@more {#ch-matcher--plan} Why it takes the first match, and why it has only two candidates
**It is greedy.** When there is a match it is taken, even if a longer one starts at the next byte. A
lazy matcher would check that first. A hash chain would remember all earlier positions with the same
hash, and compare them all. Both are well known, both make pages smaller, and both were built here.

They lose for the same reason. The matcher runs at a few cycles per position, and only because the CPU
can predict what happens next: a miss, then a miss, then a miss. Every better search adds questions like
"is this one longer than that one?", and the answer depends on the data. So the CPU guesses, is often
wrong, and one wrong guess costs as much as several positions. Searching harder costs a lot of time for
a few percent of the memory, and there are cheaper ways to save that, e.g. in the literals
([hash chains](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#levels-3-and-4-a-hash-chain-priced-by-the-tables-as-small-as-zstd-3-on-two-of-four-dumps-and-faster-to-write-and-read-not-kept), [a lazy step and others](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-match-length-without-a-branch-in-its-first-16-bytes-14-fewer-branch-misses-in-a-write-on-x86-64-the-same-blocks-kept)).

**It has two candidates**, because they are good at different things. The repeat offset finds the next
field in an array of structs. It needs no lookup, and the offset costs no bits. Nearly half of all
matches on the training pages come from it. The hash table finds everything else, if it still remembers
it: a slot has only the last position.
@assert "40" < F("ch02.cls.0.share") < "50"
@end
@more {#ch-matcher--step} Why it does not skip, as `lz4` does
When `lz4` finds no match for a while, it tries only every second position, then every third and so on.
For data that does not compress, e.g. a JPEG, this saves nearly all of the work.

For seqlz this was tried too, and normal pages are *faster* without it. The reason is not which positions are
visited, on normal pages this is nearly the same. The reason is that the loop has to calculate the step,
which needs the start of the literals, and there is no CPU register left for it
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-matcher-without-its-step-writes-1-to-3-faster-kept)).

The price is that a page that does not compress is now searched completely, and that takes longer. But
such pages are few in zram, and it only happens when they are written.
@end
@more {#ch-matcher--emit} Why the encoder is in the same loop
You could first find all the sequences, store them in an array, and encode them afterwards. This looks
cleaner, and it was 6% slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#the-compressor-second-round-fewer-instructions)).

One would expect that two small loops are better than a large one. But the branches of the encoder
depend on the sequence: is there a length value, is the literal run long? A CPU predicts a branch from
the branches taken before it. In one loop, the matcher has just taken branches that say a lot about this
sequence, e.g. how long the match is. In a second loop this history is gone.

So `encode_seq()` is `__always_inline` and called from here. `seqlz_find()` in
[`seqlz_harness.c`](seqlz_harness.c.html) uses the same matcher to get only the sequences. For that it
includes this file a second time, with a `#define` that makes `encode_seq()` another function.
@end

@@ 101-126
The table is empty at the start of a page. There are no pages before, as each one has to be decompressed
alone.

Note that it does not know the difference between "nothing was stored here" and "position 0". It does
not need to. The matcher compares the bytes in any case, and if they are equal, then position 0 is a
real match.

Three things here look strange, and all of them are about compilers and not about the algorithm. `next`
is the same as `src + 1`. `back` is `-last`, so the repeat offset is there twice. And the positions have
64 bits, although a position in the page needs 12. Written in the obvious way it does the same, only the
loop behind it gets slower. This can also be different with the next version of the compiler. It is not
nice, but at least the comments say it.
@more {#ch-matcher--state} Why the table has 4096 entries of 2 bytes
**2 bytes**, because it stores positions and not pointers. A position in the page has 12 bits. With
pointers, the table would be 4 times as large, for each CPU.

**4096 entries** is one for each position. With half of them more matches are forgotten, and it was not
faster. With twice as many the pages got no smaller, but writes got slower, as the table has to be
cleared for each page and does not fit so well into the cache ([item
5](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/phones.md#5-the-matchers-hash-5-bytes-into-4096-slots-stays)).

**Clearing** 8 KiB for each page looks wasteful. The alternative is to keep the old entries and check at
each position if the entry is from this page. That was slower: one `memset()` is cheap, because the CPU
writes many bytes per cycle, and a check in the loop runs thousands of times ([second
round](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#the-compressor-second-round-fewer-instructions)).
It also has a nice effect. Every entry is now a position in this page, before `pos`. So the matcher can
load the bytes there without checking the position, and nothing of the last page, which may have been
from another process, is left.
@end
@more {#ch-matcher--twice} Why there are three copies of the repeat offset
`last` and `back` here, and `e->last` in the encoder always have the same value, only `back` is negative.
One would be enough.

With `back` the address of the repeat candidate is just a sum. With `last` the offset is there when the
encoder needs it. With only one of the two, gcc needs more instructions for x86-64. Reading `e->last`
instead of a copy made it faster on x86-64, and slower on the phone. The phone counts more, so there are
three ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#one-copy-of-the-repeat-offset-in-the-matcher-and-the-encoder-2-to-3-faster-with-gcc-on-x86-64-14-slower-writes-on-the-mi-9t-not-kept)).
@end

@@ 127-169
Here is where the time goes. On most positions there is no match, so the path to look at is the one
that ends with `h = h_next`. All of the rest is arranged so that this path is short and has one
predictable branch.

- **Both candidates are loaded, and one branch decides about both.** That is why there is a `|` and not
  a `||`. It is more work than necessary, as the second comparison is not needed when the first is a
  hit. But two branches would mean two chances to guess wrong.
- **The bytes and the hash of the next position are there before this one is decided.** If there is no
  match, and mostly there is none, they are needed right away. And the repeat offset needs the bytes in
  any case.
- **`table[h] = pos` is between two lookups.** It must come after this position's slot was read, or it
  would find itself. And it must come before the next slot is read. Think of a long run of the same byte:
  then the next position has the same 5 bytes and the same slot, and has to find this one.
@stepper match seqlz_match_block() on two pages, statement by statement
@more {#ch-matcher--inner} Why this is a loop inside of a loop
It would work with a single loop: without a match `continue`, otherwise write the sequence. The inner
loop changes nothing about the result.

But the compiler has to decide which variables are in registers. x86-64 has 16 of them, and in a single
loop there are those of the matcher and those of the encoder. That's too many. gcc kept the ones of the
encoder, and moved some of the matcher's to the stack, although the encoder is only needed when there is
a match. With an inner loop it is clear what belongs together, and this one gets the registers.

It's also a good example for why counting instructions is not enough. The version with a single loop had
fewer of them than the one before, and was slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-positions-without-a-match-in-a-loop-of-their-own-the-swap-cost-29-lower-in-the-vm-writes-15-faster-on-the-mi-9ts-a76-the-same-blocks-kept)).
@end
@more {#ch-matcher--position} What the single branch is worth
One could also ask three questions per position, one after the other. With only one question there are a
lot fewer mispredicted branches, and the slowest pages are written almost 20% faster. The price is that both loads always happen, and when everything is in the cache this alone makes
it a bit slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#the-compressor-seqlz-fast)).
This is a common pattern in seqlz: do a bit more work, if it is always the same work.
@end
@more {#ch-matcher--ahead} Why the loads come first
For one position, everything depends on the thing before: load 8 bytes, compute the hash, load the slot,
load the 4 bytes at this position, compare. Each load takes a few cycles even if it is in the L1 cache.

A big core does not mind. It sees that the next position does not depend on this one, and starts it
while it waits. A [small core](#ch-cpu--in-order) executes the instructions in the order they are in the
program. If the next one needs a value that is not there yet, it stops.

So the program gives it an order where it doesn't have to stop often. All loads are at the top, then
comes the hash of the next position, and the comparisons are at the end. While the 4 bytes of the
candidate are on their way, the CPU already works on the next position.

One could go further, and also load the next slot and the bytes of its candidate in advance. This was
tried. With the inner loop it's more instructions on arm64 and slower on the phone's big core
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-positions-without-a-match-in-a-loop-of-their-own-the-swap-cost-29-lower-in-the-vm-writes-15-faster-on-the-mi-9ts-a76-the-same-blocks-kept)).
@end
@more {#ch-matcher--back} A page of pointers, position by position
The step-through above can show two pages. One is the made-up page of [chapter 5](#ch-trace), the other
is this one: 512 pointers, each 16 larger than the one before. In memory they are
`10 00 56 34 12 7f 00 00`, `20 00 56 34 12 7f 00 00`, and so on.

This is what the matcher sees at the start:

| `pos` | 5 bytes at `pos` | `h` | `cand` | repeat offset | `rep_hit` | `cand_hit` |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | `{{ch09.ptr.1.bytes}}` | {{ch09.ptr.1.h}} | {{ch09.ptr.1.cand}} | {{ch09.ptr.1.last}} | {{ch09.ptr.1.rep_hit}} | {{ch09.ptr.1.cand_hit}} |
| 2 to 7 | ... | ... | 0 | 1 | 0 | 0 |
| 8 | `{{ch09.ptr.8.bytes}}` | {{ch09.ptr.8.h}} | {{ch09.ptr.8.cand}} | {{ch09.ptr.8.last}} | {{ch09.ptr.8.rep_hit}} | {{ch09.ptr.8.cand_hit}} |
| 9 | `{{ch09.ptr.9.bytes}}` | {{ch09.ptr.9.h}} | **{{ch09.ptr.9.cand}}** | {{ch09.ptr.9.last}} | {{ch09.ptr.9.rep_hit}} | **{{ch09.ptr.9.cand_hit}}** |
| 16 | `{{ch09.ptr.16.bytes}}` | {{ch09.ptr.16.h}} | {{ch09.ptr.16.cand}} | **{{ch09.ptr.16.last}}** | **{{ch09.ptr.16.rep_hit}}** | {{ch09.ptr.16.cand_hit}} |
@assert ch09.ptr.miss3to7 == 0 and ch09.ptr[2].cand == 0 and ch09.ptr[2].cand_hit == 0 and ch09.ptr[2].rep_hit == 0 and ch09.ptr[9].cand_hit == 1 and ch09.ptr[16].rep_hit == 1 and ch09.ptr[16].cand_hit == 0 and ch09.h2.slot == ch09.ptr[8].h

Up to position 8 there is nothing to find. At position 9 the bytes `00 56 34 12 7f` come for the second
time, and the hash table knows that they were at position 1. The match goes on until the low byte of the
third pointer, which is different again.

From there on the page is very regular. At position 16 is the low byte of the third pointer, which nobody
has seen before. But the 4 bytes after it are the same as 8 bytes earlier, and `rep_hit` is about those.
So the low byte becomes a literal, and the other 7 are a match at the repeat offset, 8:

| sequence | starts at | `ll` | `ml` | offset |
| --- | --- | --- | --- | --- |
| 0 | {{ch09.ptr.seq.0.at}} | {{ch09.ptr.seq.0.ll}} | {{ch09.ptr.seq.0.ml}} | {{ch09.ptr.seq.0.off}} |
| 1 to 13 | {{ch09.ptr.seq.1.at}}, 24, ..., {{ch09.ptr.seq.13.at}} | {{ch09.ptr.seq.1.ll}} | {{ch09.ptr.seq.1.ml}} | {{ch09.ptr.seq.1.off}} |
| 14 | {{ch09.ptr.seq.14.at}} | {{ch09.ptr.seq.14.ll}} | {{ch09.ptr.seq.14.ml}} | {{ch09.ptr.seq.14.off}} |
| ... | | | | |
| {{ch09.ptr.before_last}} | {{ch09.ptr.seq.509.at}} | {{ch09.ptr.seq.509.ll}} | {{ch09.ptr.seq.509.ml}} | {{ch09.ptr.seq.509.off}} |
| {{ch09.ptr.last}} | {{ch09.ptr.seq.510.at}} | {{ch09.ptr.seq.510.ll}} | {{ch09.ptr.seq.510.ml}} | {{ch09.ptr.seq.510.off}} |
@assert ch09.ptr.odd == 0 and ch09.ptr.seqs == 511 == pointers.seqs

Sequence 14 is an exception, there the addition carries into the second byte, so there are two literals.
And the last pointer is not matched at all, although it could be. The matcher stops 8 bytes before the
end, because it always reads 8 bytes.

These {{ch09.ptr.seqs}} sequences are what the [deltas](book:#ch-format--deltas) are made for: the low
bytes of two pointers in a row are never the same, but they differ only in a few bits.

::: try The sequences of the page of pointers
In the repository, save this as `find.c` and build it, the tables from
`tools/gen-tables/gen-tables.sh seqlz_tables.c`, then
`gcc -O2 -Isrc -o find find.c src/seqlz_*.c seqlz_tables.c`:

```c
#include <linux/unaligned.h>

#include "seqlz.h"
#include <stdio.h>

static struct seqlz_state st;
static u8 page[SEQLZ_BLOCK_SIZE];
static struct seqlz_sequence seq[SEQLZ_MAX_SEQUENCES];

int main(void)
{
	unsigned int i, n, pos = 0;

	for (i = 0; i < SEQLZ_BLOCK_SIZE / 8; i++)
		put_unaligned_le64(0x7f1234560010ULL + 16 * i, page + 8 * i);
	n = seqlz_find(&st, page, seq);
	printf("%u sequences\n", n);
	for (i = 0; i < n; i++) {
		printf("at %4u: ll %u, ml %u, offset %u\n", pos,
		       seq[i].literals, seq[i].match, seq[i].offset);
		pos += seq[i].literals + seq[i].match;
	}
	return 0;
}
```
@program ch09-find

It prints `{{ch09.ptr.seqs}} sequences` and the sequences of the table above, these among them:

@output ch09-find 1-4,15-17,510-512

Fill `page` with your own bytes to see what the matcher makes of them.
:::
@end

@@ 170-177
If both are right the repeat offset wins. `pos` itself then becomes a literal, so the cursor moves on by
one before the match is counted. If the other one would be longer is not checked. That was tried. The
pages get a bit smaller, and the time for it is worth more
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-repeated-offset-tried-one-byte-further-on-and-tables-trained-for-it-the-swap-cost-39-lower-in-the-vm-and-06-to-20-on-the-mi-9t-kept)).

4 bytes are already compared, so the counting starts behind them.
@more {#ch-matcher--hit} Why it does not look backwards
A match can start earlier than the position where it was found. Then the bytes before `pos` are equal as
well, and one could step back and take them into the match. Most matchers do.

It helps in only 2 of 100 matches, and there by a byte or two. But the question has to be asked for all
of them, and before the length can be counted. Without it, seqlz writes a page 7% faster on the
phone's big core, and the pages stay about the same
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-matcher-without-its-step-back-writes-66-faster-on-the-a76-and-1-to-2-in-the-vm-kept)).
How such a late match looks like is shown [below](#ch-matcher--late).
@end

@@ 178-202
@anchor ch-matcher--insert
The sequence goes to the encoder, and the cursor jumps behind the match. The positions in between are
not put into the table. This is a big part of why pages with long matches are so fast to compress: there
is nothing to do for these bytes. But then the matcher also forgets that it has ever seen them. One
position is a compromise: 2 bytes before the end of the match, as `lz4` does it. What comes after a
match often comes again together with its last bytes.

To insert this position it has to load the 8 bytes there. 6 of them are the ones at the new `pos`, which
it needs next. So it shifts them into place and saves a load. The 2 bytes that are missing are zero, and
nobody looks at them: the hash uses 5 bytes, and the comparison 4.

After the loop, all bytes that are left are the last sequence. It has only literals, and often it has
none.
@more {#ch-matcher--late} Example: a copy found 2 bytes late
What happens if a repetition starts in the middle of an old match? Here is a page of random bytes, where
two pieces are copies: bytes 0 to 63 come again at 64, and the 14 bytes from 124 on come again at 398.

The first copy is found at once. The matcher jumps over it, and inserts only position
{{ch09.rnd.first.inserted}}. Now it comes to the second copy:

| `pos` | 5 bytes at `pos` | `h` | `cand` | `cand_hit` |
| --- | --- | --- | --- | --- |
| 398 | `{{ch09.rnd.398.bytes}}` | {{ch09.rnd.398.h}} | {{ch09.rnd.398.cand}} | {{ch09.rnd.398.cand_hit}} |
| 399 | `{{ch09.rnd.399.bytes}}` | {{ch09.rnd.399.h}} | {{ch09.rnd.399.cand}} | {{ch09.rnd.399.cand_hit}} |
| 400 | `{{ch09.rnd.400.bytes}}` | {{ch09.rnd.400.h}} | {{ch09.rnd.400.cand}} | {{ch09.rnd.400.cand_hit}} |
@assert ch09.rnd.first.at == 64 and ch09.rnd[398].cand_hit == ch09.rnd[399].cand_hit == 0 and ch09.rnd[400].cand == ch09.rnd.first.inserted and ch09.rnd[399].cand not in (0, 125)

At 398 and 399 the table does not know the bytes. They were at 124 and 125, inside the match that was
skipped. At 400 it finds position {{ch09.rnd.first.inserted}}, the one that was inserted. So the match
starts 2 bytes too late, and the 2 bytes before it are literals. This is what stepping back would have
found.
@assert ch09.rnd.seq.at == 400 and ch09.rnd.seq.ml == 12
@end
