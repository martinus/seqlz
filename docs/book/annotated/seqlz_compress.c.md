# src/seqlz_compress.c

This file has little code of its own, as the work is done in two headers: the
[matcher](seqlz_match.h.html) finds the sequences, the [encoder](seqlz_encoder.h.html) writes them. Here
they are put together into one loop, and after that the literals get coded, if the level wants that.

So this is the best place to see what the levels are. They share nearly everything:

| level | the loop | then |
| --- | --- | --- |
| 1 | [`compress_block()`](#b17) | nothing |
| 2 | the same | code the literals with one of 8 tables |
| 3 | [`compress_own()`](#b35), which also keeps records | make deltas, then code the literals, maybe with a table of the page's own |

zram calls [`seqlz_compress()`](#b98). It checks the level and calls [`seqlz_compress_block()`](#b70),
which selects one of the three ways.

@intro 2
Level 2 is one additional step after the loop. The page is written with raw literals first, exactly as
at level 1, and then [`seqlz_code_literals()`](#b90) replaces them, if this saves enough. It has to wait
for the loop to end. Which of the 8 tables is the best depends on all the literals of the page.

@intro 3
Level 3 has a loop of its own, [`compress_own()`](#b35). The matcher in it is the same. The difference
is that the encoder also writes down where the literals were in the page. With that, level 3 can turn
them into [deltas](book:#ch-format--deltas) after the loop, and then code them, with one of the fixed
tables or with a table that was made for this page.

## The two halves
@@ 1-16
In the kernel there are no such two headers. `port.py` pastes their content into this file, because
there nobody else needs it.

@@ 17-34
This is all of level 1. The start of the encoder and the matcher are inlined, so the work is a single
large loop. `encoder_finish()` runs once, after it.

The check at the start is there because the encoder always wants to have some room left, and with less
than this it could not even begin. The comment tells you why it is here and not in the caller, where it
would be needed only once: the compiler made slower code from that. You will find a few of these places
in seqlz. It is worth writing them down, or else the next one cleans it up.

@@ 35-69
Level 3 does the same with `true` instead of `false`, so the encoder keeps records.

They take room in the output buffer, and there are a few pages that would fit without them, but not with
them. Such a page is simply compressed again, without records and so without deltas. That takes twice
the time, but happens to less than one page in 1000. The loop instead of a second call has a practical
reason: `seqlz_match_block()` is inlined, and with two calls there would be two copies of the whole
matcher in the kernel.
@more {#ch-encoder--wrappers} Why level 3 has its own copy of the loop
It could be a single loop for all levels, with an `if` for the records. The first version was like that.
The `if` always goes the same way, so the CPU predicts it perfectly. Still, levels 1 and 2 got about 6%
slower on the phone
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/level3.md#level-3-xors-its-literals-with-an-earlier-byte-of-the-page-38-fewer-bytes-than-seqlz-3-of-15-october-kept)).
Most likely it is the registers. This loop needs all it can get, and each additional variable pushes
another one into memory, also if it is not used.

So now there are two copies, and each level pays only for what it uses. [The
decoder](#ch-decode--deltas) does the same. The cost is a bit more machine code.
@end

@@ 70-74
The whole compressor, for one level. Tests and tools call it directly, zram through the kernel's
interface. It returns 0 for an error. The kernel's interface [below](#b98) wants negative error codes.

@@ 75-78
Which delta was chosen, 0 for none.

@@ 79-82
A page never needs more than two pages of room. If the buffer is larger, only the first part of it is
used. Without this line the bitstream would start at the end of the buffer, wherever that is, and touch
memory for nothing.
@more A bug that no test saw at first
This line was added after a test used a buffer of 64 KiB. The result was right, so nobody noticed
anything. But the compressor wrote far behind the place where the page ends, into memory where the
caller would not expect it. Now there is a test that looks at the bytes behind the two pages.
@end

@@ 83-88
The two steps of level 3: match and make the deltas, then code the literals.
@more How much this can save
It depends a lot on the page. A made-up page of random words has {{words.coded.len}} bytes at level 2
and {{words.l3.len}} at level 3, because a table made for only these 12 letters is much better than the
one for all kinds of text. [The page of pointers](#ch-matcher--back) goes from {{delta.ptr.l2.len}} to
{{delta.ptr.l3.len}} bytes, and there it is the deltas.
@assert words.l3.delta == 0 and pointers.l3.delta == 1
@end

@@ 89-89
Levels 1 and 2 start the same way.

@@ 90-93
Level 2 codes the literals and is done. `st->literals` is the memory of the hash table. The matcher does
not need it any more, so it can be used [as a buffer](#ch-header--state) now.
@more {#ch-encoder--entry} Example: two pages at both levels
A page of random words from the letters `etaoinshrdlu` has {{words.len}} bytes at level 1. There are
hardly any matches, so nearly everything is a literal. Level 2 makes {{words.coded.len}} bytes of it.

[The page of pointers](#ch-matcher--back) has {{pointers.len}} bytes at level 1, and
{{delta.ptr.l2.len}} at level 2. Its literals are mostly 16 different bytes, `10`, `20`, `30` and so on,
all equally frequent. None of the 8 fixed tables was made for this, so they don't help much. [Level
3](#ch-header--deltas) does better here.
@assert delta.ptr.l2.len < pointers.len
@end

@@ 94-97
When only level 1 is compiled in, this is the end.

## The kernel's interface

@@ 98-117
@anchor ch-zram-glue--api
This is the function that zram calls. In the kernel a function returns a negative number when something
goes wrong, so the 0 becomes `-E2BIG`.

The `static_assert`s connect the public header with the code. [`linux/seqlz.h`](linux-seqlz.h.html)
tells the caller how much memory is needed, but does not show the structure behind that number. If one
of them changes, the other has to change as well.

::: kernel EXPORT_SYMBOL_GPL
Most of the kernel can be built as modules, which are loaded later. A module can only call functions
that are exported. The `_GPL` variant is only for modules with a compatible licence. zram can be a
module, so it needs this. Outside the kernel [a macro](book:#ch-linux) makes it do nothing.
:::
