#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""port.py [--levels N] <linux tree>: seqlz as the kernel would have it, written into a Linux source tree.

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
  Documentation/admin-guide/blockdev/zram.rst: the backend, its page size and its levels
  arch/x86/include/asm/processor.h      x86-prefetcht0.patch, prefetch() as prefetcht0 on x86-64, which
                                        clang drops otherwise; not if the tree has it already
On the way: no references to this repository in the comments (its documents, tools and build) and no
reasons that only hold for the Mi 9T's 4.14, Fedora's config or our test machines, which say the reason
in general terms instead; a comment that changed is wrapped again to 80 columns. Fails if a reference is left,
naming it; the one URL it keeps is PROJECT_URL.
  Documentation/staging/seqlz.rst       docs/format.md as reStructuredText, see format_rst.py, and the
                                        interface's kernel-doc, in the
                                        index of Documentation/staging/
Writes only into the tree; run it on a copy or a branch, tools/kernel-port/check.sh does.

--levels N, 1 to 3: only the library's own files, include/linux/seqlz.h, lib/seqlz/ without the tests and
scripts/gen-seqlz-lengths.py, with the first N levels, into any directory. series.sh makes one patch per
level of them.
"""
import argparse
import pathlib
import re
import subprocess
import sys
import textwrap

import format_rst

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent.parent
SRC = REPO / "src"
WIDTH = 80

# the levels the copy has, see SEQLZ_LEVELS in src/linux/seqlz.h; --levels makes it fewer
LEVELS = 3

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
FORBIDDEN = re.compile(r"docs/|explored|seqlz-bench|seqlz-score|seqlz-train|\bbench_|SEQLZ_PAGE_BITS|tools/|bench/|"
                       r"CMake|\.inc\b|src/|#\d{2,3}\b|"
                       r"seqlz-fast|seqlz-[0-9]\b|zramphone|\bdump\b|\bcorpus\b|"
                       # src/'s old name of seqlz_decompress(), which the kernel never had
                       r"\bseqlz_decode\(|"
                       # the reasons of an old kernel, a distribution or our test machines, which mainline
                       # does not have
                       r"4\.14|Mi 9T|Fedora|kernel VM|\bthe phone|\bthe PC\b")

# whole sentences or phrases of comments, as they read after the comment's lines are joined
REWRITES = [
    ("docs/format.md is the specification.", f"{SPEC} specifies the format."),
]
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
`level` 1 to 3, but no dictionary. Level 1 stores the literals as they are,
level 2, the default, Huffman codes them, and level 3 can also store them as
differences to earlier bytes and code them with a table of the page's own. Each
level stores pages in less memory than the one before and takes more time::

	echo "algo=seqlz level=1" > /sys/block/zram0/algorithm_params

"""
# a measurement's heading in parentheses, with a number of an item or a remark after it
HEADING = re.compile(r" ?\(\"[^\"]+\"(?:,? [^)]*)?\)")

# the comment of the counts in the kernel's copy, instead of the one of bench/, and the level each
# sentence is for
COUNTS_HEAD = [
    (1, "The symbol counts of seqlz's tables for blocks of 4 KiB, which scripts/gen-seqlz-lengths.py turns "
        "into lib/seqlz/seqlz_lengths.h. Counted on 1 091 983 memory pages of a desktop and a phone, with "
        "seqlz's matcher."),
    (2, "The literal tables by k-means over the 963 723 pages with more than 64 literals."),
    (1, "token, ll and ml: how often each symbol occurred, by number."),
    (2, "lit: the pages of a literal table, then how often each byte occurred as a literal on them."),
    (3, "own: how often each symbol occurred in the pages' own literal tables at level 3."),
]


