/* SPDX-License-Identifier: GPL-2.0-only OR MIT */
#ifndef _LIB_SEQLZ_SEQLZ_FORMAT_H
#define _LIB_SEQLZ_SEQLZ_FORMAT_H

#include <linux/build_bug.h>
#include <linux/seqlz.h>
#include <linux/types.h>

/*
 * seqlz compresses one block of SEQLZ_BLOCK_SIZE bytes at a time, for zram,
 * whatever the kernel's PAGE_SIZE is. Like lz4, a block is a list of sequences:
 * some literal bytes, copied as they are, then a match, a copy of bytes that
 * came earlier in the same block. seqlz writes the numbers of a sequence with
 * Huffman codes whose tables are fixed: trained once on real memory pages and
 * compiled in, so a block carries no table but at level 3, which may give it
 * a literal table of its own.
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
 * one is sent as the position of its highest bit, symbol 12 + fls(v) - 1,
 * followed by the bits below that one as they are. ll and ml have a table each.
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
 * bitstream. At level 2 and up the literals can be Huffman coded too, with one
 * of SEQLZ_LIT_SETS fixed tables or with a table of the block's own, and as
 * deltas to earlier bytes before that. Then the u16 has SEQLZ_LIT_CODED set
 * and a header follows, see SEQLZ_LIT_HEADER.
 *
 * docs/format.md is the specification.
 */

/* SEQLZ_BLOCK_BITS is the log2 of SEQLZ_BLOCK_SIZE, see linux/seqlz.h */
#define SEQLZ_BLOCK_BITS 12U
/*
 * The longest code of a length value: its decode table has 256 entries, 1 KiB.
 * A larger table is slower to read cold.
 */
#define SEQLZ_MAX_BITS 8U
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
 * compressed block, see the encoder's ENC_ROOM. It limits the escape's
 * code: the longest offset follows an escaped token, in SEQLZ_BLOCK_BITS bits.
 */
#define SEQLZ_SEQ_BITS 31U
#define SEQLZ_MAX_ESCAPE_LEN \
	(SEQLZ_SEQ_BITS - SEQLZ_BLOCK_BITS - SEQLZ_ESCAPE_BITS)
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
 * up to SEQLZ_BLOCK_BITS - 1: a length value is below SEQLZ_BLOCK_SIZE.
 */
#define SEQLZ_LEN_SYMBOLS (SEQLZ_LEN_LOG_BASE + SEQLZ_BLOCK_BITS)
/* the u16 at the start of every block */
#define SEQLZ_HEADER 2U
/*
 * Set in that u16 when the literals are Huffman coded, from level 2 on: a
 * decoder of level 1 takes such a block for invalid. A block has at most 4 KiB
 * of literals, so the top bit is free.
 */
#define SEQLZ_LIT_CODED 0x8000U

/*
 * The code lengths of the token table and of the two tables of length values,
 * 0 for a symbol without a code. Canonical Huffman codes follow from the
 * lengths alone, so this is all a table is. The ones compiled in,
 * seqlz_default_lengths, are part of the format.
 */
struct seqlz_lengths {
	u8 token[SEQLZ_TOKEN_SYMBOLS + 1]; /* the last one is the escape */
	u8 ll[SEQLZ_LEN_SYMBOLS];
	u8 ml[SEQLZ_LEN_SYMBOLS];
};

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

#if SEQLZ_LEVELS >= 2
/*
 * Coded literals: the longest code, and the number of fixed tables a block can
 * choose from. The encoder takes the table that codes the block's literals in
 * the fewest bits. Codes of 9 bits made blocks larger, 16 tables cold reads
 * slower.
 */
#define SEQLZ_LIT_BITS 10U
#define SEQLZ_LIT_SETS 8U
/*
 * The coded literals are 8 bitstreams, literal k in stream k % 8. A literal's
 * code length is known only after its table lookup, so one stream is one long
 * chain of lookups; the decoder runs 8 such chains side by side.
 */
#define SEQLZ_LIT_STREAMS 8U
static_assert(SEQLZ_LIT_STREAMS == 8U,
	      "the literal coder is written out for 8 streams");
