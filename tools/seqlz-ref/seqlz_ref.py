#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""seqlz_ref.py <compressed block>...: a decoder written from docs/format.md alone, slow on purpose, to check
the spec against src/. Prints per file "invalid" or "valid <sha256 of the block>". The tables are read
from the file docs/format.md names, and checked against the SHA-256 docs/format.md gives for them."""

import argparse
import hashlib
import re
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent.parent
# docs/format.md "Block size": log2 of the block size, of blocks of 4 KiB here and 14 for 16 KiB, and the symbols of
# a length value
P = 12
LEN_SYMBOLS = 26


class Invalid(Exception):
    pass


def offset_bits(p):
    """ "Offsets": of each offset class the bits after its token, in a block of 2^p bytes"""
    return [0, 1, 8, p, 5, 8]


# and what these bits count
OFFSET_SCALE = [1, 2, 1, 1, 8, 8]


def numbers(text):
    """the numbers of C text, without its comments and its preprocessor lines"""
    text = re.sub(r"/\*.*?\*/|//[^\n]*|^#[^\n]*", "", text, flags=re.DOTALL | re.MULTILINE)
    return [int(x) for x in re.findall(r"\b\d+\b", text)]


def spec_hashes():
    """the SHA-256 of each table, from docs/format.md's table of tables"""
    return dict(re.findall(r"^\| `(\w+)` \| `([0-9a-f]{64})` \|", (REPO / "docs" / "format.md").read_text(), re.MULTILINE))


def parse_lengths(src):
    """{TOK, VAL, LIT: code lengths} from the text of a seqlz_lengths.h, LIT the 8 literal tables one after
    the other"""
    _, token, value, lit = re.split(r"\.(?:token|value|lit) = ", src)
    tables = {"TOK": numbers(token), "VAL": numbers(value), "LIT": numbers(lit)}
    assert [len(v) for v in tables.values()] == [3073, LEN_SYMBOLS, 8 * 256]
    return tables


def load_lengths():
    """parse_lengths() of src/seqlz_lengths.h, after checking the tables' SHA-256 against docs/format.md"""
    tables = parse_lengths((REPO / "src" / "seqlz_lengths.h").read_text())
    hashes = spec_hashes()
    for name, lengths in tables.items():
        if hashlib.sha256(bytes(lengths)).hexdigest() != hashes[name]:
            raise SystemExit(f"{name}: the table is not the one docs/format.md names")
    return tables


def load_tables():
    """canonical codes of TOK, VAL and the 8 literal tables, after checking the lengths' SHA-256"""
    tables = load_lengths()
    lit = tables["LIT"]
    return (
        canonical(tables["TOK"], 11),
        canonical(tables["VAL"], 8),
        [canonical(lit[256 * k : 256 * (k + 1)], 10) for k in range(8)],
    )


def canonical(lengths, max_bits):
    """{(length, code): symbol}, docs/format.md's "Prefix codes"; complete codes only"""
    assert max(lengths) <= max_bits
    assert sum(2.0**-n for n in lengths if n) == 1.0
    count = [0] * (max_bits + 1)
    for n in lengths:
        if n:
            count[n] += 1
    first, code = [0] * (max_bits + 1), 0
    for n in range(1, max_bits + 1):
        code = (code + count[n - 1]) << 1
        first[n] = code
    codes = {}
    for s, n in enumerate(lengths):
        if n:
            codes[(n, first[n])] = s
            first[n] += 1
    return codes


class Bits:
    """the bits of data from byte start on, 0 past its end, most significant bit first in each byte"""

    def __init__(self, data, start=0):
        self.data, self.pos = data, 8 * start

    def bit(self):
        i = self.pos
        self.pos += 1
        if i >= 8 * len(self.data):
            return 0
        return (self.data[i // 8] >> (7 - i % 8)) & 1

    def read(self, n):
        v = 0
        for _ in range(n):
            v = v << 1 | self.bit()
        return v

    def ends_here(self, end):
        """"The end of a block": fewer than 8 bits left before bit end, and they are 0"""
        return 0 <= end - self.pos < 8 and self.read(end - self.pos) == 0

    def symbol(self, codes):
        code, length = 0, 0
        while (length, code) not in codes:
            code, length = code << 1 | self.bit(), length + 1
        return codes[(length, code)]


def delta_dist(q, p, last):
    """how far before byte p the byte is that its literal's delta is to, in a sequence that starts at byte q,
    or 0 for a literal as it is"""
    if q < 8 and p < q + 16:
        return 0
    return last if last % 8 == 0 else 8


def decode(block, tables, p=P):
    """the block of 1 << p bytes that block holds"""
    tok_codes, val_codes, lit_codes = tables
    size = 1 << p
    if len(block) < 2:
        raise Invalid
    h = block[0] | block[1] << 8
    n = h & 0x7FFF
    e = 0
    if h & 0x8000:
        if len(block) < 17 or block[2] > 15 or n > size:
            raise Invalid
        codes, e = lit_codes[block[2] & 7], block[2] >> 3
        w = (((n + 7) // 8 * 10 + 7) // 8).bit_length()
        sizes = int.from_bytes(block[3 : 3 + w], "little")
        start = [3 + w]
        for j in range(8):
            start.append(start[-1] + (sizes >> (j * w) & ((1 << w) - 1)))
        if start[8] > len(block):
            raise Invalid
        lits = [0] * n
        for j in range(8):
            r = Bits(block, start[j])
            for k in range(j, n, 8):
                lits[k] = r.symbol(codes)
            if not r.ends_here(8 * start[j + 1]):
                raise Invalid
        bits = Bits(block[start[8] :])
    else:
        if 2 + n > len(block):
            raise Invalid
        lits = list(block[2 : 2 + n])
        bits = Bits(block[2 + n :])

    def value():
        sym = bits.symbol(val_codes)
        if sym < 16:
            return sym
        b = sym - 12
        return (1 << b) + bits.read(b)

    out, used, last, off_bits = bytearray(), 0, 1, offset_bits(p)

    def copy(k):
        """the next k literals to out, deltas undone as "Literals as deltas" says"""
        nonlocal used
        q = len(out)
        for i in range(k):
            b, x = lits[used + i], delta_dist(q, len(out), last) if e else 0
            out.append(b ^ out[-x] if x else b)
        used += k

    while n - used != size - len(out):
        t = bits.symbol(tok_codes)
        if t == 3072:
            t = bits.read(12)
            if t >= 3072:
                raise Invalid
        ll, mlf, c = t & 15, (t >> 4) & 31, t >> 9
        raw = bits.read(off_bits[c])
        off = last if c == 0 else raw * OFFSET_SCALE[c]
        if ll == 15:
            ll = 15 + value()
        if ll > n - used or ll > size - len(out):
            raise Invalid
        copy(ll)
        ml = mlf + 4
        if mlf == 31:
            ml = 35 + value()
        last = off
        if off == 0 or off > len(out) or ml > size - len(out):
            raise Invalid
        for _ in range(ml):
            out.append(out[-off])
    copy(n - used)
    if not bits.ends_here(8 * len(bits.data)):
        raise Invalid
    return bytes(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("files", nargs="+")
    ap.add_argument("--block-bits", type=int, choices=(12, 14), default=P, help="12 for blocks of 4 KiB, 14 for 16 KiB")
    args = ap.parse_args()
    tables = load_tables()
    for f in args.files:
        try:
            print(f"{f} valid {hashlib.sha256(decode(Path(f).read_bytes(), tables, args.block_bits)).hexdigest()}")
        except Invalid:
            print(f"{f} invalid")


if __name__ == "__main__":
    main()
