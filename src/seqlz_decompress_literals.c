// SPDX-License-Identifier: GPL-2.0-only OR MIT
/*
 * The decompressor's literals: the 8 streams of coded literals, with one of
 * the fixed literal tables, and at level 3 also with the block's own table,
 * which it reads first.
 */
#include <linux/build_bug.h>
#include <linux/compiler.h>
#include <linux/minmax.h>
#include <linux/unaligned.h>

#include "seqlz_internal.h"

#if SEQLZ_LEVELS >= 2
/*
 * The most a refill moves a stream on: the whole bytes of the bits used, those
 * of SEQLZ_LIT_ROUNDS codes and up to 7 of the byte before
 */
#define LIT_REFILL_MAX ((SEQLZ_LIT_ROUNDS * SEQLZ_LIT_BITS + 7U) / 8U)
/* the most a refill needs from ip: it moves on, and loads 8 bytes */
#define LIT_REFILL_ROOM (LIT_REFILL_MAX + 8U)
/* the literals of a full round: SEQLZ_LIT_ROUNDS from each stream */
#define LIT_ROUND (SEQLZ_LIT_STREAMS * SEQLZ_LIT_ROUNDS)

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
 * The sizes of the 8 streams of coded literals, width bits each from p. Returns
 * their sum. The sizes are copied out of the block first, to h + 8: a 4-byte
 * load at the last size's byte would read past the header. Two loads of a fixed
 * size copy them, the 4 bytes at p and the 8 that end with p's last, which
 * start in the block, as p is at least SEQLZ_LIT_HEADER(0) bytes into it; a
 * copy of width bytes would be a call.
 */
static_assert(SEQLZ_LIT_HEADER(0) + SEQLZ_SIZE_BITS_MIN >= 8U,
	      "the 8 bytes up to the sizes' last are in the block");
