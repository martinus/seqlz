// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * pfread <pages file> <algo> [passes] [module]: reads from zrampf0 (build.sh) with its prefetches on and off, on
 * the phone. The pages are written in regions of 64 KiB and read back with O_DIRECT, 4, 16 or 64 KiB per
 * read, i.e. per bio, as a fault for one page or for a large folio does. "cold" reads 4 MiB of other data
 * before each region, "warm" reads the region itself. Every pass takes all configurations of a region in
 * random order. Prints us per page: the mean over the regions of the median over the passes, and the
 * difference to the same read without a prefetch with its standard error. Every page is compared.
 * With the name of a codec's module, whose parameter pf ../glue.c has, it compares that module's own
 * prefetch, on every core and on the A55 only, instead of the ones for the next page.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define REGION 65536
#define EVICT (4u << 20)
#define MAX_PASSES 9
static const struct {
	int kib, pf;
	const char *what;
} cfg_zram[] = {
	{ 4, 0, "off" },	 { 4, 0, "off again" },	 { 4, 32, "this" },
	{ 4, 16, "next" },	 { 4, 48, "this+next" }, { 4, 80, "next L2" },
	{ 16, 0, "off" },	 { 16, 4, "next" },	 { 64, 0, "off" },
	{ 64, 0, "off again" },	 { 64, 32, "this" },	 { 64, 4, "next" },
	{ 64, 36, "this+next" }, { 64, 68, "next L2" },
}, cfg_codec[] = { /* 256 and 512: 1 and 2 of the codec's module */
	{ 4, 0, "off" },	{ 4, 0, "off again" },	  { 4, 32, "this" },
	{ 4, 256, "codec" },	{ 4, 512, "codec A55" },  { 4, 0, "off 3rd" },
	{ 16, 0, "off" },	{ 16, 256, "codec" },	  { 64, 0, "off" },
	{ 64, 0, "off again" }, { 64, 32, "this" },	  { 64, 256, "codec" },
	{ 64, 512, "codec A55" }, { 64, 0, "off 3rd" },
}, *cfg = cfg_zram;
#define N (sizeof cfg_zram / sizeof cfg_zram[0])
_Static_assert(sizeof cfg_zram == sizeof cfg_codec, "N is for both");

static void put(const char *path, const char *v)
{
	int fd = open(path, O_WRONLY);
	if (fd < 0 || write(fd, v, strlen(v)) < 0) {
		printf("cannot write %s\n", path);
		exit(1);
	}
	close(fd);
}

static double now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}

static int cmp(const void *a, const void *b)
{
	double x = *(const double *)a, y = *(const double *)b;
	return (x > y) - (x < y);
}

