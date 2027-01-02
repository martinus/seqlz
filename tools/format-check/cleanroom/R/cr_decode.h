#ifndef CR_DECODE_H
#define CR_DECODE_H

#include <stddef.h>

/*
 * Decodes the seqlz block src[0..len) of 2^p bytes, p = 12 or 14, see seqlz.rst.
 * Returns 0 and fills out[0..2^p) if the block is valid, else -1 (out is then
 * undefined). src and out must not overlap.
 */
int cr_decode(const unsigned char *src, size_t len, unsigned char *out, unsigned int p);

#endif
