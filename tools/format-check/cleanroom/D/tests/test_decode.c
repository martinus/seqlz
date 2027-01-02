/* Tests of cr_decode, from format.md: its example, and blocks made by hand for its rules.
 * The blocks are built with a small encoder here that writes exactly the fields one asks for,
 * also invalid ones; the expected output of valid blocks is written down by hand where it is short
 * to say, and else computed by `simulate`, a second, plain reading of "Decoding". */
#include "../src/cr_decode.h"
#include "../src/cr_tables.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BLOCK 4096

static int failures, checks;

#define CHECK(cond, ...)                                                                           \
    do {                                                                                           \
        checks++;                                                                                  \
        if (!(cond)) {                                                                             \
            failures++;                                                                            \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                            \
            printf(__VA_ARGS__);                                                                   \
            printf("\n");                                                                          \
        }                                                                                          \
    } while (0)

/* Decodes a copy of the block in a buffer of exactly len bytes, so ASan sees every overread. */
static int decode(const unsigned char *blk, size_t len, unsigned char *out)
{
    unsigned char *copy = malloc(len ? len : 1);
    memcpy(copy, blk, len);
    int r = cr_decode(copy, len, out);
    free(copy);
    return r;
}

static void expect_valid(const char *what, const unsigned char *blk, size_t len,
                         const unsigned char *want)
{
    unsigned char out[BLOCK];
    int r = decode(blk, len, out);
    CHECK(r == 0, "%s: expected valid, got %d", what, r);
    if (r == 0 && want)
        CHECK(memcmp(out, want, BLOCK) == 0, "%s: wrong output", what);
}

static void expect_invalid(const char *what, const unsigned char *blk, size_t len)
{
    unsigned char out[BLOCK];
    int r = decode(blk, len, out);
    CHECK(r == -1, "%s: expected invalid, got %d", what, r);
}

/* ---- bit writer, most significant bit first ------------------------------------------------- */

typedef struct {
    unsigned char b[16384];
    size_t n; /* bits */
} bw;

static void put(bw *w, unsigned v, unsigned k)
{
    for (unsigned i = k; i-- > 0;) {
        if (w->n % 8 == 0)
            w->b[w->n / 8] = 0;
        if ((v >> i) & 1)
            w->b[w->n / 8] |= (unsigned char)(0x80 >> (w->n % 8));
        w->n++;
    }
}

static void put_str(bw *w, const char *bits)
{
    for (; *bits; bits++)
        if (*bits == '0' || *bits == '1')
            put(w, (unsigned)(*bits - '0'), 1);
}

static size_t bytes(const bw *w) { return (w->n + 7) / 8; }

/* ---- canonical codes, format.md "Prefix codes" --------------------------------------------- */

typedef struct {
    unsigned code[3073];
    unsigned char len[3073];
} codes;

static void make_codes(const unsigned char *lens, unsigned nsym, codes *c)
{
    unsigned count[32] = {0}, first[32] = {0};
    for (unsigned i = 0; i < nsym; i++)
        count[lens[i]]++;
    count[0] = 0;
    for (unsigned l = 2; l < 32; l++)
        first[l] = (first[l - 1] + count[l - 1]) * 2;
    for (unsigned i = 0; i < nsym; i++) {
        c->len[i] = lens[i];
        c->code[i] = lens[i] ? first[lens[i]]++ : 0;
    }
}

static codes C_TOK, C_VAL, C_LIT[8];

static void put_sym(bw *w, const codes *c, unsigned s)
{
    if (!c->len[s]) {
        printf("test bug: symbol %u has no code\n", s);
        exit(2);
    }
    put(w, c->code[s], c->len[s]);
}

static void put_value(bw *w, const codes *c, unsigned v)
{
    if (v < 16) {
        put_sym(w, c, v);
        return;
    }
    unsigned b = 0;
    while ((2u << b) <= v)
        b++;
    put_sym(w, c, b + 12);
    put(w, v - (1u << b), b);
}

/* ---- sequences ------------------------------------------------------------------------------ */

typedef struct {
    unsigned ll, ml, off, cls;
    int esc;      /* send the token escaped */
    int raw_off;  /* if set: offset bits are `off` as they are, not off divided by the class */
} seq;

static void put_seq(bw *w, const seq *s)
{
    unsigned llf = s->ll < 15 ? s->ll : 15, mlf = s->ml - 4 < 31 ? s->ml - 4 : 31;
    unsigned token = llf | (mlf << 4) | (s->cls << 9);
    if (s->esc || !C_TOK.len[token]) {
        put_sym(w, &C_TOK, 3072);
        put(w, token, 12);
    } else {
        put_sym(w, &C_TOK, token);
    }
    unsigned div = s->raw_off ? 1 : (s->cls == 1 ? 2 : s->cls >= 4 ? 8 : 1);
    static const unsigned nbits[6] = {0, 1, 8, 12, 5, 8};
    put(w, s->off / div, nbits[s->cls]);
    if (s->ll >= 15)
        put_value(w, &C_VAL, s->ll - 15);
    if (s->ml - 4 >= 31)
        put_value(w, &C_VAL, s->ml - 35);
}

