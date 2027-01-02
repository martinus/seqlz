/* SPDX-License-Identifier: GPL-2.0-only OR MIT */
#ifndef SEQLZ_MATCH_H
#define SEQLZ_MATCH_H

/*
 * The matcher, which finds the sequences of a block. All of it is static
 * inline, so it ends up in the loops of the file that includes it. Each
 * sequence goes to encode_seq() of that file: the encoder in seqlz_compress.c,
 * or a recorder in seqlz_harness.c, which the kernel does not have.
 */

#include <linux/string.h>
#include <linux/unaligned.h>

#include "seqlz_internal.h"

/*
 * The matcher's hash table: 1 << SEQLZ_HASH_BITS entries of 2 bytes, 8 KiB. A
 * smaller one made blocks larger, a larger one writes slower.
 */
#define SEQLZ_HASH_BITS 12U

/*
 * zstd's prime for hashing 5 bytes. hash_64() uses another constant, and
 * with it the table slots, and so the output bytes, would change.
 */
#define SEQLZ_HASH5_PRIME 889523592379ULL

/*
 * A hash of the low 5 bytes of v, as zstd computes it: the shift by 24 drops
 * the other 3, the multiply mixes them, and the top bits are the hash.
 */
static inline unsigned int seqlz_hash5(u64 v)
{
	return (unsigned int)(((v << 24) * SEQLZ_HASH5_PRIME) >>
			      (64U - SEQLZ_HASH_BITS));
}

/*
 * How many bytes at p are the same as at q, at most up to end: the length of a
 * match, q is where it copies from. The bit scan is __builtin_ctzll() as in
 * lib/zstd, not __ffs(), which the compiler cannot look into on x86-64.
 */
static inline unsigned int seqlz_match_len(const u8 *p, const u8 *q,
					   const u8 *end)
{
	const u8 *start = p;

	/*
	 * The first 16 bytes are compared without a branch between the two
	 * halves of 8: which half differs first is hard to predict. x is the
	 * first half that differs, and its lowest set bit is in the first byte
	 * that differs (little endian). A mask, not x1 ? x1 : x2, which gcc
	 * makes a branch again.
	 */
	if (end - p >= 16) {
		u64 x1 = get_unaligned_le64(p) ^ get_unaligned_le64(q);
		u64 x2 = get_unaligned_le64(p + 8) ^ get_unaligned_le64(q + 8);
		/* all ones if the first half is the same */
		const u64 same = 0ULL - (x1 == 0);
		const u64 x = x1 | (x2 & same);

		if (x)
			return ((unsigned int)same & 8U) +
			       ((unsigned int)__builtin_ctzll(x) >> 3);
		p += 16;
		q += 16;
	}
	while (end - p >= 8) {
		u64 x = get_unaligned_le64(p) ^ get_unaligned_le64(q);

		if (x)
			return (unsigned int)(p - start) +
			       ((unsigned int)__builtin_ctzll(x) >> 3);
		p += 8;
		q += 8;
	}
	while (p < end && *p == *q) {
		p++;
		q++;
	}
	return (unsigned int)(p - start);
}

/*
 * Finds the sequences of a block, greedy like lz4's fast mode: at each position
 * it tries the repeated offset one byte further on and the last position whose
 * 5 bytes had the same hash, and takes the first match of 4 bytes or more, the
 * repeated offset's if both match: one literal more and no offset bits mostly
 * cost less than a new offset. Right after a match the repeated offset cannot
 * match the next byte, the match would have been longer. Hashing 5 bytes finds
 * fewer, longer matches: a 4-byte match at a new offset costs about as many
 * bits as its 4 literals. Unlike lz4, every position is tried: skipping
 * would need more state in the loop. A match is not extended backwards into the
 * literals either, for the few that get longer. Each sequence goes to the
 * encoder as soon as it is found.
 */
static __always_inline void seqlz_match_block(u16 *table, const u8 *src,
					      struct seqlz_encoder *e)
{
	/*
	 * Positions in the block, not pointers, as the table stores positions.
	 * No match starts in the last 8 bytes: every try reads 8 bytes, and at
	 * pos < limit the repeated offset is tried at pos + 1.
	 */
	const size_t limit = SEQLZ_BLOCK_SIZE - 9U;
	const u8 *const end = src + SEQLZ_BLOCK_SIZE;
	/*
	 * The byte after src: next + pos is the position after pos. A pointer
	 * of its own, as with src + pos + 1 a compiler made the loop slower.
	 */
	const u8 *const next = src + 1;
	/* As wide as a pointer: in 32 bits every address takes an extension. */
	size_t pos = 1;
	unsigned int anchor = 0, last = 1, h;
	/* The repeated offset as a negative index: src + pos + back. */
	long back = -1;
	/* The 8 bytes at pos (6 after a match), h is their hash. */
	u64 v;

	memset(table, 0, sizeof(u16) << SEQLZ_HASH_BITS);
	v = get_unaligned_le64(src + pos);
	h = seqlz_hash5(v);
	while (pos < limit) {
		unsigned int cand, rep_hit, m, len;

		/*
		 * The positions without a match, in a loop of their own: so
		 * the compiler keeps its variables in registers, and not the
		 * encoder's.
		 */
		for (;;) {
			u32 cand_bytes, rep_bytes;
			unsigned int h_next, cand_hit;
			u64 v_next;

			/*
			 * The last position with this hash, 0 if there is none,
			 * the 4 bytes there, and the 4 that the repeated offset
			 * has for pos + 1. Loaded before the bytes at pos + 1,
			 * for in-order cores.
			 *
			 * Both candidates are read before either is tested, and
			 * one branch tests both. Reading both is always safe:
			 * the repeated offset starts at 1 and the search at
			 * position 1, an offset is never larger than the
			 * position it was found at, and the table is cleared
			 * for each block, so both point into the block, the
			 * table's before pos and the repeated offset's before
			 * pos + 1.
			 */
			cand = table[h];
			cand_bytes = get_unaligned_le32(src + cand);
			rep_bytes = get_unaligned_le32(next + pos + back);
			v_next = get_unaligned_le64(next + pos);
			h_next = seqlz_hash5(v_next);

			table[h] = (u16)pos;
			/* the first 4 bytes of v_next are those at pos + 1 */
			rep_hit = rep_bytes == (u32)v_next;
			cand_hit = cand_bytes == (u32)v;
			if (rep_hit | cand_hit)
				break;
			pos++;
			if (pos == limit)
				goto last_literals;
			v = v_next;
			h = h_next;
		}
		/* the repeated offset matched at pos + 1: pos is a literal */
		if (rep_hit) {
			pos++;
			m = (unsigned int)pos - last;
		} else {
			m = cand;
		}
		len = 4U + seqlz_match_len(src + pos + 4, src + m + 4, end);
		last = (unsigned int)pos - m;
		back = -(long)last;
		encode_seq(e, src + anchor, (unsigned int)pos - anchor, len,
			   last);
		pos += len;
		anchor = (unsigned int)pos;
		/*
		 * The positions inside the match are skipped, but the one 2
		 * bytes before its end goes into the table, as in lz4's fast
		 * mode. Its load also gives the bytes at pos: v takes 6 of
		 * them, the hash 5 and the compares 4.
		 */
		if (pos < limit) {
			u64 w = get_unaligned_le64(src + pos - 2);

			table[seqlz_hash5(w)] = (u16)(pos - 2);
			v = w >> 16;
			h = seqlz_hash5(v);
		}
	}
last_literals:
	encode_seq(e, src + anchor, SEQLZ_BLOCK_SIZE - anchor, 0, 0);
}

#endif
