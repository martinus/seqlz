/* A writer of every block that format.md allows. FEATURES.md says what each choice byte picks. */
#include "cr_write.h"

#include <string.h>

#include "cr_tables.h"

enum {
    MAX_BLOCK = 1 << 14,
    ESCAPE = 3072,
    MAX_CODE = 11, /* the longest code of any table */
    N_CLASSES = 6
};

/* How the sequences are picked. All the format allows is reachable with FIELDS alone, the others make
 * frequent what would be rare there. */
enum { FIELDS, CODES, SHORT, NO_LITS, MINIMAL, EXTREME, TINY, MIXED, N_STYLES };

/* ---- choices ---- */

struct choices {
    const unsigned char *p;
    size_t n, i;
};

static unsigned next(struct choices *c)
{
    return c->i < c->n ? c->p[c->i++] : 0;
}

/* A number below k, k from 1 to 65536: no byte if there is no choice, one if k <= 256, else two, the
 * high one first. */
static unsigned pick(struct choices *c, unsigned k)
{
    unsigned v;

    if (k <= 1)
        return 0;
    v = next(c);
    if (k > 256)
        v = v << 8 | next(c);
    return v % k;
}

/* ---- prefix codes ---- */

struct code {
    const unsigned char *len;      /* by symbol */
    unsigned short num[3073];      /* by symbol */
    unsigned short sym[3073];      /* the symbols by length, those without a code first */
    unsigned start[MAX_CODE + 2];  /* where each length starts in sym */
};

static void make_code(struct code *c, const unsigned char *len, unsigned n)
{
    unsigned count[MAX_CODE + 1] = {0}, first[MAX_CODE + 1] = {0}, pos[MAX_CODE + 1];
    unsigned i, l;

    for (i = 0; i < n; i++)
        count[len[i]]++;
    for (l = 2; l <= MAX_CODE; l++)
        first[l] = (first[l - 1] + count[l - 1]) * 2;
    c->len = len;
    c->start[0] = 0;
    for (l = 0; l <= MAX_CODE; l++) {
        pos[l] = c->start[l];
        c->start[l + 1] = c->start[l] + count[l];
    }
    for (i = 0; i < n; i++) {
        l = len[i];
        c->sym[pos[l]++] = (unsigned short)i;
        c->num[i] = (unsigned short)(l ? first[l]++ : 0);
    }
}

/* One of the lengths that occur in the code, each as likely as the others. 0 is one of them if a symbol
 * has no code. */
static unsigned pick_length(struct choices *c, const struct code *code)
{
    unsigned have[MAX_CODE + 1], n = 0, l;

    for (l = 0; l <= MAX_CODE; l++)
        if (code->start[l + 1] > code->start[l])
            have[n++] = l;
    return have[pick(c, n)];
}

static unsigned pick_symbol(struct choices *c, const struct code *code, unsigned l)
{
    return code->sym[code->start[l] + pick(c, code->start[l + 1] - code->start[l])];
}

/* ---- bits, the most significant first ---- */

struct bits {
    unsigned char *p;
    size_t n; /* bits written */
};

static void put(struct bits *b, unsigned v, unsigned n)
{
    while (n--) {
        if ((b->n & 7) == 0)
            b->p[b->n >> 3] = 0;
        b->p[b->n >> 3] |= (unsigned char)((v >> n & 1) << (7 - (b->n & 7)));
        b->n++;
    }
}

static void put_symbol(struct bits *b, const struct code *code, unsigned s)
{
    put(b, code->num[s], code->len[s]);
}

static unsigned log2_floor(unsigned v)
{
    unsigned b = 0;

    while (v >>= 1)
        b++;
    return b;
}

static void put_value(struct bits *b, const struct code *val, unsigned v)
{
    unsigned k;

    if (v < 16) {
        put_symbol(b, val, v);
        return;
    }
    k = log2_floor(v);
    put_symbol(b, val, k + 12);
    put(b, v - (1u << k), k);
}

