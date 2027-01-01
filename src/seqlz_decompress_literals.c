// SPDX-License-Identifier: GPL-2.0-only OR MIT
/*
 * The decompressor's literals: the 8 streams of coded literals, with one of
 * the literal tables.
 */
#include <linux/build_bug.h>
#include <linux/minmax.h>
#include <linux/unaligned.h>

#include "seqlz_internal.h"

/*
 * How many literals the decoder takes from each stream after loading 8 bytes
 * of it: at least 56 bits are then left, enough for 5 codes of 10 bits.
 */
#define LIT_ROUNDS (56U / SEQLZ_LIT_BITS)
/*
 * The most a refill moves a stream on: the whole bytes of the bits used, those
 * of LIT_ROUNDS codes and up to 7 of the byte before
 */
#define LIT_REFILL_MAX ((LIT_ROUNDS * SEQLZ_LIT_BITS + 7U) / 8U)
/* the most a refill needs from ip: it moves on, and loads 8 bytes */
#define LIT_REFILL_ROOM (LIT_REFILL_MAX + 8U)
/* the literals of a full round: LIT_ROUNDS from each stream */
#define LIT_ROUND (SEQLZ_LIT_STREAMS * LIT_ROUNDS)

/*
 * the 8 bytes at ip, zeros after end; only the last refills of a block need it,
 * so it stays out of the loop
 */
static noinline __cold u64 lit_load_tail(const u8 *ip, const u8 *end)
{
	const long len = end - ip;
	u8 b[8] = { 0 };
	int k;

	for (k = 0; k < 8 && k < len; k++)
		b[k] = ip[k];
	return get_unaligned_be64(b);
}

/*
 * lit_refill() where *ip is past last: moves it on too, but never past end. A
 * stream that used bits past end is not valid. It stays at end with at least
 * one bit used, so that it fails lit_stream_ends(), also if it has no more
 * codes.
 */
static noinline __cold u64 lit_refill_tail(const u8 **ip, u64 bits,
					   const u8 *end)
{
	unsigned int used = (unsigned int)__builtin_ctzll(bits);

	if ((long)(used >> 3) > end - *ip) {
		*ip = end;
		used = 1;
	}
	*ip += used >> 3;
	return (lit_load_tail(*ip, end) | 1U) << (used & 7U);
}

/*
 * The literals' streams are read as zstd reads its Huffman coded literals,
 * most significant bit first. A stream is a pointer ip and 64 bits: the 8
 * bytes at ip with the lowest bit set to 1, shifted left by the bits of ip's
 * first byte already used. Each code shifts them further left, so the
 * position of that 1 tells how many bits were used since ip, and a refill
 * needs no counter: 8 streams with a counter each do not fit into the 16
 * registers of x86-64. A refill leaves at least 56 bits, codes never
 * reach the 1.
 *
 * Loads the next 8 bytes of a stream, which must be there, returns its new bits
 * and moves ip on. Past the stream's end the bytes belong to the next stream or
 * the sequences: a stream that used them fails the check of its size at the end
 * of seqlz_decode_literals().
 */
static __always_inline u64 lit_refill_8(const u8 **ip, u64 bits)
{
	unsigned int used = (unsigned int)__builtin_ctzll(bits);

	*ip += used >> 3;
	return (get_unaligned_be64(*ip) | 1U) << (used & 7U);
}

/*
 * The same near the end of the block, too. Up to last there is LIT_REFILL_ROOM
 * before end, one check for both.
 */
static __always_inline u64 lit_refill(const u8 **ip, u64 bits, const u8 *last,
				      const u8 *end)
{
	if (*ip > last)
		return lit_refill_tail(ip, bits, end);
	return lit_refill_8(ip, bits);
}

/*
 * Decodes the next literal of a stream into out and returns the stream's new
 * bits. The table entry has the code's length in bits 0 to 5 and the byte from
 * bit 8 on. The stream moves on by the code's length where mask is 63; where it
 * is 0 the literal is decoded but not taken, see the end of
 * seqlz_decode_literals().
 */
static __always_inline u64 lit_decode(u8 *out, u64 bits, const u16 *lt,
				      unsigned int mask)
{
	unsigned int e = lt[bits >> (64U - SEQLZ_LIT_BITS)];

	*out = (u8)(e >> 8);
	return bits << (e & mask);
}

/*
 * lit_decode() for the literal at out + 1: stores the entry as it is, its two
 * bytes at out, so that the literal need not be shifted down first. The code's
 * length goes to out, where the caller writes the literal of the stream before
 * next.
 */
static __always_inline u64 lit_decode_behind(u8 *out, u64 bits, const u16 *lt)
{
	unsigned int e = lt[bits >> (64U - SEQLZ_LIT_BITS)];

	put_unaligned_le16((u16)e, out);
	return bits << (e & 63U);
}

