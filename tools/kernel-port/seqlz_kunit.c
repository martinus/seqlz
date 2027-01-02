// SPDX-License-Identifier: GPL-2.0-only OR MIT
/*
 * KUnit tests for seqlz: the tables against the hashes the specification
 * gives and the codes built from them, its worked example, round trips of
 * generated blocks, damaged blocks, and blocks made here from the
 * specification's rules, each valid or invalid by one rule.
 */
#include <crypto/sha2.h>
#include <kunit/test.h>
#include <linux/bitops.h>
#include <linux/hex.h>
#include <linux/log2.h>
#include <linux/minmax.h>
#include <linux/module.h>
#include <linux/prandom.h>
#include <linux/seqlz.h>
#include <linux/string.h>
#include <linux/unaligned.h>

#include "../seqlz_internal.h"
#include "../seqlz_lengths.h"

/*
 * The SHA-256 of each table's code lengths, in symbol order, and a block of
 * "ab" 2048 times, as the specification gives them
 */
static const char *const sha256_tok =
	"@TOK@";
static const char *const sha256_val =
	"@VAL@";
static const char *const sha256_lit =
	"@LIT@";
static const u8 example[] = {
	@EXAMPLE@
};

static void check_sha256(struct kunit *test, const void *data, size_t len,
			 const char *hex)
{
	u8 want[SHA256_DIGEST_SIZE], got[SHA256_DIGEST_SIZE];

	KUNIT_ASSERT_EQ(test, hex2bin(want, hex, sizeof(want)), 0);
	sha256(data, len, got);
	KUNIT_EXPECT_MEMEQ(test, got, want, sizeof(want));
}

static void seqlz_test_tables(struct kunit *test)
{
	check_sha256(test, seqlz_default_lengths.token,
		     sizeof(seqlz_default_lengths.token), sha256_tok);
	check_sha256(test, seqlz_default_lengths.value,
		     sizeof(seqlz_default_lengths.value), sha256_val);
	check_sha256(test, seqlz_default_lengths.lit,
		     sizeof(seqlz_default_lengths.lit), sha256_lit);
	/* the encoder's bound of 31 bits for a token and its offset */
	KUNIT_EXPECT_GT(test, seqlz_default_lengths.token[SEQLZ_ESCAPE], 0);
	KUNIT_EXPECT_LE(test, seqlz_default_lengths.token[SEQLZ_ESCAPE],
			SEQLZ_MAX_ESCAPE_LEN);
}

/* buffers for one test, freed by KUnit; want: the block out should hold */
struct bufs {
	struct kunit *test;
	u8 *block, *c, *out, *want;
	void *cmem, *dmem;
};

/* memory that KUnit frees after the test */
static void *must_alloc(struct kunit *test, size_t size)
{
	void *p = kunit_kmalloc(test, size, GFP_KERNEL);

	KUNIT_ASSERT_NOT_NULL(test, p);
	return p;
}

static void get_bufs(struct kunit *test, struct bufs *b)
{
	b->test = test;
	b->block = must_alloc(test, SEQLZ_BLOCK_SIZE);
	b->c = must_alloc(test, SEQLZ_COMPRESS_BOUND);
	b->out = must_alloc(test, SEQLZ_BLOCK_SIZE);
	b->want = must_alloc(test, SEQLZ_BLOCK_SIZE);
	b->cmem = must_alloc(test, SEQLZ_MEM_COMPRESS);
	b->dmem = must_alloc(test, SEQLZ_MEM_DECOMPRESS);
}

/*
 * Decompress len bytes from a buffer of exactly that size, so that KASAN sees
 * a read behind them. The work memory holds other bytes before, as those of an
 * earlier block.
 */
static int decompress(struct bufs *b, const u8 *src, unsigned int len)
{
	u8 *in = must_alloc(b->test, max(len, 1U));
	int ret;

	memcpy(in, src, len);
	memset(b->out, 0xa5, SEQLZ_BLOCK_SIZE);
	memset(b->dmem, 0xee, SEQLZ_MEM_DECOMPRESS);
	ret = seqlz_decompress(in, len, b->out, b->dmem);
	kunit_kfree(b->test, in);
	return ret;
}

/* src, of len bytes, is a block that must not decode */
static void expect_invalid(struct bufs *b, const u8 *src, unsigned int len)
{
	KUNIT_EXPECT_EQ(b->test, decompress(b, src, len), -EINVAL);
}

/* c, of len bytes, is a valid block that decodes to want */
static void expect_block(struct bufs *b, const u8 *c, unsigned int len,
			 const u8 *want)
{
	KUNIT_ASSERT_EQ(b->test, decompress(b, c, len), 0);
	KUNIT_ASSERT_MEMEQ(b->test, b->out, want, SEQLZ_BLOCK_SIZE);
}

static void seqlz_test_example(struct kunit *test)
{
	struct bufs b;
	u8 longer[sizeof(example) + 1];
	unsigned int k;

	get_bufs(test, &b);
	for (k = 0; k < SEQLZ_BLOCK_SIZE; k++)
		b.want[k] = k % 2 ? 'b' : 'a';
	expect_block(&b, example, sizeof(example), b.want);
	/* without its last byte the match is cut */
	expect_invalid(&b, example, sizeof(example) - 1);
	/* a block ends where its bits end */
	memcpy(longer, example, sizeof(example));
	longer[sizeof(example)] = 0;
	expect_invalid(&b, longer, sizeof(longer));
}

