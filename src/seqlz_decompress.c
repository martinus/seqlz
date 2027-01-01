// SPDX-License-Identifier: GPL-2.0-only OR MIT
/* The decompressor: seqlz_decompress(). */
#include <linux/build_bug.h>
#include <linux/errno.h>
#include <linux/export.h>
#include <linux/module.h>
#include <linux/unaligned.h>

#include "seqlz_internal.h"

/*
 * Copies of 8 and 16 bytes with __builtin_memcpy(), as lib/lz4's LZ4_memcpy():
 * it is always inlined, memcpy() is not with every CONFIG_FORTIFY_SOURCE, which
 * makes each copy a call. copy8() loads before it stores, so its source may be
 * what an earlier copy8() just wrote, 8 or more bytes before d. copy16() loads
 * both halves first: its source and destination must not overlap.
 */
static __always_inline void copy8(u8 *d, const u8 *s)
{
	u64 v;

	__builtin_memcpy(&v, s, 8);
	__builtin_memcpy(d, &v, 8);
}

static __always_inline void copy16(u8 *d, const u8 *s)
{
	u64 a, b;

	__builtin_memcpy(&a, s, 8);
	__builtin_memcpy(&b, s + 8, 8);
	__builtin_memcpy(d, &a, 8);
	__builtin_memcpy(d + 8, &b, 8);
}

/*
 * Copies the nl literals of a sequence from lit to d; the caller has checked
 * that they fit. It copies 16 bytes at a time, also past nl, as long as 16
 * bytes fit in the block and before lit_bound, the end of the buffer the
 * literals are in: what it writes past nl, the next sequence overwrites. Only
 * near the end of the block or of that buffer does it copy byte by byte, at
 * most 15 bytes.
 */
static __always_inline void copy_literals(u8 *d, const u8 *d_end, const u8 *lit,
					  const u8 *lit_bound, unsigned int nl)
{
	unsigned int k = 0;

	/*
	 * Most sequences have fewer than 16 literals, so the first 16 bytes are
	 * one copy without a loop, which could mispredict.
	 */
	if ((unsigned int)(d_end - d) >= 16U &&
	    (unsigned int)(lit_bound - lit) >= 16U) {
		copy16(d, lit);
		k = 16;
	}
	while (k < nl && (unsigned int)(d_end - d) >= k + 16U &&
	       (unsigned int)(lit_bound - lit) >= k + 16U) {
		copy16(d + k, lit + k);
		k += 16;
	}
	for (; k < nl; k++)
		d[k] = lit[k];
}

/*
 * For an offset below 8, the largest multiple of it up to 8: how far a copy of
 * 8 bytes of a repeated pattern can go on, see copy_match().
 */
static const u8 repeat_step[8] = { 0, 8, 8, 6, 8, 5, 6, 7 };

/*
 * For an offset below 8, 1 to 7: the off bytes before d repeated to 8 bytes in
 * one register, little endian, so that they are the low ones. repeat[off] has
 * a 1 in every byte at a multiple of off, so the multiply puts a copy of the
 * off bytes there. The same 8 bytes fit again every repeat_step[off] bytes.
 */
static __always_inline u64 repeat_pattern(const u8 *d, unsigned long off)
{
	static const u64 repeat[8] = { 0,
				       0x0101010101010101ULL,
				       0x0001000100010001ULL,
				       0x0001000001000001ULL,
				       0x0000000100000001ULL,
				       0x0000010000000001ULL,
				       0x0001000000000001ULL,
				       0x0100000000000001ULL };

	return (get_unaligned_le64(d - off) & (~0ULL >> (64U - 8U * off))) *
	       repeat[off];
}

/*
 * Copies a match of len bytes that starts off bytes before d; the caller has
 * checked that it fits and that off points into the block. Like the literals,
 * 16 bytes at a time as long as 16 bytes fit in the block, also past len; only
 * the last 15 bytes of a block are copied one by one.
 *
 * An offset below 8 overlaps the bytes it writes: off = 1 repeats one byte,
 * off = 2 two bytes, and so on. Then the off bytes before d are repeated to 8
 * bytes in a register, see repeat_pattern(), and stored. The same 8 bytes fit
 * again every step bytes, a multiple of off, so the rest are stores of that
 * register only. Byte by byte, each load would wait for the store before it.
 */
