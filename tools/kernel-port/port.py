#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""port.py <linux tree>: seqlz as the kernel would have it, written into a Linux source tree.

src/ stays the one source of the codec. This writes from it:
  include/linux/seqlz.h                 the interface, src/linux/seqlz.h: compress, decompress
  lib/seqlz/seqlz_format.h, seqlz_tables.h, seqlz_internal.h: from src/, without what only the harness
                                        uses
  lib/seqlz/seqlz_compress.c, seqlz_compress_literals.c, seqlz_decompress.c,
  seqlz_decompress_literals.c:          from src/; the encoder of src/seqlz_encoder.h and the
                                        matcher of src/seqlz_match.h in seqlz_compress.c
  lib/seqlz/gen_seqlz_tables.c          src/seqlz_codes.c and tools/gen-tables/gen_seqlz_tables.c, a
                                        program for the build host that writes the codes and decode
                                        tables, seqlz_tables.c, when the kernel is built
  lib/seqlz/seqlz_lengths.h             the code lengths it builds them from, written in the tree by
                                        scripts/gen-seqlz-lengths.py, tools/kernel-port/gen-seqlz-lengths.py,
                                        from lib/seqlz/seqlz_counts.txt, bench/seqlz_counts.txt with
                                        comments of its own and lines of at most 80 columns
  lib/seqlz/tests/seqlz_kunit.c         the KUnit tests, tools/kernel-port/seqlz_kunit.c, with the
                                        tables' SHA-256 and the worked example from docs/format.md
  lib/seqlz/Makefile, .kunitconfig, .gitignore, lib/Kconfig, lib/Kconfig.debug, lib/Makefile: the module seqlz,
                                        CONFIG_SEQLZ, and CONFIG_SEQLZ_KUNIT_TEST
  drivers/block/zram/backend_seqlz.[ch] from tools/kernel-port/, with Kconfig, Makefile and zcomp.c; the
                                        backend in the form of the tree's zcomp, with one context per
                                        CPU or with separate ones for compression and decompression
  MAINTAINERS                           the entry of seqlz, with the project's page
  Documentation/admin-guide/blockdev/zram.rst: the backend and its page size
  arch/x86/include/asm/processor.h      x86-prefetcht0.patch, prefetch() as prefetcht0 on x86-64, which
                                        clang drops otherwise; not if the tree has it already
The code and its comments are src/'s as they are. Fails if one of them refers to this repository (its
documents, tools and build) or gives a reason that only holds for the Mi 9T's 4.14, Fedora's config or our
test machines, naming it; the one URL it keeps is PROJECT_URL.
  Documentation/staging/seqlz.rst       docs/format.md as reStructuredText, see format_rst.py, and the
                                        interface's kernel-doc, in the
                                        index of Documentation/staging/
Writes only into the tree; run it on a copy or a branch, tools/kernel-port/check.sh does.
"""
import argparse
import pathlib
import re
import subprocess
import sys

import format_rst

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent.parent
SRC = REPO / "src"
WIDTH = 80

# what only the harness and the tests of src/ use, left out of the kernel's copy
HARNESS_ONLY = re.compile(r"\bseqlz_find\b|\bseqlz_encode\b|\bseqlz_sequence\b|\bSEQLZ_MAX_SEQUENCES\b")

# the one reference to this repository the kernel's copy keeps, the project's page in MAINTAINERS
PROJECT_URL = "https://github.com/martinus/seqlz"
# as the whole URL: with a path after it, it is not the one
KEPT_URLS = re.compile(re.escape(PROJECT_URL) + r"(?![\w/#-]|\.\w)")
SPEC = "Documentation/staging/seqlz.rst"
# the functions' kernel-doc, from the header, at the end of the specification
SPEC_API = """
Interface
=========