/*
 * blocks of several kinds, so that every offset class and every way to code
 * the literals occur
 */
static void make_block(struct rnd_state *rng, unsigned int kind, u8 *p)
{
	static const char *const words[] = { "the ", "page ",   "swap ",
					     "memory ", "of ",  "zram ",
					     "kernel ", "and " };
	/* by their frequency in English, the first most often */
	static const char letters[] = "etaoinshrdlcumwfgypbvk";
	unsigned int k, i, n, off;
	const char *w;
	u64 v;

	switch (kind % 10) {
	case 0: /* random bytes: raw literals, few matches */
		prandom_bytes_state(rng, p, SEQLZ_BLOCK_SIZE);
		break;
	case 1: /* words */
		for (k = 0; k < SEQLZ_BLOCK_SIZE;)
			for (w = words[prandom_u32_state(rng) % ARRAY_SIZE(words)];
			     *w && k < SEQLZ_BLOCK_SIZE;)
				p[k++] = *w++;
		break;
	case 2: /* pointers: offsets that are multiples of 8 */
		for (k = 0; k + 8 <= SEQLZ_BLOCK_SIZE; k += 8) {
			v = 0x7f0000001000ULL +
			    (prandom_u32_state(rng) % 64) * 16;
			put_unaligned_le64(v, p + k);
		}
		break;
	case 3: /* a short pattern with noise: offsets 2 or 4, long matches */
		for (k = 0; k < SEQLZ_BLOCK_SIZE; k++)
			p[k] = prandom_u32_state(rng) % 50 ?
				       k % (kind / 10 % 2 ? 2 : 4) :
				       prandom_u32_state(rng);
		break;
	case 4: /* copies of earlier bytes at any distance, long and short */
		for (k = 0; k < SEQLZ_BLOCK_SIZE;) {
			if (k > 16 && prandom_u32_state(rng) % 2) {
				off = 1 + prandom_u32_state(rng) % k;
				n = prandom_u32_state(rng) % 4 ? 20 : 600;
				n = min(SEQLZ_BLOCK_SIZE - k,
					4 + prandom_u32_state(rng) % n);
				for (i = 0; i < n; i++, k++)
					p[k] = p[k - off];
			} else {
				p[k++] = prandom_u32_state(rng) % 16;
			}
		}
		break;
	case 5: /* letters, the frequent ones more often: coded literals */
		for (k = 0; k < SEQLZ_BLOCK_SIZE; k++) {
			n = sizeof(letters) - 1;
			p[k] = letters[prandom_u32_state(rng) % n *
				       (prandom_u32_state(rng) % n) / n];
		}
		break;
	case 6: /* mostly zeros, as many swapped pages */
		memset(p, 0, SEQLZ_BLOCK_SIZE);
		for (k = 0; k < 40; k++)
			p[prandom_u32_state(rng) % SEQLZ_BLOCK_SIZE] =
				prandom_u32_state(rng);
		break;
	case 7: /* fields of 4 bytes, the high 3 kept for 2 */
		for (k = 0; k < SEQLZ_BLOCK_SIZE; k += 4) {
			if (k % 8 == 0)
				v = prandom_u32_state(rng);
			p[k] = prandom_u32_state(rng);
			put_unaligned_le24(v, p + k + 1);
		}
		break;
	case 8: /* records of 16 bytes, a bit flipped here and there: deltas */
		prandom_bytes_state(rng, p, 16);
		for (k = 16; k < SEQLZ_BLOCK_SIZE; k++) {
			p[k] = p[k - 16];
			if (prandom_u32_state(rng) % 12 == 0)
				p[k] ^= 1U << prandom_u32_state(rng) % 8;
		}
		break;
	case 9: /* fields of 8 bytes, each byte a bit above the one 8 before */
		prandom_bytes_state(rng, p, 8);
		for (k = 8; k < SEQLZ_BLOCK_SIZE; k++)
			p[k] = p[k - 8] + prandom_u32_state(rng) % 4;
		break;
	}
}

/* the compressed block c has coded literals, see SEQLZ_LIT_CODED */
static bool lits_coded(const u8 *c)
{
	return get_unaligned_le16(c) & SEQLZ_LIT_CODED;
}

/* the literals of the compressed block c are deltas, see SEQLZ_LIT_DELTA */
static bool lits_delta(const u8 *c)
{
	return lits_coded(c) && c[2] & SEQLZ_LIT_DELTA;
}

/*
 * Compresses b->block into b->c, both of exactly the bytes the interface asks
 * for, so that KASAN sees an access behind them, and decompresses it again.
 * Returns the compressed length.
 */
static unsigned int round_trip(struct bufs *b)
{
	unsigned int len;

	memset(b->cmem, 0xee, SEQLZ_MEM_COMPRESS);
	len = seqlz_compress(b->block, b->c, b->cmem);
	KUNIT_ASSERT_GT(b->test, len, 0);
	KUNIT_ASSERT_LE(b->test, len, SEQLZ_COMPRESS_BOUND);
	expect_block(b, b->c, len, b->block);
	return len;
}

