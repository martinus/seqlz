# `src/linux/`: the kernel's headers outside the kernel {#ch-linux}

The files of `src/` are kernel code. They say `u8`, `get_unaligned_le64()` and `prefetch()`, and include
`<linux/types.h>` and others for it. In a kernel that just works. But you do not want to boot a kernel
for each test, benchmark or fuzzer run. So how does a normal program compile this code?

One way is to write the code for userspace, and to convert it into kernel code with macros or a script.
seqlz had this at first. The other way is to leave the code as it is, and to give userspace the few
headers it is missing. These are the {{ch00.linux_files}} small files of `src/linux/`,
{{ch00.linux_lines}} lines in all. A userspace build passes `-Isrc`, and so `#include <linux/types.h>`
finds the stand-in. A kernel build finds the real one. The advantage: what the tests run is the same code the kernel gets. The kernel does the same for its own tools, in `tools/include/`.

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 196" role="img" aria-label="The same codec files compile against the kernel's headers in a kernel build and against the files of src/linux/ in userspace">
<defs><marker id="linux-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto"><path d="M0 0 L10 5 L0 10 z" fill="currentColor"/></marker></defs>
<rect class="fill-acc" x="250" y="14" width="220" height="50" rx="4" stroke="currentColor"/>
<text x="360" y="35" font-size="12.5" text-anchor="middle" class="on-fill" font-weight="700">the codec, src/*.c</text>
<text x="360" y="52" font-size="11" text-anchor="middle" class="on-fill">#include &lt;linux/types.h&gt;</text>
<line x1="300" y1="66" x2="190" y2="106" stroke="currentColor" marker-end="url(#linux-arrow)"/>
<line x1="420" y1="66" x2="530" y2="106" stroke="currentColor" marker-end="url(#linux-arrow)"/>
<rect class="fill-paper" x="30" y="110" width="290" height="50" rx="4" stroke="currentColor"/>
<text x="175" y="131" font-size="12" text-anchor="middle">the kernel's own headers</text>
<text x="175" y="148" font-size="11" text-anchor="middle">zram, a virtual machine, a phone</text>
<rect class="fill-paper" x="400" y="110" width="290" height="50" rx="4" stroke="currentColor"/>
<text x="545" y="131" font-size="12" text-anchor="middle">src/linux/*.h</text>
<text x="545" y="148" font-size="11" text-anchor="middle">tests, benchmarks, fuzzers, tools</text>
<text x="175" y="180" font-size="11" text-anchor="middle">in a kernel</text><text x="545" y="180" font-size="11" text-anchor="middle">in userspace</text>
</svg>
</div>
<figcaption>One source, two sets of headers with the same names.</figcaption>
</figure>

`src/linux/` also has `seqlz.h`. This one is real kernel code, the interface of the codec, and has [its
own notes](#f-linux-seqlz-h). None of the others is part of the kernel's copy.

If you are only interested in how the codec works, you can skip the rest of this chapter. The most
useful sections are [`prefetch()`](#ch-compat--prefetch) and [byte order](#ch-compat--loads).

## Types {#ch-compat--top}

@listing src/linux/types.h 1-26

Each file defines only what the codec needs. The comment in the middle is the rule for all of them: no
macro may be called `bool` or `NULL`. The tests are C++ and include these headers too, and there such a
macro would break other code.

### Why some headers include their own name {#ch-compat--userspace}

Now there is a problem. The C library has files with the names `linux/types.h` and `linux/errno.h` as
well, and uses them itself: `<errno.h>` of glibc includes `<linux/errno.h>`. With `-Isrc` it finds ours,
and that one has only the few error codes seqlz needs.

The solution is `#include_next`. It includes the *next* file of the same name in the search path, so the
stand-in first brings in the original, and then adds what is missing.

@listing src/linux/errno.h 1-19
@listing src/linux/stddef.h 1-17

Sometimes there is no next file. The benchmarks also compile the codec with the flags of the kernel,
because with normal flags the compiler would use SSE registers, which the kernel does not allow, and we
would measure code that never runs like this. These flags hide the headers of the C library. This is
what `__has_include_next()` is for.

## Attributes {#ch-compat--attributes}

@listing src/linux/compiler_types.h 1-21
@listing src/linux/compiler.h 1-7

::: why What the codec uses them for
`__always_inline` is for small helpers in a hot loop. There a call would cost more than the work it
does, and the compiler does not always see it that way. `noinline` is the opposite, and at first looks
strange in fast code. It is for functions that are large or rare: when the compiler inlines them, their
variables take away registers from the loop around them, also when they are not called ([an
example](#ch-literals-dec--main)). `__cold` says that a function is rarely needed, so its code can be
somewhere else.
:::

## `static_assert()`, exports and the module

@listing src/linux/build_bug.h 1-16

The kernel's `static_assert()` works without a message, the one of C11 does not. This macro uses the
condition itself as the message.

@listing src/linux/export.h 1-8
@listing src/linux/module.h 1-11

A normal program has no modules and nothing to export. So these macros have to do nothing, but they
still have to be valid C with a semicolon after them. A second declaration of the same function is such
a nothing, and so is an assertion that is always true. [The kernel's export](#ch-zram-glue--api) says
what they do in a kernel.

## The cache line, and an old kernel {#ch-compat--kernel}

@listing src/linux/cache.h 1-7

This number decides how many prefetches are sent, and never the result. If it is wrong, seqlz is only
slower. That can really happen:

### 64 or 128 bytes a line {#ch-compat--cache-line}

The test phone has Linux 4.14, and this kernel says that a cache line has 128 bytes on arm64. This was
chosen to be safe on any arm64 CPU. But the cores of this phone have lines of 64 bytes. The decoder
[prefetches its tables](#ch-dec-basics--prefetch) one line after the other, so with 128 it would skip
every second one, and half of the token table would arrive late. New kernels say 64.

So the module for the phone corrects it, but only for the code of the codec, as the kernel uses the same
constant for the alignment of its own structures:

@listing tools/zram-phone/compat/seqlz_4_14_cache.h 1-21

A few other names did not exist yet in 2017. They are filled in here, also only for the phone:

@listing tools/zram-phone/compat/seqlz_4_14.h 1-35
@listing tools/zram-phone/compat/linux/unaligned.h 1-3

## `prefetch()` {#ch-compat--prefetch}

@listing src/linux/prefetch.h 1-23

This is the only inline assembly in `src/`, and it is only in the userspace build. Why is it needed,
when gcc and clang both have `__builtin_prefetch()`?

The instruction is `prefetcht0`. It came with SSE, although it uses no SSE register. The kernel is
compiled without SSE. gcc then still emits the instruction. clang does not, and it does not tell you
either: the prefetch is just gone. The code is correct, all tests pass, and the slowest reads take 24%
longer
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/kernel.md#a-kernel-built-with-clang-dropped-the-decoders-prefetches-fixed-p99-back-at-gccs)).

A kernel built with clang has the same problem, and not only for seqlz. So the fix belongs into the
kernel, and there is a small patch for it, `tools/kernel-port/x86-prefetcht0.patch`. The header here
does the same, so that the benchmarks measure what a kernel with the patch runs. So that it does not get
lost again, a test disassembles the decoder and looks for the instruction
(`cmake/check_prefetch.cmake`).

[Chapter 3](#ch-cpu--prefetch) shows what a prefetch is good for.

::: try See it yourself
```c
#include <linux/prefetch.h>
void pf(const unsigned char *p)  { prefetch(p + 64); }
void pfb(const unsigned char *p) { __builtin_prefetch(p + 64); }
```
`clang -O2 -mno-sse -Isrc -S -o - pf.c` gives `prefetcht0 64(%rdi)` for `pf()`, and nothing but `retq`
for `pfb()`. gcc emits `prefetcht0` for both.
:::

## Small functions {#ch-compat--min}

@listing src/linux/minmax.h 1-11

This is a function and not a macro, because a macro `min` would also replace the `min` in `std::min` in
the C++ tests.

@listing src/linux/bits.h 1-8
@listing src/linux/limits.h 1-18
@listing src/linux/math64.h 1-16

`div_u64()` looks like it does nothing. On a 64-bit CPU this is right. On a 32-bit one there is no
instruction for dividing a 64-bit number, and the compiler calls a helper function from its runtime
library. The kernel does not have this library, so it would not link. In the kernel the function of the
same name avoids that. The codec needs only one such division, [in level
3](#f-seqlz_compress_literals-c-l3).

@listing src/linux/swab.h 1-24
@listing src/linux/string.h 1-20

## Byte order at any address {#ch-compat--loads}

@listing src/linux/unaligned.h 1-24
@listing src/linux/unaligned.h 25-59

These functions solve two problems at once.

**Any address.** The codec reads 8 bytes from wherever it is in the page, and this is mostly not a
multiple of 8. In C you must not cast such a pointer to `u64 *`, this is undefined behaviour. A
`memcpy()` into a variable is always allowed. It looks slow, but the compiler knows what it does, and
makes a single load of it.

**Any CPU.** The bytes `01 02 03 04` are a different number on a little-endian and on a big-endian CPU.
The format has to be the same on both, so each load says which order it means. When it is the CPU's own
order, this costs nothing, and otherwise one instruction.

### Why each load has to name its order {#ch-compat--endian}

It is easy to think that the order only matters where the format is read. The matcher e.g. just compares
bytes, and it should not matter in which order. Until 5th October 2026 several places loaded in the
CPU's own order. On s390x, which is big endian, not a single page could be decompressed. The matcher
shows why: it finds out *how many* bytes are equal by counting zero bits from the low end, and this is
only right when the first byte is at the low end.

Since then a test compresses {{ch05.endian_pages}} pages on three architectures in CI, and the result
has to be the same, byte for byte (`test/seqlz_endian.c`).

@listing src/linux/unaligned.h 60-81

### Which order is used where {#ch-compat--users}

| order | the first byte is | good for | used by |
| --- | --- | --- | --- |
| little endian | in the low bits | finding the first byte that is different, repeating a short pattern | the matcher, the copy of matches with a short offset |
| big endian | in the high bits | reading a bitstream that has its [most significant bit first](#ch-compression--msb): the next bit is always the top one | the bit readers for sequences and literals |

Some small numbers in the header are little endian too, the count of the literals and the sizes of the
streams. There it is only a convention.

### Turning a bitstream around {#ch-compat--reverse}

The encoder uses both orders in one line. It writes the bitstream from the end of the buffer towards the
front, so in the end all bytes are in the wrong order ([why it does that](#ch-encoder--layout)). To turn
them around, it loads 8 bytes as little endian and stores them as big endian. This reverses 8 bytes with
3 instructions, a load, a `bswap` and a store.

This program does it with 8 bytes:

```c
#include <stdio.h>
#include <linux/unaligned.h>

int main(void)
{
	/* the bitstream 11 22 ... 88, as the encoder left it: backwards */
	static const u8 buf[8] = { 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11 };
	const u8 *end = buf + sizeof(buf);
	u64 v = get_unaligned_le64(end - 8);
	u8 out[8];
	int k;

	put_unaligned_be64(v, out);
	printf("loaded  0x%016llx\nwritten", v);
	for (k = 0; k < 8; k++)
		printf(" %02x", out[k]);
	printf("\n");
	return 0;
}
```
@program ch05-reverse

It prints:

@output ch05-reverse
