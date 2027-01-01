// SPDX-License-Identifier: GPL-2.0-only OR MIT
/*
 * The compressor's literals: they stay raw, or they or their deltas to earlier
 * bytes of the block are coded, with one of the fixed literal tables at
 * SEQLZ_LEVEL_CODED, and at SEQLZ_LEVEL_OWN also with a table of the block's
 * own. Level 3's code follows level 2's, which it builds on.
 */
#include <linux/bits.h>
#include <linux/build_bug.h>
#include <linux/limits.h>
#include <linux/math64.h>
#include <linux/minmax.h>
#include <linux/stddef.h>
#include <linux/string.h>
#include <linux/swab.h>
#include <linux/unaligned.h>

#include "seqlz_internal.h"

#if SEQLZ_LEVELS >= 2
/*
 * The table with the fewest bits, from the sums of lanes_spill(); the first one
 * on a tie. Its bits go to *bits.
 */
static __always_inline unsigned int lit_best_set(u64 even, u64 odd,
						 unsigned int *bits)
{
	unsigned int best = ~0U, k;

	for (k = 0; k < SEQLZ_LIT_SETS; k++) {
		u64 lanes = k & 1U ? odd : even;
		unsigned int v = (u16)(lanes >> (16U * (k / 2)));

		best = min(best, v << 4 | k);
	}
	*bits = best >> 4;
	return best & 15U;
}

/*
 * Adds the 8 lanes of 8 bits of the sum x to the 4 lanes of 16 bits of even
 * and odd: tables 0, 2, 4 and 6 to even, 1, 3, 5 and 7 to odd
 */
static __always_inline void lanes_spill(u64 x, u64 *even, u64 *odd)
{
	/* every second byte */
	const u64 lanes = 0x00ff00ff00ff00ffULL;

	*even += x & lanes;
	*odd += x >> 8 & lanes;
}

/*
 * Appends one literal's code to a stream's accumulator. The enc[] entry has the
 * code's length in its low bits and the code from bit 8 on, see build_lit(). A
 * stream's entries are also summed into bits, on top of the bits left from
 * before the last flush: the low byte of the sum is the bits in the
 * accumulator that are not written yet, at most 7 + LIT_FLUSH_RUN * 10, which
 * fits. What the codes add above the low byte is never read.
 */
static __always_inline u64 lit_put(u64 acc, unsigned int *bits, const u32 *enc,
				   u8 b)
{
	u32 e = enc[b];

	acc = acc << (e & 63U) | e >> 8;
	*bits += e;
	return acc;
}

/*
 * Writes the whole bytes of a stream's accumulator and returns p moved on by
 * them, as enc_flush() does for the sequences. The low byte of bits is the
 * bits not written yet, see lit_put(); the at most 7 of them that stay are
 * what bits is afterwards. 8 bytes at once, a stream's slot has room for them,
 * see LIT_SLOT.
 */
static __always_inline u8 *lit_flush(u8 *p, u64 acc, unsigned int *bits)
{
	unsigned int n = *bits & 255U;

	put_unaligned_le64(swab64(acc << ((64U - n) & 63U)), p);
	p += n >> 3;
	*bits = n & 7U;
	return p;
}

/*
 * The literals of a stream between two flushes: their codes, of up to
 * SEQLZ_LIT_BITS bits, and the 7 bits a flush can leave fit the accumulator.
 */
#define LIT_FLUSH_RUN 5U
static_assert(7U + LIT_FLUSH_RUN * SEQLZ_LIT_BITS <= 64U,
	      "a run of codes fits the accumulator");

/*
 * Writes the n_literals literals into the 8 streams, in slots that start at
 * q[0] to q[7]. Literal k goes into stream k % 8, most significant bit first,
 * see seqlz_decode_literals(). Four streams at a time, each with an accumulator
 * of its own, so that their shifts run side by side. ends gets where each
 * stream ends, the partly used last byte included.
 */