/* The output of a valid block, as "Decoding" and "Literals as deltas" say. stored[] are the n
 * literals as stored (with e = 1: as deltas). Returns -1 if the sequences are not valid. */
static int simulate(const seq *s, int nseq, const unsigned char *stored, unsigned n, int e,
                    unsigned char *out)
{
    unsigned used = 0, o = 0, last = 1;
    for (int i = 0;; i++) {
        unsigned ll = i < nseq ? s[i].ll : n - used;
        if (ll > n - used || ll > BLOCK - o)
            return -1;
        unsigned x = last % 8 == 0 ? last : 8, as_is = e ? (o < 8 ? o + 16 : 0) : BLOCK;
        for (unsigned k = 0; k < ll; k++, o++, used++)
            out[o] = (unsigned char)(stored[used] ^ (o >= as_is ? out[o - x] : 0));
        if (i == nseq)
            return (o == BLOCK && used == n) ? 0 : -1;
        unsigned off = s[i].cls == 0 ? last : s[i].off;
        last = off;
        if (off == 0 || off > o || s[i].ml > BLOCK - o)
            return -1;
        for (unsigned k = 0; k < s[i].ml; k++, o++)
            out[o] = out[o - off];
    }
}

/* ---- blocks --------------------------------------------------------------------------------- */

typedef struct {
    int coded;
    unsigned table;        /* 0..7 */
    unsigned e;
    int s_adjust[8];       /* added to s[j]: the stream gets zero bytes, or loses its last ones */
    int pad_one[8];        /* set the last bit of stream j's last byte */
    const char *tail;      /* bits written to B after the sequences */
    long n_override;       /* if >= 0: the n written in h */
} opts;

/* The width of a stream's size for n literals, format.md "Layout of a compressed block". */
static unsigned size_width(unsigned n)
{
    unsigned m = ((n + 7) / 8 * 10 + 7) / 8, w = 0;
    while ((1u << w) <= m)
        w++;
    return w;
}

/* Writes a block: literals stored[0..n), the sequences, then the last one. Returns its length. */
static size_t build(const opts *op, const seq *s, int nseq, const unsigned char *stored, unsigned n,
                    unsigned char *dst)
{
    bw B = {0};
    for (int i = 0; i < nseq; i++)
        put_seq(&B, &s[i]);
    if (op->tail)
        put_str(&B, op->tail);

    unsigned hn = op->n_override >= 0 ? (unsigned)op->n_override : n;
    size_t len = 0;
    if (!op->coded) {
        dst[0] = (unsigned char)hn;
        dst[1] = (unsigned char)(hn >> 8);
        memcpy(dst + 2, stored, n);
        len = 2 + n;
    } else {
        static bw str[8];
        size_t sz[8];
        const codes *c = &C_LIT[op->table];
        unsigned maxs = 0;
        for (int j = 0; j < 8; j++) {
            str[j].n = 0;
            for (unsigned i = (unsigned)j; i < n; i += 8)
                put_sym(&str[j], c, stored[i]);
            long sj = (long)bytes(&str[j]) + op->s_adjust[j];
            for (size_t k = bytes(&str[j]); k < (size_t)(sj > 0 ? sj : 0); k++)
                str[j].b[k] = 0;
            if (op->pad_one[j] && bytes(&str[j]))
                str[j].b[bytes(&str[j]) - 1] |= 1;
            sz[j] = (size_t)(sj > 0 ? sj : 0);
            if (sz[j] > maxs)
                maxs = (unsigned)sz[j];
        }
        unsigned w = size_width(n);
        if ((1u << w) <= maxs) {
            printf("test bug: a stream size does not fit in w = %u\n", w);
            exit(2);
        }
        dst[0] = (unsigned char)hn;
        dst[1] = (unsigned char)((hn >> 8) | 0x80);
        dst[2] = (unsigned char)(op->table | (op->e << 3));
        len = 3;
        /* S, little endian, s[j] at bits j*w */
        memset(dst + len, 0, w);
        for (unsigned j = 0; j < 8; j++)
            for (unsigned k = 0; k < w; k++)
                if ((sz[j] >> k) & 1) {
                    unsigned bit = j * w + k;
                    dst[len + bit / 8] |= (unsigned char)(1u << (bit % 8));
                }
        len += w;
        for (int j = 0; j < 8; j++) {
            memcpy(dst + len, str[j].b, sz[j]);
            len += sz[j];
        }
    }
    memcpy(dst + len, B.b, bytes(&B));
    return len + bytes(&B);
}

static opts raw(void)
{
    opts o;
    memset(&o, 0, sizeof o);
    o.n_override = -1;
    return o;
}

static opts coded(unsigned table)
{
    opts o = raw();
    o.coded = 1;
    o.table = table;
    return o;
}

/* Builds, simulates and expects valid with the simulated output. */
static void roundtrip(const char *what, const opts *op, const seq *s, int nseq,
                      const unsigned char *stored, unsigned n)
{
    static unsigned char blk[20000], want[BLOCK];
    if (simulate(s, nseq, stored, n, (int)op->e, want)) {
        printf("test bug: %s is not valid\n", what);
        exit(2);
    }
    size_t len = build(op, s, nseq, stored, n, blk);
    expect_valid(what, blk, len, want);
}

