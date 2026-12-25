# src/seqlz_lengths.h

Thousands of numbers, and nobody has written them. A script made this file from counts: how often did
each token, each length and each literal byte occur in more than a million pages? What's frequent has a
small number here, that's a short code. What's rare has a large one, and 0 means there is no code at
all.

You can really see what's in memory here. Pointers, text, machine code, all of it has left its marks in
the tables, and that's what these notes are about.

How to read the token table: each row has 16 numbers for 0 to 15 literals, and each row down is one more
byte of match. 32 rows are one offset class: [the repeat offset](#b20), [offset 2](#b52), [near](#b84),
[far](#b116), [multiples of 8, near](#b148) and [far](#b180). After it are [the escape](#b212) and the
length values for [literals](#b214) and [matches](#b218).
@more {#ch-codes--what-the-token-table-looks-like} The shortest codes are all about 8 bytes
Token `s` is in line `{{ch08.inc.tok_line}} + s / 16`. So token 49 is in line {{ch08.inc.tok49_line}},
and the escape in line {{ch08.inc.esc_line}}.
@assert ch08.inc.tok49_line == ch08.inc.tok_line + 3 and ch08.inc.esc_line == ch08.inc.tok_line + 192

Only {{ch08.tok.coded}} of the 3072 tokens have a code. These are the 6 most frequent ones:

| token | `ll` | `ml` | class | code |
| --- | --- | --- | --- | --- |
| 49 | 1 | 7 | 0, the repeat offset | `{{tok.code.49}}` |
| 2097 | 1 | 7 | 4, a multiple of 8 below 256 | `{{tok.code.2097}}` |
| 34 | 2 | 6 | 0 | `{{tok.code.34}}` |
| 2082 | 2 | 6 | 4 | `{{tok.code.2082}}` |
| 2112 | 0 | 8 | 4 | `{{tok.code.2112}}` |
| 2624 | 0 | 8 | 5, a multiple of 8 from 256 to 2040 | `{{tok.code.2624}}` |
@assert tok.codes_of[4] == 3 and tok.codes_of[5] == 3 and tok.len[3072] == tok.len[49] == tok.len[2097] == 4 and tok.len[34] == tok.len[2082] == tok.len[2112] == 5 and tok.len[2624] == tok.len[576] == 6

Look at the literals and the match: together they are 8 bytes in all of them. It's one value with 64
bits, most likely a pointer. When its lowest 1 or 2 bytes are different from the pointer before, these
are the literals, and the rest is the match. When it's exactly the same as an earlier one, there are no
literals.

Nobody told the script that pointers have 8 bytes. It's just what comes out when you count.
@end
@intro 2
For level 2 there are 8 [literal tables](#b223). Each fits to a certain kind of page: text, binary data
with lots of zeros, machine code, and so on.
@intro 3
For level 3 there is only one more, [the code `OWN`](#b374) with 19 numbers. A page uses it to write
down [its own literal table](book:#ch-format--own).
## Where the numbers come from

@@ 1-19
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
- It checks the result in the same way as [`seqlz_tables_build()`](seqlz_codes.c.html#b250).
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

## The token table, by offset class

@@ 20-51
**The same offset as before.** Token 49 is the second number in line 23, and has one of the shortest
codes.

The first column is empty, with only zeros. Why? This would be a match without any literals before it,
and with the same offset as the match before. But then the two are really a single, longer match, and
the matcher would have found it as one.

@@ 52-83
**Offset 2**, so the same 16 bits again and again. In this class only the first column has codes. So a
match like this nearly always comes directly after another match, without any literals between them.

@@ 84-115
**Offsets up to 255.** Here the first column is full. A match directly after another one makes sense
when the offset is a new one.

The last column stands for 15 *or more* literals. All the long ones are together in there, so it's more
frequent than the ones to its left.

@@ 116-147
**Any offset.** It looks similar, but each of these also needs 12 bits for the offset. With the code
that's at least 19 bits, so more than 2 bytes. That's the reason why a [short match which is far
away](book:#ch-matcher) hardly saves anything.

@@ 148-179
**Multiples of 8, up to 248.** The class for pointers and other values with 8 bytes. In line 151 you
find token 2097 with 4 bits. It's the same as token 49, 1 literal and a match of 7, but with a new
offset.

@@ 180-211
**Multiples of 8, farther away.** The same picture once more, and a bit less frequent.

## The escape and the length values

@@ 212-213
The escape has only 4 bits, like the most frequent tokens. Isn't it for the rare ones? Each of them is
rare, but there are more than 2000, and together they are frequent. A typical page has 10 to 15 of them
([why it was done like this](book:#ch-header--escape)).
@more How the escapes were counted
On 14th October 2026, in 20 000 pages of each dump, there were about 15 of 205 sequences on a desktop,
and 10 of 170 on a phone.
@end

@@ 214-217
Long runs of literals. Four symbols have the shortest code: exactly 15, exactly 16, and the ranges 31 to
46 and 47 to 78.

@@ 218-222
Long matches. The shortest code, only 2 bits, is for matches with 51 to 66 bytes.

All of these codes have at most 8 bits, so that the [decode table stays
small](book:#ch-format--length-values).

## Eight tables, one per kind of page

@@ 223-225
Here you see best what the training has found. Nobody has decided that there should be a table for text.
The script got the pages and the number 8, and made [groups of similar pages](seqlz_lengths.c.html#b12).
What the groups are about can only be guessed, by looking at which bytes have short codes.

There is no 0 in any of these tables. Even a page full of text can have a strange byte somewhere, so
[each byte needs a code](seqlz_codes.c.html#b243), even if it's a bad one with 10 bits.

@@ 226-243
**Table 0 is text.** The space and `e` have the shortest codes, just as in Morse code, where the `e` is
a single dot. All bytes from `0x80` on, which don't exist in plain English text, have 10 bits.
@more {#ch-codes--table-0-line-17} The letters `a` to `o` in table 0
They are in line {{ch08.litinc.line60}}:

| byte | `` ` `` | `a` | `b` | `c` | `d` | `e` | `f` | `g` | `h` | `i` | `j` | `k` | `l` | `m` | `n` | `o` |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| bits | {{lit.0.len.96}} | {{lit.0.len.97}} | {{lit.0.len.98}} | {{lit.0.len.99}} | {{lit.0.len.100}} | {{lit.0.len.101}} | {{lit.0.len.102}} | {{lit.0.len.103}} | {{lit.0.len.104}} | {{lit.0.len.105}} | {{lit.0.len.106}} | {{lit.0.len.107}} | {{lit.0.len.108}} | {{lit.0.len.109}} | {{lit.0.len.110}} | {{lit.0.len.111}} |
@assert ch08.litinc.line60 == ch08.litinc.line + 6 and min(lit[0].len[0x61], lit[0].len[0x62], lit[0].len[0x63], lit[0].len[0x64], lit[0].len[0x65], lit[0].len[0x66], lit[0].len[0x67], lit[0].len[0x68], lit[0].len[0x69], lit[0].len[0x6b], lit[0].len[0x6c], lit[0].len[0x6d], lit[0].len[0x6e], lit[0].len[0x6f]) == 4 and max(lit[0].len[0x61], lit[0].len[0x62], lit[0].len[0x63], lit[0].len[0x64], lit[0].len[0x65], lit[0].len[0x66], lit[0].len[0x67], lit[0].len[0x68], lit[0].len[0x69], lit[0].len[0x6b], lit[0].len[0x6c], lit[0].len[0x6d], lit[0].len[0x6e], lit[0].len[0x6f]) == 8 and lit[0].len[0x60] > 8 and lit[0].len[0x6a] > 8 and lit[1].len[0] == lit[4].len[0] == 2 and lit[7].len[0xff] == 2 and ch08.lit[0].max == ch08.lit[1].max == ch08.lit[2].max == ch08.lit[3].max == ch08.lit[4].max == ch08.lit[5].max == ch08.lit[6].max == ch08.lit[7].max == 10

The `j` is by far the rarest of them, and the backtick isn't frequent either.
@end

@@ 244-261
**Table 1 is binary data.** The zero byte has only 2 bits, and that's a quarter of the whole code space.
Behind it are small numbers, and the powers of 2. This is what structs with counters and flags look
like.

@@ 262-297
**Table 2 has upper case letters**, digits and `_`, so names of constants, maybe. **Table 3 is text
again**, but with some zero bytes between the letters, e.g. strings that end with a zero.

@@ 298-333
**Table 4** has mostly zeros and then lower case letters. **Table 5** is for numbers written as text:
tabs and digits.

@@ 334-351
**Table 6 is machine code.** The bytes `0x48`, `0x89` and `0x8b` are in nearly every function of an
x86-64 program: the first one says "with 64 bits", the others are `mov`.

@@ 352-373
**Table 7** has only one short code, for `0xff`. All other bytes need 7 to 10 bits, so about as much as
without a code. It's for pages that look nearly random, but with lots of `0xff` in between.

Would [more than 8 tables](book:#ch-codes--lit-sets-file) be better? A bit, but not enough.

## The code OWN

@@ 374-380
The table with which other tables are written. The shortest codes with 2 bits are for the code lengths 9
and 10. This makes sense: a page that needs its own table has a few very frequent bytes, and lots of
rare ones. The last 9 numbers are for bytes that [don't occur at all](book:#ch-format--own).
