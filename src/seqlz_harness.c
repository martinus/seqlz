// SPDX-License-Identifier: GPL-2.0-only OR MIT
/*
 * What only the tests and tools use of the compressor: seqlz_find(), the
 * sequences the matcher finds, and seqlz_encode(), a block written from given
 * sequences. The kernel has neither.
 */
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
				     unsigned int off)
{
	(void)in;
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
			struct seqlz_sequence *seq)
{
	struct find_recorder f = { .seq = seq };

	seqlz_match_block(st->table, src, &f);
	return f.n;
}

/* whether the sequences make a block, checked as the decoder checks them */
static bool are_a_block(const struct seqlz_sequence *seq, unsigned int n)
{
	unsigned int i, pos = 0;

	if (n == 0 || n > SEQLZ_MAX_SEQUENCES)
		return false;
	/*
	 * dst has room only because every match covers at least 4 bytes: a
	 * shorter one makes ml - 4 wrap, and its length value takes more bits
	 * than the block could save.
	 */
	for (i = 0; i < n; i++) {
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
	return pos == SEQLZ_BLOCK_SIZE;
}

unsigned int seqlz_encode(struct seqlz_state *st,
			  const struct seqlz_sequence *seq, unsigned int n,
			  const void *block, void *dst)
{
	struct seqlz_encoder e;
	const u8 *in = block;
	unsigned int i;

	if (!are_a_block(seq, n))
		return 0;
	encoder_init(&e, block, dst);
	for (i = 0; i < n; i++) {
		unsigned int ml = i + 1 == n ? 0U : seq[i].match;

		encode_seq(&e, in, seq[i].literals, ml, seq[i].offset);
		in += seq[i].literals + ml;
	}
	return encoder_finish(&e, block, dst, st->slots);
}
