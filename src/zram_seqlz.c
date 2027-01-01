// SPDX-License-Identifier: GPL-2.0-only OR MIT
/*
 * seqlz as a zram backend calls it, for the benchmarks. The tables are fixed,
 * part of the format (docs/format.md), so zram's dictionary is ignored, as lzo
 * ignores it.
 */
#include "seqlz.h"
#include "zram_codec.h"

/* the tables are one object for all devices, built in, as the kernel's */
static int setup(struct bench_params *p)
{
	if (p->page_size != SEQLZ_BLOCK_SIZE)
		return -1;
	return 0;
}

static void release(struct bench_params *p)
{
	(void)p;
}

static int create_cctx(struct bench_params *p, struct bench_stream *s)
{
	(void)p;
	s->context = bench_zalloc(SEQLZ_MEM_COMPRESS, &s->allocated);
	return s->context ? 0 : -1;
}

static int create_dctx(struct bench_params *p, struct bench_stream *s)
{
	(void)p;
	s->context = bench_zalloc(SEQLZ_MEM_DECOMPRESS, &s->allocated);
	return s->context ? 0 : -1;
}

static void destroy(struct bench_stream *s)
{
	bench_free(s->context, &s->allocated);
	s->context = NULL;
}

static int compress(struct bench_params *p, struct bench_stream *s,
		    const void *src, unsigned int src_len, void *dst,
		    unsigned int *dst_len)
{
	(void)p;
	if (src_len != SEQLZ_BLOCK_SIZE || *dst_len < SEQLZ_COMPRESS_BOUND)
		return -1;
	*dst_len = seqlz_compress(src, dst, s->context);
	return 0;
}

static int decompress(struct bench_params *p, struct bench_stream *s,
		      const void *src, unsigned int src_len, void *dst,
		      unsigned int *dst_len)
{
	(void)p;
	bench_prefetch_page(src, src_len, dst, SEQLZ_BLOCK_SIZE);
	if (*dst_len < SEQLZ_BLOCK_SIZE ||
	    seqlz_decompress(src, src_len, dst, s->context))
		return -1;
	*dst_len = SEQLZ_BLOCK_SIZE;
	return 0;
}

const struct bench_codec bench_codec_seqlz = {
	.name = "seqlz",
	.setup_params = setup,
	.release_params = release,
	.create_cctx = create_cctx,
	.destroy_cctx = destroy,
	.create_dctx = create_dctx,
	.destroy_dctx = destroy,
	.compress = compress,
	.decompress = decompress,
};
