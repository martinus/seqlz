# src/seqlz_match.h

This is where most of the time of a write goes. The matcher walks through the page and asks at each
position: have I seen these bytes before? For most positions the answer is no, and it has to find that
out up to 4096 times. So the whole file is about one question: how do you say no quickly?

When the answer is yes, it has a sequence: some literals, and a match of `ml` bytes from `offset` bytes
back ([the format](book:#ch-format)). It gives that to `encode_seq()` right away and goes on behind the
match.

If you want to follow the code in the order it runs:

1. [`seqlz_match_block()`](#b77), the matcher, and [the state it starts with](#b91).
2. [One position](#b124), the heart of it. The step-through there runs the real function on two pages.
3. [A hit](#b150): [count how long the match is](#b33), then [hand it over](#b153).

## The hash

@@ 1-16
@anchor ch-matcher--file
Why is a matcher a header file? Because of speed, and because of the kernel. All functions are inline,
so the compiler puts the matcher and the encoder of the file that includes it into one loop ([why this
matters](#ch-matcher--emit)). There are two such files: the compressor, and `seqlz_harness.c`, which
only records the sequences for tests and tools. In the kernel there is just the compressor, so
[`port.py`](book:#ch-zram-glue--what-portpy-changes-in-the-code) pastes the matcher into it, and the
header is gone.

@@ 17-32
The hash decides which of the 4096 slots a position is stored in. It has to be cheap, as it is computed
at each position: it is one multiplication and one shift, because the compiler moves the shift by 24
into the constant.

It does not have to be perfect. When two different strings get the same slot, the matcher sees that when
it compares the bytes, and only misses a match. But the hash decides which matches are found. This is
why the comment is so strict about the constant: with the kernel's `hash_64()` the compressed pages
would be equally good, but other bytes, and all the tests that compare output bytes would have to
change.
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
literals it replaces are coded as well, in about 6 bits each. So the match saves next to nothing. And it
does harm: the matcher takes it and jumps over 4 bytes, and may miss a longer match that starts one byte
later. With the 5-byte hash `seqlz-2` gets smaller pages, not larger ones ([item
5](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/phones.md#5-the-matchers-hash-5-bytes-into-4096-slots-stays)).

It is also faster, especially for the slowest pages. These are the ones with many short matches, and now
there are fewer of them. 6 bytes were tried as well: faster again, but here the pages do get larger
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#zram-prefetch-the-compressed-data-before-decompression)).
@end

## How long is a match?

@@ 33-60
Two 8-byte words are compared with one XOR. Bytes that are equal become zero, so the number of equal
bytes is the number of zero bits at the low end, divided by 8. This is the standard way, and it needs no
loop over the bytes.

What is special is the first round. The natural way is: compare 8 bytes, if they are all equal compare
the next 8. But if a match ends in the first 8 bytes or not depends on the data. It's yes for about 3 of
4 matches, and for the others the CPU has guessed wrong, which is expensive. So this code compares 16
bytes and does not ask in between. It then has only one question, "is there a difference in the 16
bytes?", and here the answer is yes a lot more often. The second comparison is often not needed, and it
is still cheaper than a wrong guess.
@more {#ch-matcher--match-len} An example, and the OR with bit 63
Say `p` holds `ABCDEFGHIJKLMNOP` and `q` holds `ABCDEFGHIJKxMNOP`. The difference is in byte 11.

| | value |
| --- | --- |
| `x1`, bytes 0 to 7 | 0, all equal |
| `x2`, bytes 8 to 15 | `{{ch09.mlen.x2}}`: byte 3 of it is `'L' ^ 'x'` = `0x34` |
| `x = x1 ? x1 : x2` | `x2` |
| <code>__builtin_ctzll(x &#124; 1ULL &lt;&lt; 63)</code> | {{ch09.mlen.ctz}}: bit 2 of byte 3, $3 \times 8 + 2$ |
| result | `8 + ({{ch09.mlen.ctz}} >> 3)` = {{ch09.mlen.len}} |

`__builtin_ctzll()` counts the zero bits at the low end. For 0 its result is undefined, there is no
lowest set bit. Here `x` is never 0, as the `if` above has checked that, but the compiler may not see
this through the select. Setting the top bit makes it safe for any value. It changes nothing for the
others, as only the lowest set bit counts.

Not all compilers do what the comment says. clang turns `x1 ? x1 : x2` into a conditional move. gcc 16
for x86-64 makes a branch of it. In C you can write it in a way that needs no branch, but you cannot
force it.
@end
@more {#ch-matcher--sixteen} Would 16 bytes per round be better for the rest too?
Most matches in memory pages are short: 3 of 4 had less than 12 bytes when it was measured. So the first
round is what counts, and it made the whole compressor about 4% faster
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#the-compressor-second-round-fewer-instructions)).
The loop behind it runs rarely, and with 16 bytes per round it was even a bit slower on the small core
of the phone
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-matcher-on-an-in-order-core-34-fewer-compress-cycles-on-the-a55-same-output-kept)).
@end

@@ 61-76
The rest goes in steps of 8 bytes, and byte by byte only close to the end of the page, where 8 bytes
could go past the end.

A match may overlap itself, e.g. in a page of `ab` repeated all bytes from position 2 on are equal to
the ones 2 before. This function does not care, as it only reads. [The decoder](book:#ch-decode) does
have to care.

## The matcher

@@ 77-90
@anchor ch-matcher
The matcher has a cursor, `pos`, that moves through the page. At each position it makes two guesses
where the next bytes could have been before: at the repeat offset, and where the hash table says. If
both are wrong, the cursor moves one byte. If one is right, it counts the match, hands the sequence
over, and moves the cursor behind it.

That is all. It does not look for a better match, and it does not try to be smart on data that does not
compress. Both were tried, and there is a reason for each: [why greedy](#ch-matcher--plan), [why each
position is tried](#ch-matcher--step).

`with_rec` is of no interest here. It is passed on to the encoder, which at level 3 keeps [a
record](#ch-encoder--records) of each sequence.
@more {#ch-matcher--plan} Why it takes the first match, and why it has only two candidates
**It is greedy.** When there is a match it is taken, even if a longer one starts at the next byte. A
lazy matcher would check that first. A hash chain would remember all earlier positions with the same
hash, and compare them all. Both are well known, both make pages smaller, and both were built here.

They lose for the same reason. The matcher runs at a few cycles per position, and only because the CPU
can predict what happens next: a miss, then a miss, then a miss. Every better search adds questions like
"is this one longer than that one?", and the answer depends on the data. So the CPU guesses, is often
wrong, and one wrong guess costs as much as several positions. Searching harder costs a lot of time for
2% to 4% of the memory. There are cheaper ways to save that, e.g. in the literals
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#levels-3-and-4-a-hash-chain-priced-by-the-tables-as-small-as-zstd-3-on-two-of-four-dumps-and-faster-to-write-and-read-not-kept)).

**It has two candidates**, because they are good at different things. The repeat offset finds the next
field in an array of structs. It needs no lookup, and the offset costs no bits. A fifth to a third of
all matches come from it. The hash table finds everything else, if it still remembers it: a slot has
only the last position.
@end
@more {#ch-matcher--step} Why it does not skip, as `lz4` does
When `lz4` finds no match for a while, it tries only every second position, then every third and so on.
For data that does not compress, e.g. a JPEG, this saves nearly all of the work.

seqlz had this too. Taking it out made normal pages *faster*, by about 3%. The reason is not which
positions are visited, on normal pages this is nearly the same. The reason is that the loop has to
calculate the step, which needs the start of the literals, and there is no CPU register left for it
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

@@ 91-123
The table is empty at the start of a page. There are no pages before, as each one has to be decompressed
alone.

Note that it does not know the difference between "nothing was stored here" and "position 0". It does
not need to. The matcher compares the bytes in any case, and if they are equal, then position 0 is a
real match.

Then the loop is prepared: it always works on values that were loaded one position earlier, [for a good
reason](#ch-matcher--ahead). So the first ones have to be loaded here.

Two lines look strange, and both are about compilers, not about the algorithm. `next` is the same as
`src + 1`, and `cand` is loaded from a table that is known to be empty, so it is always 0. Writing it
the obvious way gives the same result, but then the compiler made other choices for the whole loop
behind it, and it got slower. For `cand` this was measured: clang's code was 2% to 3% slower. With gcc
it was even a bit faster, but Android uses clang
([measured](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#the-matchers-first-candidate-as-a-constant-instead-of-a-load-from-the-cleared-table-levels-1-and-2-write-2-slower-with-clang-not-kept)).
This can also be different with the next version of the compiler. It is not nice, but at least the
comments say it.
@more {#ch-matcher--state} Why the table has 4096 entries of 2 bytes
**2 bytes**, because it stores positions and not pointers. A position in the page has 12 bits. With
pointers, the table would be 4 times as large, for each CPU.

**4096 entries** is one for each position. With half of them more matches are forgotten, and it was not
faster. With twice as many the pages got hardly smaller, but writes got slower, as the table has to be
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

@@ 124-149
Here is where the time goes. On most positions there is no match, so the path to look at is the `if`
block with `pos++`. All of the rest is arranged so that this path is short and has one predictable
branch.

- **Both candidates are loaded, and one branch decides about both.** That is why there is a `|` and not
  a `||`. It is more work than necessary, as the second comparison is not needed when the first is a
  hit. But two branches would mean two chances to guess wrong.
- **The values for the next position are loaded before this one is decided.** If there is no match, and
  mostly there is none, they are needed right away ([more](#ch-matcher--ahead)).
- **`table[h] = pos` comes first.** It has to happen with or without a match. And it must be before the
  next slot is read. Think of a long run of the same byte: then the next position has the same 5 bytes
  and the same slot, and has to find this one.
@stepper match seqlz_match_block() on two pages, statement by statement
@more {#ch-matcher--position} What the single branch is worth
The first version of the matcher asked three questions per position, one after the other. It had 539
mispredicted branches per page. With one question it was 329, and the slowest pages were written almost
20% faster. The price is that both loads always happen, and when everything is in the cache this alone
makes it a bit slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#the-compressor-seqlz-fast)).
This is a common pattern in seqlz: do a bit more work, if it is always the same work.
@end
@more {#ch-matcher--ahead} Why the loop is one position ahead
For one position, everything depends on the thing before: load 8 bytes, compute the hash, load the slot,
load the 4 bytes at this position, compare. Each load takes a few cycles even if it is in the L1 cache.

A big core does not mind. It sees that the next position does not depend on this one, and starts it
while it waits. A [small core](#ch-cpu--in-order) executes the instructions in the order they are in the
program. If the next one needs a value that is not there yet, it stops.

So the program gives it the right order: it starts the loads of the next position, and only then
compares the current one. When the comparison of the next position comes, its values have arrived. This
is called software pipelining. The result is exactly the same, and the small core needs 3% fewer cycles
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-matcher-on-an-in-order-core-34-fewer-compress-cycles-on-the-a55-same-output-kept)).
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
| 16 | `{{ch09.ptr.16.bytes}}` | {{ch09.ptr.16.h}} | {{ch09.ptr.16.cand}} | {{ch09.ptr.16.last}} | {{ch09.ptr.16.rep_hit}} | {{ch09.ptr.16.cand_hit}} |
| 17 | `{{ch09.ptr.17.bytes}}` | {{ch09.ptr.17.h}} | {{ch09.ptr.17.cand}} | **{{ch09.ptr.17.last}}** | **{{ch09.ptr.17.rep_hit}}** | {{ch09.ptr.17.cand_hit}} |
@assert ch09.ptr.miss3to7 == 0 and ch09.ptr[2].cand == 0 and ch09.ptr[2].cand_hit == 0 and ch09.ptr[2].rep_hit == 0 and ch09.ptr[9].cand_hit == 1 and ch09.ptr[17].rep_hit == 1 and ch09.h2.slot == ch09.ptr[8].h

Up to position 8 there is nothing to find. At position 9 the bytes `00 56 34 12 7f` come for the second
time, and the hash table knows that they were at position 1. The match goes on until the low byte of the
third pointer, which is different again.

From there on the page is very regular. The low byte is a literal, and the other 7 are a match at the
repeat offset, 8:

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

These {{ch09.ptr.seqs}} sequences are what [level 3's deltas](book:#ch-format--deltas) are made for: a
literal is hardly ever the same as the one before, but it is larger by 16 nearly every time.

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
	n = seqlz_find(&st, page, seq, 2);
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

@@ 150-152
If both are right the repeat offset wins, because its offset costs no bits. If the other one is longer
is not checked. That was tried, and it made no real difference
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-matcher-without-its-step-writes-1-to-3-faster-kept)).
@more {#ch-matcher--hit} Why it does not look backwards
A match can start earlier than the position where it was found. Then the bytes before `pos` are equal as
well, and one could step back and take them into the match. Most matchers do, and this one did too until
October 2026.

It helped in only 2 of 100 matches, and there by a byte or two. But the question had to be asked for all
of them, and before the length could be counted. Without it, `seqlz-2` writes a page 7% faster on the
phone's big core
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-matcher-without-its-step-back-writes-66-faster-on-the-a76-and-1-to-2-in-the-vm-kept)).
At level 1 the pages got up to 1.3% larger, as there each byte that is not in a match costs 8 bits. How
such a late match looks like is shown [below](#ch-matcher--late).
@end
@more {#ch-matcher--lazy} The lazy step that level 3 had
From October to December 2026 level 3 searched harder. After a short match it looked if there was a
longer one at the next position, and it also stepped back. This saved 1.8% of the memory.

It took about 1.7 µs per page on the phone, mostly for branches that nobody can predict. That is 10
bytes for one µs. The other things level 3 does save more than twice as much for the same time. So it
was removed, and now all levels have the same matcher
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3-with-the-greedy-matcher-its-literals-priced-by-a-sample-and-written-through-slots-14-faster-writes-on-the-mi-9ts-a76-and-10-on-its-a55-for-21-more-bytes-kept)).
Variants in between, e.g. only for very short matches, were not better.
@end

@@ 153-176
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
