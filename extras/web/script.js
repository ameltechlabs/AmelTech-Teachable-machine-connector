(() => {
'use strict';

const $ = (id) => document.getElementById(id);
const ui = {
  settingsBtn: $('settings-btn'), settingsPanel: $('settings-panel'),
  tmUrlInput: $('tm-url-input'), autoAudioToggle: $('auto-audio-toggle'),
  saveSettingsBtn: $('save-settings-btn'), settingsStatus: $('settings-status'),
  connDot: $('conn-dot'), connText: $('conn-text'), modelText: $('model-text'),
  captureBtn: $('capture-btn'), captureLabel: $('capture-label'),
  dropZone: $('drop-zone'), fileInput: $('file-input'),
  previewContainer: $('preview-container'), imagePreview: $('image-preview'),
  removeImgBtn: $('remove-img-btn'), badgeContainer: $('badge-container'),
  detectBtn: $('detect-btn'),
  resultContainer: $('result-container'), resultContent: $('result-content'),
  loadingSpinner: $('loading-spinner'),
  audioControls: $('audio-controls'), playBtn: $('play-btn'), stopBtn: $('stop-btn')
};

const POLL_MS = 1500;          // how often the page asks the ESP32 "was 'image' typed?"
const POLL_HIDDEN_MS = 4000;   // slower when the tab is in the background

let tmModel = null, modelPromise = null, modelUrl = '';
let busy = false, objectUrl = null, currentText = '';
let failCount = 0, pollTimer = null;

const lsGet = (k) => { try { return localStorage.getItem(k); } catch (e) { return null; } };
const lsSet = (k, v) => { try { localStorage.setItem(k, v); } catch (e) { /* ignore */ } };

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
  ui.connText.textContent = ok ? 'Camera online · ' + st.rssi + ' dBm' : 'Camera offline · retrying…';
}
function setModel(text) { ui.modelText.textContent = 'Model: ' + text; }

// ---------- Settings ----------
ui.autoAudioToggle.checked = lsGet('AUTO_AUDIO') === 'true';
ui.autoAudioToggle.addEventListener('change', () => lsSet('AUTO_AUDIO', ui.autoAudioToggle.checked));

ui.settingsBtn.addEventListener('click', () => {
  const hidden = ui.settingsPanel.classList.toggle('hidden');
  if (!hidden) ui.tmUrlInput.focus();
});

function settingsMsg(text, color) {
  ui.settingsStatus.textContent = text;
  ui.settingsStatus.style.color = color;
}

ui.saveSettingsBtn.addEventListener('click', async () => {
  lsSet('AUTO_AUDIO', ui.autoAudioToggle.checked);
  ui.saveSettingsBtn.disabled = true;
  try {
    const r = await api('/api/config', {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: 'url=' + encodeURIComponent(ui.tmUrlInput.value.trim())
    });
    const j = await r.json();
    if (!j.ok) throw new Error('Invalid URL. Use https://teachablemachine.withgoogle.com/models/XXXX/');
    ui.tmUrlInput.blur();
    await pollState();
    settingsMsg('Saved to the ESP32-CAM!', 'var(--success)');
    setTimeout(() => { settingsMsg('', ''); ui.settingsPanel.classList.add('hidden'); }, 900);
  } catch (e) {
    settingsMsg(e.message, 'var(--error)');
  } finally { ui.saveSettingsBtn.disabled = false; }
});

// ---------- Teachable Machine model (preloaded in the background) ----------
function ensureModel() {
  if (tmModel) return Promise.resolve(tmModel);
  if (modelPromise) return modelPromise;
  if (!modelUrl) return Promise.reject(new Error('Teachable Machine URL missing. Tap the gear icon and add it.'));
  if (!window.tmImage) return Promise.reject(new Error('Teachable Machine library did not load. This phone/PC needs internet access.'));
  const url = modelUrl;
  setModel('loading…');
  modelPromise = window.tmImage.load(url + 'model.json', url + 'metadata.json')
    .then((m) => {
      if (url !== modelUrl) return ensureModel();   // URL changed while loading
      tmModel = m;
      setModel('ready (' + m.getTotalClasses() + ' classes)');
      return m;
    })
    .catch((e) => {
      modelPromise = null;
      setModel('error');
      throw new Error('Could not load model. Check the URL and that the model is shared. (' + e.message + ')');
    });
  return modelPromise;
}

// ---------- Poll the ESP32: picks up the Serial Monitor "image" command ----------
async function pollState() {
  const st = await (await api('/api/state', {}, 4000)).json();
  setConn(true, st);
  if (st.url !== modelUrl) {
    modelUrl = st.url;
    tmModel = null; modelPromise = null;
    if (document.activeElement !== ui.tmUrlInput) ui.tmUrlInput.value = modelUrl;
    if (modelUrl) ensureModel().catch(() => {}); else setModel('no URL set');
  }
  if (st.run) captureAndAnalyze();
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

// ---------- Busy / loading state ----------
function setBusy(on, label) {
  busy = on;
  ui.captureBtn.disabled = on;
  ui.detectBtn.disabled = on;
  ui.loadingSpinner.classList.toggle('hidden', !on);
  ui.captureLabel.textContent = on ? (label || 'Working…') : 'Capture & Analyze';
  if (on) ui.resultContainer.classList.remove('hidden');
}

function showError(e) {
  console.error(e);
  ui.resultContainer.classList.remove('hidden');
  ui.resultContent.textContent = '';
  const p = document.createElement('p');
  p.className = 'result-error';
  const b = document.createElement('strong');
  b.textContent = 'Error: ';
  p.appendChild(b);
  p.appendChild(document.createTextNode(e && e.message ? e.message : String(e)));
  ui.resultContent.appendChild(p);
}

// ---------- Image handling ----------
function showBlob(blob, label) {
  if (objectUrl) URL.revokeObjectURL(objectUrl);   // no memory leaks
  objectUrl = URL.createObjectURL(blob);
  ui.previewContainer.classList.remove('hidden');
  ui.dropZone.classList.add('hidden');
  ui.badgeContainer.textContent = '';
  const badge = document.createElement('span');
  badge.className = 'badge';
  badge.textContent = label;
  ui.badgeContainer.appendChild(badge);
  return new Promise((resolve, reject) => {
    ui.imagePreview.onload = () => resolve();
    ui.imagePreview.onerror = () => reject(new Error('The image could not be decoded.'));
    ui.imagePreview.src = objectUrl;
  });
}

function resetImage() {
  ui.fileInput.value = '';
  if (objectUrl) { URL.revokeObjectURL(objectUrl); objectUrl = null; }
  ui.imagePreview.removeAttribute('src');
  ui.previewContainer.classList.add('hidden');
  ui.dropZone.classList.remove('hidden');
  ui.resultContainer.classList.add('hidden');
  stopAudio();
}

async function captureAndAnalyze() {
  if (busy) return;
  setBusy(true, 'Capturing…');
  ui.resultContent.textContent = '';
  ui.audioControls.classList.add('hidden');
  stopAudio();
  try {
    const blob = await (await api('/capture?t=' + Date.now(), {}, 12000)).blob();
    await showBlob(blob, 'ESP32-CAM');
    await classify();
  } catch (e) { showError(e); }
  finally { setBusy(false); }
}

async function analyzeCurrent() {
  if (busy || !ui.imagePreview.getAttribute('src')) return;
  setBusy(true, 'Analyzing…');
  try { await classify(); } catch (e) { showError(e); } finally { setBusy(false); }
}

// ---------- Classification ----------
async function classify() {
  ui.resultContent.textContent = '';
  ui.audioControls.classList.add('hidden');
  stopAudio();
  const model = await ensureModel();
  ui.captureLabel.textContent = busy ? 'Analyzing…' : ui.captureLabel.textContent;
  const preds = (await model.predict(ui.imagePreview)).slice().sort((a, b) => b.probability - a.probability);
  const top = preds[0];

  const ul = document.createElement('ul');
  preds.forEach((p, i) => {
    if (i > 0 && p.probability <= 0.005) return;   // hide background noise
    const pct = (p.probability * 100).toFixed(1);
    const li = document.createElement('li');
    const row = document.createElement('div');
    row.className = 'metric-row';
    const name = document.createElement('strong');
    name.textContent = p.className;               // textContent: no HTML injection
    const val = document.createElement('span');
    val.textContent = pct + '%';
    row.appendChild(name); row.appendChild(val);
    const track = document.createElement('div');
    track.className = 'progress-bar-track';
    const fill = document.createElement('div');
    fill.className = 'progress-bar-fill';
    track.appendChild(fill);
    li.appendChild(row); li.appendChild(track);
    ul.appendChild(li);
    setTimeout(() => { fill.style.width = pct + '%'; }, 50);
  });
  ui.resultContent.appendChild(ul);

  sendResult(preds);
  handleAutoPlay('I am ' + (top.probability * 100).toFixed(0) + ' percent sure this is ' + top.className + '.');
}

// Sends the result to the ESP32 so it appears in the Arduino Serial Monitor.
// Plain text: one "label<TAB>percent" per line, best match first.
function sendResult(preds) {
  const enc = new TextEncoder();
  let body = '';
  for (const p of preds.slice(0, 8)) {
    const line = p.className.replace(/[\t\r\n]+/g, ' ').slice(0, 40) + '\t' + (p.probability * 100).toFixed(1) + '\n';
    if (enc.encode(body + line).length > 560) break;
    body += line;
  }
  api('/api/result', { method: 'POST', headers: { 'Content-Type': 'text/plain' }, body }, 4000).catch(() => {});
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

// ---------- Upload / drag & drop (optional, for testing without the camera) ----------
function handleFile(file) {
  if (!file || !file.type.startsWith('image/')) return;
  ui.resultContainer.classList.add('hidden');
  showBlob(file, 'Upload').catch(showError);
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

ui.captureBtn.addEventListener('click', captureAndAnalyze);
ui.detectBtn.addEventListener('click', analyzeCurrent);

// ---------- Start ----------
pollLoop();
})();
