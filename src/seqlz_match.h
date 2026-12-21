/* SPDX-License-Identifier: GPL-2.0-only OR MIT */
#ifndef SEQLZ_MATCH_H
#define SEQLZ_MATCH_H

/*
 * The part of seqlz that is plain LZ: the matcher, which finds the sequences of
 * a block. All of it is static inline, so that it ends up inside the loops of
 * seqlz_compress.c; the kernel's seqlz_compress.c has it in place. It hands
 * each sequence to encode_seq() and its struct seqlz_encoder, which the file
 * that includes it has: the encoder of seqlz_encoder.h in seqlz_compress.c, a
 * recorder of the sequences for seqlz_find() in seqlz_harness.c.
 */

#include <linux/string.h>
#include <linux/unaligned.h>

#include "seqlz_internal.h"

/*
 * A hash of the low 5 bytes of v, as zstd computes it: the shift by 24 drops
 * the other 3, the multiply mixes them, and the top bits are the hash.
 * 889523592379 is zstd's prime5bytes.
 */
static inline unsigned int seqlz_hash5(u64 v)
{
	return (unsigned int)(((v << 24) * 889523592379ULL) >>
			      (64U - SEQLZ_HASH_BITS));
}

/*
 * How many bytes at p are the same as at q, at most up to end: the length of a
 * match, q is where it copies from.
 */
static inline unsigned int seqlz_match_len(const u8 *p, const u8 *q,
					   const u8 *end)
{
	const u8 *start = p;

	/*
	 * The first 16 bytes are compared without a branch between the two
	 * halves of 8: whether a match ends in the first 8 bytes is hard to
	 * predict, most do and many are longer. x is the first half that
	 * differs, and its lowest set bit is in the first byte that differs,
	 * the bytes are little endian. x is never 0 here, the top bit set
	 * tells the compiler so: __builtin_ctzll() of 0 is undefined.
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
/*
 * Level 3 takes a match of this many bytes or more as it is, without looking at
 * the next position: a longer one there is rare, and looking takes time.
 */
#define SEQLZ_LAZY_LEN 20U

/*
 * Level 3's look at the next position, for a match of len bytes at *pos from
 * *m: a longer match at *pos + 1, at the repeated offset last or at the hash
 * table's entry for the 8 bytes v there, whose hash is h, replaces it, and
 * *pos + 1 goes into the table. Returns the length of the match taken. Where
 * the match is at the repeated offset already, the one at *pos + 1 is the same
 * match one byte shorter, and is not counted.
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
	 * best, so one byte test rejects most of them before the 4 bytes and
	 * the length. Past the block end it cannot be longer.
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
 * it tries two places where the next 4 bytes might have been before, and takes
 * the first match it finds. One is the offset of the match before, which
 * repeats often. The other is the last position whose 5 bytes had the same
 * hash, from the hash table. Hashing 5 bytes instead of 4 finds fewer and
 * longer matches: less time to compress, and with the trained tables smaller
 * blocks too. A match of 4 bytes at a new offset takes about as many bits as
 * its 4 coded literals, and the greedy matcher then misses a longer match
 * behind it. Matches of 4 bytes still come from the repeated offset, and from
 * the table where two different 5 bytes had the same hash.
 *
 * Unlike lz4 it tries every position, also after a long stretch without a
 * match, where lz4 starts to skip. Skipping needed more state in the loop:
 * without it, blocks that compress are written faster and blocks that do not
 * slower.
 *
 * With lazy, for level 3, a match shorter than SEQLZ_LAZY_LEN is taken only
 * if pos + 1 has none that is longer, at the repeated offset or at the table's
 * entry; else the byte at pos becomes a literal and the longer match is taken.
 * Then the match is extended backwards into the literals as far as the bytes
 * before it are the same. Both make blocks smaller and writes slower.
 *
 * Each sequence goes to the encoder as soon as it is found. With the encoder
 * inlined, finding and writing the sequences is one pass over the block.
 */
static __always_inline void
seqlz_match_block(u16 *table, const u8 *src, bool lazy, struct seqlz_encoder *e)
{
	/*
	 * Positions in the block, not pointers: the limit is a constant, and
	 * the table stores positions. The last 8 bytes are not tried, every try
	 * reads 8 bytes.
	 */
	const unsigned int limit = SEQLZ_BLOCK_SIZE - 8U;
	const u8 *const end = src + SEQLZ_BLOCK_SIZE;
	unsigned int pos = 1, anchor = 0, last = 1, h, cand;
	/*
	 * The repeated offset as a negative index, src + pos + back, so the
	 * load needs no subtraction of its own.
	 */
	long back = -1;
	/*
	 * The 8 bytes at pos (6 after a match), their hash, the table's entry
	 * and the 4 bytes at that entry, each loaded one position ahead. Each
	 * of them needs the one before, and an in-order core waited for every
	 * load. The entry is still read after the position before it was
	 * stored, so the matches are the same.
	 */
	u64 v;
	u32 cand_bytes;

	memset(table, 0, sizeof(u16) << SEQLZ_HASH_BITS);
	v = get_unaligned_le64(src + pos);
	h = seqlz_hash5(v);
	/*
	 * The table was just cleared, so cand is 0. A load all the same: with
	 * cand = 0, clang gave the matcher other registers, and blocks were
	 * written slower.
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
		 * branch tests both: with a branch for each, the matcher
		 * mispredicted almost twice as often as lz4. Reading both is
		 * always safe. The repeated offset starts at 1 and the search
		 * at position 1, and the table is cleared for each block, so
		 * both point into the block, before pos.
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
		 * The match is counted from pos. Levels 1 and 2 do not extend
		 * it backwards into the literals: that would delay counting
		 * every match for the few it makes longer.
		 */
		len = 4U + seqlz_match_len(src + pos + 4, src + m + 4, end);
#if SEQLZ_LEVELS >= 3
		if (lazy) {
			/*
			 * No lazy step for a match at the repeated offset: it
			 * costs few bits, and the lazy step rarely finds one
			 * that saves more.
			 */
			if (len < SEQLZ_LAZY_LEN && !rep_hit)
				len = seqlz_lazy(table, src, &pos, &m, len,
						 last, v_next, h_next);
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
		 * The positions inside the match were skipped. One of them, 2
		 * bytes before its end as lz4's fast mode does, goes into the
		 * table, so later matches can find it. Its load has the bytes
		 * at pos too: v gets 6 of them, the hash takes 5 and the
		 * compares 4, one load less where an in-order core waits.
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
