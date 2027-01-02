/* Decoder for the format in format.md; the names are the ones used there. */
#include "cr_decode.h"

#include <stdint.h>
#include <string.h>

#include "decode_tables.h"

#define MAX_BLOCK 16384
#define ESCAPE 3072

/* A bitstream, most significant bit first. Past its end it reads as zeros and pos goes on counting, so
 * "a bit past the end was needed" is pos > end. Both count bits. */
typedef struct {
    const unsigned char *p;
    size_t size;
    uint64_t pos, end;
} bits_t;

static bits_t bits_init(const unsigned char *p, size_t size)
{
    bits_t b = {p, size, 0, (uint64_t)size * 8};
    return b;
}

/* The bits from pos on, left aligned; at least the top 57 are right. */
static inline uint64_t peek(const bits_t *b)
{
    uint64_t at = b->pos >> 3, v = 0;
    size_t left = at < b->size ? b->size - (size_t)at : 0;

    if (left >= 8) {
        unsigned char q[8]; /* one load, where a sanitizer would check 8 */
        memcpy(q, b->p + at, 8);
        v = (uint64_t)q[0] << 56 | (uint64_t)q[1] << 48 | (uint64_t)q[2] << 40 | (uint64_t)q[3] << 32 |
            (uint64_t)q[4] << 24 | (uint64_t)q[5] << 16 | (uint64_t)q[6] << 8 | (uint64_t)q[7];
    } else {
        for (size_t i = 0; i < left; i++)
            v |= (uint64_t)b->p[at + i] << (56 - 8 * i);
    }
    return v << (b->pos & 7);
}

/* The top n bits of *v, which are taken off it; n may be 0. */
static inline uint32_t take(bits_t *b, uint64_t *v, unsigned n)
{
    uint32_t x = (uint32_t)(*v >> 1 >> (63 - n));

    *v <<= n;
    b->pos += n;
    return x;
}

static inline uint32_t symbol(bits_t *b, uint64_t *v, const uint16_t *table, unsigned bits)
{
    uint16_t entry = table[*v >> (64 - bits)];

    take(b, v, entry & 15);
    return entry >> 4;
}

/* value(): at most 8 + 13 bits */
static uint32_t length_value(bits_t *b)
{
    uint64_t v = peek(b);
    uint32_t s = symbol(b, &v, VAL_DEC, VAL_BITS);

    if (s < 16)
        return s;
    return (1u << (s - 12)) + take(b, &v, s - 12);
}

/* No bit past the end was needed, and fewer than 8 bits are left, all 0. */
static int ends_right(const bits_t *b)
{
    if (b->pos > b->end || b->end - b->pos >= 8)
        return 0;
    return b->pos == b->end || (unsigned char)(b->p[b->size - 1] << (b->pos & 7)) == 0;
}

/* Decodes the n coded literals into lits. Returns the offset of B in src, 0 if the block is invalid. */
static size_t decode_literals(const unsigned char *src, size_t len, size_t n, unsigned char *lits)
{
    size_t m = ((n + 7) / 8 * 10 + 7) / 8, start;
    unsigned w = 0;
    const uint16_t *table;

    if (len < 17 || src[2] > 15)
        return 0;
    table = LIT_DEC + ((size_t)(src[2] & 7) << LIT_BITS);
    while (((size_t)1 << w) <= m)
        w++;

    start = 3 + w; /* at most 15 */
    for (unsigned j = 0; j < 8; j++) {
        /* w is at most 12, so s[j] is in at most 3 bytes; they are in the 17 that were checked */
        unsigned at = j * w;
        const unsigned char *q = src + 3 + at / 8;
        uint32_t s = ((q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16) >> (at & 7)) & ((1u << w) - 1);
        bits_t b;
        size_t i = j;

        if (s > len - start)
            return 0;
        b = bits_init(src + start, s);
        while (i < n) {
            uint64_t v = peek(&b);
            /* 5 codes of at most 10 bits fit the 57 */
            for (int k = 0; k < 5 && i < n; k++, i += 8)
                lits[i] = (unsigned char)symbol(&b, &v, table, LIT_BITS);
        }
        /* a stream without literals has to be empty, ends_right() accepts only that: 0 bits needed, and
         * fewer than 8 left */
        if (!ends_right(&b))
            return 0;
        start += s;
    }
    return start;
}

