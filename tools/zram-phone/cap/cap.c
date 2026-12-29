// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * cap.ko: a uniform sample of the pages that zram's codec compresses and of those it decompresses, while
 * a workload runs. It registers cap-<codec>, which hands every page to <codec> and keeps some of them:
 * all of the first KEEP pages, later each page with the chance that makes every page since the start
 * equally likely to be in the sample (reservoir sampling), for writes and reads on their own. A dump of
 * the zram device has each page once, however often it is written or read; this has them as often as the
 * codec does the work.
 *
 *   /proc/cap_w, /proc/cap_r            the pages, 4096 bytes each
 *   /proc/cap_w_info, /proc/cap_r_info  a line per page: number of the call, compressed size, k kswapd,
 *                                       f the app in front and the system, b the rest, the thread's name
 *   parameter on                        1 starts a new sample, 0 stops
 *
 * The pages hold what the phone's memory holds, passwords as well: keep them off every public place.
 * Only for the Mi 9T (Linux 4.14).
 */
#include <linux/crypto.h>
#include <linux/err.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/random.h>
#include <linux/sched.h>
#include <linux/sched/signal.h>
#include <linux/seq_file.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>

static int keep = 20000, adj = 9999;
module_param(keep, int, 0444);
/* insmod's own oom_score_adj, not 0, to find it in this kernel's structures: see find_adj() */
module_param(adj, int, 0444);

struct info {
	u64 call;
	u32 bytes;
	char who;
	char name[16];
};

static struct sample {
	spinlock_t lock;
	u64 calls;
	u8 *pages;
	struct info *info;
} samples[2];
static int on;
static long task_shift = -1, adj_shift = -1;

/* where the phone has a field that the headers have at p in task_struct, the current task's signal_struct */
static const char *signal_of_current(void)
{
	return *(const char *const *)((const char *)&current->signal +
				      task_shift);
}

static short current_adj(void)
{
	return *(const short *)(signal_of_current() +
				offsetof(struct signal_struct, oom_score_adj) +
				adj_shift);
}

/*
 * The phone's kernel is not built from the published source: its task_struct has 8 bytes more before the
 * name, which is right behind signal. So both offsets are searched, by insmod's name and its adj.
 */
static void find_adj(void)
{
	const char *sig;
	char name[7];
	long i;
	short v;

	for (i = -64; i <= 64 && task_shift < 0; i += 8)
		if (!probe_kernel_read(name, current->comm + i, sizeof(name)) &&
		    !memcmp(name, "insmod", 7))
			task_shift = i;
	if (task_shift < 0)
		return;
	sig = signal_of_current() +
	      offsetof(struct signal_struct, oom_score_adj);
	for (i = 0; i <= 128 && adj_shift < 0; i += 2)
		if (!probe_kernel_read(&v, sig + i, sizeof(v)) && v == adj)
			adj_shift = i;
}

static int who(void)
{
	if (current->flags & PF_KSWAPD)
		return 0;
	if (adj_shift < 0 || current->flags & PF_KTHREAD)
		return 2;
	return current_adj() <= 0 ? 1 : 2;
}

static int set_on(const char *val, const struct kernel_param *kp)
{
	int i, ret = param_set_int(val, kp);

	for (i = 0; !ret && on && i < 2; i++) {
		spin_lock(&samples[i].lock);
		samples[i].calls = 0;
		spin_unlock(&samples[i].lock);
	}
	return ret;
}

static const struct kernel_param_ops on_ops = { .set = set_on,
						.get = param_get_int };
module_param_cb(on, &on_ops, &on, 0644);

static void take(struct sample *s, const u8 *page, unsigned int bytes)
{
	struct info *in;
	u64 at;

	if (!READ_ONCE(on))
		return;
	spin_lock(&s->lock);
	at = s->calls++;
	if (at >= keep)
		at = (u64)prandom_u32() * s->calls >> 32;
	if (at < keep) {
		in = &s->info[at];
		memcpy(s->pages + at * PAGE_SIZE, page, PAGE_SIZE);
		in->call = s->calls;
		in->bytes = bytes;
		in->who = "kfb"[who()];
		memcpy(in->name,
		       current->comm + (task_shift < 0 ? 0 : task_shift), 15);
	}
	spin_unlock(&s->lock);
}

struct cap_ctx {
	struct crypto_comp *inner;
};

static int cap_init(struct crypto_tfm *tfm)
{
	struct cap_ctx *c = crypto_tfm_ctx(tfm);

	c->inner = crypto_alloc_comp(crypto_tfm_alg_name(tfm) + 4, 0, 0);
	return PTR_ERR_OR_ZERO(c->inner);
}

static void cap_exit(struct crypto_tfm *tfm)
{
	crypto_free_comp(((struct cap_ctx *)crypto_tfm_ctx(tfm))->inner);
}

