// SPDX-License-Identifier: GPL-2.0-only OR MIT
/*
 * The compressor: the matcher, which finds a block's sequences, and the
 * encoder, which writes them as it finds them.
 */
#include <linux/build_bug.h>
#include <linux/export.h>
#include <linux/string.h>
#include <linux/unaligned.h>

#include "seqlz_encoder.h"
#include "seqlz_match.h"

static_assert(sizeof(struct seqlz_state) == SEQLZ_MEM_COMPRESS,
	      "the work memory of the interface is the matcher's state");

unsigned int seqlz_compress(const void *src, void *dst, void *wrkmem)
{
	struct seqlz_state *st = wrkmem;
	struct seqlz_encoder e;

	encoder_init(&e, src, dst);
	seqlz_match_block(st->table, src, &e);
	return encoder_finish(&e, src, dst, st->slots);
}
EXPORT_SYMBOL_GPL(seqlz_compress);
