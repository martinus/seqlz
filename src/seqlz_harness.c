// SPDX-License-Identifier: GPL-2.0-only OR MIT
/*
 * What only the tests and tools use of the compressor: seqlz_find(), the
 * sequences the matcher finds, and seqlz_encode(), a block written from given
 * sequences. The kernel has neither.
 */
#include <linux/minmax.h>

#include "seqlz.h"
#include "seqlz_encoder.h"

/*
 * The matcher of seqlz_match.h once more, with a recorder of the sequences in
 * place of the encoder: here its struct seqlz_encoder is struct find_recorder,
 * and its encode_seq() is find_seq().
 */
struct find_recorder {
	struct seqlz_sequence *seq;
	unsigned int n;
};

static __always_inline void find_seq(struct find_recorder *f, const u8 *in,
				     unsigned int ll, unsigned int ml,
				     unsigned int off, bool with_deltas)
{
	(void)in;
	(void)with_deltas;
	f->seq[f->n].literals = (u16)ll;
	f->seq[f->n].match = (u16)ml;
	f->seq[f->n].offset = (u16)off;
	f->n++;
}

#define seqlz_encoder find_recorder
#define encode_seq find_seq
#include "seqlz_match.h"
#undef encode_seq
#undef seqlz_encoder

unsigned int seqlz_find(struct seqlz_state *st, const void *src,
			struct seqlz_sequence *seq, unsigned int level)
{
	struct find_recorder f = { .seq = seq };

	if (level < 1 || level > SEQLZ_LEVEL_MAX)
		return 0;
	/* every level finds the same sequences */
	seqlz_match_block(st->table, src, false, &f);
	return f.n;
}

/* whether the sequences make a block, checked as the decoder checks them */
static bool are_a_block(const struct seqlz_sequence *seq, unsigned int n,
			unsigned int n_literals)
{
	unsigned int i, pos = 0, lits = 0;

	if (n == 0 || n > SEQLZ_MAX_SEQUENCES || n_literals > SEQLZ_BLOCK_SIZE)
		return false;
	/*
	 * dst has room only because every match covers at least 4 bytes: a
	 * shorter one makes ml - 4 wrap, and its length value takes more bits
	 * than the block could save.
	 */
	for (i = 0; i < n; i++) {
		lits += seq[i].literals;
		pos += seq[i].literals;
		if (pos > SEQLZ_BLOCK_SIZE)
			return false;
		if (i + 1 == n)
			break;
		if (seq[i].match < SEQLZ_MIN_MATCH || seq[i].offset == 0 ||
		    seq[i].offset > pos)
			return false;
		pos += seq[i].match;
	}
	return pos == SEQLZ_BLOCK_SIZE && lits == n_literals;
}

unsigned int seqlz_encode(struct seqlz_state *st,
			  const struct seqlz_sequence *seq, unsigned int n,
			  const u8 *literals, unsigned int n_literals,
			  const void *block, void *dst, unsigned int dst_cap,
			  unsigned int level)
{
	struct seqlz_encoder e;
	const u8 *in = literals;
	unsigned int i;
#if SEQLZ_LEVELS >= 2
	/*
	 * The streams' slots of SEQLZ_LEVEL_CODED without a state, for one
	 * thread, which the tests and tools are
	 */
	static struct seqlz_state no_state;
	/* with the block, as compress_refs(), else as compress_block() */
	const bool refs = block && level >= SEQLZ_LEVEL_CODED &&
			  dst_cap >= SEQLZ_COMPRESS_BOUND;
#else
	const bool refs = false;
#endif

	if (level < 1 || level > SEQLZ_LEVEL_MAX)
		return 0;
	dst_cap = min(dst_cap, SEQLZ_COMPRESS_BOUND);
#if SEQLZ_LEVELS >= 3
	if (level >= SEQLZ_LEVEL_OWN && !st)
		return 0;
#endif
	/* before anything is written */
	if (dst_cap < SEQLZ_HEADER + ENC_ROOM ||
	    !are_a_block(seq, n, n_literals))
		return 0;
	if (refs)
		in = block;
	encoder_init(&e, dst, dst_cap,
		     in + (refs ? SEQLZ_BLOCK_SIZE : n_literals));
	for (i = 0; i < n; i++) {
		unsigned int ml = i + 1 == n ? 0U : seq[i].match;

		/* two calls: encode_seq() takes a constant */
		if (refs)
			encode_seq(&e, in, seq[i].literals, ml, seq[i].offset,
				   true);
		else
			encode_seq(&e, in, seq[i].literals, ml, seq[i].offset,
				   false);
		in += seq[i].literals + (refs ? ml : 0U);
	}
	if (encoder_failed(&e))
		return 0;
#if SEQLZ_LEVELS >= 2
	if (!st)
		st = &no_state;
	if (refs)
		return encoder_finish_refs(&e, block, dst, st, level);
	if (level >= SEQLZ_LEVEL_CODED)
		return encoder_finish(&e, dst, dst_cap,
				      code_literals(dst, e.lit, NULL, st,
						    level));
#endif
	return encoder_finish(&e, dst, dst_cap, raw_literals(dst, e.lit));
}
