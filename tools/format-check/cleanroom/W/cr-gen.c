/* cr-gen <p> <seed> <count> <dir>: writes count blocks from random choice bytes to dir, which has to be
 * there already, as <k>.z and <k>.block with k from 0, and prints how often each item of FEATURES.md
 * occurred. Every block is decoded again with cr_check() before it is written, and the items are counted
 * there, from the compressed bytes. */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cr_check.h"
#include "cr_write.h"

/* splitmix64 */
static uint64_t rng;
static uint64_t rnd(void)
{
    uint64_t z = rng += 0x9e3779b97f4a7c15u;

    z = (z ^ z >> 30) * 0xbf58476d1ce4e5b9u;
    z = (z ^ z >> 27) * 0x94d049bb133111ebu;
    return z ^ z >> 31;
}

static struct cr_stats st;

static int save(const char *dir, unsigned long k, const char *ext, const unsigned char *p, size_t n)
{
    char name[4096];
    FILE *f;
    int ok;

    if ((size_t)snprintf(name, sizeof name, "%s/%lu.%s", dir, k, ext) >= sizeof name) {
        fprintf(stderr, "cr-gen: the name of the directory is too long\n");
        return 0;
    }
    f = fopen(name, "wb");
    if (!f) {
        perror(name);
        return 0;
    }
    ok = fwrite(p, 1, n, f) == n;
    if (fclose(f) != 0 || !ok) {
        perror(name);
        return 0;
    }
    return 1;
}

static void print_set(const char *text, unsigned set, unsigned of)
{
    unsigned i, n = 0;

    for (i = 0; i < sizeof st.set[set]; i++)
        n += st.set[set][i];
    printf("%-60s %6u of %6u\n", text, n, of);
}

static void print_stats(unsigned p)
{
    static const struct {
        const char *id, *text;
        unsigned lo, n12, n14;
    } items[] = {
#define X(id, lo, n12, n14, text) {#id, text, lo, n12, n14},
        CR_ITEMS(X)
#undef X
    };
    unsigned size = 1u << p, i, j, n, missing = 0;

    printf("%-6s %-54s %12s %9s\n", "item", "", "times", "blocks");
    for (i = 0; i < CR_N_ITEMS; i++) {
        n = p == 12 ? items[i].n12 : items[i].n14;
        for (j = 0; j < n; j++) {
            char id[16], text[80];

            snprintf(id, sizeof id, n > 1 ? "%s.%u" : "%s", items[i].id, items[i].lo + j);
            snprintf(text, sizeof text, n > 1 ? "%s: %u" : "%s", items[i].text, items[i].lo + j);
            printf("%-6s %-54s %12" PRIu64 " %9" PRIu64 "\n", id, text, st.times[i][j],
                   st.blocks[i][j]);
            missing += st.times[i][j] == 0;
        }
    }
    printf("items that did not occur: %u\n\ndifferent values that occurred, of those that can:\n", missing);
    print_set("R1  tokens sent with their code", CR_SET_PLAIN, 576);
    print_set("R2  tokens sent escaped", CR_SET_ESCAPED, 3072);
    print_set("R3  coded literals, table and byte", CR_SET_LITERAL, 2048);
    print_set("R4  n", CR_SET_N, size - 3);
    print_set("R5  ll before a match", CR_SET_LL, size - 3);
    print_set("R6  ml", CR_SET_ML, size - 4);
    print_set("R7  size of a stream that has literals", CR_SET_SIZE, size / 8 * 10 / 8);
    print_set("R8  offsets with class 0", CR_SET_OFFSET, size - 8);
    print_set("R9  offsets with class 1", CR_SET_OFFSET + 1, 1);
    print_set("R10 offsets with class 2", CR_SET_OFFSET + 2, 255);
    print_set("R11 offsets with class 3", CR_SET_OFFSET + 3, size - 4);
    print_set("R12 offsets with class 4", CR_SET_OFFSET + 4, 31);
    print_set("R13 offsets with class 5", CR_SET_OFFSET + 5, 255);
}

static int number(const char *s, unsigned long long *v)
{
    char *end;

    if (*s < '0' || *s > '9')
        return 0;
    *v = strtoull(s, &end, 10);
    return *end == 0;
}

int main(int argc, char **argv)
{
    static unsigned char choices[1 << 16], z[1 << 15], block[1 << 14], again[1 << 14];
    unsigned long long p, seed, count, k;

    if (argc != 5 || !number(argv[1], &p) || (p != 12 && p != 14) || !number(argv[2], &seed) ||
        !number(argv[3], &count)) {
        fprintf(stderr, "usage: cr-gen <p: 12 or 14> <seed> <count> <dir>\n");
        return 2;
    }
    for (k = 0; k < count; k++) {
        size_t n, i, len;
        const char *err;

        rng = seed;
        rng = rnd() + k; /* so that block k is the same for any count */
        /* Mostly enough bytes for any block, sometimes few, as after the end all choices are 0. */
        i = (size_t)(rnd() % 8);
        n = i == 0 ? (size_t)(rnd() % 64) : i == 1 ? (size_t)(rnd() % 4096) : sizeof choices;
        for (i = 0; i < n; i += 8) {
            uint64_t v = rnd();
            unsigned j;

            for (j = 0; j < 8; j++) /* the same on any machine */
                choices[i + j] = (unsigned char)(v >> 8 * j);
        }
        len = cr_write(choices, n, z, (size_t)2 << p, block, (unsigned)p);
        st.block = k + 1;
        err = len ? cr_check(z, len, again, (unsigned)p, &st, NULL) : "cr_write returned 0";
        if (!err && memcmp(block, again, (size_t)1 << p))
            err = "decodes to something else";
        if (err) {
            fprintf(stderr, "cr-gen: block %llu: %s\n", k, err);
            return 1;
        }
        if (!save(argv[4], (unsigned long)k, "z", z, len) ||
            !save(argv[4], (unsigned long)k, "block", block, (size_t)1 << p))
            return 1;
    }
    printf("%llu blocks, p = %llu, seed %llu\n", count, p, seed);
    print_stats((unsigned)p);
    return 0;
}
