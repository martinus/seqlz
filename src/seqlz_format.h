/* SPDX-License-Identifier: GPL-2.0-only OR MIT */
#ifndef _LIB_SEQLZ_SEQLZ_FORMAT_H
#define _LIB_SEQLZ_SEQLZ_FORMAT_H

#include <linux/build_bug.h>
#include <linux/types.h>

/*
 * seqlz compresses one block of SEQLZ_BLOCK_SIZE bytes at a time, for zram,
 * whatever the kernel's PAGE_SIZE is. Like lz4, a block is a list of sequences:
 * some literal bytes, copied as they are, then a match, a copy of bytes that
 * came earlier in the same block. seqlz writes the numbers of a sequence with
 * Huffman codes whose tables are fixed: trained once on real memory pages and
 * compiled in, so a block carries no table.
 *
 * A sequence has three numbers:
 *   ll:     the number of literals before the match
 *   ml:     the length of the match, at least 4 bytes; 0 for the last sequence
 *   offset: how far back the match starts, 1 to the bytes before it
 *
 * ll, ml and a class of the offset share one Huffman symbol, the token, so
 * that one table lookup in the decoder gives all three:
 *   token = min(ll, 15) + 16 * min(ml - 4, 31) + 512 * class
 * which are 3072 symbols. A rare token has no code; it is sent as the code of
 * the escape, followed by the token's number in SEQLZ_ESCAPE_BITS bits.
 *
 * The offset classes, and the bits of the offset that follow the token:
 *   0:    the offset of the sequence before, 1 at the start of a block; none
 *   1:    2; the offset divided by 2, 1 bit, which is always 1: 0 is
 *         offset 0, invalid. With the bit the decoder takes every class's
 *         offset with the same shift and mask.
 *   2:    below 256; 8 bits
 *   3:    below the block size; 12 bits for blocks of 4 KiB
 *   4, 5: a multiple of 8, below 256 or below 2048; the offset divided by 8,
 *         5 and 8 bits
 *
 * An ll of 15 or more is followed by ll - 15 as a length value, an ml - 4 of 31
 * or more by ml - 4 - 31. A length value below 16 is its own symbol. A larger
 * one is sent as the position b of its highest bit, symbol 12 + b, followed by
 * the b bits below that one as they are.
 *
 * Everything goes into one bitstream, most significant bit first: per sequence
 * the token, the offset's bits, then the length values. A block does not store
 * how many sequences it has. The last one has no match and no bits: its
 * literals are the ones left, and they end at the end of the block. A decoder
 * knows it is there when the literals left are as many as the bytes the block
 * still needs, as every match has at least 4 bytes.
 *
 * A block starts with a u16, little endian: the number of literals of all
 * sequences. The literals follow, all of them one after the other, then the
 * bitstream. The literals can be Huffman coded too, with one of SEQLZ_LIT_SETS
 * tables, they or their deltas to earlier bytes. Then the u16 has
 * SEQLZ_LIT_CODED set and the rest of the header follows, see SEQLZ_LIT_HEADER.
 *
 * Documentation/staging/seqlz.rst specifies the format.
 */

/* SEQLZ_BLOCK_BITS is the log2 of SEQLZ_BLOCK_SIZE, see linux/seqlz.h */
#define SEQLZ_BLOCK_BITS 12U
/*
 * The largest block the format has room for, 16 KiB: its blocks use the same
 * layout and the same code lengths. This code does blocks of 4 KiB only, and
 * the tables it builds from the lengths are for those, see SEQLZ_RAW_BITS().
 */
#define SEQLZ_MAX_BLOCK_BITS 14U
/*
 * The longest code of a length value: its decode table has 256 entries, 512
 * bytes. A larger table is slower to read cold.
 */
#define SEQLZ_VALUE_BITS 8U
/* the most bits of a length value: its code and the bits below its top bit */
#define SEQLZ_LEN_VALUE_BITS (SEQLZ_VALUE_BITS + SEQLZ_MAX_BLOCK_BITS - 1U)
/*
 * The longest code of a token: its decode table has 2048 entries, 8 KiB. With
 * 10 bits, more tokens would take the escape.
 */
#define SEQLZ_TOKEN_BITS 11U
/*
 * How many bits of ll and ml - 4 the token holds; larger ones need a length
 * value after the token, which costs a second table lookup. At most 4 and 5:
 * the decoder's token entry has 4 bits for ll and 6 for ml, see token_entry()
 * in seqlz_tables.h.
 */
