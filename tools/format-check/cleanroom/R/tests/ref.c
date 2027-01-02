/*
 * A reference decoder for the tests: seqlz.rst followed line by line, one bit
 * at a time, every read checked. It shares no code and no generated table with
 * cr_decode.c.
 */
#include "ref.h"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>

struct code tok_code[3073];
struct code val_code[26];
struct code lit_code[8][256];

struct table {
    unsigned count[16], first[16];
    int sym[16][3073]; /* by length, then number - first */
};

static struct table tok_tab, val_tab, lit_tab[8];

static void build(struct table *t, struct code *c, const unsigned char *lengths, int symbols)
{
    unsigned used[16] = {0};

    for (int s = 0; s < symbols; s++)
        t->count[lengths[s]]++;
    t->count[0] = 0;
    t->first[1] = 0;
    for (int l = 2; l < 16; l++)
        t->first[l] = (t->first[l - 1] + t->count[l - 1]) * 2;
    for (int s = 0; s < symbols; s++) {
        unsigned l = lengths[s];

        if (!l)
            continue;
        c[s].len = l;
        c[s].bits = t->first[l] + used[l];
        t->sym[l][used[l]++] = s;
    }
}

static void load(const char *name, unsigned char *data, size_t size)
{
    FILE *f = fopen(name, "rb");

    if (!f || fread(data, 1, size, f) != size) {
        fprintf(stderr, "cannot read %s (run from the top directory)\n", name);
        exit(1);
    }
    fclose(f);
}

void ref_init(void)
{
    static int done;
    unsigned char tok[3073], val[26], lit[2048];

    if (done)
        return;
    load("tables/TOK.bin", tok, sizeof tok);
    load("tables/VAL.bin", val, sizeof val);
    load("tables/LIT.bin", lit, sizeof lit);
    build(&tok_tab, tok_code, tok, 3073);
    build(&val_tab, val_code, val, 26);
    for (int k = 0; k < 8; k++)
        build(&lit_tab[k], lit_code[k], lit + 256 * k, 256);
    done = 1;
}

struct str {
    const unsigned char *data;
    size_t size, i; /* i: the next bit */
};

static jmp_buf invalid;

static void fail(void)
{
    longjmp(invalid, 1);
}

static unsigned bit(struct str *s)
{
    if (s->i / 8 >= s->size)
        fail();
    unsigned b = s->data[s->i / 8] >> (7 - s->i % 8) & 1;

    s->i++;
    return b;
}

static unsigned rd(struct str *s, unsigned n)
{
    unsigned v = 0;

    while (n--)
        v = v * 2 + bit(s);
    return v;
}

static int symbol(struct str *s, const struct table *t)
{
    unsigned v = 0;

    for (int l = 1; l < 16; l++) {
        v = v * 2 + bit(s);
        if (v >= t->first[l] && v - t->first[l] < t->count[l])
            return t->sym[l][v - t->first[l]];
    }
    fail();
    return 0;
}

static unsigned value(struct str *s)
{
    int sym = symbol(s, &val_tab);

    if (sym < 16)
        return (unsigned)sym;
    return (1u << (sym - 12)) + rd(s, (unsigned)sym - 12);
}

/* At the end of a bit string: fewer than 8 bits left, all 0. */
static void end(struct str *s)
{
    if (s->size * 8 - s->i >= 8)
        fail();
    while (s->i < s->size * 8)
        if (bit(s))
            fail();
}

static void run(const unsigned char *src, size_t len, unsigned char *out, unsigned int p)
{
    static unsigned char lits[16384];
    size_t block = (size_t)1 << p, n, used = 0, o = 0, last = 1, b_at;
    unsigned e = 0;

    if (len < 2)
        fail();
    unsigned h = src[0] + 256u * src[1];

    n = h & 0x7fff;
    if (n > block)
        fail();
    if (!(h & 0x8000)) {
        if (2 + n > len)
            fail();
        for (size_t i = 0; i < n; i++)
            lits[i] = src[2 + i];
        b_at = 2 + n;
    } else {
        if (len < 17 || src[2] > 15)
            fail();
        unsigned k = src[2] & 7;
        size_t m = ((n + 7) / 8 * 10 + 7) / 8, w = 0, s[8], sum = 0, start;

        e = src[2] >> 3;
        while (!((1ul << w) > m))
            w++;
        for (size_t j = 0; j < 8; j++) {
            s[j] = 0;
            for (size_t i = 0; i < w; i++)
                s[j] += (size_t)(src[3 + (j * w + i) / 8] >> ((j * w + i) % 8) & 1) << i;
            sum += s[j];
        }
        if (3 + w + sum > len)
            fail();
        start = 3 + w;
        for (size_t j = 0; j < 8; j++) {
            struct str st = {src + start, s[j], 0};

            if (j < n) {
                for (size_t i = j; i < n; i += 8)
                    lits[i] = (unsigned char)symbol(&st, &lit_tab[k]);
                end(&st);
            } else if (s[j]) {
                fail();
            }
            start += s[j];
        }
        b_at = start;
    }

    struct str b = {src + b_at, len - b_at, 0};

    for (;;) {
        int final = n - used == block - o;
        size_t ll, ml = 0, off = 0, q = o;
        unsigned mlf = 0;

        if (final) {
            ll = n - used;
        } else {
            unsigned token = (unsigned)symbol(&b, &tok_tab);

            if (token == 3072) {
                token = rd(&b, 12);
                if (token >= 3072)
                    fail();
            }
            ll = token & 15;
            mlf = token >> 4 & 31;
            unsigned c = token >> 9;
            unsigned bits[6] = {0, 1, 8, p, 5, 8};
            unsigned times[6] = {0, 2, 1, 1, 8, 8};
            size_t x = rd(&b, bits[c]);

            off = c == 0 ? last : x * times[c];
            if (ll == 15)
                ll = 15 + value(&b);
            if (ll > n - used || ll > block - o)
                fail();
        }
        size_t x = last % 8 == 0 ? last : 8;

        for (size_t i = 0; i < ll; i++, o++) {
            if (!e || (q < 8 && o < q + 16))
                out[o] = lits[used + i];
            else
                out[o] = lits[used + i] ^ out[o - x];
        }
        used += ll;
        if (final)
            break;
        ml = mlf + 4;
        if (mlf == 31)
            ml = 35 + value(&b);
        last = off;
        if (off == 0 || off > o || ml > block - o)
            fail();
        for (size_t i = 0; i < ml; i++, o++)
            out[o] = out[o - off];
    }
    end(&b);
}

int ref_decode(const unsigned char *src, size_t len, unsigned char *out, unsigned int p)
{
    ref_init();
    if (setjmp(invalid))
        return -1;
    run(src, len, out, p);
    return 0;
}
