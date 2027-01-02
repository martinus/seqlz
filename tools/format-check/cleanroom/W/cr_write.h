#ifndef CR_WRITE_H
#define CR_WRITE_H

#include <stddef.h>

/*
 * Writes a valid compressed block, chosen by choices[0..n), to dst, and the 2^p bytes it decodes to
 * into block. Returns the compressed length, or 0 if cap is too small or p is neither 12 nor 14.
 *
 * cap: 2 * 2^p bytes (8192 for p = 12, 32768 for p = 14) are enough for any choices. Less is fine when
 * the compressed block fits: 0 is returned only if it is longer than cap, and dst is not touched then.
 *
 * Why 2 * 2^p is enough: a literal is at most 10 bits. A sequence has besides its literals at most
 * 4 + 12 bits of escaped token, 14 offset bits, and if ll >= 15 and if ml >= 35 at most 8 + 13 bits of
 * length value each. In each of these cases that is at most 12 bits per byte it writes (30 bits for
 * ml = 4, 51 + 10 * ll for ll >= 15, 72 + 10 * ll for ml >= 35). So literals and sequences are at most
 * 1.5 * 2^p bytes, and the header, the last bytes of 8 streams and of B at most 24 more.
 *
 * choices may be NULL if n is 0. The function has no state, and uses about 110 KiB of stack.
 * block is written even if cap is too small.
 */
size_t cr_write(const unsigned char *choices, size_t n, unsigned char *dst, size_t cap,
                unsigned char *block, unsigned int p);

#endif
