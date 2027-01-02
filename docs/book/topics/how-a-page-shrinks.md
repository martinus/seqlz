# How does it find the repeats?

:::short
It remembers in a small table where it has seen which bytes last. At each position it looks at only two places, and
takes the first one that fits. That's a crude search, but for a page of 4 KiB it's the right one.
:::

## One question, over and over {#question}

At each position the question is the same: have these bytes been here before? Mostly the
answer is no. So this is really about saying no quickly.

Comparing with everything that came before would take millions of comparisons. Instead there is a table
with 4096 places. A few bytes are turned into a number, the *hash*, and the number says which place to look at.
There it finds the last position that had the same hash, and then it writes its own position there:

@anim hash A model with 16 places instead of 4096. Press play to watch it from the start.

Only now it compares the bytes, because different bytes can have the same hash. If they are the same, it
has a copy. It counts how long the copy is, hands it on, and continues behind it.

## The second place is nearly free {#repeat}

Memory is full of lists of records. When one copy came from 32 bytes back, the next one often does too. So
the same distance as last time is always tried as well. This needs no table, and when it fits, the distance
doesn't have to be stored at all.

It is tried one byte further on. Those bytes have to be loaded for the next position anyway. Then both
answers are there at the same time, and [one `if` is enough](code/seqlz_match.html#b127) for the two of them.

## It may miss some {#miss}

The search is careless in several ways:

- **The table forgets.** It has one position per place, always the newest.
- **It hashes 5 bytes**, although a copy can have 4. So it misses most of those with exactly 4 bytes. They would save next to nothing, and
  they would jump over the beginning of a longer one. With 4 bytes the pages got [larger, not smaller](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/phones.md#5-the-matchers-hash-5-bytes-into-4096-slots-stays).
- **It takes the first copy.** Maybe a better one starts one byte later, but it doesn't look.

None of that can make a wrong page. It only makes some pages a bit larger. So whenever something in
the compressor is expensive, it's worth asking if a rough answer is good enough.

## Why not search better? {#better}

There are many well known ways, and I have tried most of them: wait one position, remember two per place, follow a
chain of older ones. Most of them made the pages smaller, and all of them [cost more time than that was
worth](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#level-3-toward-zstd-3-on-the-desktop-dumps-a-second-hash-table-hash-chains-more-repeat-offsets-rules-for-the-candidates-at-most-09-bytes-per-page-per-1000-instructions-not-kept).

One reason is that 4 KiB are not much to search in. The other one is the CPU. A better search makes
more decisions, they depend on the data, and [each wrong guess](fast-reads.html#branches) takes as long as a position of the simple search, or several.

A typical page has [about 800 positions](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/matcher.md#the-matchers-table-with-the-bytes-its-loop-in-assembly-on-arm64-9-fewer-compress-cycles-on-the-a55-not-kept)
where it has to search, and only 160 copies to write down. So seqlz searches about as little as `lz4`, and puts the effort [into the writing](one-token.html).

:::code
- [`seqlz_match_block()`](code/seqlz_match.html#b85), the search
- [One position](code/seqlz_match.html#b127), the loop where most of the time goes
- [`seqlz_match_len()`](code/seqlz_match.html#b39), how long a copy is
- [Watch it run](code/seqlz_match.html#run), one statement at a time
:::
