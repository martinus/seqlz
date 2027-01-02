#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""measure_claims.py [--pages N] <compress> <pages>...: step 10 of docs/format-check.md, the numbers of
docs/format.md's *Why:* sentences that only pages can give. The first N pages (default 2000) of each
file are compressed by <compress>, a build of tools/seqlz-compress/compress.c, and
parsed as tools/seqlz-ref/seqlz_ref.py parses them, the bits of each field counted. Prints counts only,
never page contents: pages from memory hold keys and passwords, so this runs locally, not in CI."""

import argparse
import collections
import multiprocessing
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO / "tools" / "seqlz-ref"))

import seqlz_ref
from seqlz_ref import OFFSET_SCALE, Bits, P, offset_bits

TABLES = seqlz_ref.load_tables()
OFFSET_BITS = offset_bits(P)
TOK_LENGTHS = seqlz_ref.load_lengths()["TOK"]


def shortest_class(off, last):
    """class 0 for the last offset, else the class with the fewest offset bits that holds off"""
    if off == last:
        return 0
    holds = [k for k in range(1, 6) if off % OFFSET_SCALE[k] == 0 and off // OFFSET_SCALE[k] < 1 << OFFSET_BITS[k]]
    return min(holds, key=lambda k: OFFSET_BITS[k])


def count(block):
    """one valid block's counts"""
    tok_codes, val_codes, lit_codes = TABLES
    c = collections.Counter(blocks=1)
    size = 1 << P
    h = block[0] | block[1] << 8
    n, e = h & 0x7FFF, 0
    if h & 0x8000:
        t = block[2]
        w, codes, e = (((n + 7) // 8 * 10 + 7) // 8).bit_length(), lit_codes[t & 7], t >> 3
        sizes = int.from_bytes(block[3 : 3 + w], "little")
        s = [sizes >> (j * w) & ((1 << w) - 1) for j in range(8)]
        c["coded"] += 1
        c["bits_spare"] += w - max(s).bit_length()
        start = [3 + w]
        for j in range(8):
            start.append(start[-1] + s[j])
        lits, lit_bits = [0] * n, [0] * n
        for j in range(8):
            r = Bits(block, start[j])
            for k in range(j, n, 8):
                at = r.pos
                lits[k] = r.symbol(codes)
                lit_bits[k] = r.pos - at
        bits = Bits(block[start[8] :])
    else:
        lits, lit_bits = list(block[2 : 2 + n]), [8] * n
        bits = Bits(block[2 + n :])

    def value():
        sym = bits.symbol(val_codes)
        if sym < 16:
            return sym
        return (1 << (sym - 12)) + bits.read(sym - 12)

    out, used, last = bytearray(), 0, 1

    def copy(k):
        nonlocal used
        q = len(out)
        for i in range(k):
            b, x = lits[used + i], seqlz_ref.delta_dist(q, len(out), last) if e else 0
            if x:
                c["delta_literals"] += 1
                c["delta_zero"] += b == 0
                b ^= out[-x]
                c["delta_zero_without"] += b == 0
            out.append(b)
            c["literals"] += 1
            c["literal_bits"] += lit_bits[used + i]
        used += k

    while n - used != size - len(out):
        at = bits.pos
        t = bits.symbol(tok_codes)
        if t == 3072:
            t = bits.read(12)
            c["C85 wrong"] += TOK_LENGTHS[t] != 0
        ll, mlf, cl = t & 15, (t >> 4) & 31, t >> 9
        off = bits.read(OFFSET_BITS[cl]) * OFFSET_SCALE[cl] if cl else last
        match_bits = bits.pos - at
        if ll == 15:
            ll = 15 + value()
        copy(ll)
        at = bits.pos
        ml = mlf + 4 if mlf < 31 else 35 + value()
        match_bits += bits.pos - at
        c["C85 wrong"] += cl != shortest_class(off, last)
        last = off
        c["matches"] += 1
        c[f"class {cl}"] += 1
        if cl:
            c[f"offset {off}"] += 1
        if ml == 4:
            c["match_4"] += 1
            c["match_4_bits"] += match_bits
        for _ in range(ml):
            out.append(out[-off])
    copy(n - used)
    return c


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--pages", type=int, default=2000)
    ap.add_argument("compress")
    ap.add_argument("files", nargs="+")
    args = ap.parse_args()
    t = collections.Counter()
    with tempfile.TemporaryDirectory() as tmp, multiprocessing.get_context("fork").Pool() as pool:
        for k, f in enumerate(args.files):
            names = []
            with open(f, "rb") as pages:
                for i in range(args.pages):
                    page = pages.read(4096)
                    if len(page) < 4096:
                        break
                    names.append(f"{tmp}/{k}-{i}")
                    Path(names[-1]).write_bytes(page)
            for i in range(0, len(names), 500):
                subprocess.run([args.compress, *names[i : i + 500]], check=True, stdout=subprocess.DEVNULL)
            blocks = (Path(f"{name}.seqlz").read_bytes() for name in names)
            for c in pool.imap_unordered(count, blocks, chunksize=64):
                t.update(c)
            for name in names:
                Path(name).unlink()
                Path(name + ".seqlz").unlink()
    print(f"{t['blocks']} blocks, {t['coded']} with coded literals")
    print(f"  C20: w is {t['bits_spare'] / t['coded']:.2f} bits more on average than the largest stream needs")
    print(f"  C49: a match of 4 bytes {t['match_4_bits'] / t['match_4']:.1f} bits of token, offset and length, "
          f"a literal {t['literal_bits'] / t['literals']:.2f} bits")
    explicit = t["matches"] - t["class 0"]
    offsets = sorted(((v, int(key[7:])) for key, v in t.items() if key.startswith("offset ")), reverse=True)
    print(f"  C53: the repeat offset {t['class 0'] / t['matches']:.1%} of the matches; of the others "
          + ", ".join(f"{o} {v / explicit:.1%}" for v, o in offsets[:4]))
    print(f"  C72: {t['delta_zero'] / t['delta_literals']:.1%} of the literals as deltas are 0, "
          f"{t['delta_zero_without'] / t['delta_literals']:.1%} would be without")
    print(f"  C85: {t['C85 wrong']} of {t['matches']} tokens with a longer class than needed, or escaped with a code")


if __name__ == "__main__":
    main()