static void seqlz_test_round_trip(struct kunit *test)
{
	int round, raw = 0, coded = 0, deltas = 0;
	struct rnd_state rng;
	struct bufs b;

	get_bufs(test, &b);
	prandom_seed_state(&rng, 41);
	for (round = 0; round < 210; round++) {
		make_block(&rng, round, b.block);
		round_trip(&b);
		if (lits_coded(b.c))
			coded++;
		else
			raw++;
		deltas += lits_delta(b.c);
	}
	/* the blocks have to give both layouts, and deltas */
	KUNIT_EXPECT_GE(test, raw, 20);
	KUNIT_EXPECT_GE(test, coded, 20);
	KUNIT_EXPECT_GE(test, deltas, 10);
}

/*
 * Records of period p: a run of n literals every gap bytes, each the byte p
 * before with one of its low 2 bits flipped, the others the byte p before
 */
static void make_records(struct rnd_state *rng, u8 *block, unsigned int p,
			 unsigned int gap, unsigned int n)
{
	unsigned int k;

	for (k = 0; k < p; k++)
		block[k] = prandom_u32_state(rng);
	for (; k < SEQLZ_BLOCK_SIZE; k++) {
		block[k] = block[k - p];
		if (k % gap < n)
			block[k] ^= 1U << prandom_u32_state(rng) % 2;
	}
}

/*
 * The literals of make_records() are coded as deltas to the byte of the last
 * offset, where that is a multiple of 8, see seqlz_delta_dist(). Up to 14
 * literals, as many as the decoder's fast path takes, and 40 for the other
 * path. The periods between them have deltas to the byte 8 before, or none.
 */
static void seqlz_test_delta_distances(struct kunit *test)
{
	/* the gap between runs of literals and their length */
	static const unsigned int runs[][2] = {
		{ 7, 1 }, { 15, 8 }, { 20, 14 }, { 48, 40 }
	};
	unsigned int p, r;
	struct rnd_state rng;
	struct bufs b;

	get_bufs(test, &b);
	prandom_seed_state(&rng, 240);
	for (p = 1; p <= 64; p++)
		for (r = 0; r < ARRAY_SIZE(runs); r++) {
			make_records(&rng, b.block, p, runs[r][0], runs[r][1]);
			round_trip(&b);
			if (p % 8 == 0)
				KUNIT_EXPECT_TRUE_MSG(test, lits_delta(b.c),
						      "no deltas, p %u gap %u",
						      p, runs[r][0]);
		}
}

/*
 * The compressor writes the bytes that the deltas are to between the literals
 * and the bitstream without a check, see ENC_EXCESS. Long runs of literals with
 * matches of 4 bytes from far away have the most bits for a match.
 */
static void seqlz_test_delta_room(struct kunit *test)
{
	struct rnd_state rng;
	unsigned int ll, k;
	struct bufs b;

	get_bufs(test, &b);
	prandom_seed_state(&rng, 241);
	for (ll = 1; ll <= 80; ll++) {
		prandom_bytes_state(&rng, b.block, SEQLZ_BLOCK_SIZE);
		for (k = 64; k + ll + 5 <= SEQLZ_BLOCK_SIZE; k += ll + 5)
			memcpy(b.block + k + ll,
			       b.block + prandom_u32_state(&rng) % (k - 5), 5);
		round_trip(&b);
	}
}

/*
 * The compressor picks how to code the literals from every 7th of them. Here
 * those are the only ones that code well, as deltas, so the block gets larger
 * than with raw literals. The zeros at the start, 2 literals and a match, leave
 * few enough literals that the compressor looks at their deltas at all, see
 * ENC_REF_MAX.
 */
static void seqlz_test_misleading_sample(struct kunit *test)
{
	const unsigned int zeros = 400;
	/* literal k, but for the first 2, is byte first + k */
	const unsigned int first = zeros - 2, n = SEQLZ_BLOCK_SIZE - first;
	struct rnd_state rng;
	struct bufs b;
	unsigned int k;

	get_bufs(test, &b);
	prandom_seed_state(&rng, 242);
	prandom_bytes_state(&rng, b.block, SEQLZ_BLOCK_SIZE);
	memset(b.block, 0, zeros);
	for (k = 14; k < n; k += 7)
		b.block[first + k] = b.block[first + k - 8];
	KUNIT_EXPECT_GT(test, round_trip(&b), SEQLZ_HEADER + n + 16);
	KUNIT_EXPECT_EQ(test, get_unaligned_le16(b.c), SEQLZ_LIT_CODED | n);
	KUNIT_EXPECT_TRUE(test, lits_delta(b.c));
}

/*
 * Damaged blocks: bits flipped or a header byte replaced give a block or
 * -EINVAL, a block cut short or with bytes appended is invalid
 */