static __always_inline void copy_match(u8 *d, u8 *d_end, unsigned long off,
				       unsigned int len)
{
	u8 *const end = d + len;
	u8 *const room = d_end - 15; /* below it, 16 bytes fit */
	u8 *const stop = end < room ? end : room;

	if (off >= 8) {
		/*
		 * With off < 16 a load reads what the store before it wrote,
		 * as an overlapping match needs.
		 */
		for (; d < stop; d += 16) {
			copy8(d, d - off);
			copy8(d + 8, d + 8 - off);
		}
	} else if (d < stop) {
		const unsigned long step = repeat_step[off];
		const u64 pat = repeat_pattern(d, off);

		do {
			put_unaligned_le64(pat, d);
			put_unaligned_le64(pat, d + step);
			d += 2 * step;
		} while (d < stop);
	}
	for (; d < end; d++)
		*d = *(d - off);
}

/*
 * Reads the sequences' bitstream, most significant bit first: bits has the
 * next bits on top, count says how many of them are real. A refill loads 8
 * bytes at once while 8 are left, and byte by byte at the end, so it never
 * reads past the stream. A block that wants more bits than it has gets zeros,
 * and count goes negative: the block is not valid. That bits are right does not
 * matter for memory safety, every length and offset is checked where it is
 * used.
 */
struct seqlz_bit_reader {
	const u8 *p;
	const u8 *end;
	u64 bits;
	int count; /* negative once more bits were taken than there are */
};

/*
 * The refill where 8 bytes of input are there, and count is at least 0: it
 * only goes negative at the end of the stream. The 8 bytes are loaded to start
 * at bit count, below the real bits; for count = 8 * k + j, with j below 8,
 * 7 - k whole bytes fit, so p moves on by (63 - count) >> 3 = 7 - k, and count
 * becomes count + 8 * (7 - k) = count | 56, 56 to 63, without a branch.
 */
static __always_inline void seqlz_br_refill_8(struct seqlz_bit_reader *r)
{
	r->bits |= get_unaligned_be64(r->p) >> r->count;
	r->p += (63UL - (unsigned long)r->count) >> 3;
	r->count |= 56;
}

static inline void seqlz_br_refill(struct seqlz_bit_reader *r)
{
	if (r->end - r->p >= 8) {
		seqlz_br_refill_8(r);
	} else {
		while (r->count >= 0 && r->count <= 56 && r->p < r->end) {
			r->bits |= (u64)*r->p++ << (56 - r->count);
			r->count += 8;
		}
	}
}

/* takes n bits */
static inline void seqlz_br_drop(struct seqlz_bit_reader *r, unsigned int n)
{
	r->bits <<= n;
	r->count -= (int)n;
}

/*
 * Reads one length value with its decode table t, whose entries seqlz_tables.h
 * describes: its code and the x extra bits after it. Takes up to
 * SEQLZ_MAX_BITS + SEQLZ_BLOCK_BITS bits, 20; the caller refills before.
 */
static inline unsigned int seqlz_br_value(struct seqlz_bit_reader *r,
					  const u16 *t)
{
	const u32 e = t[r->bits >> (64U - SEQLZ_MAX_BITS)];
	const unsigned int n = e & 15U, x = (e >> 4) & 15U;
	/*
	 * 1 << x plus the extra bits: a 1 on top of them, then all of it
	 * shifted down. That is 1 for x = 0, so both kinds of values are
	 * v + (e >> 8) - 1.
	 */
	const u64 v = (1ULL << 63 | (r->bits << n) >> 1) >> (63U - x);

	seqlz_br_drop(r, n + x);
	return (unsigned int)v + (e >> 8) - 1U;
}

#if SEQLZ_LEVELS >= 3
/*
 * Adds the 4 (8) bytes dist before p to the 4 (8) bytes at p, each byte apart,
 * modulo 256: the top bit of each byte is added apart, so that no carry goes
 * from one byte into the next
 */
