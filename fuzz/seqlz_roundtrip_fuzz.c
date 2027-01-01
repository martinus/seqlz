// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * Any page through seqlz_compress() and seqlz_decompress(): the page must come back, the compressed page
 * must fit the two pages zram gives the compressor, and it must be the same bytes as seqlz_encode() writes
 * for seqlz_find()'s sequences, as seqlz.h says.
 *
 * The first input byte picks how the rest becomes a page: repeated until the page is full, which gives
 * the matcher something to find, or followed by zeros.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "seqlz.h"
#include "unwritten.h"

static int set_up;
static struct seqlz_state state;
static struct seqlz_sequence seq[SEQLZ_MAX_SEQUENCES];
/* each an allocation of its own exact size, for ASan */
static unsigned char *dst, *again, *out, *scratch;

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);

/* decodes into out, which holds other bytes before, so that a byte the decoder skips shows */
static int decodes_to(const unsigned char* page, unsigned int len) {
    memset(out, 0xa5, SEQLZ_BLOCK_SIZE);
    unwritten(out, SEQLZ_BLOCK_SIZE);
    unwritten(scratch, SEQLZ_MEM_DECOMPRESS);
    return seqlz_decompress(dst, len, out, scratch) == 0 && memcmp(out, page, SEQLZ_BLOCK_SIZE) == 0;
}

/* the page, and seqlz_encode() for the sequences of seqlz_find() */
static void roundtrip(const unsigned char* page) {
    unsigned int len, n;

    unwritten(&state, sizeof(state));
    n = seqlz_find(&state, page, seq);
    unwritten(&state, sizeof(state));
    unwritten(dst, SEQLZ_COMPRESS_BOUND);
    len = seqlz_compress(page, dst, &state);
    if (len == 0 || len > SEQLZ_COMPRESS_BOUND || !decodes_to(page, len))
        abort();
    unwritten(&state, sizeof(state));
    unwritten(again, SEQLZ_COMPRESS_BOUND);
    if (seqlz_encode(&state, seq, n, page, again) != len || memcmp(again, dst, len) != 0)
        abort();
}

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    unsigned char* page;
    unsigned int k;

    if (size < 1 || size > SEQLZ_BLOCK_SIZE + 1U)
        return 0;
    if (!set_up) {
        set_up = 1;
        dst = malloc(SEQLZ_COMPRESS_BOUND);
        again = malloc(SEQLZ_COMPRESS_BOUND);
        out = malloc(SEQLZ_BLOCK_SIZE);
        scratch = malloc(SEQLZ_MEM_DECOMPRESS);
        if (!dst || !again || !out || !scratch)
            abort();
    }
    page = calloc(1, SEQLZ_BLOCK_SIZE);
    if (!page)
        abort();
    memcpy(page, data + 1, size - 1);
    if (size > 1 && (data[0] & 1))
        for (k = (unsigned int)size - 1U; k < SEQLZ_BLOCK_SIZE; k++)
            page[k] = page[k - (size - 1)];

    roundtrip(page);
    free(page);
    return 0;
}
