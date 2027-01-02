# src/seqlz_lengths.h

Thousands of numbers, and nobody has written them. A script made this file from counts: how often did
each token, each length and each literal byte occur in more than a million pages? What's frequent has a
small number here, that's a short code. What's rare has a large one, and 0 means there is no code at
all.

You can really see what's in memory here. Pointers, text, machine code, all of it has left its marks in
the tables, and that's what these notes are about.

How to read the token table: each row has 16 numbers for 0 to 15 literals, and each row down is one more
byte of match. 32 rows are one offset class: [the repeat offset](#b20), [offset 2](#b52), [near](#b84),
[far](#b116), [multiples of 8, near](#b148) and [far](#b180). After it are [the escape](#b212), the
[length values](#b214), and [8 tables for the literals](#b218), each for a certain kind of page.
@more {#ch-codes--what-the-token-table-looks-like} The shortest codes are all about 8 bytes
Token `s` is in line `{{ch08.inc.tok_line}} + s / 16`. So token 49 is in line {{ch08.inc.tok49_line}},
and the escape in line {{ch08.inc.esc_line}}.
@assert ch08.inc.tok49_line == ch08.inc.tok_line + 3 and ch08.inc.esc_line == ch08.inc.tok_line + 192

Only {{ch08.tok.coded}} of the 3072 tokens have a code. These are the 5 with the shortest ones:

| token | `ll` | `ml` | class | code |
| --- | --- | --- | --- | --- |
| 49 | 1 | 7 | 0, the repeat offset | `{{tok.code.49}}` |
| 34 | 2 | 6 | 0 | `{{tok.code.34}}` |
| 19 | 3 | 5 | 0 | `{{tok.code.19}}` |
| 2097 | 1 | 7 | 4, a multiple of 8 below 256 | `{{tok.code.2097}}` |
| 2112 | 0 | 8 | 4 | `{{tok.code.2112}}` |
@assert tok.codes_of[3] == 1 and tok.codes_of[4] == 2 and tok.codes_of[5] == 3 and tok.len[49] == 3 and tok.len[34] == tok.len[3072] == 4 and tok.len[19] == tok.len[2097] == tok.len[2112] == 5
@assert (lambda t: all(t[16 * m] == 0 and t[16 * m + 1] > 0 for m in range(32)))(tok.len)
@assert (lambda t: all(t[512 + s] == 0 for s in range(512) if s % 16))(tok.len)
@assert (lambda t: min(t[s] for s in range(1536, 2048) if t[s]))(tok.len) == 7
@assert val.codes_of[3] == 2 and val.len[16] == val.len[17] == 3
@assert val.len[24] == val.len[25] == 8 and val.symbols == 26

Look at the literals and the match: together they are 8 bytes in all of them. It's one value with 64
bits, most likely a pointer. When its lowest 1, 2 or 3 bytes are different from the pointer before, these
are the literals, and the rest is the match. When it's exactly the same as an earlier one, there are no
literals.

Nobody told the script that pointers have 8 bytes. It's just what comes out when you count.
@end

## Where the numbers come from

@@ 1-8
@anchor ch-codes--lengths
**Why is it generated?** Changing a single number here by hand makes a table that doesn't work, or it
works but is a bit worse than before, and nobody notices. The counts are in the repository too, so
everybody can run the script and compare.

The algorithm is Huffman's, with one more condition: no code may be longer than a limit. Without it, the
rarest tokens would get 20 bits or more, and the decode table would be huge.
@anim huffman Building a Huffman code from counts, by hand
@more {#ch-codes--training-counts-then-lengths} What the script does exactly
`tools/kernel-port/gen-seqlz-lengths.py` reads the counts from `bench/seqlz_counts.txt`.

- It adds 1 to each count. Even a byte that was never seen could be in the next page, so it needs a
  code.
- It finds the best code with a limited length. The algorithm is called *package-merge*, by Larmore and
  Hirschberg.
- It decides how many tokens get a code. It simply tries the most frequent 64, 128, 192 and so on, and
  calculates how large the pages would be. The best was {{ch08.tok.coded}}.
- It checks the result in the same way as [`seqlz_tables_build()`](seqlz_codes.c.html#b150).
@assert ch08.tok.coded % 64 == 0

In CI the script runs again, and the result must be the same file. The decoder that was written only
from the specification checks the hashes in
[`docs/format.md`](https://github.com/martinus/seqlz/blob/main/docs/format.md#where-the-tables-come-from),
e.g. `{{ch08.tok_sha}}...` for the tokens. So nobody can change the format by accident.

::: try Check a table's hash yourself
From the repository's root:
```python
import hashlib, re
t = open("src/seqlz_lengths.h").read()
tok = [int(x) for x in re.findall(r"\d+", re.search(r"\.token = \{(.*?)\}", t, re.S).group(1))]
print(len(tok), hashlib.sha256(bytes(tok)).hexdigest())
print(sum(1 for l in tok[:3072] if l), "tokens with a code, escape", tok[3072], "bits")
print(sum(2.0 ** -l for l in tok if l))
```
This prints {{tok.symbols}} and the `TOK` hash of `format.md`,
`{{ch08.tok.coded}} tokens with a code, escape {{tok.len.3072}} bits`, and `1.0`, the Kraft sum of a
complete code.
:::
@end

@@ 9-19
The tables are a part of the format, just like the order of the bits. If you train them again and get
other numbers, no page that was compressed before can be read any more, and there is nothing in the page
that would tell you ([why not](book:#ch-format--version)).

Then there is a trap: a table always works best with the pages it was trained on. If you measure with
the same pages, everything looks great, and it says nothing about other pages. So the results in
[chapter 1](book:#ch-zram) are from dumps that are not in the training.
@more {#ch-codes--training-pages} Which pages were used
{{ch08.counts4k.pages|grp}} pages were counted. They are from a desktop, and from a phone that was made to
run short of memory while a script used its apps ([more about it](#ch-format--tables)).

**Is there something private in the counts?** The pages are from real devices, with all that's in their
memory. But the file only says how often a byte or a token occurred, in all pages together. For the
literal tables that's at least {{ch08.counts4k.lit_min_pages|grp}} pages each. It says nothing about the
order, so there is no way back to a page.
@end
@more {#ch-codes--fixed} Why aren't the tables made for each device?
zram could look at some pages when it starts, and train tables just for them. They would fit better. But
then the tables have to be somewhere for each device, and can be in the cache only when this device is
used. And until there are enough pages, nothing can be compressed.

So all of them are fixed. [Chapter 4](#ch-format--tables) says more about it. As long as nobody uses the
format, new tables are no problem. Once it is in the kernel, it's more difficult. It would still be
[possible](#ch-format--version), as no page survives a reboot.
@end

## The token table, by offset class

@@ 20-51
**The same offset as before.** Token 49 is the second number in line 23, and has the shortest code of
all.

The first column is empty, with only zeros. Why? This would be a match without any literals before it,
and with the same offset as the match before. But then the two are really a single, longer match, and
the matcher would have found it as one.

And the second column is full, with a code in each row: exactly 1 literal. At each position the matcher
[tries the repeat offset one byte further on](seqlz_match.h.html), so a literal in between is the least it
can have.

@@ 52-83
**Offset 2**, so the same 16 bits again and again. In this class only the first column has codes. So a
match like this nearly always comes directly after another match, without any literals between them.

@@ 84-115
**Offsets up to 255.** Here the first column is nearly full. A match directly after another one makes
sense when the offset is a new one.

The last column stands for 15 *or more* literals. All the long ones are together in there, so it has more
codes than the columns to its left.

@@ 116-147
**Any offset.** It looks similar, but each of these also needs 12 bits for the offset. With the code
that's at least 19 bits, so more than 2 bytes. That's the reason why a [short match which is far
away](book:#ch-matcher) hardly saves anything.

@@ 148-179
**Multiples of 8, up to 248.** The class for pointers and other values with 8 bytes. In line 151 you
find token 2097 with 5 bits. It's the same as token 49, 1 literal and a match of 7, but with a new
offset.

@@ 180-211
**Multiples of 8, farther away.** The same picture once more, and a bit less frequent.

## The escape and the length values

@@ 212-213
The escape has only 4 bits, like the most frequent tokens. Isn't it for the rare ones? Each of them is
rare, but there are {{ch08.tok.escaped|grp}} without a code, and together they are frequent ([why it was
done like this](book:#ch-header--escape)).

@@ 214-217
For long runs of literals and for long matches. The shortest code, 3 bits, is for the symbols 16 and 17.
For literals this means runs of 31 to 46 and 47 to 78, and for matches 51 to 66 and 67 to 98 bytes.

The last two symbols are for values from 4096 on. They can't occur in a page of 4 KiB, but the format has
room for larger ones, so they have the longest codes. All are at most 8 bits long, so that the [decode
table stays small](book:#ch-header--length-values).

## Eight tables, one per kind of page

@@ 218-218
Here you see best what the training has found. Nobody has decided that there should be a table for text.
The script got the pages and the number 8, and made groups of similar pages. What the groups are about
can only be guessed, by looking at which bytes have short codes.

There is no 0 in any of these tables. Even a page full of text can have a strange byte somewhere, so
[each byte needs a code](seqlz_codes.c.html#b131), even if it's a bad one with 10 bits.
@more {#ch-codes--k-means} How do you find 8 tables when you don't know what kinds of pages there are?
With an algorithm called *k-means*. It is simple:

1. Start with the literals of any 8 pages, and make a table for each.
2. Each page goes to the table that makes its literals smallest. It can use [their
   deltas](book:#ch-format--deltas) instead, if these are smaller.
3. Each table is made new, so that it's the best one for all the pages it got.
4. Repeat from 2 until nothing changes any more.

It gets better in each round, but it doesn't always find the best solution. It depends on the start. So
it's done 128 times from different pages, and the best result is used.

Pages which are not worth coding with any table count for none. Otherwise they would get a table of their
own, and nobody would ever use it.

For the format the order of the tables doesn't matter. After a new training they are sorted so that each
is as similar as possible to the one that had its number before. This makes it easy to see what has
changed.
@end
@more {#ch-codes--lit-sets-file} Why 8 tables, and not 1 or 64?
More tables always make the pages smaller, but it's less and less. A single table already gets more than
half of what 64 can do, and with 8 it's nearly 90%
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/literals.md#seqlz-fast-lit-one-of-8-literal-tables-per-page)).

On the other side there is the cache. With more tables it is less likely that the one for this page is
still there. 16 tables have been measured in the kernel. The pages got slightly smaller, but reading a
page that's not in the cache got slower, and it wasn't worth it
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/format.md#seqlz-fast-lit-by-the-score-no-budget-offsets-in-steps-of-8)).
@end

@@ 219-236
**Table 0 is text.** The space and `e` have the shortest codes, just as in Morse code, where the `e` is
a single dot. All bytes from `0x80` on, which don't exist in plain English text, have 10 bits.
@more {#ch-codes--table-0-line-17} The letters `a` to `o` in table 0
They are in line {{ch08.litinc.line60}}:

| byte | `` ` `` | `a` | `b` | `c` | `d` | `e` | `f` | `g` | `h` | `i` | `j` | `k` | `l` | `m` | `n` | `o` |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| bits | {{lit.0.len.96}} | {{lit.0.len.97}} | {{lit.0.len.98}} | {{lit.0.len.99}} | {{lit.0.len.100}} | {{lit.0.len.101}} | {{lit.0.len.102}} | {{lit.0.len.103}} | {{lit.0.len.104}} | {{lit.0.len.105}} | {{lit.0.len.106}} | {{lit.0.len.107}} | {{lit.0.len.108}} | {{lit.0.len.109}} | {{lit.0.len.110}} | {{lit.0.len.111}} |
@assert ch08.litinc.line60 == ch08.litinc.line + 6 and lit[0].len[0x65] == 4 and lit[0].len[0x60] == lit[0].len[0x6a] == 10 and (lambda t: max(t[b] for b in range(0x61, 0x70) if b != 0x6a))(lit[0].len) == 8
@assert ch08.lit[0].max == ch08.lit[1].max == ch08.lit[2].max == ch08.lit[3].max == ch08.lit[4].max == ch08.lit[5].max == ch08.lit[6].max == ch08.lit[7].max == 10
@assert (lambda t: min(t[b] for b in range(0x80, 0x100)))(lit[0].len) == 10 and lit[0].codes_of[4] == 2
@assert lit[1].len[0] == 3 and lit[1].len[1] == lit[1].len[2] == lit[1].len[8] == 5 and lit[1].codes_of[5] == 3
@assert lit[3].len[0] == 2 and lit[3].len[1] == lit[3].len[3] == 4 and lit[3].len[2] == 5
@assert lit[7].len[0x48] == lit[7].len[0x89] == lit[7].len[0x8b] == 5 and lit[7].len[0xff] == 4

The `j` is by far the rarest of them, and the backtick isn't frequent either.
@end

@@ 237-254
**Table 1 is binary data with many small numbers.** The zero byte is the most frequent one, with 3 bits,
but 1, 2 and 8 are not far behind. This is what structs with counters and flags look like.

@@ 255-272
**Table 2 has upper case letters**, digits, `_` and `x`, so names of constants and hexadecimal numbers,
maybe.

@@ 273-290
**Table 3** has zeros, and then numbers below 32, the small ones first. Most likely these are
[deltas](book:#ch-format--deltas): when a number is a bit larger than the one before, most bytes are the
same, and their XOR is 0. In the lowest byte only the last few bits are different, e.g. `0x45 ^ 0x46` is
3.

@@ 291-308
**Table 4** has mostly zeros and then lower case letters, e.g. text with zeros between the letters, or
short names in structs.

@@ 309-326
**Table 5** is for numbers written as text: digits, tabs and dots.

@@ 327-344
**Table 6** has zeros again, and multiples of 8 and 16. These could be addresses, as their lowest byte is
nearly always such a number.

@@ 345-362
**Table 7 is machine code.** The bytes `0x48`, `0x89` and `0x8b` are in nearly every function of an
x86-64 program: the first one says "with 64 bits", the others are `mov`. And `0xff` comes from small
negative numbers, e.g. in jumps backwards.

@@ 363-366
Would [more than 8 tables](book:#ch-codes--lit-sets-file) be better? A bit, but not enough.