static __always_inline void add4(u8 *p, const u8 *src, unsigned int dist)
{
	const u32 low = 0x7f7f7f7fU; /* bits 0 to 6 of each byte */
	u32 a = get_unaligned_le32(src), b = get_unaligned_le32(p - dist);

	put_unaligned_le32(((a & low) + (b & low)) ^ ((a ^ b) & ~low), p);
}

static __always_inline void add8(u8 *p, const u8 *src, unsigned int dist)
{
	const u64 low = 0x7f7f7f7f7f7f7f7fULL; /* bits 0 to 6 of each byte */
	u64 a = get_unaligned_le64(src), b = get_unaligned_le64(p - dist);

	put_unaligned_le64(((a & low) + (b & low)) ^ ((a ^ b) & ~low), p);
}

/*
 * How far before a literal the byte is that its delta is to, see
 * SEQLZ_LIT_DELTA_AT: delta_fixed for SEQLZ_DELTA_4 and SEQLZ_DELTA_8, else
 * from last, the offset of the sequence before
 */
static __always_inline unsigned int delta_dist(unsigned int delta_fixed,
					       unsigned long last)
{
	return delta_fixed ? delta_fixed : seqlz_delta_last((unsigned int)last);
}

/*
 * Writes the 16 bytes at p: the deltas at src, each added to the byte dist
 * before it, see undelta_literals(). In words, as the byte referred to is at
 * least 4 (8) bytes before each byte of a word, so all of them are done when
 * it is read. src is p itself to undo deltas in place.
 */
static __always_inline void undelta16(u8 *p, const u8 *src, unsigned int dist)
{
	if (dist >= 8U) {
		add8(p, src, dist);
		add8(p + 8, src + 8, dist);
	} else {
		add4(p, src, dist);
		add4(p + 4, src + 4, dist);
		add4(p + 8, src + 8, dist);
		add4(p + 12, src + 12, dist);
	}
}

/*
 * Turns the nl deltas just copied to d back into literals, see
 * SEQLZ_LIT_DELTA_AT, in the block's order: the byte a delta is to is before
 * it, so it is the block's own again by then. last is the offset of the
 * sequence before.
 *
 * It works in steps of 16 bytes, so that a run of up to 16 literals is one step
 * and has no tail, whose length would change from sequence to sequence: where
 * the block has room, the last step goes up to 15 bytes past nl. What it writes
 * there is written again before it is read: by the match after the literals
 * and the sequences after it, which read only bytes before the ones they
 * write. Without the room, the tail is done byte by byte.
 */
static __always_inline void undelta_literals(unsigned int delta_fixed, u8 *d,
					     const u8 *dst, const u8 *d_end,
					     unsigned int nl,
					     unsigned long last)
{
	const unsigned int at = (unsigned int)(d - dst);
	const unsigned int dist = delta_dist(delta_fixed, last);
	const unsigned int end =
		(unsigned int)(d_end - d) >= nl + 15U ? nl + 15U : nl;
	/* the first delta: the first literal dist bytes or more into dst */
	unsigned int k = at >= dist ? 0 : dist - at;

	for (; k + 16U <= end; k += 16)
		undelta16(d + k, d + k, dist);
	for (; k < nl; k++)
		d[k] = (u8)(d[k] + *(d + k - dist));
}

/*
 * The fast path's literals with their deltas undone: the 16 bytes at lit are
 * deltas, read from lit and written to d as literals in one step. Of the 16
 * bytes, nl are literals. Near the block's start, copy16() and the loop of
 * undelta_literals().
 */
static __always_inline void copy_undelta_fast(unsigned int delta_fixed, u8 *d,
					      const u8 *lit, const u8 *dst,
					      const u8 *d_end, unsigned int nl,
					      unsigned long last)
{
	const unsigned int dist = delta_dist(delta_fixed, last);

	if ((unsigned long)(d - dst) < dist) {
		copy16(d, lit);
		undelta_literals(delta_fixed, d, dst, d_end, nl, last);
	} else {
		undelta16(d, lit, dist);
	}
}
#endif /* SEQLZ_LEVELS >= 3 */

/*
 * The fast path's match of len bytes, at most 34, off bytes before d: with room
 * for 40 bytes at d, see FAST_BLOCK_ROOM. Without loops for all but long
 * matches with an offset below 8. Returns false for an offset of 0, which no
 * valid block has: checked here, where off < 8 is known.
 */