#define SEQLZ_LL_BITS 4U
#define SEQLZ_ML_BITS 5U
/* the offset classes listed at the top */
#define SEQLZ_OFF_CLASSES 6U
#define SEQLZ_TOKEN_SYMBOLS \
	(SEQLZ_OFF_CLASSES << (SEQLZ_LL_BITS + SEQLZ_ML_BITS))
/*
 * The escape, the symbol after the last token. Codes of at most 11 bits have
 * room for 2048 symbols, and there are 3072 tokens, so the rare ones get no
 * code: they are sent as the escape's code and then the token in
 * SEQLZ_ESCAPE_BITS bits.
 */
#define SEQLZ_ESCAPE SEQLZ_TOKEN_SYMBOLS
/* the fewest bits that hold every token, 3072 < 4096 */
#define SEQLZ_ESCAPE_BITS 12U
/*
 * The most bits a token and its offset take, the escape included. The encoder
 * counts on it to know that zram's two pages are always room enough for a
 * compressed block, see the encoder's ENC_EXCESS. It limits the escape's
 * code: the longest offset follows an escaped token, in SEQLZ_MAX_BLOCK_BITS
 * bits.
 */
#define SEQLZ_SEQ_BITS 31U
#define SEQLZ_MAX_ESCAPE_LEN \
	(SEQLZ_SEQ_BITS - SEQLZ_MAX_BLOCK_BITS - SEQLZ_ESCAPE_BITS)
/* the shortest match; a token holds ml - SEQLZ_MIN_MATCH */
#define SEQLZ_MIN_MATCH 4U
/* the largest ll and ml - SEQLZ_MIN_MATCH a token holds: 15 and 31 */
#define SEQLZ_LL_CAP ((1U << SEQLZ_LL_BITS) - 1U)
#define SEQLZ_ML_CAP ((1U << SEQLZ_ML_BITS) - 1U)
/* length values below 16 are their own symbol */
#define SEQLZ_LEN_DIRECT 16U
/* a larger one: SEQLZ_LEN_LOG_BASE + the position of its top bit */
#define SEQLZ_LEN_LOG_BASE (SEQLZ_LEN_DIRECT - 4U)
/*
 * The symbols of length values: 16 direct ones, then one per highest bit from 4
 * up to SEQLZ_MAX_BLOCK_BITS - 1: a length value is below the block size. The
 * encoder never sends the last two, which only blocks of 16 KiB need, and in a
 * damaged block the decoder finds that the length does not fit.
 */
#define SEQLZ_LEN_SYMBOLS (SEQLZ_LEN_LOG_BASE + SEQLZ_MAX_BLOCK_BITS)
/* the u16 at the start of every block */
#define SEQLZ_HEADER 2U
/*
 * Set in that u16 when the literals are Huffman coded. A block has at most 16
 * KiB of literals, so the top bit is free.
 */
#define SEQLZ_LIT_CODED 0x8000U

/* the bits of class 5, multiples of 8 below 8 << SEQLZ_CLASS5_BITS */
#define SEQLZ_CLASS5_BITS 8U
/*
 * How many bits of the offset follow the token, per class: 0, 1, 8, the block's
 * bits, 5, SEQLZ_CLASS5_BITS. One nibble per class in one constant, 0x85C810
 * for blocks of 4 KiB, so that it is a shift and a mask without a branch.
 */
#define SEQLZ_RAW_NIBBLES                                             \
	(0U | 1U << 4 | 8U << 8 | SEQLZ_BLOCK_BITS << 12 | 5U << 16 | \
	 SEQLZ_CLASS5_BITS << 20)
#define SEQLZ_RAW_BITS(cls) ((SEQLZ_RAW_NIBBLES >> (4U * (cls))) & 15U)
/* the offset is sent shifted right by 1 in class 1, by 3 in classes 4, 5 */
#define SEQLZ_SHIFT_NIBBLES (0U | 1U << 4 | 3U << 16 | 3U << 20)
#define SEQLZ_OFF_SHIFT(cls) ((SEQLZ_SHIFT_NIBBLES >> (4U * (cls))) & 15U)

/*
 * Coded literals: the longest code, and the number of tables that a block can
 * choose from. The encoder takes the table that codes the block's literals in
 * the fewest bits. Codes of 9 bits made blocks larger, 16 tables cold reads
 * slower.
 */
#define SEQLZ_LIT_BITS 10U
#define SEQLZ_LIT_SETS 8U

