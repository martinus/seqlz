(function () {
  /* an address of the old book, one long page: book.json's "moved" says which page has it now */
  var old = location.hash.slice(1), moved = window.BOOK_MOVED || {};
  if (old && !document.getElementById(old)) {
    var k = Object.keys(moved).filter(function (m) { return old.indexOf(m) === 0; }).sort(function (a, b) { return b.length - a.length; })[0];
    if (k) {
      var line = /^f-/.test(old) && /-[bL](\d+)$/.exec(old);
      // on this page it only scrolls, so the rest of the script has to run as well
      location.replace(moved[k] + (line && /^code\/[^#]*$/.test(moved[k]) ? '#L' + line[1] : ''));
    }
  }

  var root = document.documentElement, dark = matchMedia('(prefers-color-scheme: dark)');
  document.querySelector('.themebtn').addEventListener('click', function () {
    var now = root.getAttribute('data-theme') || (dark.matches ? 'dark' : 'light'), t = now === 'dark' ? 'light' : 'dark';
    root.setAttribute('data-theme', t);
    try { localStorage.setItem('book-theme', t); } catch (e) {}
    document.dispatchEvent(new CustomEvent('book-theme'));
  });

  /* the search: each word has to be in the title or the text, a hit in a title counts more */
  var q = document.getElementById('q'), hits = document.getElementById('hits'), box = q.parentNode, up = document.body.dataset.up;
  function find(text) {
    var ws = text.toLowerCase().split(/\s+/).filter(Boolean);
    if (!ws.length) return [];
    return (window.BOOK_INDEX || []).map(function (e) {
      var t = e[0].toLowerCase(), x = e[3].toLowerCase(), s = 0;
      for (var i = 0; i < ws.length; i++) {
        if (t.indexOf(ws[i]) >= 0) s += t.indexOf(ws[i]) === 0 ? 12 : 8; else if (x.indexOf(ws[i]) >= 0) s += 1; else return null;
      }
      return [s, e];
    }).filter(Boolean).sort(function (a, b) { return b[0] - a[0]; }).slice(0, 9).map(function (x) { return [x[1], ws[0]]; });
  }
  function around(text, w) {
    var i = text.toLowerCase().indexOf(w);
    if (i < 0) return '';
    var a = Math.max(0, text.lastIndexOf(' ', Math.max(0, i - 30)));
    return (a ? '… ' : '') + text.slice(a, i + 60).trim() + ' …';
  }
  function show() {
    var r = find(q.value);
    hits.textContent = '';
    hits.hidden = !q.value.trim();
    r.forEach(function (x) {
      var li = document.createElement('li'), a = document.createElement('a'), s = document.createElement('small');
      a.href = up + x[0][1];
      a.textContent = x[0][0];
      s.textContent = [x[0][2], around(x[0][3], x[1])].filter(Boolean).join(': ');
      a.appendChild(s); li.appendChild(a); hits.appendChild(li);
    });
    if (!r.length) { var n = document.createElement('li'); n.className = 'none'; n.textContent = 'Nothing found'; hits.appendChild(n); }
  }
  q.addEventListener('input', show);
  q.addEventListener('focus', show);
  // the arrows move the focus from the field through the hits, Enter in the field opens the first
  box.addEventListener('keydown', function (e) {
    var as = [q].concat(Array.from(hits.querySelectorAll('a')));
    if (e.key === 'Escape') { document.activeElement.blur(); hits.hidden = true; }
    if (e.key === 'Enter' && e.target === q && as[1]) { e.preventDefault(); as[1].click(); }
    if (e.key !== 'ArrowDown' && e.key !== 'ArrowUp') return;
    e.preventDefault();
    as[Math.max(0, Math.min(as.length - 1, as.indexOf(document.activeElement) + (e.key === 'ArrowDown' ? 1 : -1)))].focus();
  });
  box.addEventListener('focusout', function (e) { if (!box.contains(e.relatedTarget)) hits.hidden = true; });
  // Safari does not focus a link that is clicked: the field keeps the focus, and the list stays for the click
  hits.addEventListener('mousedown', function (e) { e.preventDefault(); });
  hits.addEventListener('click', function (e) { if (e.target.closest('a')) hits.hidden = true; });
  document.addEventListener('keydown', function (e) {
    if (e.key === '/' && !e.ctrlKey && !e.metaKey && !e.altKey && !/INPUT|TEXTAREA/.test(e.target.tagName)) { e.preventDefault(); q.focus(); }
  });

  /* the code: the comments folded away */
  var cm = document.querySelector('.cmbtn');
  if (!cm) return;
  function setCm(hide) {
    document.body.classList.toggle('nocm', hide);
    cm.setAttribute('aria-pressed', hide ? 'true' : 'false');
    cm.textContent = hide ? 'Show the comments' : 'Hide the comments';
  }
  cm.addEventListener('click', function () { setCm(!document.body.classList.contains('nocm')); });
})();
