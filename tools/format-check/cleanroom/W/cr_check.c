#include "cr_check.h"

#include "cr_tables.h"

struct reader {
    const unsigned char *p;
    size_t bits, at; /* at may get larger than bits, those bits are 0 */
};

static unsigned bit(struct reader *r)
{
    unsigned v = r->at < r->bits ? r->p[r->at / 8] >> (7 - r->at % 8) & 1 : 0;

    r->at++;
    return v;
}

static unsigned read_bits(struct reader *r, unsigned n)
{
    unsigned v = 0;

    while (n--)
        v = v * 2 + bit(r);
    return v;
}

struct table {
    unsigned count[12], from[12], sym[3073];
};

static void make_table(struct table *t, const unsigned char *len, unsigned n)
{
    unsigned l, s, k = 0;

    for (l = 1; l < 12; l++) {
        t->from[l] = k;
        for (s = 0; s < n; s++)
            if (len[s] == l)
                t->sym[k++] = s;
        t->count[l] = k - t->from[l];
    }
}

static unsigned symbol(struct reader *r, const struct table *t)
{
    unsigned code = 0, first = 0, l;

    for (l = 1; l < 12; l++) {
        code = code * 2 + bit(r);
        if (code - first < t->count[l])
            return t->sym[t->from[l] + code - first];
        first = (first + t->count[l]) * 2;
    }
    return 0; /* not reached, the codes are complete */
}

static void hit(struct cr_stats *st, unsigned item, unsigned i)
{
    if (!st)
        return;
    st->times[item][i]++;
    if (st->seen_in[item][i] != st->block) {
        st->seen_in[item][i] = st->block;
        st->blocks[item][i]++;
    }
}

static void seen(struct cr_stats *st, unsigned set, unsigned v)
{
    if (st)
        st->set[set][v] = 1;
}

static unsigned value(struct reader *r, const struct table *t, struct cr_stats *st, unsigned item)
{
    unsigned s = symbol(r, t), b, x;

    hit(st, item, s);
    if (s < 16)
        return s;
    b = s - 12;
    x = read_bits(r, b);
    hit(st, x == 0 ? CR_V3 : x == (1u << b) - 1 ? CR_V4 : CR_V5, 0);
    return (1u << b) + x;
}

static unsigned char lits[16384];

/* The start of a block: the literals as stored, and where B starts. */
static const char *layout(const unsigned char *src, size_t len, unsigned p, unsigned *n_out, unsigned *e,
                          size_t *b_at, struct cr_stats *st, struct cr_parse *parse)
{
    unsigned h, n, t, m, w, i, j;
    size_t at, s[8];
    struct table lit;

    if (len < 2)
        return "len < 2";
    h = src[0] + 256u * src[1];
    *n_out = n = h & 0x7fff;
    *e = 0;
    if (n > 1u << p)
        return "n > BLOCK";
    if (parse)
        parse->coded = h >> 15, parse->table = 0, parse->e = 0;
    if (!(h & 0x8000)) {
        if (2 + (size_t)n > len)
            return "raw literals past the end";
        hit(st, CR_L1, 0);
        for (i = 0; i < n; i++)
            lits[i] = src[2 + i];
        *b_at = 2 + (size_t)n;
        return NULL;
    }
    if (len < 17)
        return "coded literals and len < 17";
    t = src[2];
    if (t > 15)
        return "t > 15";
    *e = t >> 3;
    if (parse)
        parse->table = t & 7, parse->e = *e;
    m = ((n + 7) / 8 * 10 + 7) / 8;
    for (w = 0; 1u << w <= m; w++)
        ;
    hit(st, CR_L2, 0);
    hit(st, CR_L3, t & 7);
    hit(st, CR_L4, *e);
    if (n) /* n = 0 is invalid later */
        hit(st, CR_L5, w - 2);
    at = 3 + w;
    for (j = 0; j < 8; j++) {
        s[j] = 0;
        for (i = 0; i < w; i++)
            s[j] += (size_t)(src[3 + (j * w + i) / 8] >> (j * w + i) % 8 & 1) << i;
        at += s[j];
    }
    if (at > len)
        return "streams past the end";
    *b_at = at;
    if (len == 17)
        hit(st, CR_L6, 0);
    make_table(&lit, CR_LIT + 256 * (t & 7), 256);
    at = 3 + w;
    for (j = 0; j < 8; j++) {
        struct reader r;
        unsigned pad;

        r.p = src + at;
        r.bits = 8 * s[j];
        r.at = 0;
        at += s[j];
        if (j >= n) {
            if (s[j])
                return "bytes in a stream without literals";
            hit(st, CR_C2, 0);
            continue;
        }
        for (i = j; i < n; i += 8) {
            size_t before = r.at;

            lits[i] = (unsigned char)symbol(&r, &lit);
            hit(st, CR_C1, (unsigned)(r.at - before) - 2);
            seen(st, CR_SET_LITERAL, 256 * (t & 7) + lits[i]);
        }
        if (r.at > r.bits || r.bits - r.at >= 8)
            return "codes do not end in the stream's last byte";
        pad = (unsigned)(r.bits - r.at);
        if (read_bits(&r, pad))
            return "padding of a stream not 0";
        hit(st, CR_C3, pad);
        seen(st, CR_SET_SIZE, (unsigned)s[j]);
        if (s[j] == m)
            hit(st, CR_C4, 0);
    }
    return NULL;
}

