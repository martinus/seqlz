#!/usr/bin/env python3
"""Makes seqlz_tables.h from tables/*.bin, checked against the SHA-256 in seqlz.rst."""
import hashlib
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent
TABLES = (  # name, number of codes, symbols per code, longest code
    ("TOK", 1, 3073, 11),
    ("VAL", 1, 26, 8),
    ("LIT", 8, 256, 10),
)


def main():
    rst = (ROOT / "seqlz.rst").read_text(encoding="utf-8")
    out = [
        "/* Made by gen_tables.py from tables/. Do not edit. */",
        "#ifndef SEQLZ_TABLES_H",
        "#define SEQLZ_TABLES_H",
    ]
    for name, codes, symbols, longest in TABLES:
        data = (ROOT / "tables" / f"{name}.bin").read_bytes()
        want = re.search(rf"\* - ``{name}``\s+- ``([0-9a-f]{{64}})``", rst)
        if not want:
            sys.exit(f"{name}: no SHA-256 in seqlz.rst")
        if hashlib.sha256(data).hexdigest() != want.group(1):
            sys.exit(f"{name}: SHA-256 differs from seqlz.rst")
        if len(data) != codes * symbols:
            sys.exit(f"{name}: wrong size {len(data)}")
        for k in range(codes):
            lengths = data[k * symbols:(k + 1) * symbols]
            if max(lengths) > longest:
                sys.exit(f"{name}[{k}]: code too long")
            if sum(1 << (longest - l) for l in lengths if l) != 1 << longest:
                sys.exit(f"{name}[{k}]: not a complete code")
        out.append("")
        out.append(f"#define {name}_SYMBOLS {symbols}")
        out.append(f"#define {name}_BITS {longest}")
        out.append(f"static const unsigned char {name.lower()}_lengths[{len(data)}] = {{")
        for i in range(0, len(data), 16):
            out.append("    " + " ".join(f"{b}," for b in data[i:i + 16]))
        out.append("};")
    out += ["", "#endif", ""]
    (ROOT / "seqlz_tables.h").write_text("\n".join(out), encoding="ascii")


if __name__ == "__main__":
    main()