static void build_invalid(const char *what, const opts *op, const seq *s, int nseq,
                          const unsigned char *stored, unsigned n)
{
    static unsigned char blk[20000];
    size_t len = build(op, s, nseq, stored, n, blk);
    expect_invalid(what, blk, len);
}

/* ---- the tests ------------------------------------------------------------------------------ */

static const unsigned char example[] = {0x02, 0x00, 0x61, 0x62, 0x33, 0xf2, 0xfe, 0xfb, 0x60};

static void test_example(void)
{
    unsigned char want[BLOCK];
    for (int i = 0; i < BLOCK; i++)
        want[i] = i % 2 ? 'b' : 'a';
    expect_valid("example", example, sizeof example, want);

    /* the same block from the encoder here: checks the encoder against format.md */
    static unsigned char blk[64];
    seq s = {2, 4094, 2, 1, 1, 0};
    opts o = raw();
    size_t len = build(&o, &s, 1, (const unsigned char *)"ab", 2, blk);
    CHECK(len == sizeof example && memcmp(blk, example, len) == 0, "encoder does not give the example");

    unsigned char b[sizeof example];
    memcpy(b, example, sizeof b);
    expect_invalid("example cut by one byte (bits past the end of B)", example, sizeof example - 1);
    expect_invalid("example cut in the literals", example, 3);
    b[8] = 0x68; /* a 1 in the 5 bits after the end */
    expect_invalid("example with a padding bit 1", b, sizeof b);
    b[8] = 0x61;
    expect_invalid("example with the last padding bit 1", b, sizeof b);
    unsigned char b2[sizeof example + 1];
    memcpy(b2, example, sizeof example);
    b2[sizeof example] = 0;
    expect_invalid("example with a zero byte after it (8 bits left)", b2, sizeof b2);
    /* ml one more: 35 + 2048 + 2012 = 4095 > 4094 bytes left */
    {
        bw w = {0};
        put_str(&w, "0010 001111110010 1 1111111 11111011100 00000");
        expect_invalid("example with ml = 4095 > BLOCK - |out|", (unsigned char[]){0x02, 0x00, 0x61, 0x62, w.b[0], w.b[1], w.b[2], w.b[3], w.b[4]}, 9);
        bw v = {0};
        put_str(&v, "0010 001111110010 1 1111111 11111011010 00000");
        unsigned char blk2[] = {0x02, 0x00, 0x61, 0x62, v.b[0], v.b[1], v.b[2], v.b[3], v.b[4]};
        expect_invalid("example with ml = 4093: one byte left for no literals", blk2, 9);
    }
}

static void test_header(void)
{
    unsigned char out[BLOCK];
    CHECK(cr_decode((const unsigned char *)"", 0, out) == -1, "len 0");
    expect_invalid("len 0", (const unsigned char *)"", 0);
    expect_invalid("len 1", (const unsigned char *)"\x00", 1);
    expect_invalid("len 1, coded bit", (const unsigned char *)"\x80", 1);

    static unsigned char lits[BLOCK + 1], blk[20000];
    for (int i = 0; i <= BLOCK; i++)
        lits[i] = (unsigned char)(i * 7 + 3);

    /* a block of literals only: n = BLOCK, no bits in B */
    opts o = raw();
    roundtrip("raw literals only", &o, NULL, 0, lits, BLOCK);
    size_t len = build(&o, NULL, 0, lits, BLOCK, blk);
    CHECK(len == 2 + BLOCK, "raw literals only: length");
    expect_invalid("raw literals only, one literal short", blk, len - 1);
    blk[len] = 0;
    expect_invalid("raw literals only + a zero byte", blk, len + 1);
    blk[len] = 0x80;
    expect_invalid("raw literals only + a token's bits", blk, len + 1);

    /* n > BLOCK, raw: 4097 literals present */
    o.n_override = BLOCK + 1;
    len = build(&o, NULL, 0, lits, BLOCK + 1, blk);
    expect_invalid("raw, n = 4097", blk, len);
    o.n_override = 0x7fff;
    len = build(&o, NULL, 0, lits, BLOCK, blk);
    expect_invalid("raw, n = 32767", blk, len);

    /* n = 0: the first match has no byte before it */
    {
        seq s = {0, 4096, 1, 2, 0, 0};
        o = raw();
        build_invalid("raw, n = 0, off 1 at |out| 0", &o, &s, 1, lits, 0);
        unsigned char z[] = {0, 0};
        expect_invalid("raw, n = 0, empty B", z, 2);
    }

    /* coded: too short */
    expect_invalid("coded, len 2", (const unsigned char *)"\x00\x90", 2);
    {
        /* n = 4096: w = 10, and 17 bytes at least */
        unsigned char b[17] = {0x00, 0x90, 0x00};
        expect_invalid("coded, len < 17", b, 16);
        expect_invalid("coded, n = 4096, no streams", b, 17);
    }
    {
        /* a whole block below 17 bytes: 1 literal, its stream and the sequence */
        seq s = {1, BLOCK - 1, 1, 2, 0, 0};
        o = coded(7);
        build_invalid("coded, n = 1, len < 17", &o, &s, 1, lits, 1);
    }

    /* coded, literals only, each fixed table, and n > BLOCK */
    for (unsigned table = 0; table < 8; table++) {
        o = coded(table);
        char name[64];
        snprintf(name, sizeof name, "coded literals only, table %u", table);
        roundtrip(name, &o, NULL, 0, lits, BLOCK);
    }
    o = coded(3);
    o.n_override = BLOCK + 1;
    build_invalid("coded, n = 4097", &o, NULL, 0, lits, BLOCK);

    /* t above 15: each of its upper bits */
    for (unsigned bit = 4; bit < 8; bit++) {
        o = coded(0);
        len = build(&o, NULL, 0, lits, BLOCK, blk);
        blk[2] |= (unsigned char)(1u << bit);
        char name[64];
        snprintf(name, sizeof name, "coded, bit %u of t set", bit);
        expect_invalid(name, blk, len);
    }

    /* every width of a stream's size, at both ends of the numbers of literals that have it */
    for (unsigned n = 24; n <= BLOCK - 4; n++) {
        if (size_width(n) == size_width(n - 1) && size_width(n) == size_width(n + 1) && n != BLOCK - 4)
            continue;
        seq s = {n, BLOCK - n, 1, 2, 0, 0};
        o = coded(5);
        char name[64];
        snprintf(name, sizeof name, "coded, n = %u, w = %u", n, size_width(n));
        roundtrip(name, &o, &s, 1, lits, n);
    }

    /* streams past len */
    o = coded(0);
    len = build(&o, NULL, 0, lits, BLOCK, blk);
    expect_invalid("coded, last stream cut", blk, len - 1);
    expect_invalid("coded, streams cut in the middle", blk, len / 2);
}

