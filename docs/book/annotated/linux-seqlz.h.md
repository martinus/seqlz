# src/linux/seqlz.h

All that the rest of the kernel gets to see: two functions, and how much memory they need. It looks a
lot like the header of `lz4`, on purpose, because then everyone who knows that one knows this one too.

What's *not* here is a function to create or free anything. seqlz never allocates memory, the caller has
to bring it. For zram this is important. It compresses pages because there is no memory left, and that's
the worst moment to ask for some.
@intro 2
Only the default changes: when level 2 is there, it's the default. And now the decompressor needs
[memory as well](#b17).

## Blocks, bounds and work memory

@@ 1-12
@anchor ch-zram-glue--interface
"Not a stable format" is a promise that is *not* given. That's unusual for a compressor. But a zram page
lives only in memory, and it's always read by the same kernel that wrote it. So the format can still get
better later, with no need to read the old one forever ([no version](book:#ch-format--version)).

@@ 13-16
A block is always 4 KiB, no matter how large a page is. A larger page would need several blocks, but for
now zram offers seqlz only on systems with 4 KiB pages.

`SEQLZ_COMPRESS_BOUND` is two pages. This is what zram has anyway, and the encoder has a [proof that
it's always enough](book:#ch-encoder--two-pages).
@more There were blocks of 16 KiB once
Until 1st November 2026, but only outside the kernel. [Chapter 6](#ch-decisions--16k) says why they are
gone.
@end

@@ 17-22
Why are these constants, and not calculated from the structs? zram doesn't know the structs, they are
internal. So the numbers are here, and the compiler [checks that they are right](seqlz_internal.h.html).

It's about half of what `lz4` needs, and it exists [once for each CPU](book:#ch-zram--work-memory), not
for each page.

@@ 23-37
For the patches to the kernel. Each level is a patch of its own, and after each of them the kernel has
to compile and work. That way they can be reviewed one after the other, and level 3 could be left out by
not taking the last patch.

A decoder that only knows level 1 sees a page from level 2 as broken, and says so.

@@ 38-43
With level 3 a page can have its own literal table, and the decoder has to build it somewhere. It's put
behind the literals. Why not into the output page, which isn't needed yet? Because [someone else might
write to it](book:#ch-literals-dec--own-table-memory).

@@ 44-50
And without level 3. In practice both need the same, because `kmalloc()` rounds up to 8 KiB.

@@ 51-58
Larger number, smaller pages, more time. It's the same as with most compressors.

@@ 59-60
Level 2 is a good compromise, so that's [what zram uses](book:#ch-zram-glue--backend-params) if nobody
says something else.

@@ 61-64
With only one level there is not much to choose from.

## The two functions

@@ 65-86
@anchor ch-zram-glue--kerneldoc
Comments that start with `/**` are for the documentation. The kernel has a script that reads them, and
complains when a parameter is missing.

"Any context" means that it can be called from everywhere, even from an interrupt. zram doesn't need
this. But it costs nothing, because a function that doesn't sleep and doesn't allocate can simply be
used everywhere.

There is a long explanation about when `-E2BIG` might come too early. For zram [it can't
happen](book:#ch-encoder--two-pages), but others might use smaller buffers.

@@ 87-115
@anchor ch-header--encode-decode
"Safe for any input" is the most important sentence in this file. Why should the input be wrong, when
the kernel has written it itself? Because memory can fail, and other parts of the kernel have bugs too.
zram has [no checksum](book:#ch-zram--safety), so the decoder gets whatever is there. The page is lost
then, but nothing else may be damaged ([how it does this](book:#ch-decode--safety)).

The paragraph about `O_DIRECT` is about something nasty. A program can read from the zram device
directly into its own memory, and at the same time write to this memory. So what the decoder has just
written there can be different a moment later. The result may be nonsense then, that's the program's own
fault. But it must never be a problem for the kernel.

At level 1, `wrkmem` can be `NULL`, because the literals are used [directly from the compressed
page](book:#ch-zram-glue--backend).
