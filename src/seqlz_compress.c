// SPDX-License-Identifier: GPL-2.0-only OR MIT
/*
 * The compressor: the matcher, which finds a block's sequences, and the
 * encoder, which writes them as it finds them.
 */
#include <linux/build_bug.h>
#include <linux/errno.h>
#include <linux/export.h>
#include <linux/minmax.h>
#include <linux/string.h>
#include <linux/unaligned.h>

#include "seqlz.h"
#include "seqlz_encoder.h"
#include "seqlz_match.h"

static unsigned int compress_block(struct seqlz_state *st, const u8 *src,
				   u8 *dst, unsigned int dst_cap,
				   unsigned int level)
{
	struct seqlz_encoder e;
	u8 *out;

	/*
	 * Less room is no room for a block: p - lit in encode_seq() would
	 * start below 0. Checked in each caller, not once in
	 * seqlz_compress_block(): there it made the matcher's code slower.
	 */
	if (dst_cap < SEQLZ_HEADER + ENC_ROOM)
		return 0;
	encoder_init(&e, dst, dst_cap, src + SEQLZ_BLOCK_SIZE);
	seqlz_match_block(st->table, src, false, &e);
	if (encoder_failed(&e))
		return 0;
#if SEQLZ_LEVELS >= 2
	if (level >= SEQLZ_LEVEL_CODED)
		out = code_literals(dst, e.lit, NULL, st, level);
	else
#endif
		out = raw_literals(dst, e.lit);
	return encoder_finish(&e, dst, dst_cap, out);
}

#if SEQLZ_LEVELS >= 2
/*
 * The block compressor of the levels with coded literals, for a dst of
 * SEQLZ_COMPRESS_BOUND bytes, where every block fits: the same matcher, and the
 * bytes that the literals' deltas are to, ENC_REF_AT behind the literals. Not
 * inlined: the code of the other levels stays as it is.
 */
static noinline unsigned int compress_refs(struct seqlz_state *st,
					   const u8 *src, u8 *dst,
					   unsigned int level)
{
	struct seqlz_encoder e;

	encoder_init(&e, dst, SEQLZ_COMPRESS_BOUND, src + SEQLZ_BLOCK_SIZE);
	seqlz_match_block(st->table, src, true, &e);
	return encoder_finish_refs(&e, src, dst, st, level);
}
#endif

unsigned int seqlz_compress_block(struct seqlz_state *st, const void *src,
				  void *dst, unsigned int dst_cap,
				  unsigned int level)
{
	if (level < 1 || level > SEQLZ_LEVEL_MAX)
		return 0;
#if SEQLZ_LEVELS >= 2
	if (level >= SEQLZ_LEVEL_CODED && dst_cap >= SEQLZ_COMPRESS_BOUND)
		return compress_refs(st, src, dst, level);
#endif
	/* the bitstream is written down from the end of dst: more is no use */
	return compress_block(st, src, dst, min(dst_cap, SEQLZ_COMPRESS_BOUND),
			      level);
}

static_assert(sizeof(struct seqlz_state) == SEQLZ_MEM_COMPRESS,
	      "the work memory of the interface is the matcher's state");
static_assert(SEQLZ_LEVEL_MIN == 1,
	      "seqlz_compress_block() checks for level 1 as the lowest level");
static_assert(ENC_ROOM == 32,
	      "the room that the kernel-doc of seqlz_compress() names");

int seqlz_compress(const void *src, void *dst, unsigned int dst_len,
		   void *wrkmem, int level)
{
	unsigned int len;

	if (level < SEQLZ_LEVEL_MIN || level > SEQLZ_LEVEL_MAX)
		return -EINVAL;
	len = seqlz_compress_block(wrkmem, src, dst, dst_len,
				   (unsigned int)level);
	return len ? (int)len : -E2BIG;
}
EXPORT_SYMBOL_GPL(seqlz_compress);
