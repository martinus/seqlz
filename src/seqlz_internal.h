/* SPDX-License-Identifier: GPL-2.0-only OR MIT */
#ifndef _LIB_SEQLZ_SEQLZ_INTERNAL_H
#define _LIB_SEQLZ_SEQLZ_INTERNAL_H

/* What the compressor and the decompressor share, besides seqlz_tables.h */

#include <linux/build_bug.h>
#include <linux/cache.h>
#include <linux/minmax.h>
#include <linux/prefetch.h>
#include <linux/seqlz.h>
#include <linux/stddef.h>
#include <linux/types.h>

#include "seqlz_tables.h"

/*
 * The levels of seqlz_compress_block(), from the fastest to the one with the
 * smallest blocks. Level 1 keeps the literals raw.
 */
#if SEQLZ_LEVELS >= 2
/*
 * level 2: the literals are Huffman coded, with one of 8 fixed tables, where
 * that saves enough
 */
#define SEQLZ_LEVEL_CODED 2U
static_assert(SEQLZ_LEVEL_CODED <= SEQLZ_LEVEL_MAX);
#endif
#if SEQLZ_LEVELS >= 3
/* level 3: the literals as deltas, and a literal table of the block's own */
#define SEQLZ_LEVEL_OWN 3U
static_assert(SEQLZ_LEVEL_OWN == SEQLZ_LEVEL_MAX);
#endif

/* linux/seqlz.h's block size and the format's log2 of it agree */
static_assert(SEQLZ_BLOCK_SIZE == 1U << SEQLZ_BLOCK_BITS);
static_assert((8U << SEQLZ_CLASS5_BITS) <= SEQLZ_BLOCK_SIZE,
	      "class 5's offsets are inside the block");

/*
 * The matcher's hash table: 1 << SEQLZ_HASH_BITS entries of 2 bytes, 8 KiB. A
 * smaller one made blocks larger, a larger one writes slower.
 */
#define SEQLZ_HASH_BITS 12U

/* the token of a sequence with a match, see the top of seqlz_format.h */
static inline unsigned int seqlz_token(unsigned int ll, unsigned int ml,
				       unsigned int cls)
{
	unsigned int a = min(ll, SEQLZ_LL_CAP);
	unsigned int b = min(ml - SEQLZ_MIN_MATCH, SEQLZ_ML_CAP);

	return a + (b << SEQLZ_LL_BITS) +
	       (cls << (SEQLZ_LL_BITS + SEQLZ_ML_BITS));
}

/*
 * The symbol of a length value, and how many of its bits follow the symbol's
 * code as they are, see the top of seqlz_format.h. The codec's bit scans are
 * __builtin_clz() and __builtin_ctzll(), as in lib/zstd, not fls() or
 * __ffs64(): those are inline assembly on x86-64 that the compiler cannot
 * look into.
 */
static inline unsigned int seqlz_len_symbol(unsigned int v,
					    unsigned int *extra_bits)
{
	unsigned int b;

	if (v < SEQLZ_LEN_DIRECT) {
		*extra_bits = 0;
		return v;
	}
	b = 31U - (unsigned int)__builtin_clz(v);
	*extra_bits = b;
	return SEQLZ_LEN_LOG_BASE + b; /* v >= 16, so b >= 4 */
}

/*
 * The class of an offset, and how many of its bits follow the token. last is
 * the offset of the sequence before. Without a branch: the classes come in no
 * order a branch predictor could learn.
 */
static inline unsigned int seqlz_off_class(unsigned int off, unsigned int last,
					   unsigned int *raw_bits)
{
	unsigned int is_new = (off == last) - 1U;
	unsigned int aligned = ((off & 7U) == 0) &
			       (off < 8U << SEQLZ_CLASS5_BITS);
	/*
	 * 2 for offsets below 256, else 3; offset 2 moves to 1, a multiple of
	 * 8 that class 5 holds to 4 or 5; the same offset as before is class 0
	 */
	unsigned int cls = (3U - (off < 256U) - (off == 2U) + 2U * aligned) &
			   is_new;

	*raw_bits = SEQLZ_RAW_BITS(cls);
	return cls;
}

/*
 * The matcher's hash table, one per CPU, cleared for each block. Once the
 * matcher is done it holds what the coder of the literals needs: the slots of
 * the coded streams, or the literals' deltas while they are coded, and at
 * SEQLZ_LEVEL_OWN, at its end, what the encoder needs for a table of the
 * block's own; see code_slots() and seqlz_code_own(). The raw literals stay in
 * the block at dst.
 */
struct seqlz_state {
	union {
		/* the matcher's hash table, seqlz_match.h */
		u16 table[1U << SEQLZ_HASH_BITS];
#if SEQLZ_LEVELS >= 2
		/* the literals' deltas, or the coded streams' slots */
		u8 literals[SEQLZ_BLOCK_SIZE];
#endif
#if SEQLZ_LEVELS >= 3
		/* the own table's work, see state_own_work() */
		u64 work[(sizeof(u16) << SEQLZ_HASH_BITS) / sizeof(u64)];
#endif
	};
};

/* the decoder copies literals this many bytes at a time, also past the last */
#define SEQLZ_LIT_ROOM 16U

