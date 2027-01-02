/* Tests of cr_decode(): the examples of format.md, blocks made by hand for each rule, and random
 * valid and damaged blocks compared with the slow decoder in ref.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../src/cr_decode.h"
#include "ref.h"

typedef unsigned char u8;
enum { TOK = 8, VAL = 9, VALID = 0, INVALID = -1 };
static int checks, failures;
static unsigned shard, shards = 1; /* the slow groups do each shards-th case only */

/* ---- a writer of blocks, which does what it is told, also if that is invalid ---- */

typedef struct {
    u8 d[70000];
    size_t bits;
} bw;

static void put(bw *b, unsigned v, unsigned n)
{
    while (n--) {
        if (b->bits % 8 == 0)
            b->d[b->bits / 8] = 0;
        b->d[b->bits / 8] |= (u8)((v >> n & 1) << (7 - b->bits % 8));
        b->bits++;
    }
}

static void sym(bw *b, int table, unsigned s)
{
    unsigned n, c = ref_code(table, s, &n);
    if (!n)
        abort();
    put(b, c, n);
}

static void val(bw *b, unsigned v)
{
    unsigned k = 4;
    if (v < 16) {
        sym(b, VAL, v);
        return;
    }
    while (v >> (k + 1))
        k++;
    sym(b, VAL, k + 12);
    put(b, v - (1u << k), k);
}

typedef struct {
    unsigned P, last;
    int coded, t;
    u8 lits[16384]; /* as stored */
    unsigned n;
    u8 out[16384];  /* the block that has to come out */
    unsigned q;
    bw B;
    int escape;     /* 1: escape every token */
    unsigned len;
    u8 src[100000];
    unsigned start[9]; /* of the streams, start[8] of B */
} blk;
static blk k;

static void begin(unsigned P, int coded, int t)
{
    /* not the buffers: each byte of them is written before it is used */
    k.n = k.q = k.len = 0;
    k.B.bits = 0;
    k.escape = 0;
    k.P = P;
    k.last = 1;
    k.coded = coded;
    k.t = t;
}

/* ll literals, which decode to the bytes at s, or to random ones */
static void literals(const u8 *s, unsigned ll)
{
    unsigned q = k.q, x = k.last % 8 ? 8 : k.last;
    for (unsigned i = 0; i < ll; i++, k.q++) {
        u8 c = s ? s[i] : (u8)(rand() % 4 ? rand() % 8 : rand());
        k.out[k.q] = c;
        if (k.coded && k.t & 8 && !(q < 8 && k.q < q + 16))
            c ^= k.out[k.q - x];
        k.lits[k.n++] = c;
    }
}

/* the token and its fields; class c with x in its offset bits */
static void token(unsigned ll, unsigned ml, unsigned c, unsigned x)
{
    static const unsigned bits[6] = {0, 1, 8, 0, 5, 8};
    unsigned tk = (ll < 15 ? ll : 15) | (ml < 35 ? ml - 4 : 31) << 4 | c << 9, n;
    ref_code(TOK, tk, &n);
    if (k.escape || !n) {
        sym(&k.B, TOK, 3072);
        put(&k.B, tk, 12);
    } else {
        sym(&k.B, TOK, tk);
    }
    put(&k.B, x, c == 3 ? k.P : bits[c]);
    if (ll >= 15)
        val(&k.B, ll - 15);
    if (ml >= 35)
        val(&k.B, ml - 35);
}

static void seq(const u8 *s, unsigned ll, unsigned ml, unsigned c, unsigned x)
{
    static const unsigned times[6] = {0, 2, 1, 1, 8, 8};
    literals(s, ll);
    token(ll, ml, c, x);
    if (c)
        k.last = x * times[c];
    if (k.last == 0 || k.last > k.q || k.q + ml > 1u << k.P)
        return; /* an invalid block */
    for (; ml && k.q < sizeof k.out; ml--, k.q++)
        k.out[k.q] = k.out[k.q - k.last];
}

static unsigned width(unsigned n)
{
    unsigned m = ((n + 7) / 8 * 10 + 7) / 8, w = 0;
    while (1u << w <= m)
        w++;
    return w;
}

static void set_sizes(const unsigned *s, unsigned w)
{
    memset(k.src + 3, 0, w);
    for (unsigned j = 0; j < 8; j++)
        for (unsigned i = 0; i < w; i++)
            k.src[3 + (j * w + i) / 8] |= (u8)((s[j] >> i & 1) << ((j * w + i) % 8));
}