static void test_streams(void)
{
    static unsigned char lits[BLOCK];
    for (int i = 0; i < BLOCK; i++)
        lits[i] = (unsigned char)(i * 13 + i / 7);

    for (int j = 0; j < 8; j++) {
        opts o = coded(4);
        o.s_adjust[j] = 1;
        char name[96];
        snprintf(name, sizeof name, "stream %d one zero byte longer", j);
        build_invalid(name, &o, NULL, 0, lits, BLOCK);
        o = coded(4);
        o.s_adjust[j] = -1;
        snprintf(name, sizeof name, "stream %d one byte short", j);
        build_invalid(name, &o, NULL, 0, lits, BLOCK);
    }
    /* padding bits: need a stream whose codes do not end on a byte boundary */
    {
        unsigned char l1[BLOCK];
        memset(l1, 0, sizeof l1);
        /* 8 literals: one per stream; a code of length < 8 or not a multiple of 8 leaves padding */
        unsigned char pick = 0;
        for (unsigned v = 0; v < 256; v++)
            if (C_LIT[6].len[v] % 8) {
                pick = (unsigned char)v;
                break;
            }
        memset(l1, pick, 8);
        seq s = {8, BLOCK - 8, 1, 2, 0, 0};
        opts o = coded(6);
        roundtrip("8 literals, one per stream", &o, &s, 1, l1, 8);
        for (int j = 0; j < 8; j++) {
            o = coded(6);
            o.pad_one[j] = 1;
            char name[96];
            snprintf(name, sizeof name, "stream %d with a padding bit 1", j);
            build_invalid(name, &o, &s, 1, l1, 8);
        }
    }
    /* n < 8: streams n to 7 have no literals and s[j] must be 0; 9 escaped sequences, as a block with coded
     * literals has at least 17 bytes */
    {
        seq s[9];
        for (int i = 0; i < 9; i++)
            s[i] = (seq){0, 300, 3, 3, 1, 0};
        s[0].ll = 3;
        s[8].ml = BLOCK - 3 - 8 * 300;
        opts o = coded(0);
        roundtrip("coded, n = 3", &o, s, 9, lits, 3);
        for (int j = 0; j < 8; j++) {
            o = coded(0);
            o.s_adjust[j] = 1;
            char name[96];
            snprintf(name, sizeof name, "coded, n = 3, s[%d] one larger", j);
            build_invalid(name, &o, s, 9, lits, 3);
        }
        /* the same, s[j] = 1 declared but no byte added: B read from the right place would be
         * valid, so only the rule "no literals and s[j] not 0" makes these invalid */
        for (unsigned j = 3; j < 8; j++) {
            static unsigned char blk[256];
            o = coded(0);
            size_t len = build(&o, s, 9, lits, 3, blk);
            unsigned w = size_width(3), bit = j * w;
            CHECK(((blk[3 + bit / 8] >> (bit % 8)) & 1) == 0, "s[j] is 0");
            blk[3 + bit / 8] |= (unsigned char)(1u << (bit % 8));
            char name[96];
            snprintf(name, sizeof name, "coded, n = 3, s[%u] = 1 declared, no byte", j);
            expect_invalid(name, blk, len);
        }
        /* n = 1 */
        s[0].ll = 1;
        s[0].off = 1;
        s[0].cls = 2;
        for (int i = 1; i < 9; i++)
            s[i].off = 2;
        s[8].ml = BLOCK - 1 - 8 * 300;
        o = coded(7);
        roundtrip("coded, n = 1", &o, s, 9, lits, 1);
    }
    /* coded n = 0: valid streams but no first match possible */
    {
        seq s = {0, BLOCK, 1, 2, 0, 0};
        opts o = coded(0);
        build_invalid("coded, n = 0", &o, &s, 1, lits, 0);
    }
}

