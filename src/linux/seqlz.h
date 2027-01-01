/* SPDX-License-Identifier: GPL-2.0-only OR MIT */
/*
 * seqlz: compression of single blocks of 4 KiB, for zram, where a block is one
 * memory page with 4 KiB pages. An LZ format whose sequences and literals are
 * Huffman coded with tables that are part of the format.
 * Documentation/staging/seqlz.rst specifies the format. It is not a stable
 * format: a compressed block is for in-memory use by the kernel that wrote it,
 * as in zram, not for storage.
 */
#ifndef _LINUX_SEQLZ_H
#define _LINUX_SEQLZ_H

/* the bytes of a block, whatever PAGE_SIZE is */
#define SEQLZ_BLOCK_SIZE 4096U
/* the bytes at the dst of seqlz_compress() */
#define SEQLZ_COMPRESS_BOUND (2 * SEQLZ_BLOCK_SIZE)

/*
 * the work memory of seqlz_compress(): the matcher's table of positions, and
 * once the matcher is done, what coding the literals needs
 */
#define SEQLZ_MEM_COMPRESS 8192
/*
 * the work memory of seqlz_decompress(): the decoded literals of a block, and
 * 16 bytes more for the 16-byte copies that read past the last one
 */
#define SEQLZ_MEM_DECOMPRESS (SEQLZ_BLOCK_SIZE + 16)

/**
 * seqlz_compress() - Compress one block
 * @src: the block, SEQLZ_BLOCK_SIZE bytes
 * @dst: where the compressed block goes, SEQLZ_COMPRESS_BOUND bytes, all of
 *       which it may write to
 * @wrkmem: SEQLZ_MEM_COMPRESS bytes, aligned to 8 bytes as from kmalloc()
 *
 * It never fails. A block that does not compress can take more than
 * SEQLZ_BLOCK_SIZE bytes.
 *
 * Context: Any context. It does not sleep and allocates nothing.
 *
 * Return: the length of the compressed block.
 */
unsigned int seqlz_compress(const void *src, void *dst, void *wrkmem);

/**
 * seqlz_decompress() - Decompress one block
 * @src: the compressed block
 * @src_len: its length
 * @dst: SEQLZ_BLOCK_SIZE bytes for the block
 * @wrkmem: SEQLZ_MEM_DECOMPRESS bytes, aligned to 8 bytes as from kmalloc()
 *
 * Safe for any input: it reads only the @src_len bytes at @src, @dst and
 * @wrkmem, writes only @dst and @wrkmem, and its time is bounded by the
 * block size, not by @src_len. After an error, @dst holds bytes of no meaning,
 * but none of an earlier block that @wrkmem still has.
 *
 * @dst may be a page that others write to at the same time, e.g. the buffer of
 * a read with O_DIRECT: the decoder reads back from it only literals and the
 * bytes that a match or a delta copies. They can then be wrong, but the return
 * value and the memory it reads and writes stay the same. @src may be such a
 * page too, as for a page that zram has written back compressed: then the block
 * and the return value can be wrong.
 *
 * Context: Any context. It does not sleep and allocates nothing.
 *
 * Return: 0, or -EINVAL if @src is not a valid block.
 */
int seqlz_decompress(const void *src, unsigned int src_len, void *dst,
		     void *wrkmem);

#endif
