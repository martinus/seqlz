/*
 * Tests from seqlz.rst: its example, blocks made by hand for its rules, and
 * random and damaged blocks compared with the reference decoder.
 *
 * Every block is decoded from a buffer of exactly len bytes into one of exactly
 * 2^p bytes, so that AddressSanitizer sees any access outside.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../cr_decode.h"
#include "ref.h"

static int checks, failures;

#define CHECK(cond)                                                      \
    do {                                                                 \
        checks++;                                                        \
        if (!(cond)) {                                                   \
            failures++;                                                  \
            printf("FAIL %s:%d (%s): %s\n", __FILE__, __LINE__, __func__, #cond); \
        }                                                                \
    } while (0)

static unsigned char got[16384]; /* the output of the last valid block */

/* Decodes with both decoders, checks that they agree, returns the result. */
static int decode(const unsigned char *src, size_t len, unsigned p)
{
    size_t block = (size_t)1 << p;
    unsigned char *in = malloc(len ? len : 1);
    unsigned char *out = malloc(block), *expect = malloc(block);

    if (!in || !out || !expect)
        exit(2);
    if (len)
        memcpy(in, src, len);
    int r = cr_decode(len ? in : NULL, len, out, p);
    int rr = ref_decode(in, len, expect, p);

    CHECK(r == 0 || r == -1);
    CHECK(r == rr);
    if (r == 0 && rr == 0) {
        CHECK(memcmp(out, expect, block) == 0);
        memcpy(got, out, block);
    }
    free(in);
    free(out);
    free(expect);
    return r;
}

/* ---- writing blocks ---- */

struct writer {
    unsigned char data[1 << 17];
    size_t bits;
};

static void put(struct writer *w, unsigned v, unsigned n)
{
    while (n--) {
        if (w->bits % 8 == 0)
            w->data[w->bits / 8] = 0;
        w->data[w->bits / 8] |= (unsigned char)((v >> n & 1) << (7 - w->bits % 8));
        w->bits++;
    }
}

static void put_code(struct writer *w, struct code c)
{
    put(w, c.bits, c.len);
}

static size_t bytes(const struct writer *w)
{
    return (w->bits + 7) / 8;
}

static void put_value(struct writer *w, unsigned v)
{
    if (v < 16) {
        put_code(w, val_code[v]);
        return;
    }
    unsigned b = 4;

    while (v >> (b + 1))
        b++;
    put_code(w, val_code[b + 12]);
    put(w, v - (1u << b), b);
}

/* One sequence: x are the offset bits of class c. */
struct seq {
    unsigned ll, ml, c, x;
    int escape; /* send the token escaped even if it has a code */
};

static void put_seq(struct writer *w, struct seq s, unsigned p)
{
    unsigned offbits[6] = {0, 1, 8, p, 5, 8};
    unsigned mlf = s.ml - 4 < 31 ? s.ml - 4 : 31;
    unsigned token = (s.ll < 15 ? s.ll : 15) | mlf << 4 | s.c << 9;

    if (s.escape || !tok_code[token].len) {
        put_code(w, tok_code[3072]);
        put(w, token, 12);
    } else {
        put_code(w, tok_code[token]);
    }
    put(w, s.x, offbits[s.c]);
    if (s.ll >= 15)
        put_value(w, s.ll - 15);
    if (mlf == 31)
        put_value(w, s.ml - 35);
}

static unsigned char block_buf[1 << 17];
static struct writer streams[8], seqbits;

static unsigned width(size_t n)
{
    size_t m = ((n + 7) / 8 * 10 + 7) / 8;
    unsigned w = 0;

    while ((size_t)1 << w <= m)
        w++;
    return w;
}

static void encode_streams(const unsigned char *lits, size_t n, unsigned k)
{
    for (unsigned j = 0; j < 8; j++)
        streams[j].bits = 0;
    for (size_t i = 0; i < n; i++)
        put_code(&streams[i % 8], lit_code[k][lits[i]]);
}

