// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * delta.c: the facts of the literals stored as deltas, for chapters 4, 6, 7, 10, 11, 13 and 14. It includes
 * the codec's .c files to reach pick_table(), write_deltas(), code_streams() and copy_undelta_fast():
 *   delta.from, .plain, .saves     SEQLZ_DELTA_FROM, SEQLZ_DELTA_PLAIN, LIT_DELTA_SAVES
 *   delta.dist.<N>                 seqlz_delta_dist(N): how far back the delta's byte is after the offset N
 *   delta.ptr.*, delta.ctr.*       two worked blocks, chapter 9's page of pointers and chapter 13's page of
 *                                  counters: the sizes raw, coded and coded as deltas, the header, the first
 *                                  sequences with their literals, the bytes their deltas are to and the
 *                                  deltas, the sample's prices, and the values the literals have before and
 *                                  after
 *   delta.ptr.fast.*, delta.ctr.fast.*   copy_undelta_fast() on the second sequence
 *   delta.lane.<row>.<byte>        undelta8() byte by byte on 8 literals of the page of counters
 */
#include <stdarg.h>

#include "facts.h"
#include "seqlz_compress.c"
#include "seqlz_compress_literals.c"
#include "seqlz_decompress.c"
#include "seqlz_decompress_literals.c"

/* after seqlz_compress_literals.c, whose functions it calls */
#include "sample.h"

static char key_buf[128];

static const char* key(const char* fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(key_buf, sizeof key_buf, fmt, ap);
    va_end(ap);
    return key_buf;
}

static void fail(const char* what) {
    fprintf(stderr, "facts/delta.c: %s\n", what);
    exit(1);
}

static void fact_x64(const char* name, u64 v) {
    char buf[24];

    snprintf(buf, sizeof buf, "0x%016llx", (unsigned long long)v);
    fact_str(name, buf);
}

/* how many values n bytes have, and the 4 most frequent ones with how often each occurs */
static void values(const char* name, const char* what, const u8* p, unsigned int n) {
    unsigned int hist[256] = {0}, k, i, distinct = 0;
    char buf[8];

    for (k = 0; k < n; k++)
        distinct += hist[p[k]]++ == 0;
    fact_num(key("delta.%s.distinct.%s", name, what), distinct);
    for (i = 0; i < 4 && i < distinct; i++) {
        unsigned int best = 0;

        for (k = 1; k < 256; k++)
            if (hist[k] > hist[best])
                best = k;
        snprintf(buf, sizeof buf, "%02x", best);
        fact_str(key("delta.%s.top.%s.%u.byte", name, what, i), buf);
        fact_num(key("delta.%s.top.%s.%u.n", name, what, i), hist[best]);
        hist[best] = 0;
    }
}

