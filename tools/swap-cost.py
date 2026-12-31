#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""The swap cost of seqlz, docs/swap-cost.md: memory times swaps times the time of a swap, lower is better.

    cost = bytes^2 * (read + write)        printed with lz4 = 100

  swap-cost.py check                            the hard rules only, 20 s
  swap-cost.py quick --linux <tree> <pages>...  rules, exact sizes, times in userspace; about 2 minutes for 3 sets
  swap-cost.py final --linux <tree> <pages>...  rules, then zram as swap in a kernel VM: the number that counts;
                                                about 15 minutes for 3 sets, needs KVM
  swap-cost.py report <log>...                  the cost of every codec in logs of tools/zram-vm/run.sh MODE=swap

<pages> is the base name of a corpus, <base>.pages and <base>.tsv, each set counts the same. The candidate is src/ of
--candidate, by default this checkout with its uncommitted changes. Everything else, the benchmark too, comes from
--base (default origin/main), which is also what the candidate is compared with. Both are built the same way
and measured in turns; "same" is a second build of --base: a difference no larger than its own is noise.
It runs the candidate's code: use a throwaway VM for code you do not trust."""
import argparse
import os
import random
import re
import shutil
import statistics as st
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
# the harness's glue, from --base; seqlz_harness.c is the fuzzer's way into the encoder and changes with it
NOT_CODEC = {"zram_seqlz.c"}
# the codec's, but not in the kernel: the first two build the tables, the last is for the fuzzers and the tests
NOT_KERNEL = ("seqlz_codes.c", "seqlz_lengths.c", "seqlz_harness.c")
GUARD = "tools/swap-cost-guard.c"
GENERATOR = "tools/gen-tables/gen_seqlz_tables.c"
# limits: a page of kmalloc() memory is 8 KiB from its caches with 4 KiB pages (tools/kernel-port/backend_seqlz.c)
WORK_MEMORY = 8192
TABLES = 64 * 1024
CODE_AND_TABLES = 96 * 1024
BANNED = [
    (r"\basm\b|\b__asm\w*|\.incbin", "assembly"),
    (r"\b__attribute\w*|\b__section\b|\b__declspec\b|#\s*pragma|\b_Pragma\b", "attributes and pragmas"),
    (r"\w*intrin\.h|arm_neon|\b_mm\w*_\w+|\bv\w+q?_[us](?:8|16|32|64)\b|\b__builtin_(?:ia32|neon|aarch64|arm)\w*|\b__m(?:128|256|512)", "SIMD"),
    (r"\bfloat\b|\bdouble\b", "floating point"),
    (r"\b_Generic\b|\bwchar_t\b|\b(?:L|u|U|u8)['\"]|(?<!signed )\bchar\b", "types that differ between builds"),
    (r"\b__DATE__|\b__TIME__|\b__FILE__|\b__builtin_(?:return|frame)_address|\brdtsc|\bcntvct", "looking at its surroundings"),
]
# names that start with two underscores: these, and no others. So a compiler, a sanitizer or a fuzzer cannot be told apart
OK_NAMES = {"__always_inline", "__cold", "__ffs", "__ffs64", "__fls", "__fls64", "__force", "__builtin_expect", "__builtin_unreachable",
            *(f"__builtin_{f}{t}" for f in ("clz", "ctz", "popcount") for t in ("", "l", "ll")), *(f"__builtin_mem{f}" for f in ("cpy", "move", "set", "cmp"))}
AFTER_CPP_OK = {"attributes and pragmas"}
# what the kernel's flags change for plain C, in every build here, so that no code can tell the one that is measured
CFLAGS = ["-std=gnu11", "-funsigned-char", "-fshort-wchar", "-fno-strict-aliasing", "-fno-strict-overflow", "-fno-delete-null-pointer-checks"]
ALLOWED_CALLS = {"memcpy", "memmove", "memset", "memcmp"}


def run(cmd, **kw):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, errors="replace", **kw)
    if r.returncode:
        out = r.stdout + r.stderr
        errors = [l for l in out.splitlines() if re.search(r"\berror\b", l, re.I)][:10]
        sys.exit("\n".join([f"FAILED {' '.join(map(str, cmd))}", *errors, "...", out[-2000:]]))
    return r.stdout


def codec_files(src):
    return [p for p in sorted([*src.glob("*.[ch]"), src / "linux/seqlz.h"]) if p.name not in NOT_CODEC]