static __always_inline unsigned int
lit_stream_sizes(const u8 *p, unsigned int width, unsigned int *sz)
{
	u8 h[8U + SEQLZ_SIZE_BITS_MAX + 4U] = { 0 };
	unsigned int total = 0;
	unsigned int k;

	put_unaligned_le64(get_unaligned_le64(p + width - 8U), h + width);
	put_unaligned_le32(get_unaligned_le32(p), h + 8U);
	for (k = 0; k < SEQLZ_LIT_STREAMS; k++) {
		sz[k] = (get_unaligned_le32(h + 8U + k * width / 8U) >>
			 (k * width % 8U)) &
			((1U << width) - 1U);
		total += sz[k];
	}
	return total;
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

#if SEQLZ_LEVELS >= 3
/*
 * The decode table of a block's own literal table into lt, from the bytes of
 * each code length in scratch, count[l] of them for length l. Each byte's
 * entries, all the same, so the order of their bytes does not matter: 16
 * bytes at a time down to codes of 7 bits, which have 8 entries; codes of 8
 * bits have 4, codes of 9 bits 2, codes of 10 one. The caller has checked that
 * the codes fill the table exactly.
 */
static void own_fill(u16 *lt, const u8 *scratch, const unsigned int *count)
{
	const unsigned int full = 1U << SEQLZ_LIT_BITS;
	u16 *o = lt;
	unsigned int l, k;

	/* runs of 8 entries or more: 8 entries a step */
	for (l = 1; l <= SEQLZ_LIT_BITS - 3U; l++) {
		const unsigned int run = full >> l;
		const u8 *bk = scratch + l * 256U;

		for (k = 0; k < count[l]; k++) {
			u64 v = (u64)(l | (unsigned int)bk[k] << 8) *
				0x0001000100010001ULL;
			u16 *q;

			for (q = o; q < o + run; q += 8) {
				__builtin_memcpy(q, &v, 8);
				__builtin_memcpy(q + 4, &v, 8);
			}
			o += run;
		}
	}
	/* runs of 4 entries: one store */
	for (k = 0; k < count[SEQLZ_LIT_BITS - 2U]; k++) {
		u64 v = ((SEQLZ_LIT_BITS - 2U) |
			 (u64)scratch[(SEQLZ_LIT_BITS - 2U) * 256U + k] << 8) *
			0x0001000100010001ULL;

		__builtin_memcpy(o, &v, 8);
		o += 4;
	}
	for (k = 0; k < count[SEQLZ_LIT_BITS - 1U]; k++) {
		u32 v = ((SEQLZ_LIT_BITS - 1U) |
			 (u32)scratch[(SEQLZ_LIT_BITS - 1U) * 256U + k] << 8) *
			0x00010001U;

		__builtin_memcpy(o, &v, 4);
		o += 2;
	}
	for (k = 0; k < count[SEQLZ_LIT_BITS]; k++)
		*o++ = (u16)(SEQLZ_LIT_BITS |
			     (unsigned int)scratch[SEQLZ_LIT_BITS * 256U + k]
				     << 8);
}

/*
 * The most bits a step of read_own_table() takes: a run's code, up to
 * SEQLZ_OWN_CODE_BITS, and the k - 1 bits below the top of a run of k bits.
 * The run symbols of seqlz_format.h give k <= 9, so those are at most 8.
 */
#define OWN_STEP_MAX (SEQLZ_OWN_CODE_BITS + 8U)
static_assert((OWN_QUAD_NONE + 1U) * 256U <= SEQLZ_SCRATCH,
	      "read_own_table(): the buckets end before the table");

/*
 * A block's own literal table, see SEQLZ_LIT_OWN: reads it from p and writes
 * its decode table to lt, 1 << SEQLZ_LIT_BITS entries as those of the fixed
 * tables. Returns where the table ends, or NULL if it is not valid: codes that
 * overfill the code space, more than 256 bytes, bits that are not zero after
 * its last symbol, or fewer bytes than it needs.
 *
 * The bytes go into scratch, one row of 256 bytes per code length from 1 to
 * OWN_QUAD_NONE, the last for none, by value. Then the entries are
 * written length by length, which is the order of the canonical codes. Each
 * step decodes up to two lengths with one lookup of own->quad[]; the checks of
 * the bytes wait until the end, nothing reads the table before.
 *
 * The loop ends for any input, also one that runs past the block's end, which
 * reads as zeros: a step with a length adds at least 1 to space, and the loop
 * ends once space reaches 1 << SEQLZ_LIT_BITS; a step with a run alone adds at
 * least 1 to b, and the table is invalid once b passes 256. So it takes at
 * most 1024 + 257 steps, whatever src_len is.
 *
 * Not inlined: in seqlz_decode_literals() its locals made the stack frame
 * larger than the kernel allows with KASAN.
 */
static noinline const u8 *read_own_table(const struct own_table *own,
					 const u8 *p, const u8 *end, u16 *lt,
					 u8 *scratch)
{
	const unsigned int full = 1U << SEQLZ_LIT_BITS;
	const unsigned int len = (unsigned int)(end - p);
	/*
	 * the bytes of each length in its row of scratch. Each byte of a
	 * length adds 1 to b after it, and b only grows, so count[l] <= b,
	 * which is <= 256 when own_fill() runs; the mask keeps only an
	 * invalid table inside its row.
	 */
	unsigned int count[OWN_QUAD_NONE + 1] = { 0 };
	/* bytes taken from p, bits of them left in bits, code space filled */
	unsigned int at = 0, avail = 0, space = 0;
	/* the byte the next length is for */
	unsigned int b = 0;
	unsigned int k, used;
	u64 bits = 0;

	while (space < full) {
		unsigned int top, e, l1, l2, next, two;

		if (avail < OWN_STEP_MAX) {
			/* whole bytes, as many as fit below 64 bits */
			unsigned int n = (63U - avail) >> 3;
			u64 w = at + 8U <= len ?
					get_unaligned_be64(p + at) :
					lit_load_tail(p + min(at, len), end);

			/*
			 * also sets bits below those counted in avail: the next
			 * refill loads the same bytes to the same place again
			 */
			bits |= w >> avail;
			at += n;
			avail += 8U * n;
		}
		top = (unsigned int)(bits >> (64U - SEQLZ_OWN_CODE_BITS));
		e = own->quad[top];
		if (e >> OWN_QUAD_ALONE_AT) {
			/*
			 * a run alone: its code, then nb - 1 bits below its top
			 */
			unsigned int d = own->decode[top];
			unsigned int nb = (d & 0xffU) - SEQLZ_OWN_RUN;

			bits <<= d >> 8;
			b += (1U << (nb - 1U)) +
			     (unsigned int)((bits >> 1) >> (64U - nb));
			bits <<= nb - 1U;
			avail -= (d >> 8) + nb - 1U;
			/* runs move b on, not space: they end the loop here */
			if (b > 256U)
				return NULL;
			continue;
		}
		l1 = e & 15U;
		b += e >> OWN_QUAD_RUN1_AT & OWN_QUAD_RUN_MAX;
		next = space + (full >> l1);
		/* the second length only while the first leaves room */
		two = next < full;
		l2 = two ? e >> 4 & 15U : OWN_QUAD_NONE;
		k = e >> (two ? OWN_QUAD_END2_AT : OWN_QUAD_END1_AT) & 15U;
		bits <<= k;
		avail -= k;
		scratch[l1 * 256U + (count[l1]++ & 255U)] = (u8)b;
		b += 1U + (two ? e >> OWN_QUAD_RUN2_AT & OWN_QUAD_RUN_MAX : 0U);
		scratch[l2 * 256U + (count[l2]++ & 255U)] = (u8)b;
		space = next + (full >> l2);
		b += l2 != OWN_QUAD_NONE;
	}
	used = 8U * at - avail;
	if (space != full || b > 256U || (used + 7U) / 8U > len ||
	    ((used & 7U) && bits >> (64U - (8U - (used & 7U)))))
		return NULL;
	own_fill(lt, scratch, count);
	return p + (used + 7U) / 8U;
}
#endif /* SEQLZ_LEVELS >= 3 */

/*
 * The header of a block's coded literals, see SEQLZ_LIT_HEADER: the width of
 * the stream sizes into *width, the delta into *delta, 0 for none, and the
 * decode table into *lt. Returns where the stream sizes are, or NULL if the
 * header is not valid; *q gets where the streams start.
 */
static __always_inline const u8 *
read_lit_header(const u8 *s, unsigned int src_len, u8 *scratch,
		unsigned int *width, unsigned int *delta, const u16 **lt,
		const u8 **q)
{
	unsigned int deltas = 0;
	unsigned int code;

	/*
	 * byte 2: the literals' code in bits 0 to 3,
	 * width - SEQLZ_SIZE_BITS_MIN in bits 4 to 6, in bit 7 whether they are
	 * deltas; then byte 3 says which delta
	 */
	*width = SEQLZ_SIZE_BITS_MIN;
	if (src_len > 2U) {
		*width += (s[2] >> SEQLZ_LIT_WIDTH_AT) &
			  (SEQLZ_SIZE_BITS_MAX - SEQLZ_SIZE_BITS_MIN);
		deltas = s[2] >> SEQLZ_LIT_DELTA_AT;
	}
	if (src_len < SEQLZ_LIT_HEADER(*width) + deltas)
		return NULL;
	code = s[2] & SEQLZ_LIT_CODE_MASK;
#if SEQLZ_LEVELS >= 3
	if (code > SEQLZ_LIT_OWN)
		return NULL;
	/* the delta, SEQLZ_DELTA_4 to SEQLZ_DELTA_LAST, in byte 3 */
	*delta = deltas ? s[SEQLZ_LIT_HEADER(0)] : 0U;
	if (deltas && *delta - 1U >= SEQLZ_DELTA_LAST)
		return NULL;
#else
	/* below level 3 a block has neither a table of its own nor deltas */
	if (code >= SEQLZ_LIT_SETS || deltas)
		return NULL;
	*delta = 0;
#endif
	*q = s + SEQLZ_LIT_HEADER(*width) + deltas;
#if SEQLZ_LEVELS >= 3
	if (code == SEQLZ_LIT_OWN) {
		/*
		 * The table goes behind the literals' buffer, which
		 * read_own_table() uses for its work. Not in the block, which
		 * would save the memory: that can be a page others write to,
		 * see seqlz_decompress(), and the loops below trust the table's
		 * code lengths.
		 */
		u16 *own = (u16 *)(scratch + SEQLZ_SCRATCH);

		/*
		 * The tables read_own_table() looks each step up in, as the
		 * fixed tables below: each step waits for the lookup before,
		 * so their cache misses would come one after the other.
		 */
		seqlz_prefetch_lines(seqlz_tables.own.quad,
				     sizeof(seqlz_tables.own.quad));
		seqlz_prefetch_lines(seqlz_tables.own.decode,
				     sizeof(seqlz_tables.own.decode));
		*q = read_own_table(&seqlz_tables.own, *q, s + src_len, own,
				    scratch);
		if (!*q)
			return NULL;
		*lt = own;
		return s + SEQLZ_LIT_HEADER(0) + deltas;
	}
#endif
	*lt = seqlz_tables.lit[code & (SEQLZ_LIT_SETS - 1U)].decode;
	seqlz_prefetch_lines(*lt, sizeof(seqlz_tables.lit[0].decode));
	return s + SEQLZ_LIT_HEADER(0) + deltas;
}

/*
 * Decodes the coded literals of a block into scratch, see SEQLZ_LIT_HEADER for
 * the layout, and their delta into *delta, 0 for none. Returns where the
 * sequences' bitstream starts, or NULL if the block is not valid. Not inlined:
 * in the loop over the sequences its registers would slow blocks with raw
 * literals too.
 */
noinline const u8 *seqlz_decode_literals(const u8 *s, unsigned int src_len,
					 unsigned int n_lit, u8 *scratch,
					 unsigned int *delta)
{
	const u8 *const end = s + src_len;
	/* the last position with room for a refill; s: none has it */
	const u8 *const last =
		s + (src_len > LIT_REFILL_ROOM ? src_len - LIT_REFILL_ROOM : 0);
	const u8 *ip[SEQLZ_LIT_STREAMS];
	const u8 *start[SEQLZ_LIT_STREAMS];
	unsigned int sz[SEQLZ_LIT_STREAMS];
	u64 b[SEQLZ_LIT_STREAMS];
	unsigned int i, k, j, rounds, steps, r;
	unsigned int width;
	const u8 *q, *sizes, *p;
	/* the sequences' tables, prefetched up to tab */
	const u8 *tab = (const u8 *)&seqlz_tables.decode;
	const u8 *const tab_end = tab + sizeof(seqlz_tables.decode);
	const u16 *lt;

	/*
	 * The caller has checked n_lit already. Checked here too, so that the
	 * compiler knows its bound in the loops below.
	 */
	if (n_lit > SEQLZ_BLOCK_SIZE)
		return NULL;
	sizes = read_lit_header(s, src_len, scratch, &width, delta, &lt, &q);
	if (!sizes)
		return NULL;
	/* before any pointer to a stream is made: all of them are in the block */
	if (lit_stream_sizes(sizes, width, sz) > (size_t)(end - q))
		return NULL;
	for (i = 0; i < SEQLZ_LIT_STREAMS; i++) {
		start[i] = q;
		ip[i] = q;
		b[i] = 1;
		q += sz[i];
	}
	/*
	 * Full rounds of SEQLZ_LIT_ROUNDS literals per stream, all 8 streams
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
			for (j = 0; j < SEQLZ_LIT_ROUNDS; j++) {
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
	 * The rest, usually less than one round: up to SEQLZ_LIT_ROUNDS
	 * steps of all 8 streams, then one more step for the r streams that
	 * have a literal left. The others decode a literal in that step too,
	 * but with a mask of 0 they do not move on, so that each stream
	 * ends right after its own codes; what they decode lands after
	 * the literals, in the 16 bytes the scratch has there. All
	 * streams take the same steps, so that no loop ends after a
	 * different number of literals on every block.
	 */
	do {
		steps = min((n_lit - k) / SEQLZ_LIT_STREAMS, SEQLZ_LIT_ROUNDS);
		for (i = 0; i < SEQLZ_LIT_STREAMS; i++)
			b[i] = lit_refill(&ip[i], b[i], last, end);
		for (j = 0; j < steps; j++, k += SEQLZ_LIT_STREAMS)
			for (i = 0; i < SEQLZ_LIT_STREAMS; i++)
				b[i] = lit_decode(&scratch[k + i], b[i], lt,
						  63U);
	} while (steps == SEQLZ_LIT_ROUNDS);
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
#endif /* SEQLZ_LEVELS >= 2 */
