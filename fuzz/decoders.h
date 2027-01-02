// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * Every decoder of a block, for seqlz_diff_fuzz.c and seqlz_gen_fuzz.c: seqlz_decompress(), and the three
 * written from docs/format.md alone, tools/seqlz-ref/seqlz_ref.c and the clean-room agents' D and R of
 * tools/format-check/cleanroom/, whose cr_decode() CMake renames. decoders_agree() fails on a block that
 * the decoders call valid and invalid, or decode to different blocks, and prints which said what. Blocks of
 * 16 KiB go to the three only, seqlz_decompress() does 4 KiB.
 */
#ifndef SEQLZ_FUZZ_DECODERS_H
#define SEQLZ_FUZZ_DECODERS_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "seqlz.h"
#include "seqlz_ref.h"
#include "unwritten.h"

int cr_decode_d(const unsigned char* src, size_t len, unsigned char* out, unsigned int p);
int cr_decode_r(const unsigned char* src, size_t len, unsigned char* out, unsigned int p);

#define DECODERS 4
static const char* const decoder_names[DECODERS] = {"seqlz_decompress", "seqlz_ref.c", "cleanroom D", "cleanroom R"};
/* for blocks of 2^SEQLZ_BLOCK_BITS and of 2^SEQLZ_MAX_BLOCK_BITS bytes */
static struct seqlz_ref decoders_ref, decoders_ref_max;
static unsigned char *decoders_out[DECODERS], *decoders_scratch;

static void decoders_init(void) {
    static int done;
    const struct seqlz_ref_tables t = {seqlz_default_lengths.token, seqlz_default_lengths.value, seqlz_default_lengths.lit};
    int k;

    if (done)
        return;
    done = 1;
    for (k = 0; k < DECODERS; k++)
        if (!(decoders_out[k] = malloc(1U << SEQLZ_MAX_BLOCK_BITS)))
            abort();
    decoders_scratch = malloc(SEQLZ_MEM_DECOMPRESS);
    if (!decoders_scratch || seqlz_ref_init(&decoders_ref, &t, SEQLZ_BLOCK_BITS) ||
        seqlz_ref_init(&decoders_ref_max, &t, SEQLZ_MAX_BLOCK_BITS))
        abort();
}

/*
 * Every decoder on the len bytes at data as a block of 2^p bytes, p = SEQLZ_BLOCK_BITS or
 * SEQLZ_MAX_BLOCK_BITS, in an allocation of exactly that size, as in seqlz_decode_fuzz.c. Returns 1 if they
 * agree, and with want also decode the block to want; else prints what each said and returns 0.
 */
static int decoders_agree_on(const unsigned char* data, size_t len, const unsigned char* want, unsigned int p) {
    const struct seqlz_ref* ref = p == SEQLZ_BLOCK_BITS ? &decoders_ref : &decoders_ref_max;
    const int first = p == SEQLZ_BLOCK_BITS ? 0 : 1; /* the first one that does this block size */
    const size_t size = (size_t)1 << p;
    unsigned char* src = malloc(len ? len : 1);
    int valid[DECODERS], agree = 1, k;
    const unsigned char* page;

    if (!src)
        abort();
    memcpy(src, data, len);
    for (k = first; k < DECODERS; k++)
        fill_unwritten(decoders_out[k], size, 0x11 * (k + 1));
    unwritten(decoders_scratch, SEQLZ_MEM_DECOMPRESS);
    if (!first)
        valid[0] = seqlz_decompress(src, (unsigned int)len, decoders_out[0], decoders_scratch) == 0;
    valid[1] = seqlz_ref_decode(ref, src, len, decoders_out[1]) == 0;
    valid[2] = cr_decode_d(src, len, decoders_out[2], p) == 0;
    valid[3] = cr_decode_r(src, len, decoders_out[3], p) == 0;
    free(src);
    /* the page the writer made, else what the first decoder made */
    page = want ? want : valid[first] ? decoders_out[first] : NULL;
    for (k = first; k < DECODERS; k++) {
        if (valid[k] != (want ? 1 : valid[first]) || (valid[k] && memcmp(decoders_out[k], page, size) != 0))
            agree = 0;
    }
    if (!agree) {
        fprintf(
            stderr, "decoders differ on %zu bytes%s, block size %zu:", len, want ? " that the writer made valid" : "", size);
        for (k = first; k < DECODERS; k++) {
            const char* said = "invalid";

            if (valid[k])
                said = page && memcmp(decoders_out[k], page, size) ? "valid, another block" : "valid";
            fprintf(stderr, " %s %s", decoder_names[k], said);
        }
        fprintf(stderr, "\n");
    }
    return agree;
}

/* the same for the blocks that seqlz_decompress() does */
static inline int decoders_agree(const unsigned char* data, size_t len, const unsigned char* want) {
    return decoders_agree_on(data, len, want, SEQLZ_BLOCK_BITS);
}

#endif