.. kernel-doc:: include/linux/seqlz.h
"""
# nothing in lib/ depends on the CPU model: such a choice is arch code's, a static key at most
CPU_MODEL = re.compile(r"read_cpuid|\bMIDR_|boot_cpu_data|x86_model")
# what may not be left in the kernel's copy
FORBIDDEN = re.compile(r"docs/|explored|seqlz-bench|seqlz-score|seqlz-train|\bbench_|tools/|bench/|"
                       r"CMake|src/|#\d{2,3}\b|"
                       r"seqlz-[0-9]\b|zramphone|\bdump\b|\bcorpus\b|"
                       # the reasons of an old kernel, a distribution or our test machines, which mainline
                       # does not have
                       r"4\.14|Mi 9T|Fedora|kernel VM|\bthe phone|\bthe PC\b")

# the entry in MAINTAINERS, its fields in the order the file's head gives, the files in alphabetic order
MAINTAINERS_ENTRY = f"""SEQLZ COMPRESSION LIBRARY
M:	Martin Leitner-Ankerl <martin.ankerl@gmail.com>
L:	linux-mm@kvack.org
L:	linux-kernel@vger.kernel.org
S:	Maintained
W:	{PROJECT_URL}
F:	Documentation/staging/seqlz.rst
F:	drivers/block/zram/backend_seqlz.*
F:	include/linux/seqlz.h
F:	lib/seqlz/
F:	scripts/gen-seqlz-lengths.py
"""
# the backend in zram's documentation, after what it says about levels; the facts are backend_seqlz.c's
ZRAM_RST = "Documentation/admin-guide/blockdev/zram.rst"
ZRAM_DOC = """seqlz (CONFIG_ZRAM_BACKEND_SEQLZ) is for 4 KiB pages only. It supports
neither `level` nor a dictionary.

"""
# the comment of the counts in the kernel's copy, instead of the one of bench/
COUNTS_HEAD = """# SPDX-License-Identifier: GPL-2.0-only OR MIT
# The symbol counts of seqlz's tables for blocks of 4 KiB, which
# scripts/gen-seqlz-lengths.py turns into lib/seqlz/seqlz_lengths.h. Counted on
# 1 091 983 memory pages of a desktop and a phone, with seqlz's matcher. The
# literal tables by k-means over the 981 337 pages with more than 64 literals.
# token and value: how often each symbol occurred, by number. lit: the pages of a
# literal table, then how often each byte occurred as a literal on them, or as a
# literal's delta on the pages coded with deltas.
"""


def cut(text, pattern):
    """the one match of the regular expression pattern, across lines, removed"""
    found = re.findall(pattern, text, re.S)
    assert len(found) == 1, (pattern, len(found))
    return re.sub(pattern, "", text, flags=re.S)


def must(text, a, b, count=1):
    assert text.count(a) == count, (a, text.count(a))
    return text.replace(a, b)


def port_interface():
    """include/linux/seqlz.h: src/linux/seqlz.h"""
    return (SRC / "linux" / "seqlz.h").read_text()


def port_format():
    """lib/seqlz/seqlz_format.h: the format's numbers; with seqlz_tables.h it builds for the host too, for
    gen_seqlz_tables, so only headers that tools/include has"""
    return (SRC / "seqlz_format.h").read_text()


def port_tables_h():
    """lib/seqlz/seqlz_tables.h: the tables' layout, and the tables themselves, generated"""
    return (SRC / "seqlz_tables.h").read_text()


def port_internal():
    """lib/seqlz/seqlz_internal.h: what the codec's files share"""
    t = (SRC / "seqlz_internal.h").read_text()
    # the cast is for C++, which src/ is compiled as too
    t = must(t, "\tconst u8 *q = (const u8 *)p; /* a cast for the C++ of the harness */\n", "\tconst u8 *q = p;\n")
    return t


def port_c(name):
    """lib/seqlz/seqlz_<name>.c from src/"""
    return (SRC / f"seqlz_{name}.c").read_text()


def header_body(name, into):
    """src/<name> without its head and its include guard, what follows its last include, for the file into;
    fails if the header includes a kernel header that into does not"""
    h = (SRC / name).read_text()
    missing = set(re.findall(r"^#include <.*>$", h, re.M)) - set(re.findall(r"^#include <.*>$", into, re.M))
    assert not missing, (name, missing)
    last = list(re.finditer(r"^#include .*\n", h, re.M))[-1]
    return h[last.end():h.rindex("#endif")].strip("\n")


def port_compress():
    t = (SRC / "seqlz_compress.c").read_text()
    # the encoder of seqlz_encoder.h and the matcher of seqlz_match.h in place: the headers are there for
    # seqlz_find() and seqlz_encode() of seqlz_harness.c, which only the harness uses
    t = must(t, '#include "seqlz_encoder.h"\n#include "seqlz_match.h"\n\n',
             '#include "seqlz_internal.h"\n\n'
             "/* ---- encoder ---- */\n\n" + header_body("seqlz_encoder.h", t) + "\n\n"
             "/* ---- the matcher ---- */\n\n" + header_body("seqlz_match.h", t) + "\n\n")
    return t


