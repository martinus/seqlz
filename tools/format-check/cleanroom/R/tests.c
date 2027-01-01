/*
 * Tests for the seqlz decoder, built from seqlz.rst: its example, and blocks
 * made by hand for its rules, valid and invalid.
 *
 * A small bit writer and a canonical-code helper (mirroring "Prefix codes")
 * build the sequence bitstream and literal streams the way the spec reads
 * them, so blocks can be composed symbol by symbol.
 */
#include "seqlz.h"
#include "seqlz_tables.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BLOCK 4096

static int failures;
static int checks;

static void check(int cond, const char *name)
{
    checks++;
    if (!cond) {
        failures++;
        printf("FAIL: %s\n", name);
    }
}

/* ---- canonical code of a symbol, as in "Prefix codes" ---- */
static void canon_code(const unsigned char *len, int nsym, int sym,
                       unsigned *code, int *clen)
{
    int maxlen = 0, i, l, c, count[32] = {0}, first[32], rank = 0;
    for (i = 0; i < nsym; i++)
        if (len[i] > maxlen)
            maxlen = len[i];
    for (i = 0; i < nsym; i++)
        if (len[i])
            count[len[i]]++;
    c = 0;
    for (l = 1; l <= maxlen; l++) {
        first[l] = c;
        c = (c + count[l]) << 1;
    }
    l = len[sym];
    for (i = 0; i < sym; i++)
        if (len[i] == l)
            rank++;
    *code = first[l] + rank;
    *clen = l;
}

/* ---- bit writer, most significant bit first ---- */
typedef struct {
    unsigned char buf[8192];
    size_t nbits;
} bitw;

static void bw_init(bitw *w) { memset(w, 0, sizeof(*w)); }

static void bw_bit(bitw *w, int bit)
{
    if (bit)
        w->buf[w->nbits >> 3] |= (unsigned char)(1 << (7 - (w->nbits & 7)));
    w->nbits++;
}

static void bw_bits(bitw *w, unsigned v, int n)
{
    int i;
    for (i = n - 1; i >= 0; i--)
        bw_bit(w, (v >> i) & 1);
}

static void bw_sym(bitw *w, const unsigned char *len, int nsym, int sym)
{
    unsigned code;
    int clen;
    canon_code(len, nsym, sym, &code, &clen);
    bw_bits(w, code, clen);
}

static size_t bw_bytes(const bitw *w) { return (w->nbits + 7) >> 3; }

/* value() of a length value (VAL), given the raw value v */
static void bw_value(bitw *w, const unsigned char *len, int nsym, long v)
{
    if (v < 16) {
        bw_sym(w, len, nsym, (int)v);
    } else {
        int b = 0;
        while ((1L << (b + 1)) <= v)
            b++;
        bw_sym(w, len, nsym, b + 12);
        bw_bits(w, (unsigned)(v - (1L << b)), b);
    }
}

/* write a token, escaped if it has no code of its own */
static void bw_token(bitw *w, unsigned token)
{
    if (token < 3072 && seqlz_tok_len[token] != 0) {
        bw_sym(w, seqlz_tok_len, 3073, (int)token);
    } else {
        bw_sym(w, seqlz_tok_len, 3073, 3072); /* escape */
        bw_bits(w, token, 12);
    }
}

/* ---- tests ---- */

static void test_example(void)
{
    unsigned char in[] = {0x02, 0x00, 0x61, 0x62, 0x33, 0xf2, 0xff, 0xfb, 0x60};
    unsigned char out[BLOCK];
    int r = cr_decode(in, sizeof(in), out);
    int ok = (r == 0);
    size_t i;
    for (i = 0; i < BLOCK && ok; i++)
        ok = out[i] == ((i & 1) ? 0x62 : 0x61);
    check(ok, "example block decodes to ab*2048");
}

