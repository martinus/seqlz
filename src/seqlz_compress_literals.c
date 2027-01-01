// SPDX-License-Identifier: GPL-2.0-only OR MIT
/*
 * The compressor's literals: they stay raw, or they or their deltas to earlier
 * bytes of the block are coded with one of the fixed literal tables.
 */
#include <linux/bits.h>
#include <linux/build_bug.h>
#include <linux/minmax.h>
#include <linux/stddef.h>
#include <linux/string.h>
#include <linux/swab.h>
#include <linux/unaligned.h>

#include "seqlz_internal.h"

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
 *
 * noinline: where the compiler knows enc's address as a constant plus a table's
 * number, clang adds the two again for every literal.
 */
static noinline void lit_streams(const u32 *enc, const u8 *literals,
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
 * LIT_CODED_SAVES bytes, else they stay raw: decoding coded ones has a cost that
 * does not depend on how many there are. The literal table has to be read from
 * memory, and the literals decoded into a buffer first. Their deltas have to
 * save LIT_DELTA_SAVES bytes more, for the time to undo them.
 */
#define LIT_CODED_SAVES 35U
#define LIT_DELTA_SAVES 12U
/*
 * Every LIT_SAMPLE_STEP-th literal is priced for the fixed tables, and the sum
 * decides all of this. A prime step, so that it does not price the same byte of
 * each 4- or 8-byte field.
 */
#define LIT_SAMPLE_STEP 7U
/*
 * A stream's slot in bytes: the longest stream of n literals, and 8 for
 * lit_flush()'s 8-byte stores. Slots spare a pass that prices every literal for
 * the stream sizes.
 */
#define LIT_SLOT(n) (SEQLZ_LIT_STREAM_MAX(n) + 8U)
static_assert(SEQLZ_LIT_STREAMS * LIT_SLOT(SEQLZ_BLOCK_SIZE) <=
		      sizeof_field(struct seqlz_state, slots),
	      "the streams' slots fit the matcher's state");
static_assert((SEQLZ_BLOCK_SIZE / LIT_SAMPLE_STEP + 1U) * SEQLZ_LIT_BITS <
		      BIT(16),
	      "the sampled bits fit a lane of pick_table()'s sums");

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
 * The table with the fewest bits, from the sums of lanes_spill(); the first one
 * on a tie. *bytes gets the bytes of all literals with it: the sums have every
 * LIT_SAMPLE_STEP-th.
 */
static __always_inline unsigned int lit_best_set(u64 even, u64 odd,
						 unsigned int *bytes)
{
	unsigned int best = ~0U, k;

	for (k = 0; k < SEQLZ_LIT_SETS; k++) {
		u64 lanes = k & 1U ? odd : even;
		unsigned int v = (u16)(lanes >> (16U * (k / 2)));

		best = min(best, v << 4 | k);
	}
	*bytes = ((best >> 4) * LIT_SAMPLE_STEP + 7U) / 8U;
	return best & 15U;
}

/* how a block's literals are coded, if that is in fewer bytes than raw */
struct lit_code {
	unsigned int set; /* with which fixed table */
	bool deltas; /* they, or their deltas */
	unsigned int bytes; /* how many that takes, by the sample */
};

/*
 * Picks the table that codes the n literals in the fewest bits, or their deltas
 * to the bytes at refs, if that saves enough.
 */
static __always_inline struct lit_code
pick_table(const u8 *literals, const u8 *refs, unsigned int n)
{
	/* the sampled bits of the literals and of their deltas */
	u64 even = 0, odd = 0, deven = 0, dodd = 0;
	struct lit_code raw = { .deltas = false }, delta = { .deltas = true };
	unsigned int k, j;

	for (k = 0; k < n; k += LIT_COST_RUN * LIT_SAMPLE_STEP) {
		unsigned int end = min(n, k + LIT_COST_RUN * LIT_SAMPLE_STEP);
		u64 x = 0, y = 0;

		for (j = k; j < end; j += LIT_SAMPLE_STEP) {
			x += seqlz_tables.lit_cost[literals[j]];
			y += seqlz_tables.lit_cost[literals[j] ^ refs[j]];
		}
		lanes_spill(x, &even, &odd);
		lanes_spill(y, &deven, &dodd);
	}
	raw.set = lit_best_set(even, odd, &raw.bytes);
	delta.set = lit_best_set(deven, dodd, &delta.bytes);
	return delta.bytes + LIT_DELTA_SAVES < raw.bytes ? delta : raw;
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
 * Codes the n literals with the table of c, which are their deltas by now if it
 * says so, and writes them to d, after the block's header. The streams are
 * written into slots of LIT_SLOT bytes at slots first. Returns the end of the
 * coded literals.
 */
static __always_inline u8 *code_streams(u8 *d, const u8 *literals,
					unsigned int n, u8 *slots,
					struct lit_code c)
{
	const unsigned int slot = LIT_SLOT(n), width = seqlz_size_bits(n);
	unsigned int k, j;
	unsigned int sizes[SEQLZ_LIT_STREAMS];
	/* where each stream starts, and where it ends */
	u8 *q[SEQLZ_LIT_STREAMS], *ends[SEQLZ_LIT_STREAMS];
	u8 *out = d + SEQLZ_LIT_HEADER(width);

	for (j = 0; j < SEQLZ_LIT_STREAMS; j++)
		q[j] = slots + j * slot;
	lit_streams(seqlz_tables.lit[c.set].enc, literals, n, q, ends);
	for (j = 0; j < SEQLZ_LIT_STREAMS; j++)
		sizes[j] = (unsigned int)(ends[j] - q[j]);
	/* the header, see SEQLZ_LIT_HEADER */
	put_unaligned_le16((u16)(SEQLZ_LIT_CODED | n), d);
	d[SEQLZ_HEADER] = (u8)(c.set | (c.deltas ? SEQLZ_LIT_DELTA : 0U));
	put_sizes(d + SEQLZ_LIT_HEADER(0), sizes, width);
	/*
	 * The streams into place, 8 bytes at a time, up to 7 past a stream's
	 * end: into the next one's place, which is written next, or after the
	 * last one into the bitstream's place. Reads past a stream's end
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
		if (c.deltas)
			write_deltas(refs, literals, refs, n);
		return code_streams(d, c.deltas ? refs : literals, n, slots, c);
	}
	put_unaligned_le16((u16)n, d);
	d += SEQLZ_HEADER;
	if (literals != d)
		memcpy(d, literals, n);
	return d + n;
}