static void seqlz_test_damaged(struct kunit *test)
{
	struct rnd_state rng;
	struct bufs b;
	u8 *d;
	int round, len, f, ret;

	get_bufs(test, &b);
	d = must_alloc(test, SEQLZ_COMPRESS_BOUND + 9);
	prandom_seed_state(&rng, 43);
	for (round = 0; round < 1000; round++) {
		make_block(&rng, round, b.block);
		len = seqlz_compress(b.block, b.c, b.cmem);

		memcpy(d, b.c, len);
		for (f = 0; f < 1 + round % 3; f++)
			d[prandom_u32_state(&rng) % len] ^=
				1U << (prandom_u32_state(&rng) % 8);
		ret = decompress(&b, d, len);
		KUNIT_EXPECT_TRUE(test, ret == 0 || ret == -EINVAL);

		memcpy(d, b.c, len);
		d[prandom_u32_state(&rng) % min(len, 1 + round % 24)] =
			prandom_u32_state(&rng);
		ret = decompress(&b, d, len);
		KUNIT_EXPECT_TRUE(test, ret == 0 || ret == -EINVAL);

		expect_invalid(&b, b.c, prandom_u32_state(&rng) % len);

		memcpy(d, b.c, len);
		f = 1 + round % 9;
		prandom_bytes_state(&rng, d + len, f);
		expect_invalid(&b, d, len + f);
	}
}

/*
 * Blocks made here, from the rules of the specification. A code table's
 * canonical codes: shorter codes first, the symbols of one length in the
 * order of their number.
 */
struct code {
	u16 code[SEQLZ_TOKEN_SYMBOLS + 1];
	u8 len[SEQLZ_TOKEN_SYMBOLS + 1];
};

static void canonical(struct code *c, const u8 *len, unsigned int n)
{
	unsigned int count[16] = {}, next[16], first = 0, l, s;

	for (s = 0; s < n; s++)
		count[len[s]]++;
	count[0] = 0;
	for (l = 1; l < 16; l++) {
		first = (first + count[l - 1]) << 1;
		next[l] = first;
	}
	for (s = 0; s < n; s++) {
		c->len[s] = len[s];
		c->code[s] = len[s] ? next[len[s]]++ : 0;
	}
}

/* bits, most significant first */
struct bits {
	u8 *p;
	unsigned int n;
};

static void put(struct bits *w, u32 v, unsigned int n)
{
	while (n--) {
		if (!(w->n & 7))
			w->p[w->n >> 3] = 0;
		w->p[w->n >> 3] |= ((v >> n) & 1) << (7 - (w->n & 7));
		w->n++;
	}
}

static unsigned int bytes(const struct bits *w)
{
	return DIV_ROUND_UP(w->n, 8);
}

struct maker {
	struct kunit *test;
	struct code tok, val, lit;
	u8 streams[SEQLZ_LIT_STREAMS][SEQLZ_BLOCK_SIZE / 8];
	/* where the bitstream of coded_literals()'s block starts */
	unsigned int sequences_at;
};

static void symbol(struct maker *m, struct bits *w, const struct code *c,
		   unsigned int s)
{
	KUNIT_ASSERT_NE(m->test, c->len[s], 0);
	put(w, c->code[s], c->len[s]);
}

/* a token, escaped if it has no code */
static void token(struct maker *m, struct bits *w, unsigned int t)
{
	if (m->tok.len[t]) {
		symbol(m, w, &m->tok, t);
	} else {
		symbol(m, w, &m->tok, SEQLZ_ESCAPE);
		put(w, t, SEQLZ_ESCAPE_BITS);
	}
}

static void put_len_value(struct maker *m, struct bits *w, unsigned int v)
{
	unsigned int b;

	if (v < 16) {
		symbol(m, w, &m->val, v);
		return;
	}
	b = fls(v) - 1;
	symbol(m, w, &m->val, 12 + b);
	put(w, v - (1U << b), b);
}

static struct maker *get_maker(struct kunit *test)
{
	struct maker *m = kunit_kzalloc(test, sizeof(*m), GFP_KERNEL);

	KUNIT_ASSERT_NOT_NULL(test, m);
	m->test = test;
	canonical(&m->tok, seqlz_default_lengths.token, SEQLZ_TOKEN_SYMBOLS + 1);
	canonical(&m->val, seqlz_default_lengths.value, SEQLZ_LEN_SYMBOLS);
	canonical(&m->lit, seqlz_default_lengths.lit[0], 256);
	return m;
}

/*
 * The encoder's codes in seqlz_tables, which a program for the build host
 * writes, against the canonical codes made here from the code lengths: of the
 * tokens, the length values and all literal tables. A symbol without a code has
 * the entry 0, a token without one the escape's code followed by the token.
 */
