# What this book is, and how to read it {#preface}

When a phone or a desktop runs short of memory, Linux can compress pages that nobody used for a while
and keep them in RAM instead of writing them to a disk. The part of the kernel that does this is called
zram, and it needs a compressor. The ones it has today are either fast and leave the pages large, `lz4`
and `lzo-rle`, or make them small and take about twice as long, `zstd`. seqlz is a compressor written for
this one job. It gets close to the small ones in size and stays close to the fast ones in time:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 340" role="img" aria-label="Memory per page in percent of its size against the time per page written, for lz4, lzo-rle, seqlz and zstd 3. seqlz lies a little to the right of lz4 and far below it; zstd 3 is as low as seqlz and twice as far to the right.">
  <g class="mut" fill="none" stroke="currentColor" stroke-width="0.6">
    <line x1="70" y1="227.5" x2="690" y2="227.5"/><line x1="70" y1="165" x2="690" y2="165"/>
    <line x1="70" y1="102.5" x2="690" y2="102.5"/><line x1="70" y1="40" x2="690" y2="40"/>
  </g>
  <g fill="none" stroke="currentColor" stroke-width="1">
    <line x1="70" y1="290" x2="690" y2="290"/><line x1="70" y1="290" x2="70" y2="40"/>
  </g>
  <g font-size="11">
    <text x="70" y="306" text-anchor="middle">0</text><text x="210.9" y="306" text-anchor="middle">5</text>
    <text x="351.8" y="306" text-anchor="middle">10</text><text x="492.7" y="306" text-anchor="middle">15</text>
    <text x="633.6" y="306" text-anchor="middle">20</text>
    <text x="64" y="294" text-anchor="end">0</text><text x="64" y="231.5" text-anchor="end">10</text>
    <text x="64" y="169" text-anchor="end">20</text><text x="64" y="106.5" text-anchor="end">30</text>
    <text x="64" y="44" text-anchor="end">40</text>
    <text x="380" y="328" text-anchor="middle">time per page written, µs</text>
    <text x="70" y="26">memory per page, % of its size</text>
  </g>
  <g fill="currentColor">
    <circle cx="314.1" cy="61.9" r="4.5"/><circle cx="317.2" cy="71.9" r="4.5"/><circle cx="607.7" cy="131.9" r="4.5"/>
  </g>
  <g class="acc" fill="currentColor">
    <circle cx="332.4" cy="130.6" r="5.5"/>
  </g>
  <g font-size="12" class="halo">
    <text x="305" y="62" text-anchor="end">lz4</text><text x="327" y="76">lzo-rle</text>
    <text x="343" y="135">seqlz</text><text x="608" y="152" text-anchor="middle">zstd 3</text>
  </g>
</svg>
</div>
<figcaption>Further down is less memory, further left is less time. zram as swap in a virtual machine on a Ryzen 9 7950X, mean over four sets of pages from a phone and a desktop, 2nd January 2027 (<a href="https://github.com/martinus/seqlz/blob/main/docs/why.md#3-what-it-buys">docs/why.md</a>). "Time per page written" is one write plus 0.73 reads, as of 100 pages that <a href="https://github.com/martinus/seqlz/blob/main/docs/explored-designs/score.md#reads-per-write-on-phones-073-on-a-pixel-9a-in-daily-use-the-score-uses-it">a phone in daily use</a> swapped out 73 came back.</figcaption>
</figure>

The price of the smaller pages is that reading one back takes longer than with `lz4`, and a program is
waiting for it. How much longer, and when it is worth it, is a question that this book comes back to
several times.

All of it is {{ch00.src_lines|grp}} lines of C. This book goes through every one of them. It does not repeat what the C and its comments already say. It is about what they
leave out: which problem a piece of code solves, why the obvious solution was not good enough, and what
the compressor, the decompressor and the CPU each want from the bytes in between.

## The idea in six steps {#preface--idea}

If you remember only one page of this book, take this one. Everything in seqlz follows from the first
sentence, and each step after it solves a problem that the step before left.

1. **A page is tiny.** Every page is compressed alone, because the kernel wants every page back alone.
   So there are only 4096 bytes to learn from. A general compressor describes its codes at the start of
   each input, and here that description would eat a good part of what the codes save. seqlz **trains
   its code tables once**, on real pages, and compiles them into both sides. A page says nothing about
   them.
