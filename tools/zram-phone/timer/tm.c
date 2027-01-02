// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * tm.ko: how long zram's codec takes inside a real workload, on which cores and for whom. It registers
 * tm-<codec> for each codec below, which hands every page to <codec>, by its crypto name, and times the
 * call. /proc/tm has the counts and a histogram per
 *
 *   phase      0 or 1, the parameter phase, which the workload sets, e.g. while an app is launched
 *   cpu
 *   op         w compression, r decompression
 *   who        k kswapd, f a process with oom_score_adj <= 0, the app in front and the system, b the rest
 *   prefetch   1 if the compressed data was prefetched before the decoder, inside the timed part. pf is
 *              the share of the pages in 256ths, drawn at random per page. For tm-variants the number of the
 *              variant, from 0
 *
 * tm-variants compares up to 4 builds of a codec that read each other's blocks: variants=seqlz-a,seqlz-b
 * names them, and every 67 ms another one, drawn from the time, does all the work of all cores. So they
 * see the same workload, with every module's tables and code as cold as the workload leaves them.
 *
 * zram calls a codec with preemption disabled, so the slots of a core need no lock. Only for measuring
 * on the Mi 9T (Linux 4.14).
 */
#include <linux/cpufreq.h>
#include <linux/crypto.h>
#include <linux/err.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/prefetch.h>
#include <linux/proc_fs.h>
#include <linux/sched.h>
#include <linux/sched/clock.h>
#include <linux/sched/signal.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>

#define CPUS 8
#define BUCKETS 112 /* 8 per octave from 256 ns to 4 ms */
#define VARIANTS 4
#define TURN_SHIFT 26 /* a turn of tm-variants is 2^26 ns */
#define LONG_NS 300000 /* longer: an interrupt, not in the sums */

static int phase, pf = 128, adj = 9999;
module_param(phase, int, 0644);
module_param(pf, int, 0644);
/* insmod's own oom_score_adj, not 0, to find it in this kernel's structures: see find_adj() */
module_param(adj, int, 0444);

static char *variants[VARIANTS];
static int n_variants;
module_param_array(variants, charp, &n_variants, 0444);

struct slot {
	u64 n, ns, cycles, bytes, n_long; /* cycles: ns * MHz / 1000 */
	u32 hist[BUCKETS];
} ____cacheline_aligned;

static struct slot slots[2][CPUS][2][3][VARIANTS];
static u32 rnd[CPUS][16];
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

static unsigned int bucket(u64 ns)
{
	unsigned int l;

	if (ns < 256)
		return 0;
	l = fls64(ns) - 1;
	return min_t(unsigned int, (l - 8) * 8 + ((ns >> (l - 3)) & 7),
		     BUCKETS - 1);
}

static void record(unsigned int cpu, int op, unsigned int which, u64 ns,
		   unsigned int bytes)
{
	struct slot *s = &slots[!!READ_ONCE(phase)][cpu][op][who()][which];

	s->hist[bucket(ns)]++;
	if (ns > LONG_NS) {
		s->n_long++;
		return;
	}
	s->n++;
	s->ns += ns;
	s->cycles += ns * (cpufreq_quick_get(cpu) / 1000) / 1000;
	s->bytes += bytes;
}

static bool draw(unsigned int cpu)
{
	u32 x = rnd[cpu][0];

	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	rnd[cpu][0] = x;
	return (x >> 12 & 255) < READ_ONCE(pf);
}

/* whose turn it is at t, from 0 to n - 1 */
static unsigned int turn(u64 t, unsigned int n)
{
	u32 x = (u32)(t >> TURN_SHIFT) * 0x9e3779b9u;

	x = (x ^ x >> 15) * 0x85ebca6bu;
	return (u64)x * n >> 32;
}

struct tm_ctx {
	struct crypto_comp *inner[VARIANTS];
	unsigned int n; /* 0 for tm-<codec>, which has inner[0] only */
};

static void tm_exit(struct crypto_tfm *tfm)
{
	struct tm_ctx *c = crypto_tfm_ctx(tfm);
	unsigned int i;

	for (i = 0; i < max(c->n, 1u); i++)
		crypto_free_comp(c->inner[i]);
}

static int tm_init(struct crypto_tfm *tfm)
{
	struct tm_ctx *c = crypto_tfm_ctx(tfm);

	c->n = 0;
	c->inner[0] = crypto_alloc_comp(crypto_tfm_alg_name(tfm) + 3, 0, 0);
	return PTR_ERR_OR_ZERO(c->inner[0]);
}

