// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * slots.c: the data of the animation "slots" in the notes of seqlz_compress_literals.c. Takes the
 * literals of chapter 16's page and runs lit_streams() on them as code_streams() does, statement by
 * statement with the encoder's own lit_put() and lit_flush(), recording for each run of literals which
 * it reads and where each stream's flush stores in its slot. Prints them as JSON with the layout of dst
 * before and after. Fails if a store leaves its stream's slot, if the streams or the block put together
 * from them are not those of seqlz_compress(), or if that does not decode.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pages.h"
#include "raw.h"
#include "seqlz_compress_literals.c"

/* after seqlz_compress_literals.c, whose functions it calls */
#include "facts/sample.h"

static int fail(const char* what) {
    fprintf(stderr, "slots.c: %s\n", what);
    exit(1);
}

static u8 raw[SEQLZ_COMPRESS_BOUND], coded[SEQLZ_COMPRESS_BOUND];
static u64 wrkmem[SEQLZ_MEM_COMPRESS / 8], second[SEQLZ_MEM_COMPRESS / 8];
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
static void streams(const u16* enc, const u8* literals, unsigned int n_literals) {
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
    static u8 page[SEQLZ_BLOCK_SIZE], out[SEQLZ_BLOCK_SIZE], again[SEQLZ_COMPRESS_BOUND];
    static u8 lits[SEQLZ_BLOCK_SIZE], refs[SEQLZ_BLOCK_SIZE];
    static u64 scratch[(SEQLZ_MEM_DECOMPRESS + 7) / 8];
    unsigned int real[SEQLZ_LIT_STREAMS];
    struct sample s;
    unsigned int len, n, n_lit, set, width, header, j, at, sizes[SEQLZ_LIT_STREAMS];

    slab_page(page);
    len = raw_block(page, raw);
    n = seqlz_compress(page, coded, wrkmem);
    n_lit = block_literals(page, lits, refs);
    s = sample_literals(lits, refs, n_lit);
    if (n >= len || !(get_unaligned_le16(coded) & SEQLZ_LIT_CODED))
        fail("the page's literals are not coded");
    if (seqlz_decompress(coded, n, out, scratch) || memcmp(out, page, SEQLZ_BLOCK_SIZE))
        fail("the page does not decode");
    set = coded[2];
    if (set >= SEQLZ_LIT_SETS || set != s.picked.byte2)
        fail("the sample takes another table, or deltas");
    width = seqlz_size_bits(n_lit);
    header = SEQLZ_LIT_HEADER(width);
    slot = LIT_SLOT(n_lit);
    for (j = 0; j < SEQLZ_LIT_STREAMS; j++)
        q[j] = (u8*)wrkmem + j * slot;
    printf("{\"len\":%u,\"n_lit\":%u,\"set\":%u,\"width\":%u,\"header\":%u,\"coded\":%u,\"slot\":%u,"
           "\"work\":%u,\"saves\":%u,\"est\":%u,\"bound\":%u,\"ref_at\":%u,\"head\":[",
           len,
           n_lit,
           set,
           width,
           header,
           n,
           slot,
           (unsigned int)SEQLZ_MEM_COMPRESS,
           LIT_CODED_SAVES,
           s.picked.bytes,
           (unsigned int)SEQLZ_COMPRESS_BOUND,
           SEQLZ_HEADER + ENC_REF_AT);
    for (j = 0; j < header; j++)
        printf("%s%u", j ? "," : "", coded[j]);
    printf("],\"runs\":[");
    streams(seqlz_tables.lit[set].enc, raw + SEQLZ_HEADER, n_lit);
    printf("],\"q\":[");
    /* the page as encoder_finish() puts it together: the header, the streams, the bitstream */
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
        q[j] = (u8*)second + j * slot;
    lit_streams(seqlz_tables.lit[set].enc, raw + SEQLZ_HEADER, n_lit, q, real);
    for (j = 0; j < SEQLZ_LIT_STREAMS; j++)
        if (real[j] != sizes[j])
            fail("lit_streams() writes streams of other sizes");
    return 0;
}
