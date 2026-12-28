# src/zram_seqlz.c

The connection between seqlz and zram, but not the one in the kernel. This file is for the benchmarks.
They compare several compressors, and that's only fair if all of them are called in exactly the way zram
does it. So there is a small copy of zram's interface, and this file implements it for seqlz.

For zram a compressor is a struct with function pointers ([chapter 1](book:#ch-zram--zcomp)): set up the
device, create the work memory once for each CPU, then compress and decompress lots of pages. You find
all of these here.

- [`compress()`](#b40) and [`decompress_1()`](#b62) do the work for level 1.
- [`create_cctx()`](#b29) allocates the memory for writing.
- [`bench_codec_seqlz_1`](#b79) puts it all together.
- [Levels 2 and 3](#b89) also need memory for reading.

The panels below are about everything around it: how the code gets into the kernel, what zram calls
there, and how all of this is tested. You don't need them to understand the code.
@more {#ch-zram-glue--harness} The copy of zram's interface
Shortened a bit:

```c
struct bench_params {  /* struct zcomp_params: one per device */
	const void *dict;
	size_t dict_size;
	int level;
	unsigned page_size;   /* the harness runs 4 KiB and 16 KiB pages */
	void *drv_data;
	size_t allocated;     /* what the codec allocated, as the allocator hands it out */
};

struct bench_stream {  /* struct zcomp_ctx: one per CPU and direction */
	void *context;
	size_t allocated;
};

struct bench_codec {   /* struct zcomp_ops */
	const char *name;
	int (*setup_params)(struct bench_params *p);
	void (*release_params)(struct bench_params *p);
	int (*create_cctx)(struct bench_params *p, struct bench_stream *s);
	void (*destroy_cctx)(struct bench_stream *s);
	int (*create_dctx)(struct bench_params *p, struct bench_stream *s);
	void (*destroy_dctx)(struct bench_stream *s);
	int (*compress)(struct bench_params *p, struct bench_stream *s,
			const void *src, unsigned int src_len, void *dst,
			unsigned int *dst_len);
	int (*decompress)(struct bench_params *p, struct bench_stream *s,
			  const void *src, unsigned int src_len, void *dst,
			  unsigned int *dst_len);
};
```

Why are there two kinds of contexts, one for writing and one for reading? At first zram had only one for
both. But some compressors need a lot of memory for one direction and little for the other. A series of
patches from October 2026 splits them. It isn't merged yet, but the benchmarks already do it like this
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#zrams-contexts-split-into-compression-and-decompression-the-same-time-in-the-vm-the-same-memory-for-seqlz)).
@end
@more {#ch-zram-glue--port} How seqlz gets into the kernel
The kernel needs its own copy of the files, together with a Makefile, a configuration option,
documentation and tests. If somebody made this copy by hand, the two would soon be different: a bug is
fixed in one, and stays in the other. So a script writes it, `port.py`, and nobody ever changes the
copy.

| file in the tree | from |
| --- | --- |
| `include/linux/seqlz.h` | `src/linux/seqlz.h`, without the `#if`s of the levels |
| `lib/seqlz/seqlz_format.h`, `seqlz_tables.h`, `seqlz_internal.h` | `src/`, without what only the harness uses |
| `lib/seqlz/seqlz_compress.c` | `src/seqlz_compress.c`, with `seqlz_encoder.h` and `seqlz_match.h` in place |
| `lib/seqlz/seqlz_compress_literals.c`, `seqlz_decompress.c`, `seqlz_decompress_literals.c` | `src/` |
| `lib/seqlz/gen_seqlz_tables.c` | `src/seqlz_codes.c` and `tools/gen-tables/gen_seqlz_tables.c`: a program for the build machine, which writes the tables, `seqlz_tables.c`, when the kernel is built |
| `lib/seqlz/seqlz_lengths.h` | the code lengths, written in the tree by its `scripts/gen-seqlz-lengths.py` from `lib/seqlz/seqlz_counts.txt`; `src/seqlz_lengths.h` is the same file without `static` |
| `scripts/gen-seqlz-lengths.py`, `lib/seqlz/seqlz_counts.txt` | `tools/kernel-port/gen-seqlz-lengths.py` and `bench/seqlz_counts.txt` |
| `lib/seqlz/tests/seqlz_kunit.c` | `tools/kernel-port/seqlz_kunit.c`, with values from `docs/format.md` filled in |
| `lib/Kconfig`, `lib/Kconfig.debug`, `lib/Makefile`, `lib/seqlz/Makefile` | `CONFIG_SEQLZ`, and `CONFIG_SEQLZ_KUNIT_TEST` with the other KUnit tests of `lib/`; `-O3` as `lib/lz4` |
| `drivers/block/zram/backend_seqlz.[ch]`, `Kconfig`, `Makefile`, `zcomp.c` | the backend, `CONFIG_ZRAM_BACKEND_SEQLZ` |
| `Documentation/staging/seqlz.rst` | `docs/format.md`, by `format_rst.py` |
| `MAINTAINERS`, `Documentation/admin-guide/blockdev/zram.rst`, `Documentation/staging/index.rst` | an entry each |
| `arch/x86/include/asm/processor.h` | `x86-prefetcht0.patch`, unless the tree has it |
@end
@more {#ch-zram-glue--what-portpy-changes-in-the-code} What is different in the kernel's copy
Not a lot. `src/` is written like kernel code, so most files are just copied. This is on purpose,
because what's tested here should be what runs there. The differences:

- **The matcher and the encoder are put into `seqlz_compress.c`.** Here they are headers, because [the
  tests need the matcher too](seqlz_harness.c.html#b17). In the kernel there is only one user, and it's
  easier to read as a single file.
- **`seqlz_codes.c` becomes a program** that [runs when the kernel is built](#ch-codes--kernel).
- **All that's only for tests is gone.**
- **There is no `#if SEQLZ_LEVELS` any more.** Each patch of the series [has the code for its
  level](linux-seqlz.h.html#b23), and nothing else.

The script changes text, and that's fragile. If the text it looks for isn't there any more, it stops
with an error, so that it never silently writes something wrong.
@end
@more {#ch-zram-glue--what-portpy-refuses} What `port.py` refuses to write
Some things make sense in this repository, but not in the kernel. The script looks for them in each line
that it writes:

```python
{{ch15.port.harness_only}}
{{ch15.port.cpu_model}}
{{ch15.port.forbidden}}
```

`CPU_MODEL` is there because of a mistake that has already been made once. The decoder had two loops,
and it looked at the CPU's model to choose one of them. That's nothing for the kernel. New CPUs come out
all the time, and nobody would keep the list up to date. The review found it
([#152](https://github.com/martinus/seqlz/issues/152)), and with this check it can't come back.

`FORBIDDEN` is about comments. "See issue 121" doesn't help someone who reads the kernel, and neither
does a reason that's only true for one phone. So a comment has to give the reason itself.
@end
@more {#ch-zram-glue--init} The tables in the kernel
They are [made while the kernel is built](#ch-codes--kernel). The patch only has the counts and the
script, and everything else follows from that. So a reviewer can check where the numbers come from, and
doesn't have to trust {{size.tables|grp}} bytes that fell from the sky.

The finished tables are `const`. All devices and CPUs use the same ones, and if a bug anywhere in the
kernel tries to write to them, it's stopped by the memory protection. This matters, because with a
single wrong bit in there, all pages would be damaged from then on.

There is nothing to do at boot, so seqlz doesn't even have an init function.
@end
@more {#ch-zram-glue--backend} The kernel's version of this file, and its memory
It's called `backend_seqlz.c`, and is a bit shorter than what you see here. This is what happens when a
page is written or read:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 420" role="img" aria-label="The call path of a page written and a page read: zram, zcomp, backend_seqlz.c and lib/seqlz, and the two contexts per CPU that the backend allocates, with the bytes kmalloc() hands out for each.">
  <defs><marker id="ch-zram-glue-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto"><path d="M0 0 L10 5 L0 10 z" fill="currentColor"/></marker></defs>
  <g font-size="12" font-weight="600">
    <text x="263" y="18" text-anchor="middle">write a page</text>
    <text x="565" y="18" text-anchor="middle">read a page</text>
  </g>
  <g class="mut" font-size="11">
    <text x="6" y="54">zram_drv.c</text>
    <text x="6" y="125">zcomp.c</text>
    <text x="6" y="212">backend_seqlz.c</text>
    <text x="6" y="270">lib/seqlz/</text>
    <text x="6" y="336">per CPU</text>
  </g>
  <g fill="none" stroke="currentColor">
    <rect x="118" y="30" width="290" height="40" rx="3" class="fill-sheet"/>
    <rect x="420" y="30" width="290" height="40" rx="3" class="fill-sheet"/>
    <rect x="118" y="88" width="592" height="24" rx="3" class="fill-paper" stroke-dasharray="4 3"/>
    <rect x="118" y="130" width="290" height="40" rx="3" class="fill-sheet"/>
    <rect x="420" y="130" width="290" height="40" rx="3" class="fill-sheet"/>
    <rect x="118" y="188" width="290" height="40" rx="3" class="fill-sheet"/>
    <rect x="420" y="188" width="290" height="40" rx="3" class="fill-sheet"/>
    <rect x="118" y="246" width="290" height="40" rx="3" class="fill-sheet"/>
    <rect x="420" y="246" width="290" height="40" rx="3" class="fill-sheet"/>
  </g>
  <g fill="none" stroke="currentColor" marker-end="url(#ch-zram-glue-arrow)">
    <line x1="263" y1="70" x2="263" y2="87"/><line x1="565" y1="70" x2="565" y2="87"/>
    <line x1="263" y1="112" x2="263" y2="129"/><line x1="565" y1="112" x2="565" y2="129"/>
    <line x1="263" y1="170" x2="263" y2="187"/><line x1="565" y1="170" x2="565" y2="187"/>
    <line x1="263" y1="228" x2="263" y2="245"/><line x1="565" y1="228" x2="565" y2="245"/>
  </g>
  <g font-size="12" text-anchor="middle">
    <text x="263" y="47">zram_write_page()</text>
    <text x="565" y="47">zram_read_page()</text>
    <text x="414" y="104" font-size="11">zcomp_stream_get(): this CPU's stream, its mutex held for the call</text>
    <text x="263" y="147">zcomp_compress()</text>
    <text x="565" y="147">zcomp_decompress()</text>
    <text x="263" y="205">seqlz_zcomp_compress()</text>
    <text x="565" y="205">seqlz_zcomp_decompress()</text>
    <text x="263" y="263">seqlz_compress()</text>
    <text x="565" y="263">seqlz_decompress()</text>
  </g>
  <g class="mut" font-size="11" text-anchor="middle">
    <text x="263" y="63">a page not filled with one repeated word</text>
    <text x="565" y="63">read_compressed_page()</text>
    <text x="263" y="163">dst: the stream's buffer of 2 pages</text>
    <text x="565" y="163">src: in zsmalloc, or local_copy</text>
    <text x="263" y="221">wrkmem = ctx->context, params->level</text>
    <text x="565" y="221">wrkmem = ctx->context</text>
    <text x="263" y="279">its static seqlz_compress_block()</text>
    <text x="565" y="279">the decoder itself</text>
  </g>
  <g class="acc">
    <g fill="none" stroke="currentColor" marker-end="url(#ch-zram-glue-arrow)">
      <line x1="263" y1="286" x2="263" y2="309"/><line x1="565" y1="286" x2="565" y2="309"/>
    </g>
    <rect x="118" y="310" width="290" height="56" rx="3" class="fill-acc" fill-opacity="0.12" stroke="currentColor"/>
    <rect x="420" y="310" width="290" height="56" rx="3" class="fill-acc" fill-opacity="0.12" stroke="currentColor"/>
    <g font-size="12" text-anchor="middle">
      <text x="263" y="327">compression context</text>
      <text x="565" y="327">decompression context</text>
    </g>
  </g>
  <g font-size="11" text-anchor="middle">
    <text x="263" y="342">the matcher's hash table, {{size.state|grp}} bytes</text>
    <text x="263" y="357">kmalloc-8k: {{ch15.mem.cctx_gets|grp}} bytes, every level</text>
    <text x="565" y="342">decompression, {{const.MEM_DECOMPRESS|grp}} bytes</text>
    <text x="565" y="357">kmalloc-8k: {{ch15.mem.dctx_gets|grp}} bytes, levels 2 and 3</text>
  </g>
  <g font-size="12">
    <text x="118" y="390" class="acc">seqlz-1: {{ch01.cctx_kib}} KiB per CPU, seqlz-2 and seqlz-3: {{ch01.split_kib}} KiB per CPU</text>
    <text x="118" y="410" class="mut" font-size="11">without the split: one allocation for both, {{ch01.union_kib}} KiB per CPU at every level</text>
  </g>
</svg>
</div>
<figcaption>A page written and a page read, from zram to the library, and the work memory per CPU that the backend allocates when a CPU comes up, as <code>kmalloc()</code> hands it out; level 1 has no decompression context.</figcaption>
</figure>

Without the split there is only one context for both directions:

@listing tools/kernel-port/backend_seqlz.c {{ch15.backend.create.a}}-{{ch15.backend.create.b}}

**Why is a single buffer enough?** The compressor needs {{size.state}} bytes, the decompressor
{{const.MEM_DECOMPRESS}}. The simple solution is a struct with both. But that's more than 8 KiB, and
[the allocator only has fixed sizes](#ch-zram--work-memory), so the next one is 16.

But the two never run at the same time. zram has a lock for each CPU's context, and holds it for the
whole page. And neither of them remembers anything from the last page. So they can use the same memory,
and it's half as much ([#154](https://github.com/martinus/seqlz/issues/154)).
@assert const.MEM_DECOMPRESS <= size.state <= 8192 < ch15.state_plus_dctx <= 16384

And with the split:

@listing tools/kernel-port/backend_seqlz.c {{ch15.backend.split.a}}-{{ch15.backend.split.b}}

Now the two are separate, and there is nothing to share. Levels 2 and 3 need 8 KiB for each direction.
Level 1 doesn't need anything for reading, so it stays at 8.

Why does it matter at all, on a phone with several GB? It doesn't matter much. But this memory is there
for each CPU, all the time, even if the phone never swaps. And a compressor that is made to save memory
should not waste it.
@end
@more {#ch-zram-glue--backend-params} The setup in the kernel
@listing tools/kernel-port/backend_seqlz.c {{ch15.backend.head.a}}-{{ch15.backend.head.b}}

Three decisions are in here:

- **Only for systems with 4 KiB pages.** zram gives the backend whole pages, and seqlz can only do
  blocks of 4 KiB. zram's configuration already makes sure of that, and the `static_assert` checks it
  once more.
- **A dictionary is an error.** It would be easy to ignore it. But whoever sets one expects that it does
  something.
- **No level means level 2.** Any other number than 1 to 3 is an error.

You can choose the level for each device:

```text
echo "algo=seqlz level=1" > /sys/block/zram0/algorithm_params
```

`ZCOMP_RW_SPLIT` is not a macro of the kernel. `port.py` looks at the version of zram, and keeps only
the part that fits.
@end
@more {#ch-zram-glue--backend-calls} Compress and decompress in the kernel
@listing tools/kernel-port/backend_seqlz.c {{ch15.backend.pages.a}}-{{ch15.backend.pages.b}}

Almost nothing to do here, just give everything to the library. There is no prefetch for the page
either, [unlike in the benchmarks](#ch-zram-glue--prefetch).
@end
@more {#ch-zram-glue--prefetch-patch} A patch for the kernel's `prefetch()`
The decoder uses `prefetch()` to [load its tables early](#ch-dec-basics--prefetch). On x86-64 this did
nothing at all when the kernel was compiled with clang, and there was not even a warning ([the whole
story](#ch-compat--prefetch)). The kernel is built without the SSE instructions, and clang thinks that
prefetching belongs to these.

Inline assembly in seqlz would be a workaround, but only for seqlz. So there is a small patch for the
kernel itself, and everyone who uses `prefetch()` gets it:

```c
#ifdef CONFIG_X86_64
/*
 * Every x86-64 CPU has prefetcht0. Not __builtin_prefetch(): the kernel
 * builds with -mno-sse, and clang then drops the builtin without a warning.
 */
static inline void prefetch(const void *x)
{
	asm("prefetcht0 %0" : : "m" (*(const char *)x));
}
#else
```
@end
@more {#ch-zram-glue--check} What is checked before a patch is sent
`tools/kernel-port/check.sh` takes a kernel, puts seqlz into it, and then does what a reviewer or one of
the kernel's build bots would do anyway:

1. It compiles with all the additional warnings, and none is allowed.
2. It looks into the finished code: are the prefetch instructions there? With clang they [went missing
   once](#ch-zram-glue--prefetch-patch).
3. It runs `checkpatch.pl`, the kernel's own script for the coding style, and checks the documentation.
4. It compares the tables with the ones from here.
5. On arm64 it compiles for larger pages too.

All of this is done for different CPUs. Not because someone would use zram on a mainframe, but because
each finds other mistakes. On 32-bit arm a `long` is shorter, and s390 has the other byte order.

It also checks how much stack each function needs. A kernel stack is small, and it's shared with
everything that was called before. When memory is low zram is called from very deep inside, so there
might not be much left. Functions with 1024 bytes or more are an error.
@end
@more {#ch-zram-glue--kunit-tests-in-uml} Tests inside the kernel
The kernel has its own framework for unit tests, **KUnit**. And there is a way to run a kernel as a
normal program, called **UML**, User Mode Linux. Together you can run kernel tests in seconds, without a
virtual machine.

There are {{ch15.kunit.cases}} tests for seqlz. They compress and decompress pages of
{{ch15.kunit.kinds}} kinds, they damage pages, and they try pages that break exactly one rule of the
format. The numbers in the tests, e.g. the hashes of the tables, are taken from [the
specification](https://github.com/martinus/seqlz/blob/main/docs/format.md). So they check the code
against the document, and not against itself.

One detail is important for the damaged pages. Each is copied into its own piece of memory that's
exactly as long as the page. KASAN, the kernel's tool that finds wrong memory accesses, only sees it
when something is read behind the end of an allocation. If there was more room, the bug would stay
invisible.

Then there is `stress.sh`, which starts a whole kernel, lets it run out of memory, and compares each
page that comes back from the swap.
@end
@more {#ch-zram-glue--tests} The tests for this file
There are two. The first gives a dictionary to the codecs, and checks that it changes nothing. The
second checks how much memory they allocate, and that level 1 really works without a context for
reading.
@end
@more {#ch-zram-glue--fuzzing} The fuzzers, and a second decoder
A fuzzer tries random inputs, sees which ones reach new code, and changes these a bit more. Tests only
find the mistakes that somebody has thought of. A fuzzer finds the others. There are five:

- **Any bytes into the decoder.** It may say that they are wrong, but it must never touch memory that
  isn't its own.
- **Any page through both.** The same page must come out, and it must fit into two pages.
- **Any sequences into the encoder.** This one was added after [a bug that the others couldn't
  find](#ch-encoder--raw).
- **Two decoders against each other.** This is the most interesting one.
- **Valid pages, then damaged.** Random bytes are nearly always wrong right at the start, and then the
  decoder stops. This one writes pages that are correct, with everything the format allows, and breaks
  them afterwards. So it gets much deeper.

What's the second decoder for? If the encoder and the decoder have the same misunderstanding, all tests
are fine, because they fit together. So there is another decoder, `tools/seqlz-ref/seqlz_ref.c`, written
only with the specification. It's slow and simple, reads one bit after the other, and checks each rule.
When the two don't agree there is a bug in one of them, or a sentence in the specification can be
understood in two ways. In billions of inputs there was no difference
([format.md](https://github.com/martinus/seqlz/blob/main/docs/format.md#how-this-file-was-checked)).

The fuzzers run for a minute with each change, and for much longer every day.
@end
@more {#ch-zram-glue--the-same-bytes-on-a-big-endian-cpu} The same bytes on every CPU
Some CPUs store the high byte of a number first. The compressed page must still be the same, or the
hashes and tests would mean nothing there. In the beginning this didn't work at all, and on such a CPU
[no page came back correctly](#ch-compat--endian).

Now a small program compresses {{ch15.endian.runs|grp}} times and calculates a hash of everything. It
must be the same on all of them:

```text
{{ch15.endian.line}}
```

It's also quite useful for something else. When the code gets changed and the format shouldn't, just
compare this line.
@end
@more {#ch-zram-glue--ci} What runs with each change
| job | what it runs |
| --- | --- |
| `format` | `clang-format` 21.1.8 on every `.c`, `.h` and `.cpp` |
| `test` | `seqlz_test` built 3 ways: gcc debug with sanitizers, clang release, gcc release on arm64 |
| `fuzz` | `fuzz/smoke.sh 60` with ASan and UBSan, also built with only levels 1 and 2, and with MSan |
| `same-bytes` | `test/seqlz_endian.c` on x86-64, 32-bit x86 and s390x, outputs diffed; the generated tables on s390x; `test/levels.sh` with gcc and clang |
| `docs` | `tools/seqlz-ref/check.sh` and `tools/check-links.py` |
| `book` | this book, `docs/book/build.py --check` and `lint.py`; `pages` publishes it from `main` |
| `kernel-port` | `check.sh` for x86-64 (gcc), arm64, arm and s390 (clang) |
| `kunit` | the tests inside the kernel, `kunit.sh`, with KASAN and UBSan, and on arm64 with 64 KiB pages |
| `ci-ok` | the one required check |

Two traps are worth knowing, because they can happen in any project. A test program that runs *zero*
tests is successful, so the script checks that there were some. And on GitHub a required check that was *skipped*
counts as passed. So `ci-ok` always runs, and looks at the results of all the others.

::: warn What it doesn't tell you
CI only says that seqlz is correct, not that it's fast. The speed is measured separately, in a kernel in
a virtual machine and on a phone.
:::
@end

## Setting up

@@ 1-9
@anchor ch-zram-glue
zram can have a *dictionary* for each device. That's a file with typical data, and `lz4` and `zstd` can
refer to it from the first byte. For small pages this helps, as normally there is nothing at the start
of a page that could be repeated.

seqlz doesn't need one: its tables already know what a typical page looks like. Here it's ignored, in
the kernel [it's an error](book:#ch-zram-glue--backend-params).
@more {#ch-zram-glue--head} Couldn't a dictionary have better tables?
That was the idea once. Someone could train tables with the pages from their own phone, and give them to
zram. But when it was measured, this [saved too
little](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/tables.md#the-tables-on-five-new-page-populations-tables-of-their-own-12-smaller-at-level-2-07-at-level-3-kept-as-they-are).
So the tables are fixed, and this has a big advantage: a page can always be read, and nobody has to know
with which tables it was written.
@end

@@ 10-17
There is nothing to set up. It only checks the size of the pages, as the benchmarks can also use pages
with 16 KiB for the other compressors.
@more {#ch-zram-glue--setup} It wasn't always this simple
At first each device had tables of its own, more than 40 KB, and they were calculated right here. But
they were always the same. The review of the kernel's version asked why, and there was no good answer.
Now they exist [only once](#ch-zram-glue--init).
@end

@@ 18-28
Nothing to release. `destroy()` is used for both kinds of context.

## Work memory and compress

@@ 29-39
The hash table for the matcher, once for each CPU. `bench_zalloc()` doesn't just allocate. It also
counts how many bytes the kernel's allocator would really use for it, because [that's often
more](book:#ch-zram--work-memory) than what you have asked for.
@more {#ch-zram-glue--cctx} One buffer for different things
The hash table has {{ch17.hash_slots}} entries with 2 bytes. When the matcher is done, nobody needs them
any more. So [levels 2 and 3](#ch-literals-enc--in-place) use the same memory again for the literals.
@assert ch17.hash_slots * 2 == size.state and size.state >= 4096
@end

@@ 40-54
@anchor ch-zram-glue--fast
`dst_len` is used for two things, as zram wants it. On the way in it's the size of the buffer, on the
way out it's the size of the page.

@@ 55-61
zram's function has no parameter for the level, so there is one for each.

@@ 62-78
Level 1 doesn't have coded literals. The decoder can take them [directly from the compressed
page](book:#ch-decode--paths) and doesn't need a buffer, so it gets `NULL`. Should there be a page with
coded literals from another level, it returns an error.

`bench_prefetch_page()` tells the CPU to load the page now, as it's needed in a moment. In the kernel
this isn't done, so be careful when you compare these numbers with the ones from the kernel.
@more {#ch-zram-glue--prefetch} Is it a good idea to prefetch the whole page?
@listing bench/kernel_codecs/zram_codec.h {{ch15.prefetch_page.a}}-{{ch15.prefetch_page.b}}

A CPU notices when memory is read from front to back, and loads the next part on its own. But the
decoder reads in many places at once: the literals, the sequences, and with coded literals 8 streams. So
it could help to tell it in advance.

It was tried in the kernel. For the compressed page it was clearly faster, for `lz4` as well
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#zram-prefetch-the-compressed-data-before-decompression)).
But this would be a change in zram, and not in seqlz.

For the page that is *written*, it didn't help. On the phone's large core it even made things slower
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/phones.md#7-the-phones-module-did-not-prefetch-the-compressed-data-23-µs-faster-warm-reads-on-the-a55)).
@end

@@ 79-88
What zram gets to see. There is no `create_dctx`, so there is no memory for reading.

## Levels 2 and 3

@@ 89-99
Coded literals can't be used directly. All of them are decoded into this buffer first, and then the page
is put together from there. At level 3 the page's own table is in there as well.
@more {#ch-zram-glue--fast-lit} Why 16 bytes more than a page?
The decoder always copies 16 bytes, even if it needs only one, because [this is
faster](book:#ch-dec-basics). So behind the last literal there must be something that can be read.

In total it's {{const.MEM_DECOMPRESS|grp}} bytes, and together with the hash table
{{ch15.mem.split_gets|grp}} for each CPU, which is still less than `lz4` takes.
@end

@@ 100-113
Two more small functions for the levels.
@more {#ch-zram-glue--level-3} Doesn't level 3 need more memory?
It has a lot more to remember: the literals as differences, a table, and where the literals were in the
page. But at each point some buffer is just not in use. The [records](#ch-encoder--records) are in the
output buffer behind the page, and the [rest](#ch-literals-enc--the-work-memory) goes into the hash
table's memory. When there isn't enough room it still works, only without the deltas.
@end

@@ 114-125
The same function for both levels. Each page says in its header what it is, so it can read all of them,
level 1 too.

@@ 126-148
And two more entries for zram.
