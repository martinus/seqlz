---
paths:
  - "docs/format.md"
  - "src/seqlz_lengths*"
  - "src/seqlz_codes.c"
  - "bench/seqlz_counts.txt"
  - "bench/seqlz_train*.cpp"
  - "tools/retrain-tables.py"
  - "tools/kernel-port/gen-seqlz-lengths.py"
  - "tools/kernel-port/format_rst.py"
  - "tools/seqlz-ref/**"
---

# Format and trained tables

- A format or table change updates `docs/format.md` (rules, SHA-256 table, worked example, Status)
  and both reference decoders, `tools/seqlz-ref/seqlz_ref.py` and `tools/seqlz-ref/seqlz_ref.c`.
  Status = the format as it is now, never a change log (history goes to `docs/explored-designs.md`).
- Reference decoders are written from `docs/format.md` only; never copy from `src/`.
- `tools/seqlz-ref/seqlz_ref.py` parses `docs/format.md` rows ``| `TOK` | `<sha256>` |``: keep
  them exact. Retrained tables need new hashes there (else `check.sh` fails) and a new
  `bench/seqlz_counts.txt` (`seqlz-train --counts`, else test `seqlz_train` fails).
- `src/seqlz_lengths.h`: the kernel's `seqlz_lengths.h`, without `static`; not format-checked
  (`src/.clang-format-ignore`), never clang-format or hand-edit. Written by
  `tools/kernel-port/gen-seqlz-lengths.py` from `bench/seqlz_counts.txt` (command in the
  file's head); `tools/seqlz-ref/check.sh` fails if it differs from its output.
- The format is for blocks of 4 and 16 KiB since 2 Jan 2027, one table set; `src/` and the clean-room code do 4 KiB, the reference
  decoders both (`seqlz_ref_init(.., block_bits)`, `seqlz_ref.py --block-bits 14`). `format.md` has an example of each size.
- Retrain: `tools/retrain-tables.py --train <Release build> --corpus <base> --name <name>` (counts,
  lit lines in committed order, `seqlz_lengths.h`, SHA-256 rows of format.md):
  `~/seqlz-corpus/phone-dump/train-mix`, name `train-mix-1012`, 2 min on 16 threads; then `--counts`. It also writes the clean-room decoders' tables, which
  `seqlz_test` and the fuzzers compare with. Then by hand: format.md example (`ab` 2048 times through
  `tools/seqlz-compress/compress.c`) and its pages per literal table, the example's bytes in `test/seqlz_ref_test.cpp`,
  `test/seqlz_rules_test.cpp`, `tools/format-check/claims.py` and the clean-room code's tests. Not the book.
- `docs/format.md` is also the kernel's `Documentation/staging/seqlz.rst` via
  `tools/kernel-port/format_rst.py`. HTML comments mark repo-only and kernel-only parts. The converter
  fails on unknown Markdown: block quotes, repo links outside such a mark, `|` or a word ending in `_`
  outside backticks.
- Check: `tools/seqlz-ref/check.sh` (~1.5 s: format.md hashes vs `src/` tables, 22 pages through the
  spec decoder) and `tools/check-links.py`.