/* Coded layout from the streams as they are, with the sizes s. Returns len. */
static size_t join_coded(size_t n, unsigned t, const unsigned *s, const struct writer *b)
{
    unsigned w = width(n);
    size_t at = 3 + w;

    block_buf[0] = n & 0xff;
    block_buf[1] = (unsigned char)(0x80 | n >> 8);
    block_buf[2] = (unsigned char)t;
    memset(block_buf + 3, 0, w);
    for (unsigned j = 0; j < 8; j++)
        for (unsigned i = 0; i < w; i++)
            block_buf[3 + (j * w + i) / 8] |= (unsigned char)((s[j] >> i & 1) << (j * w + i) % 8);
    for (unsigned j = 0; j < 8; j++) {
        size_t have = bytes(&streams[j]);

        memset(block_buf + at, 0, s[j]);
        memcpy(block_buf + at, streams[j].data, have < s[j] ? have : s[j]);
        at += s[j];
    }
    memcpy(block_buf + at, b->data, bytes(b));
    return at + bytes(b);
}

/* t < 0: raw literals. Writes block_buf from lits and seqbits, returns len. */
static size_t join(const unsigned char *lits, size_t n, int t)
{
    if (t < 0) {
        block_buf[0] = n & 0xff;
        block_buf[1] = (unsigned char)(n >> 8);
        memcpy(block_buf + 2, lits, n);
        memcpy(block_buf + 2 + n, seqbits.data, bytes(&seqbits));
        return 2 + n + bytes(&seqbits);
    }
    unsigned s[8];

    encode_streams(lits, n, (unsigned)t & 7);
    for (unsigned j = 0; j < 8; j++)
        s[j] = (unsigned)bytes(&streams[j]);
    return join_coded(n, (unsigned)t, s, &seqbits);
}

static size_t make(unsigned p, const unsigned char *lits, size_t n, int t,
                   const struct seq *seqs, size_t nseq)
{
    seqbits.bits = 0;
    for (size_t i = 0; i < nseq; i++)
        put_seq(&seqbits, seqs[i], p);
    return join(lits, n, t);
}

/* ---- the example of seqlz.rst ---- */

static void test_example(void)
{
    static const unsigned char small[9] = {0x02, 0, 0x61, 0x62, 0x33, 0xf2, 0xfe, 0xfb, 0x60};
    static const unsigned char large[9] = {0x02, 0, 0x61, 0x62, 0x33, 0xf2, 0xff, 0xff, 0x6c};

    for (int k = 0; k < 2; k++) {
        unsigned p = k ? 14 : 12;

        CHECK(decode(k ? large : small, 9, p) == 0);
        for (size_t i = 0; i < (size_t)1 << p; i++)
            if (got[i] != "ab"[i % 2]) {
                CHECK(0 && "ab repeated");
                break;
            }
    }
    /* the codes the example states */
    CHECK(tok_code[3072].len == 4 && tok_code[3072].bits == 3);
    CHECK(val_code[23].len == 7 && val_code[23].bits == 0x7e);
    CHECK(val_code[25].len == 8 && val_code[25].bits == 0xff);
    /* each example block is not a block of the other size */
    CHECK(decode(small, 9, 14) == -1);
    CHECK(decode(large, 9, 12) == -1);
    /* every prefix of it is invalid */
    for (size_t len = 0; len < 9; len++)
        CHECK(decode(small, len, 12) == -1);
}

/* ---- layout ---- */

static unsigned char abc[16385];

static void test_raw_layout(void)
{
    for (unsigned p = 12; p <= 14; p += 2) {
        size_t block = (size_t)1 << p;

        /* literals only: n = BLOCK and no bits */
        size_t len = make(p, abc, block, -1, NULL, 0);

        CHECK(len == 2 + block);
        CHECK(decode(block_buf, len, p) == 0 && memcmp(got, abc, block) == 0);
        CHECK(decode(block_buf, len - 1, p) == -1); /* 2 + n > len */
        block_buf[len] = 0;
        CHECK(decode(block_buf, len + 1, p) == -1); /* 8 bits left */
        len = make(p, abc, block + 1, -1, NULL, 0); /* n > BLOCK */
        CHECK(decode(block_buf, len, p) == -1);
    }
    static const unsigned char empty[2] = {0, 0};

    CHECK(decode(empty, 2, 12) == -1); /* n = 0 */
}

static void test_coded_layout(void)
{
    for (unsigned p = 12; p <= 14; p += 2) {
        size_t block = (size_t)1 << p;

        for (int t = 0; t < 16; t++) {
            size_t len = make(p, abc, block, t, NULL, 0);
            int r = decode(block_buf, len, p);

            CHECK(r == 0);
            /* without matches the first 16 are plain, then x = 8 */
            if (r == 0 && t < 8)
                CHECK(memcmp(got, abc, block) == 0);
            if (r == 0 && t >= 8) {
                unsigned char want[16384];

                for (size_t i = 0; i < block; i++)
                    want[i] = i < 16 ? abc[i] : abc[i] ^ want[i - 8];
                CHECK(memcmp(got, want, block) == 0);
            }
            CHECK(decode(block_buf, len - 1, p) == -1);
            block_buf[2] = (unsigned char)(t + 16);
            CHECK(decode(block_buf, len, p) == -1); /* t > 15 */
        }
    }
}

