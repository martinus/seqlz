# src/seqlz_match.h

The search for copies, and most of the time of a write. The idea is in [How does it find the
repeats?](../how-a-page-shrinks.html) Start with [the loop](#b85).

## The hash

@@ 1-16
@@ 17-38
One multiplication and two shifts. The top bits are the hash, because in a multiplication only those depend on all of the
input.

## How long is a copy?

@@ 39-68
Equal bytes are 0 after the exclusive or, so the position of the first 1 says how many are equal. Nobody can predict in
which half of the 16 bytes the first difference is, so [it isn't asked](../fast-reads.html#branches) but calculated.
@@ 69-84
Most copies are short and never get here.

## The search

@@ 85-100
@@ 101-126
Cleared for each page. So a result never depends on the page before, and every position in the table is inside this page.
@@ 127-169
[The loop where most of the time goes](../how-a-page-shrinks.html#repeat). It loads the bytes of the next position before it has checked this one.
A small core can't run ahead, so otherwise it would wait for them.
@@ 170-176
The last distance wins if both fit. It costs one new byte more, but no bits for the distance.
@@ 177-183
The encoder gets it right away.
@@ 184-197
The positions inside the copy are skipped. Only one near its end goes into the table, which finds most of what would be lost.
@@ 198-202
What is left at the end has no copy.
