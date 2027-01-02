#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""mutants.py <work dir> <pages>... [--only TEXT] [--fuzz SECONDS]: step 9 of docs/format-check.md.
Plants one difference at a time in seqlz_decompress(), each a change of one rule, in a copy of this
checkout's HEAD in <work dir>, and runs the checks of steps 4 and 6 on it: the rule pairs and the reference
tests of seqlz_test, and seqlz-all-decoders on the pages given. With --fuzz, a mutant they do not find gets
the fuzz targets diff and gen with libFuzzer, ASan and UBSan for that many seconds, which see a read past a
buffer that changes no verdict. A mutant counts as found when one of them fails, and only once it built: a
mutant that does not build is reported as such, never as found or survived. Prints a line per mutant;
exits 1 if one survived. The checkout itself is never changed."""

import argparse
import os
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent.parent
D = "src/seqlz_decompress.c"
L = "src/seqlz_decompress_literals.c"
F = "src/seqlz_format.h"

# (name, the rule it breaks, file, the text, its replacement); the text must be in the file exactly once
MUTANTS = [
    ("len < 2 accepted as 1", "R1", D,
     "\tif (src_len < SEQLZ_HEADER)\n\t\treturn -EINVAL;", "\tif (src_len + 1U < SEQLZ_HEADER)\n\t\treturn -EINVAL;"),
    ("n = BLOCK + 1 accepted", "R2", D,
     "\tif (n_lit > SEQLZ_BLOCK_SIZE)\n\t\treturn -EINVAL;",
     "\tif (n_lit > SEQLZ_BLOCK_SIZE + 1U)\n\t\treturn -EINVAL;"),
    ("raw literals one byte past len", "R3", D,
     "if (SEQLZ_HEADER + n_lit > src_len)", "if (SEQLZ_HEADER + n_lit > src_len + 1U)"),
    ("an escaped token of 3072", "R7", D,
     "if (idx >= SEQLZ_TOKEN_SYMBOLS)", "if (idx > SEQLZ_TOKEN_SYMBOLS)"),
    ("fast path: an offset of |out| + 1", "R11", D,
     "if ((unsigned long)d - off < (unsigned long)dst ||", "if ((unsigned long)d - off + 1U < (unsigned long)dst ||"),
    ("fast path: an offset of 0", "R10", D,
     "\t\tif (!off)\n\t\t\treturn false;\n", ""),
    ("one literal more than are left", "R8", D,
     "nl > (unsigned int)(lit_end - lit) ||", "nl > (unsigned int)(lit_end - lit) + 1U ||"),
    ("literals one past the block's end", "R9", D,
     "\t\t    nl > (unsigned int)(d_end - d))", "\t\t    nl > (unsigned int)(d_end - d) + 1U)"),
    ("slow path: an offset of |out| + 1", "R11", D,
     "\t\tif (off - 1U >= (unsigned long)(d - (u8 *)dst) ||",
     "\t\tif (off - 1U > (unsigned long)(d - (u8 *)dst) ||"),
    ("a match one past the block's end", "R12", D,
     "\t\t    len > (unsigned int)(d_end - d))", "\t\t    len > (unsigned int)(d_end - d) + 1U)"),
    ("8 to 15 bits left at the end", "R14", D,
     "if ((unsigned int)br->count >= 8U || br->p != br->end ||",
     "if ((br->count >= 16 || br->count < 0) || br->p != br->end ||"),
    ("bits needed past the end of B", "R13", D,
     "if ((unsigned int)br->count >= 8U || br->p != br->end ||",
     "if ((br->count >= 8 && br->count < 64) || br->p != br->end ||"),
    ("the padding of B not checked", "R15", D,
     "(br->end[-1] & ((1U << br->count) - 1U)))", "(br->end[-1] & ((1U << br->count) - 1U) & 0U))"),
    ("the last offset starts at 0", "Offsets", D, "end_gap, last = 1;", "end_gap, last = 0;"),
    ("the last offset starts at 2", "Offsets", D, "end_gap, last = 1;", "end_gap, last = 2;"),
    ("15 literals as they are at the block's start, not 16", "deltas", D,
     "unsigned int k = d - out >= SEQLZ_DELTA_FROM ? 0 : SEQLZ_DELTA_PLAIN;", "unsigned int k = d - out >= SEQLZ_DELTA_FROM ? 0 : 15U;"),
    ("slow path: no delta for 16 literals from byte 8 on", "deltas", D,
     "unsigned int k = d - out >= SEQLZ_DELTA_FROM ? 0 : SEQLZ_DELTA_PLAIN;", "unsigned int k = d - out > SEQLZ_DELTA_FROM ? 0 : SEQLZ_DELTA_PLAIN;"),
    ("fast path: no delta for 16 literals from byte 8 on", "deltas", D, "\tif (d - out < SEQLZ_DELTA_FROM) {", "\tif (d - out <= SEQLZ_DELTA_FROM) {"),
    ("fast path: a delta from byte 7 on", "deltas", D, "\tif (d - out < SEQLZ_DELTA_FROM) {", "\tif (d - out < 7) {"),
    ("a last offset of 4 taken as the distance", "deltas", F, "far = !(last & 7U);", "far = !(last & 3U);"),
    ("a delta's distance always 8", "deltas", F, "far = !(last & 7U);", "far = 0U & last;"),
    ("8 deltas added, not exclusive or", "deltas", D,
     "get_unaligned_le64(src) ^ get_unaligned_le64(p - dist)", "get_unaligned_le64(src) + get_unaligned_le64(p - dist)"),
    ("a block of 16 bytes with coded literals", "R4", L,
     "src_len < SEQLZ_LIT_BLOCK_MIN)", "src_len + 1U < SEQLZ_LIT_BLOCK_MIN)"),
    ("a byte 2 of 16", "R5", L, "\tif (set >= SEQLZ_LIT_SETS)", "\tif (set >= SEQLZ_LIT_SETS && set != 16U)"),
    ("w from n + 8", "Layout", L, "width = seqlz_size_bits(n_lit);", "width = seqlz_size_bits(n_lit + 8U);"),
    ("the streams one byte past len", "R6", L,
     "sz > (size_t)(end - start[i]))", "sz > (size_t)(end - start[i]) + 1U)"),
    ("literal j read from stream j + 1", "Coded literals", L,
     "\t\tb[i] = 1;\n\t\tstart[i + 1] = start[i] + sz;\n\t}\n",
     "\t\tb[i] = 1;\n\t\tstart[i + 1] = start[i] + sz;\n\t}\n\tfor (i = 0; i < SEQLZ_LIT_STREAMS; i++)\n\t\tip[i] = start[(i + 1U) & 7U];\n"),
    ("a stream's codes 8 bits short of its end", "R17, R19", L,
     "return left >= 0 && left <= 7 &&", "return left >= 0 && left <= 8 &&"),
    ("a stream's padding not checked", "R18", L,
     "(left == 0 || !(end[-1] & ((1U << left) - 1U)));", "(left == 0 || 1);"),
    ("n > BLOCK not checked again in the literals", "R2, equivalent", L,
     "\tif (n_lit > SEQLZ_BLOCK_SIZE || src_len", "\tif (src_len"),
]


def run(cmd, cwd, log, timeout=None):
    """the exit code, None if the program still ran after timeout seconds"""
    with open(log, "a") as f:
        try:
            return subprocess.run(cmd, cwd=cwd, stdout=f, stderr=subprocess.STDOUT, check=False, timeout=timeout).returncode
        except subprocess.TimeoutExpired:
            return None


class Copy:
    """HEAD of this checkout in work/src, built in work/build: seqlz_test and seqlz-all-decoders; with
    fuzz, also the fuzz targets diff and gen with libFuzzer, ASan and UBSan in work/fuzz"""

    def __init__(self, work, pages, fuzz):
        self.src, self.build, self.fuzz, self.log = work / "src", work / "build", work / "fuzz", work / "log.txt"
        if self.src.exists():
            sys.exit(f"{self.src} exists")
        self.src.mkdir(parents=True)
        archive = subprocess.run(["git", "-C", str(REPO), "archive", "HEAD"], capture_output=True, check=True).stdout
        subprocess.run(["tar", "-x", "-C", str(self.src)], input=archive, check=True)
        # doctest from an earlier build, DOCTEST_SRC, else CMake fetches it
        doctest = os.environ.get("DOCTEST_SRC")
        extra = [f"-DFETCHCONTENT_SOURCE_DIR_DOCTEST={doctest}"] if doctest else []
        self.checks = [[str(self.build / "seqlz_test"), "-tc=format rules:*,seqlz_ref:*"],
                       [str(self.build / "seqlz-all-decoders"), *pages]]
        self.fuzz_seconds = fuzz
        if self.run(["cmake", "-S", str(self.src), "-B", str(self.build), "-G", "Ninja", "-DSEQLZ_WERROR=ON",
                     *extra]):
            sys.exit(f"the unchanged copy does not configure, see {self.log}")
        if fuzz and self.run(["cmake", "-S", str(self.src), "-B", str(self.fuzz), "-G", "Ninja",
                              "-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++",
                              "-DCMAKE_BUILD_TYPE=RelWithDebInfo", "-DBUILD_TESTING=OFF", "-DSEQLZ_FUZZ=ON",
                              "-DSEQLZ_SANITIZE=ON", "-DSEQLZ_WERROR=ON"]):
            sys.exit(f"the unchanged copy's fuzz build does not configure, see {self.log}")
        if not self.built():
            sys.exit(f"the unchanged copy does not build, see {self.log}")
        if self.failed():
            sys.exit(f"the unchanged copy fails, see {self.log}")
        if fuzz:
            self.seeds = self.fuzz / "seeds"
            self.seeds.mkdir()
            self.run([str(self.fuzz / "seqlz-fuzz-seeds"), str(self.seeds), str(self.fuzz / "seeds-roundtrip")])

    def run(self, cmd, cwd=None):
        return run(cmd, cwd or self.src, self.log)

    def built(self):
        ok = self.run(["cmake", "--build", str(self.build), "--target", "seqlz_test", "seqlz-all-decoders"]) == 0
        if ok and self.fuzz_seconds:
            ok = self.run(["cmake", "--build", str(self.fuzz), "--target", "seqlz_diff_fuzz", "seqlz_gen_fuzz",
                           "seqlz-fuzz-seeds"]) == 0
        return ok

    def failed(self):
        """the names of the checks that fail, or run for a minute, as a mutant can loop forever"""
        failed = []
        for cmd in self.checks:
            code = run(cmd, self.src, self.log, timeout=60)
            if code != 0:
                failed.append(Path(cmd[0]).name + (" (timed out)" if code is None else ""))
        return failed

    def fuzz_failed(self):
        """diff and gen side by side for fuzz_seconds, each from its own empty corpus, diff with the seeds"""
        procs = []
        for target in ("diff", "gen"):
            corpus = self.fuzz / f"corpus-{target}"
            subprocess.run(["rm", "-rf", str(corpus)], check=True)
            corpus.mkdir()
            cmd = [str(self.fuzz / f"seqlz_{target}_fuzz"), f"-max_total_time={self.fuzz_seconds}", "-timeout=5",
                   f"-artifact_prefix={self.fuzz}/{target}-", str(corpus)]
            if target == "diff":
                cmd.append(str(self.seeds))
            with open(self.log, "a") as f:
                procs.append((target, subprocess.Popen(cmd, cwd=self.fuzz, stdout=f, stderr=subprocess.STDOUT)))
        return [f"seqlz_{target}_fuzz" for target, proc in procs if proc.wait()]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("work")
    parser.add_argument("pages", nargs="+")
    parser.add_argument("--only", default="", help="the mutants whose name holds this text")
    parser.add_argument("--part", default="0/1", metavar="K/N", help="only every Nth mutant from K on, to run N parts at once")
    parser.add_argument("--fuzz", type=int, default=0, metavar="SECONDS",
                        help="for each mutant the checks do not find, diff and gen with ASan and UBSan this long")
    args = parser.parse_args()
    copy = Copy(Path(args.work).resolve(), [str(Path(p).resolve()) for p in args.pages], args.fuzz)
    k, n = map(int, args.part.split("/"))
    mutants = [m for m in MUTANTS if args.only in m[0]][k::n]
    survived = 0
    for name, rule, file, old, new in mutants:
        path = copy.src / file
        text = path.read_text()
        if text.count(old) != 1:
            sys.exit(f"{name}: the text to change is in {file} {text.count(old)} times, not once")
        path.write_text(text.replace(old, new))
        try:
            if not copy.built():
                verdict = "did not build"
            else:
                failed = copy.failed()
                if not failed and args.fuzz:
                    failed = copy.fuzz_failed()
                verdict = "found by " + ", ".join(failed) if failed else "SURVIVED"
                survived += not failed
        finally:
            path.write_text(text)
        print(f"{rule:16} {name:44} {verdict}", flush=True)
    copy.built()
    print(f"{len(mutants)} mutants, {survived} survived")
    sys.exit(1 if survived else 0)


if __name__ == "__main__":
    main()
