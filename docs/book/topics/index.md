# A page of memory, {{page.len}} bytes small

When Linux runs short of memory, zram takes pages that nobody used for a while, compresses them, and
keeps them in RAM. When a program touches such a page, it has to wait until the page is back.
**seqlz is a compressor for exactly this job.** Here is what it does to one page.

## 1. The page {#page}

@figure page

4096 bytes, as a kernel might have them: a list of tasks, some text, and then nothing but zeros. Each
page is compressed on its own, because each one has to come back on its own. That's very little to learn
from, and it is the reason for nearly everything that follows.

## 2. Most of it has been there before {#copies}

@anim squeeze The finished page and what gets stored for it, drawn to the same scale. Press play to watch it from the start, one copy per step.

The page is cut into pieces like this: *take a few new bytes, then copy some from further up*. Two
records of the list differ only in a few bytes, so the rest of each record is a copy. All the zeros at
the end are a single copy, {{page.last_copy}} bytes long.

Only {{page.new}} of the 4096 bytes are new. In the code a new byte is a *literal*, a copy is a *match*,
and how far back it starts is its *offset*.

## 3. Each copy becomes a few bits {#bits}

A copy needs three numbers: how many new bytes come first, how long the copy is, and how far back it
starts. `lz4` spends at least 3 bytes on them. seqlz puts them into one symbol, the **token**, and
frequent tokens get short codes. The most
frequent one is one new byte, and then 7 that are copied from as far back as last time. It costs {{token.pointers}} bits.

Which tokens are frequent was counted once, on real pages of a phone and a desktop. The resulting table
is part of the code. So a page doesn't have to store it, and that's important when there are only 4096
bytes.

## 4. The new bytes get short codes too {#literals}

The same trick again: in text an `e` is more frequent than a `q`. But memory is not always text, so
there are 8 tables, and each page uses the one that fits best. Here that saves
{{page.saved}} of {{page.new}} bytes.

@figure result

## 5. And back again {#back}

To read the page, the same happens in reverse: look up a token, copy the new bytes, copy the old ones,
next token. This is a very small example, a page that is only `abababab...`:

@anim abbits All {{ab.len}} bytes of a compressed page, and the 4096 bytes they turn into. Press play to read them field by field.

Reading has to be fast, as a program is waiting. [Why it is fast](fast-reads.html) is a topic of its own.

## Is it any good? {#numbers}

@figure chart

seqlz stores a page in as little memory as `zstd`, and takes [8% more
time](https://github.com/martinus/seqlz/blob/main/docs/why.md#3-what-it-buys) than `lz4`. The price:
reading a page back takes longer than with `lz4`. On the small cores of a phone it's about a third
longer.
