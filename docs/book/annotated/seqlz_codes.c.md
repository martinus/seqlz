# src/seqlz_codes.c

This file builds the tables. The format only has the *length* of each code, everything else is
calculated here: the codes that the encoder writes, and the tables in which the decoder looks them up.

It's not in the kernel image, and it doesn't run while seqlz compresses. A small program runs it once at
build time, and writes the finished tables [as C code](book:#ch-codes--kernel). So nobody cares if it is
fast. What matters is that a table is never wrong, because a wrong table is found only when the pages
are already broken. That's why there are more checks here than one would expect.

All of it is a single idea, used for each kind of table. In the order of the file:

1. [`canonical_codes()`](#b27) finds out which symbol each entry of a decode table belongs to, and checks
   that the lengths make sense.
2. [`build_token()`](#b49), [`build_values()`](#b76) and [`build_lit()`](#b97) write what the encoder and
   the decoder need for these symbols.
3. [`build_lit_sets()`](#b117) does it for all 8 literal tables, and packs their code lengths together, so
   that the encoder can compare all tables at once.
4. [`has_all_symbols()`](#b131) checks what the encoder needs in addition.

@more {#ch-codes--kernel} How the build and the kernel get the tables: `gen_seqlz_tables.c`
`tools/gen-tables/gen_seqlz_tables.c` is a small program that calls `seqlz_tables_build()` and prints
what it gets:

@listing tools/gen-tables/gen_seqlz_tables.c 1-{{ch15.kport.gen_main}}

The script `gen-tables.sh` compiles and runs it. The result is `seqlz_tables.c` with {{size.tables|grp}}
bytes of constant data, made from only {{ch08.length_bytes|grp}} bytes of code lengths.

The kernel does it in the same way. This is nothing unusual, the tables for its CRC checksums are made
like this too. `port.py` puts this file and the program into one, `lib/seqlz/gen_seqlz_tables.c`, and
the kernel's Makefile runs it.

**Why not at boot?** Then each boot does the same work again, with always the same result. And the kernel
image isn't even smaller, as it has to reserve the memory for the tables anyway. There's another
advantage: when a table is wrong, the build stops. At boot it would be too late.

**Why not check in the finished file?** It would be long, and nobody could review it. The code lengths
are short, and the program is easy to read.

The machine that builds the kernel can be different from the one that runs it, even with another byte
order. This is no problem because the program prints numbers, and not memory. CI compares the output of
a big endian machine with that of a PC.
@end

## Lengths to codes

@@ 1-11
@anchor ch-codes
@anchor ch-codes--size
`seqlz.h` is included because the tests call `seqlz_tables_build()` as well, with other lengths and also
with wrong ones.

@@ 12-26
Imagine the decode table as a shelf with 2048 places. A short code takes many of them, a long one only a
few. [In a complete code](book:#ch-compression--complete) all places are taken, and each exactly once.

What if it isn't so?

- **Places are left:** some bits don't mean anything. The decoder would have to check for this in each
  lookup, forever.
- **Too many are taken:** then there are bits that could be two symbols.

With a check here, both can't happen, and the decoder doesn't have to check anything.

@@ 27-48
@anchor ch-codes--first-codes
The usual way is to count the codes of each length, calculate the first code for each, and then give out
numbers. It's not needed. Put the symbols into the table, the shortest first, each with as many entries
as it needs, one after the other. This is the shelf from above, filled from left to right. And the number
of the entry *is* the code, with some bits behind it.

With the lengths A = 2, B = 1, C = 3, D = 3 you get:

| entry | 0 to 3 | 4, 5 | 6 | 7 |
| --- | --- | --- | --- | --- |
| symbol | B | A | C | D |
| in binary | `0xx` | `10x` | `110` | `111` |

So B = `0`, A = `10`, C = `110`, D = `111`. As both sides use the same rule, there is [no need to store the
codes](book:#ch-compression--canonical-codes). Deflate, which is used by `gzip` and PNG, does it like this
too.

It goes over all the symbols once for each length. That's slow, and it doesn't matter here.
@more {#ch-codes--wrong-lengths} Examples of wrong lengths
With 3 bits, the table has 8 places:

| lengths | | |
| --- | --- | --- |
| 1, 1, 1 | $4 + 4 + 4 = 12$ | too many: the third one would end behind the table |
| 1, 2, 0 | $4 + 2 = 6$ | a gap: the indexes that start with `11` belong to no code |
| 0, 0, 0 | 0 | no code at all |
| 1, 2, 3, 3, 4 | $4 + 2 + 1 + 1 = 8$ | looks complete, but the last one is too long |

There is a test for each of these. The last one is why there is a loop just for codes that are too long.
Without it the other loops would never look at a length of 4, and that symbol would have no code, and
nobody would know.
@end
@more {#ch-codes--first-codes-ll} The first codes of a real table
The code lengths for the length values are `{{ch08.val.lengths}}`. The shortest have 3 bits, and there are
2 of them, for the symbols 16 and 17. The first code for each length:

| length | 3 | 4 | 5 | 6 | 7 | 8 |
| --- | --- | --- | --- | --- | --- | --- |
| how many | 2 | 6 | 9 | 4 | 3 | 2 |
| first code | {{ch08.val.next.3}} | {{ch08.val.next.4}} | {{ch08.val.next.5}} | {{ch08.val.next.6}} | {{ch08.val.next.7}} | {{ch08.val.next.8}} |
| first entry | {{ch08.val.first.3}} | {{ch08.val.first.4}} | {{ch08.val.first.5}} | {{ch08.val.first.6}} | {{ch08.val.first.7}} | {{ch08.val.first.8}} |

From one length to the next it's always the same calculation: the first code, plus how many there are,
times 2. E.g. $(4 + 6) \times 2 = 20$.
@assert (val.codes_of[1], val.codes_of[2], val.codes_of[3], val.codes_of[4], val.codes_of[5], val.codes_of[6], val.codes_of[7], val.codes_of[8]) == (0, 0, 2, 6, 9, 4, 3, 2) and val.len[16] == val.len[17] == 3
@end

## The builders

@@ 49-75
`canonical_codes()` has done the difficult part. What's left is to go over the entries: the code is the
number of the entry without the bits that don't belong to it, `k >> (11 - l)`.

`enc[s]` is written again and again with the same value, once for each entry of the symbol. An `if` could
avoid this, but it would only be there to save time that nobody needs.

The second loop is for the tokens that don't have a code. They get the code of the escape with the
token's number behind it, already put together. So the encoder doesn't even notice that a token is rare.
It takes what's in the table and writes it.
@anim table From code lengths to a decode table and back to symbols
@more {#ch-codes--build-token} Token 49 in numbers
It has the shortest possible code, `{{tok.code.49}}`, so it is at the very start:

```text
first entry   {{ch07.tok.49.first}}   {{tok.code.49}} 00000000
last entry    {{ch07.tok.49.last}}   {{tok.code.49}} 11111111
{{ch07.tok.49.entries}} entries of {{ch07.tok.49.entry}}, bytes {{ch08.tok49.byte_first}} to {{ch08.tok49.byte_last}} of the table: {{ch08.tok49.lines}} cache lines of 64 bytes
```
@assert tok.len[49] == 3 and ch07.tok[49].c == 0 and tok.codes_of[3] == 1

That's an eighth of the whole table for a single token. It looks like a waste, but it's the other way
round: because the token is so frequent, the decoder uses these few cache lines again and again. That
only works because [the first bits of the code are the top bits of the index](#ch-cpu--msb-first).
Otherwise the entries of one code would be spread over the whole table.
@end

@@ 76-96
@anchor ch-codes--build-values
The same for the length values, in a smaller table with 256 entries.

Up to 15 the symbol is the value. Above that, each symbol is a range that begins with a power of 2, and
the entry says how many bits follow.
@more {#ch-codes--length-entry} Are 4 bits enough for the number of extra bits?
Yes, the last symbol is {{ch08.val_last_symbol}} and has {{ch08.val_last_extra}} of them. For symbol 18
the entry is `{{ch08.val_entry.18}}`: a 1, then 6 extra bits, then a code of 4 bits ([the layout of the
entry](#ch-internal--decode-tables), [how length values work](#ch-header--length-values)).
@assert ch08.val_last_symbol == 25 and ch08.val_last_extra == 13
@end

@@ 97-116
And again for the literals, with a symbol for each possible byte.

If you know deflate you might miss something here. It reads its bits from the other end, so a decoder
has to reverse each code before it can fill the table. We don't need that.
@more {#ch-codes--build-lit} An example from table 0
This is the table for text. The space and the `e` have the first two codes with 4 bits,
`{{lit.0.code.32}}` and `{{lit.0.code.101}}`. The space is first because its byte is the smaller number,
not because it's more frequent.
@assert ch08.lit[0].min == 4 and lit[0].len[32] == lit[0].len[101] == 4 and lit[0].codes_of[4] >= 2
@end

@@ 117-130
@anchor ch-codes--lit-sets
The encoder wants to know [which of the 8 tables is the best](seqlz_compress_literals.c.html) for a
page. The obvious way is 8 loops over the literals, one for each table.

But a code length is a small number, and 8 small numbers fit into one `u64`. So `lit_cost` has for each
byte the length of its code in all 8 tables, side by side. The encoder adds these up, and [a single
addition](book:#ch-internal--lit-cost) counts for all the tables at once.

For the `e` this is `{{ch07.lit_cost.101}}`. The last two digits are for table 0, with {{lit.0.len.101}}
bits, and the first two for table 7, with {{lit.7.len.101}}.

## Checks and the entry point

@@ 131-149
@anchor ch-codes--all-symbols
The decoder is happy with any complete code. When a symbol has no code, it will simply never see it.

For the encoder this is not enough. It gets any page, and must be able to write everything that's in
there. A token without a code can use the escape. But there is no escape for length values and literals,
so each must have a code. A table without one of them would work for years, until this one page comes.

For a literal it would be especially bad. A missing code has length 0, so to the encoder the table would
look *cheaper*, and it would choose it just for the pages which it can't store.

The length of the escape is checked too, because [the proof that a page always
fits](book:#ch-header--escape) needs it.

@@ 150-168
All zero first, as the builders only write what they need. They skip symbols without a code, and
`lit_cost` is put together with `|=`.

When something fails, the tables are only half finished. That's fine, because then the build stops and
nobody uses them. The single error code doesn't say what's wrong, but it only happens when someone has
trained new tables.
