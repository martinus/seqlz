/* A strict decoder, bit by bit as format.md says it, that also counts what a block uses. It shares only
 * the tables with the writer. */
#ifndef CR_CHECK_H
#define CR_CHECK_H

#include <stddef.h>
#include <stdint.h>

/* The items of FEATURES.md that are counted: name, lowest index, number of indices for p = 12 and for
 * p = 14, text. */
#define CR_ITEMS(X) \
    X(L1, 0, 1, 1, "raw literals") \
    X(L2, 0, 1, 1, "coded literals") \
    X(L3, 0, 8, 8, "coded: literal table") \
    X(L4, 0, 2, 2, "coded: e") \
    X(L5, 2, 9, 11, "coded: w") \
    X(L6, 0, 1, 1, "coded: 17 bytes, the shortest") \
    X(L7, 0, 1, 1, "compressed block longer than the block") \
    X(N1, 0, 1, 1, "n = 1") \
    X(N2, 0, 1, 1, "n = 2 to 7") \
    X(N3, 0, 1, 1, "n = 8 to BLOCK - 5") \
    X(N4, 0, 1, 1, "n = BLOCK - 4, the most with a match") \
    X(N5, 0, 1, 1, "n = BLOCK, no match, B is empty") \
    X(C1, 2, 9, 9, "literal with a code of this many bits") \
    X(C2, 0, 1, 1, "stream without literals") \
    X(C3, 0, 8, 8, "stream with this many bits of padding") \
    X(C4, 0, 1, 1, "stream of the most bytes that w is made for") \
    X(D1, 0, 1, 1, "e = 1: stored as it is, q < 8 and p < q + 16") \
    X(D2, 0, 1, 1, "e = 1: delta although q < 8, p >= q + 16") \
    X(D3, 0, 1, 1, "e = 1: delta, x = 8 as last is no multiple of 8") \
    X(D4, 0, 1, 1, "e = 1: delta, x = last = 8") \
    X(D5, 0, 1, 1, "e = 1: delta, x = last > 8") \
    X(D6, 0, 1, 1, "e = 1: delta to a literal of the same sequence") \
    X(D7, 0, 1, 1, "e = 1: delta to a byte before the sequence") \
    X(D8, 0, 1, 1, "e = 1: delta in the last sequence") \
    X(D9, 0, 1, 1, "e = 1: block without any delta") \
    X(S1, 0, 1, 1, "block with 1 match") \
    X(S2, 0, 1, 1, "block with 2 or more matches") \
    X(S3, 0, 1, 1, "block with BLOCK / 4 - 1 matches, the most") \
    X(S4, 0, 1, 1, "last sequence empty, after a match") \
    X(S5, 0, 1, 1, "last sequence of 1 to 3 literals, after a match") \
    X(S6, 0, 1, 1, "last sequence of 4 or more literals, after a match") \
    X(S7, 0, 1, 1, "match right after a match, ll = 0") \
    X(S8, 0, 1, 1, "match right after a match at the same offset") \
    X(S9, 0, 8, 8, "B with this many bits of padding") \
    X(T1, 3, 9, 9, "token sent with its code of this many bits") \
    X(T2, 0, 1, 1, "token escaped, it has no code") \
    X(T3, 0, 1, 1, "token escaped, although it has a code") \
    X(T4, 0, 16, 16, "token with this ll") \
    X(T5, 0, 32, 32, "token with this mlf") \
    X(V1, 0, 24, 26, "ll - 15 with this symbol of VAL") \
    X(V2, 0, 24, 26, "ml - 35 with this symbol of VAL") \
    X(V3, 0, 1, 1, "length value, the lowest of its range") \
    X(V4, 0, 1, 1, "length value, the highest of its range") \
    X(V5, 0, 1, 1, "length value, within its range") \
    X(V6, 0, 1, 1, "ll = BLOCK - 4, the most before a match") \
    X(V7, 0, 1, 1, "ml = BLOCK - 1, the longest") \
    X(O1, 0, 6, 6, "offset class") \
    X(O2, 0, 1, 1, "class 0 in the first sequence") \
    X(O3, 0, 1, 1, "last offset again, but not with class 0") \
    X(O4, 0, 1, 1, "class 2 to 5 where a class with fewer bits would do") \
    X(O5, 0, 1, 1, "off = |out|, the largest possible") \
    X(O6, 0, 1, 1, "off < ml, the match repeats its own bytes") \
    X(O7, 0, 1, 1, "off >= ml")

enum {
#define X(id, lo, n12, n14, text) CR_##id,
    CR_ITEMS(X)
#undef X
    CR_N_ITEMS
};

/* What is counted by how many different values of it occurred. */
enum {
    CR_SET_PLAIN, CR_SET_ESCAPED, CR_SET_LITERAL, CR_SET_N, CR_SET_LL, CR_SET_ML, CR_SET_SIZE,
    CR_SET_OFFSET, /* one set per class from here on */
    CR_N_SETS = CR_SET_OFFSET + 6
};

struct cr_stats {
    uint64_t times[CR_N_ITEMS][32];
    uint64_t blocks[CR_N_ITEMS][32];
    uint64_t seen_in[CR_N_ITEMS][32]; /* the last block that had it */
    uint64_t block;                   /* the number of this block, from 1 */
    unsigned char set[CR_N_SETS][16385];
};

struct cr_seq {
    unsigned ll, ml, class, x, escaped;
};

/* The choices a block was made of. */
struct cr_parse {
    unsigned coded, table, e, n, nseqs; /* nseqs without the last sequence */
    unsigned char stored[16384];
    struct cr_seq seq[4096 + 1];
};

/* Decodes src[0..len) into block. Returns NULL if it is valid, else what is wrong. st and parse may be
 * NULL; after an invalid block they are not to be used. */
const char *cr_check(const unsigned char *src, size_t len, unsigned char *block, unsigned p,
                     struct cr_stats *st, struct cr_parse *parse);

#endif