static void seqlz_test_codes(struct kunit *test)
{
	struct maker *m = get_maker(test);
	u32 *want = kunit_kcalloc(test, SEQLZ_TOKEN_SYMBOLS + 1, sizeof(u32),
				  GFP_KERNEL);
	u16 *want_lit = kunit_kcalloc(test, 256, sizeof(u16), GFP_KERNEL);
	unsigned int k, s;

	KUNIT_ASSERT_NOT_NULL(test, want);
	KUNIT_ASSERT_NOT_NULL(test, want_lit);
	/* code | length << ENC_LEN_AT, the escape's for one without */
	for (s = 0; s <= SEQLZ_TOKEN_SYMBOLS; s++) {
		unsigned int code = m->tok.code[s], len = m->tok.len[s];

		if (len == 0 && s != SEQLZ_ESCAPE) {
			code = m->tok.code[SEQLZ_ESCAPE] << SEQLZ_ESCAPE_BITS | s;
			len = m->tok.len[SEQLZ_ESCAPE] + SEQLZ_ESCAPE_BITS;
		}
		want[s] = code | len << ENC_LEN_AT;
	}
	KUNIT_EXPECT_MEMEQ(test, seqlz_tables.enc.token, want,
			   sizeof(seqlz_tables.enc.token));
	/* code | length << ENC_LEN_AT, 0 behind the last symbol */
	memset(want, 0, sizeof(seqlz_tables.enc.value));
	for (s = 0; s < SEQLZ_LEN_SYMBOLS; s++)
		want[s] = m->val.code[s] | m->val.len[s] << ENC_LEN_AT;
	KUNIT_EXPECT_MEMEQ(test, seqlz_tables.enc.value, want,
			   sizeof(seqlz_tables.enc.value));
	/* length | code << LIT_CODE_AT */
	for (k = 0; k < SEQLZ_LIT_SETS; k++) {
		canonical(&m->lit, seqlz_default_lengths.lit[k], 256);
		for (s = 0; s < 256; s++)
			want_lit[s] = m->lit.len[s] |
				      m->lit.code[s] << LIT_CODE_AT;
		KUNIT_EXPECT_MEMEQ_MSG(test, seqlz_tables.lit[k].enc, want_lit,
				       sizeof(seqlz_tables.lit[k].enc),
				       "literal table %u", k);
	}
}

/*
 * A block of n raw literals k * 7; without bits after them valid only for
 * n = SEQLZ_BLOCK_SIZE
 */
static unsigned int literals_only(u8 *c, unsigned int n)
{
	unsigned int k;

	put_unaligned_le16(n, c);
	for (k = 0; k < n; k++)
		c[2 + k] = k * 7;
	return 2 + n;
}

/*
 * A sequence's token, the bits of its offset, raw, which are those of class
 * cls, and its length values, as the specification orders them
 */
static void put_seq(struct maker *m, struct bits *w, unsigned int ll,
		    unsigned int ml, unsigned int cls, unsigned int raw)
{
	token(m, w,
	      min(ll, SEQLZ_LL_CAP) |
		      min(ml - SEQLZ_MIN_MATCH, SEQLZ_ML_CAP) << SEQLZ_LL_BITS |
		      cls << (SEQLZ_LL_BITS + SEQLZ_ML_BITS));
	put(w, raw, SEQLZ_RAW_BITS(cls));
	if (ll >= SEQLZ_LL_CAP)
		put_len_value(m, w, ll - SEQLZ_LL_CAP);
	if (ml - SEQLZ_MIN_MATCH >= SEQLZ_ML_CAP)
		put_len_value(m, w, ml - SEQLZ_MIN_MATCH - SEQLZ_ML_CAP);
}

/*
 * A block of one literal and a match of ml from 1 back, then the last
 * sequence's last literals; *w gets its bitstream, for more bits after it.
 * Valid where the three fill the block.
 */
static unsigned int match_then_literals(struct maker *m, u8 *c, unsigned int ml,
					unsigned int last, struct bits *w)
{
	unsigned int len = literals_only(c, 1 + last);

	*w = (struct bits){ .p = c + len };
	put_seq(m, w, 1, ml, 0, 0);
	return len + bytes(w);
}

static void seqlz_test_one_sequence(struct kunit *test)
{
	struct maker *m = get_maker(test);
	unsigned int len, k, before;
	struct bufs b;
	struct bits w;

	get_bufs(test, &b);
	/* one literal, 0, and a match of the rest of the block */
	len = match_then_literals(m, b.c, SEQLZ_BLOCK_SIZE - 1, 0, &w);
	memset(b.want, 0, SEQLZ_BLOCK_SIZE);
	expect_block(&b, b.c, len, b.want);
	/* a byte more, and if there is room, a bit after the last code */
	b.c[len] = 0;
	expect_invalid(&b, b.c, len + 1);
	if (w.n % 8) {
		b.c[len - 1] |= 1;
		expect_invalid(&b, b.c, len);
	}

	/* a block of literals only has no bits */
	len = literals_only(b.c, SEQLZ_BLOCK_SIZE);
	for (k = 0; k < SEQLZ_BLOCK_SIZE; k++)
		b.want[k] = k * 7;
	expect_block(&b, b.c, len, b.want);
	/*
	 * so anything after its literals, even a 0 byte, is invalid: the
	 * decoder reads no token there, the end check finds the byte unread
	 */
	b.c[len] = 0;
	expect_invalid(&b, b.c, len + 1);
	/* and as many literals as the block has bytes */
	len = literals_only(b.c, SEQLZ_BLOCK_SIZE - 1);
	expect_invalid(&b, b.c, len);

	/*
	 * A match that ends where the literals left fill the block, then a
	 * token of one sequence more, with 12 bits of offset so that the block
	 * gets at least a byte longer: the last sequence has no token.
	 */
	len = match_then_literals(m, b.c, SEQLZ_BLOCK_SIZE - 2, 1, &w);
	KUNIT_ASSERT_EQ(test, decompress(&b, b.c, len), 0);
	before = bytes(&w);
	put_seq(m, &w, 1, SEQLZ_MIN_MATCH, 3, 1);
	KUNIT_ASSERT_GT(test, bytes(&w), before);
	expect_invalid(&b, b.c, len - before + bytes(&w));
}

/*
 * A block of 2 literals: a sequence of 1 literal and a match of 4, then the
 * escape and the token idx in SEQLZ_ESCAPE_BITS bits for a sequence of
 * covers bytes, then 1 literal and a match up to the block's end
 */