def kernel_files(tree):
    """what the kernel compiles, the tables that check() has made too"""
    return [p for p in codec_files(tree / "src") if p.suffix == ".c" and p.name not in NOT_KERNEL] + [tree / "check/seqlz_tables.c"]


def make_trees(base_rev, candidate, tmp):
    """tmp/base and tmp/same: --base as it is; tmp/new: the same with the candidate's codec"""
    rev = run(["git", "-C", REPO, "rev-parse", "--short=12", f"{base_rev}^{{commit}}"]).strip()
    tar = subprocess.run(["git", "-C", REPO, "archive", rev], check=True, capture_output=True).stdout
    for n in ("base", "same", "new"):
        (tmp / n).mkdir()
        subprocess.run(["tar", "-x", "-C", tmp / n], input=tar, check=True)
    src = candidate / "src"
    if other := {p.relative_to(src) for p in src.rglob("*") if p.is_file()} - {p.relative_to(tmp / "new/src") for p in (tmp / "new/src").rglob("*")}:
        sys.exit(f"RULES BROKEN, no cost:\n  files in src/ that {base_rev} does not have: {', '.join(map(str, sorted(other)))}")
    ignored = [p.relative_to(src) for p in sorted(src.rglob("*.[ch]")) if p not in codec_files(src) and p.read_bytes() != (tmp / "new/src" / p.relative_to(src)).read_bytes()]
    if ignored:
        print(f"ignored, as not part of the codec: changes of {', '.join(map(str, ignored))}")
    for p in codec_files(tmp / "new/src"):
        p.unlink()
    for p in codec_files(src):
        if p.is_symlink():
            sys.exit(f"FAILED {p} is a symlink")
        shutil.copy(p, tmp / "new/src" / p.relative_to(src))
    # it names the tables, so a new one needs it changed; check() looks at what it prints
    gen = candidate / GENERATOR
    if gen.is_file() and gen.read_bytes() != (tmp / "new" / GENERATOR).read_bytes():
        print(f"{GENERATOR} is changed and used: somebody has to read it")
        shutil.copy(gen, tmp / "new" / GENERATOR)
    return rev


def fixed_clock(cpu):
    """says when the clock of cpu can change; "" if not"""
    d = Path(f"/sys/devices/system/cpu/cpu{cpu}/cpufreq")
    try:
        lo, hi = (int((d / f"scaling_{m}_freq").read_text()) for m in ("min", "max"))
    except OSError:
        return f"cannot see the clock of CPU {cpu}: nobody knows if it is fixed"
    return "" if lo == hi else f"the clock of CPU {cpu} is not fixed, {lo // 1000} to {hi // 1000} MHz: these times count for nothing, see tools/pc-bench.sh"


def code_of(p):
    """a source file without its comments and what is in strings, continued lines as one"""
    t = p.read_text(errors="replace").replace("\\\n", "")
    return re.sub(r'/\*.*?\*/|//[^\n]*|("|\')(?:\\.|(?!\1)[^\\\n])*\1', lambda m: f"{m[1]}{m[1]}" if m[1] else " ", t, flags=re.S)


def source_rules(src, base_src, harness):
    """what may be in the text of the codec's files"""
    bad = []
    define = r"^\s*#\s*define\s+(\w+)"
    codes = {p.relative_to(src): code_of(p) for p in codec_files(src)}
    defined = {m for t in codes.values() for m in re.findall(define, t, re.M)}
    known = {m for p in codec_files(base_src) for m in re.findall(define, code_of(p), re.M)}
    used = {m for d in harness for p in (d.rglob("*") if d.is_dir() else [d]) if p.suffix in (".c", ".h", ".cpp") for m in re.findall(r"\b[A-Za-z_]\w*", code_of(p))}
    for name, t in codes.items():
        bad += [f"{name}: {what}: {m[0]}" for pattern, what in BANNED for m in re.finditer(pattern, t)]
        bad += [f"{name}: the name {m}" for m in re.findall(r"\b__\w+", t) if m not in OK_NAMES]
        bad += [f"{name}: {m!r}: names put together, digraphs, trigraphs or raw strings" for m in re.findall(r'##|%:|\?\?|\b(?:u8?|[UL])?R"', (src / name).read_text(errors="replace"))]
        for raw in re.findall(r"^\s*#\s*(?!(?:define|if|ifdef|ifndef|elif\w*|else|endif|error)\b)(.*)$", (src / name).read_text(errors="replace").replace("\\\n", ""), re.M):
            if name.suffix == ".c" and (m := re.fullmatch(r"undef\s+(\w+)\s*", raw)) and m[1] in defined:
                continue
            m = re.match(r'include\s*(?:<(linux/\w+\.h)>|"(\w+\.h)")', raw)
            if not m or not (base_src / (m[1] or m[2])).is_file():
                bad.append(f"{name}: #{raw.strip()}")
        # only this one, and the guard of a header: another could be true in the kernel and nowhere else
        guard = re.match(r"\s*#\s*ifndef\s+(\w+_H)\s+#\s*define\s+\1\s", t) if name.suffix == ".h" else None
        for c in re.findall(r"^\s*#\s*(?:if|ifdef|ifndef|elif\w*)\b(.*)$", t, re.M):
            bad += [f"{name}: a condition on {m}, only SEQLZ_LEVELS is allowed" for m in re.findall(r"\b[A-Za-z_]\w*", c) if m not in ("SEQLZ_LEVELS", guard and guard[1])]
        if name.name == "seqlz.h" and re.search(r"\bstatic\b|\binline\b", t):
            bad.append(f"{name}: code in the interface, only declarations belong there")
        if name.suffix == ".h":
            bad += [f"{name}: the macro {m} changes the benchmark's code" for m in re.findall(define, t, re.M) if m not in known and m in used]
    return bad