static void test_coded_min_len(void)
{
    /* 2 literals and one match: consistent, but below 17 bytes */
    struct seq s = {2, 4094, 1, 1, 0};
    size_t len = make(12, (const unsigned char *)"ab", 2, 0, &s, 1);

    CHECK(len < 17);
    CHECK(decode(block_buf, len, 12) == -1);
    /* the same literals raw are valid */
    len = make(12, (const unsigned char *)"ab", 2, -1, &s, 1);
    CHECK(decode(block_buf, len, 12) == 0);

    /* just long enough: more literals until len is 17 */
    int seen16 = 0, seen17 = 0;

    for (unsigned first = 0; first < 20; first++)
        for (unsigned n = 1; n < 15; n++) {
            struct seq q = {n, 4096 - n, 2, 1, 0};

            len = make(12, abc + first, n, 0, &q, 1);
            int r = decode(block_buf, len, 12);

            CHECK(r == (len >= 17 ? 0 : -1));
            seen16 |= len == 16;
            seen17 |= len == 17;
        }
    CHECK(seen16 && seen17);
}

/* n literals and a match that fills the block, coded with table 0 */
static void test_streams(void)
{
    for (unsigned n = 1; n <= 40; n++) {
        /* offset 1, long enough whatever n is */
        struct seq q = {n, 4096 - n, 2, 1, 0};
        struct writer *b = &seqbits;
        unsigned s[8], good[8];
        size_t len;

        b->bits = 0;
        put_seq(b, q, 12);
        put(b, 0, 0);
        encode_streams(abc, n, 0);
        for (unsigned j = 0; j < 8; j++)
            good[j] = (unsigned)bytes(&streams[j]);
        len = join_coded(n, 0, good, b);
        if (len < 17)
            continue;
        CHECK(decode(block_buf, len, 12) == 0 && memcmp(got, abc, n) == 0);

        for (unsigned j = 0; j < 8; j++) {
            memcpy(s, good, sizeof s);
            if (s[j] + 1 < 1u << width(n)) {
                s[j]++; /* a byte of zeros too many, or a stream without literals */
                len = join_coded(n, 0, s, b);
                CHECK(decode(block_buf, len, 12) == -1);
            }
            if (good[j]) {
                memcpy(s, good, sizeof s);
                s[j]--; /* the codes don't fit */
                len = join_coded(n, 0, s, b);
                CHECK(decode(block_buf, len, 12) == -1);
            }
            size_t pad = streams[j].bits % 8;

            if (pad) {
                streams[j].data[streams[j].bits / 8] ^= 1; /* last bit of the byte */
                len = join_coded(n, 0, good, b);
                CHECK(decode(block_buf, len, 12) == -1);
                streams[j].data[streams[j].bits / 8] ^= 1;
            }
        }
        /* sizes that point past len */
        memset(s, 0, sizeof s);
        s[0] = (1u << width(n)) - 1;
        len = join_coded(n, 0, s, b);
        CHECK(decode(block_buf, 3 + width(n) + s[0] - 1, 12) == -1);
    }
}

/* ---- sequences ---- */

/* Decodes literals "0123..." with the sequences, returns the result. */
static int run(unsigned p, size_t n, const struct seq *s, size_t nseq)
{
    static unsigned char lits[16384];

    for (size_t i = 0; i < sizeof lits; i++)
        lits[i] = (unsigned char)('0' + i % 10);
    size_t len = make(p, lits, n, -1, s, nseq);

    return decode(block_buf, len, p);
}

