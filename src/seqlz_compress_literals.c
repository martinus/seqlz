// SPDX-License-Identifier: GPL-2.0-only OR MIT
/*
 * The compressor's literals: they stay raw, or they or their deltas to earlier
 * bytes of the block are coded with one of the literal tables.
 */
#include <linux/bits.h>
#include <linux/build_bug.h>
#include <linux/minmax.h>
#include <linux/string.h>
#include <linux/unaligned.h>

#include "seqlz_internal.h"

/*
 * The literals of a stream between two flushes: their codes, of up to
 * SEQLZ_LIT_BITS bits, and the 7 bits a flush can leave fit the accumulator,
 * and their number fits the length of an enc[] entry, see lit_put().
 */
#define LIT_FLUSH_RUN 5U
#define LIT_MAX_PENDING (7U + LIT_FLUSH_RUN * SEQLZ_LIT_BITS)
static_assert(LIT_MAX_PENDING <= 64U, "a run of codes fits the accumulator");
static_assert(LIT_MAX_PENDING <= LIT_LEN_MASK,
	      "the number of its bits fits an entry's length");

/*
 * Appends one literal's code to a stream's accumulator. The enc[] entry has the
 * code's length in its low bits and the code from bit LIT_CODE_AT on. A
 * stream's entries are also summed into bits, on top of the bits left from
 * before the last flush: the sum's LIT_LEN_MASK bits are the number of bits in
 * the accumulator that are not written yet. What the codes add above them is
 * never read.
 */
static __always_inline u64 lit_put(u64 acc, unsigned int *bits, const u16 *enc,
				   u8 b)
{
	u32 e = enc[b];

	acc = acc << (e & LIT_LEN_MASK) | e >> LIT_CODE_AT;
	*bits += e;
	return acc;
}

/*
 * Writes the whole bytes of a stream's accumulator and returns p moved on by
 * them, as enc_flush() does for the sequences. bits has the number of bits
 * not written yet, see lit_put(); the at most 7 of them that stay are what bits
 * is afterwards. 8 bytes at once, a stream's slot has room for them, see
 * LIT_SLOT.
 */
static __always_inline u8 *lit_flush(u8 *p, u64 acc, unsigned int *bits)
{
	unsigned int n = *bits & LIT_LEN_MASK;

	put_unaligned_be64(acc << ((64U - n) & 63U), p);
	p += n >> 3;
	*bits = n & 7U;
	return p;
}

/*
 * Writes the n_literals literals into the 8 streams, in slots that start at
 * q[0] to q[7]. Literal k goes into stream k % 8, most significant bit first,
 * see seqlz_decode_literals(). Four streams at a time, each with an accumulator
 * of its own, so that their shifts run side by side. sizes gets the bytes of
 * each stream, the partly used last one included.
 *
 * noinline: where the compiler knows enc's address as a constant plus a table's
 * number, clang adds the two again for every literal.
 */
static noinline void lit_streams(const u16 *enc, const u8 *literals,
				 unsigned int n_literals, u8 *const *q,
				 unsigned int *sizes)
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
		/* the rest, at most LIT_FLUSH_RUN literals per stream */
		for (j = 0; j < run; j += SEQLZ_LIT_STREAMS) {
			if (k + j < n_literals)
				a0 = lit_put(a0, &b0, enc, l[j]);
			if (k + j + 1 < n_literals)
				a1 = lit_put(a1, &b1, enc, l[j + 1]);
			if (k + j + 2 < n_literals)
				a2 = lit_put(a2, &b2, enc, l[j + 2]);
			if (k + j + 3 < n_literals)
				a3 = lit_put(a3, &b3, enc, l[j + 3]);
		}
		p0 = lit_flush(p0, a0, &b0);
		p1 = lit_flush(p1, a1, &b1);
		p2 = lit_flush(p2, a2, &b2);
		p3 = lit_flush(p3, a3, &b3);
		/* a stream's end: its last byte, partly used, counts */
		sizes[half] = (unsigned int)(p0 - q[half]) + (b0 != 0);
		sizes[half + 1] = (unsigned int)(p1 - q[half + 1]) + (b1 != 0);
		sizes[half + 2] = (unsigned int)(p2 - q[half + 2]) + (b2 != 0);
		sizes[half + 3] = (unsigned int)(p3 - q[half + 3]) + (b3 != 0);
	}
}

