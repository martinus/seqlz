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
	 * halves of 8. x is the first half that differs, and its lowest set bit
	 * is in the first byte that differs (little endian). The top bit set
	 * keeps x from being 0, for which __builtin_ctzll() is undefined.
	 */
	if (end - p >= 16) {
		u64 x1 = get_unaligned_le64(p) ^ get_unaligned_le64(q);
		u64 x2 = get_unaligned_le64(p + 8) ^ get_unaligned_le64(q + 8);
		u64 x = x1 ? x1 : x2;

		if (x | x2)
			return (x1 ? 0U : 8U) +
			       ((unsigned int)__builtin_ctzll(x | 1ULL << 63) >>
				3);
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

#if SEQLZ_LEVELS >= 3
/* A match this long is taken as it is: a longer one at pos + 1 is rare. */
#define SEQLZ_LAZY_LEN 20U

/*
 * The lazy step for a match of len bytes at *pos from *m: a longer match at
 * *pos + 1, at the repeated offset last or at the hash table's entry for the 8
 * bytes v there, whose hash is h, replaces it, and *pos + 1 goes into the
 * table. Returns the length of the match taken. Where the match is at the
 * repeated offset already, the one at *pos + 1 is the same match one byte
 * shorter, and is not counted.
 */
static __always_inline unsigned int
seqlz_lazy(u16 *table, const u8 *src, unsigned int *pos, unsigned int *m,
	   unsigned int len, unsigned int last, u64 v, unsigned int h)
{
	const u8 *const next = src + *pos + 1;
	const u8 *const end = src + SEQLZ_BLOCK_SIZE;
	const unsigned int cand = table[h];
	unsigned int best = len, l;

	/*
	 * A candidate is longer than best only if it also matches the byte at
	 * best: one byte test rejects most before the 4 bytes and the length.
	 * Past the block end it cannot be longer.
	 */
	if (*pos - *m != last && next + best < end &&
	    next[best] == (next - last)[best] &&
	    get_unaligned_le32(next - last) == (u32)v) {
		l = 4U + seqlz_match_len(next + 4, next - last + 4, end);
		if (l > best) {
			best = l;
			*m = *pos + 1 - last;
		}
	}
	if (next + best < end && next[best] == src[cand + best] &&
	    get_unaligned_le32(src + cand) == (u32)v) {
		l = 4U + seqlz_match_len(next + 4, src + cand + 4, end);
		if (l > best) {
			best = l;
			*m = cand;
		}
	}
	if (best > len) {
		(*pos)++;
		table[h] = (u16)*pos;
	}
	return best;
}
#endif /* SEQLZ_LEVELS >= 3 */

/*
 * Finds the sequences of a block, greedy like lz4's fast mode: at each position
 * it tries the repeated offset and the last position whose 5 bytes had the same
 * hash, and takes the first match of 4 bytes or more. Hashing 5 bytes finds
 * fewer, longer matches: a 4-byte match at a new offset costs about as many
 * bits as its 4 literals. Unlike lz4, every position is tried: skipping
 * would need more state in the loop.
 *
 * With lazy, a match shorter than SEQLZ_LAZY_LEN gives way to a longer one at
 * pos + 1 if there is one, and the match is then extended backwards into the
 * literals. Each sequence goes to the encoder as soon as it is found.
 */
static __always_inline void
seqlz_match_block(u16 *table, const u8 *src, bool lazy, struct seqlz_encoder *e)
{
	/*
	 * Positions in the block, not pointers, as the table stores positions.
	 * The last 8 bytes are not tried: every try reads 8 bytes.
	 */
	const unsigned int limit = SEQLZ_BLOCK_SIZE - 8U;
	const u8 *const end = src + SEQLZ_BLOCK_SIZE;
	unsigned int pos = 1, anchor = 0, last = 1, h, cand;
	/* The repeated offset as a negative index: src + pos + back. */
	long back = -1;
	/*
	 * The 8 bytes at pos (6 after a match), their hash, the table's entry
	 * and the 4 bytes at that entry, loaded one position ahead for in-order
	 * cores. The entry is still read after the position before it was
	 * stored, so the matches are the same.
	 */
	u64 v;
	u32 cand_bytes;

	memset(table, 0, sizeof(u16) << SEQLZ_HASH_BITS);
	v = get_unaligned_le64(src + pos);
	h = seqlz_hash5(v);
	/*
	 * The table is clear, so cand is 0. The load stays: without it, the
	 * compiler gave the matcher other registers, and writes were slower.
	 */
	cand = table[h];
	cand_bytes = get_unaligned_le32(src + cand);

	while (pos < limit) {
		u64 v_next = get_unaligned_le64(src + pos + 1);
		unsigned int h_next = seqlz_hash5(v_next), m, len;
		/* the first 4 of those 8 bytes, without another load */
		u32 cur = (u32)v;
		/*
		 * Both candidates are read before either is tested, and one
		 * branch tests both. Reading both is always safe: the repeated
		 * offset starts at 1 and the search at position 1, an offset is
		 * never larger than the position it was found at, and the table
		 * is cleared for each block, so both point into the block,
		 * before pos.
		 */
		unsigned int rep_hit = get_unaligned_le32(src + pos + back) ==
				       cur;
		unsigned int cand_hit = cand_bytes == cur;

		table[h] = (u16)pos;
		if (!(rep_hit | cand_hit)) {
			pos++;
			v = v_next;
			h = h_next;
			cand = table[h];
			cand_bytes = get_unaligned_le32(src + cand);
			continue;
		}
		m = rep_hit ? pos - last : cand;
		/*
		 * Without lazy, the match is not extended backwards: that would
		 * delay counting every match, for the few it makes longer.
		 */
		len = 4U + seqlz_match_len(src + pos + 4, src + m + 4, end);
#if SEQLZ_LEVELS >= 3
		if (lazy) {
			/* none at the repeated offset: it costs few bits */
			if (len < SEQLZ_LAZY_LEN && !rep_hit)
				len = seqlz_lazy(table, src, &pos, &m, len,
						 last, v_next, h_next);
			/*
			 * Extends backwards while the bytes before pos and m
			 * are the same. m > 0 keeps m - 1 in the block, and pos
			 * > anchor keeps the step among the literals.
			 */
			if (pos > anchor && m > 0 &&
			    src[pos - 1] == src[m - 1]) {
				do {
					pos--;
					m--;
					len++;
				} while (pos > anchor && m > 0 &&
					 src[pos - 1] == src[m - 1]);
			}
		}
#endif
		last = pos - m;
		back = -(long)last;
		encode_seq(e, src + anchor, pos - anchor, len, last, lazy);
		pos += len;
		anchor = pos;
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
			cand = table[h];
			cand_bytes = get_unaligned_le32(src + cand);
		}
	}
	encode_seq(e, src + anchor, SEQLZ_BLOCK_SIZE - anchor, 0, 0, lazy);
}

#endif
