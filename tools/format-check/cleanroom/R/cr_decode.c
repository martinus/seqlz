/* Decoder for the seqlz format, written from seqlz.rst. */
#include "cr_decode.h"

#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "seqlz_tables.h"

#define MAX_BLOCK 16384
#define ESCAPE 3072

/*
 * Decode tables, indexed by the next <longest code> bits: the symbol in the
 * high bits, the length of its code in the low 4.
 */
static uint16_t tok_dec[1 << TOK_BITS];
static uint16_t val_dec[1 << VAL_BITS];
static uint16_t lit_dec[8][1 << LIT_BITS];

static void build_code(uint16_t *dec, const unsigned char *lengths,
                       unsigned symbols, unsigned bits)
{
    unsigned count[16] = {0};
    unsigned next[16] = {0};

    for (unsigned s = 0; s < symbols; s++)
        count[lengths[s]]++;
    count[0] = 0;
    for (unsigned l = 2; l <= bits; l++)
        next[l] = (next[l - 1] + count[l - 1]) * 2;
    for (unsigned s = 0; s < symbols; s++) {
        unsigned l = lengths[s];

        if (!l)
            continue;
        unsigned from = next[l]++ << (bits - l);

        for (unsigned i = 0; i < 1u << (bits - l); i++)
            dec[from + i] = (uint16_t)(s << 4 | l);
    }
}

/* Builds the codes once, also if the first calls are from several threads. */
static void build_codes(void)
{
    static atomic_int state; /* 0: not built, 1: being built, 2: built */
    int expected = 0;

    if (atomic_load_explicit(&state, memory_order_acquire) == 2)
        return;
    if (atomic_compare_exchange_strong(&state, &expected, 1)) {
        build_code(tok_dec, tok_lengths, TOK_SYMBOLS, TOK_BITS);
        build_code(val_dec, val_lengths, VAL_SYMBOLS, VAL_BITS);
        for (unsigned k = 0; k < 8; k++)
            build_code(lit_dec[k], lit_lengths + k * LIT_SYMBOLS,
                       LIT_SYMBOLS, LIT_BITS);
        atomic_store_explicit(&state, 2, memory_order_release);
        return;
    }
    while (atomic_load_explicit(&state, memory_order_acquire) != 2)
        ;
}

/*
 * A bit string, most significant bit first, with zeros past its end. The next
 * bit is the top bit of buf, cnt bits of buf are counted as loaded.
 */
struct bits {
    const unsigned char *data;
    size_t size;
    size_t pos; /* next byte to load, may pass size */
    uint64_t buf;
    unsigned cnt;
};

static inline uint64_t load_be64(const unsigned char *p)
{
    return (uint64_t)p[0] << 56 | (uint64_t)p[1] << 48 |
           (uint64_t)p[2] << 40 | (uint64_t)p[3] << 32 |
           (uint64_t)p[4] << 24 | (uint64_t)p[5] << 16 |
           (uint64_t)p[6] << 8 | (uint64_t)p[7];
}

/* After this at least 56 bits can be taken. */
static inline void refill(struct bits *b)
{
    if (b->size >= 8 && b->pos <= b->size - 8) {
        b->buf |= load_be64(b->data + b->pos) >> b->cnt;
        b->pos += (63 - b->cnt) >> 3;
        b->cnt |= 56;
        return;
    }
    while (b->cnt <= 56) {
        uint64_t byte = b->pos < b->size ? b->data[b->pos] : 0;

        b->buf |= byte << (56 - b->cnt);
        b->cnt += 8;
        b->pos++;
    }
}

static inline void drop(struct bits *b, unsigned n)
{
    b->buf <<= n;
    b->cnt -= n;
}

/* n < 64, may be 0 */
static inline unsigned read_bits(struct bits *b, unsigned n)
{
    unsigned v = (unsigned)(b->buf >> 1 >> (63 - n));

    drop(b, n);
    return v;
}

static inline unsigned read_symbol(struct bits *b, const uint16_t *dec,
                                   unsigned longest)
{
    unsigned e = dec[b->buf >> (64 - longest)];

    drop(b, e & 15);
    return e >> 4;
}

static inline unsigned read_value(struct bits *b)
{
    refill(b);
    unsigned s = read_symbol(b, val_dec, VAL_BITS);

    if (s < 16)
        return s;
    return (1u << (s - 12)) + read_bits(b, s - 12);
}

/*
 * True if the bits taken end in the last byte and the rest of that byte is 0.
 * With no bits taken the string has to be empty.
 */
static int ends_here(const struct bits *b)
{
    size_t used = b->pos * 8 - b->cnt;

    if (b->size != (used + 7) / 8)
        return 0;
    return !(used % 8) || !(b->data[b->size - 1] & (0xff >> (used % 8)));
}

