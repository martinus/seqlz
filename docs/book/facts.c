// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * facts.c: the values that the code computes and the text quotes as {{key}}. Built with src/ and run
 * when the book is built, so that a change of the format or the tables changes the text too.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pages.h"
#include "raw.h"
#include "seqlz_compress_literals.c"

static int n_facts;

static void fact(const char* key, unsigned int v) {
    printf("%s\n\"%s\": %u", n_facts++ ? "," : "{", key, v);
}

/* the start page's page, 48 records, a text and zeros, as seqlz_compress() writes it */
static void page_facts(void) {
    static u8 page[SEQLZ_BLOCK_SIZE], dst[2 * SEQLZ_BLOCK_SIZE], out[SEQLZ_BLOCK_SIZE];
    static struct seqlz_sequence seq[SEQLZ_MAX_SEQUENCES];
    static u64 wrkmem[(SEQLZ_MEM_DECOMPRESS + 7) / 8];
    static struct seqlz_state st;
    unsigned int n, len, raw, i, lits = 0, copies, text, text_end;

    slab_page(page);
    for (text_end = SEQLZ_BLOCK_SIZE; !page[text_end - 1]; text_end--)
        ;
    text = 64 + 48 * 32;
    fact("page.records", text - 64);
    fact("page.text", text_end - text);
    fact("page.zeros", SEQLZ_BLOCK_SIZE - text_end);
    n = block_seqs(page, seq);
    for (i = 0; i < n; i++)
        lits += seq[i].literals;
    raw = raw_block(page, dst);
    copies = raw - SEQLZ_HEADER - lits;
    len = seqlz_compress(page, dst, &st);
    if (seqlz_decompress(dst, len, out, wrkmem) || memcmp(out, page, SEQLZ_BLOCK_SIZE) || seq[n - 1].match) {
        fprintf(stderr, "facts.c: the page does not come back\n");
        exit(1);
    }
    fact("page.len", len);
    fact("page.new", lits);
    fact("page.new_len", len - copies); /* the codes, the 8 sizes and the header */
    fact("page.rounds", (lits + SEQLZ_LIT_STREAMS - 1) / SEQLZ_LIT_STREAMS);
    fact("page.saved", raw - len);
    fact("page.copies", n - 1);
    fact("page.copies_len", copies);
    fact("page.last_copy", seq[n - 2].match);
}

int main(void) {
    static u8 page[SEQLZ_BLOCK_SIZE], dst[SEQLZ_COMPRESS_BOUND];
    static struct seqlz_state st;
    unsigned int k, coded = 0;
    char key[32];

    page_facts();
    ab_page(page);
    fact("ab.len", seqlz_compress(page, dst, &st));
    fact("tokens.all", SEQLZ_TOKEN_SYMBOLS);
    for (k = 0; k < SEQLZ_TOKEN_SYMBOLS; k++)
        coded += !!seqlz_default_lengths.token[k];
    fact("tokens.coded", coded);
    /* 1 new byte, a copy of 7, the last offset; and the one that the figure shows */
    fact("token.pointers", seqlz_default_lengths.token[seqlz_token(1, 7, 0)]);
    fact("token.2098", seqlz_default_lengths.token[seqlz_token(2, 7, 4)]);
    if (seqlz_token(2, 7, 4) != 2098)
        return 1;
    for (k = 0; k < SEQLZ_OFF_CLASSES; k++) {
        snprintf(key, sizeof key, "offset.%u", k);
        fact(key, SEQLZ_RAW_BITS(k));
    }
    fact("literals.saves", LIT_CODED_SAVES);
    fact("literals.sample", LIT_SAMPLE_STEP);
    printf("\n}\n");
    return 0;
}
