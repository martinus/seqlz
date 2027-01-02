/* cr-test [rounds [seed]]: tests of cr_write() and of the decoder cr-gen checks with. Run it in this
 * directory, it reads tables/. Different seeds can run at the same time. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cr_check.h"
#include "cr_tables.h"
#include "cr_write.h"

#define CHECK(c) ((c) ? (void)0 : (printf("cr-test.c:%d: failed: %s\n", __LINE__, #c), exit(1)))

static unsigned char z[1 << 15], z2[1 << 15], block[1 << 14], block2[1 << 14], choices[1 << 17];
static struct cr_parse parse;

static uint64_t rng = 1;
static unsigned rnd(void)
{
    rng = rng * 6364136223846793005u + 1442695040888963407u;
    return (unsigned)(rng >> 33);
}

static void table_file(const char *name, const unsigned char *t, size_t n)
{
    static unsigned char buf[4096];
    FILE *f = fopen(name, "rb");

    CHECK(f);
    CHECK(fread(buf, 1, sizeof buf, f) == n);
    CHECK(memcmp(buf, t, n) == 0);
    fclose(f);
}

static size_t write_valid(size_t n, unsigned p)
{
    size_t len = cr_write(choices, n, z, (size_t)2 << p, block, p);

    CHECK(len >= 2);
    CHECK(cr_check(z, len, block2, p, NULL, &parse) == NULL);
    CHECK(memcmp(block, block2, (size_t)1 << p) == 0);
    return len;
}

/* The choice bytes, as FEATURES.md describes them, for the block in parse, with the style FIELDS only.
 * So a block for which cr_write() makes the same again is one that it can reach. */
static size_t n_inv;
static void give(unsigned v)
{
    CHECK(v < 256 && n_inv < sizeof choices);
    choices[n_inv++] = (unsigned char)v;
}

static void give_pick(unsigned v, unsigned k)
{
    CHECK(v < k);
    if (k > 256)
        give(v >> 8);
    if (k > 1)
        give(v & 255);
}

static void give_length(unsigned v, unsigned lo, unsigned max, unsigned top)
{
    unsigned b = 4, hi;

    give_pick((v < top ? v : top) - lo, (max < top ? max : top) - lo + 1);
    if (v < top)
        return;
    v -= top;
    max -= top;
    if (max < 16) {
        give_pick(v, max + 1);
        return;
    }
    if (v < 16) {
        give(v);
        return;
    }
    while (v >> (b + 1))
        b++;
    give(b + 12);
    give(2);
    hi = (2u << b) - 1 < max ? (2u << b) - 1 : max;
    give_pick(v - (1u << b), hi - (1u << b) + 1);
}

static void give_literals(const unsigned char *s, unsigned n)
{
    if (n)
        give(1);
    while (n--)
        give(*s++);
}

static size_t invert(unsigned p)
{
    static const unsigned scale[6] = {0, 2, 1, 1, 8, 8};
    const unsigned most[6] = {0, 1, 255, (1u << p) - 1, 31, 255};
    unsigned pos = 0, used = 0, size = 1u << p, i, k;

    n_inv = 0;
    give(parse.coded);
    if (parse.coded) {
        give(parse.table);
        give(parse.e);
    }
    give(0); /* FIELDS */
    for (i = 0; i < parse.nseqs; i++) {
        const struct cr_seq *s = &parse.seq[i];
        unsigned room = size - pos, ll = s->ll, ml = s->ml, idx = 0, can = 1, max, token;

        give(1);
        give_length(ll, pos == 0, room - 4, 15);
        give_length(ml - 4, 0, room - ll - 4, 31);
        if (room - ll - ml >= 1 && room - ll - ml <= 3)
            give(0);
        give_literals(parse.stored + used, ll);
        used += ll;
        pos += ll;
        for (k = 1; k < 6; k++)
            if (scale[k] <= pos) {
                if (k == s->class)
                    idx = can;
                can++;
            }
        give_pick(idx, can);
        if (s->class) {
            max = pos / scale[s->class];
            if (max > most[s->class])
                max = most[s->class];
            if (max > 1) {
                give(5);
                give_pick(s->x - 1, max);
            }
        }
        token = (ll < 15 ? ll : 15) | (ml < 35 ? ml - 4 : 31) << 4 | s->class << 9;
        if (CR_TOK[token])
            give(s->escaped);
        pos += ml;
    }
    if (size - pos >= 4)
        give(0);
    give_literals(parse.stored + used, size - pos);
    return n_inv;
}

static void random_choices(size_t n)
{
    size_t i;

    for (i = 0; i < n; i++)
        choices[i] = (unsigned char)rnd();
}