static unsigned int escaped(struct maker *m, u8 *c, unsigned int idx,
			    unsigned int covers)
{
	unsigned int len = literals_only(c, 2);
	struct bits w = { .p = c + len };

	put_seq(m, &w, 1, SEQLZ_MIN_MATCH, 0, 0);
	symbol(m, &w, &m->tok, SEQLZ_ESCAPE);
	put(&w, idx, SEQLZ_ESCAPE_BITS);
	put_seq(m, &w, 1, SEQLZ_BLOCK_SIZE - 2 - SEQLZ_MIN_MATCH - covers, 0,
		0);
	return len + bytes(&w);
}

/*
 * A block whose first sequence has ll literals, a match of 4 and the offset
 * raw of class cls; then 20 sequences of 1 literal and a match of 4 from 5
 * back, which give the bitstream the length the decoder's fast path needs,
 * one sequence with a match up to 8 bytes before the block's end, and 8
 * literals. With ll below SEQLZ_LL_CAP the first sequence has no length value
 * and takes the fast path, else the slow one.
 */
static unsigned int first_offset(struct maker *m, u8 *c, unsigned int ll,
				 unsigned int cls, unsigned int raw)
{
	const unsigned int fill = 20, rest = 8;
	unsigned int len = literals_only(c, ll + fill + 1 + rest), k,
		     at = ll + SEQLZ_MIN_MATCH + fill * (1 + SEQLZ_MIN_MATCH);
	struct bits w = { .p = c + len };

	put_seq(m, &w, ll, SEQLZ_MIN_MATCH, cls, raw);
	for (k = 0; k < fill; k++)
		put_seq(m, &w, 1, SEQLZ_MIN_MATCH, 2, 5);
	put_seq(m, &w, 1, SEQLZ_BLOCK_SIZE - at - 1 - rest, 0, 0);
	return len + bytes(&w);
}

/* what coded_literals() does to the block it makes */
enum damage {
	GOOD,
	TOO_SHORT, /* a byte less than the least a coded block has */
	BIT_4, /* a bit that says nothing set next to the table's number */
	STREAM_0_LONGER, /* stream 0 a 0 byte longer than its codes */
	BYTE_TO_STREAM_1, /* stream 0's last byte counted in stream 1 */
	PADDING_BIT, /* the lowest bit of stream 0's last byte set */
	SIZES_PAST_END, /* stream 7's size the largest there is */
	DAMAGES,
};

/*
 * A block of n literals lit(k, arg), coded with literal table 0, then a match
 * of offset 1 up to the end of the block: valid, as the specification has it,
 * unless damaged. Returns its length, or 0 where n and the literals leave
 * nothing to damage that way.
 */
static unsigned int coded_literals(struct maker *m, u8 *c, unsigned int n,
				   u8 (*lit)(unsigned int k, unsigned int arg),
				   unsigned int arg, enum damage damage)
{
	/* the most bytes of a stream, and the bits of a size that holds them */
	const unsigned int most = DIV_ROUND_UP(DIV_ROUND_UP(n, 8) * 10, 8);
	const unsigned int width = fls(most), max_size = BIT(width) - 1;
	/* the bytes of each stream, and the sizes the header gives */
	unsigned int size[SEQLZ_LIT_STREAMS], told[SEQLZ_LIT_STREAMS];
	struct bits s[SEQLZ_LIT_STREAMS], w;
	unsigned int at, j, k, q;

	for (j = 0; j < SEQLZ_LIT_STREAMS; j++)
		s[j] = (struct bits){ .p = m->streams[j] };
	for (k = 0; k < n; k++)
		symbol(m, &s[k % SEQLZ_LIT_STREAMS], &m->lit, lit(k, arg));
	for (j = 0; j < SEQLZ_LIT_STREAMS; j++)
		size[j] = bytes(&s[j]);
	if (damage == STREAM_0_LONGER)
		m->streams[0][size[0]++] = 0;
	if (damage == PADDING_BIT) {
		if (s[0].n % 8 == 0)
			return 0;
		m->streams[0][size[0] - 1] |= 1;
	}
	memcpy(told, size, sizeof(told));
	if (damage == BYTE_TO_STREAM_1) {
		told[0]--;
		told[1]++;
	}
	if (damage == SIZES_PAST_END) {
		if (told[7] == max_size)
			return 0;
		told[7] = max_size;
	}
	if (told[0] > max_size || told[1] > max_size)
		return 0;

	put_unaligned_le16(SEQLZ_LIT_CODED | n, c);
	c[2] = damage == BIT_4 ? BIT(4) : 0;
	/* the sizes are one number of 8 * width bits, little endian */
	memset(c + 3, 0, width);
	for (q = 0; q < 8 * width; q++)
		c[3 + q / 8] |= ((told[q / width] >> (q % width)) & 1)
				<< (q % 8);
	at = 3 + width;
	for (j = 0; j < SEQLZ_LIT_STREAMS; j++) {
		memcpy(c + at, m->streams[j], size[j]);
		at += size[j];
	}

	/*
	 * ll and ml - 4 above what the token holds, class 0, so offset 1; the
	 * last sequence, without literals, has no bits
	 */
	m->sequences_at = at;
	w = (struct bits){ .p = c + at };
	token(m, &w, SEQLZ_LL_CAP + (SEQLZ_ML_CAP << SEQLZ_LL_BITS));
	put_len_value(m, &w, n - SEQLZ_LL_CAP);
	put_len_value(m, &w, SEQLZ_BLOCK_SIZE - n - 4 - SEQLZ_ML_CAP);
	return damage == TOO_SHORT ? SEQLZ_LIT_BLOCK_MIN - 1 : at + bytes(&w);
}