static __always_inline void lit_streams(const u32 *enc, const u8 *literals,
					unsigned int n_literals, u8 *const *q,
					u8 **ends)
{
	/* the literals between two flushes, of all 8 streams */
	const unsigned int run = LIT_FLUSH_RUN * SEQLZ_LIT_STREAMS;
	unsigned int half, k, j;

	for (half = 0; half < SEQLZ_LIT_STREAMS; half += 4) {
		/* each stream's write position */
		u8 *p0 = q[half], *p1 = q[half + 1];
		u8 *p2 = q[half + 2], *p3 = q[half + 3];
		/* each stream's accumulator, see lit_put() and lit_flush() */
		u64 a0 = 0, a1 = 0, a2 = 0, a3 = 0;
		unsigned int b0 = 0, b1 = 0, b2 = 0, b3 = 0;
		/* this half's 4 of the next 8 literals */
		const u8 *l = literals + half;

		/*
		 * A run of literals, then a flush. The loop stops before a run
		 * that the literals do not fill, so the rest below has at most
		 * LIT_FLUSH_RUN per stream.
		 */
		for (k = half; k + run - 4U < n_literals; k += run, l += run) {
			for (j = 0; j < run; j += SEQLZ_LIT_STREAMS) {
				a0 = lit_put(a0, &b0, enc, l[j]);
				a1 = lit_put(a1, &b1, enc, l[j + 1]);
				a2 = lit_put(a2, &b2, enc, l[j + 2]);
				a3 = lit_put(a3, &b3, enc, l[j + 3]);
			}
			p0 = lit_flush(p0, a0, &b0);
			p1 = lit_flush(p1, a1, &b1);
			p2 = lit_flush(p2, a2, &b2);
			p3 = lit_flush(p3, a3, &b3);
		}
		/*
		 * the rest, at most LIT_FLUSH_RUN literals per stream; the
		 * other half's 4 of every 8 are skipped
		 */
		for (; k < n_literals; k++) {
			switch (k % SEQLZ_LIT_STREAMS) {
			case 0:
			case 4:
				a0 = lit_put(a0, &b0, enc, literals[k]);
				break;
			case 1:
			case 5:
				a1 = lit_put(a1, &b1, enc, literals[k]);
				break;
			case 2:
			case 6:
				a2 = lit_put(a2, &b2, enc, literals[k]);
				break;
			default:
				a3 = lit_put(a3, &b3, enc, literals[k]);
			}
			if ((k & 3U) == 3U)
				k += 4;
		}
		p0 = lit_flush(p0, a0, &b0);
		p1 = lit_flush(p1, a1, &b1);
		p2 = lit_flush(p2, a2, &b2);
		p3 = lit_flush(p3, a3, &b3);
		/* a stream's end: its last byte, partly used, counts */
		ends[half] = p0 + (b0 != 0);
		ends[half + 1] = p1 + (b1 != 0);
		ends[half + 2] = p2 + (b2 != 0);
		ends[half + 3] = p3 + (b3 != 0);
	}
}

/*
 * The 8 stream sizes, width bits each, lowest bit first: exactly width bytes
 * at p.
 */
static void lit_sizes(u8 *p, const unsigned int *sizes, unsigned int width)
{
	u64 acc = 0;
	unsigned int cnt = 0, j;

	for (j = 0; j < SEQLZ_LIT_STREAMS; j++) {
		acc |= (u64)sizes[j] << cnt;
		for (cnt += width; cnt >= 8U; cnt -= 8U) {
			*p++ = (u8)acc;
			acc >>= 8;
		}
	}
}

/* coded literals must save 1/16 of the literals, a shift of 4 */
#define LIT_SAVES_SHIFT 4

/*
 * Whether the literals stay raw: the coded ones, with coded_min bytes and
 * margin more, must save 1/16 of the literals.
 */
static __always_inline bool lit_stays_raw(unsigned int n_literals,
					  unsigned int coded,
					  unsigned int coded_min,
					  unsigned int margin)
{
	return coded + coded_min >=
	       n_literals - (n_literals >> LIT_SAVES_SHIFT) + margin;
}

/*
 * Every LIT_SAMPLE_STEP-th literal is priced for the fixed tables, to choose
 * one and to tell whether the literals stay raw. A prime step, so that it does
 * not price the same byte of each 4- or 8-byte field.
 */
#define LIT_SAMPLE_STEP 7U
/*
 * Where the sample says the literals stay raw by this many bytes or more, they
 * do, and no stream is written: a block the sample misjudges by that much is
 * rare.
 */
#define LIT_SAMPLE_MARGIN 8U
/*
 * A stream's slot in bytes: the longest stream of n literals at the longest
 * code, plus 1 for its partly used last byte and 8 for lit_flush()'s 8-byte
 * stores. Slots spare a pass that prices every literal for the stream sizes.
 */
#define LIT_SLOT(n) \
	(((n) / SEQLZ_LIT_STREAMS + 1U) * SEQLZ_LIT_BITS / 8U + 1U + 8U)
static_assert(SEQLZ_LIT_STREAMS * LIT_SLOT(SEQLZ_BLOCK_SIZE) <=
		      sizeof_field(struct seqlz_state, slots),
	      "the streams' slots fit the matcher's state");
static_assert(
	SEQLZ_LIT_HEADER(SEQLZ_SIZE_BITS_MAX) + 7U <=
		SEQLZ_HEADER + SEQLZ_LIT_CODED_MIN,
	"the coded literals and the 7 bytes after them fit before the bitstream");
