# src/seqlz_internal.h

Small functions that more than one file needs.

## For the compressor

@@ 1-24
@@ 25-35
@@ 36-56
@@ 57-72
Which [kind of distance](../one-token.html#distance) it is, without an `if`. Comparisons are 0 or 1 in C, so they can be added up.
@@ 73-79

## For the decompressor

@@ 80-111
[Asks for all of a table](../fast-reads.html#memory) at once. The requests are then on their way at the same time.
@@ 112-124