static void test_tokens(void)
{
    /* every token, escaped and not, as the first sequence */
    for (unsigned token = 0; token < 3072; token++) {
        unsigned ll = token & 15, mlf = token >> 4 & 31, c = token >> 9;

        for (int escape = 0; escape < 2; escape++) {
            struct seq s = {ll, mlf + 4, c, c == 1 || c == 2 ? 1 : 0, escape};

            /* classes 3 to 5 with offset 0 here, so invalid */
            if (c == 3)
                s.x = 1;
            if (c == 4 || c == 5)
                s.x = 1; /* offset 8 */
            size_t n = ll + (4096 - ll - s.ml);
            int off = c == 0 ? 1 : c == 1 ? 2 : c >= 4 ? 8 : 1;

            CHECK(run(12, n, &s, 1) == (off <= (int)ll ? 0 : -1));
        }
    }
    /* escaped numbers from 3072 on are invalid */
    for (unsigned token = 3072; token < 4096; token++) {
        seqbits.bits = 0;
        put_code(&seqbits, tok_code[3072]);
        put(&seqbits, token, 12);
        put(&seqbits, 0, 32);
        size_t len = join(abc, 100, -1);

        CHECK(decode(block_buf, len, 12) == -1);
    }
}

static void test_offsets(void)
{
    for (unsigned p = 12; p <= 14; p += 2) {
        unsigned block = 1u << p;

        /* classes 1 to 5 with offset bits 0 */
        for (unsigned c = 1; c <= 5; c++) {
            struct seq s = {14, block - 14, c, 0, 0};

            CHECK(run(p, 14, &s, 1) == -1);
        }
        /* offset = |out| is valid, |out| + 1 is not */
        static const unsigned scale[6] = {0, 2, 1, 1, 8, 8};
        static const unsigned max_x[6] = {0, 1, 255, 0, 31, 255};

        for (unsigned c = 1; c <= 5; c++) {
            unsigned max = c == 3 ? block - 1 : max_x[c];

            for (unsigned x = 1; x <= max; x += x < 40 || x + 40 > max ? 1 : 97) {
                unsigned off = x * scale[c];

                if (off >= block - 4)
                    continue;
                struct seq ok = {off, block - off, c, x, 0};
                struct seq bad = {off - 1, block - off + 1, c, x, 0};

                CHECK(run(p, off, &ok, 1) == 0);
                CHECK(got[off] == got[0] && got[block - 1] == got[block - 1 - off]);
                CHECK(run(p, off - 1, &bad, 1) == -1);
            }
        }
        /* class 0 first: the last offset is 1 */
        struct seq first = {1, block - 1, 0, 0, 0};
        struct seq none = {0, block, 0, 0, 0};

        CHECK(run(p, 1, &first, 1) == 0 && got[block - 1] == '0');
        CHECK(run(p, 0, &none, 1) == -1);
        /* class 0 later: the offset of the sequence before */
        struct seq two[2] = {{3, 4, 2, 3, 0}, {1, block - 8, 0, 0, 0}};

        CHECK(run(p, 4, two, 2) == 0);
        CHECK(memcmp(got, "01201203203", 11) == 0);
    }
}

static void test_overlap(void)
{
    struct seq s = {1, 10, 2, 1, 0};

    /* '0', 10 more of it, then the literals left */
    CHECK(run(12, 4096 - 10, &s, 1) == 0);
    CHECK(memcmp(got, "0000000000012345", 16) == 0);
    for (unsigned off = 1; off <= 14; off++)
        for (unsigned ml = 4; ml <= 80; ml++) {
            struct seq q = {off, ml, 2, off, 0};

            CHECK(run(12, 4096 - ml, &q, 1) == 0);
            for (unsigned i = off; i < off + ml; i++)
                if (got[i] != '0' + (i % off) % 10) {
                    CHECK(0 && "overlapping match");
                    break;
                }
        }
}

static void test_lengths(void)
{
    for (unsigned p = 12; p <= 14; p += 2) {
        unsigned block = 1u << p;

        /* the largest ll that is needed, and around each range of VAL */
        for (unsigned ll = 14; ll <= block - 4; ll += ll < 8300 && (ll & (ll + 1)) > 40 ? 13 : 1) {
            struct seq s = {ll, block - ll, 2, 1, 0};

            CHECK(run(p, ll, &s, 1) == 0);
        }
        struct seq big = {block - 4, 4, 2, 1, 0};

        CHECK(run(p, block - 4, &big, 1) == 0);

        /* ll > n - used */
        struct seq much = {21, block - 21, 2, 1, 0};

        CHECK(run(p, 20, &much, 1) == -1);
        /* ml > BLOCK - |out| */
        struct seq far = {4, block - 3, 2, 1, 0};

        CHECK(run(p, 4, &far, 1) == -1);
        /* ll > BLOCK - |out| with enough literals: after it 8 bytes of room */
        struct seq room[2] = {{1, block - 9, 2, 1, 0}, {9, 4, 2, 1, 0}};

        CHECK(run(p, 20, room, 2) == -1);
        /* more literals left than room, then any token */
        struct seq over[2] = {{1, block - 1, 2, 1, 0}, {0, 4, 2, 1, 0}};

        CHECK(run(p, 5, over, 1) == -1);
        CHECK(run(p, 5, over, 2) == -1);
    }
    /* symbols 24 and 25 in 4 KiB: too long, as ll and as ml */
    for (unsigned v = 4096; v < 16384; v += 4095) {
        struct seq a = {15 + v, 4, 2, 1, 0}, m = {1, 35 + v, 2, 1, 0};

        CHECK(run(12, 100, &a, 1) == -1);
        CHECK(run(12, 100, &m, 1) == -1);
    }
}