def port_gen():
    """lib/seqlz/gen_seqlz_tables.c: src/seqlz_codes.c as a program for the build host, which writes the
    codes and decode tables as C, with the program of tools/gen-tables/gen_seqlz_tables.c"""
    t = (SRC / "seqlz_codes.c").read_text()
    t = must(t, "/*\n * The codes and decode tables, built from the code lengths:\n * seqlz_tables_build(). A program "
                "for the build host prints them as C, see\n * tools/gen-tables/, and every build of seqlz compiles "
                'that.\n */\n#include <linux/errno.h>\n#include <linux/string.h>\n\n#include "seqlz.h"\n',
             "/*\n * gen_seqlz_tables: seqlz's codes and decode tables, built from the code\n"
             " * lengths of seqlz_lengths.h and printed as lib/seqlz/seqlz_tables.c. A program\n"
             " * for the build host, run when the kernel is built.\n */\n"
             "#include <errno.h>\n#include <stdio.h>\n#include <string.h>\n\n"
             '#include "seqlz_tables.h"\n#include "seqlz_lengths.h"\n')
    # its one caller is main(), below
    t = must(t, "\nint seqlz_tables_build(struct seqlz_tables *t,\n\t\t       const",
             "\nstatic int seqlz_tables_build(struct seqlz_tables *t,\n\t\t\t      const")
    gen = (REPO / "tools" / "gen-tables" / "gen_seqlz_tables.c").read_text()
    t = t.rstrip("\n") + "\n\n" + gen[gen.index("/* ---- the tables as C"):]
    # the KUnit test, a module of its own, checks the codes in the tables
    t = must(t, '"#include \\"seqlz_tables.h\\"\\n\\n"',
             '"#include <kunit/visibility.h>\\n"\n\t       "#include <linux/export.h>\\n\\n"\n\t       "#include \\"seqlz_tables.h\\"\\n\\n"')
    t = must(t, '\tprintf("};\\n");\n\treturn 0;', '\tprintf("};\\nEXPORT_SYMBOL_IF_KUNIT(seqlz_tables);\\n");\n\treturn 0;')
    return t


# lib/seqlz/Makefile: the module, and its tables, which gen_seqlz_tables, a program for the build host,
# writes from the code lengths, as lib/crc's gen_crc32table and lib/raid's mktables do; without the line
# for the KUnit test
MAKEFILE = """# SPDX-License-Identifier: GPL-2.0-only OR MIT
# -O3, as lib/lz4 builds with: with -O2 seqlz compresses slower, on x86-64
# and arm64. Unlike lib/lz4, a kernel built for size keeps -Os.
ccflags-$(CONFIG_CC_OPTIMIZE_FOR_PERFORMANCE) += -O3

obj-$(CONFIG_SEQLZ) += seqlz.o
seqlz-y := seqlz_compress.o seqlz_compress_literals.o seqlz_decompress.o \\
	   seqlz_decompress_literals.o seqlz_tables.o

# the codes and decode tables, built from the code lengths of seqlz_lengths.h
hostprogs := gen_seqlz_tables
HOSTCFLAGS_gen_seqlz_tables.o := -I$(srctree)/tools/include

quiet_cmd_gen_seqlz_tables = GEN     $@
      cmd_gen_seqlz_tables = $(obj)/gen_seqlz_tables > $@

targets += seqlz_tables.c
$(obj)/seqlz_tables.c: $(obj)/gen_seqlz_tables FORCE
	$(call if_changed,gen_seqlz_tables)
"""
MAKEFILE_KUNIT = "\nobj-$(CONFIG_SEQLZ_KUNIT_TEST) += tests/seqlz_kunit.o\n"


def port_counts():
    """bench/seqlz_counts.txt with the comment of the kernel's copy and at most 80 columns"""
    words = [w for line in (REPO / "bench" / "seqlz_counts.txt").read_text().split("\n")
             if not line.startswith("#") for w in line.split()]
    out, line = [], ""
    for w in words:
        if line and (w in ("token", "value", "lit") or len(line) + 1 + len(w) > WIDTH):
            out.append(line)
            line = ""
        line = f"{line} {w}" if line else w
    out.append(line)
    return COUNTS_HEAD + "\n".join(out) + "\n"


