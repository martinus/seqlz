/*
 * The book's animations: a figure with controls (start, back, play, step, a slider), a sentence for
 * the current step, and a stage the animation draws into. An animation is a file anim/<name>.js that
 * calls BookAnim.define(name, setup); setup(ctx) returns { steps, draw(k), interval, wide }; steps is
 * a number, or a function when the reader's choices change it. Where the stage is narrower than wide
 * pixels (600 if not set), e.g. on a phone, ctx.narrow is true and draw(k) draws a layout of its own,
 * about 360 units wide, instead of scaling the wide one down. wide is about 85% of the wide drawing's
 * width, so that its text of 12 units stays above 10 px. draw(k) draws
 * step k from nothing or over what is there; it must give the same picture for k whatever came before.
 * A page opens at step 0, so that step's picture and sentence have to say what the animation is about.
 */
(function () {
  var defs = {};
  var NARROW = 600;
  var NS = 'http://www.w3.org/2000/svg';

  function el(tag, cls, text, parent) {
    var e = document.createElement(tag);
    if (cls) e.className = cls;
    if (text != null) e.textContent = text;
    if (parent) parent.appendChild(e);
    return e;
  }
  function svg(tag, attrs, parent) {
    var e = document.createElementNS(NS, tag);
    for (var k in attrs || {}) {
      if (k === 'text') e.textContent = attrs[k]; else e.setAttribute(k, attrs[k]);
    }
    if (parent) parent.appendChild(e);
    return e;
  }

  var ICONS = {
    first: '<path d="M6 5v14M18 6l-8 6 8 6z"/>',
    prev: '<path d="M15 6l-7 6 7 6"/>',
    play: '<path class="i-play" d="M8 5l11 7-11 7z"/><path class="i-pause" d="M8 5v14M16 5v14"/>',
    next: '<path d="M9 6l7 6-7 6"/>'
  };
  var TITLES = { first: 'To the start', prev: 'Step back (left)', play: 'Play or pause', next: 'Step (right)' };

  function start(fig) {
    var name = fig.getAttribute('data-anim');
    var dataEl = document.getElementById(fig.id + '-data');
    var bar = fig.querySelector('.an-bar'), sayEl = fig.querySelector('.an-say'), stage = fig.querySelector('.an-stage');
    // the step buttons last, at the right edge: a right hand that taps them does not cover the stage
    var scrub = el('input', 'an-scrub', null, bar);
    scrub.type = 'range'; scrub.min = 0; scrub.value = 0; scrub.setAttribute('aria-label', 'Step');
    var pos = el('span', 'an-pos', null, bar);
    var ctrl = el('div', 'an-ctl', null, bar);
    Object.keys(ICONS).forEach(function (k) {
      var b = el('button', 'icon', null, ctrl);
      b.type = 'button'; b.setAttribute('data-do', k); b.title = TITLES[k]; b.setAttribute('aria-label', TITLES[k]);
      b.innerHTML = '<svg viewBox="0 0 24 24" aria-hidden="true">' + ICONS[k] + '</svg>';
    });
    var ctx = {
      stage: stage, el: el, svg: svg,
      plural: function (n, w) { return n + ' ' + w + (n === 1 ? '' : 's'); },
      data: dataEl ? JSON.parse(dataEl.textContent) : null,
      say: function (t) { sayEl.textContent = t; },
      // extra controls of an animation go into the bar, e.g. a choice of input
      bar: bar,
      // see the head of this file; set again below, once the animation said how wide it is
      narrow: stage.clientWidth < NARROW
    };
    var a = defs[name](ctx), i = 0, timer = null;
    var wide = a.wide || NARROW;
    ctx.narrow = stage.clientWidth < wide;
    fig.classList.toggle('narrow', ctx.narrow);
    function n() { return typeof a.steps === 'function' ? a.steps() : a.steps; }
    function go(k) {
      i = Math.max(0, Math.min(n() - 1, k));
      scrub.max = n() - 1; scrub.value = i;
      pos.textContent = 'step ' + (i + 1) + ' of ' + n();
      a.draw(i);
    }
    function play(on) {
      if (timer) { clearInterval(timer); timer = null; }
      fig.classList.toggle('playing', on);
      sayEl.setAttribute('aria-live', on ? 'off' : 'polite'); // a sentence a second is too much to read aloud
      if (on) {
        if (i >= n() - 1) go(0);
        timer = setInterval(function () { if (i >= n() - 1) play(false); else go(i + 1); }, a.interval || 900);
      }
    }
    ctrl.addEventListener('click', function (ev) {
      var b = ev.target.closest('button'); if (!b) return;
      var d = b.getAttribute('data-do');
      if (d !== 'play') play(false);
      if (d === 'first') go(0);
      if (d === 'prev') go(i - 1);
      if (d === 'next') go(i + 1);
      if (d === 'play') play(!timer);
    });
    scrub.addEventListener('input', function () { play(false); go(+scrub.value); });
    fig.addEventListener('keydown', function (ev) {
      if (ev.target === scrub || ev.altKey || ev.ctrlKey || ev.metaKey) return;
      if (ev.key === 'ArrowRight') { play(false); go(i + 1); ev.preventDefault(); }
      if (ev.key === 'ArrowLeft') { play(false); go(i - 1); ev.preventDefault(); }
    });
    // a change of input from the animation's own controls: steps may change, it starts over
    ctx.restart = function () { play(false); go(0); };
    // the other layout when the stage gets narrower or wider than the wide layout, e.g. a phone turned
    if (window.ResizeObserver) new ResizeObserver(function () {
      var nw = stage.clientWidth < wide;
      if (nw !== ctx.narrow) { ctx.narrow = nw; fig.classList.toggle('narrow', nw); go(i); }
    }).observe(stage);
    go(0);
  }

  window.BookAnim = {
    define: function (name, setup) {
      defs[name] = setup;
      document.querySelectorAll('figure.anim[data-anim="' + name + '"]').forEach(start);
    }
  };
})();
