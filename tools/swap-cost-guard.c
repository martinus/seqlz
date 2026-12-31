// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// seqlz-guard <level> <file of pages> [most pages]: calls the codec as zram does, and tests what a benchmark does not see.
// swap-cost.py builds it from the candidate's src/, with gcc and the flags of the benchmark, and with clang's MSan.
//
// - Two processes: one compresses, the other gets the length and the bytes of each block, nothing else, and decompresses. So
//   neither can find anything that the other one has kept, wherever that is.
// - Every buffer ends at a page without access.
// - Before each call the output, the work memory and the stack hold garbage, other garbage each time. The result may not
// change.
//   With MSan that garbage counts as not written: a codec that looks for something it has left there fails.
// - The result may not depend on the address of a buffer.
// - Damaged blocks may not reach the pages without access. The damage is another one in each run.
// - The stack that a call uses has a limit, STACK_MOST.
//
// Prints the pages, the bytes of all compressed blocks, the bytes as zram counts them (without the pages of one repeated
// word, and 4096 for a page that is hardly smaller), and the stack. Exits with 1 and a message where a rule is broken.
#define _GNU_SOURCE
#include <errno.h>
#include <linux/seqlz.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#if defined(__has_feature)
#    if __has_feature(memory_sanitizer)
#        include <sanitizer/msan_interface.h>
#        define WITH_MSAN 1
#        define POISON(p, n) __msan_poison(p, n)
#        define CHECK_WRITTEN(p, n) __msan_check_mem_is_initialized(p, n)
#    endif
#endif
#ifndef POISON
#    define POISON(p, n) ((void)(p))
#    define CHECK_WRITTEN(p, n) ((void)(p))
#endif

enum { PAGE = 4096, BLOCK = 4096, BOUND = 8192, ROOM = 4 * PAGE, STACK_MOST = 2048, STACK_LOOK = 65536 };
// zs_huge_class_size() of the VM: 4 KiB pages, CONFIG_ZSMALLOC_CHAIN_SIZE 8, docs/plan.md 3.1; zram stores a page raw from
// here on
enum { HUGE_CLASS = 3625 };
_Static_assert(SEQLZ_BLOCK_SIZE == BLOCK && SEQLZ_COMPRESS_BOUND == BOUND, "zram's page and its buffer stay as they are");
_Static_assert(SEQLZ_MEM_COMPRESS <= ROOM && SEQLZ_MEM_DECOMPRESS <= ROOM, "the work memory fits");

static const char* doing = "start";
static size_t page_number;
static unsigned long long seed, first_seed;

static void fail(const char* what) {
    char m[200];
    int n = snprintf(m, sizeof(m), "guard: page %zu, %s: %s (seed %llu)\n", page_number, doing, what, first_seed);

    if (write(2, m, (size_t)n) != n)
        _exit(2);
    _exit(1);
}

static void on_signal(int s) {
    fail(s == SIGALRM ? "takes too long" : "access outside of its buffers");
}

