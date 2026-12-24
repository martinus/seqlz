// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * nbr <file> [uid]: how many neighbouring pages come back from swap together. Reads which pages of every
 * process are in swap (/proc/<pid>/pagemap), makes <file>.ready, waits for SIGUSR1, reads the same
 * addresses again, writes what came back in between, and once more for a second SIGUSR1. Contents of
 * pages are never read.
 *
 * A page that was in swap is afterwards: used (present, or in swap at another slot: it came back and went
 * out again), still (the same slot), or gone (unmapped or freed). Blocks of 16, 32 and 64 KiB are aligned
 * by address, as large folios are. Only blocks with every page in swap before could come back in one
 * fault. Lines, appended to <file>:
 *
 *   T <phase> <before: swapped pages> <used> <again> <gone> <processes> <died> <ms of the snapshot>
 *   S <phase> <who> <kind> <swapped> <used>           who: app (processes of uid) or rest
 *   B <phase> <who> <kind> <KiB> <used pages> <count>  blocks all in swap before, none gone, >= 1 used
 *   P <phase> <who> <kind> <KiB> <used pages> <count>  the same for blocks that were in swap in part
 *   L <phase> <who> <kind> <used pages in a row> <count>  runs of used pages
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define CHUNK 512 /* pages, 2 MiB */
#define PRESENT 0xffffffffu
enum { DALVIK, NATIVE, STACK, FILEP, OTHER, KINDS };
static const char* const kind_name[KINDS] = {"dalvik", "native", "stack", "file", "other"};

struct chunk {
    unsigned long addr;
    int proc, kind;
    uint64_t in_swap[CHUNK / 64]; /* which pages; their entries, 1 + swap slot, are slots[first], ... */
    size_t first;
};
struct proc {
    int pid, app, alive;
    unsigned long long start;
};
static struct chunk* chunks;
static size_t n_chunks, cap_chunks;
/* only pages in swap are kept: with an entry for every page the tool held 220 MB and killed apps itself */
static uint32_t* slots;
static size_t n_slots, cap_slots;
static struct proc procs[4096];
static int n_procs;

static double ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static unsigned long long start_time(int pid) {
    char path[64], s[1024], *p;
    unsigned long long v = 0;
    int fd, n;
    snprintf(path, sizeof path, "/proc/%d/stat", pid);
    if ((fd = open(path, O_RDONLY)) < 0)
        return 0;
    n = (int)read(fd, s, sizeof s - 1);
    close(fd);
    if (n <= 0)
        return 0;
    s[n] = 0;
    if (!(p = strrchr(s, ')')))
        return 0;
    p += 2;
    for (int k = 3; k < 22 && p; k++)
        if ((p = strchr(p, ' ')))
            p++;
    if (p)
        v = strtoull(p, NULL, 10);
    return v;
}

static uint32_t entry(uint64_t v) {
    if (v >> 63 & 1)
        return PRESENT;
    if (v >> 62 & 1)
        return (uint32_t)(v >> 5 & ((1ull << 50) - 1)) + 1;
    return 0;
}

static int kind_of(const char* name) {
    if (strstr(name, "dalvik"))
        return DALVIK;
    if (strstr(name, "libc_malloc") || strstr(name, "scudo") || strstr(name, "[heap]") || strstr(name, "jemalloc"))
        return NATIVE;
    if (strstr(name, "stack"))
        return STACK;
    if (name[0] == '/')
        return FILEP;
    return OTHER;
}

