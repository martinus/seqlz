/*
 * The literal coder on chapter 16's page, as encoder_finish() runs it: code_streams() writes the streams
 * into 8 slots in the work memory, which is drawn under dst, while the raw literals are read from dst;
 * then the header goes over the first raw literals and the streams are copied into place one after the
 * other, and put_bitstream() copies the bitstream from the back of dst to behind them. Data:
 * anim/slots.c, the real encoder's lit_put() and lit_flush(), checked against the block that
 * seqlz_compress() writes.
 */
BookAnim.define('slots', function (ctx) {
  var D = ctx.data, N = D.n_lit, LEN = D.len, Q = D.q, BS = 2 + N, RUNS = D.runs, CODED = D.coded, SLOT = D.slot, BOUND = D.bound, NB = LEN - BS;
  var SUM = Q[8] - Q[0];
  function list(a) { return a.slice(0, -1).join(', ') + ' and ' + a[a.length - 1]; }
  function hx(v) { return '0x' + v.toString(16).padStart(2, '0'); }
  function size(j) { return Q[j + 1] - Q[j]; }

  // the plan: a step per run of literals and its 4 flushes, then the header, a copy per stream, the move
  var S = [], wrote = [0, 0, 0, 0, 0, 0, 0, 0];
  S.push({ say: 'dst after the matcher, ' + BOUND + ' bytes: room for the u16, the ' + N + ' raw literals from byte 2, and at the back the sequences’ bitstream, ' + NB + ' bytes, backwards. Between them, from byte ' + D.ref_at +
    ', are the bytes that the literals’ deltas would be to; this page stores none. The coded literals have to end up where the raw ones are, so they are written somewhere else first.' });
  S.push({ slots: true, say: 'That is the work memory, the matcher’s hash table, garbage now that the matcher is done. For ' + N + ' literals LIT_SLOT() is ' + SLOT + ' bytes, the longest stream there can be and 8 more: 8 slots are ' +
    8 * SLOT + ' of its ' + D.work + ' bytes. No stream’s size is known yet, and none has to be.' });
  RUNS.forEach(function (r, i) {
    var st = { slots: true, run: i };
    r.flush.forEach(function (f) { wrote[f[0]] = f[2]; });
    st.wrote = wrote.slice();
    var first = r.flush[0][0], last = r.flush[3][0];
    var at = r.flush.map(function (f) { return f[1]; }), moved = r.flush.map(function (f) { return f[2] - f[1]; });
    if (r.from >= r.to)
      st.say = 'No literals are left for streams ' + first + ' to ' + last + '. Their last flushes write the bits still in the accumulators.';
    else
      st.say = (r.tail ? 'The tail, literals ' : 'Literals ') + r.from + ' to ' + (r.to - 1) + ', ' + (r.tail ? 'those' : 'the 4 of every 8') + ' that go to streams ' + first + ' to ' + last +
        ', read from dst, then a flush each: 8 bytes stored at bytes ' + list(at) + ' of the slots, and p moves on by ' + list(moved) + '. ' +
        (i === 0 ? 'A store writes past the bits it has; the next one of the stream writes over that, and the slot has 8 bytes of room at its end.' : 'dst does not change.');
    S.push(st);
  });
  var ends = [0, 1, 2, 3, 4, 5, 6, 7].map(size);
  S.push({ slots: true, wrote: ends, say: 'Where each stream ended says its size: ' + list(ends) + ' bytes, ' + SUM + ' in all. That the literals get coded at all was decided before, by the sample: it said ' + D.est + ' bytes.' });
  S.push({ slots: true, wrote: ends, header: true, placed: 0, say: 'The header goes over the first raw literals, which nobody reads any more: the u16 ' + hx(D.head[0]) + ' ' + hx(D.head[1]) + ' with SEQLZ_LIT_CODED, byte 2 ' + hx(D.head[2]) +
    ' for table ' + D.set + ' and no deltas, and the 8 sizes in bytes 3 to ' + (D.header - 1) + ', ' + D.width + ' bits each, as many as ' + N + ' literals need.' });
  ends.forEach(function (n, j) {
    var over = (8 - n % 8) % 8;
    S.push({ slots: true, wrote: ends, header: true, placed: j + 1, copy: j, say: 'Stream ' + j + ', ' + n + ' bytes, goes to byte ' + Q[j] + ', 8 bytes at a time' +
      (j < 7 ? (over ? ', and the last copy writes ' + over + (over === 1 ? ' byte' : ' bytes') + ' too far, where stream ' + (j + 1) + ' goes next.' : '.')
        : (over ? ', and the last copy writes ' + over + (over === 1 ? ' byte' : ' bytes') + ' too far, where the bitstream goes next.' : '.')) });
  });
  S.push({ slots: true, wrote: ends, header: true, placed: 8, moved: true, say: 'put_bitstream() copies the ' + NB + ' bytes of the bitstream from the back of dst to byte ' + Q[8] +
    ', 8 at a time and turned round: its first byte was the last one of dst. The block is ' + CODED + ' bytes, where the raw literals would have made it ' + LEN + '. What is behind byte ' + (CODED - 1) + ' is no longer part of it.' });

  var root = ctx.svg('svg', { role: 'img', 'aria-label': 'dst and the 8 slots in the work memory while code_streams() writes the streams and copies them over the raw literals, and the bitstream goes behind them' }, ctx.stage);
  // dst is drawn with its middle left out: its first bytes, a gap, and the bitstream at its end
  var GAP = 40, ALL = Math.max(LEN + GAP, 8 * SLOT), BACK = ALL - NB;
  function layout() {
    var n = ctx.narrow, L = { W: n ? 360 : 744, X0: n ? 6 : 20 };
    L.barW = L.W - 2 * L.X0;
    L.x = function (b) { return L.X0 + L.barW * b / ALL; };
    L.dstHead = 16; L.lab = 36; L.dstY = 42; L.dstH = 30;
    L.num = L.dstY + L.dstH + 14;
    L.slotY = L.num + 40; L.slotH = 30; L.slotHead = L.slotY + L.slotH + 18;
    L.legY = L.slotHead + 26;
    L.H = L.legY + (n ? 42 : 20);
    root.setAttribute('viewBox', '0 0 ' + L.W + ' ' + L.H);
    return L;
  }
  function box(L, from, to, y, h, cls) {
    return ctx.svg('rect', { x: L.x(from), y: y, width: Math.max(L.x(to) - L.x(from), 1), height: h, class: cls }, root);
  }

  function draw(k) {
    var st = S[k], L = layout(), r = st.run != null ? RUNS[st.run] : null, j;
    while (root.firstChild) root.removeChild(root.firstChild);
    // dst: the u16, the raw literals, the bitstream, and over them what the coder wrote
    ctx.svg('text', { x: L.X0, y: L.dstHead, class: 'ip-head', text: st.moved ? 'dst, the block: ' + CODED + ' bytes' : 'dst, ' + BOUND + ' bytes, its middle left out' }, root);
    box(L, 0, 2, L.dstY, L.dstH, 'ip-hdr');
    box(L, 2, BS, L.dstY, L.dstH, 'ip-raw');
    box(L, BACK, ALL, L.dstY, L.dstH, st.moved ? 'ip-stale' : 'ip-bits');
    [BS, BACK].forEach(function (b, i) {
      var x = L.x(b) + (i ? -7 : 7);
      ctx.svg('path', { d: 'M' + (x + 3) + ',' + L.dstY + ' l-6,' + L.dstH / 3 + ' l6,' + L.dstH / 3 + ' l-6,' + L.dstH / 3, class: 'ip-ghost', fill: 'none' }, root);
    });
    if (st.header) box(L, 0, D.header, L.dstY, L.dstH, 'ip-hdr' + (st.placed === 0 ? ' ip-now' : ''));
    for (j = 0; j < (st.placed || 0); j++) {
      box(L, Q[j], Q[j + 1], L.dstY + 1, L.dstH - 2, (j < 4 ? 'ip-s0' : 'ip-s1') + (st.copy === j ? ' ip-now' : ''));
      ctx.svg('text', { x: (L.x(Q[j]) + L.x(Q[j + 1])) / 2, y: L.lab, 'text-anchor': 'middle', 'font-size': 11, class: st.copy === j ? '' : 'ip-note', text: 's' + j }, root);
    }
    if (r && r.to > r.from) {
      // what this half read so far, and this run
      var half0 = RUNS.filter(function (x, i) { return i < st.run && x.half === r.half; });
      if (half0.length) box(L, 2 + r.half, 2 + half0[half0.length - 1].to, L.dstY + 1, L.dstH - 2, 'ip-read');
      box(L, 2 + r.from, 2 + r.to, L.dstY - 2, L.dstH + 4, 'ip-reader');
    }
    if (st.moved) {
      box(L, Q[8], CODED, L.dstY, L.dstH, 'ip-bits ip-now');
      if (CODED < BS) box(L, CODED, BS, L.dstY, L.dstH, 'ip-stale');
    }
    // the work memory with the slots, at the same scale
    ctx.svg('text', { x: L.X0, y: L.slotHead, class: 'ip-head', text: ctx.narrow ? 'the slots, in the work memory' : 'the 8 slots of ' + SLOT + ' bytes in the work memory, at the scale of dst' }, root);
    for (j = 0; j < 8; j++) {
      box(L, j * SLOT, (j + 1) * SLOT, L.slotY, L.slotH, st.slots ? 'ip-room' : 'ip-gone');
      if (!st.slots) continue;
      if (st.wrote && st.wrote[j]) box(L, j * SLOT, j * SLOT + st.wrote[j], L.slotY + 1, L.slotH - 2, j < 4 ? 'ip-s0' : 'ip-s1');
      ctx.svg('text', { x: L.x((j + 0.5) * SLOT), y: L.slotY - 6, 'text-anchor': 'middle', 'font-size': 11, class: r && r.flush.some(function (f) { return f[0] === j; }) || st.copy === j ? '' : 'ip-note', text: 's' + j }, root);
    }
    if (r) r.flush.forEach(function (f) { box(L, f[0] * SLOT + f[1], f[0] * SLOT + f[1] + 8, L.slotY - 3, L.slotH + 6, 'ip-store'); });
    if (st.copy != null)
      ctx.svg('line', { x1: L.x(st.copy * SLOT + size(st.copy) / 2), y1: L.slotY - 18, x2: L.x(Q[st.copy] + size(st.copy) / 2), y2: L.dstY + L.dstH + 2, class: 'ip-ghost' }, root);
    // the numbers under dst: where the literals end, where the bitstream is or went, and the end
    var marks = st.moved ? [[0, '0'], [Q[8], String(Q[8])], [CODED, String(CODED)]] : [[0, '0'], [BS, String(BS)], [BACK, String(BOUND - NB)], [ALL, String(BOUND)]];
    marks.forEach(function (m) { ctx.svg('text', { x: L.x(m[0]), y: L.num, 'text-anchor': m[0] === 0 ? 'start' : m[0] === ALL ? 'end' : 'middle', 'font-size': 11, class: 'ip-note ip-halo', text: m[1] }, root); });
    // the key
    var keys = [['ip-raw', 'raw literals'], ['ip-s0', 'streams 0 to 3'], ['ip-s1', 'streams 4 to 7'], ['ip-bits', 'bitstream'], ['ip-store', 'a flush’s store']];
    keys.forEach(function (kk, i) {
      var per = ctx.narrow ? 3 : 5, x = L.X0 + (i % per) * (ctx.narrow ? 118 : 146), y = L.legY + Math.floor(i / per) * 20;
      ctx.svg('rect', { x: x, y: y - 10, width: 14, height: 12, class: kk[0] }, root);
      ctx.svg('text', { x: x + 19, y: y, 'font-size': 11, class: 'ip-note ip-key', text: kk[1] }, root);
    });
    ctx.say(st.say);
  }
  return { steps: S.length, draw: draw, interval: 1600, wide: 630 };
});