/* raw all-literals block: n = BLOCK, no bitstream */
static void test_raw_all_literals(void)
{
    unsigned char in[2 + BLOCK];
    unsigned char out[BLOCK];
    size_t i;
    int r, ok;
    in[0] = BLOCK & 0xff;
    in[1] = (BLOCK >> 8) & 0xff; /* n = 4096, raw */
    for (i = 0; i < BLOCK; i++)
        in[2 + i] = (unsigned char)(i * 7 + 3);
    r = cr_decode(in, sizeof(in), out);
    ok = (r == 0);
    for (i = 0; i < BLOCK && ok; i++)
        ok = out[i] == (unsigned char)(i * 7 + 3);
    check(ok, "raw all-literals block");
}

/* raw: one literal 'A', then a match off=1 ml=4095 filling the block */
static void test_raw_one_match(void)
{
    unsigned char in[64];
    unsigned char out[BLOCK];
    bitw w;
    size_t pos, nb, i;
    int r, ok;
    unsigned token = 1u | (31u << 4) | (2u << 9); /* ll=1, mlf=31, class 2 */

    bw_init(&w);
    bw_token(&w, token);
    bw_bits(&w, 1, 8);                    /* class 2: read(8) = off = 1 */
    bw_value(&w, seqlz_val_len, 24, 4060); /* ml = 35 + 4060 = 4095 */
    nb = bw_bytes(&w);

    in[0] = 1;
    in[1] = 0; /* n = 1, raw */
    in[2] = 'A';
    pos = 3;
    memcpy(in + pos, w.buf, nb);
    pos += nb;

    r = cr_decode(in, pos, out);
    ok = (r == 0);
    for (i = 0; i < BLOCK && ok; i++)
        ok = out[i] == 'A';
    check(ok, "raw one literal + 4095 match");
}

/* A block of 24 coded literals, lits[] as they are stored, with byte 2 = t, then a match with off = 1
 * that fills the rest. 24 literals: m = (3 * 10 + 7) div 8 = 4, so w = 3. bad_size makes stream 0 one byte
 * too long. Returns the built length. */
static size_t build_coded(unsigned char *buf, const unsigned char *lits, int t, int bad_size)
{
    bitw lit, seq;
    size_t pos, i, nb, s;
    unsigned S = 0;
    int j;

    memset(buf, 0, 256);
    buf[0] = 24;
    buf[1] = 0x80; /* h = 0x8000 + 24, coded, n = 24 */
    buf[2] = (unsigned char)t;
    pos = 3 + 3;
    for (j = 0; j < 8; j++) {
        bw_init(&lit);
        for (i = (size_t)j; i < 24; i += 8)
            bw_sym(&lit, seqlz_lit_len[t & 7], 256, lits[i]);
        s = bw_bytes(&lit);
        memcpy(buf + pos, lit.buf, s);
        if (bad_size && j == 0)
            s += 1; /* wrong size: codes do not end in the last byte */
        S |= (unsigned)s << (j * 3);
        pos += s;
    }
    for (i = 0; i < 3; i++)
        buf[3 + i] = (unsigned char)(S >> (i * 8));

    /* ll = 24 (15 + 9) copies the literals, then a match with off = 1 fills the
     * other 4072 bytes: class 2, off read(8) */
    bw_init(&seq);
    bw_token(&seq, 15u | (31u << 4) | (2u << 9));
    bw_bits(&seq, 1, 8);                  /* off = 1 */
    bw_value(&seq, seqlz_val_len, 24, 24 - 15);
    bw_value(&seq, seqlz_val_len, 24, 4096 - 24 - 35); /* ml = 4072 */
    nb = bw_bytes(&seq);
    memcpy(buf + pos, seq.buf, nb);
    return pos + nb;
}