static void test_tokens(void)
{
    static unsigned char lits[BLOCK], want[BLOCK];
    for (int i = 0; i < BLOCK; i++)
        lits[i] = (unsigned char)(i * 3 + 1);
    opts o = raw();

    /* each class, valid */
    {
        seq s[] = {
            {300, 2000, 255, 2, 0, 0}, /* class 2 */
            {1, 20, 300, 3, 0, 0},    /* class 3 */
            {0, 5, 2, 1, 0, 0},       /* class 1 */
            {2, 6, 248, 4, 0, 0},     /* class 4 */
            {3, 40, 2040, 5, 0, 0},   /* class 5, ml 40 via VAL */
            {4, 4, 0, 0, 0, 0},       /* class 0: 2040 again */
            {15, 34, 8, 4, 0, 0},     /* ll 15 exactly: value 0; ml 34: mlf 30 */
            {16, 35, 1, 2, 0, 0},     /* ll 16: value 1; ml 35: value 0 */
            {15 + 31, 35 + 16, 2500, 3, 0, 0}, /* values 31 (symbol 16, b = 4) and 16 */
        };
        int ns = sizeof s / sizeof s[0];
        unsigned tot = 0, out = 0;
        for (int i = 0; i < ns; i++) {
            tot += s[i].ll;
            out += s[i].ll + s[i].ml;
        }
        /* the last sequence fills the rest */
        roundtrip("every class, LL and ML values", &o, s, ns, lits, tot + BLOCK - out);
        for (int i = 0; i < ns; i++)
            s[i].esc = 1;
        roundtrip("every class, all tokens escaped", &o, s, ns, lits, tot + BLOCK - out);
    }
    /* class 0 on the first sequence: last is 1 */
    {
        seq s = {1, BLOCK - 1, 0, 0, 0, 0};
        unsigned char one = 'z';
        memset(want, 'z', BLOCK);
        static unsigned char blk[64];
        size_t len = build(&o, &s, 1, &one, 1, blk);
        expect_valid("class 0 first: off 1, ml 4095", blk, len, want);
        s.ll = 0;
        build_invalid("class 0 first with no literal: off 1 > |out| 0", &o, &s, 1, &one, 1);
    }
    /* offset 0 in every class that can give it */
    for (unsigned cls = 1; cls <= 5; cls++) {
        seq s = {8, BLOCK - 8, 0, cls, 0, 0};
        char name[64];
        snprintf(name, sizeof name, "offset 0 in class %u", cls);
        build_invalid(name, &o, &s, 1, lits, 8);
        s.off = cls == 1 ? 2 : 8;
        snprintf(name, sizeof name, "offset %u in class %u", s.off, cls);
        roundtrip(name, &o, &s, 1, lits, 8);
    }
    /* offset larger than |out| after this sequence's literals */
    {
        seq s = {8, BLOCK - 8, 9, 2, 0, 0};
        build_invalid("offset 9 after 8 bytes", &o, &s, 1, lits, 8);
        s.off = 8;
        roundtrip("offset 8 after 8 bytes", &o, &s, 1, lits, 8);
        seq s2[] = {{8, 8, 8, 2, 0, 0}, {4, BLOCK - 20, 21, 2, 0, 0}};
        build_invalid("offset 21 after 20 bytes", &o, s2, 2, lits, 12);
        s2[1].off = 20;
        roundtrip("offset 20 after 20 bytes", &o, s2, 2, lits, 12);
    }
    /* overlapping copy: off 1 repeats the last byte */
    {
        unsigned char l[2] = {'x', 'y'};
        seq s = {2, BLOCK - 2, 1, 2, 0, 0};
        memset(want, 'y', BLOCK);
        want[0] = 'x';
        static unsigned char blk[64];
        size_t len = build(&o, &s, 1, l, 2, blk);
        expect_valid("off 1, ml 4094", blk, len, want);
        /* off 3 < ml */
        unsigned char l3[3] = {1, 2, 3};
        seq s3 = {3, BLOCK - 3, 3, 2, 0, 0};
        for (int i = 0; i < BLOCK; i++)
            want[i] = (unsigned char)(1 + i % 3);
        len = build(&o, &s3, 1, l3, 3, blk);
        expect_valid("off 3, ml 4093", blk, len, want);
    }
    /* ll larger than the literals left */
    {
        seq s = {9, BLOCK - 9, 1, 2, 0, 0};
        build_invalid("ll 9 with n 8", &o, &s, 1, lits, 8);
        s.ll = 15 + 300;
        build_invalid("ll 315 (LL value) with n 8", &o, &s, 1, lits, 8);
    }
    /* ll larger than the bytes left, but not than the literals left */
    {
        seq s[] = {{1, 4000, 1, 2, 0, 0}, {96, 4, 1, 2, 0, 0}};
        build_invalid("ll 96 with 95 bytes left and 99 literals", &o, s, 2, lits, 100);
        /* ll 95 fits, but then no byte is left for the match of 4 */
        s[1].ll = 95;
        build_invalid("ll 95 then ml 4 with 0 bytes left", &o, s, 2, lits, 100);
        /* with 99 literals left and 95 bytes: the last sequence never comes */
        build_invalid("more literals than bytes left, no more tokens", &o, s, 1, lits, 100);
    }
    /* ml larger than the bytes left */
    {
        seq s[] = {{8, BLOCK - 8 - 4, 8, 2, 0, 0}, {0, 5, 1, 2, 0, 0}};
        build_invalid("ml 5 with 4 bytes left", &o, s, 2, lits, 8);
        s[1].ml = 4;
        roundtrip("ml 4 with 4 bytes left: last match reaches the end", &o, s, 2, lits, 8);
    }
    /* last sequence after a match */
    {
        seq s = {8, 1000, 8, 2, 0, 0};
        roundtrip("literals after the last match", &o, &s, 1, lits, BLOCK - 1000);
    }
    /* escape with a token number of 3072 or more */
    {
        unsigned char l[8];
        memset(l, 1, 8);
        for (unsigned tok = 3072; tok < 4096; tok += 341) {
            static unsigned char blk[64];
            bw B = {0};
            put_sym(&B, &C_TOK, 3072);
            put(&B, tok, 12);
            blk[0] = 8;
            blk[1] = 0;
            memcpy(blk + 2, l, 8);
            memcpy(blk + 10, B.b, bytes(&B));
            char name[64];
            snprintf(name, sizeof name, "escaped token %u", tok);
            expect_invalid(name, blk, 10 + bytes(&B));
        }
        /* 3072 + (ll 8, mlf 31): class "6", then 8 offset bits 1 and an ML value that would fill
         * the block if class 6 were read as class 5 */
        {
            static unsigned char blk[64];
            bw B = {0};
            put_sym(&B, &C_TOK, 3072);
            put(&B, 3072 | 8 | (31 << 4), 12);
            put(&B, 1, 8);
            put_value(&B, &C_VAL, BLOCK - 8 - 35);
            blk[0] = 8;
            blk[1] = 0;
            memcpy(blk + 2, l, 8);
            memcpy(blk + 10, B.b, bytes(&B));
            expect_invalid("escaped token 3072 + 0x1f8 (class 6)", blk, 10 + bytes(&B));
            /* the same as class 5 is valid */
            B.n = 0;
            put_sym(&B, &C_TOK, 3072);
            put(&B, (5u << 9) | 8 | (31 << 4), 12);
            put(&B, 1, 8);
            put_value(&B, &C_VAL, BLOCK - 8 - 35);
            memcpy(blk + 10, B.b, bytes(&B));
            expect_valid("escaped token class 5, the same fields", blk, 10 + bytes(&B), NULL);
        }
        /* and 4095 */
        static unsigned char blk[64];
        bw B = {0};
        put_sym(&B, &C_TOK, 3072);
        put(&B, 4095, 12);
        blk[0] = 8;
        blk[1] = 0;
        memcpy(blk + 2, l, 8);
        memcpy(blk + 10, B.b, bytes(&B));
        expect_invalid("escaped token 4095", blk, 10 + bytes(&B));
    }
    /* a token with a code of its own sent escaped means the same */
    {
        seq s = {2, BLOCK - 2, 2, 1, 0, 0};
        unsigned tok = 2 | (31 << 4) | (1 << 9);
        (void)tok;
        unsigned token = 4 | ((4 - 4) << 4) | (2u << 9);
        if (C_TOK.len[token]) {
            seq a[] = {{4, 4, 3, 2, 0, 0}};
            roundtrip("token with a code", &o, a, 1, lits, BLOCK - 4);
            a[0].esc = 1;
            roundtrip("the same token escaped", &o, a, 1, lits, BLOCK - 4);
        }
        (void)s;
    }
    /* sequences cut: B too short */
    {
        seq s[] = {{8, 100, 8, 3, 0, 0}, {5, 200, 100, 3, 0, 0}, {0, 300, 0, 0, 0, 0}};
        static unsigned char blk[20000];
        unsigned n = BLOCK - 600;
        roundtrip("three sequences", &o, s, 3, lits, n);
        size_t len = build(&o, s, 3, lits, n, blk);
        for (size_t cut = 2 + n; cut < len; cut++)
            expect_invalid("three sequences cut", blk, cut);
    }
    /* a valid block with a tail: any extra bit makes it invalid */
    {
        seq s = {8, BLOCK - 8, 8, 2, 0, 0};
        o.tail = "1";
        build_invalid("1 bit after the last sequence", &o, &s, 1, lits, 8);
        o.tail = "00000000";
        build_invalid("8 zero bits after the last sequence", &o, &s, 1, lits, 8);
        o.tail = NULL;
    }
}

