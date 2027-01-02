#ifndef CR_DECODE_H
#define CR_DECODE_H

#include <stddef.h>

/* Decodes the compressed block src[0..len) into the 2^p bytes at out, p is 12 or 14.
 * Returns 0 if the block is valid, else -1, and out is undefined then. Any other p gives -1.
 * Reads only src[0..len), writes only out[0..2^p), for any input. Has no state, so it is thread safe. */
int cr_decode(const unsigned char *src, size_t len, unsigned char *out, unsigned int p);

#endif