static_assert((SEQLZ_BLOCK_SIZE / LIT_SAMPLE_STEP + 1U) * SEQLZ_LIT_BITS <
		      BIT(16),
	      "the sampled bits fit a lane of pick_table()'s sums");

/*
 * The bits the stream sizes are written in: as many as the largest needs, at
 * least SEQLZ_SIZE_BITS_MIN.
 */
static unsigned int size_width(const unsigned int *sizes)
{
	unsigned int all = 1U << (SEQLZ_SIZE_BITS_MIN - 1U), j;

	for (j = 0; j < SEQLZ_LIT_STREAMS; j++)
		all |= sizes[j];
	return 32U - (unsigned int)__builtin_clz(all);
}

/* how a block's literals are coded, for code_slots() */
struct lit_code {
	unsigned int n_literals;
	const u32 *enc; /* the codes, of a fixed table or the block's own */
	unsigned int set; /* the fixed table's number, or SEQLZ_LIT_OWN */
	unsigned int coded_min; /* see lit_stays_raw() */
	bool deltas; /* whether the literals are their deltas */
	const u8 *desc; /* the description of a table of the block's own */
	unsigned int n_desc; /* its bytes, 0 with a fixed table */
};

/*
 * Picks the fixed table that codes the literals in the fewest bits, or their
 * deltas, to the bytes at refs, if there are any and that saves
 * SEQLZ_DELTA_SAVES bytes: by every step-th one. The table and the choice go to
 * c. Returns the bytes of the coded literals, by the sample.
 */
static __always_inline unsigned int
pick_table(const u8 *literals, const u8 *refs, unsigned int n_literals,
	   unsigned int step, struct lit_code *c)
{
	/* the sampled bits of the literals and of their deltas, see lit_best_set() */
	u64 even = 0, odd = 0, deven = 0, dodd = 0;
	unsigned int k, j, set, bits, coded;

	for (k = 0; k < n_literals; k += LIT_COST_RUN * step) {
		unsigned int end = min(n_literals, k + LIT_COST_RUN * step);
		u64 x = 0, y = 0;

		for (j = k; j < end; j += step) {
			x += seqlz_tables.lit_cost[literals[j]];
			if (refs)
				y += seqlz_tables
					     .lit_cost[literals[j] ^ refs[j]];
		}
		lanes_spill(x, &even, &odd);
		lanes_spill(y, &deven, &dodd);
	}
	c->set = lit_best_set(even, odd, &bits);
	coded = (bits * step + 7U) / 8U;
	if (!refs)
		return coded;
	set = lit_best_set(deven, dodd, &bits);
	bits = (bits * step + 7U) / 8U;
	if (bits + SEQLZ_DELTA_SAVES >= coded)
		return coded;
	c->set = set;
	c->deltas = true;
	return bits;
}

/* writes the n deltas of the literals to the bytes at refs, up to 7 more */
static __always_inline void write_deltas(u8 *out, const u8 *literals,
					 const u8 *refs, unsigned int n)
{
	unsigned int k;

	for (k = 0; k < n; k += 8)
		put_unaligned_le64(get_unaligned_le64(literals + k) ^
					   get_unaligned_le64(refs + k),
				   out + k);
}

/*
 * Codes the literals, or their deltas, as c says, and writes the block's header
 * and them to d, over the raw literals there. The streams are written into
 * slots of LIT_SLOT bytes at slots first. Returns the end of the coded
 * literals, where the bitstream goes, or NULL, with d as it was, if the
 * literals stay raw.
 *
 * Not inlined: one copy of it, and its arrays not in seqlz_code_own()'s stack
 * frame. The number of literals is in c for the same reason: gcc makes another
 * copy for a constant argument.
 */