/*
 * The code lengths of all tables, 0 for a symbol without a code. Canonical
 * Huffman codes follow from the lengths alone, so this is all a table is. The
 * ones compiled in, seqlz_default_lengths, are part of the format.
 */
struct seqlz_lengths {
	u8 token[SEQLZ_TOKEN_SYMBOLS + 1]; /* the last one is the escape */
	u8 value[SEQLZ_LEN_SYMBOLS];
	u8 lit[SEQLZ_LIT_SETS][256];
};

/*
 * The coded literals are 8 bitstreams, literal k in stream k % 8. A literal's
 * code length is known only after its table lookup, so one stream is one long
 * chain of lookups; the decoder runs 8 such chains side by side.
 */
#define SEQLZ_LIT_STREAMS 8U
static_assert(SEQLZ_LIT_STREAMS == 8U,
	      "the literal coder is written out for 8 streams");
/*
 * The most bytes that a stream has in a block with n coded literals: every 8th
 * of them, with the longest code
 */
#define SEQLZ_LIT_STREAM_MAX(n) \
	((((n) + 7U) / SEQLZ_LIT_STREAMS * SEQLZ_LIT_BITS + 7U) / 8U)
/*
 * The header of a block with coded literals, 3 + w bytes: the u16 of every
 * block, then byte 2, which literal table in bits 0 to 2 and SEQLZ_LIT_DELTA,
 * then the sizes of the 8 streams in bytes, w bits each, lowest bit first. The
 * decoder needs them to know where each stream starts. w is the fewest bits
 * that hold SEQLZ_LIT_STREAM_MAX() of the block's literals, at most
 * SEQLZ_SIZE_BITS here and SEQLZ_MAX_SIZE_BITS in a block of 16 KiB.
 *
 * Such a block has at least SEQLZ_LIT_BLOCK_MIN bytes, 17: that is where a load
 * of 4 bytes for the last size ends when w is 12, so a decoder can load the
 * sizes without looking where the block ends. The encoder only codes literals
 * of blocks that are longer.
 */
#define SEQLZ_LIT_HEADER(w) (SEQLZ_HEADER + 1U + (w))
#define SEQLZ_SIZE_BITS 10U
#define SEQLZ_MAX_SIZE_BITS 12U
#define SEQLZ_LIT_BLOCK_MIN                                                \
	(SEQLZ_LIT_HEADER((SEQLZ_LIT_STREAMS - 1U) * SEQLZ_MAX_SIZE_BITS / \
			  8U) +                                            \
	 4U)
static_assert(SEQLZ_LIT_STREAM_MAX(1U << SEQLZ_BLOCK_BITS) <
			      1U << SEQLZ_SIZE_BITS &&
		      SEQLZ_LIT_STREAM_MAX(1U << SEQLZ_MAX_BLOCK_BITS) <
			      1U << SEQLZ_MAX_SIZE_BITS,
	      "a stream's size fits its bits");
static inline unsigned int seqlz_size_bits(unsigned int n_lit)
{
	/* not 0 for __builtin_clz(), also for a block without a literal */
	return 32U -
	       (unsigned int)__builtin_clz(SEQLZ_LIT_STREAM_MAX(n_lit) | 1U);
}

/* set in byte 2 if the literals were coded as deltas */
#define SEQLZ_LIT_DELTA 8U
static_assert(SEQLZ_LIT_SETS <= SEQLZ_LIT_DELTA,
	      "byte 2 has room for the table below the bit of the deltas");
/*
 * With SEQLZ_LIT_DELTA set, each literal was coded as its delta, the exclusive
 * or with the byte seqlz_delta_dist() before it in the block. Where a
 * sequence's literals start before byte SEQLZ_DELTA_FROM of the block, the
 * first SEQLZ_DELTA_PLAIN of them are coded as they are.
 *
 * The distance is the offset of the sequence before, if that is a multiple of
 * 8, else 8: a literal after a match differs little from the byte the match
 * would have copied, if that is at the same place of a field, and a field of 8
 * bytes differs little from the one before. It is at least 8, so 8 deltas are
 * made and undone at a time. An offset is never 0: last is 1 at the block's
 * start, and the decoder refuses a match with offset 0.
 */
#define SEQLZ_DELTA_FROM 8U
#define SEQLZ_DELTA_PLAIN 16U
static inline unsigned int seqlz_delta_dist(unsigned int last)
{
	/* a mask, not ?:, which gcc makes a branch: it is hard to predict */
	const unsigned int far = !(last & 7U);

	return 8U + ((last - 8U) & (0U - far));
}

#endif