/*
 * Prefetches every cache line of [p, p + size); size is a multiple of
 * PREFETCH_STEP. In a swap-in the decoder's tables are often no longer in
 * the cache: asking for all of their lines at once lets the misses overlap.
 * PREFETCH_STEP is 8 lines where they have 64 bytes, so that the loop takes
 * fewer instructions than its prefetches. seqlz_decode_literals() asks for the
 * sequences' tables step by step, while it decodes: an in-order core has room
 * for a few misses only, and waits at the next prefetch.
 *
 * A table need not start a cache line: struct seqlz_tables is aligned to 8
 * bytes, and the literal tables are not at a multiple of 64 in it.
 * Then the loop misses the line of the table's last bytes, and the prefetch of
 * end - 1 asks for it. Where p starts a line, the loop asked for it already.
 */
#define PREFETCH_STEP 512U

static inline void seqlz_prefetch_lines(const void *p, unsigned long size)
{
	const u8 *q = (const u8 *)p; /* a cast for the C++ of the harness */
	const u8 *const end = q + size;
	unsigned int k;

	for (; q < end; q += PREFETCH_STEP)
		for (k = 0; k < PREFETCH_STEP; k += L1_CACHE_BYTES)
			prefetch(q + k);
	prefetch(end - 1);
}

/* seqlz_prefetch_lines() takes multiples of PREFETCH_STEP */
static_assert(sizeof_field(struct seqlz_tables, decode) % PREFETCH_STEP == 0,
	      "the sequences' tables");

#if SEQLZ_LEVELS >= 2
/*
 * The encoder codes a block's literals only where that saves more than 1/16 of
 * them plus this many bytes, at SEQLZ_LEVEL_CODED. Decoding coded literals has
 * a cost that does not depend on how many there are: the literal table has to
 * be read from memory, and the literals decoded into a buffer first.
 */
#define SEQLZ_LIT_CODED_MIN 35U
/*
 * The buffer the decoder decodes coded literals into, one per CPU, with
 * SEQLZ_LIT_ROOM bytes more than a block. The last step of
 * seqlz_decode_literals() also writes up to 8 decoded bytes past the last
 * literal.
 */
#define SEQLZ_SCRATCH (SEQLZ_BLOCK_SIZE + SEQLZ_LIT_ROOM)
/*
 * the interface's work memory of seqlz_decompress(): that buffer, and behind it
 * the decode table of a block's own literal table
 */
#if SEQLZ_LEVELS >= 3
static_assert(SEQLZ_MEM_DECOMPRESS ==
	      SEQLZ_SCRATCH + (sizeof(u16) << SEQLZ_LIT_BITS));
#else
static_assert(SEQLZ_MEM_DECOMPRESS == SEQLZ_SCRATCH);
#endif

/*
 * How many literals the decoder takes from each stream after loading 8 bytes
 * of it: at least 56 bits are then left, enough for 5 codes of 10 bits.
 */
#define SEQLZ_LIT_ROUNDS (56U / SEQLZ_LIT_BITS)
/*
 * the largest stream: every 8th literal of a block, all with the longest code
 */
#define LIT_STREAM_MAX \
	((SEQLZ_BLOCK_SIZE / SEQLZ_LIT_STREAMS * SEQLZ_LIT_BITS + 7U) / 8U)
static_assert(LIT_STREAM_MAX < 1U << SEQLZ_SIZE_BITS_MAX,
	      "the widest size holds the largest stream");
static_assert(sizeof_field(struct lit_table, decode) % PREFETCH_STEP == 0,
	      "the literal tables");

/* the coded literals, see seqlz_compress_literals.c */
unsigned int seqlz_code_literals(u8 *d, unsigned int len, u8 *slots);

/* the coded literals, see seqlz_decompress_literals.c */
const u8 *seqlz_decode_literals(const u8 *s, unsigned int src_len,
				unsigned int n_lit, u8 *scratch,
				unsigned int *delta);
#endif /* SEQLZ_LEVELS >= 2 */

#if SEQLZ_LEVELS >= 3
/* SEQLZ_LIT_CODED_MIN at SEQLZ_LEVEL_OWN, which trades more time for bytes */
#define SEQLZ_LIT_CODED_MIN_OWN 19U
/*
 * At SEQLZ_LEVEL_OWN the encoder writes a record of LIT_REC bytes for each
 * sequence with literals: where they start in the block, how many there are
 * and the offset of the sequence before, a u16 each, little endian. Once the
 * block is matched, seqlz_delta_literals() picks the literals' delta from
 * them, see SEQLZ_LIT_DELTA_AT. They are in the part of dst that the block
 * does not use, see ENC_REC_AT: a block that does not fit with them is matched
 * again without them, without deltas.
 */
#define LIT_REC 6U

/* level 3's literals, see seqlz_compress_literals.c */
unsigned int seqlz_delta_literals(const u8 *recs, const u8 *recs_end,
				  const u8 *block, u8 *deltas);
unsigned int seqlz_code_own(u8 *d, unsigned int len, unsigned int dst_cap,
			    struct seqlz_state *st, unsigned int delta);
#endif /* SEQLZ_LEVELS >= 3 */

#endif