static void invalid(const char *why, const unsigned char *src, size_t len)
{
    const char *e = cr_check(src, len, block2, 12, NULL, NULL);

    if (!e || strcmp(e, why)) {
        printf("expected '%s', got '%s'\n", why, e ? e : "valid");
        exit(1);
    }
}

int main(int argc, char **argv)
{
    static const unsigned char ex12[] = {0x02, 0, 0x61, 0x62, 0x33, 0xf2, 0xfe, 0xfb, 0x60};
    static const unsigned char ex14[] = {0x02, 0, 0x61, 0x62, 0x33, 0xf2, 0xff, 0xff, 0x6c};
    unsigned long rounds = argc > 1 ? strtoul(argv[1], NULL, 10) : 20000, k;
    unsigned long valid = 0;
    unsigned p, i;

    if (argc > 2)
        rng = strtoul(argv[2], NULL, 10);

    table_file("tables/TOK.bin", CR_TOK, sizeof CR_TOK);
    table_file("tables/VAL.bin", CR_VAL, sizeof CR_VAL);
    table_file("tables/LIT.bin", CR_LIT, sizeof CR_LIT);

    /* The examples of format.md: the decoder reads them, and the writer makes them byte for byte. */
    for (p = 12; p <= 14; p += 2) {
        const unsigned char *ex = p == 12 ? ex12 : ex14;

        CHECK(cr_check(ex, 9, block2, p, NULL, &parse) == NULL);
        for (i = 0; i < 1u << p; i++)
            CHECK(block2[i] == "ab"[i % 2]);
        CHECK(write_valid(invert(p), p) == 9 && memcmp(z, ex, 9) == 0);
    }

    /* The decoder sees what is wrong. */
    memcpy(z2, ex12, 9);
    invalid("len < 2", z2, 1);
    invalid("raw literals past the end", z2, 3);
    invalid("too many literals", z2, 8); /* the zeros past the end are more tokens */
    z2[9] = 0;
    invalid("8 or more bits left", z2, 10);
    z2[8] |= 1;
    invalid("bits left that are not 0", z2, 9);
    z2[8] = 0x60, z2[1] = 0x10, z2[0] = 1;
    invalid("n > BLOCK", z2, 9);
    z2[0] = 2, z2[1] = 0x80;
    invalid("coded literals and len < 17", z2, 9);
    memset(z2, 0, 32);
    z2[0] = 2, z2[1] = 0x80, z2[2] = 16;
    invalid("t > 15", z2, 20);

    /* All choices of up to 2 bytes, and none. */
    for (p = 12; p <= 14; p += 2) {
        CHECK(cr_write(NULL, 0, z, 2u << p, block, p));
        for (i = 0; i < 65536; i++) {
            choices[0] = (unsigned char)(i >> 8);
            choices[1] = (unsigned char)i;
            write_valid(2, p);
        }
    }
    CHECK(cr_write(NULL, 0, z, sizeof z, block, 13) == 0);

    for (k = 0; k < rounds; k++) {
        size_t n = k % 4 == 0 ? rnd() % 100 : k % 4 == 1 ? rnd() % 5000 : 65536, len, len2;

        p = k & 4 ? 14 : 12;
        random_choices(n);
        len = write_valid(n, p);

        /* cap: exactly enough, and one too few */
        memset(z2, 0xa5, sizeof z2);
        CHECK(cr_write(choices, n, z2, len - 1, block2, p) == 0);
        for (i = 0; i < sizeof z2; i++)
            CHECK(z2[i] == 0xa5);
        CHECK(cr_write(choices, n, z2, len, block2, p) == len && memcmp(z, z2, len) == 0);
        for (i = (unsigned)len; i < sizeof z2; i++)
            CHECK(z2[i] == 0xa5);

        /* one byte less or one zero byte more is never valid */
        memcpy(z2, z, len);
        z2[len] = 0;
        CHECK(cr_check(z2, len - 1, block2, p, NULL, NULL));
        CHECK(cr_check(z2, len + 1, block2, p, NULL, NULL));

        /* the same block with the style FIELDS */
        memcpy(z2, z, len);
        len2 = write_valid(invert(p), p);
        CHECK(len2 == len && memcmp(z, z2, len) == 0);

        /* Damage it. What is still valid is a block the writer did not choose, and it can reach it. */
        for (i = 0; i < 8; i++) {
            size_t at = rnd() % 2 ? rnd() % len : rnd() % (len < 32 ? len : 32);

            z2[at] ^= (unsigned char)(1u << rnd() % 8);
            if (!cr_check(z2, len, block2, p, NULL, &parse)) {
                valid++;
                len2 = write_valid(invert(p), p);
                CHECK(len2 == len && memcmp(z, z2, len) == 0);
            }
        }
    }
    printf("ok: %lu random blocks, %lu damaged ones that were still valid\n", rounds, valid);
    return 0;
}
