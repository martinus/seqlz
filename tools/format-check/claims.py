#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""claims.py: step 10 of docs/format-check.md, the claims of the clean-room agent I's list,
tools/format-check/cleanroom/I/CLAIMS.md, checked against the tables, docs/format.md and
bench/seqlz_counts.txt. Prints one line per claim: "holds" where this program checks it, "argued" where
a sentence of reasoning or another step settles it, "measured" with the number and where it comes from
(tools/format-check/measure_claims.py on pages, which CI does not have, or explored-designs.md), "open"
with what it would need. The list is of the format of 2nd November 2026: claims whose sentence is gone from
format.md are not here, and N1 on are of sentences that came later. Exits 1 if a claim it checks does not
hold."""

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO / "tools" / "seqlz-ref"))

import seqlz_ref

P = 12  # the blocks of 4 KiB that src/ writes
BLOCK = 1 << P
T = seqlz_ref.load_lengths()  # also checks their SHA-256 against format.md, C26
TABLES = seqlz_ref.load_tables()
SPEC = (REPO / "docs" / "format.md").read_text()
LIT = [T["LIT"][256 * k : 256 * (k + 1)] for k in range(8)]
results = []


def claim(cid, ok, detail):
    """ok: True, False, or "argued" / "measured" / "open" """
    results.append((cid, ok, detail))


def complete(lengths):
    """the Kraft sum of a table's codes is exactly 1"""
    m = max(lengths)
    return sum(1 << (m - n) for n in lengths if n) == 1 << m


def code_of(lengths, sym):
    """a symbol's canonical code as a bit string, format.md's "Prefix codes" """
    codes = seqlz_ref.canonical(lengths, max(lengths))
    for (n, c), s in codes.items():
        if s == sym:
            return format(c, f"0{n}b")
    return None


def first_symbol_of_zeros(lengths):
    """the symbol whose code is all zeros: the first one of the shortest length"""
    shortest = min(n for n in lengths if n)
    return lengths.index(shortest), shortest


