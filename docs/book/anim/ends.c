// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * ends.c: chapter 16's page compressed as seqlz_compress() does. A receiver around encode_seq() records
 * after each sequence the two ends (lit and p), the accumulator's count, the bits the sequence added and
 * what they were, how far before the literals the bytes are that their deltas are to, and which bytes
 * the sequence wrote outside the page's bytes: the literal copies past lit and the flush's store below
 * p, found by running the sequence on two copies of dst whose free room holds 0x00 and 0xff. Then what
 * encoder_finish() does. Fails if the block is not what seqlz_compress() writes, or if the bits do not add
 * up. The matcher of seqlz_match.h calls rec_emit() here, as seqlz_harness.c has it call its recorder.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pages.h"
#include "raw.h"
#include "seqlz_encoder.h"

#define CAP SEQLZ_COMPRESS_BOUND

/* what one sequence did; positions as offsets in dst */
struct rec {
    unsigned int ll, ml, off, cls, tok, tlen, esc, obits, llbits, mlbits, flushes;
    unsigned int dist; /* 0: the first bytes of the page, whose deltas are to 0 */
    long lit, p, cnt, wr_hi, wr_lo, bits;
};

struct run {
    struct seqlz_encoder e;
    const u8* page;
    u8* d;
    unsigned int n;
    struct rec r[SEQLZ_MAX_SEQUENCES];
};

static u8 probe_a[CAP], probe_b[CAP];
/* the bitstream of raw_block(), byte 0 first */
static const u8* ref_bs;
static unsigned int ref_bs_len;

static long bits_out(const struct run* R) {
    return (long)(R->d + CAP - R->e.p) * 8 + (long)R->e.cnt;
}

/* the bits of one put of a length value, as put_len_value() puts them */
static unsigned int len_bits(unsigned int v) {
    unsigned int extra, len, s = seqlz_len_symbol(v, &extra) & (ENC_LEN_SYMBOLS - 1U);

    enc_code(seqlz_tables.enc.value[s], &len);
    return len + extra;
}

/* runs encode_seq() on a copy of the encoder and of dst whose free room holds fill */
static void probe(const struct run* R, u8* buf, u8 fill, const u8* in, unsigned int ll, unsigned int ml, unsigned int off) {
    struct seqlz_encoder c = R->e;

    memcpy(buf, R->d, CAP);
    c.p = buf + (R->e.p - R->d);
    c.lit = buf + (R->e.lit - R->d);
    memset(c.lit, fill, (size_t)(c.p - c.lit));
    encode_seq(&c, in, ll, ml, off);
}

static void rec_emit(struct run* R, const u8* in, unsigned int ll, unsigned int ml, unsigned int off) {
    struct rec* r = &R->r[R->n];
    long before = bits_out(R), lo = R->e.lit - R->d, hi = R->e.p - R->d, i;

    memset(r, 0, sizeof(*r));
    r->ll = ll;
    r->ml = ml;
    r->dist = in - R->page < SEQLZ_DELTA_FROM ? 0 : seqlz_delta_dist(R->e.last);
    /* the last sequence, without a match, has no token and no bits */
    if (ml) {
        r->off = off;
        r->cls = seqlz_off_class(off, R->e.last);
        r->tok = seqlz_token(ll, ml, r->cls);
        r->esc = seqlz_default_lengths.token[r->tok] == 0;
        enc_code(seqlz_tables.enc.token[r->tok], &r->tlen);
        r->obits = SEQLZ_RAW_BITS(r->cls);
        r->llbits = ll >= SEQLZ_LL_CAP ? len_bits(ll - SEQLZ_LL_CAP) : 0;
        r->mlbits = ml - 4 >= SEQLZ_ML_CAP ? len_bits(ml - 4 - SEQLZ_ML_CAP) : 0;
        r->flushes = ll >= SEQLZ_LL_CAP ? 2 : 1;
    }
    /* which bytes of the free room the sequence writes: a byte that differs from one fill */
    probe(R, probe_a, 0x00, in, ll, ml, off);
    probe(R, probe_b, 0xff, in, ll, ml, off);
    /*
     * the literals' copies write up to 16 bytes past lit, the flushes below p; the bytes of the deltas,
     * ENC_REF_AT behind the literals, are written the same way and not recorded
     */
    r->wr_hi = lo;
    r->wr_lo = hi;
    for (i = lo; i < lo + (long)ENC_REF_AT; i++)
        if (probe_a[i] != 0x00 || probe_b[i] != 0xff)
            r->wr_hi = i + 1;
    for (i = hi; i-- > lo + (long)ENC_REF_AT + ll + 16;)
        if (probe_a[i] != 0x00 || probe_b[i] != 0xff)
            r->wr_lo = i;
    encode_seq(&R->e, in, ll, ml, off);
    r->lit = R->e.lit - R->d;
    r->p = R->e.p - R->d;
    r->cnt = (long)R->e.cnt;
    r->bits = bits_out(R) - before;
    /*
     * From p to the end of dst are the bitstream's final bytes, byte 0 last; the byte below p
     * holds the top cnt bits of the next one and zeros
     */
    for (i = 0; i < (long)CAP - r->p; i++)
        if (i >= (long)ref_bs_len || R->d[CAP - 1 - i] != ref_bs[i]) {
            fprintf(stderr, "ends.c: sequence %u: byte %ld of the bitstream\n", R->n, i);
            exit(1);
        }
    if (r->cnt && R->d[r->p - 1] != (ref_bs[i] & (0xff00U >> r->cnt & 0xffU))) {
        fprintf(stderr, "ends.c: sequence %u: the byte below p\n", R->n);
        exit(1);
    }
    if (r->bits != (long)(r->tlen + r->obits + r->llbits + r->mlbits) || (r->esc && r->tlen <= SEQLZ_ESCAPE_BITS)) {
        fprintf(stderr,
                "ends.c: sequence %u: %ld bits, the parts say %u\n",
                R->n,
                r->bits,
                r->tlen + r->obits + r->llbits + r->mlbits);
        exit(1);
    }
    R->n++;
}

