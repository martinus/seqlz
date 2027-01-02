# src/seqlz.h

What the tests, the benchmarks and the fuzzers use. The kernel doesn't get this file, it only knows [two
functions](linux-seqlz.h.html).

Why is there more here than the kernel needs? Because a compressor is hard to test as a whole. If a page
is a few bytes too large, is it because of the matcher or the encoder? So here you can [run the matcher
alone](#b44), or give the encoder [sequences that you have made up](#b58), or [build tables](#b20) that
are wrong on purpose.
@intro 2
One line more: the 8 literal tables.
@intro 3
One line more: the code in which a page writes its own table.

## Types

@@ 1-12
With `seqlz_internal.h` in here, a test can see everything, also what isn't meant for others. A normal
library wouldn't do that. But this is not a library for others.

@@ 13-19
One sequence, as in [chapter 2](book:#ch-compression). The compressor doesn't use this struct at all.
The matcher gives [each sequence directly to the encoder](seqlz_encoder.h.html), and there is never a
list of them.

## The tables

@@ 20-35
Called only [when seqlz is built](book:#ch-codes--kernel), and by the tests.

Interesting is what counts as an error. Tables with which the decoder is fine can still be refused,
because [the encoder needs more](seqlz_codes.c.html#b131).
@more {#ch-header--tables} Why isn't there a parameter for the tables?
Neither the compressor nor the decompressor has one. There is just one global `seqlz_tables`, it's
`const`, and all CPUs use the same {{size.tables|grp}} bytes. So the compiler knows its address, and
there is no pointer to pass around. It also means that nobody can use the wrong tables by mistake.
@end
@more {#ch-header--refused} When does it fail?
There are five reasons. For the first four, it's not [a complete code](#ch-compression--complete):

- one code is too long for its table,
- there are more codes than fit,
- there are gaps, so some bits mean nothing,
- there is no code at all.

And the fifth is a symbol that the encoder might need, but that has no code. For a token this is only a
problem if there is no escape.
@end

@@ 36-39
The format as numbers, for the tokens and the length values.

@@ 40-36
And for the literals.

@@ 37-40
And for the page's own table.

## Compressing

@@ 41-43
How many sequences can a page have? Each has a match with at least 4 bytes, so 1024, and then there
might be some literals left at the end.

@@ 44-57
The matcher without the encoder. The tables were trained with this: run it over all the pages, and count
what comes out.

`level` is only checked here, it doesn't change the result any more. Level 3 had [its own
matcher](#ch-matcher--lazy) until December 2026, now all levels use the same.

@@ 58-81
The encoder without the matcher. With it you can make pages that seqlz itself would never write. They
are valid, and the decoder must handle them. One tool, `tools/seqlz-worst/`, uses this to search for the
page that takes longest to read.
@more Why does it check the sequences?
In the beginning it didn't, because only correct sequences ever came from the matcher. Then a fuzzer
tried something else, a match with less than 4 bytes, and the encoder [wrote behind the end of its
buffer](book:#ch-encoder--raw). The compressor could never do this. But a function for tests that
crashes with wrong input is no help either.

It can't check everything. If the block isn't the one that belongs to the sequences, you get a valid
page with something else in it.
@end

@@ 82-79
The whole compressor. The kernel's [`seqlz_compress()`](seqlz_compress.c.html#b10) is just a small
function around it.

With the two pages from zram it always works. It works with less as well, e.g. zswap has only one page.
But then it could fail even if the page would just fit. The encoder doesn't want to count each byte, so
it stops as soon as there are [less than 32 bytes left](book:#ch-encoder--room-check).
@more Why write the literals twice?
At level 2, the literals are first written as they are, and later replaced by the coded ones. This
sounds like a detour. But the encoder doesn't know which table is the best until it has seen all of
them, and that's at the end of the page.

The coded literals can't be written over the raw ones directly, because these are still being read. So
they need a place in between, and that's `st`. The matcher is done at this point and doesn't need it any
more ([more about it](#ch-literals-enc--overview)). At level 3 this isn't enough, so [a part of
`dst`](#ch-encoder--records) is used too.
@end
@anim ends The buffer dst during a real page, from both ends, then turned around