/* extra[j] bytes of 0 after stream j, or none if extra is 0 */
static void finish_extra(const unsigned *extra)
{
    unsigned h = k.n | (k.coded ? 0x8000u : 0), Bn = (unsigned)((k.B.bits + 7) / 8);
    k.src[0] = (u8)h;
    k.src[1] = (u8)(h >> 8);
    k.len = 2;
    if (!k.coded) {
        memcpy(k.src + 2, k.lits, k.n);
        k.len += k.n;
    } else {
        static bw s;
        unsigned w = width(k.n), sizes[8];
        k.src[2] = (u8)k.t;
        k.len = 3 + w;
        for (unsigned j = 0; j < 8; j++) {
            s.bits = 0;
            for (unsigned i = j; i < k.n; i += 8)
                sym(&s, k.t & 7, k.lits[i]);
            s.d[(s.bits + 7) / 8] = 0; /* the extra byte */
            sizes[j] = (unsigned)((s.bits + 7) / 8) + (extra ? extra[j] : 0);
            k.start[j] = k.len;
            memcpy(k.src + k.len, s.d, sizes[j]);
            k.len += sizes[j];
        }
        set_sizes(sizes, w);
    }
    k.start[8] = k.len;
    memcpy(k.src + k.len, k.B.d, Bn);
    k.len += Bn;
}

static void finish(void) { finish_extra(NULL); }

/* ---- checks ---- */

/* decodes from and to heap blocks of the exact size, so that a sanitizer sees each byte too far */
static void check_bytes(const char *what, const u8 *src, size_t len, unsigned P, int want, const u8 *out)
{
    size_t size = (size_t)1 << P;
    u8 *s = malloc(len ? len : 1), *a = malloc(size), *b = malloc(size);
    int got, ref;
    if (!s || !a || !b)
        abort();
    memcpy(s, src, len);
    got = cr_decode(len ? s : NULL, len, a, P);
    ref = ref_decode(s, len, b, P);
    checks++;
    if (got != ref || (want != 1 && got != want) || (got == 0 && memcmp(a, b, size)) ||
        (got == 0 && out && memcmp(a, out, size))) {
        if (failures++ < 20)
            printf("FAILED: %s: P %u, want %d, got %d, ref %d\n", what, P, want, got, ref);
    }
    free(s);
    free(a);
    free(b);
}

static void check(const char *what, int want)
{
    check_bytes(what, k.src, k.len, k.P, want, want == VALID ? k.out : NULL);
}

static void fill(void) { literals(NULL, (1u << k.P) - k.q); }

static void examples(void)
{
    static const u8 e4[] = {0x02, 0x00, 0x61, 0x62, 0x33, 0xf2, 0xfe, 0xfb, 0x60};
    static const u8 e16[] = {0x02, 0x00, 0x61, 0x62, 0x33, 0xf2, 0xff, 0xff, 0x6c};
    u8 ab[16384];
    for (int i = 0; i < 16384; i++)
        ab[i] = "ab"[i % 2];
    check_bytes("example 4 KiB", e4, 9, 12, VALID, ab);
    check_bytes("example 16 KiB", e16, 9, 14, VALID, ab);
    check_bytes("4 KiB example as 16", e4, 9, 14, INVALID, NULL);
    check_bytes("16 KiB example as 4", e16, 9, 12, INVALID, NULL);
    for (size_t l = 0; l < 9; l++)
        check_bytes("example cut", e4, l, 12, INVALID, NULL);
    /* the writer makes the same bytes */
    for (unsigned P = 12; P <= 14; P += 2) {
        begin(P, 0, 0);
        seq(ab, 2, (1u << P) - 2, 1, 1);
        finish();
        checks++;
        if (k.len != 9 || memcmp(k.src, P == 12 ? e4 : e16, 9)) {
            failures++;
            printf("FAILED: the writer does not write the example, P %u\n", P);
        }
    }
}

