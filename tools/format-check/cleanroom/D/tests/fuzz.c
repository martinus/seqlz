/* libFuzzer: cr_decode() and ref_decode() have to agree on any input. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../src/cr_decode.h"
#include "ref.h"

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t len)
{
    static int ready;
    if (!ready)
        ref_init(), ready = 1;
    for (unsigned p = 12; p <= 14; p += 2) {
        size_t size = (size_t)1 << p;
        unsigned char *a = malloc(size), *b = malloc(size);
        int r = cr_decode(d, len, a, p);
        if (r != ref_decode(d, len, b, p) || (r == 0 && memcmp(a, b, size)))
            abort();
        free(a);
        free(b);
    }
    return 0;
}