/*
 * Whether a stream of sz bytes from start ends in its last byte, read up to ip
 * with bits left in the 64 bits of b, the last of them marked by a 1: the bits
 * used, the bytes it moved past plus the 1's position, are 0 to 7 fewer than
 * its size, and the bits after its last code are 0. Those are read from the
 * block, not from b: when the stream's last 8 bytes are in it, its last bit is
 * where the 1 is. A stream that read into the next one fails here, and so does
 * one with bytes after its codes, also one without literals that has a size.
 */
static __always_inline bool lit_stream_ends(const u8 *start, unsigned int sz,
					    const u8 *ip, u64 b)
{
	long left = 8L * sz - (8L * (ip - start) + __builtin_ctzll(b));

	return left >= 0 && left <= 7 &&
	       (left == 0 || !(start[sz - 1U] & ((1U << left) - 1U)));
}

/*
 * Decodes the coded literals of a block into scratch, see SEQLZ_LIT_HEADER for
 * the layout; deltas stay deltas. Returns where the sequences' bitstream
 * starts, or NULL if the block is not valid. Not inlined: in the loop over the
 * sequences its registers would slow blocks with raw literals too.
 */
static_assert(SEQLZ_LIT_HEADER((SEQLZ_LIT_STREAMS - 1U) * SEQLZ_SIZE_BITS /
			       8U) +
			      sizeof(u32) <=
		      SEQLZ_LIT_BLOCK_MIN,
	      "the stream sizes can be read in any block with coded literals");