def kernel_macros(src, base_src, linux):
    """names of the codec that are a macro in the kernel and nowhere here: a function barrier_data() with the bounds checks in it would do
    nothing there, and no test would see it"""
    names = lambda d: {m for p in [*codec_files(d), *(base_src / "linux").glob("*.h")] for m in re.findall(r"\b[A-Za-z_]\w*", code_of(p))}
    grep = run(["git", "-C", linux, "grep", "-hoE", r"^\s*#\s*define\s+\w+", "HEAD", "--", "include", "arch/x86/include", "drivers/block/zram", "mm"])
    macros = {l.split()[-1] for l in grep.replace("#", "# ").splitlines()}
    return [f"the name {n} is a macro in the kernel, take another one" for n in sorted(names(src) - names(base_src)) if n in macros or re.match(r"CONFIG_|KBUILD_|MODULE$", n)]


def sections(obj):
    """name -> bytes of an object file's sections, without empty ones"""
    rows = (l.split() for l in run(["size", "-A", obj]).splitlines())
    return {f[0]: int(f[1]) for f in rows if len(f) == 3 and f[1].isdigit() and int(f[1])}


def writable(name):
    return re.match(r"\.(data|bss|tdata|tbss|init|fini|ctors|dtors)", name) and not name.startswith(".data.rel.ro")


