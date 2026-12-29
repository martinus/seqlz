# src/seqlz_lengths.c

Hardly any code, just an `#include`. But the comment tells where the numbers of the format come from,
and that's an interesting question: with which pages do you train a table that has to work well for *all*
pages?

## The lengths of the format

@@ 1-11
@anchor ch-codes--lengths
The tables are a part of the format, just like the order of the bits. If you train them again and get
other numbers, no page that was compressed before can be read any more, and there is no version in the
page that would tell you ([why not](book:#ch-format--version)).

Then there is a trap: a table always works best with the pages it was trained on. If you measure with
the same pages, everything looks great, and it says nothing about other pages. So the results in
[chapter 1](book:#ch-zram) are from dumps that are not in the training. A few of the size comparisons in
`explored-designs.md` also use pages of the same dumps as the training.
@more {#ch-codes--training-pages} Which pages were used
{{ch08.counts4k.pages|grp}} pages were counted on 13th October 2026. They are from a desktop, and from a
phone that was made to run short of memory while a script used its apps ([more about
it](#ch-format--tables)).

The tables before these were trained with an older dump of the phone. With the new ones, pages from web
sites that no table has ever seen got up to 1.7% smaller. But the old dump got 1.8% larger, because now
it has lost its advantage
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/tables.md#the-tables-trained-on-phone-sessions-up-to-17-smaller-on-them-an-old-phone-dump-18-larger)).

**Is there something private in the counts?** The pages are from real devices, with all that's in their
memory. But the file only says how often a byte or a token occurred, in all pages together. For the
literal tables that's at least {{ch08.counts4k.lit_min_pages|grp}} pages each. It says nothing about the
order, so there is no way back to a page.
@end

@@ 12-24
How do you find 8 tables when you don't know what kinds of pages there are? With an algorithm called *k-means*.
It is simple:

1. Start with any 8 tables.
2. Each page goes to the table that makes its literals smallest.
3. Each table is made new, so that it's the best one for all the pages it got.
4. Repeat from 2 until nothing changes any more.

It gets better in each round, but it doesn't always find the best solution. It depends on the start. So
it's done 32 times from different tables, and the best result is used. [Here you
see](seqlz_lengths.h.html#b223) what came out.

For the format the order of the tables doesn't matter. After a new training they are sorted so that each
is as similar as possible to the one that had its number before. This makes it easy to see what has
changed.
@more {#ch-codes--lit-sets-file} Why 8 tables, and not 1 or 64?
More tables always make the pages smaller, but it's less and less. A single table already gets more than
half of what 64 can do, and with 8 it's nearly 90%
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#seqlz-fast-lit-one-of-8-literal-tables-per-page)).

On the other side there is the cache. With more tables it is less likely that the one for this page is
still there. 16 tables have been measured in the kernel. The pages got slightly smaller, but reading a
page that's not in the cache got slower, and it wasn't worth it
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#seqlz-fast-lit-by-the-score-no-budget-offsets-in-steps-of-8)).
@end

@@ 25-27
The header has the data, and this file makes sure that it's in the program only once. The kernel
includes the header directly.
@more {#ch-codes--fixed} Why aren't the tables made for each device?
zram could look at some pages when it starts, and train tables just for them. They would fit better. But
then the tables have to be somewhere for each device, and can be in the cache only when this device is
used. And until there are enough pages, nothing can be compressed.

So all of them are fixed, and only [level 3](#ch-literals-dec--own) can have a literal table for a
single page. [Chapter 4](#ch-format--tables) says more about it.

As long as nobody uses the format, new tables are no problem, and they were trained several times. Once
it is in the kernel, it's more difficult. It would still be [possible](#ch-format--version), as no page
survives a reboot.

Until 1st November 2026 there were other tables for blocks of 16 KiB. They are gone, [together with
these blocks](#ch-decisions--16k).
@end
