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
/* room at dst with which seqlz_compress() never fails */
#define SEQLZ_COMPRESS_BOUND (2 * SEQLZ_BLOCK_SIZE)

/*
 * the work memory of seqlz_compress(): the matcher's table of positions, and
 * once the matcher is done, what coding the literals needs
 */
#define SEQLZ_MEM_COMPRESS 8192

#ifndef SEQLZ_LEVELS
/*
 * The levels built, 1 to 3: a build with fewer has no code and no tables of the
 * levels above, and its decoder takes their blocks for invalid. Each level is a
 * patch of its own in the kernel's series; tools/kernel-port/port.py resolves
 * the #if SEQLZ_LEVELS in the copy it writes.
 */
#define SEQLZ_LEVELS 3
#endif
#if SEQLZ_LEVELS < 1 || SEQLZ_LEVELS > 3
#error "SEQLZ_LEVELS is 1, 2 or 3"
#endif

#if SEQLZ_LEVELS >= 3
/*
 * the work memory of seqlz_decompress(): the decoded literals of a block, 16
 * bytes more for the 16-byte copies that read past the last one, and the decode
 * table of a block's own literal table, 1024 entries of 2 bytes
 */
#define SEQLZ_MEM_DECOMPRESS (SEQLZ_BLOCK_SIZE + 16 + 2048)
#else
/*
 * the work memory of seqlz_decompress(): the decoded literals of a block, and
 * 16 bytes more for the 16-byte copies that read past the last one
 */
#define SEQLZ_MEM_DECOMPRESS (SEQLZ_BLOCK_SIZE + 16)
#endif

/*
 * The levels of seqlz_compress(), from the fastest to the smallest blocks: 1
 * keeps the literals as they are, 2 Huffman codes them, or their exclusive or
 * with an earlier byte, where that saves enough, 3 also with a table of the
 * block's own where that saves more.
 */
#define SEQLZ_LEVEL_MIN 1
#if SEQLZ_LEVELS >= 2
#define SEQLZ_LEVEL_DEFAULT 2
#else
#define SEQLZ_LEVEL_DEFAULT 1
#endif
#define SEQLZ_LEVEL_MAX SEQLZ_LEVELS

/**
 * seqlz_compress() - Compress one block
 * @src: the block, SEQLZ_BLOCK_SIZE bytes
 * @dst: where the compressed block goes
 * @dst_len: the bytes at @dst; SEQLZ_COMPRESS_BOUND are always enough, and
 *           more are not used
 * @wrkmem: SEQLZ_MEM_COMPRESS bytes, aligned to 8 bytes as from kmalloc()
 * @level: from SEQLZ_LEVEL_MIN to SEQLZ_LEVEL_MAX
 *
 * Context: Any context. It does not sleep and allocates nothing.
 *
 * Return: the length of the compressed block, -E2BIG if it does not fit into
 * @dst_len bytes, which never happens with SEQLZ_COMPRESS_BOUND, or -EINVAL for
 * another @level. With less room, -E2BIG can also come for a block that would
 * fit: the compressor needs up to 32 bytes beyond the block while it writes it,
 * and at levels 2 and 3 room for the block with raw literals, which it writes
 * first. These levels also code deltas only with SEQLZ_COMPRESS_BOUND bytes:
 * with less, a block can take more bytes.
 */
int seqlz_compress(const void *src, void *dst, unsigned int dst_len,
		   void *wrkmem, int level);

/**
 * seqlz_decompress() - Decompress one block
 * @src: the compressed block
 * @src_len: its length
 * @dst: SEQLZ_BLOCK_SIZE bytes for the block
 * @wrkmem: SEQLZ_MEM_DECOMPRESS bytes, aligned to 8 bytes as from kmalloc(), or
 *          NULL if every block it gets was compressed at SEQLZ_LEVEL_MIN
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
 * Return: 0, or -EINVAL if @src is not a valid block, or a block with coded
 * literals and @wrkmem is NULL.
 */
int seqlz_decompress(const void *src, unsigned int src_len, void *dst,
		     void *wrkmem);

#endif