def example_bytes(p):
    """format.md's example for blocks of 2^p bytes, ab to the end, as today's tables code it: 2 raw literals, the
    token 1010 (ll 2, mlf 31, class 1) as it is or escaped, the offset bit 1, and the match length"""
    bits = code_of(T["TOK"], 1010) if T["TOK"][1010] else code_of(T["TOK"], 3072) + format(1010, "012b")
    v = (1 << p) - 2 - 35
    b = v.bit_length() - 1
    bits += "1" + code_of(T["VAL"], 12 + b) + format(v - (1 << b), f"0{b}b")
    bits += "0" * (-len(bits) % 8)
    return b"\x02\x00ab" + int(bits, 2).to_bytes(len(bits) // 8, "big")


claim("C1", len(T["LIT"]) == 8 * 256, "LIT holds 8 tables of 256 lengths")
claim("C3", BLOCK == 4096, "2^12 = 4096")
claim("C4", len(T["VAL"]) == 26 == 12 + 14, "VAL has 26 symbols, 12 + P for blocks of 16 KiB")
claim("C5", (0x8000 >> 8) == 1 << 7, "bit 15 of a little endian u16 is bit 7 of byte 1")
claim("C6", (1 << 15) - 1 == 32767, "2^15 - 1")
claim("C7", "argued", "the offsets add up the sizes of the rows before them")
claim("C8", all(8 * w // 8 == w for w in range(1, 13)), "8 sizes of w bits are w bytes")
claim("C10", max(max(t) for t in LIT) <= 10 and BLOCK // 8 * 10 // 8 == BLOCK * 10 // 64 == 640,
      "every literal table's codes at most 10 bits; 512 literals of 10 bits are 640 bytes")
claim("C14", "argued", "start[0] is the formula with an empty sum")
claim("C15", "measured", "one stream 11 901 decode cycles per page, four 8146 (explored-designs.md, seqlz-hc-lit); four "
      "7627 against eight's 7418 on the PC (explored-designs.md, 4 literal streams instead of 8)")
claim("C17", all(complete(t) for t in LIT), "each 256 lengths of LIT are a complete code")
claim("C18", "argued", "0 | 11 | 10 is A C B with the codes 0, 10, 11")
claim("C19", code_of([1, 2, 2], 0) == "0" and code_of([1, 2, 2], 1) == "10" and code_of([1, 2, 2], 2) == "11",
      "the lengths 1, 2, 2 give the codes 0, 10, 11")
claim("C20", all(complete(T[n]) for n in ("TOK", "VAL")) and all(complete(t) for t in LIT),
      "TOK, VAL and the 8 literal tables are complete")
claim("C21", "argued", "a complete prefix code of 2 or more codes: every long enough bit string starts with one")
claim("C22", "argued", "no field of the layout names a set of tables")
claim("C23", len(T["TOK"]) == 3073 and max(T["TOK"]) == 11, "TOK: 3073 symbols, longest code 11 bits")
claim("C24", (len(T["VAL"]), max(T["VAL"]), max(max(t) for t in LIT)) == (26, 8, 10),
      "VAL 26/8, literal tables 256/10; tools/seqlz-ref/check.sh holds the column too")
claim("C25", "argued", "tools/seqlz-ref/check.sh holds both copies of the table against the tables")
claim("C26", True, "load_lengths() checked every table's SHA-256 against format.md")

counts = (REPO / "bench" / "seqlz_counts.txt").read_text()
pages = int(re.search(r"(\d+) pages, \d+ of them with more than", counts).group(1))
lit_pages = [int(line.split()[2]) for line in counts.splitlines() if line.startswith("lit ")]


def spaced(v):
    """a number as format.md writes it, 1 091 983"""
    return f"{v:,}".replace(",", " ")


# every mention in format.md, the kernel's copy and this file's, of the pages and of the fewest per table
said_pages = re.findall(r"(\d{1,3}(?: \d{3})+) (?:memory )?pages(?: of a desktop|: three)", " ".join(SPEC.split()))
said_fewest = re.findall(r"over (\d{1,3}(?: \d{3})*) pages or more", SPEC)
claim("C27", len(said_pages) == 2 and set(said_pages) == {spaced(pages)}
      and set(said_fewest) == {spaced(min(lit_pages))},
      f"bench/seqlz_counts.txt: {pages} pages, the literal tables' fewest {min(lit_pages)}, as format.md says "
      f"{len(said_pages)} and {len(said_fewest)} times")
claim("C28", "argued", "tools/seqlz-ref/check.sh and the test seqlz_train hold the tables against the counts")
claim("C29", "argued", "B and the literal streams are both read with bit 7 - (i mod 8) first")
claim("C30", "measured", "the ranges follow from MSB first; 42.5 instead of 55.3 lines of the token table per "
      "page (explored-designs.md, Prefetching the tables)")
claim("C31", "argued", "the sentence says what the end check is for, not that it finds all damage: steps 4 and 7"
      " decode damaged blocks, some of which are valid")
claim("C32", "argued", "seqlz_decompress() reads ahead, seqlz_ref.c bit by bit; steps 4 and 7 find no difference")
claim("C33", (1 << 11) + (1 << 11) - 1 == BLOCK - 1, "symbol 23: 2^11 + 2^11 - 1 = 4095, the last one of a 4 KiB block")
claim("C34", [(1 << (s - 12), (1 << (s - 11)) - 1) for s in (16, 17, 24, 25)]
      == [(16, 31), (32, 63), (4096, 8191), (8192, 16383)],
      "symbols 16, 17, 24, 25 are [16, 32), [32, 64), [4096, 8192), [8192, 16384)")
claim("C35", (100).bit_length() - 1 == 6 and 6 + 12 == 18 and 100 - 64 == 36, "100: b = 6, symbol 18, read(6) = 36")
claim("C36", BLOCK - 4 - 15 == BLOCK - 19 < BLOCK and BLOCK - 1 - 35 < BLOCK,
      "the largest ll value, BLOCK - 19 = 4077, and ml value, 4060, are below 2^P")
claim("C37", all(t & 15 <= 15 and (t >> 4) & 31 <= 31 and t >> 9 <= 5 for t in range(3072)),
      "every token below 3072 has a class 0 to 5")
claim("C38", 16 * 32 * 6 == 3072, "16 * 32 * 6")
claim("C39", (1 << 12) >= 3072, "12 bits hold 3072 tokens, 3072 to 4095 are invalid")
with_code = sum(1 for n in T["TOK"][:3072] if n)
claim("C40", with_code <= 1 << 11 and with_code < 3072,
      f"{with_code} tokens have a code, at most 2048 can; that most are rare is the counts'")
claim("C41", "measured", "matches of 3 at the last offset: about 10 bits each, 1.5% of the page, 8% more "
      "sequences (explored-designs.md, Ratio from the parse and the tables on phone pages); a 4-byte match takes 10.1 "
      "bits, 3 literals 19.7, so it is not the bits; measure_claims.py, 20 000 pages of the 10 samples")
claim("C42", (2 * 1, 255, BLOCK - 1, 31 * 8, 255 * 8) == (2, 255, 4095, 248, 2040), "the largest offset of each class")
claim("C43", "argued", "the table's formulas")
claim("C44", all(x * f == 0 for x, f in ((0, 2), (0, 1), (0, 1), (0, 8), (0, 8))), "offset bits of 0 give 0")
claim("C45", "measured", "the bits per class agree; of the offsets other than the last one, 2 is 7.1% and 8 4.3%, the "
      "two most frequent; measure_claims.py, 20 000 pages of the 10 samples")
claim("C46", "argued", "a copy byte by byte repeats what it writes")
claim("C47", BLOCK // 4 + 1 == 1025, "1024 sequences of 4 bytes or more, then one more")
claim("C48", "argued", "RULES.md I1 and I2")
claim("C49", "argued", "the stop at once with n = BLOCK, and no byte left after it")
claim("C50", "measured", "1.22 to 1.28 bytes per page on three dumps (explored-designs.md, The last sequence without a "
      "token)")
claim("C51", "argued", "|out| = ll before the first match, off >= 1; test/seqlz_rules_test.cpp, I1")
claim("C52", "argued", "stream j holds literal j first, so it is empty for j >= n")
claim("C53", "argued", "D and R read streams differently from seqlz_decompress(); steps 4 and 7 find no difference")
# the sequence starts at q, last is 1 or at most q; the 16 literals from q < 8 on have no delta
claim("C54", all(p - x >= 0 for q in range(4096) for last in {1, 7, 8, q - q % 8 or 1, q or 1} if last <= max(q, 1)
                 for x in [last if last % 8 == 0 else 8] for p in [q if q >= 8 else q + 16]),
      "out[p - x] is a byte of the block for every literal with a delta")
claim("C55", "argued", "x >= 8: the 8 bytes x back are written before a word of 8 literals")
claim("C56", "measured", "30.9% of the literals as deltas are 0, 13.3% would be without; measure_claims.py, 20 000 pages "
      "of the 10 samples")

# the two examples of format.md, blocks of 4 and of 16 KiB
examples = [bytes.fromhex(m) for m in re.findall(r"`((?:[0-9a-f]{2} ){4,}[0-9a-f]{2})`", SPEC)
            if m.startswith("02 00 61 62 ")]
for p, block in zip((P, 14), examples, strict=True):
    if block != example_bytes(p):
        print(f"format.md's example for 2^{p} bytes has to be {example_bytes(p).hex(' ')}")
example, example_16k = examples
claim("C64", example == example_bytes(P) and seqlz_ref.decode(example, TABLES) == b"ab" * 2048,
      "seqlz_ref.py decodes the example to ab 2048 times")
claim("C65", example[:4] == b"\x02\x00ab", "h = 2, raw, the literals a and b")
claim("C66", len(example) - 4 == 5, "B is 5 bytes")
claim("C67", T["TOK"][3072] == 4 and code_of(T["TOK"], 3072) == "0011", "the escape's code is 0011")
bits = "".join(format(b, "08b") for b in example[4:])
fields = (1010 & 15, (1010 >> 4) & 31, 1010 >> 9)
claim("C68", int(bits[4:16], 2) == 1010 and T["TOK"][1010] == 0 and fields == (2, 31, 1),
      "read(12) = 1010: ll 2, mlf 31, class 1, no code of its own")
claim("C69", bits[16] == "1", "the offset bit of class 1 is 1, offset 2")
claim("C70", code_of(T["VAL"], 23) == "1111110" and bits[17:24] == "1111110", "VAL symbol 23's code is 1111110")
claim("C71", int(bits[24:35], 2) == 2011 and 35 + 2048 + 2011 == 4094, "read(11) = 2011, ml = 4094")
claim("C72", bits[35:] == "00000", "the 5 bits after bit 35 are 0")
cr_h = (REPO / "tools" / "format-check" / "cleanroom" / "W" / "cr.h").read_text()
w_max = int(re.search(r"#define CR_MAX_BLOCK (\d+)", cr_h).group(1))
claim("C77", w_max <= 2 * BLOCK, f"the clean-room writer W bounds every block it can write at {w_max} bytes")
claim("C78", sum(1 for t in range(256) if t > 15) == 240, "240 values of byte 2 are free")
claim("C79", "measured", "the old runs' numbers are gone; the section names the check of 2nd November, whose "
      "numbers are in format-check.md's Runs and format-check-results.md")
claim("C80", "argued", "the decoder's rules changed last on 2nd January 2027")


def largest_stream(n):
    """m of format.md, the largest size of a stream of n literals"""
    return ((n + 7) // 8 * 10 + 7) // 8


claim("N1", (1007 // 8, largest_stream(1000), largest_stream(1000).bit_length()) == (125, 157, 8)
      and (largest_stream(4096), largest_stream(4096).bit_length()) == (640, 10),
      "1000 literals: 125 per stream, m = 157, w = 8; 4096: m = 640, w = 10")
claim("N2", "measured", "the w that fits the largest stream is 0.65 bits smaller on average; measure_claims.py, 20 000 pages of the "
      "10 samples")
# The shortest block the compressor codes literals in: it codes n of them only if their bits, estimated from every 7th,
# and LIT_CODED_SAVES bytes are less than n - n / 16, see seqlz_code_literals(). The estimate is at least that of the shortest
# code for all. Then the header, 8 streams of the shortest code, and a token and a length value
short_lit, short_tok, short_val = min(T["LIT"]), min(c for c in T["TOK"] if c), min(T["VAL"])
coder = (REPO / "src" / "seqlz_compress_literals.c").read_text()
saves, step = (int(re.search(rf"#define {name} (\d+)U", coder)[1]) for name in ("LIT_CODED_SAVES", "LIT_SAMPLE_STEP"))
coded = [n for n in range(1, BLOCK + 1) if ((n + step - 1) // step * short_lit * step + 7) // 8 + saves < n - n // 16]
least = min(3 + largest_stream(n).bit_length() + sum(((n + 7 - j) // 8 * short_lit + 7) // 8 for j in range(8))
            + (short_tok + short_val + 7) // 8 for n in coded)
claim("N3", least >= 17,
      f"the compressor codes no fewer than {min(coded)} literals, in blocks of at least {least} bytes")
bits = "".join(format(b, "08b") for b in example_16k[4:])
claim("N5", example_16k == example_bytes(14) and seqlz_ref.decode(example_16k, TABLES, 14) == b"ab" * 8192
      and bits[17:25] == code_of(T["VAL"], 25) == "11111111" and int(bits[25:38], 2) == 8155
      and 35 + 8192 + 8155 == 16382 and bits[38:] == "00",
      "the 16 KiB example: symbol 25, read(13) = 8155, ml = 16382, ab 8192 times")
claim("N6", (largest_stream(16384), largest_stream(16384).bit_length()) == (2560, 12) and 16384 <= 0x7FFF < 32768
      and 3 + 7 * 12 // 8 + 4 == 17, "16384 literals: m = 2560, w = 12, the last size's 4 bytes end at 17; 32 KiB has no n")
claim("N4", "measured", "one table for both length values: 0.03% larger blocks (explored-designs.md, One level)")

wrong = 0
for cid, ok, detail in results:
    status = "holds" if ok is True else ok if isinstance(ok, str) else "WRONG"
    wrong += ok is False
    print(f"{cid:4} {status:6} {detail}")
held = sum(1 for _, ok, _ in results if ok is True)
argued = sum(1 for _, ok, _ in results if ok == "argued")
measured = sum(1 for _, ok, _ in results if ok == "measured")
still_open = sum(1 for _, ok, _ in results if ok == "open")
print(f"{len(results)} claims: {held} hold, {argued} argued, {measured} measured, {still_open} open, {wrong} wrong")
sys.exit(1 if wrong else 0)