/* the facts of one page whose literals the encoder stores as deltas */
static void page_facts(const char* name, void (*make)(u8*)) {
    static u8 page[SEQLZ_BLOCK_SIZE], lits[SEQLZ_BLOCK_SIZE], refs[SEQLZ_BLOCK_SIZE], deltas[SEQLZ_BLOCK_SIZE + 8];
    static u8 block[SEQLZ_COMPRESS_BOUND], raw[SEQLZ_COMPRESS_BOUND], buf[SEQLZ_BLOCK_SIZE];
    static u64 slots[SEQLZ_MEM_COMPRESS / 8];
    static struct seqlz_sequence seq[SEQLZ_MAX_SEQUENCES];
    unsigned int n, len, raw_len, bits_len, n_seqs, i, k, pos, at, last, width, first8 = 0;
    struct sample price;
    char hex[8];

    make(page);
    len = fact_compress(page, block, 1);
    raw_len = fact_compress(page, raw, 0);
    n_seqs = block_seqs(page, seq);
    n = block_literals(page, lits, refs);
    price = sample_literals(lits, refs, n);
    width = seqlz_size_bits(n);
    if (!(block[1] & 0x80U) || !(block[2] & SEQLZ_LIT_DELTA) || block[2] != price.picked.byte2)
        fail("the encoder does not store the page's literals as deltas");
    if (memcmp(raw + SEQLZ_HEADER, lits, n))
        fail("block_literals() has other literals than the block");
    fact_num(key("delta.%s.seqs", name), n_seqs);
    fact_num(key("delta.%s.n_lit", name), n);
    fact_num(key("delta.%s.len", name), len);
    fact_num(key("delta.%s.raw_len", name), raw_len);
    bits_len = raw_len - SEQLZ_HEADER - n;
    fact_num(key("delta.%s.bitstream", name), bits_len);

    /* the header */
    fact_hex(key("delta.%s.u16", name), block, 2);
    snprintf(hex, sizeof hex, "0x%02x", block[2]);
    fact_str(key("delta.%s.t", name), hex);
    fact_num(key("delta.%s.table", name), block[2] & ~SEQLZ_LIT_DELTA);
    fact_num(key("delta.%s.w", name), width);
    fact_num(key("delta.%s.header", name), SEQLZ_LIT_HEADER(width));
    fact_hex(key("delta.%s.head", name), block, SEQLZ_LIT_HEADER(width));

    /* the sample's prices in bytes, and the real bytes of the 8 streams */
    fact_num(key("delta.%s.sampled", name), price.sampled);
    fact_num(key("delta.%s.price.plain", name), price.plain.bytes);
    fact_num(key("delta.%s.price.deltas", name), price.delta.bytes);
    fact_num(key("delta.%s.price.table_plain", name), price.plain.byte2);
    fact_num(key("delta.%s.price.table_deltas", name), price.delta.byte2);
    for (i = 0; i < 2; i++) {
        static u8 d[SEQLZ_COMPRESS_BOUND];
        unsigned int byte2 = i ? price.delta.byte2 | SEQLZ_LIT_DELTA : price.plain.byte2, end;

        if (i) {
            /* write_deltas() writes over the bytes they are to */
            memcpy(deltas, refs, n);
            write_deltas(deltas, lits, n);
        }
        end = (unsigned int)(code_streams(d, i ? deltas : lits, n, (u8*)slots, byte2) - d);
        fact_num(key("delta.%s.coded.%s", name, i ? "deltas" : "plain"), end - SEQLZ_LIT_HEADER(width));
        /* the block with the literals coded as they are */
        if (!i)
            fact_num(key("delta.%s.plain_len", name), end + bits_len);
        else if (end + bits_len != len || memcmp(d, block, end))
            fail("the coded deltas are not those of the block");
    }
    for (k = 0; k < n; k++)
        if (deltas[k] != (lits[k] ^ refs[k]))
            fail("a delta is not the literal xor the byte it is to");
    fact_hex(key("delta.%s.plain", name), lits, 24);
    fact_hex(key("delta.%s.refs", name), refs, 24);
    fact_hex(key("delta.%s.deltas", name), deltas, 24);
    values(name, "plain", lits, n);
    values(name, "deltas", deltas, n);

    /* the first 4 sequences, at most 32 literals of each */
    for (i = 0, pos = 0, at = 0, last = 1; i < n_seqs; i++) {
        unsigned int ll = seq[i].literals, show = ll < 32 ? ll : 32;
        unsigned int kept = pos >= SEQLZ_DELTA_FROM ? 0 : ll < SEQLZ_DELTA_PLAIN ? ll : SEQLZ_DELTA_PLAIN;

        first8 += last % 8 == 0;
        if (i < 4) {
            fact_num(key("delta.%s.seq.%u.pos", name, i), pos);
            fact_num(key("delta.%s.seq.%u.ll", name, i), ll);
            fact_num(key("delta.%s.seq.%u.ml", name, i), seq[i].match);
            fact_num(key("delta.%s.seq.%u.off", name, i), seq[i].offset);
            fact_num(key("delta.%s.seq.%u.last", name, i), last);
            fact_num(key("delta.%s.seq.%u.dist", name, i), seqlz_delta_dist(last));
            fact_num(key("delta.%s.seq.%u.kept", name, i), kept);
            fact_num(key("delta.%s.seq.%u.at", name, i), at);
            fact_hex(key("delta.%s.seq.%u.lits", name, i), lits + at, show);
            fact_hex(key("delta.%s.seq.%u.refs", name, i), refs + at, show);
            fact_hex(key("delta.%s.seq.%u.deltas", name, i), deltas + at, show);
        }
        if (i == 1) {
            /* the second sequence as the fast path does it: the page up to it, and 16 bytes of deltas */
            memset(buf, 0, sizeof buf);
            memcpy(buf, page, pos);
            fact_hex(key("delta.%s.fast.before", name), deltas + at, 8);
            fact_hex(key("delta.%s.fast.ref", name), buf + pos - seqlz_delta_dist(last), 8);
            copy_undelta_fast(buf + pos, deltas + at, buf, last);
            fact_hex(key("delta.%s.fast.after", name), buf + pos, 8);
            if (ll >= SEQLZ_LL_CAP || memcmp(buf + pos, page + pos, ll))
                fail("copy_undelta_fast() does not give the page's bytes back");
        }
        pos += ll + seq[i].match;
        at += ll;
        last = seq[i].offset;
    }
    /* the sequences after an offset that is a multiple of 8: their distance is that offset */
    fact_num(key("delta.%s.seqs_last8", name), first8);
}

