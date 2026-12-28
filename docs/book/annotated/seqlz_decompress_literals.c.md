# src/seqlz_decompress_literals.c

Decoding a Huffman code is slow by nature. To know where the next code starts, you have to know how long
this one was. So each step waits for the one before, and it doesn't help if the CPU could do six things
at the same time.

The way out is in the format. The literals are not stored as one stream but as 8, which are independent
of each other: literal 0 is in stream 0, literal 1 in stream 1, and so on ([the
layout](book:#ch-format--coded)). Now the CPU can work on 8 of these [chains](book:#ch-cpu--chains) at
once. This whole file is about keeping them running side by side.

`decode_block()` calls [`seqlz_decode_literals()`](#b381) once for each page, before its own loop. All
the literals are decoded into a buffer, and then the loop takes them from there. The other side is
[`seqlz_compress_literals.c`](seqlz_compress_literals.c.html).

From the top:

1. [`seqlz_decode_literals()`](#b381) reads [the header](#b306) and [the sizes](#b93) of the streams.
2. [The main loop](#b423) decodes 40 literals per round, with [`lit_refill()`](#b50) and
   [`lit_decode()`](#b77).
3. [The rest](#b474), fewer than 40, and [a check](#b121) that each stream ends where it should.

Level 3 adds [a table of the page's own](book:#f-seqlz_decompress_literals-c-l3). Its lines are
explained there.
@more {#ch-literals-dec--safety} Why no input can make it read or write out of bounds
The same question as [for the rest of the decoder](#ch-decode--safety).

- **Reading the input.** The header is only read when it is there. A refill loads 8 bytes only if there
  is room for that before the end of the input, and no stream moves past this end.
- **Reading into the next stream** is allowed. It is inside the input, so it does no harm. If a stream *uses*
  these bits, the page is damaged, and [the check at the end](#b121) finds that.
- **Reading the tables.** An index of 10 bits can't be outside of a table with 1024 entries.
- **Writing the literals.** At most 8 bytes after the last one, and the buffer has 16 more.
- **Time.** The number of rounds depends only on the number of literals, which is at most one page.
- **Building a page's own table**, at level 3. This is the only loop that runs until the data says stop.
  It ends for any input, after at most 1024 + 257 steps ([why](#b203)). The table itself is only written
  when it is known to have exactly 1024 entries.

The fuzz tests use buffers with exactly the allowed size, so a single byte too far is an error ([the
fuzzers](#ch-zram-glue--fuzzing)).
@end
@more {#ch-literals-dec--cost-read} What coded literals cost when a page is read
There are two parts. One is for each literal: a lookup, a store, and a shift, about 8 instructions. A
large core does several of these at once, a small one does not
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/phones.md#8-coded-literals-on-the-a55-78-instructions-per-literal-at-one-per-cycle)).

The other part is the same for all pages: getting 2 KiB of table into the cache, and copying each
literal a second time from the buffer into the page. For a page with few literals this is most of the
cost. So the compressor codes them only if [it saves enough](#ch-literals-enc--51).

Could the second copy be avoided, by decoding the literals directly into the page? One can put them at
the end of the page, and the loop then writes the page from the front. This works, and saves the buffer.
But for 4 KiB pages it was a bit slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/16k-pages.md#16-kib-pages-tuned-c5-does-not-hold-the-literals-in-the-page-would-fix-it-not-kept)).
@end
@intro 3
Level 3 can send its own table with the page. Then it has to be built before the first literal can be
decoded, for each read of the page. So this has to be fast.

[`read_own_table()`](#b203) reads the code lengths, and [`own_fill()`](#b140) makes a table from them
that looks exactly like the fixed ones. After this the [loops](book:#f-seqlz_decompress_literals-c) of
level 2 run, and don't know that anything is different.

The [deltas](book:#ch-format--deltas) are not handled here. This file only reads which kind it is and
passes it on. The bytes to add are bytes of the page, and [only the main loop has
them](seqlz_decompress.c.html#b220).

## The stream reader

@@ 1-17
Nearly all of the file is for level 2 and up.

@@ 18-49
Loads the last few bytes one by one, with zeros behind them. Where the input ends, the memory of
somebody else might begin.

What if a damaged page uses these zeros as if they were data? Then a stream has used more bits than it
has, and this is [found at the end](#b121). Until then the loop goes on, and with each refill the stream
would move further behind the input. It would not read anything there, but in C such a pointer must not
even exist. So `lit_refill_tail()` stops it at the end. It also says that one bit was used, and this is
what makes the check fail for sure.

Both are used so rarely that they should not get in the way. `noinline __cold` tells the compiler to put
them somewhere else.
@more {#ch-literals-dec--lit_load_tail-the-last-bytes-out-of-the-loop} When is it needed?
Only for a stream that comes closer than {{ch13.refill_room}} bytes to the end of the page. So it is one
of the last streams, and only if the bitstream behind them is short. In [the page of
letters](#ch-literals-enc--example) this is so for stream 7. Its last refill is {{ch13.s7.before_end}}
bytes before the end of the page.
@assert ch13.s7.tail == 1 and ch13.bitstream == letters.b.bytes and ch13.n == letters.coded.len
@end

@@ 50-76
Here is a problem with 8 streams. For each we need the position, the bits, and how many of the bits were
used. That's 24 values, but x86-64 has only 16 registers.

So the number of used bits gets no variable. It is stored in the bits themselves. After a refill the
lowest bit is set to 1, a marker. Each code shifts everything to the left, and the marker moves along.
Where it is now tells how many bits were used. Counting the zeros below it is a single instruction, and
it's only needed for a refill.

There is also only one check for the end. A refill moves on by at most 7 bytes and then loads 8, so up
to 15 bytes before the end everything is fine. This position is calculated once for the page, and is the
same for all 8 streams.

After a refill there are at least 56 bits, and that's enough for 5 literals. `zstd` uses the same trick.
@more {#ch-literals-dec--sentinel} The marker in a figure
Stream 0 of [the page of letters](#ch-literals-enc--example): after a refill, after 5 codes, and after
the next refill.
@assert letters.lits == 201 and ch13.last_lit_byte == 0 and ch13.r.valid_before + ch13.r.new_bits == ch13.r.valid_after

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 250" font-size="12" role="img" aria-label="the 64 bits of stream 0 after a refill, after 5 codes, and after the next refill, with the sentinel 1 moving up and down">
  <text x="100" y="30">after the first refill: {{ch13.s0.bits0}}, ctz = 0</text>
  <rect x="100" y="38" width="{{ch13.fig.w0}}" height="28" fill="none" stroke="currentColor"/>
  <text x="{{ch13.fig.c0}}" y="57" text-anchor="middle">63 bits of the stream, from ip = byte {{ch13.s0.start}}</text>
  <g class="acc">
    <rect x="667" y="38" width="9" height="28" class="fill-acc" stroke="currentColor"/>
  </g>
  <text x="688" y="57">1</text>
  <text x="100" y="80">bit 63</text>
  <text x="676" y="80" text-anchor="end">bit 0</text>

  <text x="100" y="110">after 5 codes of {{ch13.c.bits}} bits: {{ch13.c.after}}, ctz = {{ch13.r.used}}</text>
  <rect x="100" y="118" width="{{ch13.fig.w1}}" height="28" fill="none" stroke="currentColor"/>
  <text x="{{ch13.fig.c1}}" y="137" text-anchor="middle">{{ch13.r.valid_before}} bits not used yet</text>
  <g class="acc">
    <rect x="{{ch13.fig.s1}}" y="118" width="9" height="28" class="fill-acc" stroke="currentColor"/>
  </g>
  <rect x="{{ch13.fig.z1}}" y="118" width="{{ch13.fig.wz1}}" height="28" class="fill-sheet" stroke="currentColor"/>
  <text x="{{ch13.fig.cz1}}" y="137" text-anchor="middle">{{ch13.r.used}} zeros shifted in</text>
  <text x="{{ch13.fig.l1}}" y="162" text-anchor="middle">bit {{ch13.r.used}}</text>

  <text x="100" y="192">next refill: ip += {{ch13.r.used}} &gt;&gt; 3 = {{ch13.r.bytes}}, shift by {{ch13.r.used}} &amp; 7 = {{ch13.r.shift}}: {{ch13.r.bits}}</text>
  <rect x="100" y="200" width="{{ch13.fig.w2}}" height="28" fill="none" stroke="currentColor"/>
  <text x="{{ch13.fig.c1}}" y="219" text-anchor="middle">the same {{ch13.r.valid_before}} bits, then {{ch13.r.new_bits}} new ones</text>
  <g class="acc">
    <rect x="{{ch13.fig.s2}}" y="200" width="9" height="28" class="fill-acc" stroke="currentColor"/>
  </g>
  <rect x="{{ch13.fig.z2}}" y="200" width="{{ch13.fig.wz2}}" height="28" class="fill-sheet" stroke="currentColor"/>
  <text x="{{ch13.fig.l2}}" y="244" text-anchor="middle">bit {{ch13.r.shift}}</text>
  <line x1="{{ch13.fig.s1}}" y1="200" x2="{{ch13.fig.s1}}" y2="228" stroke="currentColor" stroke-dasharray="2 2"/>
</svg>
</div>
<figcaption>Stream 0's 64 bits: the sentinel 1 (accent) marks how many bits were used since ip; a refill moves ip by the whole bytes and shifts by the rest.</figcaption>
</figure>
@end
@more {#ch-literals-dec--refill} The same refill in numbers
The 5 codes, `{{ch13.c.0.lit}}{{ch13.c.1.lit}}{{ch13.c.2.lit}}{{ch13.c.3.lit}}{{ch13.c.4.lit}}`, have
{{ch13.c.bits}} bits. So the marker is at bit {{ch13.c.bits}}, and the refill knows: move forward by
{{ch13.r.bytes}} whole bytes, and then {{ch13.r.shift}} more bits are used.
@assert ch13.s0.odd == 0 and ch13.k.rounds == 5 and ch13.k.streams == 8 and ch13.k.lit_bits == 10

```text
used   = ctz({{ch13.c.after}}) = {{ch13.r.used}}
p      = ip + {{ch13.r.used}} >> 3 = ip + {{ch13.r.bytes}}                 byte {{ch13.r.at}} of the page
load   = {{ch13.r.load_hex}} -> {{ch13.r.load}}
| 1    = {{ch13.r.or1}}
<< {{ch13.r.shift}}   = {{ch13.r.bits}}                    {{ch13.r.used}} & 7 = {{ch13.r.shift}}, the sentinel at bit {{ch13.r.shift}}
```

Now the marker is at bit {{ch13.r.shift}}, and it all starts again.
@assert ch13.c.last_split == 1 and ch13.c.last_prev_byte + 1 == ch13.r.at
@end
@more Doesn't the marker destroy a bit?
It overwrites the last bit of the 8 bytes. But this bit is never used from here. The next refill comes
after at most 50 bits, and loads that byte again.
@end

@@ 77-92
Decode one literal. The top 10 bits are the index into the table. The entry has the literal and the
length of its code, and the bits are shifted by that length.

If the code is shorter than 10 bits, the index also has some bits of the next one. That's no problem, as
the table has [the same entry for all of these](book:#ch-compression--table-decoding).

`mask` is always 63 in the main loop and does nothing. It is for [the end](#b474), where some streams
have no literal left.
@anchor ch-literals-dec--decode

## Sizes and ends

@@ 93-120
To start all streams at the same time, one has to know where they are. The header has the size of each,
packed into as few bits as possible.

Reading a packed number is easy: load 4 bytes at the right place, shift, mask. But the last one could be
so close to the end of the input that 4 bytes are too many. So the sizes are first copied into a small
buffer with some zeros behind them. A `memcpy()` with a variable length would be a function call. Two
overlapping loads with fixed length do the same, for all lengths from 5 to 12.
@more {#ch-literals-dec--sizes} Example: the first and the last size of the page of letters
There are {{ch13.width}} bits for each. The bytes are `{{ch13.size_hex}}`.

| `k` | bit `k * {{ch13.width}}` | byte | shift | `le32` at that byte | size |
| --- | --- | --- | --- | --- | --- |
| 0 | {{ch13.sz.0.bit}} | {{ch13.sz.0.byte}} | {{ch13.sz.0.shift}} | `{{ch13.sz.0.le}}` | `{{ch13.sz.0.low}} & {{ch13.mask}} = {{ch13.sz.0.size}}` |
| 7 | {{ch13.sz.7.bit}} | {{ch13.sz.7.byte}} | {{ch13.sz.7.shift}} | `{{ch13.sz.7.le}}` | `{{ch13.sz.7.le_short}} >> {{ch13.sz.7.shift}} = {{ch13.sz.7.size}}` |
@assert ch13.sz[0].shift == 0 and ch13.sz[7].past == 1

In the last line the load goes past the sizes, and the zeros at the top are those of the small buffer.
@end

@@ 121-139
Does the stream end where it should? This is a check for damage, one of the few there are, as zram has
no checksum.

It is as strict as possible. The codes must end in the last byte of the stream, and what is left of this
byte must be zero. A stream that has used bits of the next one fails, and also one that has a byte too
many.
@more {#ch-literals-dec--ends} Example: three ways to damage a page
Stream 0 of [the page of letters](#ch-literals-enc--example) has {{ch13.e.size}} bytes, so
{{ch13.e.size_bits}} bits. The codes need {{ch13.e.used}} of them. So {{ch13.e.left}} bits are left, and
they are zero.

Now somebody changes one thing. When the book is built all three are tested, and the decoder rejects
them:

| change | what `lit_stream_ends()` sees |
| --- | --- |
| byte {{ch13.e.last}} is `{{ch13.e.bad_val}}` | `{{ch13.e.bad_val}} & {{ch13.e.mask}} = {{ch13.e.bad_masked}}`: a bit after the codes is set |
| stream 0's size is {{ch13.e.size1}} | `left = {{ch13.e.size1_bits}} - {{ch13.e.used}} = {{ch13.e.left1}}`: the codes ran into the next stream |
| stream 0's size is {{ch13.e.size2}} | `left = {{ch13.e.size2_bits}} - {{ch13.e.used}} = {{ch13.e.left2}}`: a whole byte after the codes |
@assert ch13.e.masked == 0 and ch13.e.bad_masked != 0 and ch13.e.left1 < 0 and ch13.e.left2 > 7
@end
@more {#ch-literals-dec--exact} Why so strict?
The first version was not that strict. A stream that was a byte too short was accepted, and decoded with
some bits of the next one. Then it depends on what comes next if a page is valid or not, and this is
hard to describe. With the strict check there is exactly one correct size for each stream, and this is
easy to write into a specification, and easy to test.
@end

## A page's own table

@@ 140-179
Now the table is filled. Each byte has a code length, and the bytes are already sorted by it, one bucket
for each length.

Why is it so simple? Because the codes are [canonical](book:#ch-compression--canonical-codes): the short
ones come first, and within a length they are in the order of the bytes. So the entries can just be
written from the start to the end, and each byte lands where its code will find it. Nobody ever has to
calculate a code.

A code with 3 bits has 128 identical entries. They are written 8 at a time.

@@ 180-193
The same for long codes, which have 2 entries, or just one.

It never checks if the table is full. It does not have to, because the caller has made sure that the
codes give exactly 1024 entries.
@more {#ch-literals-dec--writing-the-entries-length-by-length} Example: the text page
| byte | code | entries | entry |
| --- | --- | --- | --- |
| the space | `{{own.text.code.20}}` | {{own.dt.20.first}} to {{own.dt.20.last}} | `{{own.dt.20.entry}}` |
| `l` | `{{own.text.code.6c}}` | {{own.dt.6c.first}} to {{own.dt.6c.last}} | `{{own.dt.6c.entry}}` |
| `u` | `{{own.text.code.75}}` | {{own.dt.75.first}} to {{own.dt.75.last}} | `{{own.dt.75.entry}}` |
| `a` | `{{own.text.code.61}}` | {{own.dt.61.first}} to {{own.dt.61.last}} | `{{own.dt.61.entry}}` |
| ... | | | |
| `t` | `{{own.text.code.74}}` | {{own.dt.74.first}} to {{own.dt.74.last}} | `{{own.dt.74.entry}}` |
@assert own.dt["20"].first == 0 and own.dt["74"].last == 1023

First all with 3 bits, then all with 4. There are no gaps, and it ends with entry 1023.
@end

@@ 194-202
More work without additional memory: the buckets need 3 KiB. They are put where the literals will be
later. The table has to be ready before the first literal is decoded, so the two never need the place at
the same time.
@more {#ch-literals-dec--own} What is where
The buffer for the literals comes first, and the finished table is behind it. While the table is built,
the literals' part has one row of 256 bytes for each code length. Row 11 is for bytes that don't exist,
and nobody reads it. What this is good for comes [a bit later](#b282).
@assert own.dec.step_max == 16 and own.dt.bytes == 2048 and own.dt.bucket_bytes == 3072
@end

@@ 203-244
Reads the description of the table: a list like "skip 32 bytes, length 3, skip 64, length 4, ..." ([the
format](book:#ch-format--own)). Each byte goes into the bucket of its length.

This is a loop that runs until the data says that it's done. In the kernel one has to be careful with
that. A damaged or malicious page must not keep it running forever. The comment has the proof: each step
either adds a code, and there is only room for 1024, or skips at least one byte, and there are only 256.
@anim owndesc The description of a page's own table, one symbol per step
@more {#ch-literals-dec--own-cost} How it got faster
The first version had a lookup for each symbol, then sorted the bytes by length, then wrote the table.
Now there are buckets instead of the sorting, two symbols are decoded with one lookup, and nearly all
checks have moved out of the loop. All together, building a table takes about a third less time
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#a-pages-own-literal-table-in-the-order-of-the-bytes-decoded-two-lengths-at-a-time-05-smaller-than-by-code-length-reads-29-slower-on-the-a76-kept)).
@end

@@ 245-262
A bit reader for just one stream. It works like [the one for the
sequences](seqlz_decompress.c.html#b149), and refills when there are fewer than 16 bits, the most that
one step can use. Here too the register can have more bits than `avail` says. They do no harm, as the
next refill writes the same bits again.
@anim ownread The loop, one lookup per step, on two real pages

@@ 263-281
`quad` is a [special table](book:#ch-internal--own). It tells for each 8 bits not only the first symbol
but as much as possible: up to two lengths, and the runs before them.

Long runs don't fit into that. They are handled here on their own.

A run doesn't add any code. So a page that has only runs would never fill the table, and the loop would
not stop. That's why this check has to be in the loop, and can't wait until the end.
@more Example: a run of 32
A run is sent as the number of its bits, and then the bits without the first one, as this is always 1.
For 32 that is "6 bits" and `00000`.

A run of 1 has no bits left at all. The shift for that would be by 64, which C does not define. So it's
again two shifts, by 1 and by 63.
@end

@@ 282-296
The normal case: one lookup, up to two lengths.

There is a small trap. The first length can be the last one of the whole table. Then the zeros that fill
the byte come after it, and after them already the first stream. This must not be read as a second
length. But a branch for that would be hard to predict. So the second length becomes "none", and the
code runs as always: the byte goes into row 11, where nobody looks, and nothing is counted.
@more {#ch-literals-dec--the-loop-up-to-two-lengths-per-lookup} Example: the table of the text page, step by step
| step | `top` | `quad[top]` | what the step does | `b` | `space` |
| --- | --- | --- | --- | --- | --- |
| 0 | `{{own.dec.0.top}}` | `{{own.dec.0.e}}` | a run alone, of {{own.dec.0.run}}, {{own.dec.0.used}} bits | | {{own.dec.0.space}} |
| 1 | `{{own.dec.1.top}}` | `{{own.dec.1.e}}` | length {{own.dec.1.l1}} for byte {{own.dec.1.b1}}, the space, {{own.dec.1.used}} bits | {{own.dec.1.b1}} | {{own.dec.1.space}} |
| 2 | `{{own.dec.2.top}}` | `{{own.dec.2.e}}` | a run alone, of {{own.dec.2.run}}, {{own.dec.2.used}} bits | | {{own.dec.2.space}} |
| 3 | `{{own.dec.3.top}}` | `{{own.dec.3.e}}` | length {{own.dec.3.l1}} for byte {{own.dec.3.b1}}, `a`, {{own.dec.3.used}} bits | {{own.dec.3.b1}} | {{own.dec.3.space}} |
| 4 | `{{own.dec.4.top}}` | `{{own.dec.4.e}}` | a run alone, of {{own.dec.4.run}}, {{own.dec.4.used}} bits | | {{own.dec.4.space}} |
| ... | | | | | |
| 19 | `{{own.dec.19.top}}` | `{{own.dec.19.e}}` | length {{own.dec.19.l1}} for byte {{own.dec.19.b1}}, `u`, {{own.dec.19.used}} bits | {{own.dec.19.b1}} | {{own.dec.19.space}} |
@assert own.dec.steps == 20 and own.dec["0"].kind == "alone" and own.dec["1"].kind == "one" and own.dec["4"].run == 2 and own.dec["19"].space == 1024 and own.dec.bits == own.text.desc_bits

You can see that nearly each step does just one thing here. This page has very short codes, and a
description for these takes more bits. The other page in the animation is more typical, there most steps
get two lengths.
@end

@@ 297-305
Now all the checks that could wait: is the table exactly full, are there at most 256 bytes, did it end
before the input did, and are the unused bits zero? Only then the table is written.
@more {#ch-literals-dec--the-checks-at-the-end} What if the input ends in the middle?
Then it reads zeros. A zero is a valid symbol, a length of 9 bits, so the table gets full sooner or
later and the loop ends. After that the check sees that more bits were used than there are.
@end

## The header

@@ 306-319
Reads the header and finds out which table is used.
@anchor ch-literals-dec--the-header-in-read_lit_header

@@ 320-333
Byte 2 has three things in it: the table, the width of the sizes, and if there are deltas. How long the
header is depends on this byte. So first it must be sure that this byte exists, and then that the rest
does.

@@ 334-340
Table 8 means that the page brings its own. 9 to 15 are not used, and so they are rejected. If there is
ever a new version of the format it can use these numbers, and an old decoder will [notice
it](book:#ch-format--version).

`*delta - 1U >= SEQLZ_DELTA_LAST` is again two checks in one. 0 becomes a very large number.

@@ 341-347
A decoder that was built without level 3 can't read these pages.

@@ 348-375
The page has its own table, so build it now. The two tables needed for that are prefetched, because in a
real swap-in they are probably not in the cache.
@more {#ch-literals-dec--own-table-memory} A surprising place where the table must not be
There is a lot of memory just waiting: the page that we should fill. Nothing gets written there before
all literals are decoded. So why not build the table there, and need 2 KiB less for each CPU? This was
done for a while. And it was wrong.

The page may belong to a program. When it reads from a zram device with `O_DIRECT`, the kernel gives
zram the program's own buffer, and the page is decompressed directly into it. Another thread of the
program can write into this buffer at the same time. So it could change the table while the decoder is
using it.

The decoder would still not access any wrong memory. But it would get wrong literals, or report that the
page is damaged, although it is perfectly fine. If a program writes into a buffer that is being filled,
it deserves to get garbage. But it should not be able to make the device report an error.

So the rule is: never put anything into the page that has to be trusted later. The decoder reads back
only what a match or a delta copies, and a wrong byte there is just a wrong byte.
@end

@@ 376-380
A fixed table. The prefetch is started right away, so it is on its way while the sizes are read.

This has more effect than it seems. Each lookup of a stream has to wait for the one before. If the table
is not in the cache, the misses would come one after the other.

## seqlz_decode_literals()

@@ 381-403
The main function. `noinline` is important here. Inlined into the caller, its 8 streams would compete
for registers with the loop there, and then also pages with raw literals get slower, which never even
call this.
@anchor ch-literals-dec
@more {#ch-literals-dec--main} Arrays here, variables in the loop
Most of the code works with the 8 streams as arrays, because it is short and easy to read. Only the main
loop has everything in single variables, `b0` to `b7`. With an array the compiler wants to store each
change back into memory. This is not nice to look at, but it makes a difference
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#six-encoder-and-decoder-changes-with-the-same-bytes-found-by-arm64-instruction-counts-15-less-time-per-page-at-level-2-in-the-vm-08-at-level-1-kept-ten-more-not-kept)).
@end

@@ 404-422
Read the header, then the sizes, then check that all streams are inside the input. Only after that the
pointers to the streams are made. In a damaged page the sizes can be anything, and a pointer to such a
place would already be an error in C.

`b[i] = 1` is the marker of an empty stream, with no bits used. The first refill then does the right
thing without a special case.
@more {#ch-literals-dec--the-sizes-checked-against-the-input} Why is `n_lit` checked twice?
The caller has done that already. But the compiler doesn't know, because the caller is in a different
file. Without this line it has to be prepared for any number, and creates longer code for the loops.
When it was removed, together with another check, the decoder needed clearly more instructions. So it
came back, with a comment.
@end

@@ 423-473
The heart of it. Refill all 8 streams, then take 5 literals from each. This is 40 literals, and there
isn't a single branch in it that depends on the values of the literals. The check for the end of the
input goes the same way nearly always.

The literals come out in the right order: stream 0 has literal 0, 8, 16, and so on. So in each step 8
neighbours are written.
@anim streams The 8 streams of a real page, a round at a time, against one stream
@anchor ch-literals-dec--full-rounds-8-streams-5-literals-each
@more {#ch-literals-dec--cost} Why 8 streams, and not 4 as in zstd?
A lookup takes about 5 cycles on current CPUs, and a stream can't continue before it is done. With 4
streams the CPU has nothing to do for some of that time. With 8 it is busy.

The price is the header. 8 sizes and 8 partly used bytes at the end are a few bytes more than for 4. It
was tried several times, also on the phone. 4 streams save 1 to 3 bytes per page, but the PC gets slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#five-simplifications-measured-in-the-vm-and-on-the-phone-the-literal-streams-as-arrays-kept-four-not)).
@end

@@ 474-516
The rest, 0 to 39 literals. The simple solution would be a loop that decodes one literal at a time. It
would end somewhere else for each page, and be mispredicted.

So all 8 streams do the same steps, also when some of them have no literal left. These decode garbage,
which goes behind the last literal. But their `mask` is 0, so they don't move on. Each stream stops
exactly after its last code, and this is needed for the check at the end.
@more {#ch-literals-dec--the-rest-the-same-steps-for-all-8-streams} Example, and why there are zeros at the end
[The page of letters](#ch-literals-enc--example) has {{letters.lits}} literals. After the rounds one is
left. Stream 0 decodes it, and the 7 others write garbage to positions {{ch13.extra_first}} to
{{ch13.extra_last}}.
@assert ch13.rest_r == 1 and ch13.steps == 0 and ch13.last_lit_byte == 0

Then 16 zeros are written behind the last literal. The main loop copies 16 bytes at a time, and will
read there. In a valid page it overwrites them again. But in a damaged one it might stop before that.
Without the zeros, there would be bytes of the page that was decoded before, maybe from another program,
in a page that somebody can read.
@end
