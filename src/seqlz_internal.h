/* SPDX-License-Identifier: GPL-2.0-only OR MIT */
#ifndef _LIB_SEQLZ_SEQLZ_INTERNAL_H
#define _LIB_SEQLZ_SEQLZ_INTERNAL_H

/*
 * What the codec's files share, besides seqlz_tables.h: first the compressor's,
 * which the tests and tools use too, then the decompressor's
 */

#include <linux/build_bug.h>
#include <linux/cache.h>
#include <linux/minmax.h>
#include <linux/prefetch.h>
#include <linux/seqlz.h>
#include <linux/stddef.h>
#include <linux/types.h>

#include "seqlz_tables.h"

/* linux/seqlz.h's block size and the format's log2 of it agree */
static_assert(SEQLZ_BLOCK_SIZE == 1U << SEQLZ_BLOCK_BITS);
static_assert((8U << SEQLZ_CLASS5_BITS) <= SEQLZ_BLOCK_SIZE,
	      "class 5's offsets are inside the block");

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
 * The class of an offset. last is the offset of the sequence before. Without a
 * branch: the classes come in no order a branch predictor could learn.
 */
static inline unsigned int seqlz_off_class(unsigned int off, unsigned int last)
{
	unsigned int is_new = (off == last) - 1U;
	unsigned int aligned = ((off & 7U) == 0) &
			       (off < 8U << SEQLZ_CLASS5_BITS);
	/*
	 * 2 for offsets below 256, else 3; offset 2 moves to 1, a multiple of
	 * 8 that class 5 holds to 4 or 5; the same offset as before is class 0
	 */
	return (3U - (off < 256U) - (off == 2U) + 2U * aligned) & is_new;
}

/* the coded literals, see seqlz_compress_literals.c */
u8 *seqlz_code_literals(u8 *d, const u8 *literals, u8 *refs, unsigned int n,
			u8 *slots);

/* the decoder copies literals this many bytes at a time, also past the last */
#define SEQLZ_LIT_ROOM 16U

/*
 * Prefetches every cache line of [p, p + size); size is a multiple of
 * PREFETCH_STEP. In a swap-in the decoder's tables are often no longer in
 * the cache: asking for all of their lines at once lets the misses overlap.
 * PREFETCH_STEP is 8 lines where they have 64 bytes, so that the loop takes
 * fewer instructions than its prefetches.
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
static_assert(sizeof_field(struct lit_table, decode) % PREFETCH_STEP == 0,
	      "the literal tables");

/*
 * The decoder's work memory is the buffer it decodes coded literals into, with
 * SEQLZ_LIT_ROOM bytes more than a block. The last step of
 * seqlz_decode_literals() also writes up to 8 decoded bytes past the last
 * literal.
 */
static_assert(SEQLZ_MEM_DECOMPRESS == SEQLZ_BLOCK_SIZE + SEQLZ_LIT_ROOM);

/* the coded literals, see seqlz_decompress_literals.c */
const u8 *seqlz_decode_literals(const u8 *s, unsigned int src_len,
				unsigned int n_lit, u8 *scratch);

#endif
