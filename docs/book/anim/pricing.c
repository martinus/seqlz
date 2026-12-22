// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * pricing.c: the data of the animation "pricing" in the notes of seqlz_compress_literals.c. Compresses
 * chapter 16's page with raw literals, prices a sample of them as the encoder's lit_sample() does, and
 * prints as JSON: the literals of the sample, the code lengths in all 8 tables of each byte value among
 * them (from seqlz_tables.lit_cost), the sample's bits in each table, and the table and the estimate that
 * lit_sample() gives, which is also the table seqlz_compress_block() picked for the page.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pages.h"
#include "seqlz_compress.c"
#include "seqlz_compress_literals.c"

int main(void) {
    static u8 page[SEQLZ_BLOCK_SIZE], raw[2 * SEQLZ_BLOCK_SIZE], comp[2 * SEQLZ_BLOCK_SIZE];
    static struct seqlz_state st;
    unsigned int n_lit, j, k, n = 0, set, est, sum[SEQLZ_LIT_SETS] = {0}, used[256] = {0}, first = 1;
    const u8* lit;

    slab_page(page);
    if (!seqlz_compress_block(&st, page, raw, sizeof(raw), 1) || !seqlz_compress_block(&st, page, comp, sizeof(comp), 2))
        return 1;
    n_lit = get_unaligned_le16(raw);
    lit = raw + SEQLZ_HEADER;
    set = lit_sample(lit, n_lit, LIT_SAMPLE_STEP, &est);
    /* the sums of the lanes, here as plain sums of the code lengths */
    for (k = 0; k < SEQLZ_LIT_SETS; k++) {
        for (j = 0; j < n_lit; j += LIT_SAMPLE_STEP)
            sum[k] += seqlz_tables.lit[k].enc[lit[j]] & 63U;
        if (sum[k] < sum[set] && k < set) {
            fprintf(stderr, "pricing.c: lit_sample() takes another table than the sums\n");
            return 1;
        }
    }
    if (est != (sum[set] * LIT_SAMPLE_STEP + 7U) / 8U || set != (comp[2] & (SEQLZ_LIT_SETS - 1U))) {
        fprintf(stderr, "pricing.c: lit_sample() gives another estimate, or the page another table\n");
        return 1;
    }
    /* byte k of lit_cost[b] is b's code length in table k */
    for (j = 0; j < 256; j++)
        for (k = 0; k < SEQLZ_LIT_SETS; k++)
            if ((seqlz_tables.lit_cost[j] >> (8 * k) & 255U) != (seqlz_tables.lit[k].enc[j] & 63U))
                return 1;
    printf("{\"set\":%u,\"est\":%u,\"n_lit\":%u,\"step\":%u,\"run\":%u,\"lit\":[",
           set,
           est,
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
    printf("]}\n");
    return 0;
}