static void test_deltas(void)
{
    static unsigned char stored[BLOCK], want[BLOCK];
    static unsigned char blk[20000];
    opts o = coded(0);

    /* no match, last is 1: x = 8, all stored 1, the first 16 are as they are */
    memset(stored, 1, BLOCK);
    for (int p = 0; p < BLOCK; p++)
        want[p] = p < 16 || (p / 8) % 2;
    o.e = 1;
    size_t len = build(&o, NULL, 0, stored, BLOCK, blk);
    expect_valid("deltas without a match", blk, len, want);

    /* x from `last`, worked out by hand */
    {
        unsigned char st[BLOCK];
        memset(st, 0, sizeof st);
        unsigned char a[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 32, 32, 32, 32, 5, 5};
        memcpy(st, a, sizeof a);
        seq s[] = {{20, 4, 16, 2, 0, 0}, {2, 4, 3, 2, 0, 0}};
        unsigned char w[30] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
                               41, 42, 43, 44, /* x = 8 (last 1): 32^9, 32^10, 32^11, 32^12 */
                               5, 6, 7, 8,     /* match off 16 */
                               12, 15,         /* x = 16 (last 16): 5^9, 5^10 */
                               8, 12, 15, 8};  /* match off 3 */
        memcpy(want, w, 30);
        for (int p = 30; p < BLOCK; p++)
            want[p] = want[p - 8]; /* last sequence: x = 8 (last 3), stored 0 */
        o = coded(0);
        o.e = 1;
        len = build(&o, s, 2, st, BLOCK - 8, blk);
        expect_valid("deltas by hand", blk, len, want);
        unsigned char got[BLOCK];
        CHECK(simulate(s, 2, st, BLOCK - 8, 1, got) == 0 && memcmp(got, want, BLOCK) == 0,
              "simulate agrees with the deltas by hand");
    }
    /* last 5, 8 and 296, from a sequence that starts before byte 8 on */
    {
        unsigned char st[BLOCK];
        for (int i = 0; i < BLOCK; i++)
            st[i] = (unsigned char)(i % 7);
        seq s[] = {{10, 4, 5, 2, 0, 0}, {6, 300, 8, 2, 0, 0}, {3, 4, 296, 3, 0, 0}, {7, 9, 0, 0, 0, 0}};
        o = coded(1);
        o.e = 1;
        roundtrip("deltas, last 5, 8, 296", &o, s, 4, st, BLOCK - 317);
    }
    /* raw literals have no deltas: the same bytes as raw give the bytes as they are */
    {
        memset(stored, 1, BLOCK);
        memset(want, 1, BLOCK);
        opts r = raw();
        len = build(&r, NULL, 0, stored, BLOCK, blk);
        expect_valid("raw literals: no deltas", blk, len, want);
    }
}