static noinline u8 *code_slots(u8 *d, const u8 *literals, u8 *slots,
			       const struct lit_code *c)
{
	const unsigned int n_literals = c->n_literals;
	const unsigned int slot = LIT_SLOT(n_literals);
	unsigned int k, j, width, coded = 0;
	unsigned int sizes[SEQLZ_LIT_STREAMS];
	/* where each stream starts, and where it ends */
	u8 *q[SEQLZ_LIT_STREAMS], *ends[SEQLZ_LIT_STREAMS];
	u8 *out;

	for (j = 0; j < SEQLZ_LIT_STREAMS; j++)
		q[j] = slots + j * slot;
	lit_streams(c->enc, literals, n_literals, q, ends);
	for (j = 0; j < SEQLZ_LIT_STREAMS; j++) {
		sizes[j] = (unsigned int)(ends[j] - q[j]);
		coded += sizes[j];
	}
	if (lit_stays_raw(n_literals, c->n_desc + coded, c->coded_min, 0))
		return NULL;
	width = size_width(sizes);
	/*
	 * The header. byte 2: the literals' code in bits 0 to 3,
	 * width - SEQLZ_SIZE_BITS_MIN in bits 4 to 6, in bit 7 whether they are
	 * deltas.
	 */
	put_unaligned_le16((u16)(SEQLZ_LIT_CODED | n_literals), d);
	d[2] = (u8)(c->set |
		    (width - SEQLZ_SIZE_BITS_MIN) << SEQLZ_LIT_WIDTH_AT |
		    (unsigned int)c->deltas << SEQLZ_LIT_DELTA_AT);
	lit_sizes(d + SEQLZ_LIT_HEADER(0), sizes, width);
	out = d + SEQLZ_LIT_HEADER(width);
	if (c->n_desc)
		memcpy(out, c->desc, c->n_desc);
	out += c->n_desc;
	/*
	 * The streams into place, 8 bytes at a time, up to 7 past a stream's
	 * end: into the next one's place, which is written next, or after the
	 * last one into what the coded literals save. Reads past a stream's end
	 * stay in its slot.
	 */
	for (j = 0; j < SEQLZ_LIT_STREAMS; j++) {
		for (k = 0; k < sizes[j]; k += 8)
			put_unaligned_le64(get_unaligned_le64(q[j] + k),
					   out + k);
		out += sizes[j];
	}
	return out;
}

/*
 * The literals at SEQLZ_LEVEL_CODED: codes the n_literals raw ones in d with a
 * fixed table, or their deltas, where that saves more than 1/16 of them plus
 * SEQLZ_LIT_CODED_MIN bytes, not counting the header of the coded literals, 8
 * to 15 bytes. Decoding coded literals costs time per byte, so they are coded
 * only where that saves enough. refs has the bytes that the deltas are to, or is
 * NULL, and is overwritten. The slots are in the matcher's state, so a block is
 * coded in any dst it fits into raw. Returns what code_slots() does.
 */
u8 *seqlz_code_literals(u8 *d, unsigned int n_literals, u8 *refs, u8 *slots)
{
	struct lit_code c = { .n_literals = n_literals,
			      .coded_min = SEQLZ_LIT_CODED_MIN };
	const u8 *literals = d + SEQLZ_HEADER;
	unsigned int coded =
		pick_table(literals, refs, n_literals, LIT_SAMPLE_STEP, &c);

	/* raw by the sample, with the margin: no streams */
	if (lit_stays_raw(n_literals, coded, SEQLZ_LIT_CODED_MIN,
			  LIT_SAMPLE_MARGIN))
		return NULL;
	c.enc = seqlz_tables.lit[c.set].enc;
	if (c.deltas) {
		write_deltas(refs, literals, refs, n_literals);
		literals = refs;
	}
	return code_slots(d, literals, slots, &c);
}

/*
 * A block with more than ENC_REF_MAX literals: all its bytes as literals, coded
 * as their deltas to the byte 8 before, where that pays. At every level with a
 * fixed table: such a block is rare, and its matches save little. Returns
 * the end of the block in d, or NULL, with d as it was. Once the deltas are in
 * d, over the raw literals there, it returns a whole block in any case.
 */
u8 *seqlz_code_page(u8 *d, const u8 *src, u8 *slots)
{
	struct lit_code c = { .n_literals = SEQLZ_BLOCK_SIZE,
			      .coded_min = SEQLZ_LIT_CODED_MIN };
	u8 *literals = d + SEQLZ_HEADER, *out;
	/* the first 16 are as they are, see seqlz_delta_dist() */
	unsigned int coded = pick_table(
		src + 16, src + 8, SEQLZ_BLOCK_SIZE - 16, LIT_SAMPLE_STEP, &c);

	if (!c.deltas || lit_stays_raw(SEQLZ_BLOCK_SIZE, coded,
				       SEQLZ_LIT_CODED_MIN, LIT_SAMPLE_MARGIN))
		return NULL;
	c.enc = seqlz_tables.lit[c.set].enc;
	memcpy(literals, src, 16);
	write_deltas(literals + 16, src + 16, src + 8, SEQLZ_BLOCK_SIZE - 16);
	out = code_slots(d, literals, slots, &c);
	if (out)
		return out;
	/* the sample was wrong: a block of raw literals only */
	put_unaligned_le16(SEQLZ_BLOCK_SIZE, d);
	memcpy(literals, src, SEQLZ_BLOCK_SIZE);
	return literals + SEQLZ_BLOCK_SIZE;
}

