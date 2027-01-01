/* SPDX-License-Identifier: GPL-2.0-only OR MIT */
#ifndef SEQLZ_H
#define SEQLZ_H

/*
 * seqlz for userspace: the harness, the tests and the tools call these, and
 * the interface the kernel has, linux/seqlz.h.
 */

#include "seqlz_internal.h"

/* a sequence as the matcher finds it, see seqlz_find() */
struct seqlz_sequence {
	u16 literals;
	u16 match; /* 0 for the last sequence */
	u16 offset;
};

/**
 * seqlz_tables_build() - Build the codes and decode tables from code lengths
 * @t: the tables to write
 * @lengths: the code lengths, e.g. seqlz_default_lengths
 *
 * The codec uses seqlz_tables, which a program for the build host writes with
 * this from seqlz_default_lengths, see tools/gen-tables/. The tests build
 * others.
 *
 * Return: 0, or -EINVAL if the lengths are not a complete prefix code: a code
 * longer than its table allows, more codes than fit, gaps, or none at all; or
 * if a symbol the encoder may have to write has no code.
 */
int seqlz_tables_build(struct seqlz_tables *t,
		       const struct seqlz_lengths *lengths);

/*
 * the code lengths of the format, see seqlz_lengths.c
 */
extern const struct seqlz_lengths seqlz_default_lengths;
extern const u8 seqlz_lit_sets[SEQLZ_LIT_SETS][256];

/* every sequence but the last covers at least 4 bytes of the block */
#define SEQLZ_MAX_SEQUENCES (SEQLZ_BLOCK_SIZE / 4U + 1U)

/**
 * seqlz_find() - The sequences of a block, as the compressor finds them
 * @st: the matcher's state
 * @src: the block, SEQLZ_BLOCK_SIZE bytes
 * @seq: room for SEQLZ_MAX_SEQUENCES sequences
 *
 * For tests and tools. The last sequence has no match; the literals are the
 * bytes of the block no match covers.
 *
 * Return: the number of sequences.
 */
unsigned int seqlz_find(struct seqlz_state *st, const void *src,
			struct seqlz_sequence *seq);

/**
 * seqlz_encode() - Write a compressed block from given sequences
 * @st: work memory, its content does not matter
 * @seq: the sequences, the last one with match 0
 * @n: how many
 * @block: the block the sequences describe, which has their literals
 * @dst: where the compressed block goes, SEQLZ_COMPRESS_BOUND bytes
 *
 * For tests and tools, which make their own sequences: the same bytes as
 * seqlz_compress() for the sequences of seqlz_find().
 *
 * The sequences describe a block if each but the last has a match of at least
 * 4 bytes, with an offset from 1 to the bytes of the block before the match,
 * and the literals and matches add up to the block.
 *
 * Return: the length of the compressed block, or 0 if the sequences do not
 * describe a block.
 */
unsigned int seqlz_encode(struct seqlz_state *st,
			  const struct seqlz_sequence *seq, unsigned int n,
			  const void *block, void *dst);

#endif
