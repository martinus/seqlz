// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * pricing.c: the data of the animation "pricing" in the notes of seqlz_compress_literals.c. Takes the
 * literals of chapter 16's page, prices a sample of them as the encoder's pick_table() does, and prints
 * as JSON: the literals of the sample, the code lengths in all 8 tables of each byte value among them
 * (from seqlz_tables.lit_cost), the sample's bits in each table, the same for the literals' deltas, and
 * the table and the estimates that pick_table() works with. Its table is the one of the page's block.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pages.h"
#include "raw.h"
#include "seqlz_compress_literals.c"

/* after seqlz_compress_literals.c, whose functions it calls */
#include "facts/sample.h"

int main(void) {
    static u8 page[SEQLZ_BLOCK_SIZE], lit[SEQLZ_BLOCK_SIZE], refs[SEQLZ_BLOCK_SIZE], comp[SEQLZ_COMPRESS_BOUND];
    static struct seqlz_state st;
    unsigned int n_lit, j, k, n = 0, set, est, sum[SEQLZ_LIT_SETS] = {0}, used[256] = {0}, first = 1;
    struct sample s;

    slab_page(page);
    seqlz_compress(page, comp, &st);
    n_lit = block_literals(page, lit, refs);
    s = sample_literals(lit, refs, n_lit);
    set = s.picked.byte2;
    est = s.picked.bytes;
    if (set >= SEQLZ_LIT_SETS || !s.coded || get_unaligned_le16(comp) != (SEQLZ_LIT_CODED | n_lit)) {
        fprintf(stderr, "pricing.c: the page's literals are not coded as they are\n");
        return 1;
    }
    /* the sums of the lanes, here as plain sums of the code lengths */
    for (k = 0; k < SEQLZ_LIT_SETS; k++) {
        for (j = 0; j < n_lit; j += LIT_SAMPLE_STEP)
            sum[k] += seqlz_tables.lit[k].enc[lit[j]] & 63U;
        if (sum[k] != s.plain_bits[k] || sum[k] < sum[set]) {
            fprintf(stderr, "pricing.c: pick_table() has other sums, or takes another table\n");
            return 1;
        }
    }
    if (est != (sum[set] * LIT_SAMPLE_STEP + 7U) / 8U || set != comp[2]) {
        fprintf(stderr, "pricing.c: pick_table() gives another estimate, or the page another table\n");
        return 1;
    }
    /* byte k of lit_cost[b] is b's code length in table k */
    for (j = 0; j < 256; j++)
        for (k = 0; k < SEQLZ_LIT_SETS; k++)
            if ((seqlz_tables.lit_cost[j] >> (8 * k) & 255U) != (seqlz_tables.lit[k].enc[j] & 63U))
                return 1;
    printf("{\"set\":%u,\"est\":%u,\"dset\":%u,\"dest\":%u,\"delta_saves\":%u,\"coded_saves\":%u,"
           "\"n_lit\":%u,\"step\":%u,\"run\":%u,\"lit\":[",
           set,
           est,
           s.delta.byte2,
           s.delta.bytes,
           LIT_DELTA_SAVES,
           LIT_CODED_SAVES,
           n_lit,
           LIT_SAMPLE_STEP,
           LIT_COST_RUN);
    for (k = 0; k < n_lit; k += LIT_SAMPLE_STEP) {
        printf("%s%u", n++ ? "," : "", lit[k]);
        used[lit[k]] = 1;
    }
    printf("],\"cost\":{");
    for (k = 0; k < 256; k++) {
        if (!used[k])
            continue;
        printf("%s\"%u\":[", first ? "" : ",", k);
        first = 0;
        for (j = 0; j < SEQLZ_LIT_SETS; j++)
            printf("%s%u", j ? "," : "", (unsigned int)(seqlz_tables.lit_cost[k] >> (8 * j) & 255U));
        printf("]");
    }
    printf("},\"bits\":[");
    for (k = 0; k < SEQLZ_LIT_SETS; k++)
        printf("%s%u", k ? "," : "", sum[k]);
    printf("],\"dbits\":[");
    for (k = 0; k < SEQLZ_LIT_SETS; k++)
        printf("%s%u", k ? "," : "", s.delta_bits[k]);
    printf("]}\n");
    return 0;
}
