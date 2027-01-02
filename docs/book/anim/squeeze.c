// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * squeeze.c: the data of the animation "squeeze" in the preface, chapter 16's page from its first byte to its
 * last. Prints, as JSON, the page's bytes, the sequences that the matcher finds with the bits that the
 * encoder writes for each of them, and the sizes of the parts of the block. Fails if the sequences do not
 * give the page back, or if the parts do not add up to what seqlz_compress() returns.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pages.h"
#include "raw.h"
#include "seqlz_encoder.h"

static int fail(const char* what) {
    fprintf(stderr, "squeeze.c: %s\n", what);
    return 1;
}

int main(void) {
    static u8 page[SEQLZ_BLOCK_SIZE], back[SEQLZ_BLOCK_SIZE], dst[SEQLZ_COMPRESS_BOUND], block[SEQLZ_COMPRESS_BOUND];
    static struct seqlz_sequence seq[SEQLZ_MAX_SEQUENCES];
    static struct seqlz_state st;
    struct seqlz_encoder e;
    unsigned int n, i, k, pos = 0, n_lit = 0, bytes, len, front, width;
    long bits = 0;

    slab_page(page);
    len = seqlz_compress(page, block, &st);
    n = block_seqs(page, seq);
    encoder_init(&e, page, dst);
    printf("{\"page\":\"");
    for (i = 0; i < SEQLZ_BLOCK_SIZE; i++)
        printf("%02x", page[i]);
    printf("\",\"seq\":[");
    for (i = 0; i < n; i++) {
        long now;

        encode_seq(&e, page + pos, seq[i].literals, seq[i].match, seq[i].offset);
        now = (long)(dst + SEQLZ_COMPRESS_BOUND - e.p) * 8 + (long)e.cnt;
        printf("%s[%u,%u,%u,%ld]", i ? "," : "", seq[i].literals, seq[i].match, seq[i].offset, now - bits);
        bits = now;
        /* the page again, from the sequences alone */
        memcpy(back + pos, page + pos, seq[i].literals);
        pos += seq[i].literals;
        for (k = 0; k < seq[i].match; k++, pos++)
            back[pos] = back[pos - seq[i].offset];
        n_lit += seq[i].literals;
    }
    if (pos != SEQLZ_BLOCK_SIZE || memcmp(page, back, SEQLZ_BLOCK_SIZE))
        return fail("the sequences do not give the page back");
    if (!(get_unaligned_le16(block) & SEQLZ_LIT_CODED))
        return fail("the page's literals are not coded");
    /* the bitstream is the same with raw and coded literals: the sequences' bits, rounded up to bytes */
    bytes = raw_block(page, dst) - SEQLZ_HEADER - n_lit;
    /* what is before it: the header, which ends with the sizes of the 8 streams, and the streams */
    width = seqlz_size_bits(n_lit);
    front = SEQLZ_LIT_HEADER(width);
    for (i = 0; i < SEQLZ_LIT_STREAMS * width; i++)
        front += (block[SEQLZ_HEADER + 1 + i / 8] >> (i % 8) & 1U) << (i % width);
    if ((bits + 7) / 8 != (long)bytes || front + bytes != len)
        return fail("the parts of the block do not add up");
    printf("],\"n_lit\":%u,\"front\":%u,\"bytes\":%u,\"len\":%u}\n", n_lit, front, bytes, len);
    return 0;
}
