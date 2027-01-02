/*
 * The encoder's two ends in dst: the literals grow from the front after the u16, the bytes that their
 * deltas are to 3840 bytes behind them, the bitstream from the back down, one sequence per step; then
 * encoder_finish() codes the literals where they are and copies the bitstream to right after them,
 * turned around. The data is chapter 16's page, compressed by the real encoder (ends.c).
 */
BookAnim.define('ends', function (ctx) {
  var D = ctx.data, S = D.seq, CAP = D.cap, HDR = D.header, REF = D.ref_at, OUT = D.out, NS = D.n;
  // the columns of a sequence's row, see ends.c
  var LL = 0, ML = 1, OFF = 2, CLS = 3, TOK = 4, TLEN = 5, ESC = 6, OB = 7, LLB = 8, MLB = 9, FL = 10,
    LIT = 11, P = 12, CNT = 13, DIST = 14, WHI = 15, WLO = 16, BITS = 17;
  // the steps of encoder_finish(): the literals coded, the bitstream copied, the block
  var CODED = 0, COPIED = 1, DONE = 2, STEPS = 1 + NS + 3;

  var W = 900, H = 280, X0 = 20, BW = 860, CW = 25, NC = 16, LX = 20, RX = 480;
  // the narrow layout, for a phone: 360 units wide, the close-ups one above the other, 8 bytes a row,
  // the line of the deltas' bytes above the bits of the sequence, the legend in rows
  var NW = 360, NH = 520, NX0 = 8, NCX = 40, NCW = 39, NRP = 52, NY1 = 110, NY2 = 232, NRC = 352, NBY = 376, NLY = 440;
  // the shortest gap in the overview bar that gets 'free: ... bytes'
  var FREEMIN = 150;
  var root = ctx.svg('svg', { viewBox: '0 0 ' + W + ' ' + H, role: 'img', 'aria-label': 'The buffer dst: literals from the front, the bitstream from the back, and two close-ups of the bytes at the two ends' }, ctx.stage);
  var g = ctx.svg('g', {}, root);

  function hex(b) { return (b < 16 ? '0' : '') + b.toString(16); }
  function byteText(b) {
    // a character for letters and signs, never for a digit, which would look like a hex byte
    if (b > 0x20 && b < 0x7f && (b < 0x30 || b > 0x39)) return String.fromCharCode(b);
    if (b === 0x20) return 'sp';
    if (b === 10) return '\\n';
    return hex(b);
  }
  function plural(n, w) { return n + ' ' + w + (n === 1 ? '' : 's'); }
  function T(x, y, s, cls, anchor, size) {
    return ctx.svg('text', { x: x, y: y, 'font-size': size || 12, 'text-anchor': anchor || 'start', class: cls || '', text: s }, g);
  }
  function rect(x, y, w, h, cls) { return ctx.svg('rect', { x: x, y: y, width: Math.max(w, 0), height: h, class: cls }, g); }

  // the state at step k: where the ends are, what this step changed
  function state(k) {
    var s = { k: k, lit: HDR, p: CAP, cnt: 0, litPrev: HDR, pPrev: CAP, row: null, fin: -1 };
    if (k >= 1 && k <= NS) {
      var row = S[k - 1], prev = k > 1 ? S[k - 2] : null;
      s.row = row; s.i = k - 1;
      s.lit = row[LIT]; s.p = row[P]; s.cnt = row[CNT];
      s.litPrev = prev ? prev[LIT] : HDR; s.pPrev = prev ? prev[P] : CAP;
    } else if (k > NS) {
      s.fin = k - NS - 1;
      s.lit = HDR + D.n_lit; s.p = D.p_seq; s.cnt = D.cnt_seq;
      s.litPrev = s.lit; s.pPrev = s.p;
    }
    return s;
  }

  function overview(s) {
    var sc = BW / CAP;
    function bx(i) { return X0 + i * sc; }
    var Y = 30, BH = 30, fin = s.fin, copied = fin >= COPIED;
    function ptr(at) { ctx.svg('line', { x1: bx(at), y1: Y - 4, x2: bx(at), y2: Y + BH + 6, class: 'en-ptr' }, g); }
    T(X0, 18, 'dst: ' + CAP + ' bytes', 'en-title');
    rect(X0, Y, BW, BH, 'en-free');
    if (fin < 0) {
      rect(bx(0), Y, Math.max(bx(HDR) - bx(0), 3), BH, 'en-hdr');
      rect(bx(HDR), Y, bx(s.litPrev) - bx(HDR), BH, 'en-lit');
      if (s.lit > s.litPrev) rect(bx(s.litPrev), Y, Math.max(bx(s.lit) - bx(s.litPrev), 2), BH, 'en-new');
    } else {
      // the coded literals over the raw ones
      rect(bx(OUT), Y, bx(s.lit) - bx(OUT), BH, 'en-old');
      rect(bx(0), Y, bx(OUT) - bx(0), BH, fin === CODED ? 'en-new' : 'en-lit');
      if (copied) rect(bx(OUT), Y, bx(D.len) - bx(OUT), BH, fin === DONE ? 'en-bs' : 'en-newbs');
    }
    // the bytes that the literals' deltas are to
    if (s.lit > HDR) {
      rect(bx(HDR + REF), Y, bx(s.lit) - bx(HDR), BH, 'en-ref');
      T(bx(HDR + REF), Y + BH + 18, ctx.narrow ? 'lit + ' + REF : 'the bytes for the deltas, at lit + ' + REF, 'en-muted');
    }
    if (copied) {
      rect(bx(s.p - (s.cnt > 0 ? 1 : 0)), Y, bx(CAP) - bx(s.p - (s.cnt > 0 ? 1 : 0)), BH, 'en-old');
    } else {
      rect(bx(s.pPrev), Y, bx(CAP) - bx(s.pPrev), BH, 'en-bs');
      if (s.pPrev > s.p) rect(bx(s.p), Y, Math.max(bx(s.pPrev) - bx(s.p), 2), BH, 'en-newbs');
      if (s.cnt > 0) rect(bx(s.p - 1), Y, Math.max(sc, 2), BH, 'en-part');
      var from = s.lit > HDR ? s.lit + REF : s.lit, free = s.p - (s.cnt > 0 ? 1 : 0) - from;
      if (bx(s.p) - bx(from) > FREEMIN) T((bx(from) + bx(s.p)) / 2, Y + 20, 'free: ' + free + ' bytes', 'en-muted', 'middle');
      ptr(s.p);
      var pt = 'p = ' + s.p;
      T(Math.min(X0 + BW - pt.length * 7.3, bx(s.p) + 3), Y + BH + 18, pt, 'en-ptrt', 'start');
    }
    if (fin === DONE) {
      ptr(D.len);
      ctx.svg('path', { d: 'M' + bx(0) + ',' + (Y + BH + 6) + ' v6 H' + bx(D.len) + ' v-6', class: 'en-brace' }, g);
      T(X0, Y + BH + 26, 'the block: ' + D.len + ' bytes', 'en-ptrt', 'start');
      return;
    }
    var at = fin >= 0 ? OUT : s.lit, lt = (fin >= 0 ? 'out' : 'lit') + ' = ' + at, lw = lt.length * 7.3;
    ptr(at);
    T(Math.max(X0 + lw, bx(at) - 3), Y + BH + 18, lt, 'en-ptrt', 'end');
  }

  // one strip of 16 bytes: cells[i] = { cls, text, tcls }
  function strip(x0, y0, first, title, cells, marks) {
    T(x0, y0 - 8, title, 'en-sub');
    for (var j = 0; j < NC; j++) {
      var c = cells[j], x = x0 + j * CW;
      rect(x, y0, CW - 2, 28, c.cls);
      if (c.text) T(x + (CW - 2) / 2, y0 + 18, c.text, c.tcls || '', 'middle', 11.5);
    }
    T(x0, y0 + 42, String(first), 'en-idx', 'start', 11);
    marks.forEach(function (m) {
      var x = x0 + (m.at - first) * CW - 1;
      ctx.svg('line', { x1: x, y1: y0 - 4, x2: x, y2: y0 + 32, class: 'en-ptr' }, g);
      var w = m.label.length * 7;
      var lx = Math.max(x0 + 40 + w / 2, Math.min(x0 + NC * CW - w / 2, x));
      T(lx, y0 + 42, m.label, 'en-ptrt', 'middle', 11.5);
    });
  }

  // the narrow strip: the same 16 bytes as 2 rows of 8, the first index of each row in front of it
  function stripN(y0, first, title, cells, marks) {
    T(NX0, y0 - 8, title, 'en-sub');
    for (var j = 0; j < NC; j++) {
      var c = cells[j], x = NCX + (j & 7) * NCW, y = y0 + (j >> 3) * NRP;
      rect(x, y, NCW - 2, 28, c.cls);
      if (c.text) T(x + (NCW - 2) / 2, y + 19, c.text, c.tcls || '', 'middle', 12.5);
      if (!(j & 7)) T(NCX - 5, y + 19, String(first + j), 'en-idx', 'end', 11.5);
    }
    marks.forEach(function (m) {
      // a mark between the rows is at the start of the second row
      var rel = m.at - first, row = rel >= 8 ? 1 : 0, y = y0 + row * NRP;
      var x = NCX + (rel - 8 * row) * NCW - 1;
      ctx.svg('line', { x1: x, y1: y - 4, x2: x, y2: y + 32, class: 'en-ptr' }, g);
      var w = m.label.length * 7.2;
      T(Math.max(NCX + w / 2, Math.min(NCX + 8 * NCW - w / 2, x)), y + 43, m.label, 'en-ptrt', 'middle', 12);
    });
  }

  function litCell(i, s) {
    if (s.fin >= 0) {
      // the block: its header, the streams, and behind them the bitstream or what was there
      if (i < OUT) return { cls: i < HDR ? 'en-u16' : s.fin === CODED ? 'en-new' : 'en-lit', text: hex(D.block[i]), tcls: i < HDR ? 'en-u16t' : s.fin === CODED ? 'en-on' : '' };
      if (s.fin >= COPIED && i < D.len) return { cls: s.fin === DONE ? 'en-bs' : 'en-newbs', text: hex(D.block[i]), tcls: s.fin === DONE ? 'en-bst' : 'en-on' };
      return { cls: i < s.lit ? 'en-old' : 'en-free' };
    }
    if (i < HDR) return { cls: 'en-hdr' };
    if (i < s.lit) {
      var b = D.lits[i - HDR];
      if (i >= s.litPrev && s.row) return { cls: 'en-new', text: byteText(b), tcls: 'en-on' };
      return { cls: 'en-lit', text: byteText(b) };
    }
    if (s.row && i < s.row[WHI]) return { cls: 'en-over' };
    return { cls: 'en-free' };
  }

  function bsCell(i, s) {
    var k = CAP - 1 - i;
    if (i >= s.p) {
      if (i < s.pPrev && s.row) return { cls: 'en-newbs', text: hex(D.bs[k]), tcls: 'en-on' };
      return { cls: 'en-bs', text: hex(D.bs[k]), tcls: 'en-bst' };
    }
    if (i === s.p - 1 && s.cnt > 0) return { cls: 'en-part', text: hex(D.bs[k] & (0xff00 >> s.cnt & 0xff)), tcls: 'en-bst' };
    if (s.row && i >= s.row[WLO]) return { cls: 'en-over' };
    return { cls: 'en-free' };
  }

  function zoom(s) {
    var Y = 112, copied = s.fin >= COPIED, cellsL = [], cellsR = [], j;
    var a = s.fin >= 0 ? 0 : Math.max(0, s.lit - 11), b = copied ? OUT - 6 : Math.min(CAP - NC, s.p - 5);
    for (j = 0; j < NC; j++) {
      cellsL.push(litCell(a + j, s));
      cellsR.push(copied ? litCell(b + j, s) : bsCell(b + j, s));
    }
    var tl = s.fin >= 0 ? 'the front: header, coded literals' : 'the front: literals, up to lit';
    var tr = copied ? 'the literals end, the bitstream follows' : 'the back: the bitstream, from p';
    var mL = [s.fin >= 0 ? { at: D.lit_header, label: 'stream 0' } : { at: s.lit, label: 'lit' }];
    var mR = [copied ? { at: OUT, label: 'out = ' + OUT } : { at: s.p, label: 'p' }];
    if (ctx.narrow) {
      stripN(NY1, a, tl, cellsL, mL);
      stripN(NY2, b, tr, cellsR, mR);
      return;
    }
    strip(LX, Y, a, tl, cellsL, mL);
    strip(RX, Y, b, tr, cellsR, mR);
  }

  function bitsRow(s) {
    // narrow: the line of the deltas' bytes on its own, the bits below it
    var Y = ctx.narrow ? NBY : 186, YC = ctx.narrow ? NRC : Y + 14, BX = ctx.narrow ? X0 : RX;
    if (!s.row) {
      T(X0, YC, s.fin < 0 ? 'acc = 0, cnt = 0' : 'literals: ' + D.n_lit + ' raw, ' + (OUT - D.lit_header) + ' coded; bitstream: ' + D.bytes, 'en-txt');
      return;
    }
    var row = s.row;
    T(X0, YC, !row[LL] ? 'no literals, nothing for their deltas'
      : row[DIST] ? (ctx.narrow ? 'deltas to' : 'for the deltas:') + ' the bytes ' + row[DIST] + ' before each literal' : 'for the deltas: zeros, at the page’s start', 'en-txt');
    var parts = [['token', row[TLEN]], ['offset', row[OB]], ['ll value', row[LLB]], ['ml value', row[MLB]]];
    var x = BX, PX = 10, lx = BX;
    T(x, Y - 2, 'the bits of this sequence: ' + row[BITS], 'en-sub');
    parts.forEach(function (pt, m) {
      if (pt[1]) {
        var w = pt[1] * PX;
        rect(x, Y + 3, w - 2, 18, 'en-bit' + m);
        T(x + (w - 2) / 2, Y + 16, String(pt[1]), 'en-on', 'middle', ctx.narrow ? 11.5 : 11);
        x += w;
      }
      rect(lx, Y + 30, 12, 12, 'en-bit' + m);
      T(lx + 16, Y + 40, pt[0], 'en-muted', 'start', 11.5);
      lx += 16 + pt[0].length * 7 + 18;
    });
  }

  function legend() {
    var Y = 256, items = [['en-lit', 'literals'], ['en-new', 'this step'], ['en-bs', 'bitstream'], ['en-newbs', 'this step'],
      ['en-part', 'bits left in acc'], ['en-over', 'overwritten later'], ['en-ref', 'for the deltas']];
    var x = X0;
    if (ctx.narrow) {
      // two columns: the literals and their step, the bitstream and its step, then the rest
      items.forEach(function (it, m) {
        var lx = X0 + (m & 1) * 142, ly = NLY + (m >> 1) * 20;
        rect(lx, ly, 14, 14, it[0]);
        T(lx + 19, ly + 11, it[1], 'en-muted', 'start', 11.5);
      });
      return;
    }
    items.forEach(function (it) {
      rect(x, Y, 14, 14, it[0]);
      T(x + 19, Y + 11, it[1], 'en-muted', 'start', 11.5);
      x += 19 + it[1].length * 7 + 22;
    });
  }

  function say(s) {
    if (s.k === 0) {
      return 'encoder_init(): lit = dst + 2, right after the 2 bytes kept for the u16; p = dst + ' + CAP + ', the end of dst. The page has ' +
        NS + ' sequences; each step writes one.';
    }
    if (s.row) {
      var row = s.row, i = s.i + 1;
      var head = 'Sequence ' + i + ' of ' + NS + ': ' + plural(row[LL], 'literal') +
        (row[ML] ? ', then a match of ' + row[ML] + ' bytes at offset ' + row[OFF] + '. ' : ' and no match, the last one. ');
      if (!row[ML]) return head + 'It has no token and no bits: the decoder knows it from the literals left. Nothing is put, p stays, ' + plural(row[CNT], 'bit') + ' stay in acc.';
      var bits = [];
      bits.push('token ' + row[TOK] + ' in ' + row[TLEN] + (row[ESC] ? ' (it has no code: the escape\'s ' + (row[TLEN] - 12) + ' and 12 bits)' : ''));
      bits.push('offset class ' + row[CLS] + ' in ' + row[OB] + (row[CLS] === 0 ? ' (the offset before)' : ''));
      if (row[LLB]) bits.push('ll value in ' + row[LLB]);
      if (row[MLB]) bits.push('ml value in ' + row[MLB]);
      var mv = s.pPrev - s.p, before = s.i > 0 ? S[s.i - 1][CNT] : 0;
      return head + 'Bits: ' + bits.join(', ') + ': ' + row[BITS] + '. ' +
        (before ? 'With the ' + plural(before, 'bit') + ' left in acc that is ' + (before + row[BITS]) + ': ' : '') +
        (row[FL] === 2 ? 'two flushes move' : 'the flush moves').replace(/^t/, before ? 't' : 'T') + ' p down ' + plural(mv, 'byte') + ', ' +
        plural(row[CNT], 'bit') + ' stay in acc.';
    }
    if (s.fin === CODED) {
      return 'encoder_finish(): ' + D.n_lit + ' literals, not more than ' + D.ref_max + ', so the sequences stay. seqlz_code_literals() codes the literals as they are, through the work memory, and writes them over the raw ones: a header of ' +
        D.lit_header + ' bytes and the 8 streams, up to out = ' + OUT + '. The bytes kept for the deltas were not needed.';
    }
    if (s.fin === COPIED) {
      return 'put_bitstream() copies the bitstream to out = ' + OUT + ', right after the literals, 8 bytes at a time, each 8 turned around: ' + D.bytes + ' bytes' +
        (D.cnt_seq ? ', the last one with the ' + plural(D.cnt_seq, 'bit') + ' left in acc, which the last flush already wrote below p' : '') + '. Byte 0, 0x' +
        hex(D.bs[0]) + ', was the last byte of dst, at ' + (CAP - 1) + ', and is now at ' + OUT + '.';
    }
    return 'seqlz_compress() returns ' + OUT + ' + ' + D.bytes + ' = ' + D.len + ': the coded literals with their header, and the bitstream. The other ' +
      (CAP - D.len) + ' bytes of dst are not part of the block.';
  }

  function draw(k) {
    while (g.firstChild) g.removeChild(g.firstChild);
    // the mode can change between two draws, e.g. a phone turned
    if (ctx.narrow) { X0 = NX0; BW = NW - 2 * NX0; FREEMIN = 130; root.setAttribute('viewBox', '0 0 ' + NW + ' ' + NH); }
    else { X0 = 20; BW = 860; FREEMIN = 150; root.setAttribute('viewBox', '0 0 ' + W + ' ' + H); }
    var s = state(k);
    overview(s);
    zoom(s);
    bitsRow(s);
    legend();
    ctx.say(say(s));
  }
  return {
    steps: STEPS, draw: draw, interval: 700, wide: 760,
    // step k shows dst after sequence k
    link: {
      label: 'written into dst (seqlz_compress.c)',
      seqAt: function (k) { return k >= 1 && k <= NS ? k - 1 : null; },
      stepOf: function (seq) { return Math.min(seq + 1, NS); }
    }
  };
});
