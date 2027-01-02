/*
 * The bytes of the page of ab, read field by field: the count of the new bytes, the new bytes, then
 * the bits, with the page filling up below. abbits.c compresses the page with the real code and
 * gives the bytes and what each field is.
 */
BookAnim.define('abbits', function (ctx) {
  var D = ctx.data, BYTES = D.bytes, NB = BYTES.length, B0 = 4, NBITS = 8 * (NB - B0);
  var BITS = '';
  for (var b = B0; b < NB; b++) for (var k = 7; k >= 0; k--) BITS += (BYTES[b] >> k) & 1;
  var el = D.escCode.length, tl = D.tokCode.length, ml = D.mlCode.length, E = el ? 1 : 0;
  // the fields of the bits: [first bit, bits, label under it, the label on a phone]
  var FIELDS = (el ? [[0, el, 'escape', 'esc']] : []).concat([
    [el, tl, 'token ' + D.tok, 'token ' + D.tok],
    [el + tl, D.rawBits, 'dist.', 'dist.'],
    [el + tl + D.rawBits, ml, 'size of rest', 'size'],
    [el + tl + D.rawBits + ml, D.extra, 'rest: ' + D.extraVal, D.extraVal + '']
  ]);
  var used = el + tl + D.rawBits + ml + D.extra, left = NBITS - used;
  // the distance from its bits: kind 1 sends it divided by 2, kinds 4 and 5 divided by 8
  var offIs = D.shift ? D.sent + ' × ' + (1 << D.shift) + ' = ' + D.off : String(D.off);
  var kind = D.cls === 1 ? 'the distance is 2' : 'a distance of kind ' + D.cls;
  var means = D.ll + ' new bytes, a long copy, and ' + kind + '.';
  // per step: bytes marked, fields read, page bytes written, the sentence
  var STEPS = [
    { bytes: [], fields: 0, page: 0, say: 'All ' + NB + ' bytes of the compressed page.' },
    { bytes: [0, 1], fields: 0, page: 0, say: 'The first two bytes are a number, ' + D.ll + '. That many new bytes follow.' },
    { bytes: [2, 3], fields: 0, page: 0, say: 'The new bytes themselves, "a" and "b". There are only two, so they are stored as they are.' },
    { bytes: BYTES.map(function (x, i) { return i; }).slice(B0), fields: 0, page: 0, say: 'All the rest is read as bits, ' + NBITS + ' of them.' }
  ].concat(el ? [
    { bytes: [], fields: 1, page: 0, say: 'The first ' + el + ' bits are the escape: this token is so rare that it has no code of its own.' },
    { bytes: [], fields: 1 + E, page: 0, say: 'So it follows as a plain number of 12 bits. Token ' + D.tok + ' means: ' + means }
  ] : [
    { bytes: [], fields: 1, page: 0, say: 'The first ' + tl + ' bits are the code of token ' + D.tok + '. It means: ' + means }
  ]).concat([
    { bytes: [], fields: 2 + E, page: 0, say: 'The next ' + (D.rawBits === 1 ? 'bit belongs' : D.rawBits + ' bits belong') + ' to the distance: ' + offIs + '.' },
    { bytes: [], fields: 2 + E, page: D.ll, say: 'Now the first ' + D.ll + ' bytes can be written. They are the new ones, "ab".' },
    { bytes: [], fields: 3 + E, page: D.ll, say: 'The copy is too long for the token. This code says how many bits the rest of its length has: ' + D.extra + '.' },
    { bytes: [], fields: 4 + E, page: D.ll, say: 'And these are the ' + D.extra + ' bits. The copy is ' + D.ml + ' bytes long.' },
    { bytes: [], fields: 4 + E, page: 4096, say: 'Copy ' + D.ml + ' bytes from ' + D.off + ' back. Soon it copies what it has just written itself: "ababab..." The page is full.' },
    { bytes: [], fields: 4 + E, page: 4096, say: 'Done: 4096 bytes from ' + NB + '.' + (left ? ' The last ' + left + ' bits only fill up the byte.' : '') }
  ]);
  var root = ctx.svg('svg', { viewBox: '0 0 744 300', role: 'img', 'aria-label': 'The ' + NB + ' bytes, the ' + NBITS + ' bits read field by field, and the page' }, ctx.stage);

  /*
   * The layout: wide, the bits in one row; on a phone (ctx.narrow, 360 units), 24 bits in a
   * row, a field across the break bracketed in both.
   */
  function layout() {
    var n = ctx.narrow;
    var L = {
      W: n ? 360 : 744, X0: n ? 6 : 20, CW: n ? 14 : 17, BW: n ? 34 : 52, BG: n ? 4 : 6, bfont: n ? 13 : 15,
      bitFont: n ? 12 : 14, perRow: n ? 24 : NBITS, rowH: n ? 70 : 0, bitsY: 108, bitH: n ? 22 : 26
    };
    L.pageY = L.bitsY + (n ? Math.ceil(NBITS / L.perRow) * L.rowH + 12 : 0) + (n ? 0 : 88);
    L.H = L.pageY + 96;
    root.setAttribute('viewBox', '0 0 ' + L.W + ' ' + L.H);
    return L;
  }
  function bitX(L, i) { var c = i % L.perRow; return L.X0 + c * L.CW + Math.floor(c / 8) * 6; }
  function bitY(L, i) { return L.bitsY + Math.floor(i / L.perRow) * L.rowH; }

  function draw(k) {
    var st = STEPS[k], L = layout();
    while (root.firstChild) root.removeChild(root.firstChild);
    // the bytes
    ctx.svg('text', { x: L.X0, y: 16, class: 'ab-head', text: 'the compressed page, ' + NB + ' bytes' }, root);
    for (var j = 0; j < NB; j++) {
      var part = j < 2 ? 'ab-hdr' : j < 4 ? 'ab-lit' : 'ab-bits';
      var on = st.bytes.indexOf(j) >= 0, bx = L.X0 + j * (L.BW + L.BG);
      ctx.svg('rect', { x: bx, y: 24, width: L.BW, height: 30, rx: 3, class: part + (on ? ' ab-on' : '') }, root);
      ctx.svg('text', { x: bx + L.BW / 2, y: 44, 'text-anchor': 'middle', 'font-size': L.bfont, text: BYTES[j].toString(16).padStart(2, '0') }, root);
    }
    function under(j, t) { ctx.svg('text', { x: L.X0 + j * (L.BW + L.BG) + L.BW / 2, y: 70, 'text-anchor': 'middle', 'font-size': 12, class: 'ab-note', text: t }, root); }
    under(2, '"a"'); under(3, '"b"'); under(0.5, 'number: ' + D.ll);
    // the bits
    ctx.svg('text', { x: L.X0, y: 100, class: 'ab-head', text: 'the last ' + (NB - B0) + ' bytes as bits' }, root);
    var nf = st.fields, cur = nf > 0 ? FIELDS[nf - 1] : null;
    for (var i = 0; i < NBITS; i++) {
      var f = null;
      for (var q = 0; q < nf; q++) if (i >= FIELDS[q][0] && i < FIELDS[q][0] + FIELDS[q][1]) f = FIELDS[q];
      var cls = f ? 'ab-read' : 'ab-unread';
      if (f && f !== cur) cls += ' ab-done';
      ctx.svg('rect', { x: bitX(L, i), y: bitY(L, i), width: L.CW - 2, height: L.bitH, rx: 2, class: cls }, root);
      ctx.svg('text', { x: bitX(L, i) + (L.CW - 2) / 2, y: bitY(L, i) + L.bitH - 8, 'text-anchor': 'middle', 'font-size': L.bitFont, class: f ? 'ab-tf' : '', text: BITS[i] }, root);
    }
    // a bracket under each field read, one per row it is in, its label under the longer part
    for (var r = 0; r < nf; r++) {
      var F = FIELDS[r], parts = [], p0 = F[0];
      while (p0 < F[0] + F[1]) {
        var rowEnd = (Math.floor(p0 / L.perRow) + 1) * L.perRow, p1 = Math.min(F[0] + F[1], rowEnd);
        parts.push([p0, p1 - 1]); p0 = p1;
      }
      var longest = parts.reduce(function (m, x) { return x[1] - x[0] > m[1] - m[0] ? x : m; });
      parts.forEach(function (pt) {
        var a = bitX(L, pt[0]), z = bitX(L, pt[1]) + L.CW - 2, y = bitY(L, pt[0]) + L.bitH + 8;
        ctx.svg('path', { d: 'M' + a + ',' + y + ' v6 H' + z + ' v-6', fill: 'none', class: F === cur ? 'ab-br-now' : 'ab-br' }, root);
        if (pt === longest) ctx.svg('text', { x: (a + z) / 2, y: y + 22, 'text-anchor': 'middle', 'font-size': 12, class: F === cur ? 'ab-lab-now' : 'ab-lab', text: ctx.narrow ? F[3] : F[2] }, root);
      });
    }
    // the page
    var PY = L.pageY;
    ctx.svg('text', { x: L.X0, y: PY, class: 'ab-head', text: (ctx.narrow ? 'the page: ' : 'the page, 4096 bytes: ') + st.page + ' written' }, root);
    var PW = L.W - 2 * L.X0;
    ctx.svg('rect', { x: L.X0, y: PY + 8, width: PW, height: 22, class: 'ab-empty' }, root);
    if (st.page) {
      ctx.svg('rect', { x: L.X0, y: PY + 8, width: Math.max(4, PW * Math.min(2, st.page) / 4096), height: 22, class: 'ab-litfill' }, root);
      if (st.page > 2) ctx.svg('rect', { x: L.X0 + PW * 2 / 4096 + 2, y: PY + 8, width: PW * (st.page - 2) / 4096 - 2, height: 22, class: 'ab-matchfill' }, root);
    }
    var nch = ctx.narrow ? 24 : 32;
    var txt = st.page ? 'abababababababababababababababab'.slice(0, Math.min(st.page, nch)) + (st.page > nch ? ' ... ab' : '') : '';
    ctx.svg('text', { x: L.X0, y: PY + 52, 'font-size': 14, text: txt }, root);
    // the legend: a box, then its word, at fixed places
    [['ab-litfill', 'new bytes'], ['ab-matchfill', 'copy']].forEach(function (Lg, n) {
      var x = L.X0 + n * 120, y = PY + 76;
      ctx.svg('rect', { x: x, y: y, width: 12, height: 12, class: Lg[0] }, root);
      ctx.svg('text', { x: x + 18, y: y + 10, 'font-size': 12, class: 'ab-note ab-key', text: Lg[1] }, root);
    });
    ctx.say(st.say);
  }
  return { steps: STEPS.length, draw: draw, interval: 2200, wide: 630 };
});
