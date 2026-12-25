# One page, through every function {#ch-trace}

Parts II to IV explained each function on its own. This chapter takes one page and follows it through
all of them, in the order they run: compressed with `seqlz-2`, stored in zram, and decompressed again.
If you remember only roughly what each part does, here you can see how they work together.

The sequences, the bits and the sizes come from a small program that calls the real code. It is [at the
end](#ch-trace--program), so you can change the page and watch what happens. Four animations of the book
use the same page: [the matcher finds the sequences](#stepper-match), [the encoder writes
them](#f-seqlz_encoder-h-b15), [the cache lines the decoder touches](#anim-lines), and [the decoder
reads them](#stepper-decode).

## The page {#ch-trace--page}

The page is made up, as real pages from a zram dump have keys and passwords in them. But it is made to
look like one:

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 120" role="img" aria-label="The 4096 bytes of the made-up page: a 64-byte header, 48 records up to byte {{ch16.page.records_end}}, text up to byte {{ch16.page.text_end}}, zeros to the end">
  <g font-size="12">
    <rect x="20" y="30" width="{{ch16.fig.p.w0}}" height="40" class="fill-acc" stroke="currentColor"/>
    <rect x="{{ch16.fig.p.64}}" y="30" width="{{ch16.fig.p.w1}}" height="40" class="fill-sheet" stroke="currentColor"/>
    <rect x="{{ch16.fig.p.x2}}" y="30" width="{{ch16.fig.p.w2}}" height="40" class="fill-mark" stroke="currentColor"/>
    <rect x="{{ch16.fig.p.x3}}" y="30" width="{{ch16.fig.p.w3}}" height="40" fill="none" stroke="currentColor"/>
    <text x="20" y="22">header</text>
    <text x="{{ch16.fig.p.c1}}" y="55" text-anchor="middle">48 records of 32 bytes</text>
    <text x="{{ch16.fig.p.c2}}" y="55" text-anchor="middle" class="on-fill">text</text>
    <text x="{{ch16.fig.p.c3}}" y="55" text-anchor="middle">zeros</text>
    <text x="20" y="88" text-anchor="middle">0</text>
    <text x="34" y="104" text-anchor="middle">64</text>
    <text x="{{ch16.fig.p.x2}}" y="88" text-anchor="middle">{{ch16.page.records_end}}</text>
    <text x="{{ch16.fig.p.x3}}" y="88" text-anchor="middle">{{ch16.page.text_end}}</text>
    <text x="700" y="88" text-anchor="middle">4096</text>
  </g>
</svg>
</div>
<figcaption>The made-up page, drawn to scale: header, records, text and zeros.</figcaption>
</figure>

- **A header** of 64 bytes: `"TASKSLAB"`, the number of records, their size, and zeros.
- **48 records of 32 bytes**, like a kernel would keep about its tasks. Each has a pointer to another
  record, a pid, a state, a priority, and a name of up to 16 bytes, e.g. `bash` or `kworker/0:1`.
- **Text**, ten lines about zram.
- **Zeros** up to the end.
@assert ch16.page.text_lines == 10

Before reading on, you can guess what will happen to each part. The records repeat every 32 bytes, so
there should be many short matches with the same few offsets. The text has few repetitions, so it will
mostly be literals. And the zeros should cost nearly nothing.

## The matcher finds the first match {#ch-trace--matcher}

zram calls `seqlz_compress()` with the page, a buffer of two pages, the work memory and level 2. The
matcher clears its hash table and starts at position 1 ([why not at 0](#ch-matcher--plan)).

At first it finds nothing. The hash table is empty, and the repeat offset, which is 1 at the start of a
page, only matches where the same byte comes at least 5 times in a row. The zeros of the header are the
first such place. They begin at byte 13, so at position {{ch16.s.0.ll}} the byte before is a zero as
well, and it matches. They go on up to byte {{ch16.e0.zeros_to}}. So the first sequence is
{{ch16.s.0.ll}} literals and a match of {{ch16.s.0.ml}} bytes with offset {{ch16.s.0.off}}: copy the
byte before, {{ch16.s.0.ml}} times.
@assert ch16.s[0].ll == 14 and ch16.s[0].off == 1

## The encoder writes it down {#ch-trace--emit}

The matcher hands the sequence to [`encode_seq()`](#ch-encoder--emit) before it goes on. It copies the
literals to the front of the output, and makes a token out of the three numbers. A match this long after
so many literals is rare, so the token has no code of its own, and [the escape](#ch-header--escape) is
needed: {{ch16.e0.word_bits}} bits in total. The length does not fit into the token either, so [a length
value](#ch-format--length-values) follows with the rest, {{ch16.e0.value}}.
@assert ch16.s[0].tok == 510 and ch16.s[0].esc == 1 and ch16.e0.sym == 15

{{ch16.s.0.bits}} bits for {{ch16.s.0.ml}} bytes is still a good deal. These are the bits of the first
three sequences:

@output ch16-trace 3,5,7

The third one is more typical. It is one literal and {{ch16.s.2.ml}} bytes from {{ch16.s.2.off}} bytes
before, the record before. The offset is a multiple of 8, so it is stored divided by 8, in
{{ch16.s.2.raw}} bits.
@assert ch16.s[1].ll == 27 and ch16.s[1].ml == 6 and ch16.s[2].ll == 1 and ch16.s[2].off == 32

## What a record turns into {#ch-trace--sequences}

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 150" role="img" aria-label="Three records of the page byte by byte, with literals marked: in record 2 one byte of the pointer, the pid, state, priority and name are literals, the rest is a copy; in record 3 only 9 bytes are literals">
<text x="154" y="14" font-size="11" text-anchor="middle">next</text>
<text x="274" y="14" font-size="11" text-anchor="middle">pid</text>
<text x="334" y="14" font-size="11" text-anchor="middle">state</text>
<text x="374" y="14" font-size="11" text-anchor="middle">prio</text>
<text x="554" y="14" font-size="11" text-anchor="middle">name</text>
<text x="10" y="37" font-size="11">record 1</text>
<rect class="fill-paper" x="74" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="84" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="94" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="104" y="37" font-size="9.5" text-anchor="middle">c1</text>
<rect class="fill-paper" x="114" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="124" y="37" font-size="9.5" text-anchor="middle">a3</text>
<rect class="fill-paper" x="134" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="144" y="37" font-size="9.5" text-anchor="middle">04</text>
<rect class="fill-paper" x="154" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="164" y="37" font-size="9.5" text-anchor="middle">81</text>
<rect class="fill-paper" x="174" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="184" y="37" font-size="9.5" text-anchor="middle">88</text>
<rect class="fill-paper" x="194" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="204" y="37" font-size="9.5" text-anchor="middle">ff</text>
<rect class="fill-paper" x="214" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="224" y="37" font-size="9.5" text-anchor="middle">ff</text>
<rect class="fill-paper" x="234" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="244" y="37" font-size="9.5" text-anchor="middle">eb</text>
<rect class="fill-paper" x="254" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="264" y="37" font-size="9.5" text-anchor="middle">03</text>
<rect class="fill-paper" x="274" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="284" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="294" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="304" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="314" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="324" y="37" font-size="9.5" text-anchor="middle">01</text>
<rect class="fill-paper" x="334" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="344" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="354" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="364" y="37" font-size="9.5" text-anchor="middle">78</text>
<rect class="fill-paper" x="374" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="384" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="394" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="404" y="37" font-size="9.5" text-anchor="middle">b</text>
<rect class="fill-paper" x="414" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="424" y="37" font-size="9.5" text-anchor="middle">a</text>
<rect class="fill-paper" x="434" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="444" y="37" font-size="9.5" text-anchor="middle">s</text>
<rect class="fill-paper" x="454" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="464" y="37" font-size="9.5" text-anchor="middle">h</text>
<rect class="fill-paper" x="474" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="484" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="494" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="504" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="514" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="524" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="534" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="544" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="554" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="564" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="574" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="584" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="594" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="604" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="614" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="624" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="634" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="644" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="654" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="664" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="674" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="684" y="37" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-paper" x="694" y="22" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="704" y="37" font-size="9.5" text-anchor="middle">00</text>
<text x="10" y="69" font-size="11">record 2</text>
<rect class="fill-mark" fill-opacity="0.45" x="74" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="84" y="69" font-size="9.5" text-anchor="middle">a0</text>
<rect class="fill-sheet" x="94" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="104" y="69" font-size="9.5" text-anchor="middle">c1</text>
<rect class="fill-sheet" x="114" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="124" y="69" font-size="9.5" text-anchor="middle">a3</text>
<rect class="fill-sheet" x="134" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="144" y="69" font-size="9.5" text-anchor="middle">04</text>
<rect class="fill-sheet" x="154" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="164" y="69" font-size="9.5" text-anchor="middle">81</text>
<rect class="fill-sheet" x="174" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="184" y="69" font-size="9.5" text-anchor="middle">88</text>
<rect class="fill-sheet" x="194" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="204" y="69" font-size="9.5" text-anchor="middle">ff</text>
<rect class="fill-sheet" x="214" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="224" y="69" font-size="9.5" text-anchor="middle">ff</text>
<rect class="fill-mark" fill-opacity="0.45" x="234" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="244" y="69" font-size="9.5" text-anchor="middle">ee</text>
<rect class="fill-mark" fill-opacity="0.45" x="254" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="264" y="69" font-size="9.5" text-anchor="middle">03</text>
<rect class="fill-mark" fill-opacity="0.45" x="274" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="284" y="69" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-mark" fill-opacity="0.45" x="294" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="304" y="69" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-mark" fill-opacity="0.45" x="314" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="324" y="69" font-size="9.5" text-anchor="middle">02</text>
<rect class="fill-mark" fill-opacity="0.45" x="334" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="344" y="69" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-mark" fill-opacity="0.45" x="354" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="364" y="69" font-size="9.5" text-anchor="middle">78</text>
<rect class="fill-mark" fill-opacity="0.45" x="374" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="384" y="69" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-mark" fill-opacity="0.45" x="394" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="404" y="69" font-size="9.5" text-anchor="middle">s</text>
<rect class="fill-mark" fill-opacity="0.45" x="414" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="424" y="69" font-size="9.5" text-anchor="middle">y</text>
<rect class="fill-mark" fill-opacity="0.45" x="434" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="444" y="69" font-size="9.5" text-anchor="middle">s</text>
<rect class="fill-mark" fill-opacity="0.45" x="454" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="464" y="69" font-size="9.5" text-anchor="middle">t</text>
<rect class="fill-mark" fill-opacity="0.45" x="474" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="484" y="69" font-size="9.5" text-anchor="middle">e</text>
<rect class="fill-mark" fill-opacity="0.45" x="494" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="504" y="69" font-size="9.5" text-anchor="middle">m</text>
<rect class="fill-mark" fill-opacity="0.45" x="514" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="524" y="69" font-size="9.5" text-anchor="middle">d</text>
<rect class="fill-sheet" x="534" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="544" y="69" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="554" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="564" y="69" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="574" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="584" y="69" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="594" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="604" y="69" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="614" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="624" y="69" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="634" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="644" y="69" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="654" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="664" y="69" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="674" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="684" y="69" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="694" y="54" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="704" y="69" font-size="9.5" text-anchor="middle">00</text>
<text x="10" y="101" font-size="11">record 3</text>
<rect class="fill-mark" fill-opacity="0.45" x="74" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="84" y="101" font-size="9.5" text-anchor="middle">40</text>
<rect class="fill-mark" fill-opacity="0.45" x="94" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="104" y="101" font-size="9.5" text-anchor="middle">c2</text>
<rect class="fill-sheet" x="114" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="124" y="101" font-size="9.5" text-anchor="middle">a3</text>
<rect class="fill-sheet" x="134" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="144" y="101" font-size="9.5" text-anchor="middle">04</text>
<rect class="fill-sheet" x="154" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="164" y="101" font-size="9.5" text-anchor="middle">81</text>
<rect class="fill-sheet" x="174" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="184" y="101" font-size="9.5" text-anchor="middle">88</text>
<rect class="fill-sheet" x="194" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="204" y="101" font-size="9.5" text-anchor="middle">ff</text>
<rect class="fill-sheet" x="214" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="224" y="101" font-size="9.5" text-anchor="middle">ff</text>
<rect class="fill-mark" fill-opacity="0.45" x="234" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="244" y="101" font-size="9.5" text-anchor="middle">f1</text>
<rect class="fill-sheet" x="254" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="264" y="101" font-size="9.5" text-anchor="middle">03</text>
<rect class="fill-sheet" x="274" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="284" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="294" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="304" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="314" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="324" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="334" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="344" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="354" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="364" y="101" font-size="9.5" text-anchor="middle">78</text>
<rect class="fill-sheet" x="374" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="384" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-mark" fill-opacity="0.45" x="394" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="404" y="101" font-size="9.5" text-anchor="middle">s</text>
<rect class="fill-mark" fill-opacity="0.45" x="414" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="424" y="101" font-size="9.5" text-anchor="middle">s</text>
<rect class="fill-mark" fill-opacity="0.45" x="434" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="444" y="101" font-size="9.5" text-anchor="middle">h</text>
<rect class="fill-sheet" x="454" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="464" y="101" font-size="9.5" text-anchor="middle">d</text>
<rect class="fill-sheet" x="474" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="484" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="494" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="504" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="514" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="524" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="534" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="544" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="554" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="564" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="574" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="584" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="594" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="604" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="614" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="624" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-sheet" x="634" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="644" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-mark" fill-opacity="0.45" x="654" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="664" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-mark" fill-opacity="0.45" x="674" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="684" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-mark" fill-opacity="0.45" x="694" y="86" width="20" height="22" stroke="currentColor" stroke-width="0.7"/>
<text x="704" y="101" font-size="9.5" text-anchor="middle">00</text>
<rect class="fill-mark" fill-opacity="0.45" x="74" y="124" width="20" height="14" stroke="currentColor" stroke-width="0.7"/><text x="100" y="135" font-size="11">literal</text>
<rect class="fill-sheet" x="184" y="124" width="20" height="14" stroke="currentColor" stroke-width="0.7"/><text x="210" y="135" font-size="11">part of a match</text>
</svg>
</div>
<figcaption>Records 2 and 3, byte by byte, numbers in hex. Where at least 4 bytes in a row are the same as earlier in the page they are a copy, the rest is stored. This is why the last 3 zeros of record 3 are literals.</figcaption>
</figure>
@assert ch16.s[5].pos == 128 and ch16.s[5].ll == 1 and ch16.s[5].ml == 7 and ch16.s[6].ll == 15 and ch16.s[6].ml == 9
@assert ch16.s[7].pos == 160 and ch16.s[7].ll == 2 and ch16.s[7].ml == 6 and ch16.s[8].ll == 1 and ch16.s[8].ml == 7

- **Pointers.** All records are close to each other in memory, so the upper bytes of all the pointers
  are the same. One or two low bytes are literals, the others are a match. This is the case in real
  pages as well, and there are a lot of pointers in memory.
- **Small numbers.** In record 3 only the lowest byte of the pid is new. The bytes after it are the same
  as in record 0, which has the same state. So the offset is {{ch16.s.8.off}}, 3 records. No record
  before record 2 has its state, so there the pid, the state and the priority are literals.
- **Names.** `systemd` is new and becomes literals. Of `sshd` the `d` is not a literal: together with
  the zeros after it, it is the same as the end of `systemd`. The matcher has no idea what a name is.

Here are the first 14 sequences and the last 3, with the bits each one takes. `cl` is the offset class,
and an `e` marks a token that was escaped. The columns after that are bits: `code` for the token, the
second `off` for the offset, `values` for the length values, and `bits` is the sum:

@output ch16-trace 2,4,6,8-23

Look at a few of them:

- **Sequence 7** is the cheapest kind. It uses the offset of the one before again, which needs no bits.
  The token is a frequent one, so it all fits in {{ch16.s.7.bits}} bits.
- **Sequences 5, 8 and 11** have the same token: one literal, 7 bytes, a multiple of 8. This is a
  pointer or a number with one new byte. In the training pages this was so frequent that the token has a
  code of only {{ch16.s.5.clen}} bits.
- **Sequence 12** takes a part of a name. The record's name is `kworker/1:2`, and the matcher copies
  `kworker/` from `kworker/0:1`. The match ends at the first byte that is different, and `1:2` becomes
  the literals of the next sequence.
- **Sequence 178** is all the zeros at the end, {{ch16.s.178.ml}} bytes in {{ch16.s.178.bits}} bits. The
  offset is 2 and not 1 as you would expect. The matcher takes the position its hash table has, and for
  zeros 2 bytes back is as good as 1.
- **Sequence {{ch16.matches}}** is empty. The page is full, so nothing has to be written.
@assert ch16.s[7].ll == 2 and ch16.s[7].ml == 6 and ch16.s[7].cls == 0 and ch16.s[7].off == ch16.s.prev_off_7
@assert ch16.s[5].tok == ch16.s[8].tok == ch16.s[11].tok == 2097 and ch16.s[8].off == 96 and ch16.s[12].pos == 208 and ch16.s[12].ml == 8
@assert ch16.s[178].end == 4096 and ch16.s[178].off == 2 and ch16.s[179].ml == 0 and ch16.s[179].ll == 0 and ch16.matches == 179

And this is what each part of the page costs:

| part | sequences | literals | bits for the sequences |
| --- | ---: | ---: | ---: |
| header | {{ch16.part.0.seqs}} | {{ch16.part.0.lits}} | {{ch16.part.0.bits}} |
| records | {{ch16.part.1.seqs}} | {{ch16.part.1.lits}} | {{ch16.part.1.bits}} |
| text | {{ch16.part.2.seqs}} | {{ch16.part.2.lits}} | {{ch16.part.2.bits}} |
| zeros | {{ch16.part.3.seqs}} | {{ch16.part.3.lits}} | {{ch16.part.3.bits}} |

It is as we guessed. The records become sequences, about {{ch16.part.records_per_seq}} bits each, and
the text becomes literals. This is why seqlz codes both.
@assert 70 <= ch16.part.records_pct <= 80 and ch16.part[2].lits * 2 > ch16.lits

## Level 1 is done here {#ch-trace--finish}

Now the output buffer has {{ch16.lits}} literals at the front and {{ch16.bytes}} bytes of bitstream at
the very end, backwards, and a lot of room in between. [`encoder_finish()`](#ch-encoder--finish) writes
the number of literals into the first 2 bytes, and moves the bitstream behind the literals while turning
it around. That makes $2 + {{ch16.lits}} + {{ch16.bytes}} = {{ch16.raw.len}}$ bytes. `seqlz-1` would
stop here.
@assert ch16.pad_bits > 0 and ch16.raw.gap >= ch16.bytes

## Level 2 codes the literals {#ch-trace--literals}

Most of these {{ch16.raw.len}} bytes are literals, and most of the literals are text. Which of the 8
tables fits best? [`seqlz_code_literals()`](#ch-literals-enc) finds out with a sample of every
{{ch11.sample.step}}th literal. The program here counts all of them, and comes to the same result:

@output ch16-trace 27-35

You may have expected table 0, as it is the one for text. But a quarter of the literals are not text,
they are bytes of pointers, small numbers and names. Table {{ch16.lt.set}} is a bit worse for the
letters and better for these.
@assert ch16.lt.set == 3 and 5 * ch16.part[2].lits < 4 * ch16.lits and 3 * ch16.part[2].lits > 2 * ch16.lits

Is it worth it? The [rule](#ch-literals-enc--rule) wants the literals to get at least $\frac{1}{16}$ and
{{ch11.coded_min}} bytes smaller. From {{ch16.lits}} to {{ch16.lt.bytes}} is much more than that. So
they are written again as 8 streams, over the raw ones, and the bitstream of the sequences moves up
behind them. The page now has {{ch16.coded.len}} bytes:
@assert ch16.lt.rule_l < ch16.lt.rule_r

<figure class="diagram">
<div class="scroll">
<svg viewBox="0 0 720 240" role="img" aria-label="The {{ch16.coded.len}} bytes of the compressed page: a {{ch16.lt.header}}-byte header, 8 literal streams from byte {{ch16.lt.header}} to {{ch16.lt.end}}, the bitstream of the sequences from {{ch16.lt.end}} to {{ch16.coded.len}}, with the header's bytes shown enlarged below">
  <g font-size="11">
    <rect x="20" y="40" width="{{ch16.fig.c.w0}}" height="40" class="fill-acc" stroke="currentColor"/>
    <rect x="{{ch16.fig.c.x1}}" y="40" width="{{ch16.fig.c.w1}}" height="40" class="fill-sheet" stroke="currentColor"/>
    <rect x="{{ch16.fig.c.x2}}" y="40" width="{{ch16.fig.c.w2}}" height="40" class="fill-paper" stroke="currentColor"/>
    <rect x="{{ch16.fig.c.x3}}" y="40" width="{{ch16.fig.c.w3}}" height="40" class="fill-sheet" stroke="currentColor"/>
    <rect x="{{ch16.fig.c.x4}}" y="40" width="{{ch16.fig.c.w4}}" height="40" class="fill-paper" stroke="currentColor"/>
    <rect x="{{ch16.fig.c.x5}}" y="40" width="{{ch16.fig.c.w5}}" height="40" class="fill-sheet" stroke="currentColor"/>
    <rect x="{{ch16.fig.c.x6}}" y="40" width="{{ch16.fig.c.w6}}" height="40" class="fill-paper" stroke="currentColor"/>
    <rect x="{{ch16.fig.c.x7}}" y="40" width="{{ch16.fig.c.w7}}" height="40" class="fill-sheet" stroke="currentColor"/>
    <rect x="{{ch16.fig.c.x8}}" y="40" width="{{ch16.fig.c.w8}}" height="40" class="fill-paper" stroke="currentColor"/>
    <rect x="{{ch16.fig.c.x9}}" y="40" width="{{ch16.fig.c.w9}}" height="40" class="fill-mark" stroke="currentColor"/>
    <text x="{{ch16.fig.c.m1}}" y="64" text-anchor="middle">s0</text>
    <text x="{{ch16.fig.c.m2}}" y="64" text-anchor="middle">s1</text>
    <text x="{{ch16.fig.c.m3}}" y="64" text-anchor="middle">s2</text>
    <text x="{{ch16.fig.c.m4}}" y="64" text-anchor="middle">s3</text>
    <text x="{{ch16.fig.c.m5}}" y="64" text-anchor="middle">s4</text>
    <text x="{{ch16.fig.c.m6}}" y="64" text-anchor="middle">s5</text>
    <text x="{{ch16.fig.c.m7}}" y="64" text-anchor="middle">s6</text>
    <text x="{{ch16.fig.c.m8}}" y="64" text-anchor="middle">s7</text>
    <text x="{{ch16.fig.c.m9}}" y="58" text-anchor="middle" class="on-fill">bitstream of the sequences</text>
    <text x="{{ch16.fig.c.m9}}" y="72" text-anchor="middle" class="on-fill">{{ch16.bytes}} bytes, MSB first</text>
    <text x="{{ch16.fig.c.lits_mid}}" y="30" text-anchor="middle">8 literal streams, {{ch16.lt.bytes}} bytes, table {{ch16.lt.set}}</text>
    <text x="20" y="96" text-anchor="middle" class="halo">0</text>
    <text x="30" y="110" text-anchor="middle">{{ch16.lt.start.0}}</text>
    <text x="{{ch16.fig.c.x2}}" y="96" text-anchor="middle" class="halo">{{ch16.lt.start.1}}</text>
    <text x="{{ch16.fig.c.x3}}" y="110" text-anchor="middle">{{ch16.lt.start.2}}</text>
    <text x="{{ch16.fig.c.x4}}" y="96" text-anchor="middle">{{ch16.lt.start.3}}</text>
    <text x="{{ch16.fig.c.x5}}" y="110" text-anchor="middle">{{ch16.lt.start.4}}</text>
    <text x="{{ch16.fig.c.x6}}" y="96" text-anchor="middle">{{ch16.lt.start.5}}</text>
    <text x="{{ch16.fig.c.x7}}" y="110" text-anchor="middle">{{ch16.lt.start.6}}</text>
    <text x="{{ch16.fig.c.x8}}" y="96" text-anchor="middle">{{ch16.lt.start.7}}</text>
    <text x="{{ch16.fig.c.x9}}" y="110" text-anchor="middle">{{ch16.lt.end}}</text>
    <text x="700" y="96" text-anchor="middle">{{ch16.coded.len}}</text>
    <line x1="20" y1="118" x2="20" y2="160" stroke="currentColor" stroke-dasharray="3 3"/>
    <line x1="{{ch16.fig.c.x1}}" y1="118" x2="520" y2="160" stroke="currentColor" stroke-dasharray="3 3"/>
    <rect x="20" y="160" width="100" height="34" class="fill-acc" stroke="currentColor"/>
    <rect x="120" y="160" width="50" height="34" class="fill-acc" stroke="currentColor"/>
    <rect x="170" y="160" width="350" height="34" class="fill-acc" stroke="currentColor"/>
    <text x="70" y="181" text-anchor="middle" class="on-fill">{{ch16.coded.u16_bytes}}</text>
    <text x="145" y="181" text-anchor="middle" class="on-fill">{{ch16.coded.byte2}}</text>
    <text x="345" y="181" text-anchor="middle" class="on-fill">{{ch16.coded.sizes_hex}}</text>
    <text x="70" y="212" text-anchor="middle">u16: coded, {{ch16.lits}}</text>
    <line x1="145" y1="196" x2="145" y2="216" stroke="currentColor"/>
    <text x="145" y="230" text-anchor="middle">table {{ch16.lt.set}}, w {{ch16.lt.width}}</text>
    <text x="345" y="212" text-anchor="middle">sizes {{ch16.lt.sizes_plain}}, {{ch16.lt.width}} bits each</text>
    <text x="536" y="181">bytes 0 to 9, the header</text>
  </g>
</svg>
</div>
<figcaption>The compressed page, {{ch16.coded.len}} bytes, drawn to scale; the {{ch16.lt.header}}-byte header enlarged below.</figcaption>
</figure>

Without the text it would have been different. The literals of the records alone save too little, and
the page would have kept them raw.
@assert ch16.nt.rule_l >= ch16.nt.rule_r and ch16.nt.kept_raw == 1

## What it takes in memory {#ch-trace--zsmalloc}

zram gives the {{ch16.coded.len}} bytes to zsmalloc, which adds 8 bytes of its own and puts them into a
slot of the next [size class](#ch-zram--size-classes). That is class {{ch16.zs.class}}, where
{{ch16.zs.objs}} objects fit into one page. So this page takes
$4096 / {{ch16.zs.objs}} = {{ch16.zs.cost}}$ bytes of memory. With raw literals it would be
{{ch16.zs.raw_cost}}.
@assert ch16.zs.pages == 1 and ch16.zs.objs == 5

It could be up to {{ch16.zs.grow}} bytes larger, and still take the same memory. This is what makes
small savings on a single page so hard to judge: mostly they change nothing, and now and then they save
a lot. Only the mean over many pages tells you something.

## Level 3 changes nothing here {#ch-trace--level3}

`seqlz-3` finds the same sequences, and then tries its [two ideas](#ch-format3) on the literals. Deltas
do not help, as letters are not close to the letter 4 or 8 bytes before. And {{ch16.l3.lits}} literals
are too few for a table of the page's own, for that it wants at least {{own.enc.min_lits}}.
@assert ch16.l3.set == ch16.lt.set and ch16.l3.len == ch16.coded.len and ch16.l3.lits < own.enc.min_lits

Is that a good rule? We can build the table anyway and look. It fits the literals better and saves
{{ch16.l3.own_less}} bytes. But its description takes {{ch16.l3.own_desc}} bytes. So on this page it
would be a loss.
@assert ch16.l3.own_more > 0

There are pages where both ideas pay off. The page of counters in [this animation](#anim-undelta) takes
{{counter.coded.len}} bytes at level 2, and {{counter.l3.len}} at level 3.
@assert counter.l3.own == 1 and counter.l3.delta == 1

## Back again: the literals first {#ch-trace--decode}

Some time later a program touches the page. zram calls `seqlz_decompress()`, and now each step is
undone.

The decoder [asks for its tables](#ch-dec-basics--prefetch) first, so that they are on their way from
memory. The top bit of the count says that the literals are coded, so
[`seqlz_decode_literals()`](#ch-literals-dec) runs next. It reads the number of the table and the sizes
of the 8 streams, and from the sizes it knows where each stream starts. Then it decodes one literal of
each stream in turn, {{ch16.lits}} in total, into the work memory. When it is done, it knows where the
bitstream of the sequences starts: where the last stream ends.

If anything does not fit together, e.g. a stream that does not end exactly at its last byte, the page is
damaged and the decoder returns an error.

## The loop over the sequences {#ch-trace--loop}

**Sequence 0 takes the slow path.** The decoder takes the next 11 bits and looks them up in the token
table. They start with the escape, so the token itself is in the next {{ch17.escape_bits}} bits. Then
the {{ch16.s.0.ll}} literals are copied from the work memory, with a single copy of 16 bytes. The match
is too long for the token, so one more lookup reads its length value. Copying {{ch16.s.0.ml}} times the
byte before is a match that overlaps itself, and is done [8 bytes at a time](#ch-dec-basics--copies).

**Sequence 2 takes the fast path**, like most of them. There is no length value, and enough room in all
the buffers. So there is one lookup, one copy of 16 bytes for the literal, two of 8 bytes for the match,
and no loop. And before copying, the decoder already loads the [token of sequence
3](#ch-decode--next-token).

The program counts how often each path is taken:

@output ch16-trace 41

{{ch16.slow_value}} of the {{ch14.slow}} slow ones have a length value. The other
{{ch16.slow_novalue_n}} are close to the end of the input, where reading 8 bytes at once could read over
the end.
@assert ch16.slow_novalue_n == 2 and ch16.slow_value + ch16.slow_novalue_n == ch14.slow

**The end.** After sequence 178 the page has 4096 bytes, and no literals are left. That is how the
decoder knows that it is done, the page does not say how many sequences there are. It checks that the
bitstream is used up as well and that the last {{ch16.pad}} bits are zero, and returns 0. The program
that touched the page can go on, and does not know that any of this happened.
@assert ch16.pad == 3

## The program {#ch-trace--program}

This is `trace.c`. It builds the page, asks for the sequences with `seqlz_find()`, computes the bits of
each from the tables, and compresses and decompresses the page. Its output is the same on every CPU:

@output ch16-trace

```c
// trace.c: one made-up page through seqlz, with the numbers of each step
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <linux/errno.h>
#include <linux/unaligned.h>
#include "seqlz.h"

#define N_REC 48 /* records of 32 bytes from byte 64 on */

/* from dec_counted.c, seqlz_decompress.c with two counters */
extern unsigned int n_fast, n_slow;
int seqlz_decompress_counted(const void *src, unsigned int src_len, void *dst,
			     void *wrkmem);

/* n bytes of v, little endian */
static void le(u8 *p, unsigned long long v, unsigned int n)
{
	while (n--) {
		*p++ = (u8)v;
		v >>= 8;
	}
}

/* a slab of 48 task records, a text after them, zeros up to the end */
static void make_page(u8 *p)
{
	static const char *const names[] = { "kworker/0:1", "bash", "systemd",
					     "sshd", "kworker/1:2", "cron" };
	static const char *const text =
		"zram stores each page in memory, compressed on its own. A page\n"
		"that comes back is decompressed while the program waits for it,\n"
		"so reading must be quick. Writing happens when memory runs low.\n"
		"Most pages hold pointers, small numbers and short strings, with\n"
		"many zero bytes between them. The compressor finds the bytes\n"
		"that repeat and writes a copy instead; the other bytes stay as\n"
		"literals. Text like this has few repeats but uses few letters,\n"
		"and a Huffman code gives the frequent ones short codes: e, t,\n"
		"a, o and the space take four or five bits, rare ones up to ten.\n"
		"Every table is fixed, so a page carries none of its own.\n";
	unsigned int i;

	memset(p, 0, SEQLZ_BLOCK_SIZE);
	memcpy(p, "TASKSLAB", 8);
	le(p + 8, N_REC, 4);
	le(p + 12, 32, 4);
	for (i = 0; i < N_REC; i++) {
		u8 *r = p + 64 + 32 * i;

		/* next: a kernel pointer to another record, 8-aligned */
		le(r, 0xffff888104a3c040ULL + 32 * ((i * 5 + 1) % N_REC), 8);
		le(r + 8, 1000 + 3 * i, 4); /* pid */
		le(r + 12, i % 3, 2); /* state */
		le(r + 14, 120, 2); /* priority */
		strcpy((char *)r + 16, names[i % 6]); /* name, zero padded */
	}
	memcpy(p + 64 + 32 * N_REC, text, strlen(text));
}

/* the n low bits of v as 0 and 1 */
static const char *binary(unsigned int v, unsigned int n)
{
	static char buf[4][40];
	static unsigned int k;
	char *b = buf[k++ % 4];
	unsigned int i;

	for (i = 0; i < n; i++)
		b[i] = (char)('0' + (v >> (n - 1 - i) & 1U));
	b[n] = 0;
	return b;
}

/* the bits of a length value: its symbol's code and the extra bits */
static unsigned int value_bits(const struct value_table *vt, unsigned int v,
			       int show)
{
	unsigned int x, s = seqlz_len_symbol(v, &x);
	unsigned int e = vt->enc[s];

	if (show)
		printf(" value %u: symbol %u, code %s", v, s,
		       binary(e & 0xffff, e >> 16 & 15));
	if (show && x)
		printf(", extra bits %s", binary(v, x));
	return (e >> 16 & 15) + x;
}

int main(void)
{
	static u8 page[SEQLZ_BLOCK_SIZE], dst[2 * SEQLZ_BLOCK_SIZE], out[SEQLZ_BLOCK_SIZE],
		scratch[SEQLZ_MEM_DECOMPRESS] __attribute__((aligned(8)));
	static struct seqlz_state st;
	static struct seqlz_sequence seq[SEQLZ_MAX_SEQUENCES];
	unsigned int n, i, k, pos = 0, last = 1, total = 0, n_lit = 0;
	unsigned int per_class[SEQLZ_OFF_CLASSES] = { 0 }, escapes = 0;
	unsigned int values = 0, len0, len1, set = 0, best = ~0U;

	make_page(page);

	/* the sequences, and the bits each one takes in the bitstream */
	n = seqlz_find(&st, page, seq, 2);
	printf("%u sequences\n", n);
	printf("  # |  pos |  ll |   ml |  off | cl | token | code | off | values | bits\n");
	for (i = 0; i < n; i++) {
		unsigned int ll = seq[i].literals, ml = seq[i].match;
		unsigned int off = seq[i].offset, cls = 0, raw = 0, vbits = 0;
		unsigned int tok, clen, esc, te, b, show = i < 3;

		if (!ml) {
			/* the last sequence: only its literals, no bits */
			printf("%3u | %4u | %3u |    0 |    - |  - |     - |    - |   - |      - |    0\n",
			       i, pos, ll);
			n_lit += ll;
			break;
		}
		cls = seqlz_off_class(off, last, &raw);
		tok = seqlz_token(ll, ml, cls);
		te = seqlz_tables.token.enc[tok];
		clen = te >> TOK_ENC_LEN_AT;
		esc = clen > SEQLZ_TOKEN_BITS; /* the escape's code and the token */
		escapes += esc;
		if (show && esc)
			printf("seq %u: escape code %s, token %s", i,
			       binary((te & TOK_ENC_CODE_MASK) >> SEQLZ_ESCAPE_BITS,
				      clen - SEQLZ_ESCAPE_BITS),
			       binary(tok, SEQLZ_ESCAPE_BITS));
		else if (show)
			printf("seq %u: token code %s", i,
			       binary(te & TOK_ENC_CODE_MASK, clen));
		if (show && raw)
			printf(", offset bits %s",
			       binary(off >> SEQLZ_OFF_SHIFT(cls), raw));
		if (ll >= SEQLZ_LL_CAP) {
			if (show)
				printf(", ll");
			vbits += value_bits(&seqlz_tables.ll, ll - SEQLZ_LL_CAP, show);
			values++;
		}
		if (ml - 4 >= SEQLZ_ML_CAP) {
			if (show)
				printf(", ml");
			vbits += value_bits(&seqlz_tables.ml, ml - 4 - SEQLZ_ML_CAP, show);
			values++;
		}
		if (show)
			printf("\n");
		b = clen + raw + vbits;
		total += b;
		n_lit += ll;
		per_class[cls]++;
		if (i < 14 || i + 3 >= n)
			printf("%3u | %4u | %3u | %4u | %4u | %2c | %5u | %2u%s | %3u | %6u | %4u\n",
			       i, pos, ll, ml, off, (char)('0' + cls), tok, clen,
			       esc ? " e" : "  ", raw, vbits, b);
		else if (i == 14)
			printf("...\n");
		pos += ll + ml;
		last = off;
	}
	printf("literals %u, bitstream %u bits = %u bytes\n", n_lit, total,
	       (total + 7) / 8);
	printf("matches per class:");
	for (i = 0; i < SEQLZ_OFF_CLASSES; i++)
		printf(" %u:%u", i, per_class[i]);
	printf(", escapes %u, length values %u\n", escapes, values);

	/* seqlz-1: raw literals */
	len0 = seqlz_compress_block(&st, page, dst, sizeof dst, 1);
	printf("raw literals: %u bytes = 2 + %u + %u\n", len0, n_lit,
	       len0 - 2 - n_lit);
	if (seqlz_decompress(dst, len0, out, NULL) ||
	    memcmp(out, page, SEQLZ_BLOCK_SIZE))
		return 2;

	/* the 8 literal tables as seqlz_code_literals() weighs them */
	for (k = 0; k < SEQLZ_LIT_SETS; k++) {
		unsigned int bits = 0, bytes = 0, j, m;

		for (j = 0; j < SEQLZ_LIT_STREAMS; j++) {
			unsigned int sb = 0;

			for (m = j; m < n_lit; m += SEQLZ_LIT_STREAMS)
				sb += seqlz_tables.lit[k].enc[dst[SEQLZ_HEADER + m]] & 255U;
			bits += sb;
			bytes += (sb + 7) / 8;
		}
		printf("literal table %u: %u bits, %u bytes in 8 streams\n", k,
		       bits, bytes);
		if (bits < best) {
			best = bits;
			set = k;
		}
	}
	printf("fewest bits: table %u\n", set);

	/* seqlz-2: coded literals where that saves enough */
	len1 = seqlz_compress_block(&st, page, dst, sizeof dst, 2);
	printf("coded literals: %u bytes, u16 0x%04x\n", len1,
	       get_unaligned_le16(dst));
	if (get_unaligned_le16(dst) & SEQLZ_LIT_CODED) {
		unsigned int w = SEQLZ_SIZE_BITS_MIN +
				 (dst[2] >> SEQLZ_LIT_WIDTH_AT & 7);
		unsigned int sum = 0, cnt = 0, at = 3;
		unsigned long long acc = 0;

		printf("byte 2 = 0x%02x: code %u, w %u, header %u bytes, sizes",
		       dst[2], dst[2] & SEQLZ_LIT_CODE_MASK, w,
		       SEQLZ_LIT_HEADER(w));
		for (k = 0; k < SEQLZ_LIT_STREAMS; k++) {
			while (cnt < w) {
				acc |= (unsigned long long)dst[at++] << cnt;
				cnt += 8;
			}
			printf(" %llu", acc & ((1ULL << w) - 1));
			sum += (unsigned int)(acc & ((1ULL << w) - 1));
			acc >>= w;
			cnt -= w;
		}
		printf(" = %u\nbitstream from byte %u, %u bytes\n", sum,
		       SEQLZ_LIT_HEADER(w) + sum, len1 - SEQLZ_LIT_HEADER(w) - sum);
	}
	printf("first 16 bytes:");
	for (i = 0; i < 16; i++)
		printf(" %02x", dst[i]);
	printf("\nfirst 4 bytes of the bitstream:");
	for (i = len1 - (len0 - 2 - n_lit); i < len1 - (len0 - 2 - n_lit) + 4; i++)
		printf(" %02x", dst[i]);
	printf("\n");

	/* back again: not without the scratch, the same page with it */
	if (seqlz_decompress(dst, len1, out, NULL) != -EINVAL)
		return 3;
	memset(out, 0, sizeof out);
	if (seqlz_decompress_counted(dst, len1, out, scratch) ||
	    memcmp(out, page, SEQLZ_BLOCK_SIZE))
		return 4;
	printf("round trip ok, %u sequences on the fast path, %u on the slow path\n",
	       n_fast, n_slow);
	return 0;
}
```
@program ch16-trace with=dec_counted

`dec_counted.c` is `src/seqlz_decompress.c` with two counters and `seqlz_decompress()` renamed, so that
it can be linked next to the original. `sed` makes it. From the root of the repository, with GNU sed and
gcc, `trace.c` in the current directory:

```text
R=/path/to/seqlz
sed -e 's/^#include "seqlz_internal.h"$/&\nunsigned int n_fast, n_slow;\n#define seqlz_decompress seqlz_decompress_counted/' \
    -e 's/^\t\t\ttok = next_token_fast(/\t\t\tn_fast++;\n&/' \
    -e 's|^\t\t/\* the slow path: length values, and every check \*/$|&\n\t\tn_slow++;|' \
    $R/src/seqlz_decompress.c > dec_counted.c
$R/tools/gen-tables/gen-tables.sh seqlz_tables.c
gcc -O2 -Wall -Wextra -I$R/src -o trace trace.c dec_counted.c \
    $R/src/seqlz_*.c seqlz_tables.c
./trace
```

::: try Change the page
Replace the `memcpy()` of the text in `make_page()` with `(void)text;`, and the page has
{{ch16.nt.lits}} literals, a bitstream of {{ch16.nt.bytes}} bytes, and stays at {{ch16.nt.len}} bytes
with raw literals: no table saves enough. Change `N_REC`, the names or the pointer step, and watch how
the sequences, the offset classes and the length change.
:::

This page was built for the walk through the code. Do not take its sizes as typical ones, for these
there is [the chart in chapter 1](#ch-zram--score).