/* the end of ROOM bytes, a page without access follows and one is before */
static unsigned char* room(void) {
    unsigned char* p = mmap(NULL, ROOM + 2 * PAGE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (p == MAP_FAILED || mprotect(p + PAGE, ROOM, PROT_READ | PROT_WRITE)) {
        perror("mmap");
        exit(2);
    }
    return p + PAGE + ROOM;
}

static unsigned int rnd(void) {
    seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
    return (unsigned int)(seed >> 33);
}

static void garbage(unsigned char* p, size_t n) {
    size_t i;

    for (i = 0; i + 4 <= n; i += 4) {
        unsigned int x = rnd();

        memcpy(p + i, &x, 4);
    }
    POISON(p, n);
}

// the stack below the caller, as garbage; and how much of it a call has changed since. Only as good as the same frame for
// both, which noinline and no arguments give.
static unsigned long long paint;

static __attribute__((noinline)) void stack_paint(void) {
    volatile unsigned long long a[STACK_LOOK / 8];
    size_t i;

    for (i = 0; i < STACK_LOOK / 8; i++)
        a[i] = paint;
    (void)a[0];
}

static __attribute__((noinline)) size_t stack_used(void) {
#ifdef WITH_MSAN
    return 0;
#else
    volatile unsigned long long a[STACK_LOOK / 8];
    size_t i;

#    pragma GCC diagnostic push
#    pragma GCC diagnostic ignored "-Wuninitialized"
#    pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
    for (i = 0; i < STACK_LOOK / 8 && a[i] == paint; i++)
        ;
#    pragma GCC diagnostic pop
    return STACK_LOOK - 8 * i;
#endif
}

static size_t stack_most;

static void stack_check(void) {
    size_t n = stack_used();

    if (n > STACK_LOOK - 64)
        fail("uses all of the stack that is looked at");
    if (n > stack_most)
        stack_most = n;
    if (n > STACK_MOST)
        fail("uses more stack than allowed");
}

static void all(int fd, void* p, size_t n, int out) {
    char* c = p;

    while (n) {
        ssize_t k = out ? write(fd, c, n) : read(fd, c, n);

        if (k <= 0)
            _exit(3); /* the other one has failed and said why */
        c += k;
        n -= (size_t)k;
    }
}

static int same_filled(const unsigned char* page) {
    return !memcmp(page, page + 8, BLOCK - 8);
}

static void compressing(int fd, FILE* f, size_t most, int level) {
    unsigned char *src = room(), *dst = room(), *work = room();
    static unsigned char page[BLOCK], first[BOUND];
    unsigned long long total = 0, stored = 0;
    int len = 0, n, k;

    doing = "compression";
    for (; page_number < most && fread(page, BLOCK, 1, f) == 1; page_number++) {
        alarm(10);
        /* twice: buffers aligned as zram's, at the guard; then before it, the page at another offset for each page of the
           file, the multiples of 8 first, the output anywhere, the work memory at a multiple of 8 */
        for (k = 0; k < 2; k++) {
            unsigned char *s = src - BLOCK - (k ? 1 + (8 * page_number + 7) % (PAGE - 1) : 0),
                          *d = dst - BOUND - (k ? rnd() % PAGE : 0),
                          *w = work - SEQLZ_MEM_COMPRESS - (k ? 8 * (rnd() % (PAGE / 8)) : 0);

            memcpy(s, page, BLOCK);
            garbage(dst - ROOM, ROOM);
            garbage(work - ROOM, ROOM);
            paint = (unsigned long long)rnd() << 32 | rnd();
            stack_paint();
            n = seqlz_compress(s, d, BOUND, w, level);
            stack_check();
            if (n <= 0 || n > BOUND)
                fail("no block");
            CHECK_WRITTEN(d, (size_t)n);
            if (memcmp(s, page, BLOCK))
                fail("it changed the page");
            if (k && (n != len || memcmp(d, first, (size_t)n)))
                fail("another result with other garbage in its buffers, or at another address");
            len = n;
            memcpy(first, d, (size_t)n);
        }
        total += (unsigned int)len;
        if (!same_filled(page))
            stored += len >= HUGE_CLASS ? BLOCK : (unsigned int)len;
        all(fd, &len, sizeof(len), 1);
        all(fd, first, (size_t)len, 1);
    }
    printf("%zu pages %llu bytes %llu in zram, stack %zu", page_number, total, stored, stack_most);
    fflush(stdout);
    len = 0; /* the end */
    all(fd, &len, sizeof(len), 1);
}

static void decompressing(int fd, FILE* f) {
    unsigned char *in = room(), *out = room(), *work = room();
    static unsigned char page[BLOCK], block[BOUND];
    size_t at;
    int len, n, k;

    for (;; page_number++) {
        alarm(0);
        all(fd, &len, sizeof(len), 0);
        if (!len)
            break;
        all(fd, block, (size_t)len, 0);
        if (fread(page, BLOCK, 1, f) != 1)
            _exit(2);
        alarm(10);
        doing = "decompression";
        for (k = 0; k < 2; k++) {
            unsigned char *d = out - BLOCK - (k ? rnd() % PAGE : 0),
                          *w = work - SEQLZ_MEM_DECOMPRESS - (k ? 8 * (rnd() % (PAGE / 8)) : 0);

            garbage(in - ROOM, ROOM);
            memcpy(in - len, block, (size_t)len);
            garbage(out - ROOM, ROOM);
            garbage(work - ROOM, ROOM);
            paint = (unsigned long long)rnd() << 32 | rnd();
            stack_paint();
            n = seqlz_decompress(in - len, (unsigned int)len, d, w);
            stack_check();
            if (n)
                fail("an error for a good block");
            CHECK_WRITTEN(d, BLOCK);
            if (memcmp(d, page, BLOCK))
                fail("the page did not come back");
        }
        doing = "decompression of a damaged block";
        for (k = 0; k < 4; k++) {
            unsigned int cut = k == 3 ? rnd() % (unsigned int)len : (unsigned int)len;

            memcpy(in - cut, block, cut);
            for (at = rnd() % 3; cut && at < 3; at++)
                in[-1 - (int)(rnd() % (k ? cut : cut < 64 ? cut : 64))] = (unsigned char)rnd();
            garbage(out - ROOM, ROOM);
            garbage(work - ROOM, ROOM);
            stack_paint();
            n = seqlz_decompress(in - cut, cut, out - BLOCK, work - SEQLZ_MEM_DECOMPRESS);
            stack_check();
            if (n && n != -EINVAL)
                fail("returns neither 0 nor -EINVAL");
            if (!n)
                CHECK_WRITTEN(out - BLOCK, BLOCK);
        }
    }
    printf(" + %zu\n", stack_most);
}

int main(int argc, char** argv) {
    int fd[2], status;
    pid_t child;
    FILE* f;

    if (argc < 3) {
        fprintf(stderr, "usage: seqlz-guard <level> <file of pages> [most pages] [seed]\n");
        return 2;
    }
    seed = argc > 4 ? strtoull(argv[4], NULL, 10) : (unsigned long long)time(NULL) * 1000003ULL + (unsigned long long)getpid();
    first_seed = seed;
    signal(SIGSEGV, on_signal);
    signal(SIGBUS, on_signal);
    signal(SIGALRM, on_signal);
    signal(SIGPIPE, SIG_IGN);
    if (pipe(fd) || (child = fork()) < 0) {
        perror("fork");
        return 2;
    }
    if (!(f = fopen(argv[2], "rb"))) {
        perror(argv[2]);
        return 2;
    }
    if (!child) {
        close(fd[0]);
        compressing(fd[1], f, argc > 3 ? strtoul(argv[3], NULL, 10) : (size_t)-1, atoi(argv[1]));
        return 0;
    }
    close(fd[1]);
    // its stack ends the line of the child, which has printed the rest before it sent the end
    decompressing(fd[0], f);
    if (waitpid(child, &status, 0) != child || !WIFEXITED(status) || WEXITSTATUS(status))
        return 1;
    return 0;
}
