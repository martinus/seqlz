# seqlz: agent instructions

Compression codec for Linux zram pages, target: upstream Linux. One format, one level. The name is
`seqlz` everywhere: codec, repository (`martinus/seqlz`), binaries `seqlz-*`, options `SEQLZ_*`; the
harness's C names are `bench_*`, because they wrap `lz4` and `zstd` too. Old entries say `quetschn`
(the name until Oct 2026) and `seqlz-1` to `-3` or "level N" (levels until Jan 2027, tag
`three-levels`; `seqlz-2` is what was kept).

## Read before you start

The rules below do not load reliably by themselves: not in a worktree outside this checkout, not for
`cd ... && sed`. Read the file once per context, before the first change or run of that kind:

| Before | Read |
| --- | --- |
| changing `src/` or `tools/kernel-port/` | `.claude/rules/kernel-copy.md` |
| changing the format, the trained tables or `docs/format.md` | `.claude/rules/format-and-tables.md` |
| running a benchmark, the VM or a phone; recording a measured design | `.claude/rules/measuring.md` |
| changing any other Markdown or a chart | `.claude/rules/docs.md` |
| changing `docs/book/` | `.claude/rules/book.md` |
| changing a CI workflow | `.claude/rules/ci.md` |
| the first push or PR | `.claude/skills/issues/pr-loop.md` |
| proposing a design | `docs/explored-designs.md` up to the Catalog, search the Catalog, then the entries it names |

Skills: `issues` ("do the issues"), `research` (bounds and gaps before designs), `kernel-patches`
(the upstream series). A new rule goes into the narrowest of these files, not here.

## Goal and design rules

Near `lz4`'s speed at `zstd` level 3's ratio. Judge a design by how much closer it gets.

- The number: swap cost = `bytes² × (read + write)`, lower is better, 4 KiB pages
  (`docs/swap-cost.md`). `tools/swap-cost.py final` decides, and only its verdict `better` is an
  improvement. A new rule or check there still has to refuse every trick of the entry in
  `docs/explored-designs/score.md`. The charts use an older score (`docs/plan.md` §1.1).
- Hard limits: the decoder is safe and bounded for any input (C6); at most 8192 bytes of work memory
  to compress and 8192 to decompress.
- p99 against `lz4` (C2, C3) is a guard: clearly worse means find the pages that cause it, never drop
  or keep a design on it.
- Pure C. No inline assembly, whatever it gains. Empty `__asm__("")` barriers: ask first.
- The format and the trained tables are frozen (Martin, 2 Jan 2027): do not propose a change of them, a new
  format path or a level. Only a bug in the format or a kernel reviewer reopens it, and Martin decides.

## Code map, only what the names do not say

- `src/` is freestanding C11 under kernel rules, except `seqlz_harness.c`, `seqlz.h` (userspace API)
  and `zram_seqlz.c`, which the kernel never gets. `src/linux/seqlz.h` is the kernel's interface, the
  other `src/linux/*.h` stand in for kernel headers.
- `src/seqlz_lengths.h` is generated (trained tables). The decode and encode tables come from
  `tools/gen-tables/` at build time; a build of `src/` outside CMake needs them too.
- `tools/README.md` lists the tools, `docs/measuring.md` has all measuring commands.

## Build and check

Build in a fresh directory in the scratchpad (`$B`); `build*/` directories in worktrees may point
at other paths.

```sh
K=/home/martinus/gra/linux/moonnova      # kernel tree, read only
cmake -S . -B $B -G Ninja -DSEQLZ_WERROR=ON -DSEQLZ_KERNEL_TREE=$K  # offline: -DFETCHCONTENT_SOURCE_DIR_DOCTEST=<build>/_deps/doctest-src
cmake --build $B && $B/seqlz_test && ctest --test-dir $B             # read the assertion count: zero tests run also exits 0
tools/gen-tables/gen-tables.sh $S/t.c && gcc -O2 -Isrc -o $S/le test/seqlz_endian.c $S/t.c src/seqlz_*.c && $S/le
~/.local/bin/clang-format --dry-run --Werror $(git ls-files '*.cpp' '*.h' '*.c')   # 21.1.8
tools/seqlz-ref/check.sh && tools/check-links.py                     # docs or tables
export TMPDIR=~/.cache/seqlz-tmp                                     # /tmp has a quota; for the kernel scripts
tools/kernel-port/check.sh $K                                        # also: ARCH=arm64 LLVM=1
tools/kernel-port/kunit.sh $K
fuzz/smoke.sh 10 $S/build-fuzz                                       # ASan, UBSan; MSan: -DSEQLZ_SANITIZE=OFF -DSEQLZ_MSAN=ON
```

- While iterating: the build, `seqlz_test` and `seqlz_endian.c` (its hash stays as on `main` unless
  the format or the parse changes).
- Before a push: clang-format; `check.sh` on x86-64 if the kernel copy changed; the docs line if docs
  or tables changed. CI runs the rest on every push, do not repeat it locally. `ci-ok` is the
  required check.
- A change on a hot path needs instruction counts or timing; one of the matcher or encoder needs the
  VM and the phone, because counts misled there.
- `src/` has its own `.clang-format` (kernel style). Python has no formatter: keep the file's style,
  never reformat a whole file.
- `seqlz-swap-bursts` has no `--help`: it starts sampling at once. Never run it for its usage.

## Keep the context small

Every later call pays again for what is printed now.

- Print the lines you need (`grep -n`, `sed -n`, `tail`), not whole files or logs. Send long output
  to a file and read the part that answers the question. Never read an area's file of
  `docs/explored-designs/` whole.
- Run anything longer than a few minutes in the background and get woken when it ends; no `sleep`
  loops.
- One subject per session. When one is merged and Martin turns to an unrelated one, suggest a fresh
  session with a handoff.

## Never

- Commit, publish or paste corpus contents (`corpus/`, `*.pages`, `~/seqlz-corpus/`): they hold keys
  and passwords. Counts and sizes are fine.
- Build, test or fuzz while a benchmark runs on the same machine.
- Put a Claude attribution, `Co-Authored-By` or session link into the repository or on GitHub.
- Merge without Martin's word. "Merge when green" and "do the issues" are his word.

## Writing and git

- Public text (commits, PRs, comments, docs) is in Martin's voice: read `~/gra/voice-profile-en.md`
  once per context before writing it. Result first, limitation last, numbers with hardware, no em
  dashes, `e.g.` instead of "for example". Chat replies stay in the normal register.
- Commits: `area: what changed` (`seqlz:`, `docs:`, `tools:`, `test:`), body why, how, measured;
  always `git commit -s`.
- Martin merges while you work: check the PR's state before pushing to it. If it is merged, take a new
  branch from `origin/main`.
- Subagents that edit one worktree: one at a time (shared git index).
- Worktrees: `gra -y done <name>` only for finished, merged, clean ones, never the session's own.
- Stop a parallel job by its process group (`setsid nohup ... &`, `kill -- -<pgid>`): killing only the
  parent leaves the workers running. `pgrep -f X` matches its own shell: write `[x]yz`.

## Compact instructions

Keep: the open request in Martin's words, his decisions, running jobs with their ids, uncommitted
work, what is left to clean up. Drop: finished and merged work, numbers that are in a doc, the list of
older messages, how an error was fixed.
