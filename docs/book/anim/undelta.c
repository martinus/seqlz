// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * undelta.c: the data of the animation "undelta" in chapter 13. The page of counters of pages.h, whose
 * literals are stored as deltas, decoded by the real seqlz_decompress(), with a hook on the stores of
 * undelta8(). Prints, as JSON, the first two sequences and the first W bytes of the page step by step:
 * the deltas as the slow path's copy left them, for the fast path as they are in the scratch, which it
 * reads them from, after each undelta8(), after the slow path's last bytes and the matches. Fails if the
 * decoder took another path than the text says.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <linux/unaligned.h> /* before the hook below renames its store */

#include "pages.h"
#include "seqlz.h"

/* every undelta8() of the decoder: where it stored, the page before the store and the 8 bytes stored */
#define W 56U
#define MAX_HOOK 16U
static u8* hook_dst;
static unsigned int n_hook, hook_at[MAX_HOOK];
static u8 hook_before[MAX_HOOK][W], hook_val[MAX_HOOK][8];

/* func: the matches with an offset below 8 store 8 bytes at a time, too */
static void hook_le64(const char* func, u64 v, void* p) {
    unsigned long at = (unsigned long)p - (unsigned long)hook_dst;

    if (at < W && n_hook < MAX_HOOK && !strcmp(func, "undelta8")) {
        hook_at[n_hook] = (unsigned int)at;
        memcpy(hook_before[n_hook], hook_dst, W);
        put_unaligned_le64(v, hook_val[n_hook]);
        n_hook++;
    }
    put_unaligned_le64(v, p);
}

#define put_unaligned_le64(v, p) hook_le64(__func__, v, p)
#include "seqlz_decompress.c"

struct seq {
    unsigned int pos, ll, ml, off;
};
static struct seq seqs[SEQLZ_MAX_SEQUENCES];
static unsigned int n_seqs;

static int fail(const char* what) {
    fprintf(stderr, "undelta.c: %s\n", what);
    exit(1);
}

/* one step: what the page holds, the kind of each byte, and the bytes the step works on */
enum { EMPTY, DELTA, SPARE, LIT, MATCH };
static u8 cur_b[W], cur_c[W];
static unsigned int n_frames;

static void frame(const char* kind, unsigned int seq, unsigned int at, unsigned int n, int src) {
    unsigned int i;

    printf(
        "%s{\"kind\":\"%s\",\"seq\":%u,\"at\":%u,\"n\":%u,\"src\":%d,\"b\":[", n_frames++ ? "," : "", kind, seq, at, n, src);
    for (i = 0; i < W; i++)
        printf("%s%d", i ? "," : "", cur_c[i] == EMPTY ? -1 : cur_b[i]);
    printf("],\"c\":[");
    for (i = 0; i < W; i++)
        printf("%s%u", i ? "," : "", cur_c[i]);
    printf("]}");
}