/* Undoes the deltas of the ll literals that copy() writes at q. */
static void copy_deltas(unsigned char *out, size_t q, const unsigned char *lits, size_t ll, size_t last)
{
    size_t x = last % 8 == 0 ? last : 8;
    size_t i = 0;

    if (q < 8) {
        i = ll < 16 ? ll : 16;
        memcpy(out + q, lits, i);
    }
    /* here q + i >= x: x is 8, or last, which is at most q */
    for (; i < ll; i++)
        out[q + i] = lits[i] ^ out[q + i - x];
}

/* Appends ml bytes from off back. The source may overlap what is written: what is there repeats with
 * period off, so each round can copy all that was written since the start of the source. */
static void copy_match(unsigned char *out, size_t q, size_t off, size_t ml)
{
    const unsigned char *from = out + q - off;

    if (ml < 16) { /* most matches, not worth a call */
        for (size_t i = 0; i < ml; i++)
            out[q + i] = from[i];
        return;
    }
    while (ml > off) {
        memcpy(out + q, from, off);
        q += off;
        ml -= off;
        off *= 2;
    }
    memcpy(out + q, from, ml);
}

int cr_decode(const unsigned char *src, size_t len, unsigned char *out, unsigned int p)
{
    /* offset bits and the shift from them to the offset, by class; class 3 has p bits */
    const unsigned char off_bits[6] = {0, 1, 8, (unsigned char)p, 5, 8};
    static const unsigned char off_shift[6] = {0, 1, 0, 0, 3, 3};
    unsigned char decoded[MAX_BLOCK];
    const unsigned char *lits;
    size_t block, n, start, q = 0, last = 1;
    int deltas = 0;
    bits_t b;

    if ((p != 12 && p != 14) || len < 2)
        return -1;
    block = (size_t)1 << p;
    n = src[0] | (size_t)(src[1] & 0x7f) << 8;
    if (n > block)
        return -1;
    if (src[1] & 0x80) {
        start = decode_literals(src, len, n, decoded);
        if (start == 0)
            return -1;
        lits = decoded;
        deltas = src[2] >> 3;
    } else {
        if (n > len - 2)
            return -1;
        lits = src + 2;
        start = 2 + n;
    }
    b = bits_init(src + start, len - start);

    /* n is the number of literals left from here on, q is |out| */
    for (;;) {
        int is_last = n == block - q;
        uint32_t token = 0;
        size_t ll = n, ml, off = 0;

        if (!is_last) {
            /* at most 11 + 12 + 14 bits */
            uint64_t v = peek(&b);
            unsigned c;

            token = symbol(&b, &v, TOK_DEC, TOK_BITS);
            if (token == ESCAPE) {
                token = take(&b, &v, 12);
                if (token >= ESCAPE)
                    return -1;
            }
            c = token >> 9;
            off = take(&b, &v, off_bits[c]);
            off = c == 0 ? last : off << off_shift[c];
            ll = token & 15;
            if (ll == 15)
                ll += length_value(&b);
            if (ll > n || ll > block - q)
                return -1;
        }

        if (ll == 0)
            ; /* nothing to copy, many sequences */
        else if (deltas)
            copy_deltas(out, q, lits, ll, last);
        else
            memcpy(out + q, lits, ll);
        lits += ll;
        n -= ll;
        q += ll;
        if (is_last)
            return ends_right(&b) ? 0 : -1;

        ml = (token >> 4 & 31) + 4;
        if (ml == 35)
            ml += length_value(&b);
        if (off == 0 || off > q || ml > block - q || b.pos > b.end)
            return -1;
        copy_match(out, q, off, ml);
        q += ml;
        last = off;
    }
}
