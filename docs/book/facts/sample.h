// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * sample.h: what pick_table() sees of a block's literals. Include it after seqlz_compress_literals.c,
 * whose static functions it calls.
 */
#ifndef BOOK_SAMPLE_H
#define BOOK_SAMPLE_H

#include "facts.h"

/* pick_table()'s sums, of the literals as they are and of their deltas, and what it makes of them */
struct sample {
    unsigned int sampled;                    /* how many literals it looks at */
    unsigned int plain_bits[SEQLZ_LIT_SETS]; /* their bits with each table */
    unsigned int delta_bits[SEQLZ_LIT_SETS]; /* their deltas' bits with each table */
    struct lit_code plain, delta, picked;    /* the best table of both, and the one of the two that is taken */
    unsigned int coded;                      /* whether the literals are coded with it, or stay raw */
};

static inline struct sample sample_literals(const u8* lits, const u8* refs, unsigned int n) {
    struct lit_sums plain = {0}, delta = {0};
    struct sample s = {0};
    unsigned int k, j;

    for (k = 0; k < n; k += LIT_COST_RUN * LIT_SAMPLE_STEP) {
        u64 x = 0, y = 0;

        for (j = k; j < n && j < k + LIT_COST_RUN * LIT_SAMPLE_STEP; j += LIT_SAMPLE_STEP) {
            x += seqlz_tables.lit_cost[lits[j]];
            y += seqlz_tables.lit_cost[lits[j] ^ refs[j]];
            s.sampled++;
        }
        add_run(&plain, x);
        add_run(&delta, y);
    }
    for (k = 0; k < SEQLZ_LIT_SETS; k++) {
        s.plain_bits[k] = (u16)((k & 1 ? plain.odd : plain.even) >> (16 * (k / 2)));
        s.delta_bits[k] = (u16)((k & 1 ? delta.odd : delta.even) >> (16 * (k / 2)));
    }
    s.plain = best_table(plain);
    s.delta = best_table(delta);
    s.picked = pick_table(lits, refs, n);
    k = s.delta.bytes + LIT_DELTA_SAVES < s.plain.bytes;
    if (s.picked.byte2 != (k ? s.delta.byte2 | SEQLZ_LIT_DELTA : s.plain.byte2)) {
        fprintf(stderr, "sample.h: pick_table() picks another table\n");
        exit(1);
    }
    s.coded = s.picked.bytes + LIT_CODED_SAVES < n - n / 16;
    return s;
}

#endif
