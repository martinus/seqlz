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
 * Canonical Huffman codes follow from the code lengths alone: shorter codes
 * first, those of one length in the order of their symbols, and each code is
 * the next number, with zeros appended where the length grows. A decode table
 * is indexed by the next bits of the bitstream, and a code of l bits has all
 * entries that start with it, so in that order the codes fill the table from
 * its first entry to its last. This sets symbol[k] to the symbol of entry k,
 * for n symbols whose codes are no longer than bits; a length of 0 is a symbol
 * without a code.
 *
 * The codes must fill the table exactly. Then every bit pattern starts a code,
 * and the decoder never has to check for one that does not. Huffman codes
 * always do. -EINVAL if a code is too long, or the codes do not fill the table
 * exactly: too many of them, gaps, or none at all.
 */
static int canonical_codes(const u8 *len, unsigned int n, unsigned int bits,
			   u16 *symbol)
{
	unsigned int s, l, k = 0;

	for (s = 0; s < n; s++)
		if (len[s] > bits)
			return -EINVAL;
	for (l = 1; l <= bits; l++)
		for (s = 0; s < n; s++) {
			unsigned int end = k + (1U << (bits - l));

			if (len[s] != l)
				continue;
			if (end > 1U << bits)
				return -EINVAL;
			while (k < end)
				symbol[k++] = (u16)s;
		}
	return k == 1U << bits ? 0 : -EINVAL;
}

/* the token's codes for the encoder, and its decode table */
static int build_token(const u8 *len, u32 *enc, u32 *decode)
{
	u16 symbol[1U << SEQLZ_TOKEN_BITS];
	unsigned int s, k, esc, esc_len;

	if (canonical_codes(len, SEQLZ_TOKEN_SYMBOLS + 1, SEQLZ_TOKEN_BITS,
			    symbol))
		return -EINVAL;
	for (k = 0; k < 1U << SEQLZ_TOKEN_BITS; k++) {
		unsigned int l;

		s = symbol[k];
		l = len[s];
		enc[s] = k >> (SEQLZ_TOKEN_BITS - l) | l << ENC_LEN_AT;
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

/* the same for the length values, see seqlz_tables.h for an entry's fields */
static int build_values(const u8 *len, u32 *enc, u16 *decode)
{
	u16 symbol[1U << SEQLZ_VALUE_BITS];
	unsigned int k;

	if (canonical_codes(len, SEQLZ_LEN_SYMBOLS, SEQLZ_VALUE_BITS, symbol))
		return -EINVAL;
	for (k = 0; k < 1U << SEQLZ_VALUE_BITS; k++) {
		unsigned int s = symbol[k], l = len[s], base = s, extra = 0;

		if (s >= SEQLZ_LEN_DIRECT) {
			base = 1;
			extra = s - SEQLZ_LEN_LOG_BASE;
		}
		enc[s] = k >> (SEQLZ_VALUE_BITS - l) | l << ENC_LEN_AT;
		decode[k] = (u16)(l | extra << 4 | base << 8);
	}
	return 0;
}

/*
 * The same for a literal table. The literals' streams are read most significant
 * bit first, as the sequences' bitstream, so the codes are not bit-reversed.
 */
static int build_lit(const u8 *len, struct lit_table *t)
{
	u16 symbol[1U << SEQLZ_LIT_BITS];
	unsigned int k;

	if (canonical_codes(len, 256, SEQLZ_LIT_BITS, symbol))
		return -EINVAL;
	for (k = 0; k < 1U << SEQLZ_LIT_BITS; k++) {
		unsigned int s = symbol[k], l = len[s];

		t->enc[s] = (u16)(l | k >> (SEQLZ_LIT_BITS - l) << LIT_CODE_AT);
		t->decode[k] = (u16)(l | s << 8);
	}
	return 0;
}

/* the literal tables, and each byte's code length in them, see lit_cost */
static int build_lit_sets(const u8 (*len)[256], struct seqlz_tables *t)
{
	unsigned int k, s;

	for (k = 0; k < SEQLZ_LIT_SETS; k++)
		if (build_lit(len[k], &t->lit[k]))
			return -EINVAL;
	for (k = 0; k < SEQLZ_LIT_SETS; k++)
		for (s = 0; s < 256; s++)
			t->lit_cost[s] |= (u64)len[k][s] << (8U * k);
	return 0;
}

/*
 * Whether the encoder can write every block: the escape, every length value and
 * every literal has a code
 */
static bool has_all_symbols(const struct seqlz_lengths *lengths)
{
	unsigned int k, s, all = 1;

	all &= lengths->token[SEQLZ_ESCAPE] != 0;
	/* and the escape's fits, see SEQLZ_MAX_ESCAPE_LEN */
	all &= lengths->token[SEQLZ_ESCAPE] <= SEQLZ_MAX_ESCAPE_LEN;
	for (k = 0; k < SEQLZ_LEN_SYMBOLS; k++)
		all &= lengths->value[k] != 0;
	for (k = 0; k < SEQLZ_LIT_SETS; k++)
		for (s = 0; s < 256; s++)
			all &= lengths->lit[k][s] != 0;
	return all;
}

/*
 * The codes and decode tables of lengths in t; -EINVAL if one of them is not a
 * complete prefix code, or if a symbol the encoder may have to write has no
 * code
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