/* the 8 stream sizes at p, width bits each, lowest bit first */
static __always_inline void put_sizes(u8 *p, const unsigned int *sizes,
				      unsigned int width)
{
	unsigned int k;

	memset(p, 0, SEQLZ_SIZE_BITS);
	for (k = 0; k < SEQLZ_LIT_STREAMS; k++) {
		u8 *q = p + k * width / 8U;

		put_unaligned_le32(get_unaligned_le32(q) |
					   sizes[k] << (k * width % 8U),
				   q);
	}
}

/*
 * The literals are coded where that saves more than 1/16 of them and
 * LIT_CODED_SAVES bytes, else they stay raw: decoding coded ones has a cost
 * that does not depend on how many there are. The literal table has to be read
 * from memory, and the literals decoded into a buffer first. Their deltas have
 * to save LIT_DELTA_SAVES bytes more, for the time to undo them.
 */
#define LIT_CODED_SAVES 35U
#define LIT_DELTA_SAVES 12U
/*
 * Every LIT_SAMPLE_STEP-th literal is priced for the literal tables, and the
 * sum decides all of this. A prime step, so that it does not price the same
 * byte of each 4- or 8-byte field.
 */
#define LIT_SAMPLE_STEP 7U
/* how many code lengths fit a lane of 8 bits, see struct seqlz_tables */
#define LIT_COST_RUN (255U / SEQLZ_LIT_BITS)
/*
 * A stream's slot in bytes: the longest stream of n literals, and 8 for
 * lit_flush()'s 8-byte stores. Slots spare a pass that prices every literal for
 * the stream sizes.
 */
#define LIT_SLOT(n) (SEQLZ_LIT_STREAM_MAX(n) + 8U)
static_assert(SEQLZ_LIT_STREAMS * LIT_SLOT(SEQLZ_BLOCK_SIZE) <=
		      SEQLZ_MEM_COMPRESS,
	      "the streams' slots fit the work memory");
static_assert((SEQLZ_BLOCK_SIZE / LIT_SAMPLE_STEP + 1U) * SEQLZ_LIT_BITS <
		      BIT(16),
	      "the sampled bits fit a lane of struct lit_sums");

/*
 * What the sampled literals take with each of the 8 tables, in bits, as lanes
 * of 16 bits: tables 0, 2, 4 and 6 in even, 1, 3, 5 and 7 in odd
 */
struct lit_sums {
	u64 even, odd;
};

/* adds the sums of a run of LIT_COST_RUN literals, which are lanes of 8 bits */
static __always_inline void add_run(struct lit_sums *s, u64 run)
{
	/* every second byte */
	const u64 lanes = 0x00ff00ff00ff00ffULL;

	s->even += run & lanes;
	s->odd += run >> 8 & lanes;
}

/* a way to code a block's literals */
struct lit_code {
	unsigned int byte2; /* of the block, see SEQLZ_LIT_HEADER */
	unsigned int bytes; /* how many the literals take, by the sample */
};

/* the table with the fewest bits, the first one on a tie */
static __always_inline struct lit_code best_table(struct lit_sums s)
{
	unsigned int best = ~0U, k;

	for (k = 0; k < SEQLZ_LIT_SETS; k++) {
		u64 lanes = k & 1U ? s.odd : s.even;
		unsigned int bits = (u16)(lanes >> (16U * (k / 2)));

		best = min(best, bits << 4 | k);
	}
	return (struct lit_code){
		.byte2 = best & 15U,
		.bytes = ((best >> 4) * LIT_SAMPLE_STEP + 7U) / 8U,
	};
}

/*
 * Picks the table that codes the n literals in the fewest bits, or their deltas
 * to the bytes at refs, if that saves enough.
 */
