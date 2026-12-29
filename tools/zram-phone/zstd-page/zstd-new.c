// SPDX-License-Identifier: GPL-2.0-only
/*
 * zstd-new: zstd level 3 of a current kernel, its lib/zstd linked into this module and called as zram's
 * backend_zstd.c does without a dictionary. The phone's own library is the one of Linux 4.14.
 */
#include <linux/crypto.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/vmalloc.h>
#include "zstd_new.h"

struct ctx {
	zstd_cctx *c;
	zstd_dctx *d;
	void *cmem, *dmem;
};

static zstd_parameters prm;

static void z_exit(struct crypto_tfm *tfm)
{
	struct ctx *x = crypto_tfm_ctx(tfm);

	vfree(x->cmem);
	vfree(x->dmem);
}

static int z_init(struct crypto_tfm *tfm)
{
	struct ctx *x = crypto_tfm_ctx(tfm);
	size_t c = zstd_cctx_workspace_bound(&prm.cParams),
	       d = zstd_dctx_workspace_bound();

	x->cmem = vzalloc(c);
	x->dmem = vzalloc(d);
	if (x->cmem && x->dmem) {
		x->c = zstd_init_cctx(x->cmem, c);
		x->d = zstd_init_dctx(x->dmem, d);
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
	size_t n = zstd_compress_cctx(x->c, dst, *dlen, src, slen, &prm);

	if (zstd_is_error(n))
		return -EINVAL;
	*dlen = n;
	return 0;
}

static int z_decompress(struct crypto_tfm *tfm, const u8 *src,
			unsigned int slen, u8 *dst, unsigned int *dlen)
{
	struct ctx *x = crypto_tfm_ctx(tfm);
	size_t n = zstd_decompress_dctx(x->d, dst, *dlen, src, slen);

	if (zstd_is_error(n))
		return -EINVAL;
	*dlen = n;
	return 0;
}

static struct crypto_alg alg = {
	.cra_name = "zstd-new",
	.cra_driver_name = "zstd-new-generic",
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
	prm = zstd_get_params(3, 4096);
	pr_info("zstd-new: %u, window/hash/chain log %u/%u/%u, work memory %zu and %zu\n",
		ZSTD_VERSION_NUMBER, prm.cParams.windowLog, prm.cParams.hashLog,
		prm.cParams.chainLog, zstd_cctx_workspace_bound(&prm.cParams),
		zstd_dctx_workspace_bound());
	return crypto_register_alg(&alg);
}

static void __exit z_module_exit(void)
{
	crypto_unregister_alg(&alg);
}

module_init(z_module_init);
module_exit(z_module_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION(
	"a current kernel's zstd level 3 for 4 KiB inputs, for measuring");
