# What zram asks of a codec {#ch-zram}

Most compressors are written for files: large inputs, read from start to end, and it does not matter
much which byte is needed first. zram is a different customer. It hands over one memory page at a time, 4096
bytes, and when it wants one back, a program is standing still until it has it. It does not pay for the bytes
a codec saves but for the size of the slot the result fits into. It takes the codec's working memory from
every CPU of the machine for good. And it runs all of this inside the kernel, where a wrong write does not
crash a program but the whole system.

Each of these facts decides something in seqlz. This chapter goes through them one after the other, and
[the table at its end](#ch-zram--consequences) has what each one leads to.

## Swap that never leaves RAM {#ch-zram--swap}

The kernel manages memory in **pages** of 4096 bytes. When RAM runs short, it looks for pages that nobody
used for a while and takes them away from their programs. That is called **reclaim**. A page that came
from a file is easy: the kernel drops it, the file still has the contents. But what a program put on its heap or
stack exists nowhere else, so it has to be saved first, to **swap**. That used to be a partition of a disk. When
the program touches such a page again, the CPU finds no memory behind the address and raises a **page
fault**. The kernel stops the program, reads the page back, and lets it continue as if nothing had
happened.

**zram** is a swap device without a disk: it compresses each page and keeps the result in RAM. That sounds
like a bad deal at first, as the goal was to free RAM. But the pages of real programs are full of zeros,
pointers and repeated structs, and they shrink to a quarter or a third. So three or four pages fit where one was
before, and getting one back takes a few microseconds instead of a disk access. Most Android phones swap to zram, and so
do several Linux distributions, e.g. Fedora.

The kernel cannot know which page a program will touch next, so it needs each page back alone. That is
why zram **compresses every page on its own**. This is the first fact, and the hardest one for a
compressor. All methods of compression are about finding what repeats, and with 4096 bytes there is little to
repeat. Also, whatever a compressor writes at the start of its output to describe its codes is paid
for once per page. `zstd` does that, and on a page this description is a considerable part of the result
([chapter 2](#ch-compression--formats) has the bytes).

## Writing happens in the background, reading while somebody waits {#ch-zram--path}

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 330" role="img" aria-label="A page goes from a program through reclaim and zram's compression into a zsmalloc slot; on a page fault it comes back through decompression while the program waits.">
  <text x="10" y="18" font-size="12">swap-out: often in the background (kswapd), sometimes a task in direct reclaim waits</text>
  <g fill="none" stroke="currentColor" stroke-width="1.2">
    <rect x="10" y="30" width="124" height="60" rx="4" class="fill-sheet"/>
    <rect x="154" y="30" width="124" height="60" rx="4" class="fill-sheet"/>
    <rect x="298" y="30" width="124" height="60" rx="4" class="fill-sheet"/>
    <rect x="442" y="30" width="124" height="60" rx="4" class="fill-sheet"/>
    <rect x="586" y="30" width="124" height="60" rx="4" class="fill-sheet"/>
    <line x1="134" y1="60" x2="150" y2="60"/><path d="M150,56 L154,60 L150,64" />
    <line x1="278" y1="60" x2="294" y2="60"/><path d="M294,56 L298,60 L294,64" />
    <line x1="422" y1="60" x2="438" y2="60"/><path d="M438,56 L442,60 L438,64" />
    <line x1="566" y1="60" x2="582" y2="60"/><path d="M582,56 L586,60 L582,64" />
  </g>
  <g font-size="11" text-anchor="middle">
    <text x="72" y="50">page of a program</text><text x="72" y="66">4096 bytes,</text><text x="72" y="80">not used lately</text>
    <text x="216" y="50">reclaim</text><text x="216" y="66">picks the page,</text><text x="216" y="80">writes it to swap</text>
    <text x="360" y="50">zram_write_page()</text><text x="360" y="66">one value only?</text><text x="360" y="80">keep the value</text>
    <text x="504" y="50">the codec</text><text x="504" y="66">compresses into</text><text x="504" y="80">a 2-page buffer</text>
    <text x="648" y="50">zs_malloc()</text><text x="648" y="66">a slot of the</text><text x="648" y="80">size class</text>
  </g>
  <g font-size="11">
    <line x1="504" y1="90" x2="504" y2="104" stroke="currentColor" fill="none"/>
    <text x="504" y="117" text-anchor="middle">3625 bytes or more: stored raw, 4096</text>
  </g>
  <g fill="none" stroke="currentColor" stroke-width="1.2">
    <line x1="648" y1="90" x2="648" y2="140"/><path d="M644,136 L648,140 L652,136"/>
    <rect x="154" y="140" width="556" height="40" class="fill-paper"/>
    <rect x="160" y="148" width="40" height="24" class="fill-sheet"/>
    <rect x="204" y="148" width="72" height="24" class="fill-sheet"/>
    <rect x="280" y="148" width="28" height="24" class="fill-sheet"/>
    <rect x="312" y="148" width="96" height="24" class="fill-sheet"/>
    <rect x="412" y="148" width="56" height="24" class="fill-sheet"/>
    <rect x="472" y="148" width="40" height="24" class="fill-sheet"/>
    <rect x="516" y="148" width="64" height="24" class="fill-sheet"/>
    <rect x="584" y="148" width="40" height="24" class="fill-acc" fill-opacity="0.35"/>
    <rect x="628" y="148" width="76" height="24" class="fill-sheet"/>
  </g>
  <text x="10" y="158" font-size="11">zsmalloc pool,</text>
  <text x="10" y="172" font-size="11">compressed pages</text>
  <g class="acc">
    <g fill="none" stroke="currentColor" stroke-width="1.6">
      <line x1="504" y1="180" x2="504" y2="206"/><path d="M500,202 L504,206 L508,202"/>
      <rect x="10" y="210" width="124" height="60" rx="4" class="fill-sheet"/>
      <rect x="154" y="210" width="124" height="60" rx="4" class="fill-sheet"/>
      <rect x="298" y="210" width="124" height="60" rx="4" class="fill-sheet"/>
      <rect x="442" y="210" width="124" height="60" rx="4" class="fill-sheet"/>
      <rect x="586" y="210" width="124" height="60" rx="4" class="fill-sheet"/>
      <line x1="134" y1="240" x2="150" y2="240"/><path d="M150,236 L154,240 L150,244"/>
      <line x1="278" y1="240" x2="294" y2="240"/><path d="M294,236 L298,240 L294,244"/>
      <line x1="422" y1="240" x2="438" y2="240"/><path d="M438,236 L442,240 L438,244"/>
      <line x1="566" y1="240" x2="582" y2="240"/><path d="M582,236 L586,240 L582,244"/>
    </g>
    <g font-size="11" text-anchor="middle">
      <text x="72" y="230">the program</text><text x="72" y="246">touches the page:</text><text x="72" y="260">a page fault</text>
      <text x="216" y="230">swap-in</text><text x="216" y="246">the kernel asks</text><text x="216" y="260">zram for it</text>
      <text x="360" y="230">zram_read_page()</text><text x="360" y="246">one value or raw:</text><text x="360" y="260">no codec</text>
      <text x="504" y="230">read the slot</text><text x="504" y="246">compressed bytes,</text><text x="504" y="260">mostly cold</text>
      <text x="648" y="230">the codec</text><text x="648" y="246">decompresses into</text><text x="648" y="260">the page, done</text>
    </g>
    <text x="10" y="294" font-size="12">swap-in: the task that touched the page waits for every step of this row</text>
  </g>
  <text x="10" y="318" font-size="11">The function names are those of drivers/block/zram/zram_drv.c, mainline Linux of September 2026.</text>
</svg>
</div>
<figcaption>A page's way into zram and back: writing is often done in the background, reading always with a program waiting.</figcaption>
</figure>

**On the way out**, zram first looks whether the page is one 8-byte value over and over, e.g. all zeros. Then
it just remembers the value, and no codec is involved. Every other page goes through the codec, into a
buffer that has room for 2 pages, because a page can also get larger. If the result is almost as large as the page, zram throws it away
and keeps the page as it is. Everything else goes into a slot of the allocator, zsmalloc.

**On the way back**, zram finds the slot, and the codec fills the page.

The two directions are not equal. Most pages are swapped out by `kswapd`, a kernel thread that reclaims in
the background, and nobody notices if it takes a microsecond longer. Only when memory runs out faster than
`kswapd` can free it, a program that asks for memory has to reclaim itself and wait. Reading is
different: a page is read back inside a page fault, always, and the program that touched it stands still
until the last byte is there. So for the same number of microseconds, reading hurts more than writing.

There is a second difference, and it is easy to miss. The page was swapped out *because* nobody used it. So its
compressed bytes are in none of the CPU's caches when it is needed again, and neither are, most of the time, the
tables of the decoder. Every first access to them goes to RAM and takes about as long as 1000 instructions. A
benchmark that decodes the same page in a loop never sees this, as after the first round everything is in the
cache. What counts for zram is the **cold read**, and the decoder of seqlz has several parts that only make
sense when you think of a cold cache. [Chapter 3](#ch-cpu--cache) comes back to it.

::: measured The codec is only half of a swap-in
A swap-in is more than decompression: the CPU enters the kernel, the kernel finds the swap entry, gets a free page
and maps it. In a virtual machine on a Ryzen 9 7950X this fixed part was about as long as the
decompression by seqlz, 6th October 2026. So a decoder that takes 40% longer makes the whole swap-in only about 20% longer
([explored-designs.md, "The whole page fault"](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/page-fault.md#the-whole-page-fault-the-kernels-part-is-the-same-for-every-codec-the-gap-to-lz4-about-halves)).
This also works against us: however fast the decoder gets, that half stays.
:::

## Saved bytes count only when the slot gets smaller {#ch-zram--size-classes}

zram has to store pages of all lengths, and it uses an allocator made for that, **zsmalloc**. It does not
hand out any number of bytes. It has about 120 **size classes**, and a compressed page goes into the
smallest class that holds it plus 8 bytes for a handle. The rest of the slot is lost. So the memory a page
takes is a staircase:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 280" role="img" aria-label="Left, the memory a page takes against its compressed length from 0 to 4096 bytes: a staircase with small steps at first and larger ones later, and a jump to 4096 at 3625 bytes. Right, three pages of 985, 1016 and 1017 bytes in their slots of 1024, 1024 and 1056 bytes.">
  <g class="mut" fill="none" stroke="currentColor" stroke-width="0.6">
    <line x1="60" y1="182.5" x2="340" y2="182.5"/><line x1="60" y1="135" x2="340" y2="135"/>
    <line x1="60" y1="87.5" x2="340" y2="87.5"/><line x1="60" y1="40" x2="340" y2="40"/>
    <line x1="60" y1="230" x2="340" y2="40" stroke-width="1" stroke-dasharray="3 3"/>
  </g>
  <g fill="none" stroke="currentColor" stroke-width="1">
    <line x1="60" y1="230" x2="340" y2="230"/><line x1="60" y1="230" x2="60" y2="40"/>
  </g>
  <g class="acc" fill="none" stroke="currentColor" stroke-width="1.8"><path d="M60.1,228.5 H61.7 V227.8 H62.8 V227.0 H63.9 V226.3 H65.0 V225.5 H66.1 V224.8 H67.2 V224.1 H68.3 V223.3 H69.4 V222.6 H70.5 V221.8 H71.6 V221.1 H72.6 V220.4 H73.7 V219.6 H74.8 V218.9 H75.9 V218.1 H77.0 V217.4 H78.1 V216.6 H79.2 V215.9 H80.3 V215.2 H81.4 V214.4 H82.5 V213.7 H83.6 V212.9 H84.7 V212.2 H85.8 V211.4 H86.9 V210.7 H88.0 V210.0 H89.1 V209.2 H90.1 V208.5 H91.2 V207.7 H92.3 V207.0 H93.4 V206.2 H94.5 V205.5 H95.6 V204.8 H96.7 V204.0 H97.8 V203.3 H98.9 V202.5 H100.0 V201.8 H101.1 V201.1 H102.2 V200.3 H103.3 V199.6 H104.4 V198.8 H105.5 V198.1 H106.6 V197.3 H107.6 V196.6 H108.7 V195.9 H109.8 V195.1 H110.9 V194.4 H112.0 V193.6 H113.1 V192.1 H115.3 V191.4 H116.4 V190.7 H117.5 V189.9 H118.6 V189.2 H119.7 V188.4 H120.8 V187.7 H121.9 V187.0 H123.0 V186.2 H124.1 V185.5 H125.1 V184.7 H126.2 V184.0 H127.3 V182.5 H129.5 V181.0 H131.7 V180.3 H132.8 V179.5 H133.9 V178.8 H135.0 V178.0 H136.1 V177.3 H137.2 V175.8 H139.4 V175.1 H140.5 V174.3 H141.6 V173.6 H142.6 V172.9 H143.7 V172.1 H144.8 V170.6 H147.0 V169.9 H148.1 V166.9 H152.5 V163.9 H156.9 V163.2 H158.0 V162.5 H159.1 V161.0 H161.2 V160.2 H162.3 V158.8 H164.5 V158.0 H165.6 V157.3 H166.7 V156.5 H167.8 V154.3 H171.1 V152.1 H174.4 V151.3 H175.5 V150.6 H176.6 V149.1 H178.7 V146.9 H182.0 V146.1 H183.1 V143.9 H186.4 V142.4 H188.6 V141.7 H189.7 V140.9 H190.8 V135.0 H199.5 V129.1 H208.3 V128.3 H209.4 V126.8 H211.6 V124.6 H214.8 V121.6 H219.2 V119.4 H222.5 V116.4 H226.9 V113.5 H231.2 V111.2 H234.5 V109.8 H236.7 V103.8 H245.5 V97.1 H255.3 V94.9 H258.6 V92.0 H263.0 V87.5 H269.5 V82.3 H277.2 V78.6 H282.6 V71.9 H292.5 V67.5 H299.1 V63.8 H304.5 V61.5 H307.8 V40.0 H340.0"/></g>
  <g font-size="11">
    <text x="60" y="246" text-anchor="middle">0</text><text x="130" y="246" text-anchor="middle">1024</text>
    <text x="200" y="246" text-anchor="middle">2048</text><text x="270" y="246" text-anchor="middle">3072</text>
    <text x="340" y="246" text-anchor="middle">4096</text>
    <text x="54" y="234" text-anchor="end">0</text><text x="54" y="186" text-anchor="end">1024</text>
    <text x="54" y="139" text-anchor="end">2048</text><text x="54" y="91" text-anchor="end">3072</text>
    <text x="54" y="44" text-anchor="end">4096</text>
    <text x="200" y="266" text-anchor="middle">compressed length, bytes</text>
    <text x="60" y="26">memory the page takes, bytes</text>
    <text x="236" y="56" text-anchor="end">the cliff: from 3625</text><text x="236" y="70" text-anchor="end">bytes on, 4096</text>
    <text x="215" y="150" class="mut">dashed: as many</text><text x="215" y="164" class="mut">as the page has</text>
  </g>
  <g font-size="11">
    <text x="420" y="26" font-weight="700">three pages, two slot sizes</text>
    <rect x="420" y="62" width="242.4" height="22" fill="none" stroke="currentColor" stroke-width="1.2"/>
    <rect x="420" y="62" width="233.2" height="22" class="fill-acc" fill-opacity="0.35"/>
    <text x="426" y="77">page of 985 bytes</text><text x="420" y="57">slot of 1024</text>
    <rect x="420" y="114" width="242.4" height="22" fill="none" stroke="currentColor" stroke-width="1.2"/>
    <rect x="420" y="114" width="240.5" height="22" class="fill-acc" fill-opacity="0.35"/>
    <text x="426" y="129">page of 1016 bytes</text><text x="420" y="109">slot of 1024</text>
    <rect x="420" y="166" width="250.0" height="22" fill="none" stroke="currentColor" stroke-width="1.2"/>
    <rect x="420" y="166" width="240.8" height="22" class="fill-acc" fill-opacity="0.35"/>
    <text x="426" y="181">page of 1017 bytes</text><text x="420" y="161">slot of 1056</text>
    <text x="420" y="222">31 bytes more cost nothing,</text>
    <text x="420" y="238">1 byte more costs 32</text>
  </g>
</svg>
</div>
<figcaption>What a page takes in zsmalloc, for 4 KiB pages on a 64-bit kernel, computed with the project's port of zsmalloc's class setup. Left the whole range, right three pages in their slots.</figcaption>
</figure>

Three things follow from it.

**A few bytes are free, more often than not.** The steps are 16 or 32 bytes for small pages and more than 100 for
large ones. If a field in the format costs 1 byte per page and makes the decoder faster, it is
most likely a good trade. seqlz makes several trades of this kind.

**The last step is a cliff.** A compressed page of 3625 bytes or more would go into a slot as large as
a whole page. So zram stores such a page uncompressed, and the time spent on compressing it is wasted. A page that
the codec gets from 3625 down to 3600 bytes saves 455 bytes of memory. That is also why the decoder never sees a page that hardly
compresses: those are stored raw.

**The compression ratio is the wrong number.** What the project counts is the **stored size**, which is
what zsmalloc really spends, not the sum of the compressed lengths. Every "memory" in this book is that. The
harness has a model of zsmalloc's classes for it, and on a new zram device the model is exact to the byte
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/measuring.md#zrams-memory-against-the-model-exact-on-a-new-device-σ-zsmalloc-cost-035-to-047-below-it)).

## Work memory is taken from every CPU, for good {#ch-zram--work-memory}

A compressor needs memory to work in, e.g. a table of where it has seen which bytes. Several CPUs can
compress at the same time, and none of them should wait for another. So zram gives each CPU a set of its own, allocated when the device is set up and kept as long as it exists.
Whether that CPU ever swaps does not matter.

This is an odd kind of cost. It does not depend on how many pages are stored, and it is largest where it hurts
most: a phone has 8 cores, little RAM, and zram exactly because RAM is short. Every 4 KiB of work memory are 32 KiB
there that are never free again.

It is also not the number that the code asks for. The kernel's `kmalloc()` rounds a request up to a power of 2,
and its other allocator, `vmalloc()`, to whole pages:

| codec | asks for, per CPU | gets |
| --- | --- | --- |
| `lz4` | 16 416 bytes | 20 KiB |
| `lzo-rle` | 16 384 bytes | 16 KiB |
| `zstd` 3 | 186 112 bytes | 188 KiB |
| `seqlz` | {{size.state|grp}} bytes to compress, {{const.MEM_DECOMPRESS|grp}} to decompress | {{ch01.cctx_kib}} + {{ch01.dctx_kib}} KiB |
@assert ch01.cctx_kib == ch01.dctx_kib == 8 and ch01.union_kib == 8

This is why the rounding matters: for seqlz a work memory of 8193 bytes would cost twice as much as one of 8192. So the
matcher's table is exactly 8 KiB, and everything else the compressor needs has to find a place in that table
once it is not needed any more ([where everything goes](#ch-header--state)). The decoder has only one buffer,
the decoded literals of a page.

The two sizes can also share one allocation, as a CPU never compresses and decompresses at the same time in today's zram. A patch series
of October 2026 gives zram separate contexts for the two, and then they are two allocations. The backend
handles both ([the backend](#ch-zram-glue--backend)).

The tables of trained codes are {{size.tables|grp}} bytes, but there is only one copy of them. They are
constants, generated when the kernel is built, and all CPUs read the same ones.

## The whole interface is two functions {#ch-zram--zcomp}

zram calls a codec through a small struct of function pointers, its **backend**. What matters of it is
this, from the kernel's `drivers/block/zram/zcomp.h`:

```c
struct zcomp_ops {
	int (*compress)(struct zcomp_params *params, struct zcomp_ctx *ctx,
			struct zcomp_req *req);
	int (*decompress)(struct zcomp_params *params, struct zcomp_ctx *ctx,
			  struct zcomp_req *req);

	int (*create_ctx)(struct zcomp_params *params, struct zcomp_ctx *ctx);
	void (*destroy_ctx)(struct zcomp_ctx *ctx);
	/* and setup_params(), release_params(), name */
};
```

`create_ctx()` allocates the work memory of one CPU, and never runs while a page is on its way. That leaves
`compress()` and `decompress()`, and it is worth looking at what they do *not* get. The compressor gets no
hint of what kind of page this is or which pages came before. The decompressor gets the compressed bytes and
their length, and that is all it can rely on: there is no checksum, no version and no length of the
original. The benchmarks call seqlz through a copy of this interface, and its decompress function shows
the whole contract:

@listing src/zram_seqlz.c 53-64

zram's `params` can also carry a compression **level** and a **dictionary**, sample data that some codecs can be
given at run time. An administrator sets them per device. seqlz refuses both. There is only one way it compresses a page, and
its training happened long before, the result is in the tables.

## The decoder must survive any input {#ch-zram--safety}

zram has no checksum. A bit can flip in RAM, a bug in another driver can write into zram's memory, and with writeback
a page can be on a disk for a while. So one day the decoder gets a page that no compressor ever wrote.

In a normal program that would be a bug report. In the kernel, a decoder that copies a few bytes past the
end of a page overwrites memory of somebody else, and whoever controls the input controls what is
written. So the project has one limit that is never traded for speed or size: **for any input, the decoder reads and writes
only its own buffers, and it finishes in bounded time**. A damaged page gives an error, zram fails that one
read, and nothing else happens.

That rule is also what stopped the last attempt. zBeWalgo was proposed for zram in 2018, got to version 7 of
its patches and was never merged. One of the objections, by Eric Biggers: *"You cannot just ignore
fuzz-safety in the decompressor either"*
([`docs/plan.md` §2.2](https://github.com/martinus/seqlz/blob/main/docs/plan.md#22-the-failure-zbewalgo-benjamin-warnke-2018-reached-v7-never-merged)).

A check costs time, and the decoder runs its inner loop well over a hundred times per page. So the interesting
question is not whether to check, but how to do it with as few checks as possible. The answer is in
[the decoder's fast path](#ch-decode--fast): one comparison that makes several others unnecessary.

## What kernel code cannot do {#ch-zram--kernel-rules}

The kernel is C, but with a few rules that shape the code you will see:

- **No SIMD.** On entry the kernel does not save the vector registers of the program, so its own code must not touch
  them. All compressors in the kernel work with plain 64-bit registers, and this is where the
  tricks with several bytes in one `u64` come from.
- **No allocation, no sleeping** while a page is compressed. All memory is there before.
- **A small stack**, 16 KiB for everything that is on it at the same time. Arrays of a few hundred bytes are already
  something to think about, so larger things live in the work memory.
- **Any architecture.** The same source has to work on big-endian machines, on 32 bits, and where an
  unaligned load is not allowed. The kernel has helpers such as `get_unaligned_le64()` for that.
- **No inline assembly**, as a choice of the project. The maintainers of the kernel's `lib/` should have one C source to read, not one per CPU.

The benchmarks and tests build the same files in userspace, where [`src/linux/`](#ch-linux) stands in for the
kernel's headers.

## The codecs that zram has {#ch-zram--codecs}

zram can use seven codecs today, and three matter here. `lzo-rle` is the default. `lz4` is the common
choice on phones. Both look for repeated bytes and write down the result in whole bytes, which is fast to read and
write, and wastes bits. `zstd` finds about the same repeats and then spends real effort on writing them down
in as few bits as possible.

There is a large gap between them: `zstd` needs about 30% less memory than `lz4` and takes twice as long per page, on a phone almost
three times. seqlz is aimed at this gap. [Chapter 2](#ch-compression--formats) compares how `lz4`,
`zstd` and seqlz write down the same page.

But how can a slower codec make a program faster? zram takes its room from the same RAM as the programs. When the
compressed pages are smaller, more pages can stay as they are, and fewer have to be brought back:

@anim room wide A model, not a measurement: two machines with the same RAM do the same work. The sizes and times of a page in zram are those measured on a Ryzen 9 7950X, 2nd January 2027 ([the run](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/score.md#the-final-numbers-of-the-single-level-2nd-january-2027-seqlz-stores-30-less-than-lz4-in-8-more-time-in-the-vm-08-more-than-zstd-3-in-half-its-time)). The programs and their order are made up.

This works only while memory is short. When everything has enough room, nothing is swapped, and the codec makes no difference.

## The score: what is a microsecond worth? {#ch-zram--score}

If one codec is smaller and another one is faster, which is better? That depends on who asks. A phone that is
about to kill your apps for lack of memory would gladly pay a microsecond per page to save 100 bytes. A server with
half its RAM free would not. There is no single answer, but the question can be asked properly.

For each codec we need two numbers. One is the **memory** per page. The other is the **time per page
written**:

$$\text{time} = \text{write} + 0.73 \times \text{read}$$

A page is written once and then read back at most once, and often never, because the program ends before it
needs the page again. The 0.73 is what a phone in daily use showed: for 100 pages swapped out, 73 came
back ([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/score.md#reads-per-write-on-phones-073-on-a-pixel-9a-in-daily-use-the-score-uses-it)).
Both times are means over all pages. When you go back to an app that was swapped out, thousands of its pages are
read one after the other, and you wait for the sum.

Then an exchange rate connects the two, how many bytes one microsecond is worth to you. We call it
$\lambda$ (lambda), and the **score** is

$$\text{score} = \text{memory} + \lambda \times \text{time}$$

The lowest score wins. The animation goes through the exchange rates, from "memory is all that counts" to
"time is all that counts":

@anim score wide Each codec's score at one exchange rate after the other. zram as swap in a virtual machine on a Ryzen 9 7950X, means over four sets of pages from a phone and a desktop, 2nd January 2027, without the work memory per CPU.

What you see there is that some codecs win at some rate, and some never do. Those that can win form the
lower left edge of the chart, the **hull**. Three are on it, and each has its own range:

| if one µs per page is worth to you ... | then the lowest score has |
| --- | --- |
| more than 685 bytes | `lz4` |
| 1 to 685 bytes | `seqlz` |
| less than 1 byte | `zstd` 3 |

`lzo-rle` is not on it: whatever a microsecond is worth, another codec is the better choice. `zstd` 3 stores 0.8% less than
`seqlz` in twice the time. That is the mean, on the pages of a desktop alone it is about 3% less, and on those of a phone it stores more. On the cores of a phone
every codec takes longer, and `seqlz` more so than `lz4`. On a Mi 9T `seqlz` has the lowest score only below 200 bytes per µs on a big core and below 36 on a small one
([`docs/why.md`](https://github.com/martinus/seqlz/blob/main/docs/why.md#3-what-it-buys) has all
machines).

## One number to judge a change {#ch-zram--swap-cost}

The score is good for comparing codecs that exist, because everybody can use their own $\lambda$. It is bad for
improving one. Whoever works on the code needs to know whether a change is good, and "that depends" is not an
answer. So changes of seqlz are judged with a single number without any $\lambda$ in it, the **swap cost**, and lower is
better:

$$\text{cost} = \text{bytes}^2 \times (\text{read} + \text{write})$$

Why are the bytes squared? Because larger pages hurt twice. Each one takes more memory, so there is
less left for the programs, and then more pages have to be swapped. In numbers: 1% fewer bytes are worth 2% less time. This is a
model. It was checked with slowed down and enlarged variants of seqlz, on app switching on a phone and on a few jobs on a PC that were short of
memory, and it has most of them in the order of the measured times
([`docs/swap-cost.md`](https://github.com/martinus/seqlz/blob/main/docs/swap-cost.md#where-the-formula-comes-from)).
Most of the "not worth it" in this book comes from one of these two numbers.

::: warn A benchmark that reads each page several times is too kind to the decoder
Reading a page again and again trains the CPU's branch predictor on that very page ([chapter
3](#ch-cpu--branches)). In a real swap-in each page is seen once, and when this was found, on 7th
October 2026, seqlz guessed about 110 branches more wrong per page than in such a loop. Most of these branches are gone by now ([explored-designs.md, "The
decoder in a fault,
found"](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/page-fault.md#the-decoder-in-a-fault-found-110-branch-mispredictions-per-page-that-a-decode-of-the-same-page-before-hides)).
The times above are of real page faults, so they have this in them. Older numbers in the repository
often do not.
:::

## What zram's demands lead to {#ch-zram--consequences}

| zram ... | so seqlz ... | explained in |
| --- | --- | --- |
| compresses every page alone | does not describe its codes in the page, they are trained once and fixed | [chapter 2](#ch-compression--formats) |
| lets a program wait for each read | puts the work into the compressor and the tables, the decoder does one lookup per sequence | [the token](#ch-format--token) |
| reads pages that are in no cache | asks for its tables before it needs them | [prefetching](#ch-dec-basics--prefetch) |
| pays per slot | spends a byte or two where that makes the decoder simpler or faster | [the format](#ch-format) |
| takes work memory from every CPU | works in 8 KiB and uses the same bytes twice | [the state](#ch-header--state) |
| has no checksum | checks everything it reads, mostly with one comparison for many checks | [the safety of the decoder](#ch-decode--safety) |
| runs without SIMD | makes one core work on 8 streams at the same time | [chains](#ch-cpu--chains) |

## What this does not show {#ch-zram--goal}

The goal of the project is to get seqlz merged into Linux as a zram backend. The argument for it is memory at
a small cost in time. It is not an argument for faster reads: a cold swap-in with
seqlz takes longer than with `lz4` on every machine that was measured, 18% longer in the virtual machine on the Ryzen and
36% on the small cores of a Mi 9T
([`docs/why.md`](https://github.com/martinus/seqlz/blob/main/docs/why.md#5-objections), 2nd January 2027).

Three things are open. The 0.73 reads per write are from one phone and one person. Whether anybody can feel the slower
reads on the small cores of a phone is not measured; launching apps on a phone with little memory got faster,
because more of them stayed in memory
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/phones.md#the-app-test-with-the-same-disksize-for-every-codec-seqlz-3-launches-apps-26-faster-than-lz4-with-34-less-memory-as-fast-as-zstd-157-for-10-less-cpu-time-in-the-kernel)).
And Android is moving to pages of 16 KiB. The format allows blocks of that size, but the code in this book only does 4 KiB. So such a
page would need four blocks, and a prototype needs 6% to 10% less memory with one
([explored-designs.md](https://github.com/martinus/seqlz/blob/main/docs/explored-designs/16k-pages.md#one-format-and-one-set-of-tables-for-blocks-of-4-and-16-kib-nothing-lost-at-4-kib-16-kib-6-to-10-smaller-than-four-blocks-kept)).
