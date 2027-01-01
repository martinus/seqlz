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
 * A block is written in one pass, as the matcher finds its sequences, into the
 * SEQLZ_COMPRESS_BOUND bytes of dst:
 *
 * - the literals at the front, after the u16 of the header
 * - the bytes that the literals' deltas are to, ENC_REF_AT behind them
 * - the bitstream at the back. It grows down toward the others: how many
 *   literals there are is known only at the end.
 *
 * encoder_finish() codes the literals, and copies the bitstream, the right way
 * round, to right after them.
 */
struct seqlz_encoder {
	u64 acc; /* the bits not yet written, the newest in the low bits */
	unsigned long cnt; /* how many bits of acc count */
	u8 *p; /* the next byte of the bitstream goes right below p */
	u8 *lit; /* where the next literal goes */
	const u8 *src_end; /* the end of the block that is compressed */
	unsigned int last; /* the offset of the sequence before, class 0 */
};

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
					  unsigned int v)
{
	unsigned int n_extra,
		s = seqlz_len_symbol(v, &n_extra) & (ENC_LEN_SYMBOLS - 1U);

	enc_put_code(e, seqlz_tables.enc.value[s], v, n_extra);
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

/*
 * The bytes that the literals' deltas are to, see seqlz_delta_dist(), go this
 * far behind the literals in dst. More than ENC_REF_MAX literals go over them:
 * encoder_finish() then makes all of the block's bytes literals.
 */
#define ENC_REF_AT (SEQLZ_BLOCK_SIZE - 256U)
#define ENC_REF_MAX (ENC_REF_AT - 16U)
/*
 * All of it fits without a check. A token and its offset have at most
 * SEQLZ_SEQ_BITS, 31, fewer than the 4 bytes of the shortest match, and a long
 * match has more bytes than the bits of its length value. Only the length value
 * of SEQLZ_LL_CAP or more literals can make a sequence's bits more than its
 * match: by at most 7 in 19 bytes of the block, or 7 and 4 extra bits in 35,
 * and so on. So the literals and the bitstream have at most ENC_EXCESS bytes
 * more than the block. 16 bytes more are for the copies, which write up to 16
 * bytes past the literals, and the flushes, which write up to 15 bytes below
 * the bitstream.
 */
#define ENC_EXCESS (SEQLZ_BLOCK_SIZE / 19U * 7U / 8U + 1U)
static_assert(SEQLZ_SEQ_BITS < 8U * SEQLZ_MIN_MATCH && SEQLZ_LL_CAP == 15U &&
		      SEQLZ_MAX_BITS <= 8U,
	      "ENC_EXCESS counts with these");
static_assert(SEQLZ_HEADER + ENC_REF_AT + SEQLZ_BLOCK_SIZE + ENC_EXCESS + 32U <=
		      SEQLZ_COMPRESS_BOUND,
	      "the bytes at ENC_REF_AT stay below the bitstream");

/*
 * Writes one sequence: its literals from in, the bytes that their deltas are
 * to, then its token, offset and length values. ml is 0 for the last sequence,
 * which has only its literals.
 */
static __always_inline void encode_seq(struct seqlz_encoder *e, const u8 *in,
				       unsigned int ll, unsigned int ml,
				       unsigned int off)
{
	const u8 *ref = in - seqlz_delta_dist(e->last);
	unsigned int k = 0, tlen, raw_bits, cls, class_bits;
	u32 code;

	/*
	 * The literals, 16 bytes at a time as long as the input has 16 bytes
	 * more; dst has room for what goes past ll. Few sequences have more
	 * than 16, one branch for the others. Where the first literals are
	 * coded as they are, see SEQLZ_DELTA_FROM, their deltas are to 0.
	 */
	if (e->src_end - in >= 16) {
		__builtin_memcpy(e->lit, in, 16);
		if (e->src_end - in <= SEQLZ_BLOCK_SIZE - SEQLZ_DELTA_FROM)
			__builtin_memcpy(e->lit + ENC_REF_AT, ref, 16);
		else
			memset(e->lit + ENC_REF_AT, 0, 16);
		k = 16;
	}
	if (k < ll) {
		for (; k < ll && (unsigned int)(e->src_end - in) >= k + 16U;
		     k += 16) {
			__builtin_memcpy(e->lit + k, in + k, 16);
			__builtin_memcpy(e->lit + ENC_REF_AT + k, ref + k, 16);
		}
		for (; k < ll; k++) {
			e->lit[k] = in[k];
			e->lit[ENC_REF_AT + k] = ref[k];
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
		put_len_value(e, ll - SEQLZ_LL_CAP);
		enc_flush(e);
	}
	if (ml - SEQLZ_MIN_MATCH >= SEQLZ_ML_CAP)
		put_len_value(e, ml - SEQLZ_MIN_MATCH - SEQLZ_ML_CAP);
	enc_flush(e);
	e->last = off;
}

static __always_inline void encoder_init(struct seqlz_encoder *e, const u8 *src,
					 u8 *dst)
{
	*e = (struct seqlz_encoder){ .p = dst + SEQLZ_COMPRESS_BOUND,
				     .lit = dst + SEQLZ_HEADER,
				     .src_end = src + SEQLZ_BLOCK_SIZE,
				     .last = 1 };
}

/*
 * Copies the bitstream from the back of dst to out, the right way round, and
 * returns its end.
 */
static __always_inline u8 *put_bitstream(const struct seqlz_encoder *e, u8 *dst,
					 u8 *out)
{
	const u8 *const end = dst + SEQLZ_COMPRESS_BOUND;
	/*
	 * Every sequence ends with enc_flush(), which already wrote the bits
	 * left over on top of the byte below p, zeros below them: that byte is
	 * the bitstream's last.
	 */
	const unsigned int bytes = (unsigned int)(end - e->p) + (e->cnt > 0);
	unsigned int k;

	/*
	 * Byte k of the bitstream is at end - 1 - k. 8 bytes at a time, also
	 * past its last byte. No byte is overwritten before it is read: a
	 * sequence's bits, twice, and its literals, coded with the longest
	 * code, have fewer bytes than twice what the sequence covers of the
	 * block, by 1/16 of it or more.
	 */
	for (k = 0; k < bytes; k += 8)
		put_unaligned_be64(get_unaligned_le64(end - 8 - k), out + k);
	return out + bytes;
}

/*
 * Codes the literals of the block src, whose sequences the encoder wrote to
 * dst, and puts the bitstream behind them. Returns the length of the compressed
 * block.
 */
static __always_inline unsigned int
encoder_finish(struct seqlz_encoder *e, const u8 *src, u8 *dst, u8 *slots)
{
	const unsigned int n = (unsigned int)(e->lit - (dst + SEQLZ_HEADER));
	u8 *out;

	if (n <= ENC_REF_MAX) {
		out = seqlz_code_literals(dst, dst + SEQLZ_HEADER,
					  dst + SEQLZ_HEADER + ENC_REF_AT, n,
					  slots);
		out = put_bitstream(e, dst, out);
	} else {
		/*
		 * All of the block as literals, without a sequence that has a
		 * match: such a block is rare, and its matches save little.
		 */
		u8 *refs = dst + SEQLZ_BLOCK_SIZE;

		memset(refs, 0, SEQLZ_DELTA_PLAIN);
		memcpy(refs + SEQLZ_DELTA_PLAIN, src + SEQLZ_DELTA_PLAIN - 8,
		       SEQLZ_BLOCK_SIZE - SEQLZ_DELTA_PLAIN);
		out = seqlz_code_literals(dst, src, refs, SEQLZ_BLOCK_SIZE,
					  slots);
	}
	return (unsigned int)(out - dst);
}

#endif