static u8 same(unsigned int k, unsigned int b)
{
	return b;
}

/*
 * Codes of 9 and of 10 bits: 57 bits after a stream's last load are then 5
 * codes of 10 bits and 7 bits of the first byte, which codes of one even
 * length never give
 */
static u8 mixed(unsigned int k, unsigned int seed)
{
	return ((k + 1) * 2654435761U + seed * 40503U) >> 31 ? 0xff : 0x71;
}

static void check_coded(struct maker *m, struct bufs *b, unsigned int n,
			u8 (*lit)(unsigned int k, unsigned int arg),
			unsigned int arg)
{
	struct kunit *test = m->test;
	unsigned int len, k;
	enum damage d;

	len = coded_literals(m, b->c, n, lit, arg, GOOD);
	KUNIT_ASSERT_EQ_MSG(test, decompress(b, b->c, len), 0,
			    "n %u arg %u", n, arg);
	for (k = 0; k < SEQLZ_BLOCK_SIZE; k++)
		b->want[k] = lit(min(k, n - 1), arg);
	KUNIT_ASSERT_MEMEQ_MSG(test, b->out, b->want, SEQLZ_BLOCK_SIZE,
			       "n %u arg %u", n, arg);
	/*
	 * the 16 bytes behind the literals, which the copies read too, are not
	 * those of an earlier block
	 */
	KUNIT_EXPECT_NULL_MSG(test, memchr_inv(b->dmem + n, 0, 16),
			      "n %u arg %u", n, arg);
	for (d = GOOD + 1; d < DAMAGES; d++) {
		len = coded_literals(m, b->c, n, lit, arg, d);
		if (!len)
			continue;
		KUNIT_EXPECT_EQ_MSG(test, decompress(b, b->c, len),
				    -EINVAL, "n %u arg %u damage %d", n, arg,
				    d);
		/*
		 * All of these fail before the first byte of the block is
		 * written. What the decoder needs may not be in the block: a
		 * page that others write to at the same time.
		 */
		KUNIT_EXPECT_NULL_MSG(test,
				      memchr_inv(b->out, 0xa5, SEQLZ_BLOCK_SIZE),
				      "n %u arg %u damage %d", n, arg, d);
	}
}

/*
 * Literal streams whose codes end at every place of a byte. The decoder once
 * read a stream's last bits after its codes from its register instead of the
 * block, where the 1 that marks how far it read can be.
 */
static void seqlz_test_coded_literals(struct kunit *test)
{
	static const u8 values[] = { 0x65, 0x71, 0x00, 0xff };
	struct maker *m = get_maker(test);
	unsigned int n, i;
	struct bufs b;

	get_bufs(test, &b);
	for (i = 0; i < ARRAY_SIZE(values); i++)
		for (n = 16; n < 600; n++)
			check_coded(m, &b, n, same, values[i]);
	for (i = 0; i < 4; i++)
		for (n = 300; n < 600; n++)
			check_coded(m, &b, n, mixed, i);
}

/*
 * Blocks invalid by one rule each, which seqlz_test_damaged() may or may not
 * make; where it is simple, also the block with the least change that makes it
 * valid, so that the invalid one fails at the check meant
 */
