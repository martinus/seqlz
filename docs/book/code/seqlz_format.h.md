# src/seqlz_format.h

The [format](https://github.com/martinus/seqlz/blob/main/docs/format.md) as constants. The two topics about it are [the token](../one-token.html) and [the new
bytes](../new-bytes.html).

## The copies

@@ 1-57
The whole format in one comment.
@@ 58-65
The format can do 16 KiB too, the code can't yet.
@@ 66-85
All of these are a trade: larger tables have shorter codes, but they are [out of the cache](../fast-reads.html#memory) more often.
@@ 86-98
More tokens than codes, so the rare ones [share one](../one-token.html#escape).
@@ 99-108
With a limit for the worst case, the encoder knows that [it always has enough room](seqlz_encoder.html#b111).
@@ 109-125
@@ 126-131
@@ 132-147
Six small numbers in one constant. To get one, it takes a shift and a mask, and nothing has to be loaded from memory.

## The new bytes

@@ 148-156
@@ 157-167
Only the lengths are stored. The codes [follow from them](seqlz_codes.html#b12).
@@ 168-182
@@ 183-213
The width of the sizes is not stored, because both sides can calculate it from the number of new bytes.
@@ 214-241
The [distance for the deltas](../new-bytes.html#deltas). It is never below 8, so 8 bytes can be done at once.
