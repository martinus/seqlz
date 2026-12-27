// SPDX-License-Identifier: GPL-2.0-only
/*
 * zstd-4k: zstd level 3 as zram's own backend calls it since Linux 6.12, with the parameters for an input
 * of 4 KiB. crypto/zstd.c, which zram used before that, passes size 0, unknown, and zstd then takes
 * the tables for large inputs. Same library, lib/zstd of the phone's 4.14, whose modules it needs.
 */
#include <linux/crypto.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/vmalloc.h>
#include <linux/zstd.h>

struct ctx {
	ZSTD_CCtx *c;
	ZSTD_DCtx *d;
	void *cmem, *dmem;
};

static ZSTD_parameters params(void)
{
	return ZSTD_getParams(3, 4096, 0);
}

static void z_exit(struct crypto_tfm *tfm)
{
	struct ctx *x = crypto_tfm_ctx(tfm);

	vfree(x->cmem);
	vfree(x->dmem);
}

static int z_init(struct crypto_tfm *tfm)
{
	struct ctx *x = crypto_tfm_ctx(tfm);
	size_t c = ZSTD_CCtxWorkspaceBound(params().cParams),
	       d = ZSTD_DCtxWorkspaceBound();

	x->cmem = vzalloc(c);
	x->dmem = vzalloc(d);
	if (x->cmem && x->dmem) {
		x->c = ZSTD_initCCtx(x->cmem, c);
		x->d = ZSTD_initDCtx(x->dmem, d);
		if (x->c && x->d)
			return 0;
	}
	z_exit(tfm);
	return -ENOMEM;
}

static int z_compress(struct crypto_tfm *tfm, const u8 *src, unsigned int slen,
		      u8 *dst, unsigned int *dlen)
{
	struct ctx *x = crypto_tfm_ctx(tfm);
	size_t n = ZSTD_compressCCtx(x->c, dst, *dlen, src, slen, params());

	if (ZSTD_isError(n))
		return -EINVAL;
	*dlen = n;
	return 0;
}

static int z_decompress(struct crypto_tfm *tfm, const u8 *src,
			unsigned int slen, u8 *dst, unsigned int *dlen)
{
	struct ctx *x = crypto_tfm_ctx(tfm);
	size_t n = ZSTD_decompressDCtx(x->d, dst, *dlen, src, slen);

	if (ZSTD_isError(n))
		return -EINVAL;
	*dlen = n;
	return 0;
}

static struct crypto_alg alg = {
	.cra_name = "zstd-4k",
	.cra_driver_name = "zstd-4k-generic",
	.cra_flags = CRYPTO_ALG_TYPE_COMPRESS,
	.cra_ctxsize = sizeof(struct ctx),
	.cra_module = THIS_MODULE,
	.cra_init = z_init,
	.cra_exit = z_exit,
	.cra_u = { .compress = { .coa_compress = z_compress,
				 .coa_decompress = z_decompress } },
};

static int __init z_module_init(void)
{
	ZSTD_parameters big = ZSTD_getParams(3, 0, 0), page = params();

	pr_info("zstd-4k: window/hash/chain log %u/%u/%u, work memory %zu; crypto/zstd.c %u/%u/%u, %zu\n",
		page.cParams.windowLog, page.cParams.hashLog,
		page.cParams.chainLog, ZSTD_CCtxWorkspaceBound(page.cParams),
		big.cParams.windowLog, big.cParams.hashLog,
		big.cParams.chainLog, ZSTD_CCtxWorkspaceBound(big.cParams));
	return crypto_register_alg(&alg);
}

static void __exit z_module_exit(void)
{
	crypto_unregister_alg(&alg);
}

module_init(z_module_init);
module_exit(z_module_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("zstd level 3 for 4 KiB inputs, for measuring");
