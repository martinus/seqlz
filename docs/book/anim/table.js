/*
 * From code lengths to a decode table: the canonical codes of the six offset classes by the rule of
 * deflate, the 16 entries of a 4-bit table filled code by code, then four lookups. All computed here
 * from the lengths 1, 4, 3, 3, 3, 4 and the classes 4, 1, 0, 5 of chapter 2.
 */
BookAnim.define('table', function (ctx) {
  var LEN = [1, 4, 3, 3, 3, 4], MSG = [4, 1, 0, 5], L = Math.max.apply(null, LEN), i, l;
  var NE = 1 << L, RH3 = 16, W = 720, H = 24 + NE * RH3 + 36 + 72;

  // the canonical rule: count, first, then consecutive numbers per length, in symbol order
  var count = [], first = [], code = [], order = [];
  for (l = 0; l <= L; l++) { count.push(0); first.push(0); }
  LEN.forEach(function (n) { count[n]++; });
  for (l = 1; l <= L; l++) first[l] = (first[l - 1] + count[l - 1]) * 2;
  var next = first.slice();
  for (l = 1; l <= L; l++) for (i = 0; i < LEN.length; i++) if (LEN[i] === l) { code[i] = next[l]++; order.push(i); }
  function bin(v, n) { var s = v.toString(2); while (s.length < n) s = '0' + s; return s; }
  function classes(len) {
    var c = LEN.map(function (n, j) { return j; }).filter(function (j) { return LEN[j] === len; });
    return c.length > 1 ? 'classes ' + c.slice(0, -1).join(', ') + ' and ' + c[c.length - 1] : 'class ' + c[0];
  }
  function entries(n) { return n + (n === 1 ? ' entry' : ' entries'); }
  // the table: for each code, the indices whose top l bits are the code
  var table = [], fills = [];
  order.forEach(function (c) {
    var lo = code[c] << (L - LEN[c]), hi = (code[c] + 1) << (L - LEN[c]);
    fills.push({ c: c, lo: lo, hi: hi });
    for (var j = lo; j < hi; j++) table[j] = c;
  });
  var bits = MSG.map(function (c) { return bin(code[c], LEN[c]); }).join('');
  var looks = [], at = 0;
  MSG.forEach(function () { var idx = parseInt((bits + '0000000').substr(at, L), 2); looks.push({ at: at, idx: idx, c: table[idx] }); at += LEN[table[idx]]; });

  var N = order.length, S_COUNT = 1, S_FIRST = 2, S_CODE = 3, S_FILL = S_CODE + N, S_LOOK = S_FILL + N, S_END = S_LOOK + looks.length;

  function nbits(n) { return n + (n > 1 ? ' bits' : ' bit'); }
  var root = ctx.svg('svg', { role: 'img', 'aria-label': 'The canonical codes of the six offset classes, the entries of a decode table, and a bitstream decoded with it' }, ctx.stage);
  var g = ctx.svg('g', {}, root);
  function t(x, y, s, cls, a) {
    var at2 = { x: x, y: y, 'font-size': 13, text: s };
    if (cls) at2['class'] = cls;
    for (var k in a || {}) at2[k] = a[k];
    return ctx.svg('text', at2, g);
  }

  function draw(k) {
    while (g.firstChild) g.removeChild(g.firstChild);
    // narrow, about one unit per pixel on a phone: count and first beside the codes, the decode table
    // below them, the bits below that
    var nw = ctx.narrow;
    root.setAttribute('viewBox', nw ? '0 0 350 ' + (224 + NE * RH3 + 100) : '0 0 ' + W + ' ' + H);
    var codesKnown = k < S_CODE ? 0 : Math.min(N, k - S_CODE + 1), filled = k < S_FILL ? 0 : Math.min(N, k - S_FILL + 1);
    var nowCode = k >= S_CODE && k < S_FILL ? order[k - S_CODE] : -1;
    var nowFill = k >= S_FILL && k < S_LOOK ? fills[k - S_FILL] : null;
    var look = k >= S_LOOK && k < S_END ? looks[k - S_LOOK] : null;
    var known = {};
    for (i = 0; i < codesKnown; i++) known[order[i]] = true;

    // left: the symbols, their lengths and codes
    var X1 = 24, Y1 = 34, RH = 24;
    t(X1, Y1, 'class', 'tb-mut', { 'font-size': 12 }); t(X1 + 70, Y1, 'length', 'tb-mut', { 'font-size': 12 }); t(X1 + 140, Y1, 'code', 'tb-mut', { 'font-size': 12 });
    for (i = 0; i < LEN.length; i++) {
      var y = Y1 + 10 + i * RH, hot = i === nowCode || nowFill && nowFill.c === i || look && look.c === i;
      ctx.svg('rect', { x: X1 - 6, y: y, width: 206, height: RH - 3, rx: 3, class: hot ? 'tb-row-hot' : 'tb-row' }, g);
      t(X1 + 16, y + 16, String(i), null, { 'text-anchor': 'middle' });
      t(X1 + 92, y + 16, String(LEN[i]), k >= S_COUNT && LEN[i] === L ? 'tb-mark' : null, { 'text-anchor': 'middle' });
      if (known[i]) t(X1 + 140, y + 16, bin(code[i], LEN[i]), 'tb-acc tb-bold');
    }
    // middle: count and first
    var X2 = nw ? 232 : 268;
    for (l = 1; l <= L; l++) {
      if (k >= S_COUNT) t(X2, Y1 + 6 + l * 18, 'count[' + l + '] = ' + count[l], l === L ? 'tb-mark' : null, { 'font-size': 12 });
      if (k >= S_FIRST) t(X2, Y1 + 82 + l * 18, 'first[' + l + '] = ' + first[l], null, { 'font-size': 12 });
    }
    // right: the decode table
    var X3 = nw ? 63 : 456, Y3 = nw ? 214 : 16;
    t(X3, Y3, 'index', 'tb-mut', { 'font-size': 12 }); t(X3 + 70, Y3, 'entry', 'tb-mut', { 'font-size': 12 });
    for (i = 0; i < NE; i++) {
      var y3 = Y3 + 10 + i * RH3, isFilled = false, isNow = nowFill && i >= nowFill.lo && i < nowFill.hi, isLook = look && look.idx === i;
      for (var f = 0; f < filled; f++) if (i >= fills[f].lo && i < fills[f].hi) isFilled = true;
      ctx.svg('rect', { x: X3 - 6, y: y3, width: 236, height: RH3 - 2, rx: 3, class: isNow || isLook ? 'tb-row-hot' : 'tb-row' }, g);
      var ib = bin(i, L);
      if (nowFill && isNow) {
        // the top l bits are the code, the rest can be anything
        var lc = LEN[nowFill.c];
        t(X3 + 6, y3 + 11.5, ib.substr(0, lc), 'tb-acc tb-bold');
        t(X3 + 6 + lc * 7.8, y3 + 11.5, ib.substr(lc), 'tb-mut');
      } else t(X3 + 6, y3 + 11.5, ib, isLook ? 'tb-acc tb-bold' : null);
      if (isFilled) t(X3 + 70, y3 + 11.5, 'class ' + table[i] + ', ' + nbits(LEN[table[i]]), isNow || isLook ? 'tb-acc tb-bold' : null, { 'font-size': 12 });
    }
    // bottom: the bits and the window of L
    var Y4 = (nw ? 224 : 26) + NE * RH3 + 34, BX = nw ? 46 : 140, BWd = nw ? 24 : 26;
    if (k >= S_LOOK) {
      t(BX - 14, Y4 + 18, 'bits', 'tb-mut', { 'text-anchor': 'end', 'font-size': 12 });
      var used = look ? look.at : k >= S_END ? bits.length : 0;
      for (i = 0; i < bits.length; i++) {
        var x4 = BX + i * BWd;
        ctx.svg('rect', { x: x4, y: Y4, width: BWd, height: 26, class: i < used ? 'tb-used' : 'tb-bit' }, g);
        t(x4 + BWd / 2, Y4 + 18, bits[i], i < used ? 'tb-mut' : null, { 'text-anchor': 'middle' });
      }
      var off = 0;
      var shownCodes = k >= S_END ? MSG.length : k - S_LOOK + 1;
      MSG.forEach(function (c, j) { var w = LEN[c]; if (j >= shownCodes) return; ctx.svg('path', { d: 'M' + (BX + off * BWd + 3) + ',' + (Y4 + 32) + ' v4 h' + (w * BWd - 6) + ' v-4', class: 'tb-brace' }, g); t(BX + (off + w / 2) * BWd, Y4 + 52, 'class ' + c, 'tb-mut', { 'text-anchor': 'middle', 'font-size': 11 }); off += w; });
      if (look) {
        ctx.svg('rect', { x: BX + look.at * BWd - 2, y: Y4 - 3, width: L * BWd + 4, height: 32, rx: 3, class: 'tb-window' }, g);
        t(BX + (look.at + L / 2) * BWd, Y4 - 10, 'peek ' + L, 'tb-acc', { 'text-anchor': 'middle', 'font-size': 12 });
      }
    }
    say(k);
  }

  function say(k) {
    if (k === 0) return ctx.say('The code lengths of the six offset classes, from the Huffman tree: ' + LEN.join(', ') + '. They are all a table stores, one byte per symbol. The codes follow from them by a fixed rule.');
    if (k === S_COUNT) {
      var counted = [], none = [];
      for (l = 1; l <= L; l++) if (!count[l]) none.push(l); else counted.push('count[' + l + '] = ' + count[l] + ', ' + classes(l));
      return ctx.say('Step 1 of the rule counts the codes of each length: ' + counted.join('; ') + (none.length ? '. No code has ' + none.join(' or ') + ' bits.' : '.'));
    }
    if (k === S_FIRST) {
      var rule = [];
      for (l = 2; l <= L; l++) rule.push('first[' + l + '] = (' + first[l - 1] + ' + ' + count[l - 1] + ') * 2 = ' + first[l]);
      return ctx.say('Step 2: first[l] = (first[l - 1] + count[l - 1]) * 2, from first[1] = 0 on: ' + rule.join(', ') + '. The codes of a length go on where the shorter ones end, shifted one bit to the left.');
    }
    if (k < S_FILL) {
      var c = order[k - S_CODE], l2 = LEN[c], nth = code[c] - first[l2];
      return ctx.say('Class ' + c + ' is symbol ' + (nth + 1) + ' of ' + count[l2] + ' with ' + nbits(l2) + ', so it gets first[' + l2 + '] + ' + nth + ' = ' + code[c] + ', in ' + l2 + ' binary digit' + (l2 > 1 ? 's ' : ' ') + bin(code[c], l2) + '.');
    }
    if (k < S_LOOK) {
      var fl = fills[k - S_FILL], l3 = LEN[fl.c], idx = [];
      for (i = fl.lo; i < fl.hi; i++) idx.push(bin(i, L));
      var tail = k === S_LOOK - 1 ? ' All ' + NE + ' entries are full: the code is complete, every ' + L + ' bits start a code.' : '';
      return ctx.say('Class ' + fl.c + ', code ' + bin(code[fl.c], l3) + ', fills 2^(' + L + ' - ' + l3 + ') = ' + entries(fl.hi - fl.lo) + ', ' + (idx.length > 2 ? idx[0] + ' to ' + idx[idx.length - 1] : idx.join(' and ')) +
        (l3 < L ? ': every index that starts with ' + bin(code[fl.c], l3) + '.' : '.') + tail);
    }
    if (k < S_END) {
      var lk = looks[k - S_LOOK], left = bits.length - lk.at;
      return ctx.say('Peek at ' + L + ' bits without taking them: ' + bin(lk.idx, L) + '. Entry ' + bin(lk.idx, L) + ' says class ' + lk.c + ', ' + nbits(LEN[lk.c]) + ', so the decoder drops ' + LEN[lk.c] + ' of the ' + left + ' bits left' +
        (LEN[lk.c] < L ? ', and the other ' + (L - LEN[lk.c] === 1 ? 'bit stays' : (L - LEN[lk.c]) + ' bits stay') + ' for the next code.' : '.'));
    }
    ctx.say(looks.length + ' lookups for ' + looks.length + ' codes, ' + bits.length + ' bits: the classes ' + MSG.join(', ') + '. One lookup per code, whatever its length.');
  }

  return { steps: S_END + 1, draw: draw, interval: 1300, wide: 640 };
});
