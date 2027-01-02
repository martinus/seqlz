#!/usr/bin/env node
// SPDX-License-Identifier: MIT OR GPL-2.0-only
/*
 * Looks at the built book in headless Chrome: a picture of each page, and the errors that only a browser
 * finds. Needs google-chrome (or $CHROME) and Node 22.
 *
 *   docs/book/look.mjs <site> <out> [--dark] [--step <n>] [<page>...]
 *
 * Writes <out>/<page>-wide.png (1200 px) and <page>-phone.png (390 px) and exits with 1 if a script fails or a
 * page or an animation scrolls sideways at 360, 412, 800 or 1200 px. --step shows each animation at that step
 * instead of its first one, counted from 0; a number beyond the end is the last step.
 */
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';

const args = process.argv.slice(2), opt = { dark: false, step: null }, rest = [];
while (args.length) {
  const a = args.shift();
  if (a === '--dark') opt.dark = true;
  else if (a === '--step') opt.step = +args.shift();
  else if (a.startsWith('-')) { console.error(`look.mjs: unknown option ${a}`); process.exit(2); }
  else rest.push(a);
}
if (rest.length < 2) { console.error('usage: look.mjs <site> <out> [--dark] [--step <n>] [<page>...]'); process.exit(2); }
const site = path.resolve(rest[0]), out = path.resolve(rest[1]);
const html = d => fs.readdirSync(path.join(site, d)).filter(f => f.endsWith('.html')).map(f => path.join(d, f));
const pages = rest.length > 2 ? rest.slice(2).map(p => p.replace(/(\.html)?$/, '.html')) : [...html('.'), ...html('code')];
for (const p of pages) if (!fs.existsSync(path.join(site, p))) { console.error(`look.mjs: no page ${p}`); process.exit(2); }
fs.mkdirSync(out, { recursive: true });

const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'look-'));
const chrome = spawn(process.env.CHROME || 'google-chrome', ['--headless=new', '--disable-gpu', '--hide-scrollbars', '--no-first-run',
  '--remote-debugging-port=0', `--user-data-dir=${profile}`, 'about:blank'], { stdio: ['ignore', 'ignore', 'pipe'] });
const browser = await new Promise((ok, no) => {
  let err = '';
  chrome.stderr.on('data', d => { err += d; const m = /listening on (ws:\S+)/.exec(err); if (m) ok(m[1]); });
  chrome.on('exit', () => no(new Error('Chrome did not start: ' + err)));
});
const ws = new WebSocket(browser), waiting = new Map(), listeners = new Map();
await new Promise(ok => { ws.onopen = ok; });
ws.onmessage = m => {
  m = JSON.parse(m.data);
  if (m.id) { waiting.get(m.id)(m.error ? { error: m.error } : m.result); waiting.delete(m.id); } else listeners.get(m.sessionId)?.(m);
};
let id = 0;
const send = (sessionId, method, params = {}) => new Promise(ok => { waiting.set(++id, ok); ws.send(JSON.stringify({ id, method, params, sessionId })); });

const problems = [];
/* runs in the page: its height, and what is wider than the window or its stage */
const measure = step => {
  document.querySelectorAll('.an-scrub').forEach(s => { if (step !== null) { s.value = step; s.dispatchEvent(new Event('input')); } });
  const wide = [...document.querySelectorAll('.an-stage')].filter(s => s.scrollWidth > s.clientWidth).map(s => s.closest('figure').id);
  if (document.documentElement.scrollWidth > innerWidth) wide.push('the page');
  return { h: document.documentElement.scrollHeight, wide };
};
async function tab() {
  const { targetId } = await send(undefined, 'Target.createTarget', { url: 'about:blank' });
  const { sessionId } = await send(undefined, 'Target.attachToTarget', { targetId, flatten: true });
  let page = '', loaded;
  listeners.set(sessionId, m => {
    if (m.method === 'Page.loadEventFired') loaded?.();
    // a style or a script that is not there
    const entry = m.method === 'Log.entryAdded' && m.params.entry;
    if (entry && entry.level === 'error' && entry.url?.startsWith('file:')) problems.push(`${page}: ${entry.text} ${entry.url}`);
    if (m.method === 'Runtime.exceptionThrown') problems.push(`${page}: ${m.params.exceptionDetails.exception?.description?.split('\n')[0]}`);
  });
  const s = (method, params) => send(sessionId, method, params);
  await s('Page.enable');
  await s('Runtime.enable');
  await s('Log.enable');
  if (opt.dark) await s('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'dark' }] });
  for (let p; (p = pages.shift());) {
    page = p;
    for (const width of [360, 412, 800, 1200, 390]) {
      await s('Emulation.setDeviceMetricsOverride', { width, height: 900, deviceScaleFactor: 1, mobile: width < 1000 });
      const load = new Promise(ok => { loaded = ok; });
      await s('Page.navigate', { url: 'file://' + path.join(site, p) });
      await load;
      const r = (await s('Runtime.evaluate', { expression: `document.fonts.ready.then(() => (${measure})(${opt.step}))`, awaitPromise: true, returnByValue: true })).result.value;
      r.wide.forEach(w => problems.push(`${p}: ${w} scrolls sideways at ${width} px`));
      if (width !== 1200 && width !== 390) continue;
      // Chrome draws at most 16384 px at once: a longer page becomes several pictures
      for (let y = 0, n = 1; y < r.h; y += 12000, n++) {
        const clip = { x: 0, y, width, height: Math.min(r.h - y, 12000), scale: 1 };
        const shot = await s('Page.captureScreenshot', { captureBeyondViewport: true, clip });
        const name = p.replace(/\.html$/, '').replace(/\W/g, '-') + (width === 390 ? '-phone' : '-wide') + (n > 1 ? `-${n}` : '');
        fs.writeFileSync(path.join(out, name + '.png'), Buffer.from(shot.data, 'base64'));
      }
    }
  }
}
await Promise.all(Array.from({ length: 6 }, tab));
problems.forEach(p => console.log(p));
console.log(`pictures in ${out}, ${problems.length} problems`);
chrome.removeAllListeners('exit');
chrome.on('exit', () => {
  // its helpers may still write for a moment
  fs.rmSync(profile, { recursive: true, force: true, maxRetries: 20, retryDelay: 100 });
  process.exit(problems.length ? 1 : 0);
});
send(undefined, 'Browser.close');
