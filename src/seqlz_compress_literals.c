// SPDX-License-Identifier: GPL-2.0-only OR MIT
/*
 * The compressor's literals: they stay raw, or are coded with one of the
 * fixed literal tables at SEQLZ_LEVEL_CODED, and at SEQLZ_LEVEL_OWN also with
 * a table of the block's own, and as deltas to earlier bytes of the block
 * first. Level 3's code follows level 2's, which it builds on.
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
	unsigned int best = ~0U, set = 0, k;

	for (k = 0; k < SEQLZ_LIT_SETS; k++) {
		u64 lanes = k & 1U ? odd : even;
		unsigned int b = lanes >> (16U * (k / 2)) & U16_MAX;

		if (b < best) {
			best = b;
			set = k;
		}
	}
	*bits = best;
	return set;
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
 * the first n bytes of w as put_unaligned_le64() would write them, n < 8: at
 * the end of a stream, where 8 bytes would run into the next one
 */
static void store_tail(u8 *p, u64 w, unsigned int n)
{
	u8 b[8];
	unsigned int k;

	put_unaligned_le64(w, b);
	for (k = 0; k < n; k++)
		p[k] = b[k];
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
 * Writes the n_literals literals into the 8 streams, in slots that start at q[0]
 * to q[7]. Literal k goes into stream k % 8, most significant bit first, see
 * seqlz_decode_literals(). Four streams at a time, each with an accumulator of
 * its own, so that their shifts run side by side. ends gets where each stream
 * ends, the partly used last byte included.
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
/*
 * The slots are in two parts, the first LIT_SLOTS_LOW of them and the others:
 * with deltas in the matcher's state it has room for the first part only, see
 * seqlz_code_own().
 */
#define LIT_SLOTS_LOW 3U
static_assert(SEQLZ_LIT_STREAMS * LIT_SLOT(SEQLZ_BLOCK_SIZE) <=
		      sizeof(struct seqlz_state),
	      "the streams' slots fit the matcher's state");
static_assert(SEQLZ_LIT_HEADER(SEQLZ_SIZE_BITS_MAX) <=
		      SEQLZ_HEADER + SEQLZ_LIT_CODED_MIN,
	      "the coded literals fit before the bitstream");
static_assert(sizeof_field(struct seqlz_state, table) >= SEQLZ_BLOCK_SIZE,
	      "the raw literals take no memory beyond the matcher's table");
static_assert((SEQLZ_BLOCK_SIZE / LIT_SAMPLE_STEP + 1U) * SEQLZ_LIT_BITS <
		      BIT(16),
	      "the sampled bits fit a lane of lit_sample()'s sums");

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

/*
 * The fixed table that codes every step-th literal in the fewest bits. *coded
 * gets the bytes of all literals with it, by the sample. LIT_COST_RUN samples at
 * a time, as lanes_spill() needs them.
 */
static __always_inline unsigned int lit_sample(const u8 *literals,
					       unsigned int n_literals,
					       unsigned int step,
					       unsigned int *coded)
{
	/* the sampled bits in all tables, in the lanes of lanes_spill() */
	u64 even = 0, odd = 0;
	unsigned int k, j, set, bits;

	for (k = 0; k < n_literals; k += LIT_COST_RUN * step) {
		unsigned int end = min(n_literals, k + LIT_COST_RUN * step);
		u64 x = 0;

		for (j = k; j < end; j += step)
			x += seqlz_tables.lit_cost[literals[j]];
		lanes_spill(x, &even, &odd);
	}
	set = lit_best_set(even, odd, &bits);
	*coded = (bits * step + 7U) / 8U;
	return set;
}

/* how a block's literals are coded, for code_slots() */
struct lit_code {
	const u32 *enc; /* the codes, of a fixed table or the block's own */
	unsigned int set; /* the fixed table's number, or SEQLZ_LIT_OWN */
	unsigned int coded_min; /* see lit_stays_raw() */
	unsigned int delta; /* the literals' delta, 0 for none */
	const u8 *desc; /* the description of a table of the block's own */
	unsigned int n_desc; /* its bytes, 0 with a fixed table */
};

/*
 * Codes the literals of the block of len bytes in d as c says. literals are the
 * raw ones in d, or with a delta their deltas. The streams are written into
 * slots of LIT_SLOT bytes, LIT_SLOTS_LOW of them at low and the others at high,
 * and moved over the raw literals once all are read. The bitstream stays behind
 * the raw literals until it moves down behind the coded ones at the end.
 * Returns the new length, or len if the literals stay raw.
 */
/* noinline: one copy, and the arrays not in seqlz_code_own()'s stack frame */
static noinline unsigned int code_slots(u8 *d, unsigned int len,
					const u8 *literals, u8 *low, u8 *high,
					const struct lit_code *c)
{
	const unsigned int n_literals = get_unaligned_le16(d);
	const unsigned int bitstream = len - SEQLZ_HEADER - n_literals;
	const unsigned int slot = LIT_SLOT(n_literals);
	const unsigned int delta_byte = c->delta != 0;
	unsigned int k, j, width, coded = 0;
	unsigned int sizes[SEQLZ_LIT_STREAMS];
	/* where each stream starts, and where it ends */
	u8 *q[SEQLZ_LIT_STREAMS], *ends[SEQLZ_LIT_STREAMS];
	u8 *out;

	for (j = 0; j < LIT_SLOTS_LOW; j++)
		q[j] = low + j * slot;
	for (; j < SEQLZ_LIT_STREAMS; j++)
		q[j] = high + (j - LIT_SLOTS_LOW) * slot;
	lit_streams(c->enc, literals, n_literals, q, ends);
	for (j = 0; j < SEQLZ_LIT_STREAMS; j++) {
		sizes[j] = (unsigned int)(ends[j] - q[j]);
		coded += sizes[j];
	}
	if (lit_stays_raw(n_literals, c->n_desc + coded, c->coded_min, 0))
		return len;
	width = size_width(sizes);
	/*
	 * The header. byte 2: the literals' code in bits 0 to 3,
	 * width - SEQLZ_SIZE_BITS_MIN in bits 4 to 6, in bit 7 whether they are
	 * deltas, whose byte is before the sizes.
	 */
	put_unaligned_le16((u16)(SEQLZ_LIT_CODED | n_literals), d);
	d[2] = (u8)(c->set |
		    (width - SEQLZ_SIZE_BITS_MIN) << SEQLZ_LIT_WIDTH_AT |
		    delta_byte << SEQLZ_LIT_DELTA_AT);
	out = d + SEQLZ_LIT_HEADER(0);
	if (delta_byte)
		*out++ = (u8)c->delta;
	lit_sizes(out, sizes, width);
	out = d + SEQLZ_LIT_HEADER(width) + delta_byte;
	if (c->n_desc)
		memcpy(out, c->desc, c->n_desc);
	out += c->n_desc;
	/*
	 * The streams into place, 8 bytes at a time, up to 7 past a stream's
	 * end into the next one's place, which is written next; the last
	 * stream's tail exactly, the bitstream may start right after it. Reads
	 * past a stream's end stay in its slot.
	 */
	for (j = 0; j < SEQLZ_LIT_STREAMS - 1U; j++) {
		for (k = 0; k < sizes[j]; k += 8)
			put_unaligned_le64(get_unaligned_le64(q[j] + k),
					   out + k);
		out += sizes[j];
	}
	for (k = 0; k + 8U <= sizes[j]; k += 8)
		put_unaligned_le64(get_unaligned_le64(q[j] + k), out + k);
	store_tail(out + k, get_unaligned_le64(q[j] + k), sizes[j] - k);
	out += sizes[j];
	memmove(out, d + SEQLZ_HEADER + n_literals, bitstream);
	return (unsigned int)(out - d) + bitstream;
}

/*
 * The literals at SEQLZ_LEVEL_CODED. Turns the block of len bytes in d, with
 * raw literals as the encoder wrote it, into one with Huffman coded literals,
 * where that saves more than 1/16 of them plus SEQLZ_LIT_CODED_MIN bytes, not
 * counting the header of the coded literals, 8 to 15 bytes. Decoding coded
 * literals costs time per byte, so a block is coded only where that saves
 * enough. The code is the fixed table that codes every LIT_SAMPLE_STEP-th
 * literal in the fewest bits. The slots are in the matcher's state, so a block
 * is coded in any dst it fits into raw. Returns the new length, or len if the
 * literals stay raw.
 */
unsigned int seqlz_code_literals(u8 *d, unsigned int len, u8 *slots)
{
	const unsigned int n_literals = get_unaligned_le16(d);
	const u8 *literals = d + SEQLZ_HEADER;
	struct lit_code c = { .coded_min = SEQLZ_LIT_CODED_MIN };
	unsigned int coded;

	c.set = lit_sample(literals, n_literals, LIT_SAMPLE_STEP, &coded);
	/* raw by the sample, with the margin: no streams */
	if (lit_stays_raw(n_literals, coded, SEQLZ_LIT_CODED_MIN,
			  LIT_SAMPLE_MARGIN))
		return len;
	c.enc = seqlz_tables.lit[c.set].enc;
	return code_slots(d, len, literals, slots,
			  slots + LIT_SLOTS_LOW * LIT_SLOT(n_literals), &c);
}

#if SEQLZ_LEVELS >= 3
/*
 * delta_sums() prices the deltas with every DELTA_STEP-th literal; a prime, as
 * LIT_SAMPLE_STEP is.
 */
#define DELTA_STEP 29U
/*
 * A delta's byte in the header is 8 bits, scaled to a sample's bits as the
 * sums are: 8 / DELTA_STEP rounds down to 0, so a delta pays 1 bit, the least
 * a sum counts. The static_assert below keeps that true.
 */
#define DELTA_HDR_BITS 1U
static_assert(8U / DELTA_STEP <= DELTA_HDR_BITS,
	      "a delta's header byte costs DELTA_HDR_BITS or less");
/* the choices pick_delta() prices: no delta, and SEQLZ_DELTA_4 to _LAST */
#define DELTA_CHOICES (SEQLZ_DELTA_LAST + 1U)

/* lanes_spill() of the DELTA_CHOICES sums s, which are cleared */
static __always_inline void delta_spill(u64 *s, u64 *even, u64 *odd)
{
	unsigned int x;

	for (x = 0; x < DELTA_CHOICES; x++) {
		lanes_spill(s[x], &even[x], &odd[x]);
		s[x] = 0;
	}
}

/*
 * Each byte of a minus the byte of b at the same place, modulo 256, with no
 * borrow from one byte to the next: the top bit of each byte computed apart
 */
static __always_inline u64 sub_bytes(u64 a, u64 b)
{
	const u64 high = 0x8080808080808080ULL; /* bit 7 of each byte */

	return ((a | high) - (b & ~high)) ^ ((a ^ ~b) & high);
}

/*
 * A record of LIT_REC bytes for a sequence's literals: where they start in
 * the block, how many there are, and how far before each literal the byte is
 * that SEQLZ_DELTA_LAST takes its delta to
 */
static __always_inline void read_rec(const u8 *p, unsigned int *pos,
				     unsigned int *ll, unsigned int *last)
{
	*pos = get_unaligned_le16(p);
	*ll = get_unaligned_le16(p + 2);
	*last = seqlz_delta_last(get_unaligned_le16(p + 4));
}

/*
 * The bits of every DELTA_STEP-th literal of the records recs up to end in
 * every fixed table, as it is and with each delta, into the 16-bit lanes of
 * even and odd, see lanes_spill()
 */
static __always_inline void delta_sums(const u8 *recs, const u8 *end,
				       const u8 *block, u64 *even, u64 *odd)
{
	u64 s[DELTA_CHOICES] = { 0 };
	unsigned int j = 0;
	unsigned int n = 0;
	unsigned int k, pos, ll, last;
	const u8 *p;

	/*
	 * Each literal's length in all fixed tables, as it is and with each
	 * delta, in the 8-bit lanes of s, LIT_COST_RUN at a time, then in the
	 * 16-bit lanes of even and odd
	 */
	for (p = recs; p < end; p += LIT_REC) {
		pos = get_unaligned_le16(p);
		ll = get_unaligned_le16(p + 2);
		/* no sample in this sequence: the step goes on */
		if (j >= ll) {
			j -= ll;
			continue;
		}
		last = seqlz_delta_last(get_unaligned_le16(p + 4));
		for (k = j; k < ll; k += DELTA_STEP) {
			const unsigned int at = pos + k;
			const unsigned int b = block[at];
			unsigned int b4, b8, bl;

			if (n == LIT_COST_RUN) {
				delta_spill(s, even, odd);
				n = 0;
			}
			if (at >= 8U && at >= last) {
				b4 = block[at - 4];
				b8 = block[at - 8];
				bl = block[at - last];
			} else {
				/* the block's first bytes */
				b4 = at >= 4U ? block[at - 4] : 0U;
				b8 = at >= 8U ? block[at - 8] : 0U;
				bl = at >= last ? block[at - last] : 0U;
			}
			s[0] += seqlz_tables.lit_cost[b];
			s[SEQLZ_DELTA_4] += seqlz_tables.lit_cost[(u8)(b - b4)];
			s[SEQLZ_DELTA_8] += seqlz_tables.lit_cost[(u8)(b - b8)];
			s[SEQLZ_DELTA_LAST] +=
				seqlz_tables.lit_cost[(u8)(b - bl)];
			n++;
		}
		/* the next sequence's literals go on with the step */
		j = k - ll;
	}
	delta_spill(s, even, odd);
}

/*
 * The delta of the literals whose records are recs up to end, see LIT_REC and
 * SEQLZ_LIT_DELTA_AT: the one whose best fixed table takes the fewest bits, 0
 * for none.
 *
 * Each delta is priced with the code lengths of seqlz_tables.lit_cost on every
 * DELTA_STEP-th literal, see delta_sums(), and pays for its byte in the
 * header, DELTA_HDR_BITS. The fixed tables' bits also tell which delta suits a
 * table of the block's own.
 */
static unsigned int pick_delta(const u8 *recs, const u8 *end, const u8 *block)
{
	u64 even[DELTA_CHOICES] = { 0 };
	u64 odd[DELTA_CHOICES] = { 0 };
	unsigned int best = ~0U;
	unsigned int pick = 0;
	unsigned int x;

	delta_sums(recs, end, block, even, odd);
	for (x = 0; x < DELTA_CHOICES; x++) {
		unsigned int b;

		lit_best_set(even[x], odd[x], &b);
		b += x ? DELTA_HDR_BITS : 0U;
		if (b < best) {
			best = b;
			pick = x;
		}
	}
	return pick;
}

/*
 * Writes the ll literals at pin = block + pos to out, each minus the byte x
 * before it, ll > 0. The literals near the block's start, whose byte x before
 * is not in the block, stay as they are. 8 bytes at a time, also up to 7 bytes
 * past the sequence's last literal, which the next sequence's deltas overwrite.
 * out - deltas <= pos. Returns out + ll.
 */
static __always_inline u8 *delta_record(u8 *out, const u8 *pin,
					unsigned int pos, unsigned int ll,
					unsigned int x)
{
	unsigned int k = 0;

	/* the loads read up to 7 bytes past ll: they stay in the block */
	if (pos >= x && pos + ll + 8U <= SEQLZ_BLOCK_SIZE) {
		do {
			u64 a = get_unaligned_le64(pin + k);
			u64 r = get_unaligned_le64(pin + k - x);

			put_unaligned_le64(sub_bytes(a, r), out + k);
			k += 8;
		} while (k < ll);
	} else {
		/* a block's first and last sequences */
		for (; k < ll; k++)
			out[k] = pos + k < x ? pin[k] :
					       (u8)(pin[k] - *(pin + k - x));
	}
	return out + ll;
}

/*
 * Picks the delta of the literals from their records, recs up to recs_end, see
 * LIT_REC and SEQLZ_LIT_DELTA_AT, and with a delta writes the literals' deltas
 * to deltas. Returns the delta, 0 for none.
 */
unsigned int seqlz_delta_literals(const u8 *recs, const u8 *recs_end,
				  const u8 *block, u8 *deltas)
{
	const unsigned int pick = pick_delta(recs, recs_end, block);
	const u8 *p;
	u8 *out = deltas;
	unsigned int pos, ll, last;

	if (!pick)
		return 0;
	/* one loop per delta, so that its distance is a constant */
	if (pick == SEQLZ_DELTA_4) {
		for (p = recs; p < recs_end; p += LIT_REC) {
			read_rec(p, &pos, &ll, &last);
			out = delta_record(out, block + pos, pos, ll, 4U);
		}
	} else if (pick == SEQLZ_DELTA_8) {
		for (p = recs; p < recs_end; p += LIT_REC) {
			read_rec(p, &pos, &ll, &last);
			out = delta_record(out, block + pos, pos, ll, 8U);
		}
	} else {
		for (p = recs; p < recs_end; p += LIT_REC) {
			read_rec(p, &pos, &ll, &last);
			out = delta_record(out, block + pos, pos, ll, last);
		}
	}
	return pick;
}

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
 * for it, in the matcher's state behind the copy of the literals. So a block
 * gets one only if its literals leave OWN_WORK bytes of the state free, which
 * all blocks of 4 KiB do.
 */
#define OWN_WORK 4096U
#define OWN_LITERALS_MAX (sizeof_field(struct seqlz_state, work) - OWN_WORK)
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
static_assert(SEQLZ_LIT_HEADER(SEQLZ_SIZE_BITS_MAX) + 1U <=
		      SEQLZ_HEADER + SEQLZ_LIT_CODED_MIN_OWN,
	      "own coded literals fit before the bitstream");
static_assert((SEQLZ_BLOCK_SIZE / OWN_SAMPLE_STEP + 1U) * SEQLZ_LIT_BITS <
		      BIT(16),
	      "the sampled bits fit a lane of lit_sample()'s sums");
static_assert(SEQLZ_LIT_STREAMS * LIT_SLOT(SEQLZ_BLOCK_SIZE) <=
		      OWN_LITERALS_MAX + offsetof(struct own_work, enc),
	      "the slots end before the own table's codes and description");
static_assert(LIT_SLOTS_LOW * LIT_SLOT(SEQLZ_BLOCK_SIZE) <=
		      offsetof(struct own_work, enc),
	      "with deltas, so do the slots behind them");
static_assert((SEQLZ_BLOCK_SIZE / DELTA_STEP + 1U) * SEQLZ_LIT_BITS < BIT(16),
	      "the bits of one delta fit a lane of delta_sums()");
static_assert(OWN_LITERALS_MAX < 1U << 15,
	      "own_code() takes the counts' top bit for its presence test");

/* the own table's work: behind the literals in the state, see OWN_WORK */
static struct own_work *state_own_work(struct seqlz_state *st)
{
	return (struct own_work *)((u8 *)st->work + OWN_LITERALS_MAX);
}

/*
 * The literals at SEQLZ_LEVEL_OWN: the literals' deltas, as
 * seqlz_delta_literals() left them in the matcher's state, or with delta 0 the
 * literals as they are. Coded as seqlz_code_literals() codes them, but where
 * that saves more than 1/16 of them plus SEQLZ_LIT_CODED_MIN_OWN bytes, and
 * with the fixed table that codes every OWN_SAMPLE_STEP-th literal in the
 * fewest bits, or a table of the block's own, where that and its description
 * take at least OWN_SAVES_MIN bytes less, by the sample's bits.
 *
 * With deltas they are coded instead of the literals, and the header says so;
 * if they stay raw, d keeps the literals as they are. Where the deltas stay
 * raw, the plain literals are not tried: that would price every such block
 * again, for little.
 */
unsigned int seqlz_code_own(u8 *d, unsigned int len, unsigned int dst_cap,
			    struct seqlz_state *st, unsigned int delta)
{
	const unsigned int n_literals = get_unaligned_le16(d);
	const unsigned int low = LIT_SLOTS_LOW * LIT_SLOT(n_literals);
	const unsigned int all = SEQLZ_LIT_STREAMS * LIT_SLOT(n_literals);
	const u8 *literals = d + SEQLZ_HEADER;
	struct own_work *own = state_own_work(st);
	struct lit_code c = { .coded_min = SEQLZ_LIT_CODED_MIN_OWN };
	unsigned int coded;

	/*
	 * The deltas leave the state room for the low slots only, the others go
	 * into dst behind the block. A dst of SEQLZ_COMPRESS_BOUND has the room
	 * for them, in a smaller one without it the literals are coded as they
	 * are.
	 */
	if (delta && dst_cap - len >= all - low) {
		literals = st->literals;
		c.delta = delta;
	}
	c.set = lit_sample(literals, n_literals, OWN_SAMPLE_STEP, &coded);
	c.enc = seqlz_tables.lit[c.set].enc;
	if (n_literals >= OWN_LITERALS_MIN && n_literals <= OWN_LITERALS_MAX) {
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
		return len;
	if (c.delta)
		return code_slots(d, len, literals, (u8 *)own, d + len, &c);
	return code_slots(d, len, literals, st->literals, st->literals + low,
			  &c);
}
#endif /* SEQLZ_LEVELS >= 3 */
#endif /* SEQLZ_LEVELS >= 2 */