static __always_inline bool copy_match_fast(u8 *d, unsigned long off,
					    unsigned int len)
{
	if (off >= 8U) {
		/*
		 * With 8 <= off < 16 a load reads what the store before it
		 * wrote, as an overlapping match needs. From m, not d + 8 -
		 * off, which the compiler would compute again for every load.
		 */
		const u8 *m = d - off;

		copy8(d, m);
		copy8(d + 8, m + 8);
		if (len > 16U) {
			copy8(d + 16, m + 16);
			copy8(d + 24, m + 24);
			if (len > 32U)
				copy8(d + 32, m + 32);
		}
	} else {
		/*
		 * off < 8: five stores step bytes apart cover at least 28
		 * bytes, the loop the longer matches
		 */
		unsigned int step = repeat_step[off], k;
		u64 pat;

		if (!off)
			return false;
		pat = repeat_pattern(d, off);
		put_unaligned_le64(pat, d);
		put_unaligned_le64(pat, d + step);
		put_unaligned_le64(pat, d + 2U * step);
		put_unaligned_le64(pat, d + 3U * step);
		put_unaligned_le64(pat, d + 4U * step);
		for (k = 5U * step; k < len; k += step)
			put_unaligned_le64(pat, d + k);
	}
	return true;
}

/* the entry of the token whose code is next, see token_entry() */
static __always_inline u32 token_at(const struct seqlz_bit_reader *br)
{
	return seqlz_tables.decode.token[br->bits >> (64U - SEQLZ_TOKEN_BITS)];
}

/*
 * The room the fast path of decode_block() needs. In the block: it writes
 * at most 54 bytes, 14 literals and 40 bytes of match, rounded up to 64. In the
 * literals: one copy, SEQLZ_LIT_ROOM. In the input: the 8 bytes of a refill.
 */
#define FAST_BLOCK_ROOM 64U
#define FAST_IN_ROOM 8U

/*
 * The match length in a token's entry, TOK_ML(), that means a length value
 * follows: the cap of the token's ml field plus the shortest match. The value
 * is added to it.
 */
#define ML_VALUE_FOLLOWS (SEQLZ_ML_CAP + SEQLZ_MIN_MATCH)

/* Whether a length value follows the token's entry, see TOK_VALUE_AT. */
static __always_inline bool tok_has_value(u32 tok)
{
	return tok & (1U << TOK_VALUE_AT);
}

/*
 * The fast path's longest literals and match: a token with ll or ml at its cap
 * has a length value, and takes the slow path. copy_match_fast() writes up to
 * 40 bytes, its five stores, or len + 7 for a longer match at an offset below
 * 8, and copies at most 40 bytes at an offset of 8 or more.
 */
#define FAST_LL_MAX (SEQLZ_LL_CAP - 1U)
#define FAST_ML_MAX (ML_VALUE_FOLLOWS - 1U)
#define FAST_SEQ_MAX (FAST_LL_MAX + FAST_ML_MAX)
static_assert((FAST_LL_MAX + 40U <= FAST_BLOCK_ROOM &&
	       FAST_SEQ_MAX + 7U <= FAST_BLOCK_ROOM && FAST_ML_MAX <= 40U),
	      "the fast path's literals and match fit FAST_BLOCK_ROOM");

/*
 * Whether n sequences have the room the fast path needs, one after the other:
 * at is where in the block the first one starts, lit its literals, lit_fast
 * the last address of literals with room for a copy.
 */
static __always_inline bool fast_room(unsigned long at, unsigned long lit,
				      unsigned long lit_fast, unsigned int n)
{
	return at <= SEQLZ_BLOCK_SIZE - FAST_BLOCK_ROOM -
			       (n - 1U) * FAST_SEQ_MAX &&
	       lit <= lit_fast - (n - 1U) * FAST_LL_MAX;
}

