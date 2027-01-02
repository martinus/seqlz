# src/seqlz_harness.c

Two functions for the tests, and the kernel has none of this. [`seqlz_find()`](#b37) is only the
matcher, and [`seqlz_encode()`](#b71) is only the encoder.

The interesting question is how to do that without writing the matcher a second time. A copy would be
easy, but sooner or later the two would be different, and then the tests test something that nobody
uses.

## seqlz_find()

@@ 1-9
This includes `seqlz_encoder.h`, but not yet the matcher.

@@ 10-19
Instead of the encoder there is only a list, and how long it is.

@@ 20-30
The matcher calls `encode_seq()` for each sequence it has found. Here we want something else, just
remember it. So this has the same parameters, and writes them into the list.

@@ 31-36
Normally one would use a function pointer for this. But then the compressor would have an indirect call
for each sequence, and this is slow. So the preprocessor does it. The two `#define` lines change the
names, and then the whole matcher is included again. This time it calls `find_seq()`, although the
source says something else.

It's not pretty, but the compressor doesn't have to pay anything for it.

@@ 37-45
@anchor ch-encoder--find
The same work memory as for the compressor, because the matcher needs its hash table. Nothing is
compressed here, only the list is filled.

## seqlz_encode()

@@ 46-70
The compressor trusts its matcher, and doesn't check anything. Here the sequences come from outside, so
they are all checked before the first byte is written. The loop goes through the page like the decoder
does. E.g. 3 literals and then a match with offset 4 is wrong, as this would start before the page.
@more {#ch-encoder--raw} The bug that the checks prevent
The encoder calculates `ml - 4`. With a match of 3 bytes this is not -1 but {{ch10.wrap.ml4|grp}},
because the number has no sign. This needs a length value with {{ch10.wrap.extra}} additional bits, much
more than the encoder ever expects. With enough of these it wrote behind the end of its buffer.

Why did no one find it earlier? There were fuzzers already, but all of them used real sequences from the
matcher. Then a new one was written that makes up any numbers. It needed only a few seconds
([#121](https://github.com/martinus/seqlz/issues/121)).

The compressor itself never had this problem. The lesson is a different one: a fuzzer finds only what it
is allowed to try.
@end

@@ 71-89
The other direction: the sequences are already there, so all of them go into the encoder. It gets a start,
one call for each sequence, and an end, and this is exactly what [the
compressor](seqlz_compress.c.html) does. So the bytes are the same.

The last sequence has no match. Whatever the caller has written there is replaced by 0.