#if SEQLZ_LEVELS >= 3
/*
 * Counts the literals' bytes, for a table of the block's own: the even literals
 * in freq[0], the odd ones in freq[1], so that a run of one byte does not wait
 * for its own count. 8 literals from one load.
 */
static __always_inline void lit_count(const u8 *literals,
				      unsigned int n_literals, u16 (*freq)[256])
{
	unsigned int k, j;

	for (k = 0; k + 8U <= n_literals; k += 8) {
		u64 w = get_unaligned_le64(literals + k);

		for (j = 0; j < 8; j++)
			freq[j & 1U][w >> (8U * j) & 255U]++;
	}
	for (; k < n_literals; k++)
		freq[k & 1U][literals[k]]++;
}

/*
 * A literal table of the block's own, see SEQLZ_LIT_OWN: what the encoder needs
 * for it, in the last OWN_WORK bytes of the matcher's state.
 */
#define OWN_WORK 4096U
#define OWN_WORK_AT (sizeof_field(struct seqlz_state, work) - OWN_WORK)
/*
 * The room for the description. It takes at most 256 bytes, 8 bits for each of
 * the 256 byte values: a byte with a code takes a symbol of at most
 * SEQLZ_OWN_CODE_BITS, 8, and a run of r bytes before it 8 + fls(r) - 1
 * bits, at most 8 for each of the r + 1. A power of 2 above that, own_put()
 * masks its index with it, so that the compiler sees the bound.
 */
#define OWN_DESC_ROOM 512U
/*
 * A policy knob, not a bound: below this many literals, a table of the block's
 * own saves too little for the time it takes to build.
 */
#define OWN_LITERALS_MIN 1280U

/* and only where it saves this many bytes against the best fixed table */
#define OWN_SAVES_MIN 32U
/*
 * At this level every OWN_SAMPLE_STEP-th literal chooses the fixed table and
 * prices it, a prime as LIT_SAMPLE_STEP is.
 */
#define OWN_SAMPLE_STEP 11U
/*
 * A policy knob: the estimate of own_code() is rough, so the code is built only
 * if it saves OWN_EST_MARGIN more than OWN_SAVES_MIN.
 */
#define OWN_EST_MARGIN 48U
#define OWN_EST_SAVES_MIN (OWN_SAVES_MIN + OWN_EST_MARGIN)
/* A description costs about 0.45 bytes per byte with a code, in 1/256 bytes */
#define OWN_DESC_BYTES_PER_CODE_256 115U
/*
 * A byte's gain is q, OWN_GAIN_BUCKETS times freq * 2^l / n, which is from 1
 * to 2: q is from OWN_GAIN_BUCKETS to OWN_GAIN_MAX, 16 buckets of the gain.
 */
#define OWN_GAIN_BITS 4U /* 2^OWN_GAIN_BITS is OWN_GAIN_BUCKETS */
#define OWN_GAIN_BUCKETS 16U
#define OWN_GAIN_MAX (2U * OWN_GAIN_BUCKETS - 1U)
/* the inverse of n_literals in own_lengths() is 2^OWN_INV_SHIFT / n */
#define OWN_INV_SHIFT 40U

/*
 * The masks in the functions on own_work, & 255U for the k-th of the n <= 256
 * bytes and & 15U for a length or a gain, change no value, as n is at most 256
 * and lengths and gains at most 15: they keep each index inside its array where
 * the compiler cannot see the bound.
 */
struct own_work {
	/* how often each byte is a literal, see lit_count(); then the sum */
	u16 freq[2][256];
	u8 bytes[256]; /* the bytes that are literals, by value */
	u8 by_gain[256]; /* the same, by how much a shorter code saves */
	u8 gain[256]; /* that, for each byte in bytes[], from 0 to 15 */
	u8 len[256]; /* the code lengths */
	/* what code_slots() reads, last: the slots go over all before it */
	u32 enc[256]; /* code length | code << 8, as in struct lit_table */
	/* the table as the block sends it, and 8 bytes of room for own_put() */
	u8 desc[OWN_DESC_ROOM + 8];
};

static_assert((sizeof(struct own_work) <= OWN_WORK &&
	       sizeof_field(struct seqlz_state, work) >= OWN_WORK),
	      "the matcher's state holds the work of a block's own table");

/*
 * The code lengths of the n >= 2 bytes in w->bytes, of n_literals literals,
 * into w->len: almost those of a Huffman code, without sorting the bytes by
 * frequency. Each byte gets the shortest length l with freq * 2^l >=
 * n_literals, at most SEQLZ_LIT_BITS, which leaves the code incomplete or, with
 * lengths cut to SEQLZ_LIT_BITS, overfull. freq * 2^l / n_literals, from 1 to
 * 2, says how much a byte would save with a code one bit shorter: the bytes go
 * into 16 buckets by it, the gain. In the order of the gain the code is made
 * complete: an overfull one lengthens the bytes of the smallest gain, then
 * those of the largest get shorter while there is room.
 */
