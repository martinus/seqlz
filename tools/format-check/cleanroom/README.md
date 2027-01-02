# What the clean-room agents wrote

The code and lists of the last round of phase 1 of [docs/format-check.md](../../../docs/format-check.md),
round `2026-11-02-0703Z`, as the agents wrote them from `docs/format.md` (R from the kernel's copy)
without ever seeing `src/`. Their questions, audits and the runner's notes are in [`../runs/`](../runs).
Only the files the agents brought into their room are kept, not the spec, the tables they were given or
what their builds made; the table headers are their own generators' output. When the tables change,
`tools/retrain-tables.py` runs those generators again, and the example of format.md in their tests follows
by hand, last on 2nd January 2027. On 1st January the format changed twice, the rule for deltas and then the header, with one table for the
length values and no literal table of a block's own; on 2nd January it got 26 symbols for the length values and blocks with coded
literals of at least 17 bytes. D, R and W, and the tests of D and R, were changed for both by hand, from `docs/format.md`.
`I/` is a record of its day, its rules R5 to R9 are about the header of then. `make test` and `build_and_test.sh` need the room's `tables/`. Without it:
`clang -fsanitize=address,undefined D/src/cr_decode.c D/tests/test_decode.c` and `cc R/seqlz.c R/tests.c`.

| dir | agent | what |
| --- | --- | --- |
| [`D/`](D) | D, `claude-opus-5-5` | a decoder, `cr_decode()` in `src/cr_decode.c`, with tests |
| [`R/`](R) | R, `claude-fable-5-1` | a decoder from the kernel's copy, `cr_decode()` in `seqlz.c`, with tests |
| [`W/`](W) | W, `claude-opus-5-5` | a writer, `cr_write()` in `cr.c`: any bytes make a valid block; `FEATURES.md`, what it can write |
| [`I/`](I) | I, `claude-opus-5-5` | `RULES.md`, every rule that makes a block invalid, and `CLAIMS.md`, every number of format.md |

`fuzz/seqlz_diff_fuzz.c` holds D's and R's decoders against `seqlz_decompress()` and `seqlz_ref.c`, and
`fuzz/seqlz_gen_fuzz.c` has W write blocks that all of them must decode. Both build them with the
fuzzers' sanitizers but without the repository's warning flags, and rename D's and R's `cr_decode()`
when they compile them, so that their code stays as written. A bug fix in it is a commit of its own.