/* the matcher, with rec_emit() for encode_seq() */
#define seqlz_encoder run
#define encode_seq rec_emit
#include "seqlz_match.h"
#undef encode_seq
#undef seqlz_encoder

/* seqlz_compress() up to encoder_finish(), with rec_emit() around encode_seq() */
static void run(struct run* R, struct seqlz_state* st, const u8* page, u8* dst) {
    memset(R, 0, sizeof(*R));
    R->page = page;
    R->d = dst;
    encoder_init(&R->e, page, dst);
    seqlz_match_block((u16*)st, page, R);
}

static void print_recs(const struct run* R) {
    unsigned int i;

    printf("\"seq\":[");
    for (i = 0; i < R->n; i++) {
        const struct rec* r = &R->r[i];

        printf("%s[%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%ld,%ld,%ld,%u,%ld,%ld,%ld]",
               i ? "," : "",
               r->ll,
               r->ml,
               r->off,
               r->cls,
               r->tok,
               r->tlen,
               r->esc,
               r->obits,
               r->llbits,
               r->mlbits,
               r->flushes,
               r->lit,
               r->p,
               r->cnt,
               r->dist,
               r->wr_hi,
               r->wr_lo,
               r->bits);
    }
    printf("]");
}

int main(void) {
    static u8 page[SEQLZ_BLOCK_SIZE], raw[CAP], ref[CAP], dst[CAP];
    static struct seqlz_state st;
    static struct run R;
    unsigned int ref_len, len, n_lit, out;

    slab_page(page);
    ref_bs_len = raw_block(page, raw);
    n_lit = get_unaligned_le16(raw);
    ref_bs = raw + SEQLZ_HEADER + n_lit;
    ref_bs_len -= SEQLZ_HEADER + n_lit;
    ref_len = seqlz_compress(page, ref, &st);
    if (!(get_unaligned_le16(ref) & SEQLZ_LIT_CODED) || ref[2] & SEQLZ_LIT_DELTA) {
        fprintf(stderr, "ends.c: the page's literals are not coded as they are\n");
        return 1;
    }

    run(&R, &st, page, dst);
    out = ref_len - ref_bs_len;
    printf("{\"cap\":%u,\"header\":%u,\"lit_header\":%u,\"ref_at\":%u,\"ref_max\":%u,\"n\":%u,\"p_seq\":%ld,\"cnt_seq\":%lu,"
           "\"n_lit\":%u,\"out\":%u,\"bytes\":%u,",
           (unsigned int)CAP,
           SEQLZ_HEADER,
           SEQLZ_LIT_HEADER(seqlz_size_bits(n_lit)),
           ENC_REF_AT,
           ENC_REF_MAX,
           R.n,
           (long)(R.e.p - dst),
           R.e.cnt,
           n_lit,
           out,
           ref_bs_len);
    print_recs(&R);
    if (R.e.lit != dst + SEQLZ_HEADER + n_lit || memcmp(dst + SEQLZ_HEADER, raw + SEQLZ_HEADER, n_lit)) {
        fprintf(stderr, "ends.c: dst does not have the page's literals\n");
        return 1;
    }
    len = encoder_finish(&R.e, page, dst, (u8*)&st);
    if (len != ref_len || memcmp(dst, ref, len) || memcmp(dst + out, ref_bs, ref_bs_len)) {
        fprintf(stderr, "ends.c: the block is not what seqlz_compress() writes\n");
        return 1;
    }
    printf(",");
    /* the literals, the bitstream, byte 0 first, and the block */
    array("lits", raw + SEQLZ_HEADER, n_lit);
    printf(",");
    array("bs", ref_bs, ref_bs_len);
    printf(",");
    array("block", ref, ref_len);
    printf(",\"len\":%u}\n", ref_len);
    return 0;
}