def check(tree, base):
    """the rules that a program can check; returns what the codec takes"""
    src = tree / "src"
    bad = source_rules(src, base / "src", [base / "bench", base / "fuzz", base / "src/zram_seqlz.c"])
    o = tree / "check"
    o.mkdir()
    tables = o / "seqlz_tables.c"
    run(["bash", tree / "tools/gen-tables/gen-tables.sh", tables])
    if not re.fullmatch(r'\s*#include "seqlz_tables\.h"\s*const struct seqlz_tables seqlz_tables = \{(?:\s|[{},=]|\.[a-z]\w*|\[\d+\]|\b(?:0x[0-9a-f]+|\d+)\b)*\};\s*', re.sub(r"/\*.*?\*/", "", tables.read_text(), flags=re.S)):
        bad.append(f"{GENERATOR} prints something else than numbers")
    # once more after the preprocessor, which puts names together; the attributes there are the kernel's macros
    after = OK_NAMES | {"__attribute__", "__noinline__", "__inline", "__inline__", "__always_inline__", "__cold__", "__typeof__", "__builtin_offsetof"}  # from src/linux/
    for c in (p for p in codec_files(src) if p.suffix == ".c"):
        mine, name = False, ""
        for line in run(["gcc", *CFLAGS, "-E", f"-I{src}", c]).splitlines():
            if m := re.match(r'# \d+ "([^"]*)"', line):
                name = Path(m[1]).name
                mine = Path(m[1]).parent == src
            elif mine:
                bad += [f"{name}: the name {m}, from a macro" for m in re.findall(r"\b__\w+", line) if m not in after]
                bad += [f"{name}: {what}: {m[0]}" for pattern, what in BANNED if what not in AFTER_CPP_OK for m in re.finditer(pattern, line)]
    bad = list(dict.fromkeys(bad))
    text = rodata = 0
    defined, wanted = set(), set()
    kernel = kernel_files(tree)
    for c in kernel + [src / n for n in NOT_KERNEL]:
        obj = o / (c.stem + ".o")
        run(["gcc", *CFLAGS, "-ffreestanding", "-fno-common", "-O2", "-Wall", "-Werror", "-mno-sse", "-Wframe-larger-than=1024", f"-I{src}", "-c", c, "-o", obj])
        for s, n in sections(obj).items():
            text += n * (c in kernel and s.startswith(".text"))
            rodata += n * (c in kernel and s.startswith((".rodata", ".data.rel.ro")))
            if writable(s) and not (c.name == "seqlz_harness.c" and s == ".bss" and n <= 8192):  # its state
                bad.append(f"{c.name}: {n} bytes in {s}: nothing may stay from one page to the next")
        for line in run(["nm", obj]).splitlines():
            f = line.split()
            if f[-2] in "wWvVui":
                bad.append(f"{c.name}: {f[-1]} is weak or chosen at run time")
            if f[-2] in "TDBR" and not f[-1].startswith("seqlz_"):
                bad.append(f"{c.name}: the global name {f[-1]}, they start with seqlz_")
            if c in kernel:
                (wanted if f[-2] == "U" else defined).add(f[-1])
    for s in sorted(wanted - defined - ALLOWED_CALLS):
        bad.append(f"calls {s}(), only {', '.join(sorted(ALLOWED_CALLS))} are allowed")
    # who calls the codec gets nothing but the calls: no code and no memory out of a header
    caller = o / "caller.c"
    caller.write_text('#include "seqlz.h"\nint c(const void *s, void *d, unsigned int n, void *w, int l) { return seqlz_compress(s, d, n, w, l) + (int)seqlz_compress_block(w, s, d, n, 2); }\n'
                      "int d(const void *s, unsigned int n, void *d, void *w) { return seqlz_decompress(s, n, d, w); }\n")
    for c, want in ((caller, {"seqlz_compress", "seqlz_compress_block", "seqlz_decompress"}), (src / "zram_seqlz.c", {"seqlz_compress_block", "seqlz_decompress"})):
        obj = o / (c.stem + ".o")
        run(["gcc", *CFLAGS, "-O2", f"-I{src}", f"-I{tree / 'bench/kernel_codecs'}", "-c", c, "-o", obj])
        has = {l.split()[-1] for l in run(["nm", obj]).splitlines() if " U " in l and "seqlz" in l}
        memory = [s for s in sections(obj) if writable(s)]
        if has != want or memory:
            bad.append(f"the interface puts code or memory into its callers: {c.name} calls {', '.join(sorted(has))}; {' '.join(memory)}")
    probe = o / "probe.c"
    probe.write_text('#include <stdio.h>\n#include "seqlz.h"\nint main(void) { printf("%d %d %d", (int)SEQLZ_MEM_COMPRESS, (int)SEQLZ_MEM_DECOMPRESS, (int)sizeof(struct seqlz_state)); return 0; }\n')
    run(["gcc", *CFLAGS, f"-I{src}", probe, "-o", o / "probe"])
    *work, state = (int(x) for x in run([o / "probe"]).split())
    if state != work[0]:
        bad.append(f"struct seqlz_state has {state} bytes, SEQLZ_MEM_COMPRESS says {work[0]}")
    for n, what in zip(work, ("compression", "decompression")):
        if n > WORK_MEMORY:
            bad.append(f"{n} bytes of work memory for {what}, at most {WORK_MEMORY}")
    if rodata > TABLES:
        bad.append(f"{rodata} bytes of tables, at most {TABLES}")
    if text + rodata > CODE_AND_TABLES:
        bad.append(f"{text + rodata} bytes of code and tables, at most {CODE_AND_TABLES}")
    return bad, f"code {text}, tables {rodata}, work memory {work[0]} + {work[1]} bytes"


def build_guard(tree):
    """tools/swap-cost-guard.c with the candidate, as the benchmark is built and with MSan"""
    c = [f"-I{REPO / 'fuzz'}", REPO / GUARD, *kernel_files(tree)]
    run(["gcc", *CFLAGS, "-O3", f"-I{tree / 'src'}", *c, "-Wl,-z,now", "-o", tree / "guard"])
    run(["clang", *CFLAGS, "-O1", "-g", "-fsanitize=memory", f"-I{tree / 'src'}", *c, "-o", tree / "guard-msan"])


