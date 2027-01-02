// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * pages.c: the facts of the book's made-up pages (pages.h), compressed by the real code. For each
 * page P, with raw literals (raw.h) and as seqlz_compress() writes it, P.coded.*:
 *   P.len          bytes of the compressed page        P.lits     literals
 *   P.hex          the compressed page, if it has at most 64 bytes
 *   P.seqs         sequences, the last one included    P.tokens   sequences with a token
 *   P.escapes      escaped tokens                      P.values   length values
 *   P.b.bytes      the bitstream's bytes               P.b.hex    them, if at most 64
 *   P.b.bits       bits the sequences take             P.b.pad    bits of padding in the last byte
 *   P.b.bin        those bits as 0 and 1, if at most 256
 *   P.coded.len    the bytes of the block seqlz_compress() writes (= P.len if its literals are raw)
 *   P.coded.on     1 if its literals are coded         P.coded.delta  1 if they are deltas
 *   P.coded.t      byte 2 of a block with coded literals, as 0x0e, and its table, P.coded.set
 *   P.all_lits     1 if the matcher left so many literals that the whole page is literals
 *   P.find.seqs, P.find.lits   the matcher's sequences and their literals; the block's, above, are
 *                  others only where P.all_lits is 1
 */
#include "facts.h"

static unsigned int value_len(unsigned int v) {
    unsigned int extra, s = seqlz_len_symbol(v, &extra);

    return (seqlz_tables.enc.value[s] >> ENC_LEN_AT) + extra;
}

static void page_facts(const char* name, void (*make)(u8*)) {
    static u8 page[SEQLZ_BLOCK_SIZE], dst[2 * SEQLZ_BLOCK_SIZE];
    static struct seqlz_state st;
    static struct seqlz_sequence seq[SEQLZ_MAX_SEQUENCES];
    unsigned int len, n, i, last = 1, bits = 0, escapes = 0, values = 0, n_lit, b_bytes, coded, find_lits = 0;
    char key[64];

    make(page);
    len = fact_compress(page, dst, 0);
    n_lit = get_unaligned_le16(dst);
    b_bytes = len - SEQLZ_HEADER - n_lit;
    n = seqlz_find(&st, page, seq);
    for (i = 0; i < n; i++)
        find_lits += seq[i].literals;
#define K(suffix) (snprintf(key, sizeof key, "%s.%s", name, suffix), key)
    fact_num(K("find.seqs"), n);
    fact_num(K("find.lits"), find_lits);
    n = block_seqs(page, seq);
    for (i = 0; i + 1 < n; i++) {
        unsigned int cls = seqlz_off_class(seq[i].offset, last);
        unsigned int tok = seqlz_token(seq[i].literals, seq[i].match, cls);

        escapes += !seqlz_default_lengths.token[tok];
        bits += (seqlz_tables.enc.token[tok] >> ENC_LEN_AT) + SEQLZ_RAW_BITS(cls);
        if (seq[i].literals >= SEQLZ_LL_CAP) {
            bits += value_len(seq[i].literals - SEQLZ_LL_CAP);
            values++;
        }
        if (seq[i].match - 4U >= SEQLZ_ML_CAP) {
            bits += value_len(seq[i].match - 4U - SEQLZ_ML_CAP);
            values++;
        }
        last = seq[i].offset;
    }
    if ((bits + 7) / 8 != b_bytes) {
        fprintf(stderr, "facts/pages.c: %s: %u bits counted, the bitstream has %u bytes\n", name, bits, b_bytes);
        exit(1);
    }
    fact_num(K("len"), len);
    fact_num(K("lits"), n_lit);
    if (len <= 64)
        fact_hex(K("hex"), dst, len);
    fact_num(K("seqs"), n);
    fact_num(K("tokens"), n - 1);
    fact_num(K("escapes"), escapes);
    fact_num(K("values"), values);
    fact_num(K("b.bytes"), b_bytes);
    if (b_bytes <= 64)
        fact_hex(K("b.hex"), dst + SEQLZ_HEADER + n_lit, b_bytes);
    fact_num(K("b.bits"), bits);
    fact_num(K("b.pad"), 8 * b_bytes - bits);
    if (bits <= 256)
        fact_bits(K("b.bin"), dst + SEQLZ_HEADER + n_lit, 0, bits);
    coded = fact_compress(page, dst, 1);
    fact_num(K("coded.len"), coded);
    if (coded <= 256)
        fact_hex(K("coded.hex"), dst, coded);
    fact_num(K("coded.on"), dst[1] >> 7);
    fact_num(K("coded.delta"), (dst[1] & 0x80U) && (dst[2] & SEQLZ_LIT_DELTA));
    if (dst[1] & 0x80U) {
        char t[8];

        snprintf(t, sizeof t, "0x%02x", dst[2]);
        fact_str(K("coded.t"), t);
        fact_num(K("coded.set"), dst[2] & (SEQLZ_LIT_DELTA - 1U));
    }
    fact_num(K("all_lits"), n == 1);
#undef K
}

int main(void) {
    page_facts("ab", ab_page);
    page_facts("cat", cat_page);
    page_facts("second", second_page);
    page_facts("letters", letters_page);
    page_facts("slab", slab_page);
    page_facts("pointers", pointer_page);
    page_facts("words", words_page);
    page_facts("counter", counter_page);
    page_facts("base64", base64_page);
    facts_end();
    return 0;
}
