/* SPDX-License-Identifier: GPL-2.0-only OR MIT */
#ifndef SEQLZ_ENCODER_H
#define SEQLZ_ENCODER_H

/*
 * The encoder of seqlz_compress.c, also used by the tests' seqlz_encode(). All
 * of it is static, so that it ends up inside the loops of seqlz_compress.c.
 */

#include <linux/build_bug.h>
#include <linux/string.h>
#include <linux/unaligned.h>

#include "seqlz_internal.h"

/*
 * A block is written in one pass, as the matcher finds its sequences. The
 * literals go to the front of dst, after the u16 of the header. The bitstream
 * goes to the back of dst and grows down toward the literals: how many literals
 * there are is known only at the end. encoder_finish() copies the bitstream,
 * the right way round, to right after the literals. Whether the block fits,
 * encoder_failed() says before that.
 */
struct seqlz_encoder {
	u64 acc; /* the bits not yet written, the newest in the low bits */
	unsigned long cnt; /* how many bits of acc count */
	u8 *p; /* the next byte of the bitstream goes right below p */
	u8 *lit; /* where the next literal goes */
	const u8 *src_end; /* copies of 16 literals may read up to here */
	unsigned int last; /* the offset of the sequence before, class 0 */
};

/*
 * The room a sequence needs below its literals, so that its copies and flushes
 * do not reach what is written already. Its copies write up to 16 bytes past
 * its literals. Its flushes write at most 15 bytes below where the bitstream
 * was: the first moves it down by at most 7 bytes (at most 58 bits, see the
 * accumulator below), the second writes 8 bytes below that. 16 + 15 bytes fit
 * into ENC_ROOM. Before each sequence, encode_seq() checks that its literals
 * and ENC_ROOM bytes more are free between the literals and the bitstream,
 * except with deltas: those are only written in two blocks of dst, which are
 * always room enough, see ENC_BITSTREAM_MAX. A block that does not fit stops
 * writing there, see encoder_failed().
 */
#define ENC_ROOM 32U

/*
 * Bits are collected in a 64-bit accumulator, and enc_flush() writes it 8 bytes
 * at a time: the whole bytes move the write position down, and the at most 7
 * bits left over are written again with the next ones. So a sequence's token,
 * offset and match length value fit into it: 7 + 31 + 20 = 58 bits. Only a
 * literal length value, 20 bits more, needs a flush of its own.
 */
/* the most bits of a length value: its code and the bits below its top bit */
#define ENC_VALUE_BITS (SEQLZ_MAX_BITS + SEQLZ_BLOCK_BITS)
static_assert(7U + SEQLZ_SEQ_BITS + ENC_VALUE_BITS < 64U,
	      "a token, its offset and a length value fit the accumulator");
static_assert(16U + (7U + SEQLZ_SEQ_BITS + ENC_VALUE_BITS) / 8U + 8U <=
		      ENC_ROOM,
	      "a sequence's copies and flushes fit into ENC_ROOM");

/*
 * The bitstream of a block of 4 KiB has at most ENC_BITSTREAM_MAX bytes. A
 * sequence with a match covers at least 4 bytes of the block, and its token
 * and offset take at most SEQLZ_SEQ_BITS, 31 bits, also with an escaped token.
 * One with length values covers 19 bytes or more, for ll >= 15 or ml >= 35,
 * and 4 * 31 bits are more than its token, offset and two length values take.
 * The last sequence has no bits. So a block never fails with
 * two pages of dst: its literals and bitstream leave more than ENC_ROOM bytes.
 */
/* the largest bitstream: SEQLZ_SEQ_BITS for every 4 bytes of the block */
#define ENC_BITSTREAM_MAX ((SEQLZ_BLOCK_SIZE / 4U * SEQLZ_SEQ_BITS + 7U) / 8U)
static_assert(SEQLZ_HEADER + SEQLZ_BLOCK_SIZE + ENC_BITSTREAM_MAX + ENC_ROOM <=
		      SEQLZ_COMPRESS_BOUND,
	      "two blocks are always room enough");

/*
 * SEQLZ_OFF_SHIFT(), but 15 for class 0: an offset is below 1 << 15, so its
 * shifted bits are 0 there, as class 0 sends none, without a test of the class
 */