static void own_lengths(struct own_work *w, unsigned int n,
			unsigned int n_literals)
{
	/*
	 * 2^OWN_INV_SHIFT / n_literals: freq * 2^l * inv >> (OWN_INV_SHIFT -
	 * OWN_GAIN_BITS) is OWN_GAIN_BUCKETS times freq * 2^l / n
	 */
	const u64 inv = div_u64(1ULL << OWN_INV_SHIFT, n_literals);
	const unsigned int full = 1U << SEQLZ_LIT_BITS;
	/* a counting sort by gain, 0 to 15, and its sums, one more */
	unsigned int k, space = 0, at[OWN_GAIN_BUCKETS + 1] = { 0 };

	for (k = 0; k < n; k++) {
		unsigned int b = w->bytes[k & 255U];
		unsigned int f = w->freq[0][b];
		/* about log2(n / f), raised until f << l >= n_literals */
		unsigned int l = (unsigned int)(__builtin_clz(f) -
						__builtin_clz(n_literals));
		u64 q;

		l += (f << l) < n_literals;
		/* at least 1 bit */
		l += !l;
		q = ((u64)f << l) * inv >> (OWN_INV_SHIFT - OWN_GAIN_BITS);
		/* the gain 0..15, plus 16; 16 if l is too long */
		q = l > SEQLZ_LIT_BITS || q < OWN_GAIN_BUCKETS ?
			    OWN_GAIN_BUCKETS :
		    q > OWN_GAIN_MAX ? OWN_GAIN_MAX :
				       q;
		l = min(l, SEQLZ_LIT_BITS);
		w->len[b] = (u8)l;
		w->gain[k & 255U] = (u8)(q - OWN_GAIN_BUCKETS);
		at[q - (OWN_GAIN_BUCKETS - 1U)]++;
		space += full >> l;
	}
	for (k = 1; k <= OWN_GAIN_BUCKETS; k++)
		at[k] += at[k - 1];
	for (k = 0; k < n; k++)
		w->by_gain[at[w->gain[k & 255U]]++ & 255U] = w->bytes[k & 255U];
	while (space > full)
		for (k = 0; space > full && k < n; k++) {
			unsigned int b = w->by_gain[k & 255U], l = w->len[b];

			if (l < SEQLZ_LIT_BITS) {
				space -= full >> (l + 1U);
				w->len[b] = (u8)(l + 1U);
			}
		}
	/*
	 * One round may leave room: a byte that just got shorter may now be the
	 * longest. The room is a multiple of the longest code's: loop again.
	 */
	while (space < full)
		for (k = n; k-- > 0;) {
			unsigned int b = w->by_gain[k & 255U], l = w->len[b];

			if (l > 1U && space + (full >> l) <= full) {
				space += full >> l;
				w->len[b] = (u8)(l - 1U);
			}
		}
}

/* log2(1 + (i + 0.5) / 32) in 1/256 bits */
static const u8 log2_frac[32] = {
	0x06, 0x11, 0x1c, 0x26, 0x31, 0x3b, 0x44, 0x4e, 0x57, 0x60, 0x69,
	0x71, 0x7a, 0x82, 0x8a, 0x92, 0x9a, 0xa1, 0xa9, 0xb0, 0xb7, 0xbe,
	0xc5, 0xcb, 0xd2, 0xd8, 0xdf, 0xe5, 0xeb, 0xf1, 0xf7, 0xfd,
};

/* log2(f) in 1/256 bits, to about 1/50 bit, f > 0 */
static __always_inline unsigned int log2_256(unsigned int f)
{
	unsigned int e = 31U - (unsigned int)__builtin_clz(f);

	return e << 8 | log2_frac[(f << (31U - e)) >> 26 & 31U];
}

/* 4 counts as the 16-bit lanes of a u64, f[0] in the lowest */
static __always_inline u64 own_lanes(const u16 *f)
{
	return f[0] | (u64)f[1] << 16 | (u64)f[2] << 32 | (u64)f[3] << 48;
}

/* appends the n bits of v to the description in w->desc */
static __always_inline void own_put(struct own_work *w, u64 *acc,
				    unsigned int *cnt, unsigned int *out,
				    unsigned int v, unsigned int n)
{
	*acc = *acc << n | v;
	*cnt += n;
	if (*cnt >= 32U) {
		/* 8 bytes, the 4 after the first are written again later */
		put_unaligned_be64(*acc << ((64U - *cnt) & 63U),
				   w->desc + (*out & (OWN_DESC_ROOM - 1U)));
		*cnt -= 32U;
		*out += 4;
	}
}