static int cap_compress(struct crypto_tfm *tfm, const u8 *src,
			unsigned int slen, u8 *dst, unsigned int *dlen)
{
	struct cap_ctx *c = crypto_tfm_ctx(tfm);
	int ret = crypto_comp_compress(c->inner, src, slen, dst, dlen);

	if (slen == PAGE_SIZE)
		take(&samples[0], src, ret ? PAGE_SIZE : *dlen);
	return ret;
}

static int cap_decompress(struct crypto_tfm *tfm, const u8 *src,
			  unsigned int slen, u8 *dst, unsigned int *dlen)
{
	struct cap_ctx *c = crypto_tfm_ctx(tfm);
	int ret = crypto_comp_decompress(c->inner, src, slen, dst, dlen);

	if (!ret && *dlen == PAGE_SIZE)
		take(&samples[1], dst, slen);
	return ret;
}

#define ALG(name)                                                            \
	{                                                                    \
		.cra_name = "cap-" name,                                     \
		.cra_driver_name = "cap-" name "-generic",                   \
		.cra_flags = CRYPTO_ALG_TYPE_COMPRESS,                       \
		.cra_module = THIS_MODULE,                                   \
		.cra_ctxsize = sizeof(struct cap_ctx), .cra_init = cap_init, \
		.cra_exit = cap_exit, .cra_u = {                             \
			.compress = { .coa_compress = cap_compress,          \
				      .coa_decompress = cap_decompress }     \
		}                                                            \
	}

static struct crypto_alg algs[] = { ALG("lz4"), ALG("seqlz-main-2"),
				    ALG("seqlz-main-3") };

static u64 kept(const struct sample *s)
{
	return min_t(u64, s->calls, keep);
}

static ssize_t pages_read(struct file *file, char __user *buf, size_t len,
			  loff_t *pos)
{
	const struct sample *s = PDE_DATA(file_inode(file));

	return on ? -EBUSY :
		    simple_read_from_buffer(buf, len, pos, s->pages,
					    kept(s) * PAGE_SIZE);
}

static const struct file_operations pages_fops = {
	.owner = THIS_MODULE,
	.read = pages_read,
	.llseek = default_llseek,
};

static void *info_start(struct seq_file *m, loff_t *pos)
{
	const struct sample *s = m->private;

	return *pos < kept(s) ? &s->info[*pos] : NULL;
}

static void *info_next(struct seq_file *m, void *v, loff_t *pos)
{
	++*pos;
	return info_start(m, pos);
}

static void info_stop(struct seq_file *m, void *v)
{
}

static int info_show(struct seq_file *m, void *v)
{
	const struct info *in = v;

	seq_printf(m, "%llu\t%u\t%c\t%.15s\n", in->call, in->bytes, in->who,
		   in->name);
	return 0;
}

static const struct seq_operations info_ops = { .start = info_start,
						.next = info_next,
						.stop = info_stop,
						.show = info_show };

static int info_open(struct inode *inode, struct file *file)
{
	int ret = on ? -EBUSY : seq_open(file, &info_ops);

	if (!ret)
		((struct seq_file *)file->private_data)->private =
			PDE_DATA(inode);
	return ret;
}

static const struct file_operations info_fops = {
	.owner = THIS_MODULE,
	.open = info_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = seq_release,
};

static void clean(void)
{
	int i;

	remove_proc_entry("cap_w", NULL);
	remove_proc_entry("cap_r", NULL);
	remove_proc_entry("cap_w_info", NULL);
	remove_proc_entry("cap_r_info", NULL);
	for (i = 0; i < 2; i++) {
		vfree(samples[i].pages);
		vfree(samples[i].info);
	}
}

static int __init cap_module_init(void)
{
	int i, ret;

	find_adj();
	pr_info("cap: insmod's name %ld bytes further, its oom_score_adj %ld, -1 is not found\n",
		task_shift, adj_shift);
	for (i = 0; i < 2; i++) {
		struct sample *s = &samples[i];

		spin_lock_init(&s->lock);
		s->pages = vmalloc((size_t)keep * PAGE_SIZE);
		s->info = vzalloc((size_t)keep * sizeof(*s->info));
		if (!s->pages || !s->info) {
			clean();
			return -ENOMEM;
		}
	}
	proc_create_data("cap_w", 0400, NULL, &pages_fops, &samples[0]);
	proc_create_data("cap_r", 0400, NULL, &pages_fops, &samples[1]);
	proc_create_data("cap_w_info", 0400, NULL, &info_fops, &samples[0]);
	proc_create_data("cap_r_info", 0400, NULL, &info_fops, &samples[1]);
	ret = crypto_register_algs(algs, ARRAY_SIZE(algs));
	if (ret)
		clean();
	return ret;
}

static void __exit cap_module_exit(void)
{
	crypto_unregister_algs(algs, ARRAY_SIZE(algs));
	clean();
}

module_init(cap_module_init);
module_exit(cap_module_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("a sample of the pages zram's codec sees in a workload");