static void header(unsigned P)
{
    unsigned N = 1u << P;

    begin(P, 0, 0), fill(), finish();
    check("literals only, raw", VALID);
    k.src[k.len++] = 0;
    check("literals only, a byte 0 in B", INVALID);
    k.len -= 2;
    check("raw literals cut", INVALID);

    begin(P, 1, 3), fill(), finish();
    check("literals only, coded", VALID);
    k.src[k.len++] = 0;
    check("literals only, coded, a byte 0 in B", INVALID);

    for (int c = 0; c < 2; c++) { /* n of BLOCK + 1, all there */
        begin(P, c, 0), fill();
        if (N < 16384) {
            k.lits[k.n++] = 1;
            finish();
            check("n > BLOCK", INVALID);
        }
    }
    memset(k.src, 0, 40000);
    k.src[0] = 1, k.src[1] = (u8)(N >> 8), k.len = 40000;
    check("n = BLOCK + 1, long input", INVALID);
    k.src[0] = 0xff, k.src[1] = 0x7f;
    check("n = 32767", INVALID);
    k.src[1] = 0xff;
    check("n = 32767, coded", INVALID);

    begin(P, 0, 0), token(0, 4, 0, 0), finish();
    check("n = 0", INVALID);
    begin(P, 1, 0), token(0, 4, 0, 0), memset(k.src, 0, 40), finish(), k.len = 40;
    check("n = 0, coded", INVALID);

    for (int t = 0; t < 16; t++) {
        begin(P, 1, t), seq(NULL, 40, 100, 0, 0), fill(), finish();
        check("t 0 to 15", VALID);
        for (int hi = 16; hi < 256; hi += 16) {
            k.src[2] = (u8)(t + hi);
            check("t > 15", INVALID);
        }
    }

    /* len 16 and 17 with everything else right: 1 literal, 3 + 2 bytes, 1 of stream 0, then B of 10 or 11
     * bytes, made with matches of classes with the right number of bits */
    for (unsigned want = 8; want <= 20; want++) {
        int found = 0;
        for (unsigned tries = 0; tries < 20000 && !found; tries++) {
            begin(P, 1, 0);
            k.escape = rand() % 2;
            seq((const u8 *)"\0", 1, 4u + (unsigned)rand() % 30, 0, 0);
            while (rand() % 4)
                seq(NULL, 0, 4u + (unsigned)rand() % 30, 2, 1);
            seq(NULL, 0, N - k.q, 0, 0);
            finish();
            found = k.len == want;
        }
        if (found)
            check("coded, 8 to 20 bytes", want < 17 ? INVALID : VALID);
        else if (want >= 15 && want <= 18)
            failures++, printf("FAILED: no block of %u bytes\n", want);
    }
}

static void streams(unsigned P)
{
    unsigned N = 1u << P;
    static const unsigned ns[] = {1, 2, 7, 8, 9, 12, 13, 24, 48, 49, 56, 100, 101, 102, 103, 104, 200,
                                  201, 408, 409, 816, 817, 1000, 1632, 1640, 3272, 3280, 4000};
    for (unsigned i = 0; i < sizeof ns / sizeof *ns; i++) {
        begin(P, 1, (int)i % 16), seq(NULL, ns[i], 4, 0, 0);
        while (k.q < N)
            seq(NULL, 0, N - k.q < 8 ? N - k.q : N - k.q < 200 ? N - k.q : 100, 2, 1);
        finish();
        check("w for n", VALID);
    }
    for (unsigned j = 0; j < 8; j++) {
        unsigned extra[8] = {0}, sizes[8] = {0};
        extra[j] = 1;
        begin(P, 1, 2), seq(NULL, 21, 50, 0, 0);
        while (k.q < N - 300)
            seq(NULL, 0, 200, 2, 3);
        seq(NULL, 0, N - k.q, 2, 7);
        finish();
        check("21 literals", VALID);
        finish_extra(extra);
        check("a byte 0 after a stream's codes", INVALID);

        /* 3 literals: streams 3 to 7 are empty */
        begin(P, 1, 2), seq(NULL, 3, 50, 0, 0);
        for (int z = 0; z < 8; z++)
            seq(NULL, 0, 200, 2, 3);
        seq(NULL, 0, N - k.q, 2, 7);
        finish();
        check("3 literals", VALID);
        finish_extra(extra);
        check("a byte in an empty stream", INVALID);

        /* padding of each stream */
        begin(P, 1, 5), seq(NULL, 64, N - 64, 0, 0), finish();
        for (unsigned b = 0; b < 8; b++) {
            static bw s;
            s.bits = 0;
            for (unsigned i = j; i < 64; i += 8)
                sym(&s, 5, k.lits[i]);
            if (b < (8 - s.bits % 8) % 8) {
                k.src[k.start[j + 1] - 1] ^= (u8)(1u << b);
                check("a padding bit of a stream is 1", INVALID);
                k.src[k.start[j + 1] - 1] ^= (u8)(1u << b);
            }
        }
        check("padding bits all 0", VALID);

        /* stream sizes past len, a size of 0 with literals */
        for (unsigned i = 0; i < 8; i++)
            sizes[i] = k.start[i + 1] - k.start[i];
        sizes[j] = (1u << width(64)) - 1;
        set_sizes(sizes, width(64));
        check("a stream past len", INVALID);
        sizes[j] = 0;
        set_sizes(sizes, width(64));
        check("a stream of 0 bytes with literals", INVALID);
    }
    /* one code over the end of its stream, into the next one's bytes */
    begin(P, 1, 0), seq(NULL, 64, N - 64, 0, 0), finish();
    {
        unsigned sizes[8];
        for (unsigned i = 0; i < 8; i++)
            sizes[i] = k.start[i + 1] - k.start[i];
        sizes[2]--, sizes[3]++;
        set_sizes(sizes, width(64));
        check("a stream's last byte given to the next one", INVALID);
    }
}