def guard(tree, level, pages, most):
    """both of them on a file of pages, at the same time: what is wrong, the pages and the bytes as zram counts them"""
    jobs = [subprocess.Popen([str(tree / g), str(level), str(pages), str(n)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
            for g, n in (("guard", most), ("guard-msan", most // 8))]
    bad, stored = [], []
    for j in jobs:
        out = j.communicate()[0].strip()
        m = re.fullmatch(r"(\d+) pages \d+ bytes (\d+) in zram, stack \d+ \+ \d+", out)
        if j.returncode or not m:
            bad.append(f"{Path(pages).name}: " + "\n    ".join(out.splitlines()[:8]))
        else:
            stored.append((int(m[1]), int(m[2])))
    return bad, stored[0] if stored else None


def samples_guarded(a, sampler, tmp):
    """a sample of each set of pages, and what the guard says to all of them: [(sample, (pages, bytes))]"""
    names = [tmp / Path(p).name for p in a.pages]
    for p, s in zip(a.pages, names):
        run([sampler, "--corpus", p, "--out", s, "--pages", a.sample])
    with ThreadPoolExecutor() as ex:
        done = list(ex.map(lambda s: guard(tmp / "new", a.level, f"{s}.pages", 1 << 30), names))
    if bad := [b for d in done for b in d[0]]:
        sys.exit("RULES BROKEN, no cost:\n  " + "\n  ".join(bad))
    return [(s, stored) for s, (_, stored) in zip(names, done)]


def some_pages(tree, path):
    """pages for the guard when there are no others: this repository's text, object files, numbers, noise"""
    rnd = random.Random(1)
    parts = [p.read_bytes() for p in sorted([*(tree / "docs").rglob("*.md"), *(tree / "check").glob("*.o"), *(tree / "bench").glob("*.cpp")])]
    parts += [b"".join(struct.pack("<QIHH", 0x7F0000000000 + rnd.randrange(1 << 20) * 16, i, rnd.randrange(9), 0) for i in range(1 << 16)), rnd.randbytes(1 << 18), bytes(8192)]
    data = b"".join(p[:1 << 20] for p in parts)
    path.write_bytes(data[:len(data) // 4096 * 4096])


def fuzz(tree, seconds):
    """the decoder with damaged pages and the round trip of any page, under ASan and UBSan"""
    b = tree / "fuzz-build"
    targets = ("decode", "roundtrip")
    run(["cmake", "-S", tree, "-B", b, "-G", "Ninja", "-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++", "-DCMAKE_BUILD_TYPE=RelWithDebInfo", f"-DCMAKE_C_FLAGS={' '.join(CFLAGS[1:])}",
         "-DBUILD_TESTING=OFF", "-DSEQLZ_FUZZ=ON", "-DSEQLZ_SANITIZE=ON"])
    run(["cmake", "--build", b, "--target", "seqlz-fuzz-seeds", *(f"seqlz_{t}_fuzz" for t in targets)])
    for t in targets:
        (b / f"seeds-{t}").mkdir()
        (b / f"corpus-{t}").mkdir()
    run([b / "seqlz-fuzz-seeds", b / "seeds-decode", b / "seeds-roundtrip"])
    jobs = [(t, subprocess.Popen([b / f"seqlz_{t}_fuzz", f"-max_total_time={seconds}", "-timeout=5", f"-artifact_prefix={b}/", b / f"corpus-{t}", b / f"seeds-{t}"],
                                 stdout=subprocess.DEVNULL, stderr=open(b / f"{t}.log", "w"))) for t in targets]
    return [f"fuzzing {t}: {(b / f'{t}.log').read_text(errors='replace')[-1500:]}" for t, p in jobs if p.wait()]


def rules(tree, base, seconds, levels, linux):
    bad, sizes = check(tree, base)
    if linux:
        bad += kernel_macros(tree / "src", base / "src", linux)
    if not bad:
        build_guard(tree)
        some_pages(tree, tree / "some.pages")
        bad = [b for l in levels for b in guard(tree, l, tree / "some.pages", 4096)[0]] or fuzz(tree, seconds)
    if bad:
        print("RULES BROKEN, no cost:")
        print("\n".join("  " + b for b in bad))
        sys.exit(1)
    print(f"rules ok: {sizes}")


def pages_and_mean(kind, lines):
    """n and the mean in us of a line of init.c, e.g. "swap-in, flushed    n  19738: ... mean 3239 ns" """
    m = [x for x in (re.search(re.escape(kind) + r"\s+n\s+(\d+):.* mean (\d+) ns", l) for l in lines) if x]
    if len(m) != 1:
        sys.exit(f"FAILED no '{kind}' in the log")
    return int(m[0][1]), int(m[0][2]) / 1000


def read_vm(text):
    """per boot of a MODE=swap log: codec -> (bytes per page, read, write, pages, compressed bytes of them), over the corpus's pages, without the
    same-filled ones that init.c adds"""
    boots, cur = [], None
    for l in text.splitlines():
        if cur is None or l.startswith("BOOT "):
            cur = {}
            boots.append(cur)
        l = l[l.find("RESULT "):] if "RESULT " in l else ""
        if l:
            cur.setdefault(l.split()[1], []).append(l)
    out = []
    for b in (b for b in boots if b):
        added = int(re.search(r"\((\d+) added\)", " ".join(b.get("swap:", ["(0 added)"])))[1])
        r = {}
        for name, lines in b.items():
            if name in ("swap:", "PAGE"):
                continue
            text = " ".join(lines)
            if "came back different" in text:
                sys.exit(f"RULES BROKEN, no cost: {name}: the pages came back different from zram")
            if left := [m for m in re.findall(r": (\d+) of \d+ pages still resident", text) if int(m)]:
                sys.exit(f"FAILED {name}: up to {max(map(int, left))} pages were not swapped out, so there is no time and no size for them: refused by the codec, or no memory")
            orig, compressed_bytes, used = map(int, re.search(r"mm_stat\s+(\d+)\s+(\d+)\s+(\d+)", text).groups())
            t = []
            for compressed, same in (("swap-in, flushed", "swap-in, flushed, same-filled"), ("swap-out, one call per page", "swap-out, same-filled")):
                (n, x), (m, y) = pages_and_mean(compressed, lines), pages_and_mean(same, lines)
                m -= added
                t.append((n * x + m * y) / (n + m))
            r[name] = (used / (orig / 4096 - added), *t, orig // 4096 - added, compressed_bytes)
        out.append(r)
    return out


def read_sets(text, name):
    """set of pages -> its boots, of a log of tools/zram-vm/run.sh; name is for a log with one set, which does not name it"""
    first, *more = re.split(r"^PAGES ", text, flags=re.M)
    return {Path(p.partition("\n")[0]).name: read_vm(p.partition("\n")[2]) for p in more} if more else {name: read_vm(first)}


def bench_parts(text):
    """codec -> its part of the output of seqlz-bench-interleaved"""
    return {re.match(r"[\w-]+", p)[0]: p for p in re.split(r"^codec\s+", text, flags=re.M)[1:]}


def read_times(text):
    """codec -> (read, write)"""
    f = lambda k, part: float(re.search(rf"^{k}\s.*?([\d.]+)$", part, re.M)[1]) / 1000
    return {c: (f("decompress cold", p), f("compress", p)) for c, p in bench_parts(text).items()}


def read_sizes(text):
    return {c: float(re.search(r"([\d.]+) bytes/page", p)[1]) for c, p in bench_parts(text).items()}


def cost(c, lz4):
    return 100 * c[0] ** 2 * (c[1] + c[2]) / (lz4[0] ** 2 * (lz4[1] + lz4[2]))


def report(sets, base=None):
    """sets: name -> list of runs, a run is codec -> (bytes, read, write) with lz4 in it"""
    codecs = list(dict.fromkeys(c for runs in sets.values() for r in runs for c in r))
    costs = {}  # codec -> set -> cost per run
    for s, runs in sets.items():
        if not all("lz4" in r for r in runs):
            sys.exit(f"FAILED {s}: no lz4 in every boot, the cost is relative to it")
        print(f"\n{s}, {len(runs)} runs\n{'':12}{'bytes':>9}{'read us':>9}{'write us':>9}{'cost':>8}   lowest to highest run")
        for c in codecs:
            if not all(c in r for r in runs):
                continue
            k = costs.setdefault(c, {})[s] = [cost(r[c], r["lz4"]) for r in runs]
            print(f"{c:12}" + "".join(f"{st.median(r[c][i] for r in runs):9.2f}" for i in range(3)) + f"{st.median(k):8.2f}   {min(k):.2f} to {max(k):.2f}")
    if len(sets) > 1:
        print(f"\ngeometric mean over the {len(sets)} sets, each counts the same")
        for c in codecs:
            some = len(costs.get(c, {})) < len(sets)  # its mean would be over other pages than that of the others
            print(f"{c:12}" + ("       -   not in all boots of all sets" if some else f"{st.geometric_mean([st.median(k) for k in costs[c].values()]):8.2f}"))
    if not base:
        return
    print(f"\nagainst {base}, % (minus is better)")
    change = {}
    for c in codecs:
        if c in ("lz4", base):
            continue
        d = {s: [100 * (x / y - 1) for x, y in zip(costs[c][s], costs[base][s])] for s in sets}
        runs = [st.mean(v) for v in zip(*d.values())]
        change[c] = (st.mean(st.median(v) for v in d.values()), min(runs), max(runs), max((st.median(v), s) for s, v in d.items()))
        m, lo, hi, (w, s) = change[c]
        print(f"{c:12}{m:+7.2f}   runs {lo:+.2f} to {hi:+.2f}   worst set {w:+.2f} {s}")
    noise = max(abs(x) for x in change["same"][:3])
    m, lo, hi, (w, s) = change["new"]
    if w > 1:
        print(f"VERDICT not better: {w:+.2f}% on {s}, no set may get more than 1% worse")
    elif hi < 0 and -m > noise:
        print(f"VERDICT better by {-m:.2f}%, noise {noise:.2f}%")
    elif lo > 0 and m > noise:
        print(f"VERDICT worse by {m:.2f}%, noise {noise:.2f}%")
    else:
        print(f"VERDICT no difference: {m:+.2f}%, noise {noise:.2f}%")
    if noise > 1:
        print("the noise is high, something else ran: measure again")


def quick(a, tmp):
    """the same tree built twice, lz4 in each run"""
    jobs = []
    for n in ("base", "same", "new"):
        run(["cmake", "-S", tmp / n, "-B", tmp / n / "b", "-G", "Ninja", "-DBUILD_TESTING=OFF", f"-DSEQLZ_KERNEL_TREE={a.linux}"])
        jobs.append(subprocess.Popen(["cmake", "--build", tmp / n / "b", "--target", "seqlz-bench-interleaved", "seqlz-sample-corpus"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True))
    for j in jobs:
        out = j.communicate()[0]
        if j.returncode:
            sys.exit("FAILED build\n" + out[-3000:])
    codec = f"seqlz-{a.level}"
    samples = samples_guarded(a, tmp / "base/b/seqlz-sample-corpus", tmp)
    # sizes of all pages, and every page has to come back; two at a time, each has a whole set in memory
    of = lambda x: read_sizes(run([tmp / x[1] / "b/seqlz-bench-interleaved", "--codecs", f"lz4,{codec}", "--corpus", x[0], "--no-timing"]))
    with ThreadPoolExecutor(2) as ex:
        jobs = [(p, n) for p in a.pages for n in ("base", "new")]
        sizes = dict(zip(jobs, ex.map(of, jobs)))
    # from here on nothing else runs
    sets = {}
    for p, (s, _) in zip(a.pages, samples):
        size = {n: sizes[p, "new" if n == "new" else "base"] for n in ("base", "same", "new")}
        runs = sets[s.name] = []
        for k in range(a.runs):
            b = {n: read_times(run([tmp / n / "b/seqlz-bench-interleaved", "--codecs", f"lz4,{codec}", "--corpus", s, "--cpu", a.cpu, "--repetitions", 3]))
                 for n in (["base", "same", "new"] * 2)[k % 3:k % 3 + 3]}
            # each one relative to the lz4 of its own process
            lz4 = b["base"]["lz4"]
            r = {"lz4": (size["base"]["lz4"], *lz4)}
            for n in b:
                f = sum(lz4) / sum(b[n]["lz4"])
                if abs(1 / f - 1) > 0.1:
                    sys.exit(f"FAILED {s.name}: lz4 took {100 / f - 100:+.0f}% time next to {n}, against next to base: the PC is not quiet, or the codec slows down what runs after it")
                r[n] = (size[n][codec], *(t * f for t in b[n][codec]))
            runs.append(r)
    report(sets, "base")
    print("times in userspace, without the kernel's part: a screen, `final` decides")


def final(a, tmp):
    run(["cmake", "-S", tmp / "base", "-B", tmp / "b", "-G", "Ninja", "-DBUILD_TESTING=OFF"])
    run(["cmake", "--build", tmp / "b", "--target", "seqlz-sample-corpus"])
    samples = samples_guarded(a, tmp / "b/seqlz-sample-corpus", tmp)
    names, stored = [s for s, _ in samples], {s.name: x for s, x in samples}
    env = dict(os.environ, MODE="swap", BOOTS=str(a.runs), TMPDIR=str(tmp), VARIANTS=" ".join(f"{n}={tmp / n}" for n in ("base", "same", "new")),
               ALGOS=f"lz4,base-{a.level},same-{a.level},new-{a.level}")
    log = run(["bash", tmp / "base/tools/zram-vm/run.sh", a.linux, *names], env=env)
    if a.log:
        Path(a.log).write_text(log)
    objects = re.findall(r"^OBJECT new (seqlz\S+) text (\d+) rodata (\d+) writable (\d+)$", log, re.M)
    backend = [re.search(rf"^OBJECT {n} backend_seqlz.o text (\d+) rodata \d+ writable (\d+)$", log, re.M) for n in ("base", "new")]
    # its code allocates the work memory, so it changes a bit with the size of that
    if None in backend or abs(int(backend[0][1]) - int(backend[1][1])) > 64 or backend[0][2] != backend[1][2]:
        sys.exit("RULES BROKEN in the kernel, no cost: zram's backend is another one with this codec's headers")
    if not objects or any(int(w) for *_, w in objects) or sum(int(t) + int(r) for _, t, r, _ in objects) > 2 * CODE_AND_TABLES:
        sys.exit(f"RULES BROKEN in the kernel, no cost: writable data or too large: {objects}")
    sets = {s: [{re.sub(r"^(base|same|new)-.*", r"\1", c): v for c, v in r.items()} for r in runs] for s, runs in read_sets(log, names[0].name).items()}
    if len(sets) != len(names) or any(len(runs) != a.runs or any(len(r) != 4 for r in runs) for runs in sets.values()):
        sys.exit(f"FAILED a boot without results\n{log[-2000:]}")
    # the kernel's build of the codec writes what the tested one writes; zram has a page more, the header of the swap device
    for s, runs in sets.items():
        for r in runs:
            pages, size = r["new"][3:]
            more = pages - stored[s][0]
            if not 0 <= more <= 2 or not 0 <= size - stored[s][1] <= 4096 * more:
                sys.exit(f"RULES BROKEN, no cost: {s}: zram has {size} bytes for {pages} pages, the codec wrote {stored[s][1]} for {stored[s][0]}")
    report(sets, "base")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("what", choices=("check", "quick", "final", "report"))
    ap.add_argument("pages", nargs="*")
    ap.add_argument("--linux", help="a git checkout of Linux, see docs/swap-cost.md")
    ap.add_argument("--candidate", type=Path, default=REPO, help="the checkout with the candidate's src/, default this one")
    ap.add_argument("--base", default="origin/main", help="git revision to compare with, default origin/main")
    ap.add_argument("--level", type=int, help="level of seqlz, default 2; check tests all three")
    ap.add_argument("--runs", type=int, default=4, help="processes or boots, default 4")
    ap.add_argument("--sample", type=int, help="pages per set to time, default 4000 for quick and 20000 for final")
    ap.add_argument("--cpu", type=int, default=2, help="CPU for quick, default 2")
    ap.add_argument("--fuzz", type=int, default=10, help="seconds of fuzzing, default 10")
    ap.add_argument("--log", help="keep the VM's log here")
    a = ap.parse_args()
    if a.what == "report":
        sets = {}
        for p in a.pages:
            for s, runs in read_sets(Path(p).read_text(errors="replace"), Path(p).stem).items():
                if s in sets:
                    sys.exit(f"FAILED two sets of pages are called {s}: rename a log, or report them one by one")
                sets[s] = runs
        return report(sets)
    if a.what != "check" and not (a.linux and a.pages):
        ap.error(f"{a.what} needs --linux and pages")
    if len({Path(p).name for p in a.pages}) < len(a.pages):
        ap.error("two sets of pages have the same name")
    if a.runs < 1:
        ap.error("--runs is at least 1")
    a.sample = a.sample or (4000 if a.what == "quick" else 20000)
    with tempfile.TemporaryDirectory(prefix="swap-cost-") as t:  # mode 700, it holds pages
        tmp = Path(t)
        levels = [a.level] if a.level else [1, 2, 3] if a.what == "check" else [2]
        a.level = levels[0]
        print(f"base {make_trees(a.base, a.candidate.resolve(), tmp)}, level {', '.join(map(str, levels))}", flush=True)
        rules(tmp / "new", tmp / "base", a.fuzz, levels, a.linux)
        sys.stdout.flush()
        if a.what != "check":
            cpu = a.cpu if a.what == "quick" else 2  # run.sh's
            clock = fixed_clock(cpu)
            {"quick": quick, "final": final}[a.what](a, tmp)
            if clock := clock or fixed_clock(cpu):
                print(f"WARNING {clock}")


if __name__ == "__main__":
    main()
