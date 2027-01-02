# src/seqlz_compress.c

One page in, one compressed page out. All the work is in the two headers it includes: [finding copies](seqlz_match.html) and
[writing them](seqlz_encoder.html).

## All of it

@@ 1-20
The same 8 KiB are used twice, first for the search and then for [the streams](../new-bytes.html#streams). This works
because the streams need less than the table.
@@ 21-29
The search calls the encoder for each copy it finds, so there is no list in between. Both are inlined here and become
one loop.
