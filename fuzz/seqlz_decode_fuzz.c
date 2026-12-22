// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * seqlz_decompress() on any input, with and without the scratch for coded literals. It must never read
 * outside the input, never write outside the page and the scratch, and return. The input, the page and
 * the scratch each get an allocation of exactly their size, so that ASan sees a byte too far, also when
 * AFL++ hands in a larger buffer.
 *
 * Without a scratch only pages with raw literals are valid, and those decode the same with one: a page
 * that decodes without the scratch and not with it, or to other bytes, is a bug as well.
 *
 * What the scratch held before, the literals of an earlier page, may not get into the page, also not
 * where the input is not valid: decoded once more with another scratch, the page has the same bytes.
 */
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "seqlz.h"
#include "unwritten.h"

static int set_up;
static unsigned char *with, *without, *again, *scratch;

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    unsigned char* src;
    int r_with, r_without;

    /* zram never stores more than a page; twice that covers lengths the decoder has to reject */
    if (size > 2U * SEQLZ_BLOCK_SIZE)
        return 0;
    if (!set_up) {
        set_up = 1;
        with = malloc(SEQLZ_BLOCK_SIZE);
        without = malloc(SEQLZ_BLOCK_SIZE);
        again = malloc(SEQLZ_BLOCK_SIZE);
        scratch = malloc(SEQLZ_MEM_DECOMPRESS);
        if (!with || !without || !again || !scratch)
            abort();
    }
    src = malloc(size ? size : 1);
    if (!src)
        abort();
    memcpy(src, data, size);
    /* the same bytes before every input, so that a decoder that reads what it did not write behaves
     * the same when the input is run again */
    memset(with, 0xa5, SEQLZ_BLOCK_SIZE);
    memset(without, 0x5a, SEQLZ_BLOCK_SIZE);
    memset(scratch, 0x3c, SEQLZ_MEM_DECOMPRESS);
    unwritten(with, SEQLZ_BLOCK_SIZE);
    unwritten(without, SEQLZ_BLOCK_SIZE);
    unwritten(scratch, SEQLZ_MEM_DECOMPRESS);

    r_with = seqlz_decompress(src, (unsigned int)size, with, scratch);
    r_without = seqlz_decompress(src, (unsigned int)size, without, NULL);
    if (r_with != 0 && r_with != -EINVAL)
        abort();
    if (r_without == 0 && (r_with != 0 || memcmp(with, without, SEQLZ_BLOCK_SIZE) != 0))
        abort();
#ifndef UNWRITTEN_MSAN /* after an error, bytes of the page are not written, and MSan reports the compare */
    if (size > 1 && src[1] & SEQLZ_LIT_CODED >> 8) { /* only coded literals use the scratch */
        memset(again, 0xa5, SEQLZ_BLOCK_SIZE);
        memset(scratch, 0xc3, SEQLZ_MEM_DECOMPRESS);
        if (seqlz_decompress(src, (unsigned int)size, again, scratch) != r_with || memcmp(with, again, SEQLZ_BLOCK_SIZE) != 0)
            abort();
    }
#endif
    free(src);
    return 0;
}
