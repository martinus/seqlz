# Where seqlz_decompress() rejects a block, and which rule says so

Step 8 of [docs/format-check.md](../../docs/format-check.md): every place in `src/seqlz_decompress.c` and
`src/seqlz_decompress_literals.c` that rejects a block, against the rules of the clean-room agent I's
list, [`cleanroom/I/RULES.md`](cleanroom/I/RULES.md), both ways. Line numbers of 1st January 2027;
`test/seqlz_rules_test.cpp` has a valid and an invalid block for each rule named here. The list is of the
format of 2nd November 2026. Since 1st January 2027 that format has no `dt` and no literal table of a
block's own, so R6, R8 and R10 are gone; R4 and R5 are one rule, a block with coded literals has at least
17 bytes, until 2nd January 16; R7 is a byte 2 above 15.

## Site to rule

| site | what it checks | rules |
| --- | --- | --- |
| `seqlz_decompress.c:419` | `src_len < 2` | R1 |
| `seqlz_decompress.c:427` | `n > BLOCK` | R2 |
| `seqlz_decompress.c:432` | the coded literals, any of the sites of `seqlz_decompress_literals.c` below | R4, R5, R7, R9, R19 to R21 |
| `seqlz_decompress.c:446` | raw literals: `2 + n > len` | R3 |
| `seqlz_decompress.c:491` | an escaped token of 3072 or more | R13 |
| `seqlz_decompress.c:290`, `:562` | the fast path: offset 0, or past `\|out\|` after the literals | R14, R15 |
| `seqlz_decompress.c:574` | more literals than are left (also `lit > lit_end` after the fast path's 16 bytes), or than bytes left in the block | R17, R18 |
| `seqlz_decompress.c:588` | offset 0, or past `\|out\|` after the literals; a match past the end of the block | R14, R15, R16 |
| `seqlz_decompress.c:394` | at the end: 8 or more bits left, bits needed past the end (`count` negative), bytes not read, a padding bit that is not 0 | R11, R12, R12b |
| `seqlz_decompress_literals.c:161` | `len < 17`; `n > BLOCK`, which the caller checked already, kept for the compiler's bounds | R4, R5, R2 |
| `seqlz_decompress_literals.c:166` | byte 2 above 15 | R7 |
| `seqlz_decompress_literals.c:180` | the header and the streams past `len` | R9 |
| `seqlz_decompress_literals.c:290` | a stream's codes not ending in its last byte, a padding bit, a size for a stream without literals (`left` is then `8 * s[j]`) | R19, R20, R21 |

Every site is a rule of the list, and every rule has a site. So `src/` has no rule that format.md leaves
out, and format.md none that `src/` does not check.