/*
 * The description of a block's own table into w->desc, see SEQLZ_LIT_OWN: the
 * code length of each of the n bytes in w->bytes, and before it the run of
 * bytes without a code since the one before, where that is not 0. Returns its
 * bytes.
 */
static unsigned int own_describe(struct own_work *w, unsigned int n)
{
	/* the bits not written yet, and the bytes written */
	u64 acc = 0;
	unsigned int cnt = 0;
	unsigned int out = 0;
	unsigned int k, prev;

	/* prev = -1: the first run, b - prev - 1, is the byte's value */
	for (k = 0, prev = ~0U; k < n; k++) {
		unsigned int b = w->bytes[k & 255U];
		unsigned int run = b - prev - 1U;
		unsigned int e;

		if (run) {
			/* the top bit of run is 1, not written: nb - 1 bits */
			unsigned int nb =
				32U - (unsigned int)__builtin_clz(run);

			e = seqlz_tables.own.enc[SEQLZ_OWN_RUN + nb];
			own_put(w, &acc, &cnt, &out,
				(e & 0xffU) << (nb - 1U) |
					(run & ((1U << (nb - 1U)) - 1U)),
				(e >> 8) + nb - 1U);
		}
		e = seqlz_tables.own.enc[(w->len[b] - 1U) & 15U];
		own_put(w, &acc, &cnt, &out, e & 0xffU, e >> 8);
		prev = b;
	}
	for (; cnt >= 8; cnt -= 8)
		w->desc[out++ & (OWN_DESC_ROOM - 1U)] = (u8)(acc >> (cnt - 8));
	if (cnt)
		w->desc[out++ & (OWN_DESC_ROOM - 1U)] = (u8)(acc << (8 - cnt));
	return out;
}

/*
 * Adds the two counts of each byte, w->freq[0] and w->freq[1], into
 * w->freq[0], 4 bytes at a time in 16-bit lanes, which the sums fit. Each sum
 * that is not 0 sets a bit in present, bit k for byte k: the top bit of a lane
 * of c | (c & 0x7fff) + 0x7fff is set where the lane is not 0, and the
 * multiply moves the 4 top bits, at 0, 16, 32 and 48 after the shift by 15, to
 * bits 48 to 51 without carries.
 */
static void own_present(struct own_work *w, u64 present[4])
{
	/* the low 15 bits of each lane */
	const u64 low = 0x7fff7fff7fff7fffULL;
	unsigned int k, j;

	for (k = 0; k < 256; k += 4) {
		u64 c = own_lanes(&w->freq[0][k]) + own_lanes(&w->freq[1][k]);

		for (j = 0; j < 4; j++)
			w->freq[0][k + j] = (u16)(c >> 16 * j);
		c = ((c | ((c & low) + low)) & ~low) >> 15;
		present[k / 64] |= (c * 0x0001000200040008ULL >> 48 & 15U)
				   << (k % 64);
	}
}

/*
 * The block's own code for its literals, from the counts in w->freq: lengths,
 * the encoder's codes, the description in w->desc. *coded is the bytes of the
 * literals with the best fixed table. Returns the bytes of the description, and
 * in *coded those of the description and the literals with the code, or returns
 * 0 if it does not pay: fewer than 2 different bytes, or the literals' entropy,
 * or their bits with the code and the description, say it cannot save
 * OWN_SAVES_MIN bytes against *coded, or that the literals would stay raw with
 * SEQLZ_LIT_CODED_MIN_OWN, see seqlz_code_own().
 */