/*
 * The most bits of a token's code and its offset, 23. The fast path refills
 * for two sequences, 46 bits: a refill leaves at least 56. The first sequence
 * and one after the slow path have at least 23, see next_token(). So
 *
 * - count is at least 0 at every refill of the fast path, as
 *   seqlz_br_refill_8() needs.
 * - An escape has its whole code there. It refills before it reads on, and
 *   takes 24 bits then, so 32 are left for the sequence after it. With fewer
 *   than 8 bytes of input, its refill reads byte by byte, and as p never moves
 *   back, in_fast fails at the next refill of the fast path.
 * - The fast path never has the block's last match, after which fewer than 8
 *   bits are left: at a refill 8 bytes of input are there, and the sequence
 *   after it takes at most 35 of their bits, with an escape.
 */
#define FAST_BITS (SEQLZ_TOKEN_BITS + SEQLZ_BLOCK_BITS)
static_assert(2U * FAST_BITS <= 56U, "two sequences fit a refill");
static_assert(SEQLZ_ESCAPE_BITS + SEQLZ_BLOCK_BITS + FAST_BITS <= 56U,
	      "an escape and the sequence after it fit a refill");

/*
 * The next token's entry. A refill only when token and offset might not fit,
 * 11 + 12 bits: then the token's lookup does not wait for the refill's load,
 * and a refill leaves 56 bits for two or three sequences. The escape and the
 * length values refill before they read. The token's entry knows the offset's
 * class, so the offset's bits are known without a second lookup.
 */
static __always_inline u32 next_token(struct seqlz_bit_reader *br)
{
	if (br->count < (int)FAST_BITS)
		seqlz_br_refill(br);
	return token_at(br);
}

/*
 * The block must end where its bits end: every byte read, fewer than 8 bits
 * left in the last one, and those 0, as the compressor writes them. zram has
 * no checksum, so this is what tells a damaged block. count is negative where
 * the block wanted more bits than it has.
 */
static __always_inline int check_block_end(const struct seqlz_bit_reader *br)
{
	if ((unsigned int)br->count >= 8U || br->p != br->end ||
	    (br->end[-1] & ((1U << br->count) - 1U)))
		return -EINVAL;
	return 0;
}

/*
 * seqlz_decompress() for a block whose literals are deltas, see
 * SEQLZ_LIT_DELTA_AT, or are not. deltas is a constant at both calls, so the
 * loop over the sequences is compiled twice, and a block without deltas runs
 * none of their code.
 */
