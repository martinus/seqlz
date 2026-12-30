// SPDX-License-Identifier: MIT OR GPL-2.0-only
// zloop <pages file> <zram device> <w|r> <seconds>: writes the first 4000 pages of the file to the device over and
// over, or reads them back, and prints when the loop began and ended (uptime) and how many pages it did. Before "r" the
// pages are written once, and compared with the file at the end. Built as ../../phone-apps/hog.c.
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static double now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

int main(int argc, char **argv)
{
	// 128 KiB per call, so that the system call costs little
	size_t const step = 128 * 1024;
	size_t const size = 4000 * 4096UL / step * step;
	char *const pages = aligned_alloc(4096, size);
	char *const buf = aligned_alloc(4096, step);
	if (argc < 5 || !pages || !buf) {
		return 1;
	}
	int const file = open(argv[1], O_RDONLY);
	int const dev = open(argv[2], O_RDWR | O_DIRECT);
	int const writes = argv[3][0] == 'w';
	if (file < 0 || dev < 0) {
		return 1;
	}
	for (size_t k = 0; k < size;) {
		ssize_t const n = read(file, pages + k, size - k);
		if (n <= 0) {
			return 2;
		}
		k += (size_t)n;
	}
	for (size_t k = 0; k < size; k += step) {
		if (pwrite(dev, pages + k, step, (off_t)k) != (ssize_t)step) {
			return 3;
		}
	}
	sleep(3);
	double const begin = now();
	double const end = begin + atof(argv[4]);
	long done = 0;
	printf("BEGIN %.2f\n", begin);
	while (now() < end) {
		for (size_t k = 0; k < size; k += step) {
			ssize_t const n =
				writes ?
					pwrite(dev, pages + k, step, (off_t)k) :
					pread(dev, buf, step, (off_t)k);
			if (n != (ssize_t)step) {
				return 4;
			}
			done += (long)(step / 4096);
		}
	}
	printf("END %.2f pages %ld\n", now(), done);
	for (size_t k = 0; !writes && k < size; k += step) {
		if (pread(dev, buf, step, (off_t)k) != (ssize_t)step ||
		    memcmp(buf, pages + k, step) != 0) {
			return 5;
		}
	}
	return 0;
}
