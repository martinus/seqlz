# What the clean-room agents wrote

The code and lists of the last round of phase 1 of [docs/format-check.md](../../../docs/format-check.md),
round `2027-01-02-0719Z`, as the agents wrote them from `docs/format.md` (R from the kernel's copy)
without ever seeing `src/`. Their questions, audits and the runner's notes are in [`../runs/`](../runs).
Only the files the agents brought into their room are kept, not the spec, the tables they were given or
what their builds made. When the tables change, `tools/retrain-tables.py` writes the table headers again, and
the examples of format.md in the tests follow by hand.

`make test` in `D/`, `R/` and `W/` needs the room's `tables/`, D's also `format.md` and R's `seqlz.rst`.

| dir | agent | what |
| --- | --- | --- |
| [`D/`](D) | D, `claude-opus-5-6` | a decoder, `cr_decode()` in `src/cr_decode.c`, with tests |
| [`R/`](R) | R, `claude-sonnet-5-6` | a decoder from the kernel's copy, `cr_decode()` in `cr_decode.c`, with tests |
| [`W/`](W) | W, `claude-opus-5-6` | a writer, `cr_write()` in `cr_write.c`: any bytes make a valid block; `FEATURES.md`, what it can write |
| [`I/`](I) | I, `claude-opus-5-6` | `RULES.md`, every rule that makes a block invalid, and `CLAIMS.md`, every number of format.md |

All of them for blocks of 4 and 16 KiB.

`fuzz/seqlz_diff_fuzz.c` holds D's and R's decoders against `seqlz_decompress()` and `seqlz_ref.c`, and
`fuzz/seqlz_gen_fuzz.c` has W write blocks that all of them must decode. Both build them with the
fuzzers' sanitizers but without the repository's warning flags, and rename D's and R's `cr_decode()`
when they compile them, so that their code stays as written. A bug fix in it is a commit of its own.