static void test_coded_one_match(void)
{
    unsigned char buf[256], lits[24];
    unsigned char out[BLOCK];
    int t;
    memset(lits, 'A', sizeof(lits));
    for (t = 0; t < 8; t++) {
        size_t len = build_coded(buf, lits, t, 0);
        int r = cr_decode(buf, len, out);
        int ok = (r == 0);
        size_t i;
        for (i = 0; i < BLOCK && ok; i++)
            ok = out[i] == 'A';
        check(ok, "coded literals + match");
    }
}

static void test_coded_bad_stream_size(void)
{
    unsigned char buf[256], lits[24];
    unsigned char out[BLOCK];
    memset(lits, 'A', sizeof(lits));
    size_t len = build_coded(buf, lits, 0, 1); /* stream size too large */
    int r = cr_decode(buf, len, out);
    check(r == -1, "coded stream whose codes do not end in last byte is invalid");
}

/* ---- invalid blocks ---- */

static void test_invalids(void)
{
    unsigned char out[BLOCK];
    {
        unsigned char in[1] = {0};
        check(cr_decode(in, 1, out) == -1, "len < 2 invalid");
    }
    {
        check(cr_decode(NULL, 0, out) == -1, "len 0 invalid");
    }
    {
        /* raw, n = 4097 > BLOCK */
        unsigned char in[4] = {0x01, 0x10, 0, 0}; /* n = 0x1001 = 4097 */
        check(cr_decode(in, 4, out) == -1, "n > BLOCK invalid");
    }
    {
        /* raw, 2 + n > len */
        unsigned char in[3] = {0x05, 0x00, 'A'}; /* n = 5 but only 1 literal */
        check(cr_decode(in, 3, out) == -1, "raw 2+n > len invalid");
    }
    {
        /* coded, len < 16 */
        unsigned char in[15];
        memset(in, 0, sizeof(in));
        in[0] = 0x01;
        in[1] = 0x80;
        check(cr_decode(in, 15, out) == -1, "coded len < 16 invalid");
    }
    {
        /* coded, t above 15, on a block that is valid without that bit */
        unsigned char buf[256], lits[24];
        size_t len;
        memset(lits, 'A', sizeof(lits));
        len = build_coded(buf, lits, 0, 0);
        buf[2] = 0x10;
        check(cr_decode(buf, len, out) == -1, "t = 16 invalid");
        buf[2] = 0x80;
        check(cr_decode(buf, len, out) == -1, "t = 128 invalid");
    }
    {
        /* example block with a trailing bit set in the final byte */
        unsigned char in[] = {0x02, 0x00, 0x61, 0x62,
                              0x33, 0xf2, 0xff, 0xfb, 0x61};
        check(cr_decode(in, sizeof(in), out) == -1,
              "nonzero trailing bit invalid");
    }
    {
        /* example block with an extra zero byte: a whole byte left over */
        unsigned char in[] = {0x02, 0x00, 0x61, 0x62,
                              0x33, 0xf2, 0xff, 0xfb, 0x60, 0x00};
        check(cr_decode(in, sizeof(in), out) == -1,
              "a full byte of leftover bits invalid");
    }
    {
        /* example truncated by one byte: needs a bit past the end */
        unsigned char in[] = {0x02, 0x00, 0x61, 0x62, 0x33, 0xf2, 0xff, 0xfb};
        check(cr_decode(in, sizeof(in), out) == -1,
              "truncated bitstream invalid");
    }
}

/* first match offset larger than its ll: off > |out| */
static void test_first_offset_too_large(void)
{
    unsigned char in[64];
    unsigned char out[BLOCK];
    bitw w;
    size_t pos, nb;
    unsigned token = 1u | (31u << 4) | (2u << 9); /* ll=1, mlf=31, class 2 */

    bw_init(&w);
    bw_token(&w, token);
    bw_bits(&w, 2, 8); /* off = 2, but only 1 byte written -> off > |out| */
    bw_value(&w, seqlz_val_len, 24, 4060);
    nb = bw_bytes(&w);
    in[0] = 1;
    in[1] = 0;
    in[2] = 'A';
    pos = 3;
    memcpy(in + pos, w.buf, nb);
    pos += nb;
    check(cr_decode(in, pos, out) == -1, "first match off > |out| invalid");
}

