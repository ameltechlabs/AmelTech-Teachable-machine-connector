// Runs the REAL extras/web/script.js against a mock DOM, a mock ESP32-CAM and a mock model.
//   node extras/tests/web_scan_test.js extras/web/script.js        (Node 18 or newer)
const vm = require('vm'), fs = require('fs');
const code = fs.readFileSync(process.argv[2], 'utf8');

function mkEl(id) {
  const e = { id, children: [], style: {}, listeners: {}, options: [], className: '', value: '', checked: false, disabled: false, open: false, _t: '',
    classList: { _s: new Set(), add(...a) { a.forEach(x => this._s.add(x)); }, remove(...a) { a.forEach(x => this._s.delete(x)); },
      toggle(c, f) { const on = f === undefined ? !this._s.has(c) : f; on ? this._s.add(c) : this._s.delete(c); return on; }, contains(c) { return this._s.has(c); } },
    addEventListener(t, f) { (this.listeners[t] = this.listeners[t] || []).push(f); },
    appendChild(c) { this.children.push(c); return c; }, removeAttribute() {}, setAttribute() {}, getAttribute() { return null; }, focus() {}, blur() {}, click() {}, remove() {} };
  Object.defineProperty(e, 'textContent', { get() { return this._t; }, set(v) { this._t = v; if (v === '') this.children = []; } });
  return e;
}

