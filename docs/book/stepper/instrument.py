#!/usr/bin/env python3
"""A copy of src/seqlz_decompress.c whose decode_block(), the body of seqlz_decompress(), records each step, for the step-through of
chapter 14, or of src/seqlz_match.h whose seqlz_match_block() does, for chapter 9. A hook goes in front
of the statements below, on the same line, so __LINE__ is the line in src/. build.py compiles the copy
with -ftrivial-auto-var-init=zero, so that a step before a variable's first assignment records 0 and
not whatever was on the stack. Fails if a statement is not found: then the list below has to follow
src/.

instrument.py decode <src/seqlz_decompress.c> <out.c>   prints the function's first and last line
instrument.py match <src/seqlz_match.h> <out.h>
"""
import re
import sys
from pathlib import Path

# decode_block(): statements a step stops in front of, as their line starts after the indentation.
# The hook is STEP_IN() inside the loop over the sequences, where its variables exist, else STEP_OUT().
# The body of an if without braces gets braces, with the hook in them; the script fails where that body
# does not end on its line.
DECODE_STOPS = [
    "n_lit = hdr & (SEQLZ_LIT_CODED - 1U);",
    "bits = seqlz_decode_literals(s, src_len, n_lit, scratch);",
    "lit = scratch;",
    "lit = s + SEQLZ_HEADER;",
    "lit_fast = (unsigned long)lit_bound - SEQLZ_LIT_ROOM;",
    "end_gap = (unsigned long)d_end - (unsigned long)lit_end;",
    "if (n_lit == SEQLZ_BLOCK_SIZE)",
    "tok = next_token(&br);",
    "if (tok >> TOK_ESCAPE_AT) {",
    "idx = (unsigned int)(br.bits >>",
    "tok = token_entry(idx, 0);",
    "back = TOK_BACK(tok);",
    "raw = (unsigned long)((br.bits << TOK_N(tok)) >> back)",
    "seqlz_br_drop(&br, TOK_DROP(tok));",
    "off = back ? raw : last;",
    "nl = TOK_LL(tok);",
    "len = TOK_ML(tok);",
    "if (!(tok & (1U << TOK_VALUE_AT))) {",
    "if (room_for_next) {",
    "if ((unsigned long)br.p > in_fast)",
    "room_for_next = fast_room(at, l, lit_fast, 2);",
    "seqlz_br_refill_8(&br);",
    "tok = token_at(&br);",
    "copy16(d, lit);",
    "d += nl;",
    "lit += nl;",
    "last = off;",
    "if ((unsigned long)d - off < (unsigned long)dst ||",
    "d += len;",
    "continue;",
    "if (nl == SEQLZ_LL_CAP) {",
    "nl += seqlz_br_value(&br);",
    "if (lit > lit_end || nl > (unsigned int)(lit_end - lit) ||",
    "copy_literals(d, d_end, lit, lit_bound, nl);",
    "copy_literals(d, d_end, lit, lit_bound, (unsigned int)(lit_end - lit));",
    "if (len == ML_VALUE_FOLLOWS) {",
    "len += seqlz_br_value(&br);",
    "if (off - 1U >= (unsigned long)(d - (u8 *)dst) ||",
    "copy_match(d, d_end, off, len);",
    "if ((unsigned long)d - (unsigned long)lit == end_gap)",
    "room_for_next = false;",
    "return check_block_end(&br);",
]

# seqlz_match_block(): STEP_A() where only the variables of the whole function exist, STEP_B() and
# STEP_C() in the loop over the positions without a match, before and after the two compares, STEP_D()
# after that loop
MATCH_STOPS = [
    ("memset(table, 0, sizeof(u16) << SEQLZ_HASH_BITS);", "STEP_A"),
    ("v_next = get_unaligned_le64(next + pos);", "STEP_B"),
    ("if (rep_hit | cand_hit)", "STEP_C"),
    ("if (rep_hit) {", "STEP_D"),
    ("len = 4U + seqlz_match_len(src + pos + 4, src + m + 4, end);", "STEP_D"),
    ("encode_seq(e, src + anchor, (unsigned int)pos - anchor, len,", "STEP_D"),
    ("table[seqlz_hash5(w)] = (u16)(pos - 2);", "STEP_D"),
    ("encode_seq(e, src + anchor, SEQLZ_BLOCK_SIZE - anchor, 0, 0);", "STEP_A"),
]

# the function and its last line: the first "}" at the start of a line after it
FUNCTIONS = {"decode": "static __always_inline int decode_block(", "match": "static __always_inline void seqlz_match_block("}



def braceless_body(lines, i):
    """whether line i is the body of an if, for or while without braces: the code line before it, past
    comments, ends with the ) of the condition, or is an else"""
    for j in range(i - 1, -1, -1):
        t = lines[j].strip()
        if not t or t.startswith(("/*", "*", "#")) or t.endswith("*/"):
            continue
        return t.endswith(")") or t == "else"
    return False


kind, src, out = sys.argv[1:4]
lines = open(src).read().split("\n")
first = next(i for i, l in enumerate(lines) if l.startswith(FUNCTIONS[kind]))
last = next(i for i in range(first, len(lines)) if lines[i] == "}")
stops = [(s, None) for s in DECODE_STOPS] if kind == "decode" else MATCH_STOPS
found = {s: 0 for s, _ in stops}
bodies = []
loop = None  # the indentation of "for (;;) {" while inside the decoder's loop, -1 after it
for i in range(first, last + 1):
    body = lines[i].lstrip("\t")
    indent = lines[i][:len(lines[i]) - len(body)]
    if body == "for (;;) {":
        loop = len(indent)
        continue
    if loop is not None and loop >= 0 and body == "}" and len(indent) == loop:
        loop = -1
    for stop, macro in stops:
        if body.startswith(stop):
            macro = macro or ("STEP_IN" if loop is not None and loop >= 0 else "STEP_OUT")
            if not braceless_body(lines, i):
                lines[i] = f"{indent}{macro}(); {body}"
            elif body.endswith(";"):
                lines[i] = f"{indent}{{ {macro}(); {body} }}"
            else:
                bodies.append(stop)
            found[stop] += 1
            break
missing = [s for s, n in found.items() if n == 0]
if missing:
    sys.exit(f"instrument.py: not found in {FUNCTIONS[kind]}...): " + "; ".join(missing))
if bodies:
    sys.exit("instrument.py: the body of an if without braces goes on past its line: " + "; ".join(bodies))
# the page's sentences are picked by how a statement starts: one that no line starts with is never shown
player = Path(__file__).with_name({"decode": "stepper.js", "match": "match.js"}[kind])
stale = [p for p in re.findall(r"(?:\.indexOf\(|\bis\([\w\[\]]+, )'([^']+)'\)", player.read_text())
         if not any(l.lstrip("\t").startswith(p) for l in open(src))]
if stale:
    sys.exit(f"instrument.py: {player.name} asks for statements {src} does not have: " + "; ".join(stale))
open(out, "w").write("\n".join(lines))
print(first + 1, last + 1)