static void offsets(unsigned P)
{
    unsigned N = 1u << P;
    static const unsigned max[6] = {0, 1, 255, 0, 31, 255}, times[6] = {0, 2, 1, 1, 8, 8};
    begin(P, 0, 0), seq(NULL, 1, N - 1, 0, 0), finish();
    check("class 0 first: offset 1", VALID);
    begin(P, 0, 0), seq(NULL, 0, 100, 0, 0), fill(), finish();
    check("class 0 first without a literal", INVALID);
    for (unsigned c = 1; c < 6; c++) {
        unsigned m = c == 3 ? N - 1 : max[c];
        begin(P, 0, 0), seq(NULL, 50, 4, c, 0);
        k.q += 4;
        fill(), finish();
        check("offset 0", INVALID);
        for (unsigned x = 1; x <= m; x += c == 3 ? 509 : 1) {
            unsigned off = x * times[c];
            if (off + 4 > N)
                break;
            begin(P, 0, 0), seq(NULL, off, 4, c, x), seq(NULL, 3, 4, 0, 0), fill(), finish();
            check("offset = |out|, then class 0", off + 11 <= N ? VALID : 1);
            begin(P, 0, 0), seq(NULL, off - 1, 4, c, x);
            k.q += 4;
            fill(), finish();
            check("offset = |out| + 1", INVALID);
        }
    }
    begin(P, 0, 0), seq(NULL, N - 4, 4, 3, N - 4), finish();
    check("the largest offset and ll", VALID);
    begin(P, 0, 0), seq(NULL, 300, 40, 2, 8), seq(NULL, 2, 40, 3, 8), seq(NULL, 2, 40, 5, 1);
    seq(NULL, 2, 40, 4, 1), seq(NULL, 2, 40, 0, 0), fill(), finish();
    check("the last offset sent again by other classes", VALID);
}

static void lengths(unsigned P)
{
    unsigned N = 1u << P;
    for (unsigned v = 0; v <= 300 || v < N - 40; v += v < 300 ? 1 : 97) {
        if (v % shards != shard)
            continue;
        for (int e = 0; e < 2; e++) {
            begin(P, 0, 0), k.escape = e, seq(NULL, 1 + v, 4, 2, 1), fill(), finish();
            check("each ll", VALID);
            begin(P, 0, 0), k.escape = e, seq(NULL, 9, 4 + v, 2, 1 + v % 9), fill(), finish();
            check("each ml", VALID);
        }
    }
}

static void tokens(unsigned P)
{
    for (unsigned s = 0; s < 3073; s++) { /* each token */
        unsigned ll = s & 15, ml = (s >> 4 & 31) + 4, c = s >> 9, n;
        if (s == 3072)
            break;
        if (s % shards != shard)
            continue;
        ref_code(TOK, s, &n);
        for (int e = n == 0; e < 2; e++) {
            begin(P, 0, 0), seq(NULL, 8, 4, 2, 3), k.escape = e;
            seq(NULL, ll, ml, c, 1), fill(), finish();
            check("each token", VALID);
        }
    }
    for (unsigned t = 3060; t < 4096; t++) { /* escaped numbers; class 6 and 7 */
        begin(P, 0, 0), literals(NULL, 300);
        sym(&k.B, TOK, 3072), put(&k.B, t, 12), put(&k.B, 0x010101, 24), put(&k.B, 0, 24);
        finish();
        check("escape of 3072 or more", t >= 3072 ? INVALID : 1);
    }
    /* escape with a token < 3072 in class 5 right at the limit: ll 15, ml 35 */
    begin(P, 0, 0), k.escape = 1, seq(NULL, 15, 35, 5, 1), fill(), finish();
    check("token 3071", VALID);

}