noinline const u8 *seqlz_decode_literals(const u8 *s, unsigned int src_len,
					 unsigned int n_lit, u8 *scratch)
{
	const u8 *const end = s + src_len;
	/* the last position with room for a refill; s: none has it */
	const u8 *const last =
		s + (src_len > LIT_REFILL_ROOM ? src_len - LIT_REFILL_ROOM : 0);
	const u8 *ip[SEQLZ_LIT_STREAMS];
	const u8 *start[SEQLZ_LIT_STREAMS];
	unsigned int sz[SEQLZ_LIT_STREAMS];
	u64 b[SEQLZ_LIT_STREAMS];
	unsigned int i, k, j, rounds, steps, r, set, width, total = 0;
	const u8 *q, *p;
	/* the sequences' tables, prefetched up to tab */
	const u8 *tab = (const u8 *)&seqlz_tables.decode;
	const u8 *const tab_end = tab + sizeof(seqlz_tables.decode);
	const u16 *lt;

	/*
	 * The caller has checked n_lit already. Checked here too, so that the
	 * compiler knows its bound in the loops below.
	 */
	if (n_lit > SEQLZ_BLOCK_SIZE || src_len < SEQLZ_LIT_BLOCK_MIN)
		return NULL;
	/* the header, see SEQLZ_LIT_HEADER */
	set = s[SEQLZ_HEADER] & ~SEQLZ_LIT_DELTA;
	if (set >= SEQLZ_LIT_SETS)
		return NULL;
	lt = seqlz_tables.lit[set].decode;
	seqlz_prefetch_lines(lt, sizeof(seqlz_tables.lit[0].decode));
	width = seqlz_size_bits(n_lit);
	for (k = 0; k < SEQLZ_LIT_STREAMS; k++) {
		sz[k] = get_unaligned_le32(s +
					   SEQLZ_LIT_HEADER(k * width / 8U)) >>
				(k * width % 8U) &
			((1U << width) - 1U);
		total += sz[k];
	}
	q = s + SEQLZ_LIT_HEADER(width);
	/* before any pointer to a stream is made: all of them are in the block */
	if (total > (size_t)(end - q))
		return NULL;
	for (i = 0; i < SEQLZ_LIT_STREAMS; i++) {
		start[i] = q;
		ip[i] = q;
		b[i] = 1;
		q += sz[i];
	}
	/*
	 * Full rounds of LIT_ROUNDS literals per stream, all 8 streams
	 * side by side, each stream's ip and bits in a variable of its own, not
	 * in an array, so that they stay in registers. A round moves a stream
	 * on by at most LIT_REFILL_MAX bytes, and no stream starts behind the
	 * last one. So it is known before how many rounds can load 8 bytes of
	 * every stream without a check: all of them in a block with enough
	 * sequences behind the literals. What is left, the loop below does.
	 *
	 * Each round also asks for the next PREFETCH_STEP bytes of the
	 * sequences' tables, not for all of them at once: an in-order core has
	 * room for a few misses only, and waits at the next prefetch.
	 */
	p = start[SEQLZ_LIT_STREAMS - 1U];
	rounds = p <= last ? (unsigned int)(last - p) / LIT_REFILL_MAX + 1U : 0;
	k = min(rounds, n_lit / LIT_ROUND) * LIT_ROUND;
	if (k) {
		const u8 *p0 = ip[0], *p1 = ip[1], *p2 = ip[2], *p3 = ip[3];
		const u8 *p4 = ip[4], *p5 = ip[5], *p6 = ip[6], *p7 = ip[7];
		u64 b0 = b[0], b1 = b[1], b2 = b[2], b3 = b[3];
		u64 b4 = b[4], b5 = b[5], b6 = b[6], b7 = b[7];
		u8 *out = scratch;
		const u8 *const out_end = scratch + k;

		do {
			if (tab != tab_end) {
				for (j = 0; j < PREFETCH_STEP;
				     j += L1_CACHE_BYTES)
					prefetch(tab + j);
				tab += PREFETCH_STEP;
			}
			b0 = lit_refill_8(&p0, b0);
			b1 = lit_refill_8(&p1, b1);
			b2 = lit_refill_8(&p2, b2);
			b3 = lit_refill_8(&p3, b3);
			b4 = lit_refill_8(&p4, b4);
			b5 = lit_refill_8(&p5, b5);
			b6 = lit_refill_8(&p6, b6);
			b7 = lit_refill_8(&p7, b7);
			/* the last stream first, see lit_decode_behind() */
			for (j = 0; j < LIT_ROUNDS; j++) {
				b7 = lit_decode_behind(out + 6, b7, lt);
				b6 = lit_decode_behind(out + 5, b6, lt);
				b5 = lit_decode_behind(out + 4, b5, lt);
				b4 = lit_decode_behind(out + 3, b4, lt);
				b3 = lit_decode_behind(out + 2, b3, lt);
				b2 = lit_decode_behind(out + 1, b2, lt);
				b1 = lit_decode_behind(out, b1, lt);
				b0 = lit_decode(out, b0, lt, 63U);
				out += SEQLZ_LIT_STREAMS;
			}
		} while (out != out_end);
		ip[0] = p0;
		ip[1] = p1;
		ip[2] = p2;
		ip[3] = p3;
		ip[4] = p4;
		ip[5] = p5;
		ip[6] = p6;
		ip[7] = p7;
		b[0] = b0;
		b[1] = b1;
		b[2] = b2;
		b[3] = b3;
		b[4] = b4;
		b[5] = b5;
		b[6] = b6;
		b[7] = b7;
	}
	/* the tables that the rounds left */
	seqlz_prefetch_lines(tab, (unsigned long)(tab_end - tab));
	/*
	 * The rest, usually less than one round: up to LIT_ROUNDS
	 * steps of all 8 streams, then one more step for the r streams that
	 * have a literal left. The others decode a literal in that step too,
	 * but with a mask of 0 they do not move on, so that each stream
	 * ends right after its own codes; what they decode lands after
	 * the literals, in the 16 bytes the scratch has there. All
	 * streams take the same steps, so that no loop ends after a
	 * different number of literals on every block.
	 */
	do {
		steps = min((n_lit - k) / SEQLZ_LIT_STREAMS, LIT_ROUNDS);
		for (i = 0; i < SEQLZ_LIT_STREAMS; i++)
			b[i] = lit_refill(&ip[i], b[i], last, end);
		for (j = 0; j < steps; j++, k += SEQLZ_LIT_STREAMS)
			for (i = 0; i < SEQLZ_LIT_STREAMS; i++)
				b[i] = lit_decode(&scratch[k + i], b[i], lt,
						  63U);
	} while (steps == LIT_ROUNDS);
	r = n_lit - k;
	for (i = 0; i < SEQLZ_LIT_STREAMS; i++)
		b[i] = lit_decode(&scratch[k + i], b[i], lt,
				  (0U - (r > i)) & 63U);
	/*
	 * Zeros behind the literals: the caller's copies read up to
	 * SEQLZ_LIT_ROOM bytes there and write them to the block, until its
	 * next bytes overwrite them, or for good in a block that is not valid.
	 * Without this they would be those of an earlier block, and the block
	 * can be a page that its owner reads meanwhile, or after an error.
	 */
	put_unaligned_le64(0, scratch + n_lit);
	put_unaligned_le64(0, scratch + n_lit + 8);
	for (i = 0; i < SEQLZ_LIT_STREAMS; i++)
		if (!lit_stream_ends(start[i], sz[i], ip[i], b[i]))
			return NULL;
	return q;
}

static_assert(SEQLZ_LIT_ROOM == 2 * sizeof(u64),
	      "seqlz_decode_literals() writes as many zeros as are read");
