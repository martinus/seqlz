// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * Valid blocks by construction, step 5 of docs/format-check.md: the clean-room agent W's writer,
 * cr_write() of tools/format-check/cleanroom/W/, takes the input as the bytes that pick each choice the
 * format leaves open, also the ones seqlz_compress() never makes, and writes a valid block and the page it
 * decodes to. Every decoder of decoders.h must decode the block to that page. Then the last three bytes
 * of the input damage the block at one place, a bit flipped or a cut, and the decoders must agree on it.
 * The first byte picks the block size, 16 KiB for one input in 4, as seqlz_decompress() does 4 KiB only.
 * A difference is a bug in W, in a decoder, or a place where docs/format.md is not clear: W read it too.
 */
#include "cr_write.h"
#include "decoders.h"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    /* two blocks are enough for any choices, see cr_write.h */
    static unsigned char dst[2U << SEQLZ_MAX_BLOCK_BITS], page[1U << SEQLZ_MAX_BLOCK_BITS];
    unsigned int p;
    size_t len, at;

    if (!size)
        return 0;
    decoders_init();
    p = data[0] & 3U ? SEQLZ_BLOCK_BITS : SEQLZ_MAX_BLOCK_BITS;
    data++;
    size--;
    len = cr_write(data, size, dst, (size_t)2 << p, page, p);
    if (!len)
        abort();
    if (!decoders_agree_on(dst, len, page, p))
        abort();
    if (size < 3)
        return 0;
    /* the damage: data[size - 3] and [size - 2] where, data[size - 1] which bit, or a cut there */
    at = ((size_t)data[size - 3] << 8 | data[size - 2]) % len;
    if (data[size - 1] < 128)
        dst[at] ^= (unsigned char)(1U << (data[size - 1] & 7U));
    else
        len = at;
    if (!decoders_agree_on(dst, len, NULL, p))
        abort();
    return 0;
}
