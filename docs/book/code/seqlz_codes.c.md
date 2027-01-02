# src/seqlz_codes.c

Makes the tables out of the code lengths. This runs on the machine that builds the kernel, and the result is compiled in. The lengths are in
[`seqlz_lengths.h`](https://github.com/martinus/seqlz/blob/main/src/seqlz_lengths.h), and come from counting in real pages.

## From lengths to codes

@@ 1-11
@@ 12-48
The codes are numbered in a fixed order, so the lengths are enough to know them. They have to fill the table completely. Then each combination of bits is a valid code, and the
decoder [never has to check](../safe.html#wrong) for one that isn't.

## The tables

@@ 49-75
@@ 76-96
@@ 97-116
@@ 117-130
@@ 131-149
The encoder can't say "I can't write this page". So everything it might need has to have a code.
@@ 150-168