static int tm_init_variants(struct crypto_tfm *tfm)
{
	struct tm_ctx *c = crypto_tfm_ctx(tfm);
	unsigned int i;

	if (!n_variants)
		return -EINVAL;
	for (i = 0; i < n_variants; i++) {
		c->inner[i] = crypto_alloc_comp(variants[i], 0, 0);
		if (IS_ERR(c->inner[i])) {
			int ret = PTR_ERR(c->inner[i]);

			while (i--)
				crypto_free_comp(c->inner[i]);
			return ret;
		}
	}
	c->n = n_variants;
	return 0;
}

static int tm_compress(struct crypto_tfm *tfm, const u8 *src, unsigned int slen,
		       u8 *dst, unsigned int *dlen)
{
	struct tm_ctx *c = crypto_tfm_ctx(tfm);
	unsigned int cpu = get_cpu();
	u64 t = sched_clock();
	unsigned int v = c->n ? turn(t, c->n) : 0;
	int ret = crypto_comp_compress(c->inner[v], src, slen, dst, dlen);

	record(cpu, 0, v, sched_clock() - t, *dlen);
	put_cpu();
	return ret;
}

static int tm_decompress(struct crypto_tfm *tfm, const u8 *src,
			 unsigned int slen, u8 *dst, unsigned int *dlen)
{
	struct tm_ctx *c = crypto_tfm_ctx(tfm);
	unsigned int i, cpu = get_cpu();
	bool p = !c->n && draw(cpu);
	u64 t = sched_clock();
	unsigned int v = c->n ? turn(t, c->n) : 0;
	int ret;

	if (p)
		for (i = 0; i < slen; i += 64)
			prefetch(src + i);
	ret = crypto_comp_decompress(c->inner[v], src, slen, dst, dlen);
	record(cpu, 1, c->n ? v : p, sched_clock() - t, slen);
	put_cpu();
	return ret;
}

#define ALG(name, init)                                                 \
	{                                                               \
		.cra_name = "tm-" name,                                 \
		.cra_driver_name = "tm-" name "-generic",               \
		.cra_flags = CRYPTO_ALG_TYPE_COMPRESS,                  \
		.cra_module = THIS_MODULE,                              \
		.cra_ctxsize = sizeof(struct tm_ctx), .cra_init = init, \
		.cra_exit = tm_exit, .cra_u = {                         \
			.compress = { .coa_compress = tm_compress,      \
				      .coa_decompress = tm_decompress } \
		}                                                       \
	}

static struct crypto_alg algs[] = {
	ALG("lzo", tm_init),	    ALG("lz4", tm_init),
	ALG("zstd", tm_init),	    ALG("zstd-4k", tm_init),
	ALG("seqlz-main", tm_init), ALG("variants", tm_init_variants),
};

/* a line per slot in use: phase cpu op who prefetch n ns cycles bytes n_long, then the histogram */
static int tm_show(struct seq_file *m, void *v)
{
	unsigned int i, b;

	for (i = 0; i < sizeof(slots) / sizeof(struct slot); i++) {
		const struct slot *s = (const struct slot *)slots + i;

		if (!s->n && !s->n_long)
			continue;
		seq_printf(m, "%u %u %c %c %u %llu %llu %llu %llu %llu",
			   i / (6 * VARIANTS) / CPUS, i / (6 * VARIANTS) % CPUS,
			   "wr"[i / (3 * VARIANTS) % 2],
			   "kfb"[i / VARIANTS % 3], i % VARIANTS, s->n, s->ns,
			   s->cycles, s->bytes, s->n_long);
		for (b = 0; b < BUCKETS; b++)
			seq_printf(m, " %u", s->hist[b]);
		seq_putc(m, '\n');
	}
	return 0;
}

static int tm_open(struct inode *inode, struct file *file)
{
	return single_open(file, tm_show, NULL);
}

static const struct file_operations tm_fops = {
	.owner = THIS_MODULE,
	.open = tm_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};

static int __init tm_module_init(void)
{
	int i, ret;

	for (i = 0; i < CPUS; i++)
		rnd[i][0] = 0x9e3779b9u * (i + 1);
	find_adj();
	pr_info("tm: insmod's name %ld bytes further, its oom_score_adj %ld, -1 is not found\n",
		task_shift, adj_shift);
	ret = crypto_register_algs(algs, ARRAY_SIZE(algs));
	if (ret)
		return ret;
	if (!proc_create_data("tm", 0444, NULL, &tm_fops, NULL)) {
		crypto_unregister_algs(algs, ARRAY_SIZE(algs));
		return -ENOMEM;
	}
	return 0;
}

static void __exit tm_module_exit(void)
{
	remove_proc_entry("tm", NULL);
	crypto_unregister_algs(algs, ARRAY_SIZE(algs));
}

module_init(tm_module_init);
module_exit(tm_module_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("times zram's codec inside a workload");
