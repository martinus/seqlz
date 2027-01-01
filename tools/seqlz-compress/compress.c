// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * compress <page>...: each 4 KiB page as seqlz_compress() writes it, to <page>.seqlz, decoded again and
 * compared before it is written.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "seqlz.h"

int main(int argc, char** argv) {
    static unsigned char page[SEQLZ_BLOCK_SIZE], dst[SEQLZ_COMPRESS_BOUND], out[SEQLZ_BLOCK_SIZE];
    static _Alignas(8) unsigned char scratch[SEQLZ_MEM_DECOMPRESS];
    static struct seqlz_state st;
    int i;

    for (i = 1; i < argc; i++) {
        FILE* f = fopen(argv[i], "rb");
        char name[4096];
        unsigned int n;

        if (!f || fread(page, 1, SEQLZ_BLOCK_SIZE, f) != SEQLZ_BLOCK_SIZE) {
            fprintf(stderr, "%s: not a page\n", argv[i]);
            return 1;
        }
        fclose(f);
        n = seqlz_compress(page, dst, &st);
        if (seqlz_decompress(dst, n, out, scratch) || memcmp(out, page, SEQLZ_BLOCK_SIZE)) {
            fprintf(stderr, "%s: the roundtrip failed\n", argv[i]);
            return 1;
        }
        snprintf(name, sizeof name, "%s.seqlz", argv[i]);
        f = fopen(name, "wb");
        if (!f || fwrite(dst, 1, n, f) != n || fclose(f)) {
            perror(name);
            return 1;
        }
        printf("%s: %u bytes\n", name, n);
    }
    return 0;
}