/* ---- random blocks: valid ones round trip, damaged ones do not crash ------------------------- */

static unsigned long long rng = 88172645463325252ull;
static unsigned rnd(unsigned m)
{
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return (unsigned)(rng % m);
}

static unsigned make_random(seq *s, int *nseq, unsigned char *stored, opts *o)
{
    *o = rnd(3) ? coded(rnd(8)) : raw();
    if (o->coded && rnd(2))
        o->e = 1;
    unsigned out = 0, n = 0, last = 1;
    int ns = 0;
    int mode = rnd(4);
    while (out < BLOCK) {
        unsigned left = BLOCK - out;
        if (ns > 0 && (rnd(8) == 0 || left < 4)) {
            n += left; /* the last sequence */
            break;
        }
        if (left < 4) {
            n += left;
            break;
        }
        unsigned ll = mode == 0 ? rnd(4) : mode == 1 ? rnd(40) : rnd(rnd(2) ? 16 : 600);
        if (out == 0 && ll == 0)
            ll = 1;
        if (ll > left - 4)
            ll = left - 4;
        unsigned outl = out + ll;
        unsigned ml = 4 + (rnd(2) ? rnd(32) : rnd(rnd(2) ? 300 : 4000));
        if (ml > BLOCK - outl)
            ml = BLOCK - outl;
        /* stop exactly so that the literals left are not equal to the bytes left by accident:
         * after this sequence, the last one is decided by n, which we only know at the end. */
        unsigned off, cls;
        unsigned r = rnd(6);
        if (r == 0 && last <= outl) {
            cls = 0;
            off = last;
        } else if (r == 1 && outl >= 2) {
            cls = 1;
            off = 2;
        } else if (r == 2) {
            cls = 2;
            off = 1 + rnd(outl < 255 ? outl : 255);
        } else if (r == 4 && outl >= 8) {
            cls = 4;
            off = 8 * (1 + rnd((outl < 248 ? outl : 248) / 8));
        } else if (r == 5 && outl >= 8) {
            cls = 5;
            off = 8 * (1 + rnd((outl < 2040 ? outl : 2040) / 8));
        } else {
            cls = 3;
            off = 1 + rnd(outl);
        }
        s[ns].ll = ll;
        s[ns].ml = ml;
        s[ns].off = off;
        s[ns].cls = cls;
        s[ns].esc = rnd(10) == 0;
        s[ns].raw_off = 0;
        ns++;
        n += ll;
        out = outl + ml;
        last = off;
    }
    /* the decoder stops at the first point where literals left == bytes left; make sure that is
     * the last sequence: if it happens earlier, cut the sequences there. */
    {
        unsigned used = 0, o2 = 0;
        for (int i = 0; i < ns; i++) {
            if (n - used == BLOCK - o2) {
                ns = i;
                break;
            }
            used += s[i].ll;
            o2 += s[i].ll + s[i].ml;
        }
    }
    *nseq = ns;
    int lmode = rnd(3);
    for (unsigned i = 0; i < n; i++)
        stored[i] = (unsigned char)(lmode == 0 ? rnd(256) : lmode == 1 ? rnd(4) : i / 3);
    return n;
}

