// SPDX-License-Identifier: MIT OR GPL-2.0-only
// tabs.js <pages> <rounds>: Chrome, headless, with every *.html of the directory in a tab of its own. Each tab comes
// to the front in turn, <rounds> times, without a pause. In front it looks a word up in its text, lays the page out
// again at another width and draws, so that it needs its memory back. Started by init.sh: writes /tmp/ready once all
// tabs are loaded, and starts once /tmp/go is there. Prints the times per switch as a LATENCY line.
'use strict';
const { spawn } = require('child_process');
const fs = require('fs');
const [dir, rounds] = [process.argv[2], Number(process.argv[3])];
const sleep = ms => new Promise(r => setTimeout(r, ms));
const PORT = 9222;

const chrome = spawn('google-chrome', ['--headless=new', '--no-sandbox', '--disable-gpu', '--no-first-run', '--user-data-dir=/tmp/chrome',
    '--disable-extensions', '--disable-background-networking', '--disable-component-update', '--disable-sync', '--disable-dev-shm-usage',
    '--window-size=1280,900', `--remote-debugging-port=${PORT}`, 'about:blank'], { stdio: 'ignore' });
chrome.on('exit', c => { console.log('chrome ended', c); process.exit(1); });

// one connection to a tab or to the browser, call(method, params) gives the answer
async function connect(url) {
    const ws = new WebSocket(url), waiting = new Map();
    let id = 0;
    await new Promise((ok, bad) => { ws.onopen = ok; ws.onerror = bad; });
    ws.onmessage = m => { const d = JSON.parse(m.data), w = waiting.get(d.id); if (w) { waiting.delete(d.id); d.error ? w[1](new Error(d.error.message)) : w[0](d.result); } };
    ws.onclose = () => { for (const w of waiting.values()) w[1](new Error('the tab is gone')); };
    return (method, params = {}) => new Promise((ok, bad) => { waiting.set(++id, [ok, bad]); ws.send(JSON.stringify({ id, method, params })); });
}
async function evaluate(tab, expression) {
    const r = await tab('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
    if (r.exceptionDetails) throw new Error(JSON.stringify(r.exceptionDetails));
    return r.result.value;
}
// what a tab does in front. The mark tells whether Chrome dropped the page and loaded it again
const WORK = r => `(async () => {
    const hits = document.body.textContent.split('the').length;
    document.body.style.width = ${r % 2 ? "'70%'" : "'95%'"};
    let h = 0; for (const e of document.querySelectorAll('p, h2, h3, li, td')) h += e.offsetHeight;
    window.scrollTo(0, (${r} * 0.13 % 1) * document.body.scrollHeight);
    await new Promise(f => requestAnimationFrame(() => requestAnimationFrame(f)));
    return [window.mark === 1, hits, h];
})()`;

(async () => {
    let info;
    for (let k = 0; ; k++) {
        try { info = await (await fetch(`http://127.0.0.1:${PORT}/json/version`)).json(); break; } catch (e) { if (k > 600) throw e; await sleep(100); }
    }
    const browser = await connect(info.webSocketDebuggerUrl), tabs = [];
    for (const f of fs.readdirSync(dir).filter(f => f.endsWith('.html')).sort()) {
        const { targetId } = await browser('Target.createTarget', { url: `file://${dir}/${f}` });
        const tab = await connect(`ws://127.0.0.1:${PORT}/devtools/page/${targetId}`);
        while (await evaluate(tab, `document.readyState === 'complete' && location.protocol === 'file:'`) !== true) await sleep(50);
        await evaluate(tab, 'window.mark = 1');
        await evaluate(tab, WORK(0));
        tabs.push([targetId, tab]);
    }
    fs.writeFileSync('/tmp/ready', '');
    while (!fs.existsSync('/tmp/go')) await sleep(10);
    const times = [];
    let reloaded = 0;
    for (let r = 1; r <= rounds; r++)
        for (const [targetId, tab] of tabs) {
            const t = process.hrtime.bigint();
            await browser('Target.activateTarget', { targetId });
            if (!(await evaluate(tab, WORK(r)))[0]) reloaded++;
            times.push(Number(process.hrtime.bigint() - t) / 1000);
        }
    times.sort((a, b) => a - b);
    const q = f => Math.round(times[Math.floor(f * (times.length - 1))]);
    console.log(`LATENCY p50_us ${q(0.5)} p95_us ${q(0.95)} max_us ${q(1)} switches ${times.length} reloaded ${reloaded}`);
    chrome.removeAllListeners('exit'); chrome.kill('SIGKILL');
    process.exit(reloaded ? 1 : 0);
})().catch(e => { console.log('tabs.js:', e.message); chrome.kill('SIGKILL'); process.exit(1); });
