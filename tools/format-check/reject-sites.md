# Where seqlz_decompress() rejects a block, and which rule says so

Step 8 of [docs/format-check.md](../../docs/format-check.md): every place in `src/seqlz_decompress.c` and
`src/seqlz_decompress_literals.c` that rejects a block, against the rules of the clean-room agent I's
list, [`cleanroom/I/RULES.md`](cleanroom/I/RULES.md), both ways. Line numbers and rule IDs of 2nd January
2027, round `2027-01-02-0719Z`; `test/seqlz_rules_test.cpp` has a valid and an invalid block for each rule
named here.

## Site to rule

| site | what it checks | rules |
| --- | --- | --- |
| `seqlz_decompress.c:419` | `src_len < 2` | R1 |
| `seqlz_decompress.c:427` | `n > BLOCK` | R2 |
| `seqlz_decompress.c:432` | the coded literals, any of the sites of `seqlz_decompress_literals.c` below | R4 to R6, R16 to R19 |
| `seqlz_decompress.c:446` | raw literals: `2 + n > len` | R3 |
| `seqlz_decompress.c:491` | an escaped token of 3072 or more | R7 |
| `seqlz_decompress.c:290`, `:562` | the fast path: offset 0, or past `\|out\|` after the literals | R10, R11 |
| `seqlz_decompress.c:574` | more literals than are left (also `lit > lit_end` after the fast path's 16 bytes), or than bytes left in the block | R8, R9 |
| `seqlz_decompress.c:588` | offset 0, or past `\|out\|` after the literals; a match past the end of the block | R10, R11, R12 |
| `seqlz_decompress.c:394` | at the end: 8 or more bits left, bits needed past the end (`count` negative), bytes not read, a padding bit that is not 0 | R13, R14, R15 |
| `seqlz_decompress_literals.c:156` | `len < 17`; `n > BLOCK`, which the caller checked already, kept for the compiler's bounds | R4, R2 |
| `seqlz_decompress_literals.c:161` | byte 2 above 15 | R5 |
| `seqlz_decompress_literals.c:175` | the header and the streams past `len` | R6 |
| `seqlz_decompress_literals.c:285` | a stream's codes not ending in its last byte, a padding bit, a size for a stream without literals (`left` is then `8 * s[j]`) | R16 to R19 |

Every site is a rule of the list, and every rule has a site. So `src/` has no rule that format.md leaves
out, and format.md none that `src/` does not check.
