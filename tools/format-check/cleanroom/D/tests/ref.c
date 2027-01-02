#include "ref.h"

#include "lengths.h"

enum { TOK = 8, VAL = 9 };

static struct {
    const uint8_t *len;
    unsigned symbols, count[16], first[16], code[3073];
    short by_code[12][2048]; /* [length][number] -> symbol, or -1 */
} tab[10];

void ref_init(void)
{
    for (int t = 0; t < 10; t++) {
        tab[t].len = t == TOK ? TOK_LEN : t == VAL ? VAL_LEN : LIT_LEN + 256 * t;
        tab[t].symbols = t == TOK ? 3073 : t == VAL ? 26 : 256;
        for (int l = 0; l < 12; l++)
            for (int c = 0; c < 2048; c++)
                tab[t].by_code[l][c] = -1;
        for (int l = 0; l < 16; l++)
            tab[t].count[l] = 0;
        for (unsigned s = 0; s < tab[t].symbols; s++)
            if (tab[t].len[s])
                tab[t].count[tab[t].len[s]]++;
        tab[t].first[1] = 0;
        for (int l = 2; l < 16; l++)
            tab[t].first[l] = (tab[t].first[l - 1] + tab[t].count[l - 1]) * 2;
        for (unsigned l = 1; l < 12; l++) {
            unsigned number = tab[t].first[l];
            for (unsigned s = 0; s < tab[t].symbols; s++)
                if (tab[t].len[s] == l) {
                    tab[t].by_code[l][number] = (short)s;
                    tab[t].code[s] = number++;
                }
        }
    }
}

unsigned ref_code(int t, unsigned symbol, unsigned *bits)
{
    *bits = tab[t].len[symbol];
    return tab[t].code[symbol];
}

typedef struct {
    const unsigned char *p;
    long size, i; /* size in bytes, i the next bit */
    int bad;      /* a bit past the end was needed */
} reader;

static unsigned bit(reader *r)
{
    unsigned x;
    if (r->i / 8 >= r->size) {
        r->bad = 1;
        return 0;
    }
    x = (r->p[r->i / 8] >> (7 - r->i % 8)) & 1;
    r->i++;
    return x;
}

static unsigned read_(reader *r, unsigned n)
{
    unsigned x = 0;
    while (n--)
        x = x * 2 + bit(r);
    return x;
}

static unsigned symbol(reader *r, int t)
{
    unsigned number = 0;
    for (int l = 1; l < 12 && !r->bad; l++) {
        number = number * 2 + bit(r);
        if (tab[t].by_code[l][number] >= 0)
            return (unsigned)tab[t].by_code[l][number];
    }
    r->bad = 1;
    return 0;
}

static unsigned value(reader *r)
{
    unsigned s = symbol(r, VAL);
    return s < 16 ? s : (1u << (s - 12)) + read_(r, s - 12);
}

static int rest_ok(reader *r)
{
    if (r->bad || r->size * 8 - r->i >= 8)
        return 0;
    while (r->i < r->size * 8)
        if (bit(r))
            return 0;
    return 1;
}

int ref_decode(const unsigned char *src, size_t slen, unsigned char *out, unsigned P)
{
    static unsigned char lits[16384];
    long len = (long)slen, BLOCK = 1L << P, n, used = 0, pos = 0, last = 1, start;
    int coded, e = 0;
    reader B = {0, 0, 0, 0};

    if (len < 2)
        return -1;
    coded = (src[0] + 256 * src[1]) >= 0x8000;
    n = (src[0] + 256 * src[1]) % 0x8000;
    if (n > BLOCK)
        return -1;
    if (!coded) {
        if (2 + n > len)
            return -1;
        for (long i = 0; i < n; i++)
            lits[i] = src[2 + i];
        start = 2 + n;
    } else {
        long m = ((n + 7) / 8 * 10 + 7) / 8, w = 0, s[8], sum = 0;
        if (len < 17 || src[2] > 15)
            return -1;
        while ((1L << w) <= m)
            w++;
        e = src[2] / 8;
        for (long j = 0; j < 8; j++) {
            s[j] = 0;
            for (long k = 0; k < w; k++) /* bit j*w+k of the little endian number S */
                s[j] += (long)((src[3 + (j * w + k) / 8] >> ((j * w + k) % 8)) & 1) << k;
            sum += s[j];
        }
        if (3 + w + sum > len)
            return -1;
        start = 3 + w;
        for (long j = 0; j < 8; j++) {
            reader r = {src + start, s[j], 0, 0};
            for (long i = j; i < n; i += 8)
                lits[i] = (unsigned char)symbol(&r, src[2] % 8);
            if (j >= n ? s[j] != 0 : !rest_ok(&r))
                return -1;
            start += s[j];
        }
    }
    B.p = src + start;
    B.size = len - start;

    for (;;) {
        static const unsigned fixed_bits[6] = {0, 1, 8, 0, 5, 8}, times[6] = {0, 2, 1, 1, 8, 8};
        int stop = n - used == BLOCK - pos;
        long ll = n - used, ml = 0, off = 0, q = pos, x = last % 8 == 0 ? last : 8;
        unsigned token = 0, c;

        if (!stop) {
            token = symbol(&B, TOK);
            if (token == 3072)
                token = read_(&B, 12);
            if (B.bad || token >= 3072)
                return -1;
            c = token >> 9;
            off = (long)(read_(&B, c == 3 ? P : fixed_bits[c]) * times[c]);
            if (c == 0)
                off = last;
            ll = token & 15;
            if (ll == 15)
                ll = 15 + (long)value(&B);
            if (B.bad || ll > n - used || ll > BLOCK - pos)
                return -1;
        }
        for (long i = 0; i < ll; i++, pos++) {
            out[pos] = lits[used++];
            if (e && !(q < 8 && pos < q + 16))
                out[pos] ^= out[pos - x];
        }
        if (stop)
            return rest_ok(&B) ? 0 : -1;
        ml = (token >> 4 & 31) + 4;
        if (ml == 35)
            ml = 35 + (long)value(&B);
        last = off;
        if (B.bad || off == 0 || off > pos || ml > BLOCK - pos)
            return -1;
        for (; ml > 0; ml--, pos++)
            out[pos] = out[pos - off];
    }
}