/* Decodes the n literals of the 8 streams. s[j] is the size of stream j. */
static int decode_literals(const unsigned char *data, const unsigned *s,
                           const uint16_t *dec, unsigned char *lits, unsigned n)
{
    for (unsigned j = 0; j < 8; j++) {
        struct bits b = {data, s[j], 0, 0, 0};

        unsigned i = j;

        /* a refill gives 56 bits, enough for 5 codes */
        while (i + 4 * 8 < n) {
            refill(&b);
            for (unsigned k = 0; k < 5; k++, i += 8)
                lits[i] = (unsigned char)read_symbol(&b, dec, LIT_BITS);
        }
        refill(&b); /* for the up to 5 left */
        for (; i < n; i += 8)
            lits[i] = (unsigned char)read_symbol(&b, dec, LIT_BITS);
        /* also says that a stream without literals has size 0 */
        if (!ends_here(&b))
            return -1;
        data += s[j];
    }
    return 0;
}

/* Appends k literals to out at q, as deltas to the byte x places before. */
static void copy_deltas(unsigned char *out, size_t q,
                        const unsigned char *lits, size_t k, unsigned last)
{
    size_t x = last % 8 == 0 ? last : 8;
    size_t p = q;

    if (q < 8) {
        size_t plain = k < 16 ? k : 16;

        memcpy(out + p, lits, plain);
        p += plain;
    }
    /* x >= 8: the 8 bytes read are all written before the 8 bytes stored */
    for (; p + 8 <= q + k; p += 8) {
        uint64_t stored, before;

        memcpy(&stored, lits + (p - q), 8);
        memcpy(&before, out + p - x, 8);
        stored ^= before;
        memcpy(out + p, &stored, 8);
    }
    for (; p < q + k; p++)
        out[p] = lits[p - q] ^ out[p - x];
}

/* 1 <= off <= o, o + ml within the block */
static void copy_match(unsigned char *out, size_t o, size_t off, size_t ml)
{
    unsigned char *dst = out + o;
    const unsigned char *from = dst - off;

    if (off == 1) {
        memset(dst, *from, ml);
        return;
    }
    /* The bytes from "from" on repeat with period off: double what is copied. */
    while (ml > off) {
        memcpy(dst, from, off);
        dst += off;
        ml -= off;
        off *= 2;
    }
    memcpy(dst, from, ml);
}

int cr_decode(const unsigned char *src, size_t len, unsigned char *out,
              unsigned int p)
{
    unsigned char decoded[MAX_BLOCK];
    const unsigned char *lits;
    size_t block, n, b_start;
    unsigned deltas = 0;

    if ((p != 12 && p != 14) || len < 2)
        return -1;
    block = (size_t)1 << p;
    n = (src[0] | (unsigned)src[1] << 8) & 0x7fff;
    if (n > block)
        return -1;
    build_codes();

    if (!(src[1] & 0x80)) {
        if (n > len - 2)
            return -1;
        lits = src + 2;
        b_start = 2 + n;
    } else {
        unsigned t, w = 0, s[8];
        size_t m = ((n + 7) / 8 * 10 + 7) / 8;
        size_t total = 0;

        if (len < 17)
            return -1;
        t = src[2];
        if (t > 15)
            return -1;
        while ((size_t)1 << w <= m)
            w++;
        /* w <= 12: the sizes are within the first 15 bytes */
        for (unsigned j = 0; j < 8; j++) {
            unsigned v = 0;

            for (unsigned i = 0; i < w; i++) {
                unsigned bit = j * w + i;

                v |= (unsigned)(src[3 + bit / 8] >> (bit % 8) & 1) << i;
            }
            s[j] = v;
            total += v;
        }
        if (3 + w + total > len)
            return -1;
        if (decode_literals(src + 3 + w, s, lit_dec[t & 7], decoded,
                            (unsigned)n))
            return -1;
        lits = decoded;
        deltas = t >> 3;
        b_start = 3 + w + total;
    }

    struct bits b = {src + b_start, len - b_start, 0, 0, 0};
    size_t used = 0, o = 0;
    unsigned last = 1;

    for (;;) {
        size_t left = n - used, room = block - o;
        unsigned token, c, x = 0, off;
        size_t ll, ml;
        int final = left == room;

        if (final) {
            ll = left;
            token = 0;
            off = 0;
        } else {
            refill(&b);
            token = read_symbol(&b, tok_dec, TOK_BITS);
            if (token == ESCAPE) {
                token = read_bits(&b, 12);
                if (token >= ESCAPE)
                    return -1;
            }
            c = token >> 9;
            refill(&b);
            switch (c) {
            case 1:
                x = read_bits(&b, 1) * 2;
                break;
            case 2:
                x = read_bits(&b, 8);
                break;
            case 3:
                x = read_bits(&b, p);
                break;
            case 4:
                x = read_bits(&b, 5) * 8;
                break;
            case 5:
                x = read_bits(&b, 8) * 8;
                break;
            }
            off = c == 0 ? last : x;
            ll = token & 15;
            if (ll == 15)
                ll = 15 + read_value(&b);
            if (ll > left || ll > room)
                return -1;
        }

        if (deltas)
            copy_deltas(out, o, lits + used, ll, last);
        else
            memcpy(out + o, lits + used, ll);
        used += ll;
        o += ll;
        if (final)
            break;

        ml = ((token >> 4) & 31) + 4;
        if (ml == 35)
            ml = 35 + (size_t)read_value(&b);
        last = off;
        if (off == 0 || off > o || ml > block - o)
            return -1;
        copy_match(out, o, off, ml);
        o += ml;
    }
    return ends_here(&b) ? 0 : -1;
}