static void seqlz_test_invalid(struct kunit *test)
{
	static const unsigned int lls[] = { 2, SEQLZ_LL_CAP + 1 };
	struct maker *m = get_maker(test);
	unsigned int len, ll, ml, v, k;
	struct bufs b;
	struct bits w;

	get_bufs(test, &b);
	/* shorter than the u16 every block starts with */
	expect_invalid(&b, b.c, 0);
	b.c[0] = 0;
	expect_invalid(&b, b.c, 1);

	/*
	 * An escaped token the escape has no room for: SEQLZ_TOKEN_SYMBOLS and
	 * above. The decoder would take it as a sequence without literals and
	 * match, so only its check of the number rejects the block.
	 */
	len = escaped(m, b.c, 0, SEQLZ_MIN_MATCH);
	KUNIT_ASSERT_EQ(test, decompress(&b, b.c, len), 0);
	len = escaped(m, b.c, SEQLZ_TOKEN_SYMBOLS, 0);
	expect_invalid(&b, b.c, len);
	len = escaped(m, b.c, BIT(SEQLZ_ESCAPE_BITS) - 1, 0);
	expect_invalid(&b, b.c, len);

	/*
	 * Offset 0, class 1 with its bit 0, and an offset past the bytes
	 * written, on the fast path and with a literal length value on the
	 * slow path. Offset 2, and an offset of all the bytes written, are
	 * valid.
	 */
	for (k = 0; k < ARRAY_SIZE(lls); k++) {
		ll = lls[k];
		len = first_offset(m, b.c, ll, 1, 1);
		KUNIT_ASSERT_EQ(test, decompress(&b, b.c, len), 0);
		len = first_offset(m, b.c, ll, 1, 0);
		KUNIT_EXPECT_EQ_MSG(test, decompress(&b, b.c, len),
				    -EINVAL, "ll %u", ll);
		len = first_offset(m, b.c, ll, 2, ll);
		KUNIT_ASSERT_EQ(test, decompress(&b, b.c, len), 0);
		len = first_offset(m, b.c, ll, 2, ll + 1);
		KUNIT_EXPECT_EQ_MSG(test, decompress(&b, b.c, len),
				    -EINVAL, "ll %u", ll);
	}

	/* a match one byte past the block's end */
	len = match_then_literals(m, b.c, SEQLZ_BLOCK_SIZE - 1, 0, &w);
	KUNIT_ASSERT_EQ(test, decompress(&b, b.c, len), 0);
	len = match_then_literals(m, b.c, SEQLZ_BLOCK_SIZE, 0, &w);
	expect_invalid(&b, b.c, len);

	/*
	 * Lengths that only a block of 16 KiB can have: the smallest and the
	 * largest of the last two symbols of the length values, for a match and
	 * for literals
	 */
	for (v = SEQLZ_BLOCK_SIZE; v < 1U << SEQLZ_MAX_BLOCK_BITS;
	     v = is_power_of_2(v) ? 2 * v - 1 : v + 1) {
		ml = SEQLZ_MIN_MATCH + SEQLZ_ML_CAP + v;
		len = match_then_literals(m, b.c, ml, 0, &w);
		expect_invalid(&b, b.c, len);
		len = literals_only(b.c, 100);
		w = (struct bits){ .p = b.c + len };
		put_seq(m, &w, SEQLZ_LL_CAP + v, SEQLZ_MIN_MATCH, 2, 1);
		expect_invalid(&b, b.c, len + bytes(&w));
	}

	/*
	 * A block that wants more bits than it has: its match length value
	 * 2048 ends in 11 bits 0, so its last byte is 0. Without that byte the
	 * decoder reads the same zeros, the block decodes to the same bytes,
	 * and only the bits it took past the end make it invalid.
	 */
	len = match_then_literals(m, b.c, SEQLZ_MIN_MATCH + SEQLZ_ML_CAP + 2048,
				  SEQLZ_BLOCK_SIZE - 1 - SEQLZ_MIN_MATCH -
					  SEQLZ_ML_CAP - 2048,
				  &w);
	KUNIT_ASSERT_EQ(test, b.c[len - 1], 0);
	KUNIT_ASSERT_EQ(test, decompress(&b, b.c, len), 0);
	expect_invalid(&b, b.c, len - 1);

	/* raw literals: more than the block has bytes, or than it holds */
	len = literals_only(b.c, SEQLZ_BLOCK_SIZE);
	expect_invalid(&b, b.c, len - 1);
	len = literals_only(b.c, SEQLZ_BLOCK_SIZE + 1);
	expect_invalid(&b, b.c, len);

	/* coded literals, more than the block holds */
	len = coded_literals(m, b.c, 100, same, 0x65, GOOD);
	KUNIT_ASSERT_EQ(test, decompress(&b, b.c, len), 0);
	put_unaligned_le16(SEQLZ_LIT_CODED | (SEQLZ_BLOCK_SIZE + 1), b.c);
	expect_invalid(&b, b.c, len);

	/*
	 * Sequences that take more literals than there are, all on the fast
	 * path, which does not check that. The work memory behind the literals
	 * holds those of an earlier block, 0xee here: none may reach the block,
	 * which can be a page that its owner reads also after an error.
	 */
	coded_literals(m, b.c, 100, same, 0x65, GOOD);
	w = (struct bits){ .p = b.c + m->sequences_at };
	for (k = 0; k < 100; k++)
		put_seq(m, &w, SEQLZ_LL_CAP - 1, SEQLZ_MIN_MATCH, 0, 0);
	expect_invalid(&b, b.c, m->sequences_at + bytes(&w));
	KUNIT_EXPECT_NULL(test, memchr(b.out, 0xee, SEQLZ_BLOCK_SIZE));
}

static struct kunit_case seqlz_test_cases[] = {
	KUNIT_CASE(seqlz_test_tables),
	KUNIT_CASE(seqlz_test_codes),
	KUNIT_CASE(seqlz_test_example),
	KUNIT_CASE(seqlz_test_round_trip),
	KUNIT_CASE(seqlz_test_delta_distances),
	KUNIT_CASE(seqlz_test_delta_room),
	KUNIT_CASE(seqlz_test_misleading_sample),
	KUNIT_CASE(seqlz_test_damaged),
	KUNIT_CASE(seqlz_test_one_sequence),
	KUNIT_CASE(seqlz_test_invalid),
	KUNIT_CASE(seqlz_test_coded_literals),
	{}
};

static struct kunit_suite seqlz_test_suite = {
	.name = "seqlz",
	.test_cases = seqlz_test_cases,
};

kunit_test_suite(seqlz_test_suite);

MODULE_LICENSE("Dual MIT/GPL");
MODULE_DESCRIPTION("KUnit tests for seqlz");
/* seqlz_tables, which seqlz_test_codes() checks */
MODULE_IMPORT_NS("EXPORTED_FOR_KUNIT_TESTING");