static void read_proc(int pid, int uid) {
    char path[64], line[1024];
    struct stat st;
    uint64_t v[CHUNK];
    unsigned long swap = 0;
    FILE* f;
    int fd, pi;

    snprintf(path, sizeof path, "/proc/%d/status", pid);
    if (!(f = fopen(path, "r")))
        return;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "VmSwap: %lu", &swap) == 1)
            break;
    fclose(f);
    if (!swap || pid == getpid() || n_procs == 4096)
        return;
    snprintf(path, sizeof path, "/proc/%d", pid);
    if (stat(path, &st))
        return;
    pi = n_procs++;
    procs[pi] = (struct proc){.pid = pid, .app = uid > 0 && (int)st.st_uid == uid, .alive = 1, .start = start_time(pid)};
    snprintf(path, sizeof path, "/proc/%d/pagemap", pid);
    fd = open(path, O_RDONLY);
    snprintf(path, sizeof path, "/proc/%d/maps", pid);
    f = fopen(path, "r");
    while (fd >= 0 && f && fgets(line, sizeof line, f)) {
        unsigned long a, b;
        char perm[8], name[512] = "";
        if (sscanf(line, "%lx-%lx %7s %*s %*s %*s %511[^\n]", &a, &b, perm, name) < 3 || perm[3] != 'p' ||
            !strncmp(perm, "---", 3)) /* reserved addresses, gigabytes of them */
            continue;
        a /= 4096;
        b /= 4096;
        while (a < b) {
            unsigned long c = a / CHUNK * CHUNK, end = c + CHUNK < b ? c + CHUNK : b;
            ssize_t got = pread(fd, v, (end - a) * 8, (off_t)(a * 8));
            int any = 0;
            for (ssize_t i = 0; i < got / 8; i++)
                any |= v[i] >> 62 & ~(v[i] >> 63) & 1;
            if (any) {
                if (n_chunks == cap_chunks) {
                    cap_chunks += 16384;
                    chunks = realloc(chunks, cap_chunks * sizeof *chunks);
                    if (!chunks)
                        exit(3);
                }
                struct chunk* k = &chunks[n_chunks++];
                memset(k, 0, sizeof *k);
                k->addr = c;
                k->proc = pi;
                k->kind = kind_of(name);
                k->first = n_slots;
                if (n_slots + CHUNK > cap_slots) {
                    cap_slots += 1 << 18;
                    slots = realloc(slots, cap_slots * sizeof *slots);
                    if (!slots)
                        exit(3);
                }
                for (ssize_t i = 0; i < got / 8; i++) {
                    uint32_t e = entry(v[i]);
                    unsigned long at = a - c + (unsigned long)i;
                    if (e && e != PRESENT) {
                        k->in_swap[at / 64] |= 1ull << at % 64;
                        slots[n_slots++] = e;
                    }
                }
            }
            a = end;
        }
    }
    if (f)
        fclose(f);
    if (fd >= 0)
        close(fd);
}

