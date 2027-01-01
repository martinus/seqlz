// SPDX-License-Identifier: GPL-2.0-only OR MIT
/*
 * The codes and decode tables, built from the code lengths:
 * seqlz_tables_build(). A program for the build host prints them as C, see
 * tools/gen-tables/, and every build of seqlz compiles that.
 */
#include <linux/errno.h>
#include <linux/string.h>

#include "seqlz.h"

/*
 * The decode entry of length value symbol s, see seqlz_tables.h.
 * build_values() adds the code's length.
 */
static u16 length_entry(unsigned int s)
{
	if (s < SEQLZ_LEN_DIRECT)
		return (u16)(s << 8);
	return (u16)(1U << 8 | (s - SEQLZ_LEN_LOG_BASE) << 4);
}

/* the arrays indexed by a code's length, 0 to 15 */
#define CODE_LENGTHS 16U
static_assert(SEQLZ_TOKEN_BITS < CODE_LENGTHS, "a token's code length");
static_assert(SEQLZ_VALUE_BITS < CODE_LENGTHS, "a length value's code length");
static_assert(SEQLZ_LIT_BITS < CODE_LENGTHS, "a literal's code length");

/*
 * Canonical Huffman codes follow from the code lengths alone: the codes of one
 * length are consecutive numbers, in the order of the symbols, and each length
 * goes on where the one before ended, one bit longer. This puts the first code
 * of each length into next[], for n symbols whose codes are no longer than
 * bits; a length of 0 is a symbol without a code.
 *
 * The codes must fill the decode table exactly. Then every bit pattern starts a
 * code, and the decoder never has to check for one that does not. Huffman codes
 * always do. -EINVAL if a code is too long, or the codes do not fill the table
 * exactly: too many of them, gaps, or none at all.
 */
static int first_codes(const u8 *len, unsigned int n, unsigned int bits,
		       unsigned int next[CODE_LENGTHS])
{
	unsigned int of_len[CODE_LENGTHS] = { 0 }, s, l, k = 0, c = 0;

	for (s = 0; s < n; s++) {
		if (len[s] > bits)
			return -EINVAL;
		of_len[len[s]]++;
	}
	for (l = 1; l <= bits; l++)
		k += of_len[l] << (bits - l);
	if (k != (1U << bits))
		return -EINVAL;
	of_len[0] = 0;
	for (l = 1; l <= bits; l++) {
		c = (c + of_len[l - 1]) << 1;
		next[l] = c;
	}
	return 0;
}

/*
 * The token's codes for the encoder, and its decode table. A code of l bits is
 * the top l bits of the index, so its entries are one range of indices, all
 * with the same token_entry().
 */
static int build_token(const u8 *len, u32 *enc, u32 *decode)
{
	unsigned int next[CODE_LENGTHS], s, k, esc, esc_len;

	if (first_codes(len, SEQLZ_TOKEN_SYMBOLS + 1, SEQLZ_TOKEN_BITS, next))
		return -EINVAL;
	for (s = 0; s <= SEQLZ_TOKEN_SYMBOLS; s++) {
		unsigned int l = len[s], c;

		if (l == 0)
			continue;
		c = next[l]++;
		enc[s] = c | l << ENC_LEN_AT;
		for (k = c << (SEQLZ_TOKEN_BITS - l);
		     k < (c + 1U) << (SEQLZ_TOKEN_BITS - l); k++)
			decode[k] = token_entry(s, l);
	}
	/* a token without a code: the escape's code, then the token */
	esc_len = len[SEQLZ_ESCAPE] + SEQLZ_ESCAPE_BITS;
	esc = enc[SEQLZ_ESCAPE] & ENC_CODE_MASK;
	for (s = 0; s < SEQLZ_TOKEN_SYMBOLS; s++)
		if (len[s] == 0)
			enc[s] = (esc << SEQLZ_ESCAPE_BITS | s) |
				 esc_len << ENC_LEN_AT;
	return 0;
}

/* the same for the length values, with length_entry() */
static int build_values(const u8 *len, u32 *enc, u16 *decode)
{
	unsigned int next[CODE_LENGTHS], s, k;

	if (first_codes(len, SEQLZ_LEN_SYMBOLS, SEQLZ_VALUE_BITS, next))
		return -EINVAL;
	for (s = 0; s < SEQLZ_LEN_SYMBOLS; s++) {
		unsigned int l = len[s], c;

		if (l == 0)
			continue;
		c = next[l]++;
		enc[s] = c | l << ENC_LEN_AT;
		for (k = c << (SEQLZ_VALUE_BITS - l);
		     k < (c + 1U) << (SEQLZ_VALUE_BITS - l); k++)
			decode[k] = (u16)(length_entry(s) | l);
	}
	return 0;
}

/*
 * The same for a literal table. The literals' streams are read most significant
 * bit first, as the sequences' bitstream, so the codes are not bit-reversed.
 */
static int build_lit(const u8 *len, struct lit_table *t)
{
	unsigned int next[CODE_LENGTHS], s, k;

	if (first_codes(len, 256, SEQLZ_LIT_BITS, next))
		return -EINVAL;
	for (s = 0; s < 256; s++) {
		unsigned int l = len[s], c;

		if (l == 0)
			continue;
		c = next[l]++;
		t->enc[s] = l | c << 8;
		for (k = c << (SEQLZ_LIT_BITS - l);
		     k < (c + 1U) << (SEQLZ_LIT_BITS - l); k++)
			t->decode[k] = (u16)(l | s << 8);
	}
	return 0;
}

/* the literal tables, and each byte's code length in all of them, see lit_cost */
static int build_lit_sets(const u8 (*len)[256], struct seqlz_tables *t)
{
	unsigned int k;

	for (k = 0; k < SEQLZ_LIT_SETS; k++)
		if (build_lit(len[k], &t->lit[k]))
			return -EINVAL;
	for (k = 0; k < 256U * SEQLZ_LIT_SETS; k++)
		t->lit_cost[k % 256] |= (u64)len[k / 256][k % 256]
					<< (8U * (k / 256));
	return 0;
}

/*
 * Whether the encoder can write every block: the escape, every length value and
 * every literal has a code
 */
static bool has_all_symbols(const struct seqlz_lengths *lengths)
{
	unsigned int k, all = 1;

	all &= lengths->token[SEQLZ_ESCAPE] != 0;
	/* and the escape's fits, see SEQLZ_MAX_ESCAPE_LEN */
	all &= lengths->token[SEQLZ_ESCAPE] <= SEQLZ_MAX_ESCAPE_LEN;
	for (k = 0; k < SEQLZ_LEN_SYMBOLS; k++)
		all &= lengths->value[k] != 0;
	for (k = 0; k < 256 * SEQLZ_LIT_SETS; k++)
		all &= lengths->lit[k / 256][k % 256] != 0;
	return all;
}

/*
 * The codes and decode tables of lengths in t; -EINVAL if one of them is not a
 * complete prefix code, or if a symbol the encoder may have to write has no code
 */
int seqlz_tables_build(struct seqlz_tables *t,
		       const struct seqlz_lengths *lengths)
{
	/*
	 * zero, so that symbols without a code have code 0, and so have the
	 * entries of the encoder's tables behind the last symbol
	 */
	memset(t, 0, sizeof(*t));
	if (build_token(lengths->token, t->enc.token, t->decode.token) ||
	    build_values(lengths->value, t->enc.value, t->decode.value) ||
	    !has_all_symbols(lengths))
		return -EINVAL;
	return build_lit_sets(lengths->lit, t);
}