static const char *corpus_dir; /* if set: the kept random blocks are written there */

static void test_random(int count, double *blocks_per_sec)
{
    static seq s[2000];
    static unsigned char stored[BLOCK], want[BLOCK], got[BLOCK], blk[20000];
    static unsigned char keep[64][20000];
    static size_t keeplen[64];
    int nkeep = 0;
    int bad = 0;
    for (int it = 0; it < count; it++) {
        int ns;
        opts o;
        unsigned n = make_random(s, &ns, stored, &o);
        if (simulate(s, ns, stored, n, (int)o.e, want)) {
            printf("test bug: random block not valid\n");
            exit(2);
        }
        size_t len = build(&o, s, ns, stored, n, blk);
        if (o.coded && len < 17) {
            expect_invalid("random block, coded, len < 17", blk, len);
            continue;
        }
        int r = decode(blk, len, got);
        if (r != 0 || memcmp(got, want, BLOCK)) {
            if (bad++ < 5)
                printf("FAIL random block %d: r=%d coded=%d table=%u e=%u n=%u ns=%d\n", it, r,
                       o.coded, o.table, o.e, n, ns);
        }
        if (nkeep < 64) {
            memcpy(keep[nkeep], blk, len);
            keeplen[nkeep++] = len;
        }
        /* damage: cuts, flipped bits, a byte added; whatever the answer, it must return safely */
        for (int d = 0; d < 4; d++) {
            static unsigned char dam[20001];
            size_t dl = len;
            memcpy(dam, blk, len);
            switch (rnd(4)) {
            case 0: dl = rnd((unsigned)len + 1); break;
            case 1: dam[rnd((unsigned)len)] ^= (unsigned char)(1u << rnd(8)); break;
            case 2: dam[rnd((unsigned)len)] = (unsigned char)rnd(256); break;
            default: dam[dl++] = (unsigned char)rnd(256); break;
            }
            int rr = decode(dam, dl, got);
            checks++;
            if (rr != 0 && rr != -1) {
                failures++;
                printf("FAIL damaged block returned %d\n", rr);
            }
            /* a damaged block that is a cut or has an extra byte other than ... is invalid */
            if (dl == len + 1 && rr == 0) {
                /* one more byte after a valid block: at least 8 bits left in B: invalid */
                failures++;
                printf("FAIL block with a byte appended is valid\n");
            }
        }
    }
    checks += count;
    failures += bad;
    if (corpus_dir) {
        for (int i = 0; i < nkeep; i++) {
            char path[512];
            snprintf(path, sizeof path, "%s/seed%02d", corpus_dir, i);
            FILE *f = fopen(path, "wb");
            if (f) {
                fwrite(keep[i], 1, keeplen[i], f);
                fclose(f);
            }
        }
        FILE *f = fopen(strcat(strcpy((char[512]){0}, corpus_dir), "/example"), "wb");
        if (f) {
            fwrite(example, 1, sizeof example, f);
            fclose(f);
        }
    }
    /* speed, on the kept blocks */
    clock_t t0 = clock();
    long dec = 0;
    unsigned sink = 0;
    while (clock() - t0 < CLOCKS_PER_SEC / 2) {
        for (int i = 0; i < nkeep; i++) {
            sink += (unsigned)cr_decode(keep[i], keeplen[i], got);
            sink += got[i];
        }
        dec += nkeep;
    }
    double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
    *blocks_per_sec = dec / secs;
    if (sink == 12345)
        printf(" ");
}

int main(int argc, char **argv)
{
    int nrandom = argc > 1 ? atoi(argv[1]) : 20000;
    corpus_dir = argc > 2 ? argv[2] : NULL;
    make_codes(cr_len_TOK, 3073, &C_TOK);
    make_codes(cr_len_VAL, 24, &C_VAL);
    for (int i = 0; i < 8; i++)
        make_codes(cr_len_LIT + 256 * i, 256, &C_LIT[i]);

    test_example();
    test_header();
    test_streams();
    test_tokens();
    test_deltas();
    double bps = 0;
    test_random(nrandom, &bps);

    printf("%d checks, %d failures; %d random blocks; %.0f blocks/s in this build\n", checks,
           failures, nrandom, bps);
    return failures ? 1 : 0;
}