static __always_inline struct lit_code
pick_table(const u8 *literals, const u8 *refs, unsigned int n)
{
	struct lit_sums plain_sums = { 0 }, delta_sums = { 0 };
	struct lit_code plain, delta;
	unsigned int k, j;

	for (k = 0; k < n; k += LIT_COST_RUN * LIT_SAMPLE_STEP) {
		unsigned int end = min(n, k + LIT_COST_RUN * LIT_SAMPLE_STEP);
		u64 x = 0, y = 0;

		for (j = k; j < end; j += LIT_SAMPLE_STEP) {
			x += seqlz_tables.lit_cost[literals[j]];
			y += seqlz_tables.lit_cost[literals[j] ^ refs[j]];
		}
		add_run(&plain_sums, x);
		add_run(&delta_sums, y);
	}
	plain = best_table(plain_sums);
	delta = best_table(delta_sums);
	delta.byte2 |= SEQLZ_LIT_DELTA;
	return delta.bytes + LIT_DELTA_SAVES < plain.bytes ? delta : plain;
}

/* writes the n deltas of the literals over the bytes at refs, up to 7 more */
static __always_inline void write_deltas(u8 *refs, const u8 *literals,
					 unsigned int n)
{
	unsigned int k;

	for (k = 0; k < n; k += 8)
		put_unaligned_le64(get_unaligned_le64(literals + k) ^
					   get_unaligned_le64(refs + k),
				   refs + k);
}

/*
 * Codes the n literals, which are deltas by now if byte2 says so, with the
 * table of byte2, and writes them to d, after the block's header. The streams
 * are written into slots of LIT_SLOT bytes at slots first. Returns the end of
 * the coded literals.
 */
static __always_inline u8 *code_streams(u8 *d, const u8 *literals,
					unsigned int n, u8 *slots,
					unsigned int byte2)
{
	const unsigned int slot = LIT_SLOT(n), width = seqlz_size_bits(n);
	unsigned int k, j;
	unsigned int sizes[SEQLZ_LIT_STREAMS];
	u8 *q[SEQLZ_LIT_STREAMS]; /* where each stream starts */
	u8 *out = d + SEQLZ_LIT_HEADER(width);

	for (j = 0; j < SEQLZ_LIT_STREAMS; j++)
		q[j] = slots + j * slot;
	lit_streams(seqlz_tables.lit[byte2 & ~SEQLZ_LIT_DELTA].enc, literals, n,
		    q, sizes);
	/* the header, see SEQLZ_LIT_HEADER */
	put_unaligned_le16((u16)(SEQLZ_LIT_CODED | n), d);
	d[SEQLZ_HEADER] = (u8)byte2;
	put_sizes(d + SEQLZ_LIT_HEADER(0), sizes, width);
	/*
	 * The streams into place, 8 bytes at a time, up to 7 past a stream's
	 * end: into the next one's place, which is written next, or after the
	 * last one into the bitstream's place. Reads past a stream's end
	 * stay in its slot.
	 */
	for (j = 0; j < SEQLZ_LIT_STREAMS; j++) {
		const u8 *from = q[j];
		const unsigned int size = sizes[j];

		for (k = 0; k < size; k += 8)
			put_unaligned_le64(get_unaligned_le64(from + k),
					   out + k);
		out += size;
	}
	return out;
}

/*
 * Writes the block's header and its n literals to d, coded or raw. They are at
 * literals, in the block to compress or where d has them raw. refs has the
 * bytes that their deltas are to, and is overwritten. Returns their end, where
 * the bitstream goes.
 */
u8 *seqlz_code_literals(u8 *d, const u8 *literals, u8 *refs, unsigned int n,
			u8 *slots)
{
	const struct lit_code c = pick_table(literals, refs, n);

	if (c.bytes + LIT_CODED_SAVES < n - n / 16U) {
		if (c.byte2 & SEQLZ_LIT_DELTA) {
			write_deltas(refs, literals, n);
			literals = refs;
		}
		return code_streams(d, literals, n, slots, c.byte2);
	}
	put_unaligned_le16((u16)n, d);
	d += SEQLZ_HEADER;
	if (literals != d)
		memcpy(d, literals, n);
	return d + n;
}