def visual(s):
    col = 0
    for ch in s:
        col = (col // 8 + 1) * 8 if ch == "\t" else col + 1
    return col


def comment_lines(comment):
    lines = comment[2:-2].split("\n")
    out = []
    for i, line in enumerate(lines):
        t = line.strip(" \t") if i else line.strip(" ")
        if i and t.startswith("*"):
            t = t[1:]
        out.append(t[1:] if t.startswith(" ") else t)
    while out and not out[0].strip():
        out.pop(0)
    while out and not out[-1].strip():
        out.pop()
    return [t.rstrip() for t in out]


def structured(t):
    # kernel-doc's @argument lines and Return: stay lines of their own
    return t[:1] == " " or "  " in t.strip() or t.startswith(("- ", "@", "Return:", "Context:"))


def paragraphs(lines):
    out, cur = [], None
    for t in lines:
        if not t:
            out.append(["blank", ""])
            cur = None
        elif t.startswith("- ") and "  " not in t[2:]:
            cur = ["item", t[2:]]
            out.append(cur)
        elif cur and cur[0] == "item" and t.startswith("  ") and "  " not in t.strip():
            cur[1] += " " + t.strip()
        elif structured(t):
            out.append(["keep", t])
            cur = None
        elif cur and cur[0] == "para":
            cur[1] += " " + t
        else:
            cur = ["para", t]
            out.append(cur)
    return out


# a short formula, e.g. "ml - 4 = 0", stays on one line, and so does a size, e.g. "4 KiB"
FORMULA = re.compile(r"\b\w+(?: [-+*/=<>]=? \w+)+|\b\d+ KiB\b")


def wrap(text, width):
    text = FORMULA.sub(lambda m: m.group(0).replace(" ", "\0"), text)
    return [w.replace("\0", " ") for w in textwrap.wrap(text, width, break_long_words=False, break_on_hyphens=False)]


def render(indent, paras, kerneldoc):
    room = WIDTH - visual(indent) - 3
    flat = [p for p in paras if p[0] != "blank"]
    if not kerneldoc and len(flat) == 1 and flat[0][0] == "para" and visual(indent) + len(flat[0][1]) + 6 <= WIDTH:
        return indent + "/* " + flat[0][1] + " */"
    out = [indent + ("/**" if kerneldoc else "/*")]
    for kind, text in paras:
        if kind == "blank":
            out.append(indent + " *")
        elif kind == "keep":
            out.append(indent + " * " + text)
        elif kind == "item":
            for k, w in enumerate(wrap(text, room - 2)):
                out.append(indent + " * " + ("- " if k == 0 else "  ") + w)
        else:
            out += [indent + " * " + w for w in wrap(text, room)]
    out.append(indent + " */")
    return "\n".join(out)


# how often each of REWRITES matched, over all files: one that matches nothing is stale, see main()
rewrites_used = [0] * len(REWRITES)


def fix_comments(text):
    """the rewrites inside comments; a comment that changed is wrapped again"""

    def one(m):
        indent, comment = m.group(1), m.group(2)
        kerneldoc = comment.startswith("/**")
        lines = comment_lines(comment[1:] if kerneldoc else comment)
        paras = paragraphs(lines)
        changed = False
        for p in paras:
            if p[0] in ("para", "item", "keep"):
                t = p[1]
                for k, (a, b) in enumerate(REWRITES):
                    rewrites_used[k] += t.count(a)
                    t = t.replace(a, b)
                t = HEADING.sub("", t)
                if t != p[1]:
                    p[1], changed = t, True
        if not changed:
            return m.group(0)
        # paragraphs that are empty now go, and with them the blank lines around them
        paras = [p for p in paras if p[0] == "blank" or p[1].strip()]
        tidy = []
        for p in paras:
            if p[0] == "blank" and (not tidy or tidy[-1][0] == "blank"):
                continue
            tidy.append(p)
        while tidy and tidy[-1][0] == "blank":
            tidy.pop()
        return render(indent, tidy, kerneldoc)

    return re.sub(r"(?m)^([ \t]*)(/\*.*?\*/)", one, text, flags=re.S)


def cut(text, pattern):
    """the one match of the regular expression pattern, across lines, removed"""
    found = re.findall(pattern, text, re.S)
    assert len(found) == 1, (pattern, len(found))
    return re.sub(pattern, "", text, flags=re.S)


def must(text, a, b, count=1):
    assert text.count(a) == count, (a, text.count(a))
    return text.replace(a, b)


def signature(head, params, end):
    """a function's head, e.g. "static int __init name(", and its parameters, wrapped as the kernel
    wraps them: at most WIDTH columns, the next lines under the first parameter"""
    params = [x.strip() for x in " ".join(params.split()).split(",")]
    col = visual(head)
    indent = "\t" * (col // 8) + " " * (col % 8)
    lines, cur = [], head
    for k, prm in enumerate(params):
        piece = prm + ("," if k + 1 < len(params) else ")" + end)
        if cur not in (head, indent) and visual(cur + " " + piece) > WIDTH:
            lines.append(cur.rstrip())
            cur = indent
        cur += piece if cur in (head, indent) else " " + piece
    lines.append(cur)
    return "\n".join(lines)


def make_static(text, name):
    """the definition of name static, its parameters wrapped again"""
    m = re.search(r"^((?:const )?(?:unsigned )?\w+ \**)" + name + r"\(([^)]*)\)\n\{", text, re.M)
    assert m, name
    head = "static " + m.group(1) + name + "("
    return text[:m.start()] + signature(head, m.group(2), "\n{") + text[m.end():]


def put_doc(text, name, doc):
    """doc above the definition of name"""
    m = re.search(r"^static [^\n]*\b" + name + r"\(", text, re.M)
    assert m, name
    return text[:m.start()] + doc + text[m.start():]


def resolve_levels(text, blank_lines=1):
    """the #if SEQLZ_LEVELS >= n parts kept for a copy of LEVELS levels and the others gone, with their #if,
    #else and #endif; also the default and the range check of SEQLZ_LEVELS in src/linux/seqlz.h, which the
    copy does not need; other #if, #ifdef and #ifndef as they are, also nested; SEQLZ_LEVELS itself the
    number; at most blank_lines blank lines in a row"""
    out, stack = [], []  # per open #if: whether it is one of SEQLZ_LEVELS, and whether its part is kept
    comment = r"(?:\s*/\*.*\*/)?"
    for line in text.split("\n"):
        m = re.fullmatch(r"#if SEQLZ_LEVELS >= ([1-9])" + comment, line)
        if m:
            stack.append((True, LEVELS >= int(m.group(1))))
            continue
        if line in ("#ifndef SEQLZ_LEVELS", "#if SEQLZ_LEVELS < 1 || SEQLZ_LEVELS > 3"):
            stack.append((True, False))
            continue
        if re.match(r"#if", line):
            stack.append((False, True))
        elif re.fullmatch("#else" + comment, line) and stack[-1][0]:
            stack[-1] = (True, not stack[-1][1])
            continue
        elif re.match(r"#endif\b", line):
            if stack.pop()[0]:
                continue
        assert not (line.startswith("#elif") and stack and stack[-1][0]), "#elif after #if SEQLZ_LEVELS"
        if all(keep for _, keep in stack):
            out.append(line)
    assert not stack, "#if without #endif"
    # a condition on SEQLZ_LEVELS that the patterns above did not take, e.g. #if SEQLZ_LEVELS > 1
    left = [line for line in out if re.match(r"#\s*(if|elif)", line) and "SEQLZ_LEVELS" in line]
    assert not left, left
    # a part that went can leave the blank lines of both sides
    return re.sub(r"\n{%d,}" % (blank_lines + 2), "\n" * (blank_lines + 1), "\n".join(out)).replace(
        "SEQLZ_LEVELS", str(LEVELS))


def read_src(path):
    """a file of src/ or tools/gen-tables/ with its levels resolved"""
    return resolve_levels(path.read_text())


def port_interface():
    """include/linux/seqlz.h: src/linux/seqlz.h"""
    return read_src(SRC / "linux" / "seqlz.h")


def port_format():
    """lib/seqlz/seqlz_format.h: the format's numbers; with seqlz_tables.h it builds for the host too, for
    gen_seqlz_tables, so only headers that tools/include has"""
    t = read_src(SRC / "seqlz_format.h")
    # for SEQLZ_LEVELS only, which the copy has resolved; tools/include does not have it
    t = must(t, "#include <linux/seqlz.h>\n", "")
    return fix_comments(t)


def port_tables_h():
    """lib/seqlz/seqlz_tables.h: the tables' layout, and the tables themselves, generated"""
    return fix_comments(read_src(SRC / "seqlz_tables.h"))


def port_internal():
    """lib/seqlz/seqlz_internal.h: what the codec's files share"""
    t = read_src(SRC / "seqlz_internal.h")
    # the cast is for C++, which src/ is compiled as too
    t = must(t, "\tconst u8 *q = (const u8 *)p; /* a cast for the C++ of the harness */\n", "\tconst u8 *q = p;\n")
    return fix_comments(t)


def port_c(name):
    """lib/seqlz/seqlz_<name>.c from src/"""
    return read_src(SRC / f"seqlz_{name}.c")


def header_body(name, into):
    """src/<name> without its head and its include guard, what follows its last include, for the file into;
    fails if the header includes a kernel header that into does not"""
    h = read_src(SRC / name)
    missing = set(re.findall(r"^#include <.*>$", h, re.M)) - set(re.findall(r"^#include <.*>$", into, re.M))
    assert not missing, (name, missing)
    last = list(re.finditer(r"^#include .*\n", h, re.M))[-1]
    return h[last.end():h.rindex("#endif")].strip("\n")


def port_compress():
    t = port_c("compress")
    # the encoder of seqlz_encoder.h and the matcher of seqlz_match.h in place, right before the
    # functions that call them: the headers are there for seqlz_find() and seqlz_encode() of
    # seqlz_harness.c, which only the harness uses
    t = must(t, '#include "seqlz.h"\n#include "seqlz_encoder.h"\n#include "seqlz_match.h"\n',
             '#include "seqlz_internal.h"\n')
    t = must(t, "static unsigned int compress_block(",
             "/* ---- encoder ---- */\n\n" + header_body("seqlz_encoder.h", t) + "\n\n"
             "/* ---- the matcher ---- */\n\n" + header_body("seqlz_match.h", t) + "\n\n"
             "static unsigned int compress_block(")
    # static: the interface's seqlz_compress() below is its one caller, checks the level, and has the
    # kernel-doc, in include/linux/seqlz.h
    t = make_static(t, "seqlz_compress_block")
    t = put_doc(t, "seqlz_compress_block", "/* one block, for the interface below, which checked the level */\n")
    t = must(t, "\tif (level < 1 || level > SEQLZ_LEVEL_MAX)\n\t\treturn 0;\n", "")
    return fix_comments(t)


def port_gen():
    """lib/seqlz/gen_seqlz_tables.c: src/seqlz_codes.c as a program for the build host, which writes the
    codes and decode tables as C, with the program of tools/gen-tables/gen_seqlz_tables.c"""
    t = read_src(SRC / "seqlz_codes.c")
    t = must(t, "/*\n * The codes and decode tables, built from the code lengths:\n * seqlz_tables_build(). A program "
                "for the build host prints them as C, see\n * tools/gen-tables/, and every build of seqlz compiles "
                'that.\n */\n#include <linux/errno.h>\n#include <linux/string.h>\n\n#include "seqlz.h"\n',
             "/*\n * gen_seqlz_tables: seqlz's codes and decode tables, built from the code\n"
             " * lengths of seqlz_lengths.h and printed as lib/seqlz/seqlz_tables.c. A program\n"
             " * for the build host, run when the kernel is built.\n */\n"
             "#include <errno.h>\n#include <stdio.h>\n#include <string.h>\n\n"
             '#include "seqlz_tables.h"\n#include "seqlz_lengths.h"\n')
    # its one caller is main(), below
    t = make_static(t, "seqlz_tables_build")
    gen = read_src(REPO / "tools" / "gen-tables" / "gen_seqlz_tables.c")
    t = t.rstrip("\n") + "\n\n" + gen[gen.index("/* ---- the tables as C"):]
    # the KUnit test, a module of its own, checks the codes in the tables
    t = must(t, '"#include \\"seqlz_tables.h\\"\\n\\n"',
             '"#include <kunit/visibility.h>\\n"\n\t       "#include <linux/export.h>\\n\\n"\n\t       "#include \\"seqlz_tables.h\\"\\n\\n"')
    t = must(t, '\tprintf("};\\n");\n\treturn 0;', '\tprintf("};\\nEXPORT_SYMBOL_IF_KUNIT(seqlz_tables);\\n");\n\treturn 0;')
    return fix_comments(t)


# lib/seqlz/Makefile: the module, and its tables, which gen_seqlz_tables, a program for the build host,
# writes from the code lengths, as lib/crc's gen_crc32table and lib/raid's mktables do; without the line
# for the KUnit test
MAKEFILE = """# SPDX-License-Identifier: GPL-2.0-only OR MIT
# -O3, as lib/lz4 builds with: with -O2 seqlz compresses slower, on x86-64
# and arm64. Unlike lib/lz4, a kernel built for size keeps -Os.
ccflags-$(CONFIG_CC_OPTIMIZE_FOR_PERFORMANCE) += -O3

obj-$(CONFIG_SEQLZ) += seqlz.o
@OBJECTS@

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


def port_makefile():
    """lib/seqlz/Makefile; level 1 has no coded literals, whose files would be empty"""
    objects = "seqlz-y := seqlz_compress.o seqlz_decompress.o seqlz_tables.o"
    if LEVELS >= 2:
        objects = ("seqlz-y := seqlz_compress.o seqlz_compress_literals.o seqlz_decompress.o \\\n"
                   "\t   seqlz_decompress_literals.o seqlz_tables.o")
    return must(MAKEFILE, "@OBJECTS@", objects)


def port_lengths_script():
    """scripts/gen-seqlz-lengths.py without what only the repository's userspace build uses"""
    t = (HERE / "gen-seqlz-lengths.py").read_text()
    t = cut(t, r"#\n# --extern writes the tables .*? port\.py resolves them\.\n")
    t = resolve_levels(t, blank_lines=2)
    # the kernel's copy of the tables has no #if for a level, the script gives those it has
    t = cut(t, r"def at_level\(n, text\):\n.*?\n\n\n")
    t = re.sub(r"at_level\([23], (\w+\(tables, storage\))\)", r"\1", t)
    t = must(t, " [--extern]", "", 2)
    t = must(t, '    if args[:1] == ["--extern"]:\n        storage = ""\n        args.pop(0)\n', "")
    t = must(t, '    storage = "static "\n', "")
    # the calls, not the functions
    return re.sub(r"(?<!def )\b(\w+_initializer)\(tables, storage\)", r'\1(tables, "static ")', t)


def port_counts():
    """bench/seqlz_counts.txt with the comment of the kernel's copy, at most 80 columns and the tables of
    the copy's levels"""
    words = [w for line in (REPO / "bench" / "seqlz_counts.txt").read_text().split("\n")
             if not line.startswith("#") for w in line.split()]
    if LEVELS < 3:
        words = words[:words.index("own" if LEVELS == 2 else "lit")]
    out, line = [], ""
    for w in words:
        if w in ("token", "ll", "ml", "lit", "own") and line:
            out.append(line)
            line = ""
        if line and len(line) + 1 + len(w) > WIDTH:
            out.append(line)
            line = ""
        line = f"{line} {w}" if line else w
    out.append(line)
    head = wrap(" ".join(text for level, text in COUNTS_HEAD if level <= LEVELS), WIDTH - 2)
    return "\n".join(["# SPDX-License-Identifier: GPL-2.0-only OR MIT", *(f"# {t}" for t in head), *out]) + "\n"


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
    """the library's own files, all that depends on LEVELS, but for the code lengths, see write()"""
    out = {
        "include/linux/seqlz.h": port_interface(),
        "lib/seqlz/seqlz_format.h": port_format(),
        "lib/seqlz/seqlz_tables.h": port_tables_h(),
        "lib/seqlz/seqlz_internal.h": port_internal(),
        "lib/seqlz/seqlz_compress.c": port_compress(),
        "lib/seqlz/seqlz_decompress.c": fix_comments(port_c("decompress")),
        "lib/seqlz/gen_seqlz_tables.c": port_gen(),
        "lib/seqlz/seqlz_counts.txt": port_counts(),
        "lib/seqlz/Makefile": port_makefile(),
        # what the build generates, as lib/crc/.gitignore
        "lib/seqlz/.gitignore": "# SPDX-License-Identifier: GPL-2.0-only\n/gen_seqlz_tables\n/seqlz_tables.c\n",
        "scripts/gen-seqlz-lengths.py": port_lengths_script(),
    }
    if LEVELS >= 2:
        out["lib/seqlz/seqlz_compress_literals.c"] = fix_comments(port_c("compress_literals"))
        out["lib/seqlz/seqlz_decompress_literals.c"] = fix_comments(port_c("decompress_literals"))
    return out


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
    stale = [a for (a, _), n in zip(REWRITES, rewrites_used) if n == 0]
    if stale:
        sys.exit("REWRITES that match no comment any more:\n" + "\n".join(stale))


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
    global LEVELS
    args = argparse.ArgumentParser(usage=__doc__, add_help=False)
    args.add_argument("--levels", type=int, choices=(1, 2, 3))
    args.add_argument("tree", type=pathlib.Path)
    opt = args.parse_args()
    tree = opt.tree
    if opt.levels:
        LEVELS = opt.levels
        out = library()
        check_references(out)
        print("\n".join(write(tree, out)))
        return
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
              "\t  pages only and has three levels, see\n"
              "\t  Documentation/admin-guide/blockdev/zram.rst.\n\n")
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
