// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * slots.c: the data of the animation "slots" in the notes of seqlz_compress_literals.c. Compresses
 * chapter 16's page with raw literals, then runs lit_streams() on them again as code_slots() does at
 * level 2, statement by statement with the encoder's own lit_put() and lit_flush(), recording for each
 * run of literals which it reads and where each stream's flush stores in its slot. Prints them as JSON
 * with the layout of dst before and after. Fails if a store leaves its stream's slot, if the streams or
 * the page put together from them are not those of seqlz_compress_block(), or if it does not decode.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pages.h"
#include "seqlz_compress_literals.c"

static int fail(const char* what) {
    fprintf(stderr, "slots.c: %s\n", what);
    exit(1);
}

static u8 raw[2 * SEQLZ_BLOCK_SIZE], coded[2 * SEQLZ_BLOCK_SIZE];
static struct seqlz_state st;
static u8 *q[SEQLZ_LIT_STREAMS], *ends[SEQLZ_LIT_STREAMS];
static unsigned int slot, steps;

/* one flush of stream j, as lit_streams() does it, and where it stored, in bytes of its slot */
static u8* flush(unsigned int j, u8* p, u64 a, unsigned int* b) {
    u8* r = lit_flush(p, a, b);

    if (p < q[j] || p + 8 > q[j] + slot)
        fail("a store leaves its stream's slot");
    printf("%s[%u,%u,%u]", j % 4 ? "," : "", j, (unsigned int)(p - q[j]), (unsigned int)(r - q[j]));
    return r;
}

/* lit_streams() again, with a record per run of literals and its flushes */
static void streams(const u32* enc, const u8* literals, unsigned int n_literals) {
    const unsigned int run = LIT_FLUSH_RUN * SEQLZ_LIT_STREAMS;
    unsigned int half, k, j, i, last = 0;

    for (half = 0; half < SEQLZ_LIT_STREAMS; half += 4) {
        u8* p[4] = {q[half], q[half + 1], q[half + 2], q[half + 3]};
        u64 a[4] = {0};
        unsigned int b[4] = {0};

        for (k = half; !last; k += run) {
            const unsigned int from = k, to = k + run - 4U < n_literals ? k + run - 4U : n_literals;

            /* a run, or with fewer literals left the tail, the last one */
            last = to == n_literals;
            for (j = k; j < to; j++)
                if (j % SEQLZ_LIT_STREAMS / 4 == half / 4)
                    a[j % 4] = lit_put(a[j % 4], &b[j % 4], enc, literals[j]);
            printf("%s{\"half\":%u,\"from\":%u,\"to\":%u,\"tail\":%u,\"flush\":[",
                   steps++ ? "," : "",
                   half,
                   from < to ? from : to,
                   to,
                   last);
            for (i = 0; i < 4; i++)
                p[i] = flush(half + i, p[i], a[i], &b[i]);
            printf("]}");
        }
        last = 0;
        for (i = 0; i < 4; i++)
            ends[half + i] = p[i] + (b[i] != 0);
    }
}

int main(void) {
    static u8 page[SEQLZ_BLOCK_SIZE], out[SEQLZ_BLOCK_SIZE], scratch[SEQLZ_MEM_DECOMPRESS], again[2 * SEQLZ_BLOCK_SIZE];
    u8* real[SEQLZ_LIT_STREAMS];
    static u8 second[sizeof(st)];
    unsigned int len, n, n_lit, set, width, header, j, at, sizes[SEQLZ_LIT_STREAMS], est;

    slab_page(page);
    len = seqlz_compress_block(&st, page, raw, sizeof raw, 1);
    n = seqlz_compress_block(&st, page, coded, sizeof coded, 2);
    if (!len || !n)
        fail("compress");
    n_lit = get_unaligned_le16(raw);
    if (n >= len || !(get_unaligned_le16(coded) & SEQLZ_LIT_CODED))
        fail("the page's literals are not coded at level 2");
    if (seqlz_decompress(coded, n, out, scratch) || memcmp(out, page, SEQLZ_BLOCK_SIZE))
        fail("the page does not decode");
    set = coded[2] & (SEQLZ_LIT_SETS - 1U);
    if (set != lit_sample(raw + SEQLZ_HEADER, n_lit, LIT_SAMPLE_STEP, &est))
        fail("the sample takes another table");
    width = SEQLZ_SIZE_BITS_MIN + (coded[2] >> SEQLZ_LIT_WIDTH_AT & 7U);
    header = SEQLZ_LIT_HEADER(width);
    slot = LIT_SLOT(n_lit);
    for (j = 0; j < SEQLZ_LIT_STREAMS; j++)
        q[j] = st.literals + j * slot;
    printf("{\"len\":%u,\"n_lit\":%u,\"set\":%u,\"width\":%u,\"header\":%u,\"coded\":%u,\"slot\":%u,"
           "\"state\":%u,\"coded_min\":%u,\"head\":[",
           len,
           n_lit,
           set,
           width,
           header,
           n,
           slot,
           (unsigned int)sizeof st,
           SEQLZ_LIT_CODED_MIN);
    for (j = 0; j < header; j++)
        printf("%s%u", j ? "," : "", coded[j]);
    printf("],\"runs\":[");
    streams(seqlz_tables.lit[set].enc, raw + SEQLZ_HEADER, n_lit);
    printf("],\"q\":[");
    /* the page as code_slots() puts it together: the header, the streams, the bitstream */
    memcpy(again, coded, header);
    for (j = 0, at = header; j < SEQLZ_LIT_STREAMS; j++) {
        sizes[j] = (unsigned int)(ends[j] - q[j]);
        printf("%u,", at);
        memcpy(again + at, q[j], sizes[j]);
        at += sizes[j];
    }
    printf("%u]}\n", at);
    memcpy(again + at, raw + SEQLZ_HEADER + n_lit, len - SEQLZ_HEADER - n_lit);
    if (at + len - SEQLZ_HEADER - n_lit != n || memcmp(again, coded, n))
        fail("the page put together from the slots is another one");
    /* and lit_streams() itself ends its streams at the same places */
    for (j = 0; j < SEQLZ_LIT_STREAMS; j++)
        q[j] = second + j * slot;
    lit_streams(seqlz_tables.lit[set].enc, raw + SEQLZ_HEADER, n_lit, q, real);
    for (j = 0; j < SEQLZ_LIT_STREAMS; j++)
        if ((unsigned int)(real[j] - q[j]) != sizes[j])
            fail("lit_streams() writes streams of other sizes");
    return 0;
}