static void limits(unsigned P)
{
    unsigned N = 1u << P;
    begin(P, 0, 0), seq(NULL, 5, N - 4, 0, 0), finish();
    check("match 1 past the block", INVALID);
    begin(P, 0, 0), seq(NULL, 5, 35 + 16383, 0, 0), finish();
    check("the largest ml", INVALID);
    begin(P, 0, 0), literals(NULL, 20), token(21, N - 21, 2, 1), finish();
    check("ll > the literals left", INVALID);
    begin(P, 0, 0), literals(NULL, 20), token(15 + 16383, 4, 2, 1), finish();
    check("the largest ll", INVALID);
    begin(P, 0, 0), seq(NULL, 5, N - 8, 0, 0), literals(NULL, 3);
    k.lits[k.n++] = 1, token(4, 4, 0, 0), finish();
    check("ll > the rest of the block", INVALID);
    begin(P, 0, 0), seq(NULL, 5, N - 5, 0, 0), k.lits[k.n++] = 1, finish();
    check("a literal left at the end", INVALID);
    begin(P, 0, 0), seq(NULL, 5, N - 9, 0, 0), literals(NULL, 3), finish();
    check("a literal too few", INVALID);
}

static void endings(unsigned P)
{
    unsigned N = 1u << P;
    for (unsigned v = 0; v < 60; v++) { /* many numbers of bits */
        size_t bits;
        unsigned len;
        begin(P, 0, 0), seq(NULL, 5 + v % 7, 30 + 5 * v, 2, 1 + v % 5), fill(), finish();
        check("padding", VALID);
        bits = k.B.bits, len = k.len;
        for (unsigned b = 0; b < (8 - bits % 8) % 8; b++) {
            k.src[len - 1] ^= (u8)(1u << b);
            check("a padding bit of B is 1", INVALID);
            k.src[len - 1] ^= (u8)(1u << b);
        }
        k.src[len] = 0, k.len = len + 1;
        check("a byte 0 more", INVALID);
        k.len = len - 1;
        check("a byte less", INVALID);
    }
    /* bits past the end that would be zeros, in every field */
    for (int cut = 1; cut < 12; cut++) {
        begin(P, 0, 0), k.escape = 1, seq(NULL, 15 + 16, 35 + 64, 3, 16), fill(), finish();
        check("zeros at the end", VALID);
        k.len -= (unsigned)cut;
        check("zeros at the end cut off", INVALID);
    }
    /* a token after the last sequence, also an empty one */
    begin(P, 0, 0), seq(NULL, 5, N - 5, 0, 0), token(0, 4, 0, 0), finish();
    check("a token after the end", INVALID);
}

static void deltas(unsigned P)
{
    for (unsigned q = 0; q < 24; q++) /* the start of a sequence around 8, and its length around 16 */
        for (unsigned ll = 0; ll < 40; ll++)
            for (unsigned off = 1; off <= 24; off++) {
                unsigned first = q < 5 ? q : q - 4;
                if (q >= 5 ? off > first : off > 1)
                    continue;
                begin(P, 1, 8 + (int)(ll % 8));
                if (q >= 5)
                    seq(NULL, first, 4, 2, off);
                if (k.q + ll == 0)
                    continue;
                seq(NULL, ll, 4, 2, 1), fill(), finish();
                check("deltas", VALID);
            }
    for (unsigned off = 1; off < 300; off++) { /* x = off if a multiple of 8; class 0; the last sequence */
        begin(P, 1, 9), seq(NULL, 300, 5, 3, off), seq(NULL, 30, 50, 0, 0), seq(NULL, 30, 50, 1, 1);
        seq(NULL, 30, 50, 3, off), fill(), finish();
        check("deltas to the last offset", VALID);
    }
}

