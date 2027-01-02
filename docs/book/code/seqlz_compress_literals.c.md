# src/seqlz_compress_literals.c

Gives the new bytes short codes, [if it's worth it](../new-bytes.html#raw). Start at the end, with
[`seqlz_code_literals()`](#b297).

## 8 streams at once

@@ 1-24
5 codes fit into the register, whatever they are. So it has to be written only after every fifth.
@@ 25-42
One addition counts two things. Only the lowest 6 bits are the length, the rest is garbage and nobody reads it.
@@ 43-59
@@ 60-77
8 streams don't fit into the registers of x86-64, so it goes through the new bytes twice, with 4 each.
@@ 78-104
The 4 streams don't wait for each other, so the CPU can work on all of them at the same time.
@@ 105-126
What's left is less than one round.
@@ 127-142
The sizes of the streams, so that the decoder can start on all 8 at once. They have as few bits as the number of new bytes allows.

## Which table?

@@ 143-152
Found by trying. Reading short codes takes time, so a few saved bytes are not enough.
@@ 153-161
Every 7th byte is enough to see which table is the best. With every 8th it would always look at the same byte of each pointer.
@@ 162-173
Each stream is written to a place that is large enough for the worst case. So nobody has to know before how long it gets.
@@ 174-191
A sum of 8 bits would overflow soon, so they are moved to 16 bits in time.
@@ 192-214
@@ 215-242
One 64-bit number per byte has its length in all 8 tables. So [one addition tries all of them](../new-bytes.html#tables), and a second one does it for the
deltas.

## Writing it

@@ 243-254
@@ 255-296
First to the work memory, then over the place where the new bytes were. They can't go there directly: the streams would overwrite bytes that are not read yet.
@@ 297-320
The whole decision: codes with or without deltas, or as they are.