#define ENC_SHIFT(cls) (((SEQLZ_SHIFT_NIBBLES | 15U) >> (4U * (cls))) & 15U)
static_assert(SEQLZ_BLOCK_SIZE <= 1U << 15 && SEQLZ_OFF_SHIFT(0) == 0U,
	      "class 0's offset shifted by 15 is 0");

/*
 * appends the n bits of v, which has no higher bits set. The caller keeps
 * n < 64 - cnt; the mask only shows the compiler that the shift is below 64.
 */
static __always_inline void enc_put(struct seqlz_encoder *e, u64 v,
				    unsigned int n)
{
	e->acc = e->acc << (n & 63U) | v;
	e->cnt += n;
}

/*
 * appends a code from an enc[] entry, code | length << 16, and after it the
 * n_extra low bits of extra
 */
static __always_inline void enc_put_code(struct seqlz_encoder *e, u32 entry,
					 unsigned int extra,
					 unsigned int n_extra)
{
	unsigned int len = entry >> 16 & 15U;

	n_extra &= 31U;
	enc_put(e,
		(u64)(entry & 0xffffU) << n_extra |
			(extra & ((1U << n_extra) - 1U)),
		len + n_extra);
}

/*
 * Writes the whole bytes of the accumulator below p, the first bit as the top
 * bit of the byte right below p. The shift puts the cnt bits that count on top
 * (older bits fall out), and a little endian store puts the top byte last, at
 * p - 1. A last byte that is not full is written again by the next flush.
 */
static __always_inline void enc_flush(struct seqlz_encoder *e)
{
	put_unaligned_le64(e->acc << ((64U - e->cnt) & 63U), e->p - 8);
	e->p -= e->cnt >> 3;
	e->cnt &= 7U;
}

/* a length value: its symbol's code and its extra bits */
static __always_inline void put_len_value(struct seqlz_encoder *e,
					  const u32 *enc, unsigned int v)
{
	unsigned int n_extra,
		s = seqlz_len_symbol(v, &n_extra) & (ENC_LEN_SYMBOLS - 1U);

	enc_put_code(e, enc[s], v, n_extra);
}

/*
 * The code of a token and its length. For a token without a code, the table has
 * the escape's code followed by the token in SEQLZ_ESCAPE_BITS bits.
 */
static __always_inline u32 token_code(unsigned int tok, unsigned int *len)
{
	u32 te = seqlz_tables.enc.token[tok];

	*len = te >> TOK_ENC_LEN_AT;
	return te & TOK_ENC_CODE_MASK;
}

/*
 * An offset class's SEQLZ_RAW_BITS() | ENC_SHIFT() << 8, both in one load. 8
 * entries for the 6 classes, for the mask of the index.
 */
#define ENC_CLASS(cls) (SEQLZ_RAW_BITS(cls) | ENC_SHIFT(cls) << 8)
static const u16 enc_class[8] = { ENC_CLASS(0), ENC_CLASS(1), ENC_CLASS(2),
				  ENC_CLASS(3), ENC_CLASS(4), ENC_CLASS(5) };

#if SEQLZ_LEVELS >= 2
/*
 * The bytes that the literals' deltas are to, see seqlz_delta_dist(), go this
 * far behind the literals in dst. More than ENC_REF_MAX literals go over them,
 * see seqlz_code_page() for what such a block gets instead.
 */
#define ENC_REF_AT (SEQLZ_BLOCK_SIZE - 256U)
#define ENC_REF_MAX (ENC_REF_AT - 16U)
/*
 * They stay below the bitstream without a check. A token and its offset have at
 * most SEQLZ_SEQ_BITS, fewer than the 4 bytes of the shortest match, and a long
 * match has more bytes than the bits of its length value. Only the length value
 * of SEQLZ_LL_CAP or more literals can make a sequence's bits more than its
 * match: by at most 7 in 19 bytes of the block, or 7 and 4 extra bits in 35,
 * and so on. So the literals and the bitstream have at most ENC_EXCESS bytes
 * more than the block.
 */
#define ENC_EXCESS (SEQLZ_BLOCK_SIZE / 19U * 7U / 8U + 1U)
static_assert(SEQLZ_SEQ_BITS < 8U * SEQLZ_MIN_MATCH && SEQLZ_LL_CAP == 15U &&
		      SEQLZ_MAX_BITS <= 8U,
	      "ENC_EXCESS counts with these");
