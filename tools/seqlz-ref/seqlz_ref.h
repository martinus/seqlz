/* SPDX-License-Identifier: MIT OR GPL-2.0-only */
#ifndef SEQLZ_TOOLS_SEQLZ_REF_H
#define SEQLZ_TOOLS_SEQLZ_REF_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The tables of docs/format.md, "The tables": code lengths, one byte per symbol. */
struct seqlz_ref_tables {
    const unsigned char* tok;        /* 3073 symbols, the escape last */
    const unsigned char* val;        /* 26 symbols */
    const unsigned char (*lit)[256]; /* the 8 literal tables */
};

/* The codes of one table, docs/format.md "Prefix codes", for symbols with codes of at most 15 bits. */
struct seqlz_ref_code {
    unsigned int count[16];   /* symbols with a code of each length */
    unsigned int first[16];   /* the number of the first code of each length */
    unsigned int start[16];   /* where the symbols of each length start in sym */
    unsigned short sym[3073]; /* the symbols with a code, by length, then by number */
};

/* Everything the decoder needs: the codes of all tables, and the log2 of the block size. */
struct seqlz_ref {
    unsigned int block_bits;
    struct seqlz_ref_code tok, val, lit[8];
};

/*
 * The codes of the tables t, for blocks of 1 << block_bits bytes, 12 or 14. Returns 0, or -1 for another size or a table
 * that is no complete prefix code of at most 15 bits.
 */
int seqlz_ref_init(struct seqlz_ref* r, const struct seqlz_ref_tables* t, unsigned int block_bits);

/*
 * Decodes the compressed block src of len bytes into out, 1 << block_bits bytes, as docs/format.md says, bit
 * by bit and without anything from src/: a second decoder to check seqlz_decompress() against. Returns
 * 0 for a valid block, -1 for an invalid one; out is undefined then.
 */
int seqlz_ref_decode(const struct seqlz_ref* r, const unsigned char* src, size_t len, unsigned char* out);

#ifdef __cplusplus
}
#endif

#endif