/* by hand without the writer's delta code: 24 literals, with e = 1 */
static void delta_by_hand(void)
{
    u8 want[4096];
    begin(12, 1, 8);
    for (int i = 0; i < 24; i++)
        k.lits[i] = i < 16 ? (u8)i : 1;
    k.n = 4096;
    for (unsigned i = 24; i < k.n; i++)
        k.lits[i] = 0;
    finish();
    for (unsigned i = 0; i < 4096; i++)
        want[i] = i < 16 ? (u8)i : (u8)((8 + i % 8) ^ 1);
    check_bytes("deltas by hand", k.src, k.len, 12, VALID, want);
}

static void random_block(unsigned P)
{
    unsigned N = 1u << P, style = (unsigned)rand() % 5;
    begin(P, rand() % 4 != 0, rand() % 16);
    while (rand() % 200 && k.q < N) {
        unsigned c = (unsigned)rand() % 6, x, ll, ml, room = N - k.q;
        ll = rand() % 20 ? (unsigned)rand() % 18 : (unsigned)rand() % (style ? 600 : 5000);
        ml = 4 + (rand() % 20 ? (unsigned)rand() % (style < 3 ? 12 : 60) : (unsigned)rand() % 3000);
        if (ll + k.q == 0)
            ll = 1;
        if (room < 4)
            break;
        if (ll > room - 4)
            ll = room - 4;
        if (ml > room - ll || rand() % 300 == 0)
            ml = room - ll;
        x = k.q + ll; /* the largest offset */
        if (c == 1 && x >= 2)
            x = 1;
        else if (c == 2 || (c == 3 && x))
            x = 1 + (unsigned)rand() % (c == 2 && x > 255 ? 255 : x);
        else if (c >= 4 && x >= 8)
            x = 1 + (unsigned)rand() % (x / 8 > (c == 4 ? 31 : 255) ? (c == 4 ? 31 : 255) : x / 8);
        else
            c = 0;
        if (c == 0 && k.last > k.q + ll)
            continue;
        k.escape = rand() % 10 == 0;
        seq(NULL, ll, ml, c, c ? x : 0);
    }
    fill(), finish();
}

static void random_blocks(int count)
{
    for (int i = 0; i < count; i++) {
        unsigned P = i % 4 ? 12 : 14;
        random_block(P);
        check("random valid block", k.coded && k.len < 17 ? INVALID : VALID);
        for (int j = 0; j < 12; j++) { /* damage, mostly where much hangs on it */
            unsigned at = (unsigned)rand() % (rand() % 2 ? k.len : k.len < 20 ? k.len : 20), len = k.len;
            u8 old;
            if (rand() % 3 == 0)
                at = k.len - 1 - at;
            old = k.src[at];
            if (rand() % 4)
                k.src[at] ^= (u8)(1u << rand() % 8);
            else
                k.src[at] = (u8)rand();
            if (rand() % 8 == 0)
                k.len = (unsigned)rand() % (len + 1);
            check("damaged block", 1);
            k.src[at] = old;
            k.len = len;
        }
    }
    for (int i = 0; i < 20 * count; i++) { /* noise, with a small n so that the sequences are reached */
        unsigned len = (unsigned)rand() % 200;
        for (unsigned j = 0; j < len; j++)
            k.src[j] = (u8)rand();
        k.src[1] = (u8)(rand() % 2 ? 0x80 : 0);
        k.src[0] = (u8)(rand() % 60);
        check_bytes("noise", k.src, len, i % 2 ? 12 : 14, 1, NULL);
    }
}

/* the best of 5 short runs, because other programs disturb them; slow_ok: only print */
static void speed_of(const char *what, const u8 *const *src, const unsigned *len, int blocks, unsigned P,
                     int slow_ok)
{
    static u8 out[16384];
    double best = 0;
    for (int run = 0; run < 5; run++) {
        clock_t t = clock();
        int i = 0;
        double r;
        do
            for (int j = 0; j < 100; j++, i++)
                cr_decode(src[i % blocks], len[i % blocks], out, P ? P : i % 2 ? 12 : 14);
        while (clock() - t < CLOCKS_PER_SEC / 8);
        r = i / ((double)(clock() - t) / CLOCKS_PER_SEC);
        best = r > best ? r : best;
    }
    printf("  %-36s %8.0f blocks/s%s\n", what, best, best < 10000 ? "  below 10000" : "");
    checks++;
    if (best < 10000 && !slow_ok)
        failures++;
}

