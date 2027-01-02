#!/usr/bin/env python3
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""claims.py: step 10 of docs/format-check.md, the claims of the clean-room agent I's list,
tools/format-check/cleanroom/I/CLAIMS.md, checked against the tables, docs/format.md and
bench/seqlz_counts.txt. Prints one line per claim: "holds" where this program checks it, "argued" where
a sentence of reasoning or another step settles it, "measured" with the number and where it comes from
(tools/format-check/measure_claims.py on pages, which CI does not have, or explored-designs.md), "open"
with what it would need. The list is of round 2027-01-02-0719Z; the places of format.md that it found wrong or loose
changed after it, so the check is of the sentence as it is now. Exits 1 if a claim it checks does not hold."""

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


def spaced(v):
    """a number as format.md writes it, 1 091 983"""
    return f"{v:,}".replace(",", " ")


def largest_stream(n):
    """m of format.md, the largest size of a stream of n literals"""
    return ((n + 7) // 8 * 10 + 7) // 8


def source(name):
    return (REPO / "src" / name).read_text()


def define(text, name):
    return int(re.search(rf"#define {name} (\d+)U?\b", text)[1])


counts = (REPO / "bench" / "seqlz_counts.txt").read_text()
pages = int(re.search(r"(\d+) pages, \d+ of them with more than", counts).group(1))
lit_pages = [int(line.split()[2]) for line in counts.splitlines() if line.startswith("lit ")]
# every mention in format.md, the kernel's copy and this file's, of the pages and of the fewest per table
said_pages = re.findall(r"(\d{1,3}(?: \d{3})+) (?:memory )?pages(?: of a desktop|: three)", " ".join(SPEC.split()))
said_fewest = re.findall(r"over (\d{1,3}(?: \d{3})*) pages or more", SPEC)

# the two examples of format.md, blocks of 4 and of 16 KiB
examples = [bytes.fromhex(m) for m in re.findall(r"`((?:[0-9a-f]{2} ){4,}[0-9a-f]{2})`", SPEC)
            if m.startswith("02 00 61 62 ")]
for p, block in zip((P, 14), examples, strict=True):
    if block != example_bytes(p):
        print(f"format.md's example for 2^{p} bytes has to be {example_bytes(p).hex(' ')}")
example, example_16k = examples
bits, bits_16k = ("".join(format(b, "08b") for b in e[4:]) for e in examples)

# The shortest block the compressor codes literals in: it codes n of them only if their bits, estimated from every 7th,
# and LIT_CODED_SAVES bytes are less than n - n / 16, see seqlz_code_literals(). The estimate is at least that of the
# shortest code for all. Then the header, 8 streams of the shortest code, and a token and a length value
short_lit, short_tok, short_val = min(T["LIT"]), min(c for c in T["TOK"] if c), min(T["VAL"])
coder = source("seqlz_compress_literals.c")
saves, step = define(coder, "LIT_CODED_SAVES"), define(coder, "LIT_SAMPLE_STEP")
coded = [n for n in range(1, BLOCK + 1) if ((n + step - 1) // step * short_lit * step + 7) // 8 + saves < n - n // 16]
least = min(3 + largest_stream(n).bit_length() + sum(((n + 7 - j) // 8 * short_lit + 7) // 8 for j in range(8))
            + (short_tok + short_val + 7) // 8 for n in coded)
with_code = sum(1 for n in T["TOK"][:3072] if n)

claim("C1", define(source("seqlz_format.h"), "SEQLZ_BLOCK_BITS") == P, "SEQLZ_BLOCK_BITS is 12")
claim("C2", seqlz_ref.decode(example_16k, TABLES, 14) == b"ab" * 8192,
      "seqlz_ref.py decodes the 16 KiB example; the prototype: explored-designs.md, One format for blocks of 4 and 16 KiB")
claim("C3", "measured", "explored-designs.md, One format for blocks of 4 and 16 KiB")
claim("C4", "argued", "the stop comes before any read")
claim("C5", "measured", "a literal table of the block's own was worth it in few blocks of 4 KiB (explored-designs.md, One level)")
claim("C6", int("110", 2) == 6, "4 + 2 + 0")
claim("C7", "argued", "no rule depends on the block size but through BLOCK and P; seqlz_rules_test.cpp runs the rules for both")
claim("C8", "argued", "the same")
claim("C9", 1 << 12 == 4096 and 1 << 14 == 16384, "2^12 and 2^14")
claim("C10", "measured", "explored-designs.md, One format for blocks of 4 and 16 KiB")
claim("C11", (1 << 15) - 1 == 32767, "2^15 - 1")
claim("C12", 16384 <= 0x7FFF < 32768, "n = 16384 fits in 15 bits, 32768 does not")
claim("C13", (0x8000 >> 8) == 1 << 7, "bit 15 of a little endian u16 is bit 7 of byte 1")
claim("C14", "argued", "B is what is left up to len, as the column says now")
claim("C15", max(max(t) for t in LIT) <= 10, "stream 0 has (n + 7) div 8 literals; every literal table's codes at most 10 bits")
claim("C16", all(m < 1 << m.bit_length() and m >= 1 << (m.bit_length() - 1) for m in map(largest_stream, range(1, 16385))),
      "the bit length of m is the smallest w with m < 2^w, for every n")
claim("C17", (1000 // 8, largest_stream(1000), largest_stream(1000).bit_length()) == (125, 157, 8)
      and [(largest_stream(n), largest_stream(n).bit_length()) for n in (4096, 16384)] == [(640, 10), (2560, 12)],
      "1000 literals: 125 per stream, m = 157, w = 8; 4096: 640, 10; 16384: 2560, 12")
claim("C18", least >= 17,
      f"the compressor codes no fewer than {min(coded)} literals, in blocks of at least {least} bytes")
claim("C19", max(3 + 7 * w // 8 + 4 for w in range(13)) == 17, "the last size's 4 bytes end at byte 17 with w = 12, earlier with less")
claim("C20", "measured", "0.63 bits smaller on average; measure_claims.py, 20 000 pages of the 10 samples")
claim("C21", all(8 * w // 8 == w for w in range(1, 13)), "8 sizes of w bits are w bytes")
claim("C22", "argued", "start[0] is the formula with an empty sum")
claim("C23", sum(1 for t in range(256) if t > 15) == 240, "240 values of byte 2 are free, with coded literals as the text says now")
claim("C24", "measured", "one stream 11 901 decode cycles per page, four 8146 (explored-designs.md, seqlz-hc-lit); four "
      "7627 against eight's 7418 on the PC (explored-designs.md, 4 literal streams instead of 8)")

claim("C25", "argued", "0 | 11 | 10 is A C B with the codes 0, 10, 11")
claim("C26", [code_of([1, 2, 2], s) for s in range(3)] == ["0", "10", "11"], "the lengths 1, 2, 2 give the codes 0, 10, 11")
claim("C27", "argued", "D and R built the codes from format.md's rule, seqlz_ref.py and src/ on their own, and all decode the same")
claim("C28", all(complete(T[n]) for n in ("TOK", "VAL")) and all(complete(t) for t in LIT),
      "TOK, VAL and the 8 literal tables are complete")
claim("C29", [(len(T[n]), max(T[n])) for n in ("TOK", "VAL", "LIT")] == [(3073, 11), (26, 8), (8 * 256, 10)],
      "TOK 3073/11, VAL 26/8, 8 literal tables 256/10; tools/seqlz-ref/check.sh holds the column too")
claim("C30", "argued", "a complete prefix code of 2 or more codes: every long enough bit string starts with one")
claim("C31", "measured", "0.03% larger blocks with one table (explored-designs.md, One level); 2^8 entries of 2 bytes are 512")
claim("C32", "argued", "value() is added to 15 and to 35")
claim("C33", True, "load_lengths() checked every table's SHA-256 against format.md")
claim("C34", len(said_pages) == 2 and set(said_pages) == {spaced(pages)}
      and set(said_fewest) == {spaced(min(lit_pages))},
      f"bench/seqlz_counts.txt: {pages} pages, the literal tables' fewest {min(lit_pages)}, as format.md says "
      f"{len(said_pages)} and {len(said_fewest)} times")
claim("C35", "argued", "sums over thousands of pages or more have no page in them")
claim("C36", "argued", "tools/seqlz-ref/check.sh and the test seqlz_train hold the tables against the counts")

claim("C37", "argued", "seqlz_decompress() reads ahead, seqlz_ref.c bit by bit; steps 4 and 7 find no difference")
claim("C38", "measured", "the ranges follow from MSB first; 42.5 instead of 55.3 lines of the token table per "
      "page (explored-designs.md, Prefetching the tables)")
claim("C39", "argued", "fewer than 8 bits at the end of whole bytes are in the last one; without any B is empty, as the text says now")
claim("C40", (1 << 13) + (1 << 13) - 1 == 16383, "symbol 25: 2^13 + 2^13 - 1")
claim("C41", [(1 << (s - 12), (1 << (s - 11)) - 1) for s in (16, 17, 24, 25)]
      == [(16, 31), (32, 63), (4096, 8191), (8192, 16383)],
      "symbols 16, 17, 24, 25 are [16, 32), [32, 64), [4096, 8192), [8192, 16384)")
claim("C42", (100).bit_length() - 1 == 6 and 6 + 12 == 18 and 100 - 64 == 36, "100: b = 6, symbol 18, read(6) = 36")
claim("C43", "argued", "the sentence says what the end check is for, not that it finds all damage: steps 4 and 7"
      " decode damaged blocks, some of which are valid")
claim("C44", all(b - 4 - 15 == b - 19 > b - 1 - 35 for b in (4096, 16384)), "ll - 15 up to BLOCK - 19, ml - 35 up to BLOCK - 36")
claim("C45", BLOCK - 19 < 4096 <= 16384 - 36, "4077 is below 4096, 16 KiB has larger ones")
claim("C46", 15 + 4096 > BLOCK, "at least 15 + 4096")
claim("C47", 16 * 32 * 6 == 3072 and all(t >> 9 <= 5 for t in range(3072)), "16 * 32 * 6, and every token below has a class 0 to 5")
claim("C48", 0 < T["TOK"][3072] and with_code < 1 << 11 < 3072,
      f"{with_code} tokens and the escape have a code, at most 2048 can; that most are rare is the counts'")
claim("C49", "measured", "matches of 3 at the last offset: about 10 bits each, 1.5% of the page, 8% more "
      "sequences (explored-designs.md, Ratio from the parse and the tables on phone pages); a 4-byte match takes 10.0 "
      "bits, 3 literals 20.2, so it is not the bits; measure_claims.py, 20 000 pages of the 10 samples")

claim("C50", "argued", "the column has what the bits can send, as the text says now")
claim("C51", (1 * 2, 255, 31 * 8, 255 * 8) == (2, 255, 248, 2040), "the largest offset of the classes 1, 2, 4 and 5")
claim("C52", "argued", "offset bits of 0 give 0 in each class with bits, and last is never 0")
claim("C53", "measured", "of the offsets other than the last one, 2 is 7.4% and 8 5.0%, the "
      "two most frequent; measure_claims.py, 20 000 pages of the 10 samples")
claim("C54", "argued", "a copy byte by byte repeats what it writes")
claim("C55", "argued", "memcpy() may copy any bytes first")
claim("C56", "argued", "RULES.md I4")
claim("C57", "argued", "the stop at once with n = BLOCK, and no byte left after it")
claim("C58", "argued", "ml is at least 4")
claim("C59", BLOCK // 4 + 1 == 1025, "1024 sequences of 4 bytes or more, then one more")
claim("C60", "measured", "1.22 to 1.28 bytes per page on three dumps (explored-designs.md, The last sequence without a "
      "token)")
claim("C61", "argued", "RULES.md I1")
claim("C62", "argued", "|out| = ll before the first match, RULES.md I2; test/seqlz_rules_test.cpp")

claim("C63", "argued", "the codes end in byte s[j] - 1")
claim("C64", "argued", "stream j holds literal j first, so it is empty for j >= n")
claim("C65", "argued", "D and R read streams differently from seqlz_decompress(); steps 4 and 7 find no difference")
claim("C66", "argued", "the order of the pseudocode")
claim("C67", "argued", "the same, and last starts as 1")
# the sequence starts at q, last is 1 or at most q; the 16 literals from q < 8 on have no delta
claim("C68", all(p - x >= 0 for q in range(4096) for last in {1, 7, 8, q - q % 8 or 1, q or 1} if last <= max(q, 1)
                 for x in [last if last % 8 == 0 else 8] for p in [q if q >= 8 else q + 16]),
      "out[p - x] is a byte of the block for every literal with a delta")
claim("C69", "argued", "x >= 8: the 8 bytes x back are written before a word of 8 literals")
claim("C70", "argued", "no byte before the block with q >= 8, and the buffers have room after it")
claim("C71", "argued", "the literals at p < 8")
claim("C72", "measured", "29.9% of the literals as deltas are 0, 13.1% would be without; measure_claims.py, 20 000 pages "
      "of the 10 samples")

claim("C73", example == example_bytes(P) and seqlz_ref.decode(example, TABLES) == b"ab" * 2048,
      "seqlz_ref.py decodes the example to ab 2048 times")
claim("C74", example[:4] == b"\x02\x00ab", "h = 2, raw, the literals a and b")
claim("C75", len(bits) == 40 == 4 + 12 + 1 + 7 + 11 + 5 and bits[35:] == "00000", "B is 40 bits, the last 5 are 0")
claim("C76", T["TOK"][3072] == 4 and code_of(T["TOK"], 3072) == bits[:4] == "0011", "the escape's code is 0011")
claim("C77", T["TOK"][1010] == 0, "token 1010 has no code")
claim("C78", code_of(T["VAL"], 23) == bits[17:24] == "1111110", "VAL symbol 23's code is 1111110")
claim("C79", int(bits[4:16], 2) == 1010 and (1010 & 15, (1010 >> 4) & 31, 1010 >> 9) == (2, 31, 1),
      "read(12) = 1010: ll 2, mlf 31, class 1")
claim("C80", bits[16] == "1", "the offset bit of class 1 is 1, offset 2")
claim("C81", int(bits[24:35], 2) == 2011 and 35 + 2048 + 2011 == 4094, "read(11) = 2011, ml = 4094")
claim("C82", example_16k == example_bytes(14) and bits_16k[:23] == bits[:23] and bits_16k[23] != bits[23],
      "the 16 KiB example, the same up to the match length's symbol")
claim("C83", bits_16k[17:25] == code_of(T["VAL"], 25) == "11111111", "VAL symbol 25's code is 11111111")
claim("C84", int(bits_16k[25:38], 2) == 8155 and 35 + 8192 + 8155 == 16382 and bits_16k[38:] == "00",
      "read(13) = 8155, ml = 16382, 2 bits left")

claim("C85", "measured", "none of 3.5 million tokens has a longer class than needed or is escaped with a code of its own; "
      "measure_claims.py, 20 000 pages of the 10 samples")
claim("C86", (saves, step, define(coder, "LIT_DELTA_SAVES")) == (35, 7, 12), "LIT_CODED_SAVES 35, LIT_SAMPLE_STEP 7, LIT_DELTA_SAVES 12")
claim("C87", [int(v) for v in re.findall(r"#define ENC_REF_(?:AT|MAX) \((?:SEQLZ_BLOCK_SIZE|ENC_REF_AT) - (\d+)U\)",
                          source("seqlz_encoder.h"))] == [256, 16], "ENC_REF_MAX is 4096 - 256 - 16 = 3824")
claim("C88", "argued", "the estimate decides, as the next sentence says")
claim("C89", max(10, (4 + 12 + 14) / 4, (15 * 10 + 8) / 15) * BLOCK < 8 * (2 * BLOCK - 32),
      "a literal takes at most 10 bits, 15 of them and their length value 10.5 each, a match of 4 bytes 7.5 per byte; "
      "two blocks have 16")
claim("C90", "argued", "zram's pages are gone with the kernel that wrote them, no suspend image or kexec keeps them")
claim("C91", "argued", "format-check.md's Runs and format-check-results.md have the numbers")
claim("C92", "argued", "test/seqlz_rules_test.cpp has every rule of RULES.md, R2 and R9 with the rule they break too")
claim("C93", len(T["VAL"]) == 26 == 12 + 14, "VAL has 26 symbols, 12 + P for blocks of 16 KiB")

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