static void compare(FILE* out, int phase) {
    static unsigned long swapped[2][KINDS], used[2][KINDS], blocks[2][2][KINDS][3][17], runs[2][KINDS][CHUNK + 1];
    unsigned long again = 0, gone = 0, sw = 0, us = 0;
    int fd = -1, last = -1, died = 0;
    double t0 = ms();
    memset(swapped, 0, sizeof swapped);
    memset(used, 0, sizeof used);
    memset(blocks, 0, sizeof blocks);
    memset(runs, 0, sizeof runs);
    for (size_t c = 0; c < n_chunks; c++) {
        struct chunk* k = &chunks[c];
        struct proc* p = &procs[k->proc];
        uint64_t v[CHUNK];
        char state[CHUNK]; /* 'u' used, 's' still, 'g' gone, 0 not in swap before */
        if (k->proc != last) {
            char path[64];
            if (fd >= 0)
                close(fd);
            fd = -1;
            last = k->proc;
            if (p->alive && start_time(p->pid) != p->start) {
                p->alive = 0;
                died++;
            }
            if (p->alive) {
                snprintf(path, sizeof path, "/proc/%d/pagemap", p->pid);
                fd = open(path, O_RDONLY);
            }
        }
        if (fd < 0)
            continue;
        memset(v, 0, sizeof v);
        if (pread(fd, v, sizeof v, (off_t)(k->addr * 8)) < 0)
            continue;
        int who = !p->app;
        const uint32_t* e = slots + k->first;
        for (int i = 0; i < CHUNK; i++) {
            uint32_t was, is = entry(v[i]);
            state[i] = 0;
            if (!(k->in_swap[i / 64] >> i % 64 & 1))
                continue;
            was = *e++;
            sw++;
            swapped[who][k->kind]++;
            if (is == was) {
                state[i] = 's';
            } else if (!is) {
                state[i] = 'g';
                gone++;
            } else {
                state[i] = 'u';
                us++;
                used[who][k->kind]++;
                again += is != PRESENT;
            }
        }
        for (int s = 0; s < 3; s++) {
            int n = 4 << s;
            for (int i = 0; i < CHUNK; i += n) {
                int u = 0, g = 0, w = 0;
                for (int j = i; j < i + n; j++) {
                    u += state[j] == 'u';
                    g += state[j] == 'g';
                    w += state[j] != 0;
                }
                if (u && !g)
                    blocks[w != n][who][k->kind][s][u]++;
            }
        }
        for (int i = 0; i < CHUNK;) {
            int j = i;
            while (j < CHUNK && state[j] == 'u')
                j++;
            if (j > i)
                runs[who][k->kind][j - i]++;
            i = j + 1;
        }
    }
    if (fd >= 0)
        close(fd);
    fprintf(out, "T %d %lu %lu %lu %lu %d %d %.0f\n", phase, sw, us, again, gone, n_procs, died, ms() - t0);
    for (int w = 0; w < 2; w++)
        for (int k = 0; k < KINDS; k++) {
            const char* who = w ? "rest" : "app";
            if (swapped[w][k])
                fprintf(out, "S %d %s %s %lu %lu\n", phase, who, kind_name[k], swapped[w][k], used[w][k]);
            for (int part = 0; part < 2; part++)
                for (int s = 0; s < 3; s++)
                    for (int u = 1; u <= 4 << s; u++)
                        if (blocks[part][w][k][s][u])
                            fprintf(out,
                                    "%c %d %s %s %d %d %lu\n",
                                    part ? 'P' : 'B',
                                    phase,
                                    who,
                                    kind_name[k],
                                    16 << s,
                                    u,
                                    blocks[part][w][k][s][u]);
            for (int l = 1; l <= CHUNK; l++)
                if (runs[w][k][l])
                    fprintf(out, "L %d %s %s %d %lu\n", phase, who, kind_name[k], l, runs[w][k][l]);
        }
    fflush(out);
}

int main(int argc, char** argv) {
    sigset_t set;
    char ready[512];
    int uid = argc > 2 ? atoi(argv[2]) : 0, sig;
    double t0 = ms();
    if (argc < 2)
        return fprintf(stderr, "usage: nbr <file> [uid]\n"), 2;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    sigprocmask(SIG_BLOCK, &set, NULL);
    DIR* d = opendir("/proc");
    for (struct dirent* e; d && (e = readdir(d));)
        if (isdigit((unsigned char)e->d_name[0]))
            read_proc(atoi(e->d_name), uid);
    closedir(d);
    /* so that this process's own list is not swapped out during the launch */
    mlockall(MCL_CURRENT);
    FILE* out = fopen(argv[1], "a");
    fprintf(out,
            "A %d processes %zu chunks %zu MB %.0f ms\n",
            n_procs,
            n_chunks,
            (n_chunks * sizeof *chunks + n_slots * sizeof *slots) >> 20,
            ms() - t0);
    fflush(out);
    snprintf(ready, sizeof ready, "%s.ready", argv[1]);
    close(open(ready, O_CREAT | O_WRONLY, 0600));
    for (int phase = 1; phase <= 2; phase++) {
        struct timespec limit = {120, 0};
        sig = sigtimedwait(&set, NULL, &limit);
        if (sig != SIGUSR1)
            break;
        compare(out, phase);
    }
    fclose(out);
    unlink(ready);
    return 0;
}