static_assert(SEQLZ_HEADER + ENC_REF_AT + SEQLZ_BLOCK_SIZE + ENC_EXCESS + 16U <=
		      SEQLZ_COMPRESS_BOUND,
	      "the references stay below the bitstream");
#endif

/*
 * Writes one sequence: its literals from in, then its token, offset and length
 * values. ml is 0 for the last sequence, which has only its literals. With
 * with_deltas, the bytes that the deltas of its literals are to, too. Level 1
 * passes a constant false.
 */
static __always_inline void encode_seq(struct seqlz_encoder *e, const u8 *in,
				       unsigned int ll, unsigned int ml,
				       unsigned int off, bool with_deltas)
{
	unsigned int k = 0, tlen, raw_bits, cls, class_bits;
	u32 code;
#if SEQLZ_LEVELS >= 2
	const u8 *ref = with_deltas ? in - seqlz_delta_dist(e->last) : NULL;
#endif

	/*
	 * The block does not fit: no more writes. With p at lit, every later
	 * sequence ends here too, and encoder_failed() sees it. Never with
	 * deltas, see ENC_ROOM.
	 */
	if (!with_deltas && (unsigned long)(e->p - e->lit) < ll + ENC_ROOM) {
		e->p = e->lit;
		return;
	}
	/*
	 * The literals, 16 bytes at a time as long as the input has 16 bytes
	 * more; dst has room for what goes past ll. Few sequences have more
	 * than 16, one branch for the others.
	 */
	if (e->src_end - in >= 16) {
		__builtin_memcpy(e->lit, in, 16);
#if SEQLZ_LEVELS >= 2
		if (with_deltas) {
			if (e->src_end - in <=
			    SEQLZ_BLOCK_SIZE - SEQLZ_DELTA_FROM)
				__builtin_memcpy(e->lit + ENC_REF_AT, ref, 16);
			else
				memset(e->lit + ENC_REF_AT, 0, 16);
		}
#endif
		k = 16;
	}
	if (k < ll) {
		for (; k < ll && (unsigned int)(e->src_end - in) >= k + 16U;
		     k += 16) {
			__builtin_memcpy(e->lit + k, in + k, 16);
#if SEQLZ_LEVELS >= 2
			if (with_deltas)
				__builtin_memcpy(e->lit + ENC_REF_AT + k,
						 ref + k, 16);
#endif
		}
		for (; k < ll; k++) {
			e->lit[k] = in[k];
#if SEQLZ_LEVELS >= 2
			if (with_deltas)
				e->lit[ENC_REF_AT + k] = ref[k];
#endif
		}
	}
	e->lit += ll;

	/* The last sequence has no token: its literals fill the block. */
	if (ml == 0)
		return;
	cls = seqlz_off_class(off, e->last);
	class_bits = enc_class[cls & 7U];
	raw_bits = class_bits & 63U;
	code = token_code(seqlz_token(ll, ml, cls), &tlen);
	/*
	 * Token and offset in one put: classes 1 to 5 send off >>
	 * SEQLZ_OFF_SHIFT(cls), below 1 << raw_bits, in raw_bits bits. Class 0
	 * sends none, ENC_SHIFT() shifts its offset to 0.
	 */
	enc_put(e, (u64)code << raw_bits | off >> (class_bits >> 8 & 31U),
		tlen + raw_bits);
	if (ll >= SEQLZ_LL_CAP) {
		put_len_value(e, seqlz_tables.enc.ll, ll - SEQLZ_LL_CAP);
		enc_flush(e);
	}
	if (ml - SEQLZ_MIN_MATCH >= SEQLZ_ML_CAP)
		put_len_value(e, seqlz_tables.enc.ml,
			      ml - SEQLZ_MIN_MATCH - SEQLZ_ML_CAP);
	enc_flush(e);
	e->last = off;
}

static __always_inline void encoder_init(struct seqlz_encoder *e, u8 *d,
					 unsigned int dst_cap,
					 const u8 *src_end)
{
	*e = (struct seqlz_encoder){ .p = d + dst_cap,
				     .lit = d + SEQLZ_HEADER,
				     .src_end = src_end,
				     .last = 1 };
}