/* ---- the writer ---- */

struct writer {
    struct choices c;
    struct code tok, val, lit;
    unsigned char *out;              /* the block */
    unsigned size, pos;              /* BLOCK, |out| */
    unsigned char stored[MAX_BLOCK]; /* literals as they are coded, deltas with e = 1 */
    unsigned char plain[MAX_BLOCK];  /* literals as they are in the block */
    unsigned n;                      /* literals so far */
    unsigned e, last;
    unsigned char seqs[2 * MAX_BLOCK];
    struct bits b;
};

/* A length value from 0 to max: first its symbol of VAL, then where in the symbol's range. */
static unsigned pick_value(struct choices *c, unsigned max)
{
    unsigned s = pick(c, max < 16 ? max + 1 : log2_floor(max) + 13);
    unsigned lo, hi;

    if (s < 16)
        return s;
    lo = 1u << (s - 12);
    hi = 2 * lo - 1 < max ? 2 * lo - 1 : max;
    switch (pick(c, 4)) {
    case 0:
        return lo;
    case 1:
        return hi;
    default:
        return lo + pick(c, hi - lo + 1);
    }
}

/* A number from lo to max, by its field in the token, which has the values up to top, and top stands
 * for top or more. */
static unsigned pick_length_field(struct choices *c, unsigned lo, unsigned max, unsigned top)
{
    unsigned f = lo + pick(c, (max < top ? max : top) - lo + 1);

    return f < top ? f : top + pick_value(c, max - top);
}

/* The same for EXTREME, which has the long ones more often. */
static unsigned pick_extreme(struct choices *c, unsigned lo, unsigned max, unsigned top)
{
    switch (pick(c, 4)) {
    case 0:
        return lo;
    case 1:
        return max;
    case 2:
        if (max >= top)
            return top + pick_value(c, max - top);
        /* fall through */
    default:
        return pick_length_field(c, lo, max, top);
    }
}

/* Picks ll literals and appends them. What is picked is the stored byte, with e = 1 the delta. */
static void literals(struct writer *w, unsigned ll)
{
    unsigned q = w->pos, x = w->last % 8 == 0 ? w->last : 8;
    unsigned how, len = 0, k = 1, i;
    unsigned char pattern[16];

    if (ll == 0)
        return;
    how = pick(&w->c, 5);
    if (how == 2)
        len = pick_length(&w->c, &w->lit);
    if (how == 4)
        k = 2 + pick(&w->c, 15);
    if (how == 0 || how == 4)
        for (i = 0; i < k; i++)
            pattern[i] = (unsigned char)next(&w->c);
    for (i = 0; i < ll; i++) {
        unsigned char v;

        switch (how) {
        case 1: /* each by itself */
            v = (unsigned char)next(&w->c);
            break;
        case 2: /* all with codes of one length */
            v = (unsigned char)pick_symbol(&w->c, &w->lit, len);
            break;
        case 3: /* each with its own length */
            len = pick_length(&w->c, &w->lit);
            v = (unsigned char)pick_symbol(&w->c, &w->lit, len);
            break;
        default: /* one byte, or a pattern of 2 to 16, again and again */
            v = pattern[i % k];
            break;
        }
        w->stored[w->n] = v;
        if (w->e && !(q < 8 && w->pos < q + 16))
            v ^= w->out[w->pos - x];
        w->plain[w->n++] = v;
        w->out[w->pos++] = v;
    }
}

static const unsigned scale[N_CLASSES] = {0, 2, 1, 1, 8, 8};

static unsigned offset_bits(const struct writer *w, unsigned class)
{
    static const unsigned bits[N_CLASSES] = {0, 1, 8, 0, 5, 8};

    return class == 3 ? log2_floor(w->size) : bits[class];
}