/* offset 0 (class 2 read(8) = 0) is invalid */
static void test_offset_zero(void)
{
    unsigned char in[64];
    unsigned char out[BLOCK];
    bitw w;
    size_t pos, nb;
    unsigned token = 1u | (31u << 4) | (2u << 9);

    bw_init(&w);
    bw_token(&w, token);
    bw_bits(&w, 0, 8); /* off = 0 -> invalid */
    bw_value(&w, seqlz_val_len, 24, 4060);
    nb = bw_bytes(&w);
    in[0] = 1;
    in[1] = 0;
    in[2] = 'A';
    pos = 3;
    memcpy(in + pos, w.buf, nb);
    pos += nb;
    check(cr_decode(in, pos, out) == -1, "offset 0 invalid");
}

/* a block whose match overruns the block end: ml > BLOCK - |out| */
static void test_match_too_long(void)
{
    unsigned char in[64];
    unsigned char out[BLOCK];
    bitw w;
    size_t pos, nb;
    unsigned token = 1u | (31u << 4) | (2u << 9);

    bw_init(&w);
    bw_token(&w, token);
    bw_bits(&w, 1, 8);
    bw_value(&w, seqlz_val_len, 24, 4061); /* ml = 4096 > 4095 available */
    nb = bw_bytes(&w);
    in[0] = 1;
    in[1] = 0;
    in[2] = 'A';
    pos = 3;
    memcpy(in + pos, w.buf, nb);
    pos += nb;
    check(cr_decode(in, pos, out) == -1, "match past block end invalid");
}

/* delta literals: e = 1, coded table 0: 24 literals, then a match that fills the
 * rest. The sequence starts at byte 0, so the first 16 are as they are, and the
 * other 8 are deltas to the byte 8 before, as last is 1. */
static void test_delta_roundtrip(void)
{
    unsigned char buf[256];
    unsigned char out[BLOCK];
    size_t i;
    unsigned char want[24], stored[24];
    for (i = 0; i < 24; i++) {
        want[i] = (unsigned char)(10 * i + 3);
        stored[i] = i < 16 ? want[i] : (unsigned char)(want[i] ^ want[i - 8]);
    }
    size_t len = build_coded(buf, stored, 8, 0); /* t = 8: e = 1, table 0 */
    int r = cr_decode(buf, len, out);
    int ok = (r == 0);
    for (i = 0; i < 24 && ok; i++)
        ok = out[i] == want[i];
    /* the match copies byte 23 (off=1) forward */
    for (i = 24; i < BLOCK && ok; i++)
        ok = out[i] == want[23];
    check(ok, "delta literals decode with the deltas undone");
}

static void test_perf(void)
{
    unsigned char in[] = {0x02, 0x00, 0x61, 0x62, 0x33, 0xf2, 0xff, 0xfb, 0x60};
    unsigned char out[BLOCK];
    long i, iters = 200000;
    clock_t t0 = clock();
    volatile int sink = 0;
    for (i = 0; i < iters; i++)
        sink ^= cr_decode(in, sizeof(in), out);
    clock_t t1 = clock();
    double sec = (double)(t1 - t0) / CLOCKS_PER_SEC;
    double rate = sec > 0 ? iters / sec : 0;
    printf("perf: %ld blocks in %.3f s = %.0f blocks/s\n", iters, sec, rate);
    check(rate >= 10000.0, "decodes at least 10000 blocks/s");
    (void)sink;
}

int main(void)
{
    test_example();
    test_raw_all_literals();
    test_raw_one_match();
    test_coded_one_match();
    test_coded_bad_stream_size();
    test_invalids();
    test_first_offset_too_large();
    test_offset_zero();
    test_match_too_long();
    test_delta_roundtrip();
    test_perf();

    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
