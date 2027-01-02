/*
 * The deltas of a page's first two sequences turned back into literals, as decode_block() does it for a
 * page with SEQLZ_LIT_DELTA: the slow path's copy, undelta_literals() 8 bytes at a time and the last
 * ones one by one, the match, then copy_undelta_fast() on the 16 bytes of the fast path. Data:
 * anim/undelta.c, the real decoder with a hook on undelta8(): every byte drawn is one the decoder had in
 * the page at that step, or a delta the fast path reads from the scratch.
 */
BookAnim.define('undelta', function (ctx) {
  var D = ctx.data, F = D.frames, N = D.w, DIST = D.dist;
  var EMPTY = 0, DELTA = 1, SPARE = 2, LIT = 3, MATCH = 4;
  var CLS = ['ud-empty', 'ud-delta', 'ud-spare', 'ud-lit', 'ud-match'];
  var R, CW, CH, X0, Y0, RH, W, H;

  function hex(b) { return (b < 16 ? '0' : '') + b.toString(16); }
  function u32(b, i) { return b[i] + 256 * (b[i + 1] + 256 * (b[i + 2] + 256 * b[i + 3])); }
  function bytes(a, n) { return n === 1 ? 'byte ' + a : 'bytes ' + a + ' to ' + (a + n - 1); }
  function Bytes(a, n) { var t = bytes(a, n); return t[0].toUpperCase() + t.slice(1); }
  // the counters of 4 bytes the page holds after the last step
  var last = F[F.length - 1].b, counters = [];
  for (var i = 0; i + 4 <= N; i += 4) counters.push(u32(last, i));

  var root = ctx.svg('svg', { role: 'img', 'aria-label': 'The first 56 bytes of a page of counters as the decoder turns its literals back from deltas, step by step' }, ctx.stage);
  var gCells = ctx.svg('g', { 'font-size': 13 }, root);
  var gMarks = ctx.svg('g', { fill: 'none' }, root);
  var gText = ctx.svg('g', { 'font-size': 11 }, root);

  function layout() {
    R = ctx.narrow ? 8 : 16; CW = 40; CH = 28; X0 = ctx.narrow ? 30 : 60; Y0 = 26; RH = CH + 26;
    W = X0 + R * CW + 6;
    H = Y0 + Math.ceil(N / R) * RH + (ctx.narrow ? 40 : 20);
    root.setAttribute('viewBox', '0 0 ' + W + ' ' + H);
  }
  function cx(i) { return X0 + (i % R) * CW; }
  function cy(i) { return Y0 + Math.floor(i / R) * RH; }

  // a frame around the cells a to a + n - 1, one per row they are in
  function box(a, n, cls) {
    for (var s = a; s < a + n;) {
      var e = Math.min(a + n, (Math.floor(s / R) + 1) * R);
      ctx.svg('rect', { x: cx(s) - 1.5, y: cy(s) - 1.5, width: (e - s) * CW - 1, height: CH + 3, rx: 4, class: cls }, gMarks);
      s = e;
    }
  }
  // an arrow from the middle of the cells at a to the middle of those at b, n each
  function arrow(a, b, n) {
    var x1 = cx(a) + Math.min(n, R - a % R) * CW / 2 - 2, x2 = cx(b) + Math.min(n, R - b % R) * CW / 2 - 2, d, tip;
    if (Math.floor(a / R) === Math.floor(b / R)) {
      var y = cy(a) - 3, top = y - 18;
      d = 'M' + x1 + ',' + y + ' C' + x1 + ',' + top + ' ' + x2 + ',' + top + ' ' + x2 + ',' + y;
      tip = [x2, y, 0, 1];
    } else {
      var y1 = cy(a) + CH + 3, y2 = cy(b) - 3, l = Math.hypot(x2 - x1, y2 - y1);
      d = 'M' + x1 + ',' + y1 + ' L' + x2 + ',' + y2;
      tip = [x2, y2, (x2 - x1) / l, (y2 - y1) / l];
    }
    ctx.svg('path', { d: d, class: 'ud-arrow' }, gMarks);
    var ux = tip[2], uy = tip[3], px = -uy, py = ux, x = tip[0], y0 = tip[1];
    ctx.svg('path', { d: 'M' + x + ',' + y0 + ' L' + (x - 7 * ux + 4 * px) + ',' + (y0 - 7 * uy + 4 * py) + ' L' + (x - 7 * ux - 4 * px) + ',' + (y0 - 7 * uy - 4 * py) + 'z', class: 'ud-tip' }, gMarks);
  }

  // on a phone two columns: delta and literal, then what was copied past the literals and match
  function legend() {
    var items = [[DELTA, 'delta'], [LIT, 'literal'], [SPARE, 'past the literals'], [MATCH, 'match']];
    var y = H - (ctx.narrow ? 32 : 10), x = X0;
    items.forEach(function (it, j) {
      if (ctx.narrow) { x = j % 2 ? 200 : 4; y = H - (j < 2 ? 32 : 12); }
      ctx.svg('rect', { x: x, y: y - 10, width: 14, height: 12, rx: 2, class: CLS[it[0]] }, gText);
      ctx.svg('text', { x: x + 19, y: y, class: 'ud-key', text: it[1] }, gText);
      x += 19 + it[1].length * 7 + 28;
    });
  }

  function say(k) {
    var f = F[k], s = D.seqs[f.seq], prev = k ? F[k - 1].b : null, b = f.b;
    var spare = f.kind === 'copy' ? f.n - s.ll : 0;
    if (f.kind === 'copy')
      return 'The page holds counters of 4 bytes, ' + counters.slice(0, 4).join(', ') + ' and so on, each 0 to 11 more than the one before. Its first sequence is ' + s.ll +
        ' literals at byte 0, then a match of ' + s.ml + ' bytes at offset ' + s.off + '. So many literals need a length value, and the slow path takes it: copy_literals() copies 16 bytes at a time from the scratch, the ' +
        s.ll + ' literals, most of them deltas, and ' + spare + ' bytes of the next sequence’s.';
    if (f.kind === 'keep')
      return 'The sequence starts before byte 8 of the page, so its first ' + f.n + ' literals were stored as they are: undelta_literals() starts at k = ' + f.n + '. The others are deltas to the byte ' + DIST +
        ' before: at the page’s start the offset before counts as 1, which is no multiple of 8, and then the distance is 8.';
    // one byte of a delta undone: prev is the delta, b the literal
    function xor(i) { return hex(prev[i]) + ' ^ ' + hex(b[i - DIST]) + ' = ' + hex(b[i]); }
    if (f.kind === 'word') {
      var head = 'undelta8() at byte ' + f.at + ' loads ' + bytes(f.at, 8) + ' and ' + bytes(f.src, 8) + ', and stores their exclusive or: ';
      if (f.seq === 0) {
        var c = f.at;
        while (c < f.at + 7 && (!prev[c + 1] || !b[c + 1 - DIST])) c++;
        return head + xor(f.at) + ', ' + xor(c + 1 < f.at + 8 ? c + 1 : f.at + 1) + ' and so on. One load each for 8 literals: no carry goes from byte to byte, and ' + bytes(f.src, 8) +
          ' are done, as a distance is never below 8.';
      }
      if (f.at === s.pos)
        return 'The offset before was ' + D.seqs[f.seq - 1].off + ', again no multiple of 8, so the distance is ' + DIST + '. The first undelta8() takes 8 deltas from the scratch and ' + bytes(f.src, 8) +
          ' of the page, the last literals and the match before: ' + xor(f.at) + ', ' + xor(f.at + 4) + '. The literals at ' + bytes(f.at, 8) + ' are done.';
      var lits = s.pos + s.ll - f.at;
      return 'The second undelta8(), always, with no look at nl: ' + (lits === 1 ? 'byte ' + f.at + ' is the last literal, ' + xor(f.at) : bytes(f.at, lits) + ' are the last literals') +
        '. ' + Bytes(f.at + lits, 8 - lits) + ' are past the literals: garbage, which nothing reads, as the match comes next.';
    }
    if (f.kind === 'byte')
      return f.n === 1
        ? 'Fewer than 8 literals are left, so they are undone one by one, which needs no room behind them. Byte ' + f.at + ': ' + xor(f.at) + '.'
        : Bytes(f.at, f.n) + ' the same way, ' + xor(f.at + f.n - 1) + ' at the end. The ' + s.ll + ' literals are the page’s bytes again.';
    if (f.kind === 'load')
      return 'The second sequence is ' + s.ll + ' literals at byte ' + s.pos + ' and a match of ' + s.ml + ' bytes: no length value, so the fast path takes it, copy_undelta_fast(). It copies nothing first: these 16 bytes, the ' + s.ll +
        ' deltas and ' + (f.n - s.ll) + ' bytes of the next sequence’s, are still in the scratch, drawn here where they go.';
    // the match
    var end = f.at + f.n - 1;
    return 'The match copies ' + f.n + ' bytes from ' + s.off + ' before, ' + bytes(f.at, Math.min(f.n, N - f.at)) + (end >= N ? ' and on' : '') + ', over every byte written past the literals.' +
      (k === F.length - 1 ? ' The page holds its counters again: ' + counters.join(', ') + '.' : '') +
      (k < F.length - 1 && counters[Math.floor(f.at / 4)] === counters[Math.floor(f.at / 4) + 1] ? ' The counter ' + counters[Math.floor(f.at / 4)] + ' is there twice: it did not grow.' : '');
  }

  function draw(k) {
    layout();
    var f = F[k];
    [gCells, gMarks, gText].forEach(function (g) { while (g.firstChild) g.removeChild(g.firstChild); });
    for (var i = 0; i < N; i++) {
      var x = cx(i), y = cy(i), c = f.c[i];
      ctx.svg('rect', { x: x, y: y, width: CW - 4, height: CH, rx: 3, class: CLS[c] }, gCells);
      if (c !== EMPTY) ctx.svg('text', { x: x + (CW - 4) / 2, y: y + 19, 'text-anchor': 'middle', class: c === SPARE ? 'ud-tspare' : c === LIT ? 'ud-tlit' : '', text: hex(f.b[i]) }, gCells);
      if (i % R === 0) ctx.svg('text', { x: X0 - 8, y: y + 18, 'text-anchor': 'end', class: 'ud-key', text: (ctx.narrow ? '' : 'byte ') + i }, gText);
    }
    if (f.kind !== 'copy' && f.kind !== 'load') box(f.at, Math.min(f.n, N - f.at), 'ud-cur');
    else box(f.at, f.n, 'ud-copy');
    if (f.src >= 0) {
      var n = f.kind === 'match' ? Math.min(f.n, D.seqs[f.seq].off) : f.n;
      box(f.src, n, 'ud-src');
      arrow(f.src, f.at, n);
    }
    legend();
    ctx.say(say(k));
  }
  return { steps: F.length, draw: draw, interval: 1600 };
});