/* Picks the offset bits of a class that can send an offset here. */
static unsigned pick_offset(struct writer *w, unsigned class)
{
    unsigned max = (1u << offset_bits(w, class)) - 1;

    if (max > w->pos / scale[class])
        max = w->pos / scale[class];
    if (max == 1)
        return 1;
    switch (pick(&w->c, 6)) {
    case 0:
        return 1;
    case 1:
        return max;
    case 2: /* close to the largest */
        return max - pick(&w->c, max < 16 ? max : 16);
    case 3: /* small, so the match often overlaps itself */
        return 1 + pick(&w->c, max < 32 ? max : 32);
    case 4: /* the last offset once more, but not with class 0 */
        if (w->last % scale[class] == 0 && w->last / scale[class] <= max)
            return w->last / scale[class];
        /* fall through */
    default:
        return 1 + pick(&w->c, max);
    }
}

/* One sequence with a match; at least 4 bytes are left, and it leaves room for them. */
static void sequence(struct writer *w, unsigned style)
{
    unsigned room = w->size - w->pos;
    unsigned lo = w->pos == 0; /* the first match needs a byte before it */
    unsigned max = room - 4;   /* the most literals */
    unsigned ll, ml, class = N_CLASSES, x = 0, token, off, i;

    if (style == CODES) {
        /* the token first, and then what has to change for it to be possible here */
        token = pick_symbol(&w->c, &w->tok, pick_length(&w->c, &w->tok));
        if (token == ESCAPE) /* a symbol, but no token */
            token = pick(&w->c, ESCAPE);
        ll = token & 15;
        if (ll < lo)
            ll = lo;
        if (ll > max)
            ll = max;
        if (ll == 15)
            ll += pick_value(&w->c, max - 15);
        ml = (token >> 4 & 31) + 4;
        if (ml > room - ll)
            ml = room - ll;
        if (ml == 35)
            ml += pick_value(&w->c, room - ll - 35);
        class = token >> 9;
    } else {
        unsigned most = max < 14 ? max : 14;

        if (style == FIELDS)
            ll = pick_length_field(&w->c, lo, max, 15);
        else if (style == SHORT)
            ll = lo + pick(&w->c, most - lo + 1);
        else if (style == EXTREME)
            ll = pick_extreme(&w->c, lo, max, 15);
        else if (style == TINY)
            ll = lo + pick(&w->c, max - lo < 3 ? max - lo + 1 : 4);
        else
            ll = lo;
        max = room - ll - 4; /* now the most for ml - 4 */
        most = max < 30 ? max : 30;
        if (style == MINIMAL)
            ml = 4;
        else if (style == SHORT)
            ml = 4 + pick(&w->c, most + 1);
        else if (style == EXTREME)
            ml = 4 + pick_extreme(&w->c, 0, max, 31);
        else if (style == TINY && pick(&w->c, 4) == 0)
            ml = room - ll; /* to the end, so that the compressed block stays small */
        else
            ml = 4 + pick_length_field(&w->c, 0, max, 31);
    }
    /* No other match fits into 1 to 3 bytes: literals, or this match up to the end? */
    i = room - ll - ml;
    if (i >= 1 && i <= 3 && pick(&w->c, 2))
        ml += i;

    off = w->last; /* of the sequence before, for the deltas */
    literals(w, ll);

    /* class 0 is always possible, its offset was at most |out| before, and is 1 at the start */
    if (class == N_CLASSES) {
        unsigned can[N_CLASSES], n = 1;

        can[0] = 0;
        for (i = 1; i < N_CLASSES; i++)
            if (scale[i] <= w->pos)
                can[n++] = i;
        class = can[pick(&w->c, n)];
    } else {
        while (class && scale[class] > w->pos)
            class = (class + 1) % N_CLASSES;
    }
    if (class) {
        x = pick_offset(w, class);
        off = x * scale[class];
    }

    token = (ll < 15 ? ll : 15) | (ml < 35 ? ml - 4 : 31) << 4 | class << 9;
    if (w->tok.len[token] == 0 || pick(&w->c, 2)) {
        put_symbol(&w->b, &w->tok, ESCAPE);
        put(&w->b, token, 12);
    } else {
        put_symbol(&w->b, &w->tok, token);
    }
    put(&w->b, x, offset_bits(w, class));
    if (ll >= 15)
        put_value(&w->b, &w->val, ll - 15);
    if (ml >= 35)
        put_value(&w->b, &w->val, ml - 35);

    for (i = 0; i < ml; i++, w->pos++)
        w->out[w->pos] = w->out[w->pos - off];
    w->last = off;
}