static unsigned int own_code(struct own_work *w, unsigned int n_literals,
			     unsigned int *coded)
{
	unsigned int count[CODE_LENGTHS] = { 0 };
	unsigned int next[CODE_LENGTHS];
	/* the bytes with a code, and the bits of the literals with it */
	unsigned int n = 0;
	unsigned int bits = 0;
	/* the sum of f * log2(f) over the bytes, in 1/256 bits */
	unsigned int sum_flogf = 0;
	/* the literals' entropy in 1/256 bits, and the estimate of the block */
	unsigned int entropy, est;
	/* the bytes of the description, and with those of the literals */
	unsigned int out, bytes;
	u64 present[4] = { 0 };
	unsigned int k, j, l;

	own_present(w, present);
	/* the bytes that are literals, in order, and the literals' entropy */
	for (j = 0; j < 4; j++) {
		u64 m = present[j];

		while (m) {
			unsigned int b = 64U * j +
					 (unsigned int)__builtin_ctzll(m),
				     f = w->freq[0][b];

			w->bytes[n & 255U] = (u8)b;
			n++;
			sum_flogf += f * log2_256(f);
			m &= m - 1;
		}
	}
	if (n < 2)
		return 0;
	/*
	 * Built only where an estimate says it can pay: the entropy, plus
	 * OWN_DESC_BYTES_PER_CODE_256 / 256 bytes of description per byte with
	 * a code, has to be OWN_EST_SAVES_MIN bytes below *coded, and small
	 * enough that the literals do not stay raw, see seqlz_code_own().
	 */
	entropy = n_literals * log2_256(n_literals) - sum_flogf;
	est = entropy / (256U * 8U) + n * OWN_DESC_BYTES_PER_CODE_256 / 256U;
	if (est + OWN_EST_SAVES_MIN > *coded ||
	    lit_stays_raw(n_literals, est, SEQLZ_LIT_CODED_MIN_OWN, 0))
		return 0;
	own_lengths(w, n, n_literals);

	/* canonical codes, by length and then by byte, as build_lit() */
	for (k = 0; k < n; k++)
		count[w->len[w->bytes[k & 255U]] & 15U]++;
	for (l = 1, next[0] = 0; l < CODE_LENGTHS; l++)
		next[l] = (next[l - 1] + count[l - 1]) << 1;
	for (k = 0; k < n; k++) {
		unsigned int b = w->bytes[k & 255U];

		l = w->len[b] & 15U;
		bits += w->freq[0][b] * l;
		w->enc[b] = l | next[l]++ << 8;
	}

	out = own_describe(w, n);
	bytes = out + bits / 8U;
	if (bytes + OWN_SAVES_MIN > *coded)
		return 0;
	*coded = bytes;
	return out;
}

/* the guards of the coded literals' sizes and sums */
static_assert(
	SEQLZ_LIT_HEADER(SEQLZ_SIZE_BITS_MAX) + 7U <=
		SEQLZ_HEADER + SEQLZ_LIT_CODED_MIN_OWN + 1U,
	"own coded literals and the 7 bytes after them fit before the bitstream");
static_assert((SEQLZ_BLOCK_SIZE / OWN_SAMPLE_STEP + 1U) * SEQLZ_LIT_BITS <
		      BIT(16),
	      "the sampled bits fit a lane of pick_table()'s sums");
static_assert(SEQLZ_LIT_STREAMS * LIT_SLOT(SEQLZ_BLOCK_SIZE) <=
		      OWN_WORK_AT + offsetof(struct own_work, enc),
	      "the slots end before the own table's codes and description");
static_assert(SEQLZ_BLOCK_SIZE < 1U << 15,
	      "own_code() takes the counts' top bit for its presence test");

static struct own_work *state_own_work(struct seqlz_state *st)
{
	return (struct own_work *)((u8 *)st->work + OWN_WORK_AT);
}

/*
 * The literals at SEQLZ_LEVEL_OWN: coded as seqlz_code_literals() codes them,
 * but where that saves more than 1/16 of them plus SEQLZ_LIT_CODED_MIN_OWN
 * bytes, and with the fixed table that codes every OWN_SAMPLE_STEP-th literal
 * in the fewest bits, or a table of the block's own, where that and its
 * description take at least OWN_SAVES_MIN bytes less, by the sample's bits.
 */
u8 *seqlz_code_own(u8 *d, unsigned int n_literals, u8 *refs,
		   struct seqlz_state *st)
{
	struct own_work *own = state_own_work(st);
	struct lit_code c = { .n_literals = n_literals,
			      .coded_min = SEQLZ_LIT_CODED_MIN_OWN };
	const u8 *literals = d + SEQLZ_HEADER;
	unsigned int coded =
		pick_table(literals, refs, n_literals, OWN_SAMPLE_STEP, &c);

	if (c.deltas) {
		write_deltas(refs, literals, refs, n_literals);
		literals = refs;
	}
	c.enc = seqlz_tables.lit[c.set].enc;
	if (n_literals >= OWN_LITERALS_MIN) {
		memset(own->freq, 0, sizeof(own->freq));
		lit_count(literals, n_literals, own->freq);
		c.n_desc = own_code(own, n_literals, &coded);
		if (c.n_desc) {
			c.set = SEQLZ_LIT_OWN;
			c.enc = own->enc;
			c.desc = own->desc;
		}
	}
	/* raw by the sample, with the margin: no streams */
	if (lit_stays_raw(n_literals, coded, SEQLZ_LIT_CODED_MIN_OWN,
			  LIT_SAMPLE_MARGIN))
		return NULL;
	return code_slots(d, literals, st->slots, &c);
}
#endif /* SEQLZ_LEVELS >= 3 */
#endif /* SEQLZ_LEVELS >= 2 */