static void test_end(void)
{
    for (unsigned ml = 4; ml < 600; ml++) {
        struct seq s = {4, ml, 2, 4, 0};
        size_t len = make(12, abc, 4096 - ml, -1, &s, 1);
        size_t pad = seqbits.bits % 8;

        CHECK(decode(block_buf, len, 12) == 0);
        CHECK(decode(block_buf, len - 1, 12) == -1); /* a bit past the end */
        block_buf[len] = 0;
        CHECK(decode(block_buf, len + 1, 12) == -1); /* a byte too many */
        if (pad)
            for (unsigned i = 0; i < 8 - pad; i++) {
                block_buf[len - 1] ^= (unsigned char)(1 << i);
                CHECK(decode(block_buf, len, 12) == -1);
                block_buf[len - 1] ^= (unsigned char)(1 << i);
            }
    }
}

static void test_deltas(void)
{
    /* t = 8: table 0, e = 1. Stored bytes 1, 2, 3, ... */
    unsigned char lits[64], want[64];

    for (unsigned i = 0; i < 64; i++)
        lits[i] = (unsigned char)(i + 1);

    /* q = 0: 16 plain, then x = 8 as the last offset is 1 */
    struct seq a = {20, 4076, 2, 1, 0};
    size_t len = make(12, lits, 20, 8, &a, 1);

    CHECK(decode(block_buf, len, 12) == 0);
    memcpy(want, lits, 16);
    for (unsigned p = 16; p < 20; p++)
        want[p] = lits[p] ^ want[p - 8];
    CHECK(memcmp(got, want, 20) == 0);

    /*
     * A match with offset 16, then literals at q = 24 >= 8: all deltas with
     * x = 16. Then offset 3, not a multiple of 8: x = 8.
     */
    struct seq b[3] = {{16, 8, 4, 2, 0}, {4, 4, 2, 3, 0}, {20, 4096 - 24 - 8 - 20, 2, 1, 0}};

    len = make(12, lits, 40, 8, b, 3);
    CHECK(decode(block_buf, len, 12) == 0);
    memcpy(want, lits, 16);
    memcpy(want + 16, want, 8);
    for (unsigned p = 24; p < 28; p++)
        want[p] = lits[p - 8] ^ want[p - 16];
    for (unsigned p = 28; p < 32; p++)
        want[p] = want[p - 3];
    for (unsigned p = 32; p < 52; p++)
        want[p] = lits[p - 12] ^ want[p - 8];
    CHECK(memcmp(got, want, 52) == 0);

    /* a run from q = 7 has 16 plain ones, from q = 8 none */
    for (unsigned q = 7; q <= 8; q++) {
        struct seq c[2] = {{1, q - 1, 2, 1, 0}, {20, 4096 - q - 20, 2, 1, 0}};

        len = make(12, lits, 21, 8, c, 2);
        CHECK(decode(block_buf, len, 12) == 0);
        memset(want, 1, q);
        for (unsigned p = q; p < q + 20; p++)
            want[p] = q < 8 && p < q + 16 ? lits[1 + p - q] : lits[1 + p - q] ^ want[p - 8];
        CHECK(memcmp(got, want, q + 20) == 0);
    }
}

/* ---- random blocks ---- */

static uint64_t seed = 1;

static unsigned rnd(unsigned n)
{
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return (unsigned)(seed % n);
}

/* A length, mostly small, at most max. */
static unsigned rnd_len(unsigned max)
{
    unsigned v = rnd(16) ? rnd(20) : rnd(8) ? rnd(300) : rnd(max + 1);

    return v < max ? v : max;
}

