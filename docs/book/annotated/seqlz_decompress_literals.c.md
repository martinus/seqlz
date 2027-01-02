# src/seqlz_decompress_literals.c

Decoding a Huffman code is slow by nature. To know where the next code starts, you have to know how long
this one was. So each step waits for the one before, and it doesn't help if the CPU could do six things
at the same time.

The way out is in the format. The literals are not stored as one stream but as 8, which are independent
of each other: literal 0 is in stream 0, literal 1 in stream 1, and so on ([the
layout](book:#ch-format--coded)). Now the CPU can work on 8 of these [chains](book:#ch-cpu--chains) at
once. This whole file is about keeping them running side by side.

`decode_block()` calls [`seqlz_decode_literals()`](#b133) once for a page with coded literals, before its
own loop. All the literals are decoded into a buffer, and then the loop takes them from there. The other
side is [`seqlz_compress_literals.c`](seqlz_compress_literals.c.html).

From the top:

1. [`seqlz_decode_literals()`](#b133) reads [the header](#b155) and [the sizes](#b164) of the streams,
   and finds out [how many rounds](#b180) need no check.
2. [These rounds](#b196) decode 40 literals each, with [`lit_refill_8()`](#b52) and
   [`lit_decode_behind()`](#b103).
3. [The rest](#b249) is done with checks, and then [each stream must end](#b117) where it should.
@more {#ch-literals-dec--safety} Why no input can make it read or write out of bounds
The same question as [for the rest of the decoder](#ch-decode--safety).

- **Reading the input.** A page with coded literals has at least 17 bytes, or it is rejected. So the
  header is always there. A stream starts inside of the input, as its size is checked first. In the
  rounds without checks it was calculated before that all the loads fit. In the rest each refill looks
  itself, and no stream moves past the end.
- **Reading into the next stream** is allowed. It is inside the input, so it does no harm. If a stream
  *uses* these bits, the page is damaged, and [the check at the end](#b117) finds that.
- **Reading the tables.** An index of 10 bits can't be outside of a table with 1024 entries.
- **Writing the literals.** At most 16 bytes after the last one, and the buffer has room for these.
- **Time.** The number of rounds depends only on the number of literals, which is at most one page.

The fuzz tests use buffers with exactly the allowed size, so a single byte too far is an error ([the
fuzzers](#ch-zram-glue--fuzzing)).
@end
@more {#ch-literals-dec--cost-read} What coded literals cost when a page is read
There are two parts. One is for each literal: a lookup, a store, and a shift. A large core does several
of these at once, a small one does not
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/phones.md#8-coded-literals-on-the-a55-78-instructions-per-literal-at-one-per-cycle)).

The other part is the same for all pages: getting 2 KiB of table into the cache, and copying each
literal a second time from the buffer into the page. For a page with few literals this is most of the
cost. So the compressor codes them only if [it saves enough](#ch-literals-enc--51).
@end
@more {#ch-literals-dec--into-the-page} Why not decode directly into the page?
Then the second copy would not be necessary, and no buffer either. One can put the literals at the end
of the page, and the loop then writes the page from the front. This works. But for 4 KiB pages it was a
bit slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/16k-pages.md#16-kib-pages-tuned-c5-does-not-hold-the-literals-in-the-page-would-fix-it-not-kept)).

It is also a place to be careful with. The page may belong to a program. When it reads from a zram device
with `O_DIRECT`, the kernel gives zram the program's own buffer, and the page is decompressed directly
into it. Another thread can write into this buffer at the same time. So nothing may ever be put there
that has to be trusted later, e.g. a table or a length. Literals would be fine: if one changes, it is just
a wrong byte, in a buffer that the program itself has overwritten.
@end

## The stream reader

@@ 1-28
How often does a stream have to be refilled? A refill gives at least 56 bits, and a code has at most 10.
So 5 literals can be taken before the next one.

With 5 codes a stream moves on by at most {{ch13.refill_max}} bytes, and then 8 are loaded. So up to
{{ch13.refill_room}} bytes before the end of the input a refill needs no further check. A page with coded
literals always has more than that, and the `static_assert` makes sure that it stays like this.

@@ 29-51
For the last few bytes of the input. They are loaded one by one, with zeros behind them, because where
the input ends the memory of somebody else might begin.

What if a damaged page uses these zeros as if they were data? Then a stream has used more bits than it
has, and this is [found at the end](#b117). Until then the loop goes on, and with each refill the stream
would move further behind the input. It would not read anything there, but in C such a pointer must not
even exist. So it is stopped at the end. It also says that one bit was used, and this is what makes the
check fail for sure.

This is used so rarely that it should not get in the way. `noinline __cold` tells the compiler to put it
somewhere else.
@more {#ch-literals-dec--tail} When is it needed?
Only for a stream that comes closer than {{ch13.refill_room}} bytes to the end of the page. So it is one
of the last streams, and only if the bitstream behind them is short. In [the page of
letters](#ch-literals-enc--example) this is so for stream 7. Its last refill is {{ch13.s7.before_end}}
bytes before the end of the page.
@assert ch13.s7.tail == 1 and ch13.bitstream == letters.b.bytes and ch13.n == letters.coded.len
@end

@@ 52-74
Here is a problem with 8 streams. For each we need the position, the bits, and how many of the bits were
used. That's 24 values, but x86-64 has only 16 registers.

So the number of used bits gets no variable. It is stored in the bits themselves. After a refill the
lowest bit is set to 1, a marker. Each code shifts everything to the left, and the marker moves along.
Where it is now tells how many bits were used. Counting the zeros below it is a single instruction, and
it's only needed for a refill. `zstd` uses the same trick.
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
ip    += {{ch13.r.used}} >> 3 = {{ch13.r.bytes}}                          byte {{ch13.r.at}} of the page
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

@@ 75-86
The same refill with a check, for the streams near the end of the input.

It is one comparison, with a position that is calculated only once for the whole page. One could also
check separately if the stream moves too far, and if 8 bytes can be loaded from there. But both are true
as long as {{ch13.refill_room}} bytes are left, and comparing with a fixed position takes the fewest
instructions
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#the-literal-decoder-without-pointers-past-the-block-the-own-tables-reader-without-its-mask-the-same-blocks-within-2-of-the-cycles-kept)).

@@ 87-102
@anchor ch-literals-dec--decode
Decode one literal. The top 10 bits are the index into the table. The entry has the literal and the
length of its code, and the bits are shifted by that length.

If the code is shorter than 10 bits, the index also has some bits of the next one. That's no problem, as
the table has [the same entry for all of these](book:#ch-compression--table-decoding).

`mask` is always 63 while there are enough literals, and then it does nothing. It is for [the
end](#b249), where some streams have no literal left.

@@ 103-116
A small trick that saves one instruction per literal. An entry has two bytes: the length of the code, and
behind it the literal. To store only the literal it has to be shifted down first. But if one stores both
bytes, one position too early, the literal is at the right place without a shift.

The length is now where the literal before it belongs. So that one has to be written afterwards, and this
is why [the rounds](#b196) go from the last stream to the first. The first one has no literal before it
that could repair this, so it has to shift.

## Ends

@@ 117-132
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
If a stream could be a byte too short and still be accepted, it would be decoded with some bits of the
next one. Then it depends on what comes next if a page is valid or not, and this is hard to describe.
With the strict check there is exactly one correct size for each stream. This is easy to write into a
specification, and easy to test.
@end

## seqlz_decode_literals()

@@ 133-154
@anchor ch-literals-dec
The main function. `noinline` is important here. Inlined into the caller, its 8 streams would compete
for registers with the loop there, and then also pages with raw literals get slower, which never even
call this.

`tab` has nothing to do with the literals. It is used to [prefetch the tables of the
sequences](#b180) on the side.

@@ 155-163
One comparison makes sure that the whole header is there, also the last size. The longest header plus the
load of the last size ends at byte 17, and no page with coded literals is shorter than that.

Then byte 2 is looked at. There are 8 literal tables, and one bit says if there are deltas. All the other
bits must be 0. If there is ever a new version of the format it can use them, and an old decoder will
[notice it](book:#ch-format--version).

The prefetch is started right away, so the table is on its way while the sizes are read. This has more
effect than it seems. Each lookup of a stream has to wait for the one before. If the table is not in the
cache, the misses would come one after the other.
@more {#ch-literals-dec--the-sizes-checked-against-the-input} Why is `n_lit` checked twice?
The caller has done that already. But the compiler doesn't know, because the caller is in a different
file. Without this line it has to be prepared for any number, and creates longer code for the loops.
When it was removed, together with another check, the decoder needed clearly more instructions. So it
came back.
@end

@@ 164-179
To start all streams at the same time, one has to know where they are. The header has the size of each,
packed into as few bits as possible. How many bits that is isn't stored: it follows from the number of
literals.

Reading a packed number is easy: load 4 bytes at the right place, shift, mask. Each size is checked
before the next pointer is made. In a damaged page it can be anything, and a pointer to such a place
would already be an error in C.

`b[i] = 1` is the marker of an empty stream, with no bits used. The first refill then does the right
thing without a special case.
@more {#ch-literals-dec--sizes} Example: the first and the last size of the page of letters
There are {{ch13.width}} bits for each. The bytes are `{{ch13.size_hex}}`.

| `i` | bit `i * {{ch13.width}}` | byte | shift | the 4 bytes as a number | size |
| --- | --- | --- | --- | --- | --- |
| 0 | {{ch13.sz.0.bit}} | {{ch13.sz.0.byte}} | {{ch13.sz.0.shift}} | `{{ch13.sz.0.le}}` | `{{ch13.sz.0.le}} & {{ch13.mask}} = {{ch13.sz.0.size}}` |
| 7 | {{ch13.sz.7.bit}} | {{ch13.sz.7.byte}} | {{ch13.sz.7.shift}} | `{{ch13.sz.7.le}}` | `{{ch13.sz.7.le}} >> {{ch13.sz.7.shift}} & {{ch13.mask}} = {{ch13.sz.7.size}}` |
@assert ch13.sz[0].shift == 0 and ch13.sz[7].past == 1

In the last line only the lowest byte, `41`, is from the sizes. The 3 others are already the start of
stream 0, and the mask removes them.
@assert ch13.sz[7].le[-2:] == "41" and ch13.sz[7].byte == ch13.width - 1
@end

@@ 180-195
Near the end of the input a refill has to be careful. Checking this for 8 streams in each round is a lot
of checks that nearly always say "fine". It is possible to know it before the loop.

No stream starts behind stream 7, and in each round a stream moves on by at most {{ch13.refill_max}}
bytes. So if stream 7 had the worst possible codes, when would it get too close to the end? That many
rounds are safe for all. In most pages the bitstream of the sequences is behind the literals, and it is
long enough that this is no limit at all.

The comment's second part is about `tab`. The loop over the sequences comes next, and it needs its own
tables. These could be prefetched all at once, as it is done for [raw
literals](seqlz_decompress.c.html#b436). But a small core can only have a few loads under way, and the
next prefetch then just waits. Here there is work to do in the meantime, so each round asks for 512 bytes
and decodes 40 literals. After {{ch12.rounds}} rounds all of it is on its way
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#the-decoder-checks-its-room-for-two-sequences-at-once-and-prefetches-in-steps-the-swap-cost-23-lower-in-the-vm-and-53-to-57-on-the-mi-9t-the-same-format-kept)).
@more Example: a page where not all rounds are safe
[The page of letters](#ch-literals-enc--example) has {{letters.lits}} literals, enough for 5 rounds. But
there are only {{letters.b.bytes}} bytes of bitstream behind the literals. Stream 7 starts at byte
{{ch13.s7.start}}, and the page ends at {{ch13.n}}:

`({{ch13.n}} - {{ch13.refill_room}} - {{ch13.s7.start}}) / {{ch13.refill_max}} + 1 = {{ch13.unchecked_room}}`

So {{ch13.unchecked}} rounds are done without a check, and the others [with one](#b249).
@assert ch13.unchecked_room == 2 and ch13.unchecked == 2 and ch13.k_end == 200 and (ch13.n - ch13.refill_room - ch13.s7.start) // ch13.refill_max + 1 == ch13.unchecked_room
@assert ch12.step == 512
@end

@@ 196-248
The heart of it. Refill all 8 streams, then take 5 literals from each. This is 40 literals, and there
isn't a single branch in it that depends on the data.

The literals come out in the right order: stream 0 has literal 0, 8, 16, and so on. So in each step 8
neighbours are written, the [last one first](#b103).
@anim streams The 8 streams of a real page, a round at a time, against one stream
@more {#ch-literals-dec--main} Why 16 variables, and not two arrays?
All the other code here works with the 8 streams as arrays, because it is short and easy to read. Here
each stream has its own variables, `p0` to `p7` and `b0` to `b7`. With an array the compiler wants to
store each change back into memory. This is not nice to look at, but it makes a difference
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#six-encoder-and-decoder-changes-with-the-same-bytes-found-by-arm64-instruction-counts-15-less-time-per-page-at-level-2-in-the-vm-08-at-level-1-kept-ten-more-not-kept)).
@end
@more {#ch-literals-dec--cost} Why 8 streams, and not 4 as in zstd?
A lookup takes about 5 cycles on current CPUs, and a stream can't continue before it is done. With 4
streams the CPU has nothing to do for some of that time. With 8 it is busy.

The price is the header. 8 sizes and 8 partly used bytes at the end are a few bytes more than for 4. It
was tried several times, also on the phone. 4 streams save 1 to 3 bytes per page, but the PC gets slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/decoder.md#five-simplifications-measured-in-the-vm-and-on-the-phone-the-literal-streams-as-arrays-kept-four-not)).
@end

@@ 249-273
What is left, usually fewer than 40 literals. Also the rounds that could not be done without a check.

The simple solution for the last few would be a loop that decodes one literal at a time. It would end
somewhere else for each page, and be mispredicted. So all 8 streams do the same steps, also when some of
them have no literal left. These decode garbage, which goes behind the last literal. But their `mask` is
0, so they don't move on. Each stream stops exactly after its last code, and this is needed for the check
at the end.
@more {#ch-literals-dec--the-rest-the-same-steps-for-all-8-streams} Example: one literal is left
After 5 rounds of [the page of letters](#ch-literals-enc--example) one of the {{letters.lits}} literals is
left. Stream 0 decodes it, and the 7 others write garbage to positions {{ch13.extra_first}} to
{{ch13.extra_last}}.
@assert ch13.rest_r == 1 and ch13.steps == 0 and ch13.last_lit_byte == 0
@end

@@ 274-290
Why the zeros? The main loop copies 16 bytes at a time, so it reads behind the last literal. In a valid
page these bytes are overwritten again. But a damaged one might stop before that. Without the zeros,
there would be bytes of the page that was decoded before, maybe from another program, in a page that
somebody can read.

Then the check for all 8 streams. The end of the last one is where the bitstream of the sequences starts,
and that's what the caller needs to know.
