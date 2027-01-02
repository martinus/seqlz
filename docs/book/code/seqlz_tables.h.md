# src/seqlz_tables.h

What is in the tables. They are [generated](seqlz_codes.html) when the kernel is built, and there is one copy of them for all CPUs.

## The copies

@@ 1-29
A short code is in the table many times, once for each combination of bits that can come after it. So a single lookup finds it.
@@ 30-47
@@ 48-77
Everything that the decoder needs to know about a copy, in 32 bits, and ready to use: the lengths, and by how much to shift.
@@ 78-93

## The new bytes

@@ 94-107
@@ 108-133
`lit_cost` has the lengths of a byte's codes in all 8 tables, so that [one addition](../new-bytes.html#tables) can try all of them.