static void speed(int slow_ok)
{
    enum { POOL = 2000 };
    static u8 *src[POOL];
    static unsigned len[POOL];
    const u8 *one = k.src;
    char name[80];
    for (int i = 0; i < POOL; i++) { /* as a fuzzer's: valid and damaged, of both sizes; half the noise */
        if (i % 4 == 0)
            random_block(i % 8 ? 12 : 14);
        len[i] = k.len;
        src[i] = malloc(k.len);
        memcpy(src[i], k.src, k.len);
        if (i % 4)
            src[i][(unsigned)rand() % k.len] ^= (u8)(1u << rand() % 8);
    }
    speed_of("valid and damaged blocks, mixed", (const u8 *const *)src, len, POOL, 0, 0);
    for (int i = 0; i < POOL; i++)
        free(src[i]);
    for (unsigned P = 12; P <= 14; P += 2) {
        int kib = 1 << (P - 10);
        begin(P, 1, 9), fill(), finish();
        sprintf(name, "%2d KiB, literals only, deltas", kib);
        check(name, VALID), speed_of(name, &one, &k.len, 1, P, slow_ok);
        begin(P, 1, 9), k.escape = 1, seq(NULL, 1, 4, 0, 0);
        while (k.q < 1u << P)
            seq(NULL, 0, 1u << P > k.q + 7 ? 4 : (1u << P) - k.q, 3, 1);
        finish();
        sprintf(name, "%2d KiB, matches of 4 bytes", kib);
        check(name, VALID), speed_of(name, &one, &k.len, 1, P, slow_ok);
        begin(P, 1, 9), seq(NULL, 20, 4, 0, 0);
        while (k.q + 30 < 1u << P)
            seq(NULL, 1 + (unsigned)rand() % 4, 4 + (unsigned)rand() % 8, 2, 8);
        fill(), finish();
        sprintf(name, "%2d KiB, short sequences, deltas", kib);
        check(name, VALID), speed_of(name, &one, &k.len, 1, P, slow_ok);
    }
}

static int seeds(const char *dir)
{
    for (int i = 0; i < 300; i++) {
        char name[300];
        FILE *f;
        do
            random_block(i % 2 ? 12 : 14);
        while (k.len > 4000);
        snprintf(name, sizeof name, "%s/seed%d", dir, i);
        f = fopen(name, "wb");
        if (!f || fwrite(k.src, 1, k.len, f) != k.len || fclose(f))
            return 1;
    }
    return 0;
}

static void lens_01(unsigned P)
{
    u8 none[1] = {0}, *out = malloc(16384);
    examples();
    check_bytes("len 0", none, 0, P, INVALID, NULL);
    check_bytes("len 1", none, 1, P, INVALID, NULL);
    delta_by_hand();
    for (unsigned p = 0; p < 40; p++)
        if (p != 12 && p != 14)
            checks++, failures += cr_decode(none, 1, out, p) != -1;
    free(out);
}

/* test GROUP P [SHARD SHARDS] | test seeds DIR, for the fuzzer | test random COUNT SEED | test speed [slow_ok] */
int main(int argc, char **argv)
{
    static const struct {
        const char *name;
        void (*run)(unsigned P);
    } groups[] = {{"examples", lens_01}, {"header", header}, {"streams", streams}, {"offsets", offsets},
                  {"lengths", lengths},  {"tokens", tokens}, {"limits", limits},   {"endings", endings},
                  {"deltas", deltas}};
    const char *part = argc > 1 ? argv[1] : "";

    ref_init();
    srand(argc > 3 ? (unsigned)atoi(argv[3]) : 1);
    for (size_t i = 0; i < sizeof groups / sizeof *groups; i++)
        if (!strcmp(part, groups[i].name) && (argc == 3 || argc == 5)) {
            if (argc == 5)
                shard = (unsigned)atoi(argv[3]), shards = (unsigned)atoi(argv[4]);
            groups[i].run((unsigned)atoi(argv[2]));
        }
    if (!strcmp(part, "seeds") && argc == 3)
        return seeds(argv[2]);
    if (!strcmp(part, "random") && argc == 4)
        random_blocks(atoi(argv[2]));
    if (!strcmp(part, "speed"))
        speed(argc > 2);
    if (!checks)
        return 2;
    printf("%s: %s %s %s %s: %d checks, %d failed\n", failures ? "FAILED" : "ok", argv[0], part,
           argc > 2 ? argv[2] : "", argc > 3 ? argv[3] : "", checks, failures);
    return failures != 0;
}
