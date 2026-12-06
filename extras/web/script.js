(() => {
'use strict';

const $ = (id) => document.getElementById(id);
const ui = {
  settingsBtn: $('settings-btn'), settingsPanel: $('settings-panel'),
  tmUrlInput: $('tm-url-input'), autoAudioToggle: $('auto-audio-toggle'),
  modeSelect: $('mode-select'), mincInput: $('minc-input'), autoSelect: $('auto-select'),
  saveSettingsBtn: $('save-settings-btn'), resetSettingsBtn: $('reset-settings-btn'), settingsStatus: $('settings-status'),
  connDot: $('conn-dot'), connText: $('conn-text'), modelText: $('model-text'),
  captureBtn: $('capture-btn'), captureLabel: $('capture-label'),
  dropZone: $('drop-zone'), fileInput: $('file-input'),
  previewContainer: $('preview-container'), imagePreview: $('image-preview'), cropGuide: $('crop-guide'),
  removeImgBtn: $('remove-img-btn'), badgeContainer: $('badge-container'),
  detectBtn: $('detect-btn'), savePhotoBtn: $('save-photo-btn'),
  resultContainer: $('result-container'), resultContent: $('result-content'), loadingSpinner: $('loading-spinner'),
  audioControls: $('audio-controls'), playBtn: $('play-btn'), stopBtn: $('stop-btn'),
  historyContainer: $('history-container'), historyList: $('history-list'),
  wifiDetails: $('wifi-details'), wifiLine: $('wifi-line'), wifiStats: $('wifi-stats'), wifiSaved: $('wifi-saved'),
  wifiSsid: $('wifi-ssid'), wifiPass: $('wifi-pass'), wifiScanList: $('wifi-scan-list'),
  wifiScanBtn: $('wifi-scan-btn'), wifiAddBtn: $('wifi-add-btn'), wifiReconnectBtn: $('wifi-reconnect-btn'), wifiMsg: $('wifi-msg')
};

const POLL_MS = 1000;          // how often the page asks the ESP32 "was 'image' typed / is auto-scan due?"
const POLL_HIDDEN_MS = 4000;   // slower when the tab is in the background

// Adaptive multi-photo scan: take up to `max` photos, average the probabilities, and stop
// early as soon as the averaged top confidence reaches `stop` (so easy scans stay fast).
const MODES = [
  { max: 1, stop: 0 },        // Fast
  { max: 3, stop: 0.90 },     // Balanced
  { max: 5, stop: 0.95 }      // Accurate
];

let tmModel = null, modelPromise = null, modelUrl = '';
let busy = false, previewUrl = null, lastBlob = null, currentText = '';
let failCount = 0, pollTimer = null, seen = null;
let cfg = { mode: 1, minc: 60, auto: 0 };
const history = [];

const lsGet = (k) => { try { return localStorage.getItem(k); } catch (e) { return null; } };
const lsSet = (k, v) => { try { localStorage.setItem(k, v); } catch (e) { /* ignore */ } };

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}

// ---------- ESP32 API helper (timeout so a lost connection never hangs the page) ----------
async function api(path, opts = {}, timeout = 6000) {
  const ctl = new AbortController();
  const timer = setTimeout(() => ctl.abort(), timeout);
  try {
    const r = await fetch(path, Object.assign({ cache: 'no-store', signal: ctl.signal }, opts));
    if (!r.ok) throw new Error('Camera answered HTTP ' + r.status);
    return r;
  } finally { clearTimeout(timer); }
}

// ---------- Status line ----------
function setConn(ok, st) {
  ui.connDot.className = 'dot ' + (ok ? 'ok' : 'bad');
  ui.connText.textContent = ok
    ? 'Camera online · ' + st.rssi + ' dBm' + (st.cam ? '' : ' · sleeping')
    : 'Camera offline · retrying…';
}
function setModel(text) { ui.modelText.textContent = 'Model: ' + text; }

// ---------- Settings (the ESP32 is the single source of truth) ----------
ui.autoAudioToggle.checked = lsGet('AUTO_AUDIO') === 'true';
ui.autoAudioToggle.addEventListener('change', () => lsSet('AUTO_AUDIO', ui.autoAudioToggle.checked));

ui.settingsBtn.addEventListener('click', () => {
  const hidden = ui.settingsPanel.classList.toggle('hidden');
  if (!hidden) ui.tmUrlInput.focus();
});

function setSelect(sel, value) {
  const v = String(value);
  if (!Array.from(sel.options).some((o) => o.value === v)) {
    const o = el('option', '', v + ' s');
    o.value = v;
    sel.appendChild(o);
  }
  sel.value = v;
}

// Copy a setting into its field only when it CHANGED on the device (Serial Monitor, another
// browser...) so a half-edited field is never overwritten by the background poll.
function syncSettingsUI(st) {
  const first = !seen;
  if (first || st.url !== seen.url) ui.tmUrlInput.value = st.url;
  if (first || st.mode !== seen.mode) ui.modeSelect.value = String(st.mode);
  if (first || st.minc !== seen.minc) ui.mincInput.value = st.minc;
  if (first || st.auto !== seen.auto) setSelect(ui.autoSelect, st.auto);
  seen = { url: st.url, mode: st.mode, minc: st.minc, auto: st.auto };
}
function forceSync() {
  if (!seen) return;
  ui.tmUrlInput.value = seen.url;
  ui.modeSelect.value = String(seen.mode);
  ui.mincInput.value = seen.minc;
  setSelect(ui.autoSelect, seen.auto);
}

function settingsMsg(text, color) {
  ui.settingsStatus.textContent = text;
  ui.settingsStatus.style.color = color || '';
}

async function postConfig(body) {
  const r = await api('/api/config', {
    method: 'POST',
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body
  });
  const j = await r.json();
  if (!j.ok) throw new Error(j.err || 'Settings rejected');
  await pollState();
  forceSync();
}

ui.saveSettingsBtn.addEventListener('click', async () => {
  lsSet('AUTO_AUDIO', ui.autoAudioToggle.checked);
  ui.saveSettingsBtn.disabled = true;
  try {
    await postConfig(new URLSearchParams({
      url: ui.tmUrlInput.value.trim(), mode: ui.modeSelect.value,
      minc: ui.mincInput.value.trim(), auto: ui.autoSelect.value
    }).toString());
    settingsMsg('Saved to the ESP32-CAM!', 'var(--success)');
    setTimeout(() => { settingsMsg('', ''); ui.settingsPanel.classList.add('hidden'); }, 900);
  } catch (e) {
    settingsMsg(e.message, 'var(--error)');
  } finally { ui.saveSettingsBtn.disabled = false; }
});

ui.resetSettingsBtn.addEventListener('click', async () => {
  try {
    await postConfig('reset=1');
    settingsMsg('Back to the sketch defaults.', 'var(--success)');
  } catch (e) { settingsMsg(e.message, 'var(--error)'); }
});

// ---------- Teachable Machine model (preloaded + warmed up in the background) ----------
function ensureModel() {
  if (tmModel) return Promise.resolve(tmModel);
  if (modelPromise) return modelPromise;
  if (!modelUrl) return Promise.reject(new Error('Teachable Machine URL missing. Tap the gear icon and add it.'));
  if (!window.tmImage) return Promise.reject(new Error('Teachable Machine library did not load. This phone/PC needs internet access.'));
  const url = modelUrl;
  setModel('loading…');
  modelPromise = window.tmImage.load(url + 'model.json', url + 'metadata.json')
    .then(async (m) => {
      if (url !== modelUrl) return ensureModel();             // URL changed while loading
      setModel('warming up…');
      try {                                                    // first predict compiles WebGL shaders: do it now
        const c = document.createElement('canvas');
        c.width = c.height = 224;
        await m.predict(c);
      } catch (e) { /* warm-up is optional */ }
      tmModel = m;
      setModel('ready (' + m.getTotalClasses() + ' classes)');
      return m;
    })
    .catch((e) => {
      modelPromise = null;
      setModel('error');
      throw new Error('Could not load the model. Check the URL and that it was shared. (' + e.message + ')');
    });
  return modelPromise;
}

// ---------- Poll the ESP32 (Serial "image" command, auto-scan timer, settings changes) ----------
async function pollState() {
  const st = await (await api('/api/state' + (document.hidden ? '?h=1' : ''), {}, 4000)).json();
  cfg = { mode: st.mode, minc: st.minc, auto: st.auto };
  setConn(true, st);
  syncSettingsUI(st);
  if (st.url !== modelUrl) {
    modelUrl = st.url;
    tmModel = null; modelPromise = null;
    if (modelUrl) ensureModel().catch(() => {}); else setModel('no URL set');
  }
  if (st.run) scanCamera();
}

async function pollLoop() {
  try { await pollState(); failCount = 0; }
  catch (e) { failCount++; setConn(false); }
  const base = document.hidden ? POLL_HIDDEN_MS : POLL_MS;
  pollTimer = setTimeout(pollLoop, failCount ? Math.min(base * (1 + failCount), 8000) : base);
}
document.addEventListener('visibilitychange', () => {
  if (!document.hidden) { clearTimeout(pollTimer); pollLoop(); }
});


// ---------- WiFi panel (status, saved networks, scan, add / forget) ----------
let wifiInterval = null, wifiScanTimer = null;
function wifiSay(text, color) { ui.wifiMsg.textContent = text; ui.wifiMsg.style.color = color || ''; }
function fmtDur(sec) {
  if (sec < 60) return sec + ' s';
  if (sec < 3600) return Math.floor(sec / 60) + ' min';
  return Math.floor(sec / 3600) + ' h ' + Math.floor((sec % 3600) / 60) + ' min';
}

function renderWifi(j) {
  ui.wifiLine.textContent = j.con
    ? 'Connected to "' + j.ssid + '" · ' + j.rssi + ' dBm · channel ' + j.ch + ' · ' + j.ip
    : (j.ap ? 'Not connected · setup hotspot "' + j.apssid + '" is on (http://' + j.apip + ')' : 'Not connected · retrying…');
  let st = 'Joined ' + j.conn + '×, dropped ' + j.drops + '×';
  if (j.drops) st += ' (last: ' + j.reason + ')';
  if (j.con) st += ' · online ' + fmtDur(j.up) + ' · joined in ' + j.ttc + ' ms' + (j.fast ? ' (fast)' : '');
  ui.wifiStats.textContent = st;

  ui.wifiSaved.textContent = '';
  j.saved.forEach((name) => {
    const li = el('li');
    li.appendChild(el('span', '', name));
    const b = el('button', '', 'Forget');
    b.type = 'button';
    b.addEventListener('click', () => wifiAction('forget=' + encodeURIComponent(name), 'Forgotten.'));
    li.appendChild(b);
    ui.wifiSaved.appendChild(li);
  });

  ui.wifiScanList.textContent = '';
  (j.scan || []).forEach((n) => {
    const o = el('option');
    o.value = n.s;
    o.label = n.r + ' dBm' + (n.o ? ' · open' : '');
    ui.wifiScanList.appendChild(o);
  });
  clearTimeout(wifiScanTimer);
  if (j.scanning) wifiScanTimer = setTimeout(wifiLoad, 1200);
}

async function wifiLoad() {
  try { renderWifi(await (await api('/api/wifi', {}, 4000)).json()); }
  catch (e) { ui.wifiLine.textContent = 'Camera not reachable right now.'; }
}

async function wifiAction(body, okText) {
  try {
    const j = await (await api('/api/wifi', {
      method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body
    }, 6000)).json();
    if (!j.ok) throw new Error(j.err || 'Failed');
    if (okText) wifiSay(okText, 'var(--success)');
    await wifiLoad();
    return true;
  } catch (e) { wifiSay(e.message, 'var(--error)'); return false; }
}

ui.wifiDetails.addEventListener('toggle', () => {
  clearInterval(wifiInterval);
  clearTimeout(wifiScanTimer);
  if (ui.wifiDetails.open) { wifiLoad(); wifiInterval = setInterval(wifiLoad, 4000); }
});
ui.wifiScanBtn.addEventListener('click', async () => { wifiSay('Scanning…', ''); if (await wifiAction('scan=1', 'Pick a network from the list.')) wifiLoad(); });
ui.wifiReconnectBtn.addEventListener('click', () => wifiAction('connect=1', 'Reconnecting…'));
ui.wifiAddBtn.addEventListener('click', async () => {
  const ssid = ui.wifiSsid.value.trim();
  if (!ssid) { wifiSay('Type or pick a network name first.', 'var(--error)'); return; }
  const ok = await wifiAction(new URLSearchParams({ add: '1', ssid, pass: ui.wifiPass.value }).toString(),
    'Saved. If it is not the network you are on, the camera uses it when it is the strongest or the current one drops.');
  if (ok) { ui.wifiPass.value = ''; ui.wifiSsid.value = ''; }
});

// ---------- Busy / loading state ----------
function setBusy(on, label) {
  busy = on;
  ui.captureBtn.disabled = on;
  ui.detectBtn.disabled = on;
  ui.loadingSpinner.classList.toggle('hidden', !on);
  ui.captureLabel.textContent = on ? (label || 'Working…') : 'Capture & Analyze';
  if (on) ui.resultContainer.classList.remove('hidden');
}
function setLabel(text) { if (busy) ui.captureLabel.textContent = text; }

function showError(e) {
  console.error(e);
  ui.resultContainer.classList.remove('hidden');
  ui.resultContent.textContent = '';
  const p = el('p', 'result-error');
  p.appendChild(el('strong', '', 'Error: '));
  p.appendChild(document.createTextNode(e && e.message ? e.message : String(e)));
  ui.resultContent.appendChild(p);
}

// ---------- Images ----------
// IMPORTANT: the model must receive the photo at its REAL pixel size. A detached Image() has
// width/height = natural size. (Feeding the visible <img> is wrong: CSS can squash it.)
function loadImage(blob) {
  return new Promise((resolve, reject) => {
    const url = URL.createObjectURL(blob);
    const im = new Image();
    im.onload = () => resolve({ im, url, blob });
    im.onerror = () => { URL.revokeObjectURL(url); reject(new Error('The image could not be decoded.')); };
    im.src = url;
  });
}

function showFrame(f, label) {
  const old = previewUrl;
  previewUrl = f.url;
  lastBlob = f.blob;
  ui.imagePreview.src = f.url;
  ui.previewContainer.classList.remove('hidden');
  ui.dropZone.classList.add('hidden');
  ui.badgeContainer.textContent = '';
  ui.badgeContainer.appendChild(el('span', 'badge', label));
  // The Teachable Machine model analyses the CENTRE SQUARE: draw it.
  const w = f.im.naturalWidth, h = f.im.naturalHeight;
  if (w >= h) { ui.cropGuide.style.width = (h / w * 100) + '%'; ui.cropGuide.style.height = '100%'; }
  else { ui.cropGuide.style.width = '100%'; ui.cropGuide.style.height = (w / h * 100) + '%'; }
  if (old) URL.revokeObjectURL(old);                      // no memory leaks
}

function resetImage() {
  ui.fileInput.value = '';
  if (previewUrl) { URL.revokeObjectURL(previewUrl); previewUrl = null; }
  lastBlob = null;
  ui.imagePreview.removeAttribute('src');
  ui.previewContainer.classList.add('hidden');
  ui.dropZone.classList.remove('hidden');
  ui.resultContainer.classList.add('hidden');
  stopAudio();
}

async function fetchFrame() {
  return (await api('/capture?t=' + Date.now(), {}, 12000)).blob();
}

// ---------- The scan ----------
async function runScan(kind, file) {
  if (busy) return;
  const camera = kind === 'camera';
  setBusy(true, camera ? 'Capturing…' : 'Analyzing…');
  ui.resultContent.textContent = '';
  ui.audioControls.classList.add('hidden');
  stopAudio();
  const t0 = performance.now();
  try {
    const plan = camera ? (MODES[cfg.mode] || MODES[1]) : MODES[0];
    // first photo and the model load run at the same time
    const [firstBlob, model] = await Promise.all([camera ? fetchFrame() : Promise.resolve(file), ensureModel()]);

    let blob = firstBlob, sum = null, names = null, frames = 0, nextP = null;
    const votes = {};
    for (let i = 0; i < plan.max; i++) {
      try {
        if (i > 0) { setLabel('Photo ' + (i + 1) + ' of ' + plan.max + '…'); blob = await nextP; }
        // Pipelining: the NEXT photo is already travelling from the camera while this one is analysed.
        if (camera && i + 1 < plan.max) { nextP = fetchFrame(); nextP.catch(() => {}); }
        const f = await loadImage(blob);
        showFrame(f, camera ? 'ESP32-CAM' : 'Upload');
        setLabel('Analyzing…');
        const preds = await model.predict(f.im);
        if (!sum) { names = preds.map((p) => p.className); sum = new Array(preds.length).fill(0); }
        let best = 0;
        preds.forEach((p, k) => { sum[k] += p.probability; if (p.probability > preds[best].probability) best = k; });
        votes[names[best]] = (votes[names[best]] || 0) + 1;
        frames++;
      } catch (e) {
        if (frames === 0) throw e;                         // keep what we already have
        break;
      }
      if (plan.stop && Math.max.apply(null, sum) / frames >= plan.stop - 1e-6) break;   // confident enough: stop early
    }

    const avg = names.map((n, k) => ({ className: n, probability: sum[k] / frames }))
                     .sort((a, b) => b.probability - a.probability);
    const top = avg[0];
    const meta = { frames, stable: votes[top.className] || 0, ms: Math.round(performance.now() - t0) };
    meta.unc = top.probability * 100 < cfg.minc;

    renderResult(avg, meta);
    sendResult(avg, meta);
    addHistory(top, meta.unc);
    const pct = (top.probability * 100).toFixed(0);
    handleAutoPlay(meta.unc
      ? 'I am not sure. My best guess is ' + top.className + ', at ' + pct + ' percent.'
      : 'I am ' + pct + ' percent sure this is ' + top.className + '.');
  } catch (e) { showError(e); }
  finally { setBusy(false); }
}
const scanCamera = () => runScan('camera');

function renderResult(preds, m) {
  ui.resultContent.textContent = '';
  const top = preds[0];

  const verdict = el('div', 'verdict' + (m.unc ? ' warn' : ''));
  verdict.appendChild(el('span', 'verdict-label', top.className));          // textContent: no HTML injection
  verdict.appendChild(el('span', 'verdict-pct', (top.probability * 100).toFixed(0) + '%'));
  ui.resultContent.appendChild(verdict);

  let note = m.frames + (m.frames === 1 ? ' photo' : ' photos');
  if (m.frames > 1) note += ' · agree ' + m.stable + '/' + m.frames;
  note += ' · ' + (m.ms / 1000).toFixed(1) + ' s';
  if (m.unc) note = 'Uncertain (below ' + cfg.minc + '%) · ' + note;
  ui.resultContent.appendChild(el('div', 'verdict-note' + (m.unc ? ' warn' : ''), note));

  const ul = el('ul');
  preds.forEach((p, i) => {
    if (i > 0 && p.probability <= 0.005) return;                              // hide background noise
    const pct = (p.probability * 100).toFixed(1);
    const li = el('li');
    const row = el('div', 'metric-row');
    row.appendChild(el('strong', '', p.className));
    row.appendChild(el('span', '', pct + '%'));
    const track = el('div', 'progress-bar-track');
    const fill = el('div', 'progress-bar-fill');
    track.appendChild(fill);
    li.appendChild(row); li.appendChild(track);
    ul.appendChild(li);
    setTimeout(() => { fill.style.width = pct + '%'; }, 50);
  });
  ui.resultContent.appendChild(ul);
}

// Sends the result to the ESP32 so it appears in the Arduino Serial Monitor.
// Plain text: a "#frames=..;stable=..;ms=.." line, then "label<TAB>percent" lines (best first).
function sendResult(preds, m) {
  const enc = new TextEncoder();
  let body = '#frames=' + m.frames + ';stable=' + m.stable + ';ms=' + m.ms + '\n';
  for (const p of preds.slice(0, 8)) {
    const line = p.className.replace(/[\t\r\n]+/g, ' ').slice(0, 40) + '\t' + (p.probability * 100).toFixed(1) + '\n';
    if (enc.encode(body + line).length > 560) break;
    body += line;
  }
  api('/api/result', { method: 'POST', headers: { 'Content-Type': 'text/plain' }, body }, 4000).catch(() => {});
}

function addHistory(top, unc) {
  history.unshift({ label: top.className, pct: top.probability * 100, unc, t: new Date() });
  if (history.length > 8) history.pop();
  ui.historyList.textContent = '';
  history.forEach((h) => {
    const li = el('li', h.unc ? 'unc' : '');
    li.appendChild(el('span', '', h.label + ' · ' + h.pct.toFixed(0) + '%' + (h.unc ? ' (uncertain)' : '')));
    li.appendChild(el('span', '', h.t.toLocaleTimeString()));
    ui.historyList.appendChild(li);
  });
  ui.historyContainer.classList.remove('hidden');
}

// ---------- Text to speech ----------
function speakText(text) {
  stopAudio();
  if (!text || !window.speechSynthesis) return;
  const u = new SpeechSynthesisUtterance(text);
  u.lang = 'en-US'; u.rate = 0.95; u.pitch = 1.0;
  window.speechSynthesis.speak(u);
}
function stopAudio() { if (window.speechSynthesis) window.speechSynthesis.cancel(); }
function handleAutoPlay(text) {
  currentText = text;
  ui.audioControls.classList.remove('hidden');
  if (ui.autoAudioToggle.checked) speakText(text);
}
ui.playBtn.addEventListener('click', () => speakText(currentText));
ui.stopBtn.addEventListener('click', stopAudio);

// ---------- Upload / drag & drop (test without the camera) ----------
async function handleFile(file) {
  if (!file || !file.type.startsWith('image/')) return;
  ui.resultContainer.classList.add('hidden');
  try { showFrame(await loadImage(file), 'Upload'); } catch (e) { showError(e); }
}
ui.dropZone.addEventListener('click', () => ui.fileInput.click());
ui.fileInput.addEventListener('change', (e) => handleFile(e.target.files[0]));
ui.dropZone.addEventListener('dragover', (e) => { e.preventDefault(); ui.dropZone.style.borderColor = 'var(--primary)'; });
ui.dropZone.addEventListener('dragleave', () => { ui.dropZone.style.borderColor = 'var(--border)'; });
ui.dropZone.addEventListener('drop', (e) => {
  e.preventDefault();
  ui.dropZone.style.borderColor = 'var(--border)';
  if (e.dataTransfer.files && e.dataTransfer.files.length) handleFile(e.dataTransfer.files[0]);
});
ui.removeImgBtn.addEventListener('click', resetImage);

// Save the photo (handy for collecting TRAINING images with the ESP32-CAM itself)
ui.savePhotoBtn.addEventListener('click', () => {
  if (!lastBlob || !previewUrl) return;
  const ext = /png/.test(lastBlob.type) ? 'png' : /webp/.test(lastBlob.type) ? 'webp' : 'jpg';
  const d = new Date(), p = (n) => String(n).padStart(2, '0');
  const a = document.createElement('a');
  a.href = previewUrl;
  a.download = 'esp32cam_' + d.getFullYear() + p(d.getMonth() + 1) + p(d.getDate()) + '_' +
               p(d.getHours()) + p(d.getMinutes()) + p(d.getSeconds()) + '.' + ext;
  document.body.appendChild(a); a.click(); a.remove();
});

ui.captureBtn.addEventListener('click', scanCamera);
ui.detectBtn.addEventListener('click', () => { if (lastBlob) runScan('blob', lastBlob); });

// ---------- Start ----------
pollLoop();
})();
