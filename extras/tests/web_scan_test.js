const vm = require('vm'), fs = require('fs');
const code = fs.readFileSync(process.argv[2], 'utf8');

function mkEl(id) {
  const e = { id, children: [], style: {}, listeners: {}, options: [], className: '', value: '', checked: false, disabled: false, _t: '',
    classList: { _s: new Set(), add(...a) { a.forEach(x => this._s.add(x)); }, remove(...a) { a.forEach(x => this._s.delete(x)); },
      toggle(c, f) { const on = f === undefined ? !this._s.has(c) : f; on ? this._s.add(c) : this._s.delete(c); return on; }, contains(c) { return this._s.has(c); } },
    addEventListener(t, f) { (this.listeners[t] = this.listeners[t] || []).push(f); },
    appendChild(c) { this.children.push(c); return c; }, removeAttribute() {}, setAttribute() {}, getAttribute() { return null; }, focus() {}, blur() {}, click() {}, remove() {} };
  Object.defineProperty(e, 'textContent', { get() { return this._t; }, set(v) { this._t = v; if (v === '') this.children = []; } });
  return e;
}

async function scenario(name, { mode, probs, failCaptureAt = 0, minc = 60 }) {
  const els = {}, posts = []; let captures = 0, seq = probs.slice();
  const sb = { console, setTimeout, clearTimeout, Blob, URL, TextEncoder, AbortController, performance };
  sb.window = sb;
  sb.document = { getElementById: id => (els[id] = els[id] || mkEl(id)), createElement: t => mkEl(t), createTextNode: t => ({ text: t }),
    addEventListener() {}, hidden: false, activeElement: null, body: mkEl('body') };
  sb.Image = class { set src(v) { this._s = v; setTimeout(() => { this.naturalWidth = 640; this.naturalHeight = 480; this.onload && this.onload(); }, 0); } };
  const json = o => ({ ok: true, json: async () => o });
  sb.fetch = async (path, opts = {}) => {
    if (path.startsWith('/api/state')) return json({ run: 0, url: 'https://t.com/models/X/', mode, minc, auto: 0, cam: 1, rssi: -50 });
    if (path.startsWith('/capture')) { captures++; if (failCaptureAt && captures === failCaptureAt) return { ok: false, status: 500 }; return { ok: true, blob: async () => new Blob([new Uint8Array([1, 2, 3])], { type: 'image/jpeg' }) }; }
    if (path.startsWith('/api/result')) { posts.push(opts.body); return json({}); }
    return json({ ok: true });
  };
  sb.tmImage = { load: async () => ({ getTotalClasses: () => 2,
    predict: async (arg) => { if (arg && arg.id === 'canvas') return []; const p = seq.shift(); return [{ className: 'Cat', probability: p }, { className: 'Dog', probability: 1 - p }]; } }) };
  vm.createContext(sb);
  vm.runInContext(code, sb);
  await new Promise(r => setTimeout(r, 60));                       // first poll + model preload
  await els['capture-btn'].listeners.click[0]();                   // tap "Capture & Analyze"
  const body = posts[0] || '';
  const meta = (body.match(/#frames=(\d+);stable=(\d+)/) || []);
  const verdict = els['result-content'].children[0];
  const note = els['result-content'].children[1];
  console.log(name.padEnd(46), '| photos:', String(captures).padEnd(2), '| frames in result:', meta[1], '| agree:', meta[2],
    '| top:', (body.split('\n')[1] || '').replace('\t', ' '), '|', note ? note._t : '(no note)');
  return { captures, body, verdict, note, els };
}

(async () => {
  let ok = true; const chk = (c, m) => { if (!c) { ok = false; console.log('  FAIL:', m); } };
  let r;
  r = await scenario('Balanced, confident first photo (0.95)', { mode: 1, probs: [0.95] });
  chk(r.captures === 1, 'should stop after 1 photo');
  r = await scenario('Balanced, weak then strong (0.6,0.9,0.99)', { mode: 1, probs: [0.6, 0.9, 0.99] });
  chk(r.captures === 3, 'should use 3 photos'); chk(/Cat\t83\./.test(r.body), 'average should be ~83%');
  r = await scenario('Balanced, reaches 90% average early (0.85,0.95)', { mode: 1, probs: [0.85, 0.95, 0.5] });
  chk(r.captures === 2, 'should stop at 2 photos when avg >= 0.90');
  r = await scenario('Fast mode never takes more than 1 (0.55)', { mode: 0, probs: [0.55, 0.55, 0.55] });
  chk(r.captures === 1, 'fast = 1 photo'); chk(r.note._t.startsWith('Uncertain'), '55% < 60% must be UNCERTAIN');
  r = await scenario('Accurate, never confident (0.5 x5)', { mode: 2, probs: [0.5, 0.5, 0.5, 0.5, 0.5] });
  chk(r.captures === 5, 'accurate = up to 5 photos');
  r = await scenario('Camera fails on 2nd photo -> keeps 1st', { mode: 1, probs: [0.7, 0.7, 0.7], failCaptureAt: 2 });
  chk(/#frames=1;/.test(r.body), 'must report the 1 photo it has');
  r = await scenario('Custom min confidence 30 (0.55 is OK)', { mode: 0, probs: [0.55], minc: 30 });
  chk(!r.note._t.startsWith('Uncertain'), '55% >= 30% must NOT be uncertain');
  console.log(ok ? '\nALL WEB TESTS PASSED' : '\nWEB TESTS FAILED');
  process.exit(ok ? 0 : 1);
})();