int main(int argc, char **argv)
{
	if (argc < 3)
		return 2;
	int passes = argc > 3 ? atoi(argv[3]) : 5, pf = open(argv[1], O_RDONLY);
	struct stat sb;
	if (pf < 0 || fstat(pf, &sb) || passes < 1 || passes > MAX_PASSES)
		return 1;
	size_t n = (size_t)sb.st_size / 4096, m = 0;
	char *pages, *buf, *other = malloc(EVICT), size[32];
	posix_memalign((void **)&pages, 4096, n * 4096);
	posix_memalign((void **)&buf, 4096, REGION);
	if (read(pf, pages, n * 4096) != (ssize_t)(n * 4096))
		return 1;
	memset(other, 1, EVICT);
	for (size_t i = 0; i < n; i++) { /* without same-filled pages */
		const unsigned long *w =
			(const unsigned long *)(pages + i * 4096);
		int same = 1;
		for (size_t k = 1; k < 4096 / sizeof *w; k++)
			same &= w[k] == w[0];
		if (!same)
			memmove(pages + m++ * 4096, pages + i * 4096, 4096);
	}
	size_t regions = m / 16;
	put("/sys/block/zrampf0/reset", "1");
	put("/sys/block/zrampf0/comp_algorithm", argv[2]);
	snprintf(size, sizeof size, "%zu", (regions + 16) * REGION);
	put("/sys/block/zrampf0/disksize", size);
	int fd = open("/dev/block/zrampf0", O_RDWR | O_DIRECT),
	    par = open("/sys/module/zrampf/parameters/pf", O_WRONLY), glue = -1;
	if (argc > 4) {
		char path[128];
		snprintf(path, sizeof path, "/sys/module/%s/parameters/pf",
			 argv[4]);
		glue = open(path, O_WRONLY);
		cfg = cfg_codec;
	}
	if (fd < 0 || par < 0 || (argc > 4 && glue < 0)) {
		printf("no device or no parameter\n");
		return 1;
	}
	for (size_t i = 0; i < regions; i++)
		if (pwrite(fd, pages + i * REGION, REGION,
			   (off_t)(i * REGION)) != REGION)
			return 1;
	double *t = malloc(sizeof(double) * regions * N * MAX_PASSES),
	       *med = malloc(sizeof(double) * regions * N);
	volatile unsigned long sink = 0;
	srand(1);
	for (int cold = 1; cold >= 0; cold--) {
		for (int p = 0; p < passes; p++)
			for (size_t i = 0; i < regions; i++) {
				size_t order[N];
				for (size_t k = 0; k < N; k++)
					order[k] = k;
				for (size_t k = N - 1; k > 0; k--) {
					size_t j = (size_t)rand() % (k + 1),
					       x = order[k];
					order[k] = order[j];
					order[j] = x;
				}
				for (size_t k = 0; k < N; k++) {
					size_t c = order[k],
					       io = (size_t)cfg[c].kib * 1024;
					char v[8];
					int l = snprintf(v, sizeof v, "%d",
							 cfg[c].pf & 255);
					if (pwrite(par, v, (size_t)l, 0) != l)
						return 1;
					l = snprintf(v, sizeof v, "%d",
						     cfg[c].pf >> 8);
					if (glue >= 0 &&
					    pwrite(glue, v, (size_t)l, 0) != l)
						return 1;
					if (cold)
						for (size_t o = 0; o < EVICT;
						     o += 64)
							sink += (unsigned char)
								other[o];
					else if (pread(fd, buf, REGION,
						       (off_t)(i * REGION)) !=
						 REGION)
						return 1;
					double t0 = now();
					for (size_t o = 0; o < REGION; o += io)
						if (pread(fd, buf + o, io,
							  (off_t)(i * REGION +
								  o)) !=
						    (ssize_t)io)
							return 1;
					t[(i * N + c) * MAX_PASSES + (size_t)p] =
						(now() - t0) / 16;
					if (memcmp(buf, pages + i * REGION,
						   REGION)) {
						printf("RESULT %s region %zu does not come back\n",
						       argv[2], i);
						return 1;
					}
				}
			}
		double mean[N];
		for (size_t c = 0, base = 0; c < N; c++) {
			double sum = 0, d = 0, dd = 0;
			for (size_t i = 0; i < regions; i++) {
				double *x = t + (i * N + c) * MAX_PASSES;
				qsort(x, (size_t)passes, sizeof *x, cmp);
				med[i * N + c] = x[passes / 2];
				sum += x[passes / 2];
			}
			mean[c] = sum / (double)regions;
			if (!c || cfg[c].kib != cfg[c - 1].kib)
				base = c; /* the first of its size is "off" */
			for (size_t i = 0; i < regions; i++) {
				double x = med[i * N + c] - med[i * N + base];
				d += x;
				dd += x * x;
			}
			d /= (double)regions;
			dd = sqrt((dd / (double)regions - d * d) /
				  (double)regions);
			printf("RESULT %-14s %s %2d KiB %-10s %7.3f us  %+6.2f %% +- %.2f\n",
			       argv[2], cold ? "cold" : "warm", cfg[c].kib,
			       cfg[c].what, mean[c], 100 * d / mean[base],
			       100 * dd / mean[base]);
		}
	}
	printf("RESULT %s %zu regions, %d passes, all pages equal\n", argv[2],
	       regions, passes);
	close(fd);
	put("/sys/module/zrampf/parameters/pf", "0");
	put("/sys/block/zrampf0/reset", "1");
	return 0;
}
