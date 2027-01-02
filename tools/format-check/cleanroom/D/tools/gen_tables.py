#!/usr/bin/env python3
"""Checks tables/*.bin against the SHA-256 in format.md and writes the C tables.

usage: gen_tables.py format.md tables/ decode_tables.h lengths.h

decode_tables.h: for the decoder, each table indexed by the next `longest code` bits of the stream,
                 entry = symbol << 4 | code length.
lengths.h:       the plain code lengths, for the tests, which build the codes on their own.
"""
import hashlib
import pathlib
import re
import sys

# name: (symbols per table, longest code, number of tables), from format.md "The tables"
TABLES = {"TOK": (3073, 11, 1), "VAL": (26, 8, 1), "LIT": (256, 10, 8)}


def decode_table(lengths, bits):
    """Canonical codes: shorter first, same length by symbol number. Entries are then in code order."""
    assert max(lengths) == bits
    table = []
    for length in range(1, bits + 1):
        for symbol, l in enumerate(lengths):
            if l == length:
                table += [symbol << 4 | length] * (1 << (bits - length))
    assert len(table) == 1 << bits, "table is not complete"
    return table


def c_array(ctype, name, dims, values):
    lines = [", ".join(map(str, values[i:i + 16])) for i in range(0, len(values), 16)]
    return f"static const {ctype} {name}{dims} = {{\n" + ",\n".join(lines) + "\n};\n"


def main():
    spec, tables, decode_h, lengths_h = map(pathlib.Path, sys.argv[1:])
    hashes = dict(re.findall(r"^\| `(\w+)` \| `([0-9a-f]{64})` \|$", spec.read_text(), re.M))
    assert hashes.keys() == TABLES.keys(), hashes
    note = "/* Made by tools/gen_tables.py from tables/, do not edit. */\n#include <stdint.h>\n"
    decode, plain = note, note
    for name, (symbols, bits, number) in TABLES.items():
        data = (tables / f"{name}.bin").read_bytes()
        if hashlib.sha256(data).hexdigest() != hashes[name]:
            sys.exit(f"{name}: SHA-256 differs from format.md")
        assert len(data) == symbols * number
        entries = []
        for k in range(number):
            entries += decode_table(data[k * symbols:(k + 1) * symbols], bits)
        decode += f"#define {name}_BITS {bits}\n"
        decode += c_array("uint16_t", f"{name}_DEC", f"[{number} << {bits}]", entries)
        plain += c_array("uint8_t", f"{name}_LEN", f"[{len(data)}]", list(data))
    decode_h.write_text(decode)
    lengths_h.write_text(plain)
    print("tables: SHA-256 match format.md, all complete")


main()
