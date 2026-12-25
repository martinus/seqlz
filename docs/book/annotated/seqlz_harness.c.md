# src/seqlz_harness.c

Two functions for the tests, and the kernel has none of this. [`seqlz_find()`](#b39) is only the
matcher, and [`seqlz_encode()`](#b130) is only the encoder.

The interesting question is how to do that without writing the matcher a second time. A copy would be
easy, but sooner or later the two would be different, and then the tests test something that nobody
uses.
@intro 2
`seqlz_encode()` codes the literals too, and needs [a buffer](#b122) for that.
@intro 3
`seqlz_encode()` also does what the compressor does for a table of the page's own.

## seqlz_find()

@@ 1-16
The comment is about the trick that follows.

@@ 17-38
The matcher calls `encode_seq()` for each sequence it has found. Here we want something else, just
remember it in a list.

Normally one would use a function pointer for this. But then the compressor would have an indirect call
for each sequence, and this is slow. So the preprocessor does it. The two `#define` lines change the
names, and then the whole matcher is included again. This time it calls `find_seq()`, although the
source says something else.

It's not pretty, but the compressor doesn't have to pay anything for it.

@@ 39-46
@anchor ch-encoder--find
A level that doesn't exist gives no sequences.

@@ 47-50
And run it. The `false` is for the records, which only level 3 needs.

## encode_raw() and seqlz_encode()

@@ 51-65
The other direction: the sequences are already there, so all of them go into the encoder.

@@ 66-99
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

@@ 100-104
For the deltas the encoder has to remember [where the literals were in the
page](book:#ch-encoder--records). This needs some space in `dst`, and if there is none, it works
without.

@@ 105-105
All in.

@@ 106-118
If the page doesn't fit because of the records, try it once more without them. The compressor [does the
same](seqlz_compress.c.html#b35).

@@ 119-121
The page with raw literals is finished.

@@ 122-129
Coded literals need a buffer, normally the work memory. Some tests don't have it, and then this one is
used. In the kernel a `static` buffer like this would be a bug, as two CPUs could use it at the same
time. The tests have only a single thread.

@@ 130-141
Never use more than two pages, even if there is more. It looks strange to not use what you have. But the
test wants exactly the same bytes as the compressor writes, and with more room level 3 could decide
differently.

@@ 142-150
Level 3: first raw, then with deltas and a table of its own.

@@ 151-152
Level 1 and 2: first raw as well.

@@ 153-158
For level 2, code the literals.
@more Before 23rd October 2026 it needed 4 KiB on the stack
It made a copy of all the literals there. For a test program that's no problem. But `src/` can also be
built into a kernel to try something out, and there the whole stack is only 16 KiB on x86-64.
@end

@@ 159-160
And level 1 is done already.
