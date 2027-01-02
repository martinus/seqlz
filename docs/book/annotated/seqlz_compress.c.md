# src/seqlz_compress.c

This file has little code of its own, as the work is done in two headers: the
[matcher](seqlz_match.h.html) finds the sequences, the [encoder](seqlz_encoder.h.html) writes them. Here
they are put together.

So this is the best place to see how a page is written. There are only two steps:

1. **The loop.** The matcher goes through the page once, and hands each sequence to the encoder as soon
   as it has found it.
2. **The rest.** Which literal table is best depends on all the literals of the page. So they are [coded
   after the loop](seqlz_compress_literals.c.html), and then the bitstream is put behind them.

## The two halves

@@ 1-13
In the kernel there are no such two headers. `port.py` pastes their content into this file, because
there nobody else needs it.

@@ 14-20
The public header only says how many bytes the caller has to provide. What they are used for is nobody
else's business. But if somebody makes the hash table larger, the number has to change as well, and this
check makes sure that it's not forgotten.

@@ 21-29
@anchor ch-zram-glue--api
This is the function that zram calls. Everything in it is inlined, so it becomes one large function with
the matcher's loop in the middle ([why in one loop](#ch-matcher--emit)).

There is no error to return. zram has no plan B when a compressor fails, so it is better to have one that
can't. For this `dst` has to be [large enough for the worst page](#ch-encoder--two-pages), which are the
two pages that zram provides anyway.
@more {#ch-encoder--entry} Example: two pages, before and after the second step
A page of random words from the letters `etaoinshrdlu` has hardly any matches, so nearly everything is a
literal. With raw literals it would take {{words.len}} bytes. Coded with a table for text it takes
{{words.coded.len}}.

[The page of pointers](#ch-matcher--back) would take {{pointers.len}} bytes with raw literals. None of the
8 tables was made for this, they get it to {{delta.ptr.plain_len}}. Here it's the
[deltas](book:#ch-format--deltas) that help a bit more: {{pointers.coded.len}} bytes.
@assert words.coded.on == 1 and words.coded.delta == 0 and pointers.coded.delta == 1 and pointers.coded.len == delta.ptr.len < delta.ptr.plain_len < pointers.len
@end

::: kernel EXPORT_SYMBOL_GPL
Most of the kernel can be built as modules, which are loaded later. A module can only call functions
that are exported. The `_GPL` variant is only for modules with a compatible licence. zram can be a
module, so it needs this. Outside the kernel [a macro](book:#ch-linux) makes it do nothing.
:::
