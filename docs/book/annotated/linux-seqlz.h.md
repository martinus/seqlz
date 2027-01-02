# src/linux/seqlz.h

All that the rest of the kernel gets to see: two functions, and how much memory they need. It looks a
lot like the header of `lz4`, on purpose, because then everyone who knows that one knows this one too.

What's *not* here is a function to create or free anything. seqlz never allocates memory, the caller has
to bring it. For zram this is important. It compresses pages because there is no memory left, and that's
the worst moment to ask for some.

And there is no compression level. The same compromise between size and speed turned out to be the best on a PC
and on a phone ([plan.md](https://github.com/martinus/seqlz/blob/main/docs/plan.md)). So any other level would
just be more code to review, and more that can go wrong in the decoder.

## Blocks, bounds and work memory

@@ 1-11
@anchor ch-zram-glue--interface
"Not a stable format" is a promise that is *not* given. That's unusual for a compressor. But a zram page
lives only in memory, and it's always read by the same kernel that wrote it. So the format can still get
better later, with no need to read the old one forever ([no version](book:#ch-format--version)).

@@ 12-16
A block is always 4 KiB, no matter how large a page is. A larger page would need several blocks, but for
now zram offers seqlz only on systems with 4 KiB pages.

`SEQLZ_COMPRESS_BOUND` is two pages. This is what zram has anyway, and the encoder has a [proof that
it's always enough](book:#ch-encoder--two-pages).

@@ 17-27
Why are these constants, and not calculated from the structs? zram doesn't know the structs, they are
internal. So the numbers are here, and the compiler [checks that they are right](seqlz_internal.h.html).

Both directions together are about what `lz4` needs for writing alone, and it exists [once for each
CPU](book:#ch-zram--work-memory), not for each page.
@more {#ch-header--state} What the {{size.state|grp}} bytes to compress are used for
For different things, one after the other:

1. The matcher has its hash table in there, {{ch17.hash_slots|grp}} entries with 2 bytes each. It uses all of
   the memory.
2. When the matcher is done, the table is worthless. Now the literals are coded, and the 8 streams [are
   written into the same bytes](#ch-literals-enc--slots), before they are put together in the page.
@assert ch17.hash_slots * 2 == size.state

So nothing has to be larger because of the literals. A single byte more would be expensive, as `kmalloc()`
would then give us 16 KiB instead of 8.
@end

## The two functions

@@ 28-43
@anchor ch-zram-glue--kerneldoc
Comments that start with `/**` are for the documentation. The kernel has a script that reads them, and
complains when a parameter is missing.

"It never fails" is possible because of the two pages at `dst`: there is always enough room, so there is
nothing that could go wrong. A page that gets larger than before is no error either. zram [looks at the
length](book:#ch-zram) and stores such a page as it is.

"Any context" means that it can be called from everywhere, even from an interrupt. zram doesn't need
this. But it costs nothing, because a function that doesn't sleep and doesn't allocate can simply be
used everywhere.

@@ 44-70
@anchor ch-header--encode-decode
"Safe for any input" is the most important sentence in this file. Why should the input be wrong, when
the kernel has written it itself? Because memory can fail, and other parts of the kernel have bugs too.
zram has [no checksum](book:#ch-zram--safety), so the decoder gets whatever is there. The page is lost
then, but nothing else may be damaged ([how it does this](book:#ch-decode--safety)).

The paragraph about `O_DIRECT` is about something nasty. A program can read from the zram device
directly into its own memory, and at the same time write to this memory. So what the decoder has just
written there can be different a moment later. The result may be nonsense then, that's the program's own
fault. But it must never be a problem for the kernel.