/* whether the block did not fit, see encode_seq() */
static __always_inline bool encoder_failed(const struct seqlz_encoder *e)
{
	return e->p == e->lit;
}

/*
 * Copies the bitstream from the back of dst, dst_cap bytes at d, to out, the
 * end of the block's literals, the right way round. Returns the length of the
 * block.
 */
static unsigned int encoder_finish(struct seqlz_encoder *e, u8 *d,
				   unsigned int dst_cap, u8 *out)
{
	u8 *end = d + dst_cap;
	const u8 *in;
	unsigned int k = 0;
	unsigned int bytes;

	/*
	 * Every sequence with a match ends with enc_flush(), which already
	 * wrote the bits left over on top of the byte below p, zeros below
	 * them: that byte is the bitstream's last.
	 */
	if (e->cnt > 0)
		e->p--;
	in = e->p;
	bytes = (unsigned int)(end - in);
	/*
	 * Byte k of the bitstream is at end - 1 - k. 8 bytes at a time while
	 * the copy does not overlap them, else in place: only a block that
	 * nearly fills dst gets there.
	 */
	if ((size_t)(in - out) >= bytes) {
		for (; k + 8U <= bytes; k += 8)
			put_unaligned_be64(get_unaligned_le64(end - 8 - k),
					   out + k);
		for (; k < bytes; k++)
			out[k] = *(end - 1 - k);
	} else {
		u8 *lo = e->p, *hi = end - 1;

		for (; lo < hi; lo++, hi--) {
			u8 b = *lo;

			*lo = *hi;
			*hi = b;
		}
		memmove(out, in, bytes);
	}
	return (unsigned int)(out - d) + bytes;
}

/* writes the u16 of a block with the raw literals up to lit, and returns lit */
static __always_inline u8 *raw_literals(u8 *d, u8 *lit)
{
	put_unaligned_le16((u16)(lit - (d + SEQLZ_HEADER)), d);
	return lit;
}

#if SEQLZ_LEVELS >= 2
/*
 * The raw literals in d up to lit, coded as the level says where that pays.
 * refs has the bytes that their deltas are to, or is NULL. Returns their end.
 */
static noinline u8 *code_literals(u8 *d, u8 *lit, u8 *refs,
				  struct seqlz_state *st, unsigned int level)
{
	const unsigned int n = (unsigned int)(lit - (d + SEQLZ_HEADER));
	u8 *out;

#if SEQLZ_LEVELS >= 3
	if (level >= SEQLZ_LEVEL_OWN)
		out = seqlz_code_own(d, n, refs, st);
	else
#endif
		out = seqlz_code_literals(d, n, refs, st->slots);
	return out ? out : raw_literals(d, lit);
}

/*
 * Codes the literals of the block src, whose encoder wrote the bytes that the
 * deltas are to, and finishes it in d, SEQLZ_COMPRESS_BOUND bytes. Returns its
 * length.
 */
static __always_inline unsigned int encoder_finish_refs(struct seqlz_encoder *e,
							const u8 *src, u8 *d,
							struct seqlz_state *st,
							unsigned int level)
{
	u8 *refs = d + SEQLZ_HEADER + ENC_REF_AT, *out;

	if (e->lit > d + SEQLZ_HEADER + ENC_REF_MAX) {
		out = seqlz_code_page(d, src, st->slots);
		if (out)
			return (unsigned int)(out - d);
		refs = NULL;
	}
	out = code_literals(d, e->lit, refs, st, level);
	return encoder_finish(e, d, SEQLZ_COMPRESS_BOUND, out);
}
#endif

/*
 * Finishes the block in d, dst_cap bytes, without deltas. Returns its length,
 * or 0 if it did not fit.
 */
static __always_inline unsigned int
encoder_finish_block(struct seqlz_encoder *e, u8 *d, unsigned int dst_cap,
		     struct seqlz_state *st, unsigned int level)
{
	u8 *out;

	if (encoder_failed(e))
		return 0;
#if SEQLZ_LEVELS >= 2
	if (level >= SEQLZ_LEVEL_CODED)
		out = code_literals(d, e->lit, NULL, st, level);
	else
#endif
		out = raw_literals(d, e->lit);
	return encoder_finish(e, d, dst_cap, out);
}

#endif