def port_kunit():
    """the KUnit tests, with what they check against from docs/format.md: the tables' SHA-256 and the
    bytes of the worked example"""
    t = (HERE / "seqlz_kunit.c").read_text()
    spec = (REPO / "docs" / "format.md").read_text()
    for key, sha in re.findall(r"^\| `(\w+)` \| `([0-9a-f]{64})` \|", spec, re.MULTILINE):
        t = must(t, f'"@{key}@"', f'"{sha}"')
    m = re.search(r"The (\d+) bytes `([0-9a-f ]+)` are a 4 KiB block of `ab`", spec)
    assert m, "no example in docs/format.md"
    example = ["0x" + b for b in m.group(2).split()]
    assert len(example) == int(m.group(1)), m.group(0)
    lines = [", ".join(example[k:k + 8]) for k in range(0, len(example), 8)]
    t = must(t, "\t@EXAMPLE@\n", "".join(f"\t{l},\n" for l in lines))
    assert "@" not in t, "a value of docs/format.md not found"
    return t


def zcomp_split(tree):
    """whether the tree's zram has separate compression and decompression contexts, as Sergey
    Senozhatsky's series of October 2026 makes them"""
    return "struct zcomp_cstrm" in (tree / "drivers/block/zram/zcomp.h").read_text()


def resolve(text, split):
    """the template's ZCOMP_RW_SPLIT parts kept for a tree with the split, the others for one without,
    and every #ifdef, #ifndef, #else and #endif of it gone; nothing nested"""
    out, keep = [], None
    for line in text.split("\n"):
        if line in ("#ifdef ZCOMP_RW_SPLIT", "#ifndef ZCOMP_RW_SPLIT"):
            assert keep is None, "nested ZCOMP_RW_SPLIT"
            keep = split if line.startswith("#ifdef") else not split
        elif line == "#else" and keep is not None:
            keep = not keep
        elif line == "#endif" and keep is not None:
            keep = None
        elif keep is None or keep:
            out.append(line)
    assert keep is None, "ZCOMP_RW_SPLIT without #endif"
    # a part that went can leave two blank lines in a row
    return re.sub(r"\n{3,}", "\n\n", "\n".join(out))


def port_backend(tree):
    """backend_seqlz.c for the tree's zcomp, without the template's comment"""
    t = (HERE / "backend_seqlz.c").read_text()
    t = cut(t, r"/\*\n \* port\.py keeps the ZCOMP_RW_SPLIT parts.*?\*/\n")
    t = resolve(t, zcomp_split(tree))
    assert "ZCOMP_RW_SPLIT" not in t
    return t


def patch(path, a, b, marker):
    t = path.read_text()
    if marker in t:
        sys.exit(f"{path}: already has {marker}")
    path.write_text(must(t, a, b))


def apply_patch(tree, path):
    """a patch of the series that is not seqlz's own, unless the tree has it: then it applies in reverse"""
    patch = ["patch", "-p1", "-s", "-f", "-d", str(tree), "-i", str(path)]
    if subprocess.run(patch + ["-R", "--dry-run"], capture_output=True).returncode == 0:
        return
    subprocess.run(patch + ["-N"], check=True)


def library():
    """the library's own files, but for the code lengths, see write()"""
    return {
        "include/linux/seqlz.h": port_interface(),
        "lib/seqlz/seqlz_format.h": port_format(),
        "lib/seqlz/seqlz_tables.h": port_tables_h(),
        "lib/seqlz/seqlz_internal.h": port_internal(),
        "lib/seqlz/seqlz_compress.c": port_compress(),
        "lib/seqlz/seqlz_compress_literals.c": port_c("compress_literals"),
        "lib/seqlz/seqlz_decompress.c": port_c("decompress"),
        "lib/seqlz/seqlz_decompress_literals.c": port_c("decompress_literals"),
        "lib/seqlz/gen_seqlz_tables.c": port_gen(),
        "lib/seqlz/seqlz_counts.txt": port_counts(),
        "lib/seqlz/Makefile": MAKEFILE,
        # what the build generates, as lib/crc/.gitignore
        "lib/seqlz/.gitignore": "# SPDX-License-Identifier: GPL-2.0-only\n/gen_seqlz_tables\n/seqlz_tables.c\n",
        "scripts/gen-seqlz-lengths.py": (HERE / "gen-seqlz-lengths.py").read_text(),
    }


def check_references(files):
    """stops if one of files, path to text, has what may not be left in the kernel's copy"""
    left = []
    for path, text in files.items():
        for n, line in enumerate(text.split("\n"), 1):
            # the kernel's own tools/include, for the host program that writes the tables
            if FORBIDDEN.search(KEPT_URLS.sub("", line).replace("$(srctree)/tools/include", "")) or \
                    HARNESS_ONLY.search(line) or \
                    path.startswith("lib/") and CPU_MODEL.search(line):
                left.append(f"{path}:{n}: {line.strip()}")
    if left:
        sys.exit("references to this repository, reasons of our machines or a CPU model in lib/ left:\n" + "\n".join(left))


