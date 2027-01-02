/* SPDX-License-Identifier: GPL-2.0-only OR MIT */
#ifndef _LIB_SEQLZ_SEQLZ_TABLES_H
#define _LIB_SEQLZ_SEQLZ_TABLES_H

/* What the compressor, the decompressor and the table builder share */

#include <linux/build_bug.h>

#include "seqlz_format.h"

/*
 * A decode table is indexed by the next bits of the bitstream, as many as the
 * longest code has. A code of l bits fills every entry whose index starts with
 * its bits, so one lookup finds the code, whatever bits come after it.
 *
 * An entry of the length values' table has the code's length in bits 0..3, the
 * number x of extra bits in bits 4..7, and in bits 8..15 the value where x is
 * 0, else 1: the value is then 1 << x plus the extra bits. The token table's
 * entries are described at token_entry().
 *
 * The encoder's shift counts are masked, e.g. with & 63U, and so is its index
 * into the length values' enc[], which has a power of 2 entries for that, so
 * that CONFIG_UBSAN_BOUNDS and CONFIG_UBSAN_SHIFT add no branch: the compiler
 * can prove them in range.
 */
#define ENC_LEN_SYMBOLS 32U
static_assert(SEQLZ_LEN_SYMBOLS <= ENC_LEN_SYMBOLS,
	      "the length values' enc[] is too small");

/*
 * The entry of a token or a length value in the encoder's tables: the code,
 * below 1 << ENC_LEN_AT, and its length above, 5 bits
 */
#define ENC_LEN_AT 24U
#define ENC_CODE_MASK ((1U << ENC_LEN_AT) - 1U)
static_assert(SEQLZ_TOKEN_BITS + SEQLZ_ESCAPE_BITS <= ENC_LEN_AT,
	      "an escaped token's code fits below its length");
static_assert(ENC_LEN_AT + 5U <= 32U, "a token's length fits enc[]'s u32");

static_assert((SEQLZ_TOKEN_BITS + SEQLZ_RAW_BITS(3) <= 31U &&
	       SEQLZ_TOKEN_BITS + SEQLZ_RAW_BITS(5) <= 31U &&
	       SEQLZ_LL_CAP <= 15U && SEQLZ_ML_CAP + SEQLZ_MIN_MATCH <= 63U &&
	       SEQLZ_OFF_SHIFT(1) <= 3U && SEQLZ_OFF_SHIFT(4) <= 3U &&
	       SEQLZ_OFF_SHIFT(5) <= 3U),
	      "token_entry's fields are too narrow");
static_assert(SEQLZ_TOKEN_SYMBOLS <= 1U << SEQLZ_ESCAPE_BITS,
	      "an escaped token has SEQLZ_ESCAPE_BITS bits");
/*
 * The token table's entry for token s with a code of n bits. It holds what the
 * decoder needs, ready to use, so that it never takes the token apart:
 *   bits  0..5:  n. The bitstream shifted left by n has the offset's bits on
 *                top.
 *   bits  6..11: 64 - the offset's bits, mod 64. The bitstream shifted right
 *                by this then is the offset. 0 for class 0, which has none.
 *   bits 12..13: the class's SEQLZ_OFF_SHIFT(), 1 for class 1 and 3 for
 *                classes 4 and 5, whose offset is sent divided by 2 and 8
 *   bits 14..18: n + the offset's bits, how far the bitstream moves on
 *   bits 19..22: ll, at most 15
 *   bits 23..28: ml, at most 35
 *   bit  30:     a length value follows, for ll or ml
 *   bit  31:     the escape; then only bits 14..18 are set, to n
 */
#define TOK_BACK_AT 6
#define TOK_SHIFT_AT 12
#define TOK_DROP_AT 14
#define TOK_LL_AT 19
#define TOK_ML_AT 23
#define TOK_VALUE_AT 30
#define TOK_ESCAPE_AT 31
/* the fields of an entry e, as listed above */
#define TOK_N(e) ((e) & 63U)
#define TOK_BACK(e) (((e) >> TOK_BACK_AT) & 63U)
#define TOK_SHIFT(e) (((e) >> TOK_SHIFT_AT) & 3U)
#define TOK_DROP(e) (((e) >> TOK_DROP_AT) & 31U)
#define TOK_LL(e) (((e) >> TOK_LL_AT) & 15U)
#define TOK_ML(e) (((e) >> TOK_ML_AT) & 63U)

static inline u32 token_entry(unsigned int s, unsigned int n)
{
	unsigned int cls = s >> (SEQLZ_LL_BITS + SEQLZ_ML_BITS);
	unsigned int raw_bits = SEQLZ_RAW_BITS(cls);
	unsigned int drop = n + raw_bits;
	unsigned int ll = s & SEQLZ_LL_CAP;
	unsigned int ml = (s >> SEQLZ_LL_BITS) & SEQLZ_ML_CAP;

	if (s == SEQLZ_ESCAPE)
		return 1U << TOK_ESCAPE_AT | n << TOK_DROP_AT;
	return n | ((64U - raw_bits) & 63U) << TOK_BACK_AT |
	       SEQLZ_OFF_SHIFT(cls) << TOK_SHIFT_AT | drop << TOK_DROP_AT |
	       ll << TOK_LL_AT | (ml + SEQLZ_MIN_MATCH) << TOK_ML_AT |
	       (u32)(ll == SEQLZ_LL_CAP || ml == SEQLZ_ML_CAP) << TOK_VALUE_AT;
}

/*
 * A literal's entry in enc[]: the code above its length, which has more bits
 * than it needs, as lit_put() adds lengths up in them.
 */
#define LIT_CODE_AT 6U
#define LIT_LEN_MASK ((1U << LIT_CODE_AT) - 1U)
static_assert(LIT_CODE_AT + SEQLZ_LIT_BITS <= 16U,
	      "a literal's code and its length fit enc[]'s u16");

struct lit_table {
	u16 decode[1U << SEQLZ_LIT_BITS]; /* code length | byte << 8 */
	u16 enc[256]; /* code length | code << LIT_CODE_AT, see lit_put() */
};

struct seqlz_tables {
	struct {
		u32 token[1U << SEQLZ_TOKEN_BITS]; /* token_entry() */
		u16 value[1U << SEQLZ_VALUE_BITS]; /* see above */
	} decode; /* of the sequences, all of it read at once */
	struct {
		/*
		 * code | length << ENC_LEN_AT, 4 bytes per token, 12 KiB.
		 * A token without a code has the escape's code followed by the
		 * token, so that the encoder needs no branch for it.
		 */
		u32 token[SEQLZ_TOKEN_SYMBOLS + 1];
		u32 value[ENC_LEN_SYMBOLS];
	} enc; /* the same symbols' codes, for the encoder */
	struct lit_table lit[SEQLZ_LIT_SETS];
	/*
	 * A byte's code length in all 8 literal tables, 8 bits each, table 0 in
	 * the lowest: the encoder sums them, one add per literal for 8 tables.
	 */
	u64 lit_cost[256];
};

/* the tables, generated from the code lengths when seqlz is built */
extern const struct seqlz_tables seqlz_tables;

#endif
