# src/seqlz_encoder.h

Writes down what the search finds. In a compressed page all new bytes come first and then all bits. But both are found at the same
time, and nobody knows yet where the bits will start. So the output buffer is used from both ends, and [turned around at the
end](#b204).

## Both ends of the buffer

@@ 1-15
@@ 16-36
A second buffer would be simpler, but it would be memory for [every CPU](../zram.html#cpu).

## Bits

@@ 37-46
If somebody changes a table and the sum gets too large, it doesn't compile.
@@ 47-57
@@ 58-69
It always writes 8 bytes, no matter how many of them are complete. The next time it writes over the incomplete one. So there is no loop and no `if`.
@@ 70-77
Tokens without a code are in the table too, with the [escape](../one-token.html#escape) in front. So they need no `if`.
@@ 78-90
A code for the size of the number, then its bits.
@@ 91-103
"The same distance as last time" stores nothing. Instead of an `if` for that, the distance is shifted so far that nothing is left of it.

## Why there is always room

@@ 104-110
For the [deltas](../new-bytes.html#deltas), each new byte needs the one it is compared with. They are collected on the way, at a fixed place behind the new bytes.
@@ 111-129
Compressed data can get larger than the page. This calculates by how much at most, so no line below has to check if there is still room.

## One copy

@@ 130-142
@@ 143-169
16 bytes, also when it's only one. What is too much is overwritten by the next one.
@@ 170-177
@@ 178-193
Token and distance go in together. Most copies need only the one flush at the end.

## Start and end

@@ 194-203
@@ 204-230
The bits were written from the back, so their bytes are in reverse order. Now they go behind the new bytes, 8 at a time.
@@ 231-262
If a page is nearly all new bytes, there was no room to collect the bytes for the deltas. Then all of it is stored as new bytes, and the few copies are
given up.
@@ 263-264
