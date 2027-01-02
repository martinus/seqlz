/*
 * libFuzzer target: cr_decode() against the reference decoder. The first input
 * byte chooses the block size, the rest is the block.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../cr_decode.h"
#include "ref.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static unsigned char expect[16384];

    if (!size)
        return 0;
    unsigned p = data[0] & 1 ? 14 : 12;
    unsigned char *out = malloc((size_t)1 << p);

    if (!out)
        abort();
    int r = cr_decode(data + 1, size - 1, out, p);

    if (r != ref_decode(data + 1, size - 1, expect, p))
        abort();
    if (!r && memcmp(out, expect, (size_t)1 << p))
        abort();
    free(out);
    return 0;
}