/* undelta8() on the 8 deltas at byte 16 of the page of counters, its first sequence's: the slow path */
static void lanes(void) {
    static u8 page[SEQLZ_BLOCK_SIZE], buf[SEQLZ_BLOCK_SIZE];
    static struct seqlz_sequence seq[SEQLZ_MAX_SEQUENCES];
    const unsigned int at = 16, dist = seqlz_delta_dist(1);
    unsigned int k;
    u64 a, b, d;
    char hex[8];

    counter_page(page);
    block_seqs(page, seq);
    if (seq[0].literals < at + 8)
        fail("the page of counters' first sequence does not hold the 8 literals");
    a = get_unaligned_le64(page + at);
    b = get_unaligned_le64(page + at - dist);
    d = a ^ b;
    memcpy(buf, page, at);
    put_unaligned_le64(d, buf + at);
    undelta8(buf + at, buf + at, dist);
    if (memcmp(buf, page, at + 8))
        fail("undelta8() does not give the 8 literals back");
    fact_num("delta.lane.at", at);
    fact_num("delta.lane.dist", dist);
    fact_x64("delta.lane.a", a);
    fact_x64("delta.lane.b", b);
    fact_x64("delta.lane.d", d);
    for (k = 0; k < 8; k++) {
        snprintf(hex, sizeof hex, "%02x", page[at + k]);
        fact_str(key("delta.lane.a.%u", k), hex);
        snprintf(hex, sizeof hex, "%02x", page[at - dist + k]);
        fact_str(key("delta.lane.b.%u", k), hex);
        snprintf(hex, sizeof hex, "%02x", (unsigned int)(d >> (8 * k)) & 255U);
        fact_str(key("delta.lane.d.%u", k), hex);
    }
}

int main(void) {
    static const unsigned int offsets[] = {1, 2, 4, 7, 8, 9, 12, 16, 24, 32, 100, 192};
    unsigned int k;

    fact_num("delta.from", SEQLZ_DELTA_FROM);
    fact_num("delta.plain", SEQLZ_DELTA_PLAIN);
    fact_num("delta.saves", LIT_DELTA_SAVES);
    for (k = 0; k < sizeof offsets / sizeof offsets[0]; k++)
        fact_num(key("delta.dist.%u", offsets[k]), seqlz_delta_dist(offsets[k]));
    lanes();
    page_facts("ptr", pointer_page);
    page_facts("ctr", counter_page);
    facts_end();
    return 0;
}
