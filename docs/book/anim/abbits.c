// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * abbits.c: the page of ab, compressed by the real code, and the fields of its bitstream as
 * the decoder reads them: the token's code, the offset's bits, the match length value's code and its
 * extra bits, with what each means; the escape and the token's 12 bits when the token has no code. Fails
 * if the page is not what abbits.js tells: 2 raw literals, one sequence with a new offset and a match
 * length value, and the last sequence without bits.
 */
#include <stdio.h>

#include <linux/unaligned.h>

#include "pages.h"
#include "seqlz_internal.h"

static char tok_code[SEQLZ_TOKEN_SYMBOLS + 1][17], val_code[SEQLZ_LEN_SYMBOLS][17];

/*
 * The canonical code of each symbol from its length, as docs/format.md's "Prefix codes" gives them:
 * shorter codes first, those of one length by symbol. code[s] is "" for a symbol without a code.
 */
static void canonical(const unsigned char* len, unsigned int n, char (*code)[17]) {
    unsigned int count[17] = {0}, next[17] = {0}, c = 0, s, l, k;

    for (s = 0; s < n; s++)
        count[len[s]]++;
    count[0] = 0;
    for (l = 1; l <= 16; l++) {
        c = (c + count[l - 1]) << 1;
        next[l] = c;
    }
    for (s = 0; s < n; s++) {
        l = len[s];
        code[s][l] = 0;
        if (!l)
            continue;
        for (k = 0; k < l; k++)
            code[s][k] = (char)('0' + ((next[l] >> (l - 1 - k)) & 1));
        next[l]++;
    }
}

int main(void) {
    static u8 page[SEQLZ_BLOCK_SIZE], dst[SEQLZ_COMPRESS_BOUND], out[SEQLZ_BLOCK_SIZE];
    static u64 wrkmem[(SEQLZ_MEM_DECOMPRESS + 7) / 8];
    static struct seqlz_state st;
    static struct seqlz_sequence seq[SEQLZ_MAX_SEQUENCES];
    unsigned int len, n, cls, tok, extra, sym, v, k, n_lit;

    canonical(seqlz_default_lengths.token, SEQLZ_TOKEN_SYMBOLS + 1, tok_code);
    canonical(seqlz_default_lengths.value, SEQLZ_LEN_SYMBOLS, val_code);
    ab_page(page);
    len = seqlz_compress(page, dst, &st);
    if (seqlz_decompress(dst, len, out, wrkmem) || memcmp(out, page, SEQLZ_BLOCK_SIZE))
        return 1;
    n = seqlz_find(&st, page, seq);
    n_lit = get_unaligned_le16(dst);
    cls = seqlz_off_class(seq[0].offset, 1);
    tok = seqlz_token(seq[0].literals, seq[0].match, cls);
    v = seq[0].match - 4 - SEQLZ_ML_CAP;
    sym = seqlz_len_symbol(v, &extra);
    if (n != 2 || seq[1].literals != 0 || n_lit != 2 || cls == 0 || seq[0].literals >= SEQLZ_LL_CAP ||
        seq[0].match - 4U < SEQLZ_ML_CAP || extra == 0) {
        fprintf(stderr, "abbits.c: the page of ab is not what abbits.js tells\n");
        return 1;
    }
    printf("{\"bytes\":[");
    for (k = 0; k < len; k++)
        printf("%s%u", k ? "," : "", dst[k]);
    printf("],\"tok\":%u,", tok);
    if (seqlz_default_lengths.token[tok]) {
        printf("\"escCode\":\"\",\"tokCode\":\"%s\",", tok_code[tok]);
    } else {
        /* the escape's code, then the token's number in SEQLZ_ESCAPE_BITS plain bits */
        printf("\"escCode\":\"%s\",\"tokCode\":\"", tok_code[SEQLZ_ESCAPE]);
        for (k = SEQLZ_ESCAPE_BITS; k-- > 0;)
            putchar('0' + ((tok >> k) & 1));
        printf("\",");
    }
    /* sent: the offset bits as a number; the class multiplies it by 2 or 8 again, or not */
    printf("\"ll\":%u,\"cls\":%u,\"rawBits\":%u,\"sent\":%u,\"shift\":%u,\"off\":%u,",
           seq[0].literals,
           cls,
           SEQLZ_RAW_BITS(cls),
           seq[0].offset >> SEQLZ_OFF_SHIFT(cls),
           SEQLZ_OFF_SHIFT(cls),
           seq[0].offset);
    printf(
        "\"mlCode\":\"%s\",\"extra\":%u,\"extraVal\":%u,\"ml\":%u}\n", val_code[sym], extra, v - (1U << extra), seq[0].match);
    return 0;
}
