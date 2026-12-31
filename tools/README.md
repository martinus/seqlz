# Tools

Everything around the codec that is not the harness in `bench/`: collecting pages, checking the
format, measuring in a kernel and on a phone, and drawing the results. Programs have a directory of
their own, scripts are at the top. The commands are in [docs/measuring.md](../docs/measuring.md).

| tool | what it does |
| --- | --- |
| [`collect/`](collect) | the page collectors: `seqlz-collect-resident` samples resident memory, `seqlz-import-raw` turns a `dd` of a zram device into a corpus, `seqlz-split-corpus` and `seqlz-sample-corpus` split it and draw samples |
| [`seqlz-ref/`](seqlz-ref) | two decoders written from [docs/format.md](../docs/format.md) alone, slow on purpose, in Python and in C. The tests and the fuzzers check `seqlz_decompress()` against the C one, and `check.sh`, run by CI, checks the spec's table hashes and decodes pages `src/` compressed with the Python one |
| [`format-check/`](format-check) | step 1 of [docs/format-check.md](../docs/format-check.md): `cleanroom.sh <role> <dir> <model>` runs one clean-room agent in podman, with only [docs/format.md](../docs/format.md) (or the kernel's copy), the tables and its brief, which `make_room.py` puts in its room; `audit.py` lists its tool calls and marks those that may reach outside the room; `trial-brief.md` tests the room; `runs/` holds each round's questions, audits and the runner's notes; `cleanroom/` the last round's code and lists, which `fuzz/seqlz_diff_fuzz.c` and `fuzz/seqlz_gen_fuzz.c` build; `all_decoders.c` (`seqlz-all-decoders`, step 4), `writer_items.py`, how often W's blocks have each item of step 5's list (step 5), `reject-sites.md` (step 8), `mutants.py` (step 9), `claims.py` and `measure_claims.py`, which counts on pages what the tables cannot tell (step 10), and `cross.sh` (step 11, the rule pairs too with `DOCTEST_SRC`) |
| [`gen-tables/`](gen-tables) | `gen-tables.sh <out.c>` writes the codec's codes and decode tables as C, `seqlz_tables.c`, which every build of `src/` compiles: it builds `gen_seqlz_tables.c` with `src/seqlz_codes.c` and the code lengths for the build host, and runs it. CMake runs it, and so do the scripts that build `src/` without CMake |
| [`kernel-port/`](kernel-port) | the codec as the kernel would have it, see [below](#kernel-port) |
| [`samecode/`](samecode) | `samecode.sh` builds the kernel copy of two revisions or worktrees with gcc and clang for x86-64 and clang for arm64, and names the functions whose machine code differs, for a refactor that should not change it. The phone's module, built from `src/` with NDK r21e's clang 9, is not in it |
| [`zram-vm/`](zram-vm) | `run.sh` builds a kernel with seqlz as a zram backend, boots it in a VM, and measures zram's reads and writes, or with `MODE=swap` the whole page fault; with `VARIANTS` other builds of the codec as backends of their own in the same kernel; with `wkdm` in `ALGOS` Apple's C version of WKdm as backend `wkdm`, downloaded from xnu and checked by SHA-256, not in this repository; `variants.py` gives each variant against its base, in µs and %, next to a copy of the base. `MODE=folio` swaps with folios of 4, 16 and 64 KiB, `folio.py` prints its table |
| [`zram-build/`](zram-build) | a kernel build in a VM short of memory with zram as its only swap, on each codec in turns: `run.sh` builds the kernel with `kernel-port/`'s seqlz and boots a VM per run, `init.sh` is its init, `summary.py` gives the mean and the range per codec. With `JOB=` instead of the kernel build a search server (`search.py`) or a browser with many tabs (`tabs.js`, pages from `pages.sh`). Needs no page dump. `DUMP=<file>` keeps the pages that are in zram during a job, for a corpus without private data |
| [`zram-phone/`](zram-phone) | zram's writes and reads in the Mi 9T's own Linux 4.14: `build.sh` makes a module of the codec for that kernel (`OPT` and `ALIGN` for other flags), with the phone's symbol CRCs (`crcs.py`, `patch_versions.py`), `run.sh` runs `zramphone` on each codec alone, in turns, logs the clocks and temperatures around every run and can fix the memory's clocks and stop Android, `summary.py` gives the mean and the range per codec. `glue-pad.patch` and `glue-slow.patch` give `seqlz` the bytes or the time of `zstd`. The module prefetches the page's compressed data before the decoder, as the kernel's backend does, `pf=0` switches it off. With `WCOLD` it also times writes after other data were read. `zstd-page/` is `zstd` 3 with the tables zram gives it since Linux 6.12, and `build-new.sh` in it the whole `lib/zstd` of a current kernel tree, `energy/` measures the battery's energy per page, `cap/` samples the pages the codec gets inside a real workload for a corpus, `timer/` a module that times a codec inside a real workload, per core and caller. `prefetch/` is the phone's zram as a module with prefetches of the compressed data |
| [`prefetch-vm/`](prefetch-vm) | where `kernel-port/x86-prefetcht0.patch` helps: `run.sh` builds a kernel tree with and without it, with clang, and times system calls whose kernel paths call `prefetch()` in a VM, the two kernels in turns: the CPU time clocks, `getcwd()`, UDP and TCP on `lo`, `null_blk` with `pread()` and polled io_uring. `CC=gcc` is the control, where both kernels have the same prefetches |
| [`swap-fault/`](swap-fault) | the whole page fault on a running Linux as root, e.g. a rooted phone |
| [`phone-apps/`](phone-apps) | the app launch test on a rooted Android phone: 24 apps in turn, offline, zram on each codec with the same disksize, a reboot before every run; with `NBR=1`, `nbr.py` prints how many neighbouring pages come back from swap together, with `TM=1` `zram-phone/timer/` times the codec, `LITTLE=1` switches the big cores off, and with `POWER=1` `power.py` gives the energy from the battery's gauge. `analyze.py` gives a table of the runs, `compare.py` the codecs against each other over one or more series, with p values, `ram.py` how much more RAM a codec needs to do what another one does |
| [`phone-dump/`](phone-dump) | zram dumps of a rooted phone in use: `session.sh` reboots it, runs `workload.sh` (browsers, videos, maps, the camera, documents, `monkey`) and writes the zram device; `swapmap` gives every page its process and mapping, `attribute.py` puts them into the corpus |
| [`android-emu/`](android-emu) | a zram dump from the Android 17 emulator, with 4 KiB or simulated 16 KiB pages: its apps in turn while `hog` holds the RAM |
| [`swap-bursts/`](swap-bursts) | `seqlz-swap-bursts`: samples `pswpin`, groups the swap-ins into bursts, and gives `r`, the reads per write of the score |
| [`seqlz-bound/`](seqlz-bound) | per kind of field the bits a dump's pages take, next to their entropy, layouts of the offset classes priced on real sequences, `OWN` with a code by the symbol before, priced on level 3's descriptions (`owndump.c`, `own_context.py`), and a second and third repeat offset priced on the sequences of any level (`seqsrep.c`, `reps.py`) |
| [`seqlz-branches/`](seqlz-branches) | which branches of the decoder mispredict on pages it sees once, as in a swap-in: `perf stat` per decode, and the mispredicted branches by source line from the CPU's branch records |
| [`seqlz-worst/`](seqlz-worst) | the worst case: `seqlz-worst` counts the instructions of every page of a corpus and writes made-up pages that are slow, `cost_fuzz.c` searches for slower ones, also for `lz4`, `lzo-rle` and `zstd`; the level is `--level` and `COST_LEVEL`, 2 by default, or one of the targets `seqlz_1` to `seqlz_3` with kernel flags. The slowest pages found are in [`seqlz-worst/pages/`](seqlz-worst/pages) |
| [`seqlz-compress/`](seqlz-compress) | `compress.c`: writes each 4 KiB page file compressed at each level, `<page>.1` to `<page>.3`, each decoded again first; for checking a byte count in the docs, and for `seqlz-ref/check.sh` |
| [`check-links.py`](check-links.py) | every relative link and `#anchor` in the Markdown files must resolve, run by CI |
| [`pc-bench.sh`](pc-bench.sh) | the PC's clock for stable measurements: `sudo tools/pc-bench.sh set` turns boost off and fixes CPU 2 at 4.5 GHz, `restore` sets it back, `show` prints it |
| [`your-dump.sh`](your-dump.sh) | the table of [docs/why.md](../docs/why.md) on a zram dump of your own: `zram-vm/run.sh` as swap with `lz4`, `lzo-rle`, `zstd` 3 and the three levels, then `seqlz-score` |
| [`swap-cost.py`](swap-cost.py) | the number that a change of the codec is judged by, [docs/swap-cost.md](../docs/swap-cost.md): tests the rules, builds `main` twice and the change, and compares them in userspace (`quick`) or as swap in a kernel VM (`final`) |
| [`quick-bench.sh`](quick-bench.sh) | the fast benchmark for trying out a change: exact sizes on the whole corpus, times on a sample of 20 000 pages in 5 processes |
| [`bench-dict.sh`](bench-dict.sh) | trains a dictionary on one dump and measures every codec with and without it on another |
| [`plot-codecs.py`](plot-codecs.py) | memory against time, from the logs of `zram-vm/run.sh` |
| [`plot-swap-fault.py`](plot-swap-fault.py) | the same for the whole page fault, from `zram-vm/run.sh` with `MODE=swap` and from `swap-fault/` |
| [`phone-cores.sh`](phone-cores.sh) | the codecs on the cores of a phone over `adb`, in userspace and without root: each codec alone in its own process, pinned to one core, in rounds; cleans up the phone after |
| [`plot-cores.py`](plot-cores.py) | memory against the time to write and to read cold, one panel per core and direction, from the log of `phone-cores.sh` |
| [`plot-readme.py`](plot-readme.py) | the README's chart: the three levels against `lz4`, `lzo-rle` and `zstd` 3 and the hull of them, the mean over several `seqlz-score` outputs of `zram-vm/run.sh` logs |
| [`plot-zstd-levels.py`](plot-zstd-levels.py) | `seqlz-2` against `zstd` at each level, from `zram-vm/run.sh` logs with `MODE=swap` and `zstd:<level>` codecs |
| [`plot-short-of-memory.py`](plot-short-of-memory.py) | the README's two charts of the tests short of memory: the app launches and zram's memory from `phone-apps/run.sh`'s results, or the jobs from `zram-build/run.sh`'s logs, the mean as a bar and a dot per run |
| [`plot-levels.py`](plot-levels.py) | the levels against `lz4` and `zstd` 3 on the Mi 9T, one panel per core, from `zram-phone/run.sh` and the sizes of `seqlz-bench-interleaved --no-timing` |
| [`plot-devices.py`](plot-devices.py) | memory against time on several CPUs, one row per CPU |
| [`plot-speed.py`](plot-speed.py) | a chart of [docs/why.md](../docs/why.md#3-what-it-buys): cycles in a hot loop, and write, cold read and memory in the kernel VM |
| [`retrain-tables.py`](retrain-tables.py) | seqlz's tables trained again: the counts, their literal tables in the committed order, `src/seqlz_lengths.h` and the tables' SHA-256 in `docs/format.md`, in one step |

The plot scripts need `matplotlib` and the Noto Sans font.

## kernel-port

- `port.py <linux tree>` writes the codec into a Linux tree: `lib/seqlz/`, whose tables a host program,
  `gen_seqlz_tables.c` of `gen-tables/`, builds when the kernel is built, `include/linux/seqlz.h` with
  `seqlz_compress()` and `seqlz_decompress()`, Kconfig, a zram backend `seqlz` without the experiments
  of `zram-vm/`, `docs/format.md` as `Documentation/staging/seqlz.rst` (`format_rst.py`), and the counts
  of `bench/seqlz_counts.txt` with `gen-seqlz-lengths.py`, which makes the code lengths from them.
  `gen-seqlz-lengths.py --extern` writes `src/seqlz_lengths.h`.
- `check.sh`, run by CI for x86-64, arm64, 32-bit arm and big-endian s390, builds that in a copy of a
  tree with W=1, compares the generated tables with the ones of `gen-tables/`, and runs checkpatch and
  kernel-doc on it.
- `kunit.sh` runs the KUnit tests `port.py` writes, `lib/seqlz/tests/seqlz_kunit.c`, in UML; CI runs
  them with KASAN and UBSan.
- `stress.sh` boots that kernel with KASAN, lockdep and UBSan in VMs: the corpus written to zram
  against the model's memory, read back also into a page others write to, swap thrash with every page
  compared, the zram selftests.
- `zcomp-split.sh` applies zram's series that splits the contexts into compression and decompression
  to a tree; `port.py` then writes the backend in that form.
- `series.sh` writes the series with `git format-patch --base`: the x86 prefetch patch, `lib/seqlz/` in
  one patch per level (`port.py --levels`), its KUnit tests and zram's backend, each patch built and
  checked with checkpatch by itself, the changelogs from `kernel-port/series/`.