static __always_inline int decode_block(const void *src, unsigned int src_len,
					void *dst, void *scratch, bool deltas)
{
	const u8 *s = src;
	const u8 *const s_end = s + src_len;
	u8 *d = dst;
	u8 *const d_end = d + SEQLZ_BLOCK_SIZE;
	const u8 *lit, *lit_end, *lit_bound;
	unsigned long lit_fast, in_fast, end_gap, last = 1;
	struct seqlz_bit_reader br;
	unsigned int hdr, n_lit, tok;
	/* the fast path checked the room for the next sequence, too */
	bool room_for_next = false;
#if SEQLZ_LEVELS >= 2
	unsigned int delta = 0;
#endif
#if SEQLZ_LEVELS >= 3
	unsigned int delta_fixed = 0;
#endif

	if (src_len < SEQLZ_HEADER)
		return -EINVAL;
	hdr = get_unaligned_le16(s);
	n_lit = hdr & (SEQLZ_LIT_CODED - 1U);
	/*
	 * Checked again in seqlz_decode_literals(), which trusts no caller:
	 * there the compiler knows the bound, and its loops are shorter.
	 */
	if (n_lit > SEQLZ_BLOCK_SIZE)
		return -EINVAL;
	if (hdr & SEQLZ_LIT_CODED) {
#if SEQLZ_LEVELS >= 2
		/* decoded into the scratch first, the bitstream follows them */
		const u8 *q;

		if (!scratch)
			return -EINVAL;
		q = seqlz_decode_literals(s, src_len, n_lit, scratch, &delta);
		if (!q)
			return -EINVAL;
#if SEQLZ_LEVELS >= 3
		/*
		 * The distance of SEQLZ_DELTA_4 and SEQLZ_DELTA_8, picked once
		 * here, not per sequence; 0 for SEQLZ_DELTA_LAST, whose
		 * distance changes
		 */
		delta_fixed = delta == SEQLZ_DELTA_4 ? 4U :
			      delta == SEQLZ_DELTA_8 ? 8U :
						       0U;
#endif
		br = (struct seqlz_bit_reader){ .p = q, .end = s_end };
		lit = scratch;
		lit_end = lit + n_lit;
		/* with the zeros that seqlz_decode_literals() wrote there */
		lit_bound = lit_end + SEQLZ_LIT_ROOM;
#else
		/* coded literals are level 2's */
		return -EINVAL;
#endif
	} else {
		/*
		 * raw, right after the u16, the bitstream follows them. The
		 * sequences' tables first, so that their cache misses overlap:
		 * an in-order core stops at every miss it did not see coming.
		 * seqlz_decode_literals() does it above.
		 */
		seqlz_prefetch_lines(&seqlz_tables.decode,
				     sizeof(seqlz_tables.decode));
		if ((u64)SEQLZ_HEADER + n_lit > src_len)
			return -EINVAL;
		lit = s + SEQLZ_HEADER;
		lit_end = lit + n_lit;
		lit_bound = s_end;
		br = (struct seqlz_bit_reader){ .p = lit_end, .end = s_end };
	}

	/*
	 * The fast path below copies without checking the room left, so it is
	 * taken only where there is enough, see FAST_BLOCK_ROOM and
	 * fast_room(). lit_fast and in_fast are numbers, not pointers: in
	 * a block shorter than that room they would point before the input.
	 * As numbers they are then below lit and br.p, which never point
	 * before the input's byte SEQLZ_HEADER, and the fast path is not
	 * taken. With coded literals, lit_fast is lit_end.
	 */
	lit_fast = (unsigned long)lit_bound - SEQLZ_LIT_ROOM;
	in_fast = (unsigned long)s_end - FAST_IN_ROOM;

	/*
	 * The literals left fill the rest of the block when d_end - d is
	 * lit_end - lit, that is when d - lit is end_gap: one compare of the
	 * two pointers the loop moves. Numbers, as d and lit point into
	 * different buffers.
	 */
	end_gap = (unsigned long)d_end - (unsigned long)lit_end;
	/* a block of literals only has no sequence with a match, no token */
	if (n_lit == SEQLZ_BLOCK_SIZE)
		goto last_literals;
	tok = next_token(&br);
	for (;;) {
		unsigned int nl, len, back;
		unsigned long off, raw;

		if (tok >> TOK_ESCAPE_AT) {
			/* escape: SEQLZ_ESCAPE_BITS bits of the token follow */
			unsigned int idx;

			seqlz_br_drop(&br, TOK_DROP(tok));
			seqlz_br_refill(&br);
			idx = (unsigned int)(br.bits >>
					     (64U - SEQLZ_ESCAPE_BITS));
			seqlz_br_drop(&br, SEQLZ_ESCAPE_BITS);
			if (idx >= SEQLZ_TOKEN_SYMBOLS)
				return -EINVAL;
			tok = token_entry(idx, 0);
		}
		/*
		 * The offset: shift the token's code out on top, then the
		 * offset's bits down. Class 0 has none, back is 0, and the
		 * offset is the one before.
		 */
		back = TOK_BACK(tok);
		raw = (unsigned long)((br.bits << TOK_N(tok)) >> back)
		      << TOK_SHIFT(tok);
		seqlz_br_drop(&br, TOK_DROP(tok));
		off = back ? raw : last;
		nl = TOK_LL(tok);
		len = TOK_ML(tok);
		/*
		 * The fast path: no length value follows, and there is room.
		 * Then nl is at most FAST_LL_MAX and len at most FAST_ML_MAX,
		 * and the copies have no loops but for long matches at an
		 * offset below 8, see copy_match_fast().
		 *
		 * The room is checked and the bits are refilled for two
		 * sequences at once, to save the branches of every second one.
		 * For one where only one has room, near the end of the block
		 * or of the literals.
		 */
		if (!tok_has_value(tok)) {
			if (room_for_next) {
				room_for_next = false;
			} else {
				const unsigned long at =
					(unsigned long)(d - (u8 *)dst);
				const unsigned long l = (unsigned long)lit;

				if ((unsigned long)br.p > in_fast)
					goto slow;
				room_for_next = fast_room(at, l, lit_fast, 2);
				if (!room_for_next &&
				    !fast_room(at, l, lit_fast, 1))
					goto slow;
				/* count is at least 0, see FAST_BITS */
				seqlz_br_refill_8(&br);
			}
			/*
			 * The next token before the copies: its entry takes a
			 * while to load, and on an in-order core the copies
			 * fill that time. No length value follows, so its code
			 * comes right after the offset.
			 */
			tok = token_at(&br);
			/*
			 * No check of nl against the literals left. The 16
			 * bytes read are inside lit_bound, so lit stays inside
			 * it. If nl goes past lit_end, bytes after the literals
			 * were taken as literals: the bitstream, or behind
			 * coded literals the zeros. The block is then rejected,
			 * for the loop ends only at the break below, and the
			 * slow path before it fails on lit > lit_end; the break
			 * needs lit_end - lit == d_end - d, and d never passes
			 * d_end.
			 */
#if SEQLZ_LEVELS >= 3
			if (deltas)
				copy_undelta_fast(delta_fixed, d, lit, dst,
						  d_end, nl, last);
			else
#endif
				copy16(d, lit);
			d += nl;
			lit += nl;
			last = off;
			/* a number, as it can be before the block */
			if ((unsigned long)d - off < (unsigned long)dst ||
			    !copy_match_fast(d, off, len))
				return -EINVAL;
			d += len;
			continue;
		}
slow:
		/* the slow path: length values, and every check */
		if (nl == SEQLZ_LL_CAP) {
			seqlz_br_refill(&br);
			nl += seqlz_br_value(&br, seqlz_tables.decode.ll);
		}
		if (lit > lit_end || nl > (unsigned int)(lit_end - lit) ||
		    nl > (unsigned int)(d_end - d))
			return -EINVAL;
		copy_literals(d, d_end, lit, lit_bound, nl);
#if SEQLZ_LEVELS >= 3
		if (deltas)
			undelta_literals(delta_fixed, d, dst, d_end, nl, last);
#endif
		d += nl;
		lit += nl;
		if (len == ML_VALUE_FOLLOWS) {
			seqlz_br_refill(&br);
			len += seqlz_br_value(&br, seqlz_tables.decode.ml);
		}
		last = off;
		/* off must point into the block; off - 1 wraps for 0 */
		if (off - 1U >= (unsigned long)(d - (u8 *)dst) ||
		    len > (unsigned int)(d_end - d))
			return -EINVAL;
		copy_match(d, d_end, off, len);
		d += len;
		/*
		 * The literals left fill the rest of the block, see end_gap:
		 * every match has at least 4 bytes, so none can follow. They
		 * are the last sequence, which has no token.
		 */
		if ((unsigned long)d - (unsigned long)lit == end_gap)
			break;
		tok = next_token(&br);
		room_for_next = false;
	}
last_literals:
	/*
	 * the last sequence: the literals left, as many as the block has room
	 */
	copy_literals(d, d_end, lit, lit_bound, (unsigned int)(lit_end - lit));
#if SEQLZ_LEVELS >= 3
	if (deltas)
		undelta_literals(delta_fixed, d, dst, d_end,
				 (unsigned int)(lit_end - lit), last);
#endif
	return check_block_end(&br);
}

int seqlz_decompress(const void *src, unsigned int src_len, void *dst,
		     void *wrkmem)
{
#if SEQLZ_LEVELS >= 3
	const u8 *s = src;

	/*
	 * deltas: coded literals, SEQLZ_LIT_CODED, whose header has
	 * SEQLZ_LIT_DELTA_AT set in byte 2
	 */
	if (src_len > SEQLZ_HEADER &&
	    (get_unaligned_le16(s) & SEQLZ_LIT_CODED) &&
	    s[2] >> SEQLZ_LIT_DELTA_AT)
		return decode_block(src, src_len, dst, wrkmem, true);
#endif
	return decode_block(src, src_len, dst, wrkmem, false);
}
EXPORT_SYMBOL_GPL(seqlz_decompress);

MODULE_LICENSE("Dual MIT/GPL");
MODULE_DESCRIPTION("LZ compression of 4 KiB blocks with Huffman codes");