async function scenario(name, { mode, probs, failCaptureAt = 0, minc = 60, hidden = false, wifi = false }) {
  const els = {}, posts = [], paths = [], wifiPosts = []; let captures = 0, wifiGets = 0, seq = probs.slice();
  const timers = [];
  const sb = { console, setTimeout, clearTimeout, Blob, URL, TextEncoder, AbortController, performance, URLSearchParams,
    setInterval: (f, ms) => { const t = setInterval(f, ms); timers.push(t); return t; }, clearInterval };
  sb.window = sb;
  sb.document = { getElementById: id => (els[id] = els[id] || mkEl(id)), createElement: t => mkEl(t), createTextNode: t => ({ text: t }),
    addEventListener() {}, hidden, activeElement: null, body: mkEl('body') };
  sb.Image = class { set src(v) { this._s = v; setTimeout(() => { this.naturalWidth = 640; this.naturalHeight = 480; this.onload && this.onload(); }, 0); } };
  const json = o => ({ ok: true, json: async () => o });
  sb.fetch = async (path, opts = {}) => {
    paths.push(path);
    if (path.startsWith('/api/state')) return json({ run: 0, url: 'https://t.com/models/X/', mode, minc, auto: 0, cam: 1, rssi: -50 });
    if (path.startsWith('/capture')) { captures++; if (failCaptureAt && captures === failCaptureAt) return { ok: false, status: 500 }; return { ok: true, blob: async () => new Blob([new Uint8Array([1, 2, 3])], { type: 'image/jpeg' }) }; }
    if (path.startsWith('/api/result')) { posts.push(opts.body); return json({}); }
    if (path.startsWith('/api/wifi')) {
      if (opts.method === 'POST') { wifiPosts.push(opts.body); return json({ ok: !/ssid=bad/.test(opts.body), err: 'Password must be 8-63 characters' }); }
      wifiGets++;
      return json({ con: 1, ssid: 'Home', ip: '192.168.1.50', rssi: -55, ch: 6, ap: 0, apssid: '', apip: '', scanning: 0, conn: 4, drops: 2, reason: 'beacon timeout (signal lost)',
        up: 4000, ttc: 640, fast: 1, known: 2, saved: ['Cafe', 'Office'], scan: [{ s: 'Home', r: -50, o: 0 }, { s: 'Guest', r: -70, o: 1 }] });
    }
    return json({ ok: true });
  };
  sb.tmImage = { load: async () => ({ getTotalClasses: () => 2,
    predict: async (arg) => { if (arg && arg.id === 'canvas') return []; const p = seq.shift(); return [{ className: 'Cat', probability: p }, { className: 'Dog', probability: 1 - p }]; } }) };
  vm.createContext(sb);
  vm.runInContext(code, sb);
  await new Promise(r => setTimeout(r, 60));                       // first poll + model preload
  let out = { els, posts, paths, wifiPosts, timers };
  if (probs.length) {
    await els['capture-btn'].listeners.click[0]();                 // tap "Capture & Analyze"
    const body = posts[0] || '';
    const meta = (body.match(/#frames=(\d+);stable=(\d+)/) || []);
    const note = els['result-content'].children[1];
    out = Object.assign(out, { captures, frames: +meta[1], body, note });
    console.log(name.padEnd(46), '| frames:', meta[1], '| camera requests:', captures, '| top:', (body.split('\n')[1] || '').replace('\t', ' '), '|', note ? note._t : '(no note)');
  }
  if (wifi) {
    const d = els['wifi-details']; d.open = true; await d.listeners.toggle[0](); await new Promise(r => setTimeout(r, 30));
    out.getsAfterOpen = wifiGets;
    out.wifiGetsFn = () => wifiGets;
  }
  timers.forEach(t => clearInterval(t));
  return out;
}

(async () => {
  let ok = true; const chk = (c, m) => { if (!c) { ok = false; console.log('  FAIL:', m); } };
  let r;
  console.log('--- scan algorithm ---');
  r = await scenario('Balanced, confident first photo (0.95)', { mode: 1, probs: [0.95] });
  chk(r.frames === 1, 'uses 1 photo'); chk(r.captures <= 2, 'at most ONE speculative extra fetch');
  r = await scenario('Balanced, weak then strong (0.6,0.9,0.99)', { mode: 1, probs: [0.6, 0.9, 0.99] });
  chk(r.frames === 3 && r.captures === 3, '3 photos, no waste'); chk(/Cat\t83\./.test(r.body), 'average ~83%');
  r = await scenario('Balanced, 90% average reached at 2 (0.85,0.95)', { mode: 1, probs: [0.85, 0.95, 0.5] });
  chk(r.frames === 2, 'stops at 2 photos');
  r = await scenario('Fast mode: 1 photo, no prefetch (0.55)', { mode: 0, probs: [0.55, 0.55, 0.55] });
  chk(r.frames === 1 && r.captures === 1, 'fast = exactly 1 camera request'); chk(r.note._t.startsWith('Uncertain'), '55% < 60% is UNCERTAIN');
  r = await scenario('Accurate, never confident (0.5 x5)', { mode: 2, probs: [0.5, 0.5, 0.5, 0.5, 0.5] });
  chk(r.frames === 5 && r.captures === 5, '5 photos');
  r = await scenario('Camera fails on 2nd photo -> keeps 1st', { mode: 1, probs: [0.7, 0.7, 0.7], failCaptureAt: 2 });
  chk(r.frames === 1, 'reports the 1 photo it has');
  r = await scenario('Custom min confidence 30 (0.55 is OK)', { mode: 0, probs: [0.55], minc: 30 });
  chk(!r.note._t.startsWith('Uncertain'), '55% >= 30% is NOT uncertain');

  console.log('--- polling ---');
  r = await scenario('Visible tab polls without the hidden flag', { mode: 1, probs: [] });
  chk(r.paths.some(p => p === '/api/state'), 'plain /api/state');
  r = await scenario('Hidden tab tells the ESP32 (?h=1)', { mode: 1, probs: [], hidden: true });
  chk(r.paths.some(p => p === '/api/state?h=1'), 'hidden flag sent'); console.log('  paths:', r.paths.filter(p => p.startsWith('/api/state')).join(', '));

  console.log('--- WiFi panel ---');
  r = await scenario('WiFi panel', { mode: 1, probs: [], wifi: true });
  const e = r.els;
  chk(r.getsAfterOpen >= 1, 'GET /api/wifi when the panel opens');
  chk(/Home/.test(e['wifi-line']._t) && /-55 dBm/.test(e['wifi-line']._t) && /192\.168\.1\.50/.test(e['wifi-line']._t), 'status line: ' + e['wifi-line']._t);
  chk(/dropped 2/.test(e['wifi-stats']._t) && /beacon timeout/.test(e['wifi-stats']._t) && /fast/.test(e['wifi-stats']._t), 'stats line: ' + e['wifi-stats']._t);
  chk(e['wifi-saved'].children.length === 2, 'two saved networks listed');
  chk(e['wifi-scan-list'].children.length === 2 && e['wifi-scan-list'].children[1].value === 'Guest', 'scan results in the datalist');
  // add a network
  e['wifi-ssid'].value = 'NewNet'; e['wifi-pass'].value = 'secret123';
  await e['wifi-add-btn'].listeners.click[0]();
  chk(r.wifiPosts.some(b => /add=1/.test(b) && /ssid=NewNet/.test(b) && /pass=secret123/.test(b)), 'POST add body: ' + r.wifiPosts.join(' | '));
  chk(e['wifi-pass'].value === '' && e['wifi-ssid'].value === '', 'fields cleared after a successful save');
  // rejected network keeps fields and shows the error
  e['wifi-ssid'].value = 'bad'; e['wifi-pass'].value = '123';
  await e['wifi-add-btn'].listeners.click[0]();
  chk(/Password must be/.test(e['wifi-msg']._t) && e['wifi-ssid'].value === 'bad', 'error shown: ' + e['wifi-msg']._t);
  // forget + scan + reconnect
  await e['wifi-saved'].children[0].children[1].listeners.click[0]();
  chk(r.wifiPosts.some(b => b === 'forget=Cafe'), 'forget=Cafe sent');
  await e['wifi-scan-btn'].listeners.click[0](); chk(r.wifiPosts.includes('scan=1'), 'scan=1 sent');
  await e['wifi-reconnect-btn'].listeners.click[0](); chk(r.wifiPosts.includes('connect=1'), 'connect=1 sent');
  // closing the panel stops the refresh timer
  e['wifi-details'].open = false; await e['wifi-details'].listeners.toggle[0]();
  const g1 = r.wifiGetsFn(); await new Promise(res => setTimeout(res, 50)); chk(r.wifiGetsFn() === g1, 'no more refreshes after closing');

  console.log(ok ? '\nALL WEB TESTS PASSED' : '\nWEB TESTS FAILED');
  process.exit(ok ? 0 : 1);
})();
