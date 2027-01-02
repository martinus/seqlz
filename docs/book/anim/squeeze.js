/*
 * A whole page, chapter 16's, from its first byte to its last: on the left the 4096 bytes as a square of
 * 64 x 64, a step per sequence, its literals, its match and the place the match is copied from; on the
 * right, in a square of the same size, what is written for it. At the end the literals are coded. The
 * sequences, their bits and the sizes are those of the real encoder, anim/squeeze.c.
 */
BookAnim.define('squeeze', function (ctx) {
  var D = ctx.data, S = D.seq, N = S.length, COLS = 64, SIZE = D.page.length / 2;
  // after each sequence: where it starts, the literals and the bits so far
  var at = [], lits = [], bits = [], p = 0, l = 0, b = 0;
  S.forEach(function (s) { at.push(p); p += s[0] + s[1]; l += s[0]; b += s[3]; lits.push(l); bits.push(b); });
  // step 0: the page alone; N sequences; the literals coded; the block
  var CODED = N + 1, DONE = N + 2, STEPS = N + 3;

  function byte(i) { return parseInt(D.page.substr(2 * i, 2), 16); }
  // n bytes from a on as one path, a rectangle per row; c is the cell's size
  function cells(x0, y0, c, a, n) {
    var d = '', end = a + n;
    while (a < end) {
      var col = a % COLS, run = Math.min(COLS - col, end - a);
      d += 'M' + (x0 + col * c).toFixed(1) + ',' + (y0 + Math.floor(a / COLS) * c).toFixed(1) + 'h' + (run * c).toFixed(1) + 'v' + c + 'h' + (-run * c).toFixed(1) + 'z';
      a += run;
    }
    return d;
  }

  var root, L, el, built = null;
  function text(x, y, t, cls, parent, anchor) {
    return ctx.svg('text', { x: x, y: y, 'font-size': 12, class: cls || '', 'text-anchor': anchor || 'start', text: t }, parent || root);
  }
  function build() {
    if (root) root.parentNode.removeChild(root);
    built = ctx.narrow; el = {};
    // narrow: the block below the page, with as many rows as it needs at most
    var most = 2 + D.n_lit + D.bytes, rows = built ? Math.ceil(most / COLS) + 1 : COLS;
    L = built ? { W: 360, H: 0, C: 5.4, PX: 7, PY: 26, BX: 7, BY: 26 + 64 * 5.4 + 44 } : { W: 740, H: 0, C: 5.4, PX: 2, PY: 26, BX: 392, BY: 26 };
    L.ROWS = rows; L.H = L.BY + rows * L.C + (built ? 82 : 64);
    root = ctx.svg('svg', { viewBox: '0 0 ' + L.W + ' ' + L.H.toFixed(0), role: 'img', 'aria-label': 'The 4096 bytes of a page as a square, its literals and matches, and next to it the bytes that are written for them' }, ctx.stage);
    text(L.PX, 16, 'the page: ' + SIZE + ' bytes', 'sq-title');
    ctx.svg('rect', { x: L.PX, y: L.PY, width: COLS * L.C, height: COLS * L.C, class: 'sq-frame' }, root);
    // the bytes that are not zero, so that the records and the text can be seen
    var d = '', i, k;
    for (i = 0; i < SIZE; i = k) {
      k = i + 1;
      if (!byte(i)) continue;
      while (k < SIZE && k % COLS && byte(k)) k++;
      d += cells(L.PX, L.PY, L.C, i, k - i);
    }
    ctx.svg('path', { d: d, class: 'sq-todo' }, root);
    el.seq = S.map(function (s, j) {
      var g = ctx.svg('g', { display: 'none' }, root);
      // a match covers the grey bytes below it, a literal keeps the color it has in the block
      if (s[0]) ctx.svg('path', { d: cells(L.PX, L.PY, L.C, at[j], s[0]), class: 'sq-lit' }, g);
      var m = s[1] ? ctx.svg('path', { d: cells(L.PX, L.PY, L.C, at[j] + s[0], s[1]), class: 'sq-match' }, g) : null;
      return { g: g, m: m };
    });
    el.src = ctx.svg('path', { class: 'sq-src' }, root);
    el.arrow = ctx.svg('path', { class: 'sq-arrow' }, root);
    el.tip = ctx.svg('path', { class: 'sq-tip' }, root);
    el.head = text(L.BX, L.BY - 10, '', 'sq-title');
    ctx.svg('rect', { x: L.BX, y: L.BY, width: COLS * L.C, height: rows * L.C, class: 'sq-frame' }, root);
    el.blit = ctx.svg('path', { class: 'sq-lit' }, root);
    el.bseq = ctx.svg('path', { class: 'sq-seq' }, root);
    el.gone = ctx.svg('path', { class: 'sq-gone' }, root);
    // the legend below the block: what the two colors are, with their sizes
    var y = L.BY + rows * L.C + 20;
    ctx.svg('rect', { x: L.BX, y: y - 10, width: 11, height: 11, class: 'sq-lit' }, root);
    el.tl = text(L.BX + 17, y, '');
    ctx.svg('rect', { x: L.BX, y: y + 8, width: 11, height: 11, class: 'sq-seq' }, root);
    el.ts = text(L.BX + 17, y + 18, '');
    el.sum = text(L.BX, y + 38, '', 'sq-big');
    if (built) {
      ctx.svg('rect', { x: L.PX, y: y + 46, width: 11, height: 11, class: 'sq-now' }, root);
      text(L.PX + 17, y + 56, 'in the page: copied from the outlined bytes');
    } else {
      ctx.svg('rect', { x: L.PX, y: y - 10, width: 11, height: 11, class: 'sq-lit' }, root);
      text(L.PX + 17, y, 'literal: a new byte');
      ctx.svg('rect', { x: L.PX, y: y + 8, width: 11, height: 11, class: 'sq-now' }, root);
      text(L.PX + 17, y + 18, 'match: copied from the outlined bytes');
    }
  }
  function mid(a, n) {
    // the middle of the part of a run that is in its first row
    var run = Math.min(n, COLS - a % COLS);
    return [L.PX + (a % COLS + run / 2) * L.C, L.PY + (Math.floor(a / COLS) + 0.5) * L.C];
  }
  function plural(n, w) { return n + ' ' + w + (n === 1 ? '' : 's'); }

  function say(k, j) {
    if (k === 0) return 'A page of 4096 bytes: a header, 48 records of 32 bytes, a text, and zeros. Grey is a byte that is not zero.';
    if (k === CODED) return 'The literals get short codes: ' + D.n_lit + ' bytes become ' + (D.front - 2) + ', the sizes of the 8 streams included.';
    if (k === DONE) return 'Done. The page takes ' + D.len + ' of ' + SIZE + ' bytes, ' + Math.round(100 * D.len / SIZE) + '%. The decoder does the same from the block: new bytes, a copy, new bytes, a copy.';
    var s = S[j], t = 'Sequence ' + (j + 1) + ' of ' + N + ': ';
    if (!s[1]) return t + (s[0] ? 'the last ' + plural(s[0], 'byte') + ', without a match.' : 'the end of the page, nothing is left for it.');
    t += (s[0] ? plural(s[0], 'new byte') + ', then ' : 'no new byte, ') + plural(s[1], 'byte') + ' as ' + s[2] + ' before. ';
    return t + 'To say so takes ' + plural(s[3], 'bit') + (s[0] ? ', the new ' + (s[0] === 1 ? 'byte is' : 'bytes are') + ' extra.' : '.');
  }

  function draw(k) {
    if (built !== ctx.narrow) build();
    var j = Math.min(k, N) - 1, run = k > 0 && k <= N, s = run ? S[j] : null;
    el.seq.forEach(function (o, i) {
      o.g.setAttribute('display', i <= j ? 'inline' : 'none');
      if (o.m) o.m.setAttribute('class', run && i === j ? 'sq-now' : 'sq-match');
    });
    var show = s && s[1], to = show ? at[j] + s[0] : 0, from = to - (show ? s[2] : 0);
    // a match that overlaps its source repeats what is there, so the source is no longer than the offset
    el.src.setAttribute('d', show ? cells(L.PX, L.PY, L.C, from, Math.min(s[1], s[2])) : '');
    var d = '', tip = '';
    if (show) {
      var a = mid(from, Math.min(s[1], s[2])), b = mid(to, s[1]), dx = b[0] - a[0], dy = b[1] - a[1], len = Math.sqrt(dx * dx + dy * dy);
      if (len > 14) {
        // a bow to the side, and the tip along its end
        var cx = (a[0] + b[0]) / 2 + dy * 0.25, cy = (a[1] + b[1]) / 2 - dx * 0.25;
        var ux = b[0] - cx, uy = b[1] - cy, u = Math.sqrt(ux * ux + uy * uy); ux /= u; uy /= u;
        d = 'M' + a[0].toFixed(1) + ',' + a[1].toFixed(1) + ' Q' + cx.toFixed(1) + ',' + cy.toFixed(1) + ' ' + (b[0] - ux * 5).toFixed(1) + ',' + (b[1] - uy * 5).toFixed(1);
        tip = 'M' + b[0].toFixed(1) + ',' + b[1].toFixed(1) + ' l' + (-ux * 8 - uy * 4).toFixed(1) + ',' + (-uy * 8 + ux * 4).toFixed(1) + ' l' + (uy * 8).toFixed(1) + ',' + (-ux * 8).toFixed(1) + 'z';
      }
    }
    el.arrow.setAttribute('d', d); el.tip.setAttribute('d', tip);
    // the block so far: the literals first, then the sequences, as in the finished one
    var nl = k > N ? D.front : j < 0 ? 0 : 2 + lits[j], ns = k >= N ? D.bytes : j < 0 ? 0 : Math.ceil(bits[j] / 8), sum = nl + ns;
    el.blit.setAttribute('d', nl ? cells(L.BX, L.BY, L.C, 0, nl) : '');
    el.bseq.setAttribute('d', ns ? cells(L.BX, L.BY, L.C, nl, ns) : '');
    el.gone.setAttribute('d', k === CODED ? cells(L.BX, L.BY, L.C, sum, 2 + D.n_lit - D.front) : '');
    var done = k === 0 ? 0 : k > N ? SIZE : at[j] + s[0] + s[1];
    el.head.textContent = 'the block: ' + sum + ' bytes';
    el.tl.textContent = (k > N ? 'header, coded literals: ' : 'header, literals: ') + nl + ' bytes';
    el.ts.textContent = 'matches: ' + ns + ' bytes';
    el.sum.textContent = k === 0 ? 'nothing read yet' : done + ' bytes read, ' + sum + ' written';
    ctx.say(say(k, j));
  }
  build();
  return {
    steps: STEPS, draw: draw, interval: 260, wide: 640,
    link: { label: 'the whole page', seqAt: function (k) { return k > 0 && k <= N ? k - 1 : null; }, stepOf: function (q) { return Math.min(q + 1, N); } }
  };
});
