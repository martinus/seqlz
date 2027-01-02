# src/seqlz.h

What the tests, the benchmarks and the fuzzers use. The kernel doesn't get this file, it only knows [two
functions](linux-seqlz.h.html).

Why is there more here than the kernel needs? Because a compressor is hard to test as a whole. If a page
is a few bytes too large, is it because of the matcher or the encoder? So here you can [run the matcher
alone](#b44), or give the encoder [sequences that you have made up](#b58), or [build tables](#b20) that
are wrong on purpose.

## Types and tables

@@ 1-12
With `seqlz_internal.h` in here, a test can see everything, also what isn't meant for others. A normal
library wouldn't do that. But this is not a library for others.

@@ 13-19
One sequence, as in [chapter 2](book:#ch-compression). The compressor doesn't use this struct at all.
The matcher gives [each sequence directly to the encoder](seqlz_encoder.h.html), and there is never a
list of them.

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

## The matcher and the encoder alone

@@ 36-40
The kernel's functions take a `void *`, and the caller has to know how large the memory must be and how it
has to be aligned. With this struct a test doesn't have to think about it. `u64` takes care of the
alignment.

@@ 41-43
How many sequences can a page have? Each has a match with at least 4 bytes, so 1024, and then there
might be some literals left at the end.

@@ 44-57
The matcher without the encoder. The tables were trained with this: run it over all the pages, and count
what comes out.

@@ 58-79
The encoder without the matcher. With it you can make pages that seqlz itself would never write. They
are valid, and the decoder must handle them. One tool, `tools/seqlz-worst/`, uses this to search for the
page that takes longest to read.
@more Why does it check the sequences?
For the compressor there is no need to, as only correct sequences ever come from the matcher. But then a
fuzzer tried something else, a match with less than 4 bytes, and the encoder [wrote behind the end of its
buffer](book:#ch-encoder--raw). A function for tests that crashes with wrong input is no help.

It can't check everything. If the block isn't the one that belongs to the sequences, you get a valid
page with something else in it.
@end