/* Does the last sequence come now? 0 says so; a style with many short sequences asks for a second 0, so
 * that random bytes get to the end of the block too. */
static int stop(struct choices *c, unsigned style)
{
    unsigned v = next(c);

    if (style == EXTREME)
        return v % 4 == 0;
    if (style == FIELDS || style == MIXED)
        return v == 0;
    return v == 0 && next(c) == 0;
}

size_t cr_write(const unsigned char *choices, size_t n, unsigned char *dst, size_t cap,
                unsigned char *block, unsigned int p)
{
    struct writer w;
    unsigned coded, table = 0, style, width, m, j, i;
    size_t s[8], len, nseqs;

    if (p != 12 && p != 14)
        return 0;
    w.c.p = choices;
    w.c.n = n;
    w.c.i = 0;
    w.out = block;
    w.size = 1u << p;
    w.pos = 0;
    w.n = 0;
    w.e = 0;
    w.last = 1;
    w.b.p = w.seqs;
    w.b.n = 0;

    coded = pick(&w.c, 2);
    if (coded) {
        table = pick(&w.c, 8);
        w.e = pick(&w.c, 2);
    }
    style = pick(&w.c, N_STYLES);
    make_code(&w.tok, CR_TOK, 3073);
    make_code(&w.val, CR_VAL, 26);
    make_code(&w.lit, CR_LIT + 256 * table, 256);

    while (w.size - w.pos >= 4 && !stop(&w.c, style))
        sequence(&w, style == MIXED ? pick(&w.c, MIXED) : style);
    literals(&w, w.size - w.pos);
    nseqs = (w.b.n + 7) / 8;

    if (coded) {
        m = ((w.n + 7) / 8 * 10 + 7) / 8;
        width = log2_floor(m) + 1;
        len = 3 + width + nseqs;
        for (j = 0; j < 8; j++) {
            size_t bits = 0;

            for (i = j; i < w.n; i += 8)
                bits += w.lit.len[w.stored[i]];
            s[j] = (bits + 7) / 8;
            len += s[j];
        }
        /* Too short for coded literals to be valid: the same block, with raw ones. */
        if (len < 17)
            coded = 0;
    }
    if (!coded)
        len = 2 + w.n + nseqs;
    if (len > cap)
        return 0;

    dst[0] = (unsigned char)(w.n & 255);
    dst[1] = (unsigned char)(w.n >> 8 | (coded ? 0x80 : 0));
    if (coded) {
        struct bits b;

        dst[2] = (unsigned char)(table | w.e << 3);
        dst += 3;
        memset(dst, 0, width);
        for (i = 0; i < 8 * width; i++) /* the sizes, the low bit first */
            dst[i / 8] |= (unsigned char)((s[i / width] >> i % width & 1) << i % 8);
        dst += width;
        for (j = 0; j < 8; j++) {
            b.p = dst;
            b.n = 0;
            for (i = j; i < w.n; i += 8)
                put_symbol(&b, &w.lit, w.stored[i]);
            dst += s[j];
        }
    } else {
        memcpy(dst + 2, w.plain, w.n);
        dst += 2 + w.n;
    }
    memcpy(dst, w.seqs, nseqs);
    return len;
}