int main(void) {
    static u8 page[SEQLZ_BLOCK_SIZE], comp[SEQLZ_COMPRESS_BOUND], out[SEQLZ_BLOCK_SIZE];
    static u64 wrkmem[(SEQLZ_MEM_DECOMPRESS + 7) / 8];
    const u8* scratch = (const u8*)wrkmem;
    static struct seqlz_state st;
    unsigned int n, i, h = 0, s, k, dist, lit = 0, end;

    counter_page(page);
    n = seqlz_compress(page, comp, &st);
    if (!(get_unaligned_le16(comp) & SEQLZ_LIT_CODED) || !(comp[2] & SEQLZ_LIT_DELTA))
        fail("the page's literals are not stored as deltas");
    /* the sequences, as the matcher finds them */
    {
        static struct seqlz_sequence found[SEQLZ_MAX_SEQUENCES];
        unsigned int pos = 0;

        n_seqs = seqlz_find(&st, page, found);
        for (i = 0; i < n_seqs; i++) {
            seqs[i] = (struct seq){pos, found[i].literals, found[i].match, found[i].offset};
            pos += found[i].literals + found[i].match;
        }
    }
    if (n_seqs < 3 || seqs[0].pos || seqs[1].pos != seqs[0].ll + seqs[0].ml || seqs[1].pos + 16 + 4 > W)
        fail("the first two sequences do not fit the figure");
    /* the first takes the slow path, with a length value; the second the fast path, without */
    if (seqs[0].ll < SEQLZ_LL_CAP || seqs[1].ll >= SEQLZ_LL_CAP || seqs[1].ml >= SEQLZ_ML_CAP + SEQLZ_MIN_MATCH)
        fail("the sequences' paths differ from the figure's");
    /* both their deltas are to the byte 8 before: at the page's start, and after an offset of 4 */
    dist = seqlz_delta_dist(1);
    if (seqs[0].off != 4 || seqs[1].off != 4 || dist != 8 || seqlz_delta_dist(4) != dist || seqs[0].ll % 8 == 0)
        fail("the first two sequences are not as the figure says");
    memset(wrkmem, 0xaa, sizeof(wrkmem));
    hook_dst = out;
    if (seqlz_decompress(comp, n, out, wrkmem) || memcmp(out, page, SEQLZ_BLOCK_SIZE))
        fail("the page does not decode to itself");
    /*
     * the decoder's undelta8() calls in the first W bytes: the first sequence's from byte
     * SEQLZ_DELTA_PLAIN on, as long as 8 literals are left, then copy_undelta_fast()'s two at the second
     * sequence, whatever its nl
     */
    for (k = SEQLZ_DELTA_PLAIN; k + 8 <= seqs[0].ll; k += 8)
        if (h >= n_hook || hook_at[h++] != k)
            fail("the first sequence's deltas are not undone 8 at a time from byte 16 on");
    for (k = 0; k < 16; k += 8)
        if (h >= n_hook || hook_at[h++] != seqs[1].pos + k)
            fail("the second sequence is not copy_undelta_fast()'s two undelta8()");
    if (h != n_hook)
        fail("more undelta8() than the figure shows");

    printf("{\"dist\":%u,\"plain\":%u,\"w\":%u,\"seqs\":[", dist, SEQLZ_DELTA_PLAIN, W);
    for (s = 0; s < 2; s++)
        printf(
            "%s{\"pos\":%u,\"ll\":%u,\"ml\":%u,\"off\":%u}", s ? "," : "", seqs[s].pos, seqs[s].ll, seqs[s].ml, seqs[s].off);
    printf("],\"frames\":[");
    h = 0;
    for (s = 0; s < 2; s++) {
        const unsigned int pos = seqs[s].pos, ll = seqs[s].ll;

        /*
         * the slow path's copy: what the page held at the first undelta8() of the sequence, the deltas and past
         * them; the fast path does not copy, so its 16 bytes are the scratch's
         */
        end = s == 0 ? (ll + 15) / 16 * 16 : pos + 16;
        for (i = pos; i < end; i++) {
            cur_b[i] = scratch[lit + i - pos];
            cur_c[i] = i < pos + ll ? DELTA : SPARE;
            if (s == 0 && cur_b[i] != hook_before[h][i])
                fail("the copy is not the decoder's literals");
        }
        frame(s == 0 ? "copy" : "load", s, pos, end - pos, -1);
        k = 0;
        if (pos < SEQLZ_DELTA_FROM) {
            k = SEQLZ_DELTA_PLAIN;
            for (i = pos; i < pos + k; i++) {
                cur_c[i] = LIT;
                if (cur_b[i] != page[i])
                    fail("one of the first literals is not stored as it is");
            }
            frame("keep", s, pos, k, -1);
        }
        for (; h < n_hook && hook_at[h] < pos + ll + seqs[s].ml; h++) {
            unsigned int at = hook_at[h];

            for (i = 0; i < 8; i++) {
                cur_b[at + i] = hook_val[h][i];
                if (cur_c[at + i] == DELTA)
                    cur_c[at + i] = LIT;
                else if (cur_c[at + i] == EMPTY)
                    cur_c[at + i] = SPARE;
            }
            k = at + 8 - pos;
            frame("word", s, at, 8, (int)(at - dist));
        }
        /* the slow path's byte loop: fewer than 8 literals, the first one and the others in a step each */
        for (end = k + 1; k < ll; end = ll) {
            unsigned int from = k;

            for (; k < end; k++) {
                if ((u8)(cur_b[pos + k] ^ cur_b[pos + k - dist]) != out[pos + k])
                    fail("a byte of the byte loop is not its delta xor the byte before");
                cur_b[pos + k] = out[pos + k];
                cur_c[pos + k] = LIT;
            }
            frame("byte", s, pos + from, k - from, (int)(pos + from - dist));
        }
        for (i = pos; i < pos + ll; i++)
            if (cur_b[i] != page[i])
                fail("a literal is not the page's after its sequence");
        /* the match after the literals, over the bytes copied past them */
        for (i = pos + ll; i < pos + ll + seqs[s].ml && i < W; i++) {
            cur_b[i] = out[i];
            cur_c[i] = MATCH;
        }
        frame("match", s, pos + ll, seqs[s].ml, (int)(pos + ll - seqs[s].off));
        lit += ll;
    }
    for (i = 0; i < W; i++)
        if (cur_c[i] == EMPTY || cur_c[i] == SPARE || cur_b[i] != page[i])
            fail("the figure's last step is not the page");
    printf("]}\n");
    return 0;
}
