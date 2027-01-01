// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * seqlz as a crypto compressor for zram on Linux 4.14, which takes any
 * registered compressor by name. Only for measuring on the Mi 9T; the tables
 * are compiled in. build.sh renames it to seqlz-<name>, so that several builds
 * can be loaded at the same time.
 */
#include <linux/crypto.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/prefetch.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>

#include "seqlz.h"

/*
 * The page's compressed data prefetched before it is decoded, as the kernel's
 * backend does (../kernel-port/backend_seqlz.c). pf=0 is without it,
 * prefetch/pfread.c switches it.
 */
static bool q_pf = true;
module_param_named(pf, q_pf, bool, 0644);

static void q_prefetch(const u8 *src, unsigned int slen)
{
	unsigned int i;

	if (READ_ONCE(q_pf))
		for (i = 0; i < slen; i += 64)
			prefetch(src + i);
}

/*
 * per tfm, so per CPU in zram: the work memory of the compressor and of the
 * decoder
 */
struct q_ctx {
	struct seqlz_state st;
	unsigned char scratch[SEQLZ_MEM_DECOMPRESS];
};

static int q_compress(struct crypto_tfm *tfm, const u8 *src, unsigned int slen,
		      u8 *dst, unsigned int *dlen)
{
	struct q_ctx *c = crypto_tfm_ctx(tfm);

	if (slen != SEQLZ_BLOCK_SIZE || *dlen < SEQLZ_COMPRESS_BOUND)
		return -EINVAL;
	*dlen = seqlz_compress(src, dst, &c->st);
	return 0;
}

static int q_decompress(struct crypto_tfm *tfm, const u8 *src,
			unsigned int slen, u8 *dst, unsigned int *dlen)
{
	struct q_ctx *c = crypto_tfm_ctx(tfm);

	if (*dlen < SEQLZ_BLOCK_SIZE)
		return -EINVAL;
	q_prefetch(src, slen);
	if (seqlz_decompress(src, slen, dst, c->scratch))
		return -EINVAL;
	*dlen = SEQLZ_BLOCK_SIZE;
	return 0;
}

/* build.sh puts the build's name into both names */
static struct crypto_alg alg = {
	.cra_name = "seqlz",
	.cra_driver_name = "seqlz-generic",
	.cra_flags = CRYPTO_ALG_TYPE_COMPRESS,
	.cra_ctxsize = sizeof(struct q_ctx),
	.cra_module = THIS_MODULE,
	.cra_u = { .compress = { .coa_compress = q_compress,
				 .coa_decompress = q_decompress } },
};

static int __init q_init(void)
{
	return crypto_register_alg(&alg);
}

static void __exit q_exit(void)
{
	crypto_unregister_alg(&alg);
}

module_init(q_init);
module_exit(q_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("seqlz for zram, for measuring");