const char *cr_check(const unsigned char *src, size_t len, unsigned char *block, unsigned p,
                     struct cr_stats *st, struct cr_parse *parse)
{
    static const unsigned mul[6] = {0, 2, 1, 1, 8, 8};
    static struct table tok, val;
    static int ready;
    const unsigned obits[6] = {0, 1, 8, p, 5, 8};
    const unsigned size = 1u << p;
    const char *err;
    unsigned n, e, used = 0, out = 0, last = 1, deltas = 0, nseqs = 0, i, pad;
    size_t b_at;
    struct reader r;

    if (!ready) {
        make_table(&tok, CR_TOK, 3073);
        make_table(&val, CR_VAL, 26);
        ready = 1;
    }
    err = layout(src, len, p, &n, &e, &b_at, st, parse);
    if (err)
        return err;
    r.p = src + b_at;
    r.bits = 8 * (len - b_at);
    r.at = 0;
    for (;;) {
        unsigned final = n - used == size - out;
        unsigned token = 0, ll, ml = 0, c = 0, x = 0, off = 0, escaped = 0, q = out, lx;

        if (final) {
            ll = n - used;
        } else {
            size_t before = r.at;

            token = symbol(&r, &tok);
            if (token == 3072) {
                escaped = 1;
                token = read_bits(&r, 12);
                if (token >= 3072)
                    return "escaped token >= 3072";
                hit(st, CR_TOK[token] ? CR_T3 : CR_T2, 0);
                seen(st, CR_SET_ESCAPED, token);
            } else {
                hit(st, CR_T1, (unsigned)(r.at - before) - 3);
                seen(st, CR_SET_PLAIN, token);
            }
            ll = token & 15;
            ml = (token >> 4 & 31) + 4;
            c = token >> 9;
            hit(st, CR_T4, ll);
            hit(st, CR_T5, ml - 4);
            x = read_bits(&r, obits[c]);
            off = c == 0 ? last : x * mul[c];
            if (ll == 15)
                ll += value(&r, &val, st, CR_V1);
            if (ll > n - used || ll > size - out)
                return "too many literals";
        }

        lx = last % 8 == 0 ? last : 8;
        for (i = 0; i < ll; i++) {
            unsigned char v = lits[used];

            if (parse)
                parse->stored[used] = v;
            used++;
            if (e && q < 8 && out < q + 16) {
                hit(st, CR_D1, 0);
            } else if (e) {
                if (lx > out)
                    return "delta to a byte before the block"; /* the format says this can't be */
                v ^= block[out - lx];
                deltas++;
                if (q < 8)
                    hit(st, CR_D2, 0);
                hit(st, last % 8 ? CR_D3 : last == 8 ? CR_D4 : CR_D5, 0);
                hit(st, out - lx >= q ? CR_D6 : CR_D7, 0);
                if (final)
                    hit(st, CR_D8, 0);
            }
            block[out++] = v;
        }
        if (final) {
            if (nseqs)
                hit(st, ll == 0 ? CR_S4 : ll < 4 ? CR_S5 : CR_S6, 0);
            break;
        }

        if (ml == 35)
            ml += value(&r, &val, st, CR_V2);
        if (off == 0 || off > out || ml > size - out)
            return "bad offset or match length";

        hit(st, CR_O1, c);
        if (nseqs == 0 && c == 0)
            hit(st, CR_O2, 0);
        if (c && off == last)
            hit(st, CR_O3, 0);
        for (i = 1; i < 6; i++)
            if (obits[i] < obits[c] && off % mul[i] == 0 && off / mul[i] < 1u << obits[i])
                break;
        if (c >= 2 && (i < 6 || off == last))
            hit(st, CR_O4, 0);
        if (off == out)
            hit(st, CR_O5, 0);
        hit(st, off < ml ? CR_O6 : CR_O7, 0);
        if (nseqs && ll == 0) {
            hit(st, CR_S7, 0);
            if (off == last)
                hit(st, CR_S8, 0);
        }
        if (ll == size - 4)
            hit(st, CR_V6, 0);
        if (ml == size - 1)
            hit(st, CR_V7, 0);
        seen(st, CR_SET_LL, ll);
        seen(st, CR_SET_ML, ml);
        seen(st, CR_SET_OFFSET + c, off);
        if (parse) {
            struct cr_seq *s = &parse->seq[nseqs];

            s->ll = ll;
            s->ml = ml;
            s->class = c;
            s->x = x;
            s->escaped = escaped;
        }
        nseqs++;
        last = off;
        for (i = 0; i < ml; i++, out++)
            block[out] = block[out - off];
    }
    if (r.at > r.bits)
        return "bits needed past the end of B";
    if (r.bits - r.at >= 8)
        return "8 or more bits left";
    pad = (unsigned)(r.bits - r.at);
    if (read_bits(&r, pad))
        return "bits left that are not 0";

    if (parse) {
        parse->n = n;
        parse->nseqs = nseqs;
    }
    if (nseqs)
        hit(st, CR_S9, pad);
    if (e && !deltas)
        hit(st, CR_D9, 0);
    if (nseqs)
        hit(st, nseqs == 1 ? CR_S1 : CR_S2, 0);
    if (nseqs == size / 4 - 1)
        hit(st, CR_S3, 0);
    if (len > size)
        hit(st, CR_L7, 0);
    hit(st, n == 1 ? CR_N1 : n < 8 ? CR_N2 : n < size - 4 ? CR_N3 : n < size ? CR_N4 : CR_N5, 0);
    seen(st, CR_SET_N, n);
    return NULL;
}