/* A random block that follows the rules, except len >= 17 may not hold. */
static size_t random_block(unsigned p)
{
    static unsigned char lits[16384];
    unsigned block = 1u << p, o = 0, n = 0, last = 1;
    int t = rnd(3) ? (int)rnd(16) : -1;

    seqbits.bits = 0;
    for (;;) {
        unsigned room = block - o;

        if (room < 4 || (o > 0 && !rnd(200))) {
            n += room;
            break;
        }
        struct seq s = {rnd_len(room - 4), 0, 0, 0, !rnd(20)};

        if (o + s.ll == 0)
            s.ll = 1;
        unsigned at = o + s.ll, off;

        s.ml = 4 + rnd_len(block - at - 4);
        for (;;) {
            s.c = rnd(6);
            s.x = 0;
            switch (s.c) {
            case 0: off = last; break;
            case 1: s.x = 1; off = 2; break;
            case 2: s.x = 1 + rnd(rnd(2) ? 16 : 255); off = s.x; break;
            case 3: s.x = 1 + rnd(at); off = s.x; break;
            case 4: s.x = 1 + rnd(31); off = s.x * 8; break;
            default: s.x = 1 + rnd(255); off = s.x * 8; break;
            }
            if (off <= at && off < block)
                break;
        }
        put_seq(&seqbits, s, p);
        n += s.ll;
        o = at + s.ml;
        last = off;
        if (o == block)
            break;
    }
    unsigned range = rnd(2) ? 256 : 4;

    for (unsigned i = 0; i < n; i++)
        lits[i] = (unsigned char)rnd(range);
    return join(lits, n, t);
}

static void test_random(int rounds)
{
    static unsigned char copy[1 << 17];

    for (int r = 0; r < rounds; r++) {
        unsigned p = rnd(4) ? 12 : 14;
        size_t len = random_block(p);
        int coded = block_buf[1] >> 7;

        CHECK(decode(block_buf, len, p) == (coded && len < 17 ? -1 : 0));
        memcpy(copy, block_buf, len);
        for (int i = 0; i < 20; i++) {
            size_t l = len;

            memcpy(block_buf, copy, len);
            switch (rnd(4)) {
            case 0: /* flip bits, often in the header */
                for (unsigned k = 0; k <= rnd(3); k++)
                    block_buf[rnd(2) && len > 20 ? rnd(20) : rnd((unsigned)len)] ^=
                        (unsigned char)(1 << rnd(8));
                break;
            case 1:
                l = rnd((unsigned)len + 1);
                break;
            case 2:
                for (l = len; l < len + 1 + rnd(20); l++)
                    block_buf[l] = rnd(2) ? 0 : (unsigned char)rnd(256);
                break;
            default: /* damage a run */
                for (size_t k = rnd((unsigned)len), e = k + 1 + rnd(30); k < e && k < len; k++)
                    block_buf[k] = (unsigned char)rnd(256);
                break;
            }
            decode(block_buf, l, p);
        }
    }
}

static void test_noise(int rounds)
{
    static unsigned char buf[20000];

    for (int r = 0; r < rounds; r++) {
        size_t len = rnd(rnd(50) ? 100 : sizeof buf);

        for (size_t i = 0; i < len; i++)
            buf[i] = (unsigned char)rnd(256);
        if (len >= 3 && rnd(2)) {
            buf[1] &= 0x90;
            buf[2] &= 0x0f;
        }
        decode(buf, len, rnd(2) ? 12 : 14);
    }
}

/* Writes random valid blocks as seed inputs for tests/fuzz.c. */
static int write_seeds(const char *dir)
{
    for (int i = 0; i < 400; i++) {
        unsigned p = i & 1 ? 14 : 12;
        size_t len = random_block(p);
        char name[512];

        snprintf(name, sizeof name, "%s/seed%03d", dir, i);
        FILE *f = fopen(name, "wb");

        if (!f)
            return 1;
        fputc(p == 14, f);
        fwrite(block_buf, 1, len, f);
        fclose(f);
    }
    return 0;
}

int main(int argc, char **argv)
{
    ref_init();
    for (size_t i = 0; i < sizeof abc; i++)
        abc[i] = (unsigned char)((i * 7 + i / 11) % 251);

    if (argc == 3 && !strcmp(argv[1], "--seeds"))
        return write_seeds(argv[2]);

    test_example();
    test_raw_layout();
    test_coded_layout();
    test_coded_min_len();
    test_streams();
    test_tokens();
    test_offsets();
    test_overlap();
    test_lengths();
    test_end();
    test_deltas();
    test_random(3000);
    test_noise(100000);

    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
