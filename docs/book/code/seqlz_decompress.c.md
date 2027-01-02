# src/seqlz_decompress.c

Turns a compressed page back into 4096 bytes. C wants helpers first, so the file reads best from the end:
[`seqlz_decompress()`](#b610) calls [`decode_block()`](#b397), and that has [the loop](#b477).

## Copies

@@ 1-10
@@ 11-36
A copy can overlap with itself: bytes it has just written are bytes it reads next. `copy8()` can do
that, `copy16()` can't.
@@ 37-68
New bytes, 16 at a time, [also when fewer are needed](../fast-reads.html#branches).
@@ 69-95
A distance below 8 is a short pattern that repeats, e.g. all the zeros of a page. The multiplication
fills a register with it, without a loop.
@@ 96-137
The careful copy, for long ones and near the end of the page. Only there it goes byte by byte.

## The bit reader

@@ 138-153
Up to 64 bits, the next one always on top. A damaged page can ask for more bits than it has. Then it gets
zeros, `count` goes below 0, and [the end](#b383) notices.
@@ 154-167
Load 8 bytes, and keep as many as fit. Always the same few operations, no loop. Afterwards there are at
least 56 bits.
@@ 168-186
The last 7 bytes one by one, because what comes after them belongs to somebody else.
@@ 187-207
Long copies have their length as a separate number: a code for its size, then the bits below the top one.

## Undoing the deltas

@@ 208-218
On some pages a new byte is stored as the difference to an earlier one, by exclusive or. Doing it again
brings the byte back.
@@ 219-254
Once for the careful path, once for the fast one. New bytes at the very start of a page have nothing before them, so they
are stored as they are.

## Helpers of the fast path

@@ 255-301
The copy for the fast path. There is room for 40 bytes, so it can write too much. A distance of 0 would be an
error, and is found here because it is already known to be small.
@@ 302-307
One lookup with 11 bits. Any 11 bits start with a valid code, so there is no "not found".
@@ 308-335
How much room the fast path needs. The `static_assert` is important: if someone makes copies longer and forgets this
number, it doesn't compile.
@@ 336-348
[Ask once for two](../fast-reads.html#branches): is there room for `n` copies, whatever they are?
@@ 349-382
Two copies need at most 46 bits, and a refill gives 56. So the bits are enough for two as well.
@@ 383-396
zram has no checksum. The bits have to end exactly where the page does, and this finds many damaged pages.

## decode_block(): before the loop

@@ 397-417
`deltas` is a constant at both calls, so the compiler makes two loops, and neither has to ask.
@@ 418-427
15 bits can count further than a page is long, so this is checked first.
@@ 428-435
All new bytes are decoded [in one go](../fast-reads.html#chains), before the first copy. This needs a buffer
of one page per CPU.
@@ 436-450
Or they are stored as they are. Then the first copy comes right away, so it [asks for all
tables](../fast-reads.html#memory) at once.
@@ 451-464
Up to where the fast path may run. These are numbers and not pointers, because C does not allow a pointer to
before the buffer.
@@ 465-476
The number of copies is not stored. The page is done when the new bytes that are left fill it exactly.

## decode_block(): the loop

@@ 477-493
Rare tokens have no code. They come as a plain 12-bit number after an escape.
@@ 494-505
The distance, with shifts only. The `?:` becomes a conditional move, so there is [nothing to
guess](../fast-reads.html#branches).
@@ 506-533
The fast path: no long length, and enough room for everything. Every second copy skips the questions
about room.
@@ 534-540
The next token is looked up [before the copies](../fast-reads.html#chains), which fill the time until it arrives.
@@ 541-557
Too many new bytes are not noticed here. That's safe: the 16 bytes are always inside a buffer, and the
page is rejected later.
@@ 558-565
One comparison finds a distance that reaches to before the page.
@@ 566-579
The careful path. Here each thing is checked before it's done.
@@ 580-590
`off - 1U` finds two errors at once, as 0 wraps around to a huge number.
@@ 591-600
@@ 601-609
The new bytes at the end, and the last check.

## The function zram calls

@@ 610-625
What zram calls. One bit decides which of the two loops runs.
