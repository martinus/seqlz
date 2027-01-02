// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * seqlz-all-decoders [-w <count>] <pages>...: step 4 of docs/format-check.md, every decoder of fuzz/decoders.h
 * on the same blocks. Each 4 KiB page of each file is compressed, and every decoder must decode
 * the block to the page. Then the damaged blocks, on which the decoders must agree: of one block in 10
 * every cut, every length from 0 to len - 1, of one in 100 every single bit flipped, and of each one
 * random damage of 1 to 8 bytes. A difference prints the file, the page and the damage, never
 * the page's bytes: pages from memory hold keys and passwords. With -w also count blocks of 4 KiB and count of 16
 * KiB that the clean-room writer W makes from random choices, with the same damage; seqlz_compress() writes
 * no blocks of 16 KiB. Exits 1 on a difference.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cr_write.h"
#include "decoders.h"

#define CUT_EVERY 10U
#define FLIP_EVERY 100U

static uint64_t rng = 0x9e3779b97f4a7c15ULL;
static unsigned long long blocks, decoded, differences;

static uint64_t next(void) {
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return rng;
}

/* decoders_agree_on() on len bytes of block, counted, and where it fails, which page and damage */
static void check(unsigned int p,
                  const unsigned char* block,
                  size_t len,
                  const unsigned char* page,
                  const char* file,
                  unsigned long page_no,
                  const char* damage,
                  size_t at) {
    decoded++;
    if (!decoders_agree_on(block, len, page, p)) {
        differences++;
        fprintf(stderr, "  %s page %lu: %s %zu\n", file, page_no, damage, at);
    }
}

/* a valid block and the page it decodes to, then the block damaged */
static void check_block(unsigned int p,
                        const unsigned char* block,
                        size_t len,
                        const unsigned char* page,
                        const char* file,
                        unsigned long page_no) {
    static unsigned char damaged[2U << SEQLZ_MAX_BLOCK_BITS];
    unsigned int bit;
    size_t at, k;

    blocks++;
    check(p, block, len, page, file, page_no, "as written, length", len);
    if (blocks % CUT_EVERY == 0)
        for (at = 0; at < len; at++)
            check(p, block, at, NULL, file, page_no, "cut to", at);
    if (blocks % FLIP_EVERY == 0)
        for (at = 0; at < len; at++)
            for (bit = 0; bit < 8; bit++) {
                memcpy(damaged, block, len);
                damaged[at] ^= (unsigned char)(1U << bit);
                check(p, damaged, len, NULL, file, page_no, "bit flipped in byte", at);
            }
    memcpy(damaged, block, len);
    for (k = 1 + next() % 8; k > 0; k--)
        damaged[next() % len] = (unsigned char)next();
    check(p, damaged, len, NULL, file, page_no, "random damage, seed state", (size_t)rng);
}

/* count blocks of 2^p bytes that W makes from up to 256 random choices */
static void check_written(unsigned int p, unsigned long count) {
    static unsigned char page[1U << SEQLZ_MAX_BLOCK_BITS], dst[2U << SEQLZ_MAX_BLOCK_BITS];
    unsigned char choices[256];
    unsigned long k;
    size_t n, i;

    for (k = 0; k < count; k++) {
        n = next() % (sizeof choices + 1);
        for (i = 0; i < n; i++)
            choices[i] = (unsigned char)(next() >> 8);
        check_block(p, dst, cr_write(choices, n, dst, (size_t)2 << p, page, p), page, "writer W", k);
    }
    printf("writer W: %lu blocks of %u bytes\n", count, 1U << p);
}

int main(int argc, char** argv) {
    static struct seqlz_state st;
    static unsigned char page[SEQLZ_BLOCK_SIZE], dst[SEQLZ_COMPRESS_BOUND];
    int a = 1;

    decoders_init();
    if (argc > 2 && strcmp(argv[1], "-w") == 0) {
        check_written(SEQLZ_BLOCK_BITS, strtoul(argv[2], NULL, 10));
        check_written(SEQLZ_MAX_BLOCK_BITS, strtoul(argv[2], NULL, 10));
        a = 3;
    } else if (argc < 2) {
        fprintf(stderr, "usage: seqlz-all-decoders [-w <count>] <pages>...\n");
        return 2;
    }
    for (; a < argc; a++) {
        FILE* f = fopen(argv[a], "rb");
        unsigned long page_no;

        if (!f) {
            perror(argv[a]);
            return 2;
        }
        for (page_no = 0; fread(page, 1, sizeof page, f) == sizeof page; page_no++)
            check_block(SEQLZ_BLOCK_BITS, dst, seqlz_compress(page, dst, &st), page, argv[a], page_no);
        fclose(f);
        printf("%s: %lu pages\n", argv[a], page_no);
    }
    printf("%llu blocks, %llu decoded by every decoder, %llu differences\n", blocks, decoded, differences);
    return differences ? 1 : 0;
}