def write(tree, out):
    """out, path to text, into tree, and the library's code lengths; the paths of all"""
    for path, text in out.items():
        (tree / path).parent.mkdir(parents=True, exist_ok=True)
        (tree / path).write_text(text)
    # the code lengths, by the script in the tree, as anybody would make them again; the codes and decode
    # tables are generated from them when the kernel is built, see MAKEFILE
    (tree / "scripts/gen-seqlz-lengths.py").chmod(0o755)
    lengths = "lib/seqlz/seqlz_lengths.h"
    (tree / lengths).write_text(subprocess.run(
        [sys.executable, "scripts/gen-seqlz-lengths.py", "lib/seqlz/seqlz_counts.txt"], cwd=tree, check=True,
        capture_output=True, text=True).stdout)
    return [*out, lengths]


def main():
    args = argparse.ArgumentParser(usage=__doc__, add_help=False)
    args.add_argument("tree", type=pathlib.Path)
    tree = args.parse_args().tree
    if not (tree / "drivers/block/zram/zcomp.c").exists():
        sys.exit(f"{tree} is not a Linux tree with zram")
    out = library()
    out["lib/seqlz/Makefile"] += MAKEFILE_KUNIT
    out.update({
        SPEC: ".. SPDX-License-Identifier: GPL-2.0-only OR MIT\n\n" +
              format_rst.convert((REPO / "docs" / "format.md").read_text()) + SPEC_API,
        "lib/seqlz/tests/seqlz_kunit.c": port_kunit(),
        "lib/seqlz/.kunitconfig": "CONFIG_KUNIT=y\nCONFIG_SEQLZ=y\nCONFIG_SEQLZ_KUNIT_TEST=y\n",
        "drivers/block/zram/backend_seqlz.c": port_backend(tree),
        "drivers/block/zram/backend_seqlz.h": (HERE / "backend_seqlz.h").read_text(),
    })
    check_references(out | {"MAINTAINERS": MAINTAINERS_ENTRY, ZRAM_RST: ZRAM_DOC})
    paths = write(tree, out)

    # the prompt, so that the KUnit test can depend on the library instead of selecting it, also where
    # zram's backend is not there to select it, e.g. with 64 KiB pages
    patch(tree / "lib/Kconfig", "config LZ4_DECOMPRESS\n\ttristate\n\n",
          "config LZ4_DECOMPRESS\n\ttristate\n\n"
          "config SEQLZ\n"
          "\ttristate \"seqlz compression library\" if KUNIT\n"
          "\thelp\n"
          "\t  Compression of single blocks of 4 KiB, for zram. The code that\n"
          "\t  needs it selects it.\n\n"
          "\t  Say Y or M here only to run its KUnit tests without zram.\n\n"
          "\t  If unsure, say N.\n\n", "config SEQLZ\n")
    # with the other KUnit tests of lib/, in the runtime testing menu
    patch(tree / "lib/Kconfig.debug", "config PRANDOM_KUNIT_TEST\n",
          "config SEQLZ_KUNIT_TEST\n"
          "\ttristate \"KUnit tests for seqlz\" if !KUNIT_ALL_TESTS\n"
          "\tdepends on KUNIT && SEQLZ\n"
          "\tdefault KUNIT_ALL_TESTS\n"
          "\tselect CRYPTO_LIB_SHA256\n"
          "\thelp\n"
          "\t  KUnit tests for seqlz: its tables against their SHA-256,\n"
          "\t  blocks that are compressed and decompressed again, and\n"
          "\t  damaged or invalid blocks.\n\n"
          "\t  For more information on KUnit and unit tests in general,\n"
          "\t  please refer to the KUnit documentation in\n"
          "\t  Documentation/dev-tools/kunit/.\n\n"
          "\t  If unsure, say N.\n\n"
          "config PRANDOM_KUNIT_TEST\n", "config SEQLZ_KUNIT_TEST\n")
    # the configuration of kunit.py --alltests: the test depends on the library, which nothing selects there
    patch(tree / "tools/testing/kunit/configs/all_tests.config", "CONFIG_PRIME_NUMBERS=y\n",
          "CONFIG_PRIME_NUMBERS=y\n\nCONFIG_SEQLZ=y\n", "CONFIG_SEQLZ=y\n")
    patch(tree / "Documentation/staging/index.rst", "   rpmsg\n   speculation\n",
          "   rpmsg\n   seqlz\n   speculation\n", "   seqlz\n")
    patch(tree / "lib/Makefile", "obj-$(CONFIG_LZ4_DECOMPRESS) += lz4/\n",
          "obj-$(CONFIG_LZ4_DECOMPRESS) += lz4/\nobj-$(CONFIG_SEQLZ) += seqlz/\n", "CONFIG_SEQLZ")
    z = tree / "drivers/block/zram"
    kc = (z / "Kconfig").read_text()
    if "ZRAM_BACKEND_SEQLZ" in kc:
        sys.exit("drivers/block/zram/Kconfig already has ZRAM_BACKEND_SEQLZ")
    kc = must(kc, "\tselect 842_DECOMPRESS\n\n", "\tselect 842_DECOMPRESS\n\n"
              "config ZRAM_BACKEND_SEQLZ\n"
              "\tbool \"seqlz compression support\"\n"
              "\tdepends on ZRAM\n"
              "\tdepends on PAGE_SIZE_4KB\n"
              "\tselect SEQLZ\n"
              "\thelp\n"
              "\t  seqlz is an LZ codec for zram whose sequences and literals\n"
              "\t  are Huffman coded with tables compiled in. It stores pages in\n"
              "\t  less memory than lz4 and takes more time. It supports 4 KiB\n"
              "\t  pages only.\n\n")
    kc = must(kc, "\t\t!ZRAM_BACKEND_842\n", "\t\t!ZRAM_BACKEND_842 && !ZRAM_BACKEND_SEQLZ\n")
    # without help, as the other ZRAM_DEF_COMP_* entries: checkpatch's CONFIG_DESCRIPTION stays
    kc = must(kc, "config ZRAM_DEF_COMP_842\n\tbool \"842\"\n\tdepends on ZRAM_BACKEND_842\n\n",
              "config ZRAM_DEF_COMP_842\n\tbool \"842\"\n\tdepends on ZRAM_BACKEND_842\n\n"
              "config ZRAM_DEF_COMP_SEQLZ\n\tbool \"seqlz\"\n\tdepends on ZRAM_BACKEND_SEQLZ\n\n")
    kc = must(kc, "\tdefault \"842\" if ZRAM_DEF_COMP_842\n",
              "\tdefault \"842\" if ZRAM_DEF_COMP_842\n\tdefault \"seqlz\" if ZRAM_DEF_COMP_SEQLZ\n")
    (z / "Kconfig").write_text(kc)
    patch(z / "Makefile", "zram-$(CONFIG_ZRAM_BACKEND_842)\t\t+= backend_842.o\n",
          "zram-$(CONFIG_ZRAM_BACKEND_842)\t\t+= backend_842.o\n"
          "zram-$(CONFIG_ZRAM_BACKEND_SEQLZ)\t+= backend_seqlz.o\n", "backend_seqlz")
    zc = (z / "zcomp.c").read_text()
    zc = must(zc, '#include "backend_842.h"\n', '#include "backend_842.h"\n#include "backend_seqlz.h"\n')
    zc = must(zc, "#if IS_ENABLED(CONFIG_ZRAM_BACKEND_842)\n\t&backend_842,\n#endif\n",
              "#if IS_ENABLED(CONFIG_ZRAM_BACKEND_842)\n\t&backend_842,\n#endif\n"
              "#if IS_ENABLED(CONFIG_ZRAM_BACKEND_SEQLZ)\n\t&backend_seqlz,\n#endif\n")
    (z / "zcomp.c").write_text(zc)
    # between its neighbours, so that an entry added there fails here instead of breaking the order
    patch(tree / "MAINTAINERS", "F:\tdrivers/iio/chemical/sps30_serial.c\n\nSERIAL DEVICE BUS\n",
          "F:\tdrivers/iio/chemical/sps30_serial.c\n\n" + MAINTAINERS_ENTRY + "\nSERIAL DEVICE BUS\n",
          "F:\tlib/seqlz/")
    # after the two paragraphs about parameters of every algorithm, so the second stays about all of them
    patch(tree / ZRAM_RST, "by the `algorithm_params` write that has configured them.\n\n",
          "by the `algorithm_params` write that has configured them.\n\n" + ZRAM_DOC, "CONFIG_ZRAM_BACKEND_SEQLZ")
    apply_patch(tree, HERE / "x86-prefetcht0.patch")
    print("\n".join(paths))


if __name__ == "__main__":
    main()
