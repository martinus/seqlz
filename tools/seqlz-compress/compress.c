// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * compress <page>...: each 4 KiB page as seqlz_compress_block() writes it at each level, to <page>.1,
 * <page>.2 and <page>.3, each decoded again and compared before it is written.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "seqlz.h"

int main(int argc, char** argv) {
    static unsigned char page[SEQLZ_BLOCK_SIZE], dst[2 * SEQLZ_BLOCK_SIZE], out[SEQLZ_BLOCK_SIZE];
    static _Alignas(8) unsigned char scratch[SEQLZ_MEM_DECOMPRESS];
    static struct seqlz_state st;
    int i;
    unsigned int level;

    for (i = 1; i < argc; i++) {
        FILE* f = fopen(argv[i], "rb");

        if (!f || fread(page, 1, SEQLZ_BLOCK_SIZE, f) != SEQLZ_BLOCK_SIZE) {
            fprintf(stderr, "%s: not a page\n", argv[i]);
            return 1;
        }
        fclose(f);
        for (level = 1; level <= SEQLZ_LEVEL_MAX; level++) {
            unsigned int n = seqlz_compress_block(&st, page, dst, sizeof dst, level);
            char name[4096];

            if (!n || seqlz_decompress(dst, n, out, scratch) || memcmp(out, page, SEQLZ_BLOCK_SIZE)) {
                fprintf(stderr, "%s: the roundtrip failed\n", argv[i]);
                return 1;
            }
            snprintf(name, sizeof name, "%s.%u", argv[i], level);
            f = fopen(name, "wb");
            if (!f || fwrite(dst, 1, n, f) != n || fclose(f)) {
                perror(name);
                return 1;
            }
            printf("%s: %u bytes\n", name, n);
        }
    }
    return 0;
}