/*
 * The header of a block with coded literals, 3 + w bytes, one more with deltas:
 * the u16 of every block, then byte 2, with the literals' code in bits 0 to 3,
 * w - SEQLZ_SIZE_BITS_MIN in bits 4 to 6 and in bit 7 whether the literals are
 * deltas, then with deltas their byte, see SEQLZ_LIT_DELTA_AT, then the sizes
 * of the 8 streams in bytes, w bits each, lowest bit first. The code is one of
 * the SEQLZ_LIT_SETS fixed tables, or SEQLZ_LIT_OWN; codes above it are
 * invalid. The decoder needs the sizes to know where each stream starts.
 *
 * w is the fewest bits that hold the largest size, but at least 5. A stream
 * holds every 8th literal of at most 10 bits, at most 640 bytes in a 4 KiB
 * block, so w is at most 10 here; the format allows 12.
 */
#define SEQLZ_LIT_HEADER(w) (3U + (w))
#define SEQLZ_SIZE_BITS_MIN 5U
#define SEQLZ_SIZE_BITS_MAX 12U
/* the fields of byte 2, as above */
#define SEQLZ_LIT_CODE_MASK 15U
#define SEQLZ_LIT_WIDTH_AT 4
#define SEQLZ_LIT_DELTA_AT 7
static_assert((SEQLZ_LIT_SETS == 8U && SEQLZ_LIT_CODE_MASK == 15U &&
	       SEQLZ_LIT_WIDTH_AT == 4),
	      "byte 2: the fixed tables in 4 bits");
static_assert((SEQLZ_SIZE_BITS_MAX - SEQLZ_SIZE_BITS_MIN == 7U &&
	       SEQLZ_LIT_DELTA_AT - SEQLZ_LIT_WIDTH_AT == 3),
	      "byte 2 has 3 bits for the width");
#if SEQLZ_LEVELS >= 3
/*
 * With bit 7 of byte 2 set, each literal was coded as its delta to the byte x
 * before it in the block, the literal minus that byte, modulo 256; literals
 * fewer than x bytes from the block's start are as they are. Byte 3, before the
 * stream sizes, says which x:
 *   SEQLZ_DELTA_4:    4
 *   SEQLZ_DELTA_8:    8
 *   SEQLZ_DELTA_LAST: the offset of the sequence before, 1 for the first, or
 *                     the smallest multiple of it that is 4 or more
 * Other values are invalid. Fields of 4 or 8 bytes differ little from the field
 * before, and a literal after a match little from the byte the match would have
 * copied. With x 4 or more, the decoder can add 4 bytes at a time.
 */
#define SEQLZ_DELTA_4 1U
#define SEQLZ_DELTA_8 2U
#define SEQLZ_DELTA_LAST 3U
/*
 * How far before a literal the byte is that SEQLZ_DELTA_LAST takes its delta
 * to, for the offset last of the sequence before: the smallest multiple of last
 * that is 4 or more
 */
static inline unsigned int seqlz_delta_last(unsigned int last)
{
	return last < 4U ? (last == 3U ? 6U : 4U) : last;
}

/*
 * The literals' code SEQLZ_LIT_OWN: a table of the block's own, which follows
 * the stream sizes, before the streams. It is the code length of every byte
 * that has a code, from 1 to SEQLZ_LIT_BITS, in the order of the bytes, and
 * before such a length the number of bytes without a code since the last one,
 * the run, where that is not 0. Both are sent as symbols of a fixed prefix
 * code, seqlz_own_lengths, of at most SEQLZ_OWN_CODE_BITS bits: symbol l - 1 is
 * the length l, symbol SEQLZ_OWN_RUN + k a run of k bits, followed by the k - 1
 * bits below its top one. The table ends where its codes fill the code space;
 * the bits after it up to the next byte are zero. The codes are canonical, as
 * those of the fixed tables.
 *
 * The decoder builds the table in the block it decodes into: the literals are
 * decoded before the first byte of the block is written, so the table needs no
 * memory of its own.
 */
#define SEQLZ_LIT_OWN 8U
#define SEQLZ_OWN_RUN 9U
/*
 * the 10 lengths, then runs of 1 to 9 bits; a run of 9 bits is more than a
 * table has bytes, and invalid, but makes the code complete
 */
#define SEQLZ_OWN_SYMBOLS (SEQLZ_OWN_RUN + 10U)
#define SEQLZ_OWN_CODE_BITS 8U
static_assert(SEQLZ_LIT_OWN == SEQLZ_LIT_SETS,
	      "byte 2: the block's own table after the fixed ones");
#endif /* SEQLZ_LEVELS >= 3 */
#endif /* SEQLZ_LEVELS >= 2 */

#endif
