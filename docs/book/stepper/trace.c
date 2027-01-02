// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * trace.c: the pages of chapter 14's step-through, compressed by seqlz_compress() and decoded by a
 * copy of seqlz_decompress() that records every step (instrument.py). Prints JSON: per page its bytes,
 * the compressed bytes, the literals the decoder reads, and the steps. Fails if a page does not
 * decode to itself.
 *
 * cc -O1 -I<repo>/src -I<dir of dec_inst.c> trace.c
 * <repo>/src/seqlz_{codes,compress,compress_literals,decompress_literals}.c seqlz_tables.c, the tables
 * tools/gen-tables/gen-tables.sh writes
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "seqlz_internal.h"

struct seqlz_bit_reader;
static void stepper_step(int line,
                         const u8* d,
                         const u8* lit,
                         const struct seqlz_bit_reader* br,
                         unsigned int tok,
                         unsigned int nl,
                         unsigned int len,
                         unsigned long off,
                         unsigned long last,
                         bool room_for_next);
#define STEP_OUT() stepper_step(__LINE__, d, lit, &br, tok, 0, 0, 0, last, room_for_next)
#define STEP_IN() stepper_step(__LINE__, d, lit, &br, tok, nl, len, off, last, room_for_next)
#include "dec_inst.c"
#include "pages.h"

static const u8 *g_dst, *g_src, *g_lit;
static unsigned int g_steps;

static void stepper_step(int line,
                         const u8* d,
                         const u8* lit,
                         const struct seqlz_bit_reader* br,
                         unsigned int tok,
                         unsigned int nl,
                         unsigned int len,
                         unsigned long off,
                         unsigned long last,
                         bool room_for_next) {
    printf("%s[%d,%ld,%ld,%ld,%d,%u,%u,%u,%u,%u,%lu,%lu,%d]",
           g_steps++ ? "," : "",
           line,
           (long)(d - g_dst),
           lit ? (long)(lit - g_lit) : -1L,
           br->p ? (long)(br->p - g_src) : -1L,
           br->count,
           (unsigned int)(br->bits >> 32),
           (unsigned int)br->bits,
           tok,
           nl,
           len,
           off,
           last,
           room_for_next);
}

int main(void) {
    static u8 page[SEQLZ_BLOCK_SIZE], comp[SEQLZ_COMPRESS_BOUND], out[SEQLZ_BLOCK_SIZE];
    static u64 wrkmem[(SEQLZ_MEM_DECOMPRESS + 7) / 8];
    static struct seqlz_state st;
    static const struct {
        const char* id;
        void (*make)(u8*);
    } pages[] = {
        {"ab", ab_page},
        {"slab", slab_page},
    };
    unsigned int k;

    printf("{\"consts\":{\"PAGE\":%u,\"FAST_BLOCK_ROOM\":%u,\"FAST_LL_MAX\":%u,\"FAST_SEQ_MAX\":%u,\"FAST_LIT_ROOM\":%u,"
           "\"FAST_IN_ROOM\":%u,\"TOKEN_BITS\":%u,\"LL_CAP\":%u,\"ML_CAP\":%u,\"HEADER\":%u},\"pages\":{",
           SEQLZ_BLOCK_SIZE,
           FAST_BLOCK_ROOM,
           FAST_LL_MAX,
           FAST_SEQ_MAX,
           SEQLZ_LIT_ROOM,
           FAST_IN_ROOM,
           SEQLZ_TOKEN_BITS,
           SEQLZ_LL_CAP,
           SEQLZ_ML_CAP,
           SEQLZ_HEADER);
    for (k = 0; k < sizeof(pages) / sizeof(pages[0]); k++) {
        unsigned int n, n_lit;
        int coded;

        pages[k].make(page);
        n = seqlz_compress(page, comp, &st);
        n_lit = get_unaligned_le16(comp);
        coded = (n_lit & SEQLZ_LIT_CODED) != 0;
        n_lit &= SEQLZ_LIT_CODED - 1U;
        g_dst = out;
        g_src = comp;
        g_lit = coded ? (const u8*)wrkmem : comp + SEQLZ_HEADER;
        g_steps = 0;
        memset(out, 0, sizeof(out));
        printf("%s\"%s\":{\"coded\":%d,", k ? "," : "", pages[k].id, coded);
        printf("\"steps\":[");
        if (seqlz_decompress(comp, n, out, wrkmem) || memcmp(out, page, SEQLZ_BLOCK_SIZE)) {
            fprintf(stderr, "trace.c: page %s does not decode to itself\n", pages[k].id);
            return 1;
        }
        printf("],");
        array("page", page, SEQLZ_BLOCK_SIZE);
        printf(",");
        array("comp", comp, n);
        printf(",");
        array("lit", g_lit, n_lit);
        if (coded) {
            /* the length of each literal's code in the page's table, byte 2's low 3 bits */
            const u16* enc = seqlz_tables.lit[comp[2] & 7U].enc;
            unsigned int j;

            printf(",\"litlen\":[");
            for (j = 0; j < n_lit; j++)
                printf("%s%u", j ? "," : "", enc[g_lit[j]] & 63U);
            printf("]");
        }
        printf("}");
    }
    printf("}}\n");
    return 0;
}
