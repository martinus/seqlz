/*
 * A model of why smaller pages make a program faster, not a measurement: two machines with 64 pages of
 * RAM and 12 programs of 10 pages each, which are started one after the other and then used in a made-up
 * order, recent ones more often. A use needs 7 of the program's pages, drawn at random, in RAM as they
 * are. What was not used for the longest time is compressed into zram, which takes its room from the same
 * RAM. Both machines do the same, only the size of a compressed page and the time to write and read one are
 * different. Those are measured: the means of docs/why.md, section 3, and of the run's entry in
 * docs/explored-designs/score.md, 2nd January 2027. SEED is no lucky one: it
 * saves 14% of the time, 2000 other orders 12% on average, and 4% to 21% in 9 of 10.
 */
BookAnim.define('room', function (ctx) {
  var RAM = 64, PROGS = 12, PAGES = 10, NEED = 7, USES = 36, SEED = 1;
  var M = [
    { n: 'lz4', size: 0.365, write: 6.33, read: 3.20 },
    { n: 'seqlz', size: 0.255, write: 6.55, read: 3.79 }
  ];
  function letter(p) { return String.fromCharCode(65 + p); }

  // the order of the programs: each once, then a random one of the list of the last used, the front more often
  var order = [], recent = [], seed = SEED, i;
  function rnd() { seed = (seed * 1103515245 + 12345) % 2147483648; return Math.floor(seed / 65536) % 32768 / 32768; }
  for (i = 0; i < PROGS + USES; i++) {
    var p = i;
    if (i >= PROGS) {
      // not the program that is in use already
      var r = rnd();
      p = recent[1 + Math.floor(r * r * (PROGS - 1))];
    }
    recent = recent.filter(function (q) { return q !== p; });
    recent.unshift(p);
    // the pages this use needs, all of them at the start
    var need = [], left = [], k;
    for (k = 0; k < PAGES; k++) left.push(p * PAGES + k);
    while (need.length < (i < PROGS ? PAGES : NEED)) need.push(left.splice(Math.floor(rnd() * left.length), 1)[0]);
    order.push({ p: p, need: need });
  }

  // the states of a machine after each step
  function simulate(m) {
    var ram = [], zram = [], out = [], ins = 0, outs = 0; // ram: the pages as they are, the last used first
    order.forEach(function (o) {
      var got = [], gone = 0;
      o.need.forEach(function (page) {
        var z = zram.indexOf(page), at = ram.indexOf(page);
        if (z >= 0) { zram.splice(z, 1); got.push(page); }
        if (at >= 0) ram.splice(at, 1);
        ram.unshift(page);
        // the oldest pages go to zram until everything has room
        while (ram.length + Math.ceil(zram.length * m.size) > RAM) { zram.push(ram.pop()); gone++; }
      });
      ins += got.length; outs += gone;
      out.push({ ram: ram.slice(), zram: zram.length, pool: Math.ceil(zram.length * m.size), got: got, gone: gone, ins: ins, outs: outs, us: ins * m.read + outs * m.write });
    });
    return out;
  }
  var T = M.map(simulate), LAST = order.length, MAX = Math.max(T[0][LAST - 1].us, T[1][LAST - 1].us);

  var root, built = null, g;
  function text(x, y, t, cls, anchor, size) {
    return ctx.svg('text', { x: x, y: y, 'font-size': size || 12, class: cls || '', 'text-anchor': anchor || 'start', text: t }, g);
  }
  function rect(x, y, w, h, cls) { return ctx.svg('rect', { x: x, y: y, width: Math.max(w, 0), height: h, class: cls }, g); }

  function machine(mi, x0, y0, c, cols, k) {
    var m = M[mi], s = k ? T[mi][k - 1] : { ram: [], zram: 0, pool: 0, got: [], ins: 0, outs: 0, us: 0 };
    var use = k ? order[k - 1] : { p: -1, need: [] }, rows = RAM / cols, w = cols * c, n;
    text(x0, y0 - 10, 'zram with ' + m.n, 'rm-title');
    text(x0 + w, y0 - 10, s.ram.length + ' pages + ' + s.pool, 'rm-muted', 'end');
    // the pages as they are by program, so that a program stays together, and zram at the end
    var pages = s.ram.slice().sort(function (a, b) { return a - b; });
    for (n = 0; n < RAM; n++) {
      var x = x0 + n % cols * c, y = y0 + Math.floor(n / cols) * c, prog, got;
      if (n < pages.length) {
        prog = Math.floor(pages[n] / PAGES); got = s.got.indexOf(pages[n]) >= 0;
        rect(x + 1, y + 1, c - 2, c - 2, got ? 'rm-in' : use.need.indexOf(pages[n]) >= 0 ? 'rm-hit' : 'rm-page');
        text(x + c / 2, y + c / 2 + 4, letter(prog), got ? 'rm-on' : prog === use.p ? 'rm-num' : 'rm-muted', 'middle', 11);
      } else if (n >= RAM - s.pool) {
        rect(x + 1, y + 1, c - 2, c - 2, 'rm-pool');
        // about as many strips as compressed pages fit into one
        for (var q = m.size; q < 0.99; q += m.size) ctx.svg('line', { x1: x + 1, x2: x + c - 1, y1: y + 1 + q * (c - 2), y2: y + 1 + q * (c - 2), class: 'rm-cut' }, g);
      } else rect(x + 1, y + 1, c - 2, c - 2, 'rm-free');
    }
    var y1 = y0 + rows * c + 18;
    text(x0, y1, 'in zram: ' + s.zram + ' pages in the room of ' + s.pool, '');
    text(x0, y1 + 18, 'brought back so far: ' + s.ins + ' pages', '');
    rect(x0, y1 + 27, w, 12, 'rm-free');
    rect(x0, y1 + 27, w * s.us / MAX, 12, 'rm-bar');
    text(x0, y1 + 54, 'time spent in zram: ' + Math.round(s.us) + ' µs', 'rm-num');
  }

  function plural(n, w) { return n + ' ' + w + (n === 1 ? '' : 's'); }
  function say(k) {
    if (!k) return 'Two machines, each with room for ' + RAM + ' pages. The only difference is the codec: a page in zram takes 36.5% of its size with lz4, and 25.5% with seqlz.';
    var p = letter(order[k - 1].p), a = T[0][k - 1], b = T[1][k - 1], t;
    if (k <= PROGS) {
      t = 'Program ' + p + ' starts and needs ' + PAGES + ' pages. ';
      if (!a.zram && !b.zram) return t + 'There is enough room for it.';
      if (k === PROGS) return t + 'Now all ' + PROGS + ' run, ' + PROGS * PAGES + ' pages in the room of ' + RAM + '. As they are, lz4 leaves room for ' + a.ram.length + ' and seqlz for ' + b.ram.length + '.';
      return t + 'The oldest pages go to zram: ' + plural(a.zram, 'page') + ' with lz4, ' + b.zram + ' with seqlz.';
    }
    t = 'Back to program ' + p + ', which needs ' + NEED + ' of its pages. ';
    t += !a.got.length && !b.got.length ? 'They are still there on both machines.'
      : 'From zram come ' + a.got.length + ' with lz4, and ' + b.got.length + ' with seqlz.';
    if (k === LAST) t += ' In the end lz4 brought back ' + a.ins + ' pages and seqlz ' + b.ins + '. One page takes longer with seqlz, but all of them took ' + Math.round(100 * (1 - b.us / a.us)) + '% less time.';
    return t;
  }
  function draw(k) {
    if (built !== ctx.narrow) {
      if (root) root.parentNode.removeChild(root);
      built = ctx.narrow;
      root = ctx.svg('svg', { viewBox: built ? '0 0 360 400' : '0 0 740 196', role: 'img', 'aria-label': 'Two machines with the same RAM and the same programs, zram with lz4 and with seqlz: which pages are in RAM as they are, how much of it zram takes, and the time spent in zram' }, ctx.stage);
    }
    root.textContent = '';
    g = ctx.svg('g', null, root);
    if (built) { machine(0, 12, 30, 21, 16, k); machine(1, 12, 234, 21, 16, k); } else { machine(0, 12, 30, 21, 16, k); machine(1, 392, 30, 21, 16, k); }
    ctx.say(say(k));
  }
  return { steps: LAST + 1, draw: draw, interval: 1100, wide: 640 };
});
