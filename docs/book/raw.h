// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * raw.h: a page's block with raw literals, for the programs of facts/ and anim/. seqlz_compress() codes
 * the literals where that pays and has no switch for it, so raw_block() writes the other block from the
 * same sequences with the encoder's own functions: a valid one, the decoder reads it back here.
 */
#ifndef BOOK_RAW_H
#define BOOK_RAW_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <linux/unaligned.h>

#include "seqlz.h"
#include "seqlz_encoder.h"

/*
 * The sequences of the page's block: the matcher's, or a single one with all bytes as literals where
 * the matcher leaves more than ENC_REF_MAX literals, see encoder_finish(). Returns how many.
 */
static inline unsigned int block_seqs(const u8* page, struct seqlz_sequence* seq) {
    static struct seqlz_state st;
    unsigned int n = seqlz_find(&st, page, seq), i, lits = 0;

    for (i = 0; i < n; i++)
        lits += seq[i].literals;
    if (lits <= ENC_REF_MAX)
        return n;
    seq[0] = (struct seqlz_sequence){.literals = SEQLZ_BLOCK_SIZE};
    return 1;
}

/*
 * The literals of the page's block, and the bytes that their deltas are to, as the encoder hands them to
 * seqlz_code_literals(): a delta is lits[k] ^ refs[k]. Both have SEQLZ_BLOCK_SIZE bytes; returns how many
 * literals there are.
 */
static inline unsigned int block_literals(const u8* page, u8* lits, u8* refs) {
    static struct seqlz_sequence seq[SEQLZ_MAX_SEQUENCES];
    static u8 dst[SEQLZ_COMPRESS_BOUND];
    unsigned int n = block_seqs(page, seq), i, n_lit;
    struct seqlz_encoder e;
    const u8* in = page;

    encoder_init(&e, page, dst);
    for (i = 0; i < n; i++) {
        encode_seq(&e, in, seq[i].literals, seq[i].match, seq[i].offset);
        in += seq[i].literals + seq[i].match;
    }
    n_lit = (unsigned int)(e.lit - (dst + SEQLZ_HEADER));
    if (n_lit > ENC_REF_MAX)
        exit(1);
    memcpy(lits, dst + SEQLZ_HEADER, n_lit);
    memcpy(refs, dst + SEQLZ_HEADER + ENC_REF_AT, n_lit);
    return n_lit;
}

/* the bits of a length value: its symbol's code and the extra bits */
static inline unsigned int value_bits(unsigned int v) {
    unsigned int extra, len, s = seqlz_len_symbol(v, &extra);

    enc_code(seqlz_tables.enc.value[s], &len);
    return len + extra;
}

/* the page's block with raw literals at dst, SEQLZ_COMPRESS_BOUND bytes; returns its length */
static inline unsigned int raw_block(const u8* page, u8* dst) {
    static struct seqlz_sequence seq[SEQLZ_MAX_SEQUENCES];
    static u8 out[SEQLZ_BLOCK_SIZE];
    static u64 wrkmem[(SEQLZ_MEM_DECOMPRESS + 7) / 8];
    unsigned int n = block_seqs(page, seq), i, n_lit, len;
    struct seqlz_encoder e;
    const u8* in = page;

    if (n == 1) {
        n_lit = SEQLZ_BLOCK_SIZE;
        memcpy(dst + SEQLZ_HEADER, page, n_lit);
        len = SEQLZ_HEADER + n_lit;
    } else {
        encoder_init(&e, page, dst);
        for (i = 0; i < n; i++) {
            encode_seq(&e, in, seq[i].literals, seq[i].match, seq[i].offset);
            in += seq[i].literals + seq[i].match;
        }
        n_lit = (unsigned int)(e.lit - (dst + SEQLZ_HEADER));
        len = (unsigned int)(put_bitstream(&e, dst, e.lit) - dst);
    }
    put_unaligned_le16((u16)n_lit, dst);
    if (seqlz_decompress(dst, len, out, wrkmem) || memcmp(out, page, SEQLZ_BLOCK_SIZE)) {
        fprintf(stderr, "raw.h: the block with raw literals does not come back\n");
        exit(1);
    }
    return len;
}

#endif
