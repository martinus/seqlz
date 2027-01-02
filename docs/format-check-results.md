# format.md, checked by decoders that never saw the code

Two decoders written from [format.md](format.md) alone, in a clean room without `src/`, decode every
block the same as `seqlz_decompress()`, and so do the blocks of a writer from the same clean room, which
makes every choice format.md allows: 4.6 billion inputs, real pages and damaged ones, on x86-64, 32-bit
x86 and big-endian s390x, without a single difference. That is the format of 2nd January 2027, one for blocks of 4 and
16 KiB, and the second time: the first check, on 2nd November 2026, was of the format with three
levels. Together they changed format.md in 37 places, and none of them is a change of the format. This page is the
result of [format-check.md](format-check.md), the procedure, in one place; the procedure has every command,
and its [Runs](format-check.md#runs) every number with the commit it was measured on.

## Contents

- [The question](#the-question)
- [The result in numbers](#the-result-in-numbers)
- [What the clean rooms found: 34 places of format.md](#what-the-clean-rooms-found-34-places-of-formatmd)
- [No decoder differs from `seqlz_decompress()`](#no-decoder-differs-from-seqlz_decompress)
- [Every rule of `src/` is a rule of format.md, and the other way round](#every-rule-of-src-is-a-rule-of-formatmd-and-the-other-way-round)
- [The check finds a difference when there is one](#the-check-finds-a-difference-when-there-is-one)
- [The numbers in format.md's *Why:* sentences](#the-numbers-in-formatmds-why-sentences)
- [What this does not show](#what-this-does-not-show)

## The question

A specification that is only checked against the code it describes tends to describe that code. The
reference decoders of `tools/seqlz-ref/` were written from format.md, but each change of the format
changed them in the same commit as `src/`, by someone who had `src/` open. So they show that format.md and
`src/` agree, not that format.md alone is enough. The question here is the second one: can someone who
only has format.md and the tables write a decoder that accepts exactly the blocks `seqlz_decompress()`
accepts, and decodes each to the same page?

Four agents got a room each, a podman container with format.md, the tables and a brief, and nothing
else: no `src/`, no git history, no web search or fetch
([`tools/format-check/cleanroom.sh`](../tools/format-check/cleanroom.sh)). Every tool call they made is in
an audit, and none reached outside its room.

| agent | wrote | from |
| --- | --- | --- |
| D | a decoder | format.md |
| R | a decoder | the kernel's copy, `Documentation/staging/seqlz.rst` |
| W | a writer: any bytes become a valid block, by every choice format.md leaves open | format.md |
| I | every rule that makes a block invalid, and every number format.md claims | format.md |

Their code is in [`tools/format-check/cleanroom/`](../tools/format-check/cleanroom), as they wrote it.

## The result in numbers

| what | how much | difference |
| --- | --- | --- |
| real pages of 4 KiB, 10 samples of phones and desktops, compressed, then cut, bit flipped and damaged | 200 000 blocks, 33.3 million decodes | 0 |
| W's blocks of 4 and 16 KiB, damaged the same way | 6000 blocks, 7.4 million decodes | 0 |
| AFL++, 15 instances for 8 h, all decoders on the same input | 4.6 billion inputs | 0 |
| AFL++, `seqlz_decompress()` and the compressor alone, in the same run | 16.0 billion inputs | no crash |
| a valid and an invalid block for each rule of I's list, for both block sizes | 1824 assertions | 0 |
| 32-bit x86, pages, W's blocks and the rule pairs | 1208 blocks, 861 000 decodes | 0 |
| s390x, the same with fewer of W's blocks | 708 blocks, 309 000 decodes | 0 |

All on a Ryzen 9 7950X, s390x under qemu, on 2nd January 2027. "Difference" means one decoder calls a
block valid and another does not, or two decode it to different pages. Every block of 4 KiB goes through all
four C decoders: `seqlz_decompress()`, `seqlz_ref.c`, D's and R's. Blocks of 16 KiB go through the last three, as
`src/` does 4 KiB only.

## What the clean rooms found: 34 places of format.md

Each agent wrote down every question it had to answer itself, and every question got a kind: A, format.md
answers it; B, format.md is silent or can be read two ways; C, format.md and `src/` differ; D, the agent
misread. Four rounds, each in new rooms, 1 to 3 in November on the format.md the round before had fixed, and 4 on
the format of 2nd January:

| round | questions | kind B | kind C or D |
| --- | --- | --- | --- |
| 1 | 57 | 10 | 0 |
| 2 | 64 | 7 | 0 |
| 3 | 53 | 6 | 0 |
| 4 | 50 | 11 | 0 |

The rounds stopped by the rule of step 3: a round in which no question of kind B has two readings that
give a block different verdicts, no agent took a reading other than `src/`'s, and no question is of kind
C or D. All 34 were text: a wrong example of `read()`, a rule that was only implied, that a block needing a bit
past its end is invalid, names with two meanings, and in round 4 that a block with coded literals of 16 bytes is invalid
even if the rest of it is right, which all three who asked had read as it is meant. Not one was a change of the format, and not one made
a decoder of the repository wrong. The questions of each round are in
[`tools/format-check/runs/`](../tools/format-check/runs).

## No decoder differs from `seqlz_decompress()`

Damage is how most of the blocks a decoder must reject get made, and fuzzing finds the rest. Real
pages, compressed, then every cut of one block in 10, every flipped bit of one in 100
and a random damage of every block, give 33.3 million decodes. AFL++ ran five targets: the decoder
alone, the roundtrip, all four decoders on any input, W's blocks, damaged after W wrote them, and the encoder on any
list of sequences. Only `diff` and `gen` compare decoders. The run took 8 h 2 min and stopped 224 minutes after the last new edge:

| target | inputs | edges | queue |
| --- | --- | --- | --- |
| `decode` | 7.27 billion | 523 of 625 | 771 |
| `encode` | 7.58 billion | 687 of 921 | 851 |
| `diff` | 4.41 billion | 1271 of 1681 | 1235 |
| `roundtrip` | 1.11 billion | 732 of 969 | 674 |
| `gen` | 0.21 billion | 1816 of 2337 | 1931 |

W matters because `seqlz_compress()` makes the same choices every time: it never escapes a token that
has a code and never sends offset 2 in class 3. A decoder that
rejected such a block would pass every test that starts from the compressor. W makes all of them: each of the
113 items of step 5's list is in at least 100 of 300 000 blocks of 4 KiB, each of the 123 for 16 KiB in at least 100 of
72 000, and every one of the 3072 tokens is there escaped, and with its code if it has one.

## Every rule of `src/` is a rule of format.md, and the other way round

[`tools/format-check/reject-sites.md`](../tools/format-check/reject-sites.md) maps each of the 14 places
where `seqlz_decompress()` rejects a block to the rules of I's list, and each of the 19 rules to its place. So `src/`
checks nothing that format.md leaves out, and format.md asks for nothing that `src/` does not check.

Then line and branch coverage, over `seqlz_test` and 1200 blocks of pages and of W with their damage:

| file | lines | branches |
| --- | --- | --- |
| `src/seqlz_decompress.c` | 285 of 285 | 118 of 118 |
| `src/seqlz_decompress_literals.c` | 145 of 145 | 51 of 52 |
| `tools/seqlz-ref/seqlz_ref.c` | 188 of 191 | 122 of 128 |
| D | 166 of 166 | 93 of 94 |
| R | 189 of 192 | 96 of 100 |

The one branch of `src/` missed is `n > BLOCK` checked a second time, after the caller did. So every line
that rejects a block ran, and every rule has met a block that breaks it. The decoders miss a block size other than 4 and 16
KiB, which nobody passes, `seqlz_ref.c` its checks of the fixed tables, and R the wait for another thread that builds the tables.

## The check finds a difference when there is one

A check that finds nothing is only worth something if it would have found something.
[`tools/format-check/mutants.py`](../tools/format-check/mutants.py) planted 30 differences into
`seqlz_decompress()`, one at a time, each a rule checked wrong or not at all. 23 were found by the rule
pairs or 600 real pages, 5 more by 20 to 150 s of fuzzing with ASan, and the 2 left are equivalent: both let an `n` above `BLOCK`
pass a check that a later one catches anyway. One showed a gap at first: a decoder that takes the escaped token 3072 reads a token without bits and
without a copy from it, so the block has to be right without that token, and only the fuzzer in November had found one. The pair of R7 has such a block now.

## The numbers in format.md's *Why:* sentences

Agent I listed 93 claims of format.md, every number and every statement that should follow from the
rules. [`tools/format-check/claims.py`](../tools/format-check/claims.py) checks them in CI: 46 hold by a
program, 35 by an argument or another step, 12 by a measurement, those on pages by
[`measure_claims.py`](../tools/format-check/measure_claims.py) on 20 000 pages. The agent called eight of them wrong or loose
as written, e.g. that class 3 has offsets up to `BLOCK - 1`, where a match of 4 bytes leaves room for `BLOCK - 4`
only; the ones that could mislead a reader changed with the questions of kind B. In November three more were wrong, all in *Why:*
sentences, which give a reason and not a rule, so no block's verdict depended on them.

## What this does not show

The decoders agree, which shows that D and R read format.md the way `src/` does it. It does not show
more than that:

- The same family of models wrote format.md, `src/`, `seqlz_ref.c` and the clean-room code. They may all
  read a sentence wrong the same way. A clean room on another vendor's model, or a person who writes a
  decoder, would show more.
- A guess that came out right shows only if the agent noticed it guessed.
- 4.6 billion inputs without a difference is that, not a proof that there is none.
- What the compressor writes is not part of the format and not checked, only that its blocks decode.

The procedure is meant to be run again after each change of format.md;
[After a change of format.md](format-check.md#after-a-change-of-formatmd) says how much of it.