2. **Most of the page is repeats.** Memory is full of pointers that differ in one byte, of zeros and
   of small structs. The page is cut into **sequences**: a few bytes that are new, then a copy of
   bytes that were there before. That is what `lz4` does too.
3. **How a sequence is written down decides the size.** `lz4` spends 3 bytes or more on each one. seqlz
   puts the number of new bytes, the length of the copy and the kind of distance into one symbol, a
   **token**, and gives frequent tokens short codes. An average sequence takes less than 2 bytes then. And because it is one symbol, the decoder needs only one table lookup per sequence. Small and fast go together here,
   which is why the whole codec is built around it.
4. **The new bytes are now the largest part.** They get short codes too, on the pages where it pays. That normally
   makes a decoder slow, as each code has to be decoded before the next one can start. So the bytes are
   dealt to **8 streams**, and the CPU works on all 8 at the same time.
5. **One set of codes does not fit every page.** For each page the compressor picks the best of 8
   trained tables. And it can store the new bytes combined with bytes from a few positions before. Two
   pointers that stand next to each other have most of their bytes in common, so what is left is mostly zeros.
6. **The decoder trusts nothing.** It runs in the kernel, and a page can be damaged in memory. Whatever
   bytes it gets, it stays inside its buffers and it stops. Every shortcut that makes it fast has to
   keep that promise, and a good part of the book is about how.

Here is step 2 on a whole page, with the sequences that the real compressor finds:

@anim squeeze wide The page of [chapter {{chapter:ch-trace}}](#ch-trace), one sequence per step, and the block that is written for it, drawn to the same scale.

Only {{slab.lits}} of the 4096 bytes are new, all others are copied. Most of the new ones are in the text, which has few
repeats, and there the short codes of step 4 help.

## Who this is for {#preface--who}

You know C or C++ well. The book does not explain the language. You need not know anything about the
kernel or about compression, Part I has what is needed of both. It also explains a few things about CPUs, because the
speed of a decoder is decided by cache misses, by wrongly guessed branches and by instructions that wait
for each other, and not by how many lines it has.

## How the book is organised {#preface--parts}

- **Part I, before the code**, explains the problem and the solution without the code:
  [what zram wants](#ch-zram), [how compression works](#ch-compression), [what makes a CPU
  wait](#ch-cpu), and [the format](#ch-format), which is where the first three meet.
- **Part II is the code.** The files of `src/` stand there as they are, with a note next to each block,
  and buttons under a note open the details.
- **Part III** follows [one page through all of it](#ch-trace), and then asks for each big decision
  [what else would have been possible](#ch-decisions).

There are three good ways to read it:

- **To understand the design**, read Part I, [the map](#map) and [chapter 6](#ch-decisions).
- **To understand the code**, read Part I and then Part II in order. The
  [trace](#ch-trace) helps when you want to see real bytes.
- **To review the code**, start at [the map](#map), and look at
  [the decoder's safety](#ch-decode--safety) first. [The glossary](#glossary) has every term.

## Conventions {#preface--conventions}

**A block, a page.** seqlz compresses blocks of 4 KiB. For zram a block is one memory page, as
pages are 4 KiB on x86-64 and on most phones, so the book says page.

**Listings are the real files**, with their line numbers, at the commit named on the title page.

**Boxes.** Kernel and CPU background is in boxes that are easy to skip when you know the subject.
**Why** boxes have a decision and its reason, **Measured** boxes a measurement, **Careful** boxes
something that is easy to get wrong, and **Try it** boxes something you can run.

**Numbers.** The book has few of them on purpose. What the code computes, e.g. a code or a size, is computed when the
book is built. What was measured has a link to where it was recorded, with the hardware and the setup.
The repository logs every design that was ever tried in
[`docs/explored-designs.md`](https://github.com/martinus/seqlz/blob/main/docs/explored-designs.md), also
those that lost, and most "why" questions end there.

**What the pages are.** seqlz was trained and measured on **dumps**: copies of the pages that a desktop
or a phone had in zram. They hold keys and passwords, so they are not published, and no byte of them is
in this book. The example pages here are made up.
