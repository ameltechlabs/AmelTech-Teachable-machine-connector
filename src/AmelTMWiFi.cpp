#include "AmelTMWiFi.h"
#include "AmelTMUtil.h"

#define WF_TAG AMELTM_TAG "WiFi: "

static const int kScanRunning = -1;   // WiFi.scanComplete() while a scan is in progress
static const int kScanFailed = -2;

// ======================================================================
//  Helpers
// ======================================================================
const char *AmelTMWiFi::reasonText(uint8_t r) {
  switch (r) {
    case 0:   return "link lost";
    case 1:   return "unspecified";
    case 2:   return "authentication expired";
    case 3:   return "access point signed out";
    case 4:   return "inactivity timeout";
    case 5:   return "access point full";
    case 8:   return "left the access point";
    case 14:  return "MIC failure (wrong password?)";
    case 15:  return "handshake timeout (wrong password?)";
    case 200: return "beacon timeout (signal lost)";
    case 201: return "network not found";
    case 202: return "authentication failed (wrong password?)";
    case 203: return "association failed";
    case 204: return "handshake timeout (wrong password?)";
    case 205: return "connection failed";
    case 206: return "access point restarted";
    case 207: return "roaming";
    default:  return "other";
  }
}

static bool isWrongPasswordReason(uint8_t r) { return r == 14 || r == 15 || r == 202 || r == 204; }

static void keyOf(char *out, char t, uint8_t i) { out[0] = t; out[1] = (char)('0' + i); out[2] = 0; }

// ======================================================================
//  Networks and flash store
// ======================================================================
void AmelTMWiFi::addNetwork(const char *ssid, const char *pass) {
  if (!_lock) _lock = xSemaphoreCreateMutex();
  if (!ssid || !ssid[0] || strlen(ssid) > 32) return;
  if (pass && strlen(pass) > 63) return;
  xSemaphoreTake(_lock, portMAX_DELAY);
  int idx = -1;
  for (uint8_t i = 0; i < _nSketch; i++) if (strcmp(_sketch[i].ssid, ssid) == 0) idx = i;
  if (idx < 0 && _nSketch < AMELTM_MAX_SKETCH) idx = _nSketch++;
  if (idx >= 0) {
    strlcpy(_sketch[idx].ssid, ssid, sizeof(_sketch[idx].ssid));
    strlcpy(_sketch[idx].pass, pass ? pass : "", sizeof(_sketch[idx].pass));
  }
  xSemaphoreGive(_lock);
}

void AmelTMWiFi::setStaticIP(IPAddress ip, IPAddress gw, IPAddress mask, IPAddress dns) {
  _staticIP = true;
  _ip = ip; _gw = gw; _mask = mask; _dns = dns;
}

void AmelTMWiFi::loadStore() {
  xSemaphoreTake(_lock, portMAX_DELAY);
  _p.begin("ameltech_wf", false);
  uint8_t cnt = _p.getUChar("cnt", 0);
  if (cnt > AMELTM_MAX_SAVED) cnt = AMELTM_MAX_SAVED;
  _nSaved = 0;
  for (uint8_t i = 0; i < cnt; i++) {
    char ks[3], kp[3];
    keyOf(ks, 's', i);
    keyOf(kp, 'p', i);
    String s = _p.getString(ks, "");
    String pw = _p.getString(kp, "");
    if (s.length() == 0 || s.length() > 32 || pw.length() > 63) continue;
    strlcpy(_saved[_nSaved].ssid, s.c_str(), sizeof(_saved[_nSaved].ssid));
    strlcpy(_saved[_nSaved].pass, pw.c_str(), sizeof(_saved[_nSaved].pass));
    _nSaved++;
  }
  String cs = _p.getString("cs", "");
  uint8_t cb[6] = {0};
  size_t got = _p.getBytes("cb", cb, 6);
  uint8_t cc = _p.getUChar("cc", 0);
  if (cs.length() > 0 && cs.length() <= 32 && got == 6 && cc >= 1 && cc <= 14) {
    strlcpy(_cSsid, cs.c_str(), sizeof(_cSsid));
    memcpy(_cBssid, cb, 6);
    _cCh = cc;
    _cValid = true;
  }
  xSemaphoreGive(_lock);
}

// caller holds _lock
static void persistSaved(Preferences &p, const AmelTMNet *saved, uint8_t n) {
  p.putUChar("cnt", n);
  for (uint8_t i = 0; i < AMELTM_MAX_SAVED; i++) {
    char ks[3], kp[3];
    keyOf(ks, 's', i);
    keyOf(kp, 'p', i);
    if (i < n) {
      p.putString(ks, saved[i].ssid);
      p.putString(kp, saved[i].pass);
    } else {
      p.remove(ks);
      p.remove(kp);
    }
  }
}

void AmelTMWiFi::copyNets(AmelTMNet *out, int &n) {
  n = 0;
  xSemaphoreTake(_lock, portMAX_DELAY);
  for (uint8_t i = 0; i < _nSketch; i++) out[n++] = _sketch[i];
  for (uint8_t i = 0; i < _nSaved; i++) {
    bool dup = false;
    for (int j = 0; j < n; j++) if (strcmp(out[j].ssid, _saved[i].ssid) == 0) dup = true;
    if (!dup && n < AMELTM_MAX_NETS) out[n++] = _saved[i];
  }
  xSemaphoreGive(_lock);
}

int AmelTMWiFi::findNet(const AmelTMNet *nets, int n, const char *ssid) {
  for (int i = 0; i < n; i++) if (strcmp(nets[i].ssid, ssid) == 0) return i;
  return -1;
}

int AmelTMWiFi::knownCount() {
  xSemaphoreTake(_lock, portMAX_DELAY);
  int n = _nSketch + _nSaved;
  xSemaphoreGive(_lock);
  return n;
}

void AmelTMWiFi::saveCache(const char *ssid, const uint8_t *bssid, uint8_t ch) {
  if (ch == 0 || ssid[0] == 0) return;
  xSemaphoreTake(_lock, portMAX_DELAY);
  bool same = _cValid && strcmp(_cSsid, ssid) == 0 && memcmp(_cBssid, bssid, 6) == 0 && _cCh == ch;
  if (!same) {                                   // write flash only when something changed
    strlcpy(_cSsid, ssid, sizeof(_cSsid));
    memcpy(_cBssid, bssid, 6);
    _cCh = ch;
    _cValid = true;
    _p.putString("cs", _cSsid);
    _p.putBytes("cb", _cBssid, 6);
    _p.putUChar("cc", _cCh);
  }
  xSemaphoreGive(_lock);
}

bool AmelTMWiFi::addSaved(const String &ssid, const String &pass, String *err) {
  String s = ssid;
  s.trim();
  if (s.length() == 0 || s.length() > 32) {
    if (err) *err = "Network name must be 1-32 characters";
    return false;
  }
  if (pass.length() != 0 && (pass.length() < 8 || pass.length() > 63)) {
    if (err) *err = "Password must be 8-63 characters (empty = open network)";
    return false;
  }
  xSemaphoreTake(_lock, portMAX_DELAY);
  int idx = -1;
  for (uint8_t i = 0; i < _nSaved; i++) if (strcmp(_saved[i].ssid, s.c_str()) == 0) idx = i;
  if (idx < 0) {
    if (_nSaved >= AMELTM_MAX_SAVED) {
      xSemaphoreGive(_lock);
      if (err) *err = "4 saved networks maximum. Forget one first.";
      return false;
    }
    idx = _nSaved++;
  }
  strlcpy(_saved[idx].ssid, s.c_str(), sizeof(_saved[idx].ssid));
  strlcpy(_saved[idx].pass, pass.c_str(), sizeof(_saved[idx].pass));
  persistSaved(_p, _saved, _nSaved);
  xSemaphoreGive(_lock);
  Serial.printf(WF_TAG "network \"%s\" saved.\n", s.c_str());
  _kick = true;                                  // if we are offline, try it right away
  return true;
}

bool AmelTMWiFi::forget(const String &ssid) {
  bool found = false;
  xSemaphoreTake(_lock, portMAX_DELAY);
  for (uint8_t i = 0; i < _nSaved; i++) {
    if (strcmp(_saved[i].ssid, ssid.c_str()) == 0) {
      for (uint8_t j = i; j + 1 < _nSaved; j++) _saved[j] = _saved[j + 1];
      _nSaved--;
      found = true;
      break;
    }
  }
  if (found) persistSaved(_p, _saved, _nSaved);
  xSemaphoreGive(_lock);
  if (found) Serial.printf(WF_TAG "network \"%s\" forgotten.\n", ssid.c_str());
  return found;
}

void AmelTMWiFi::forgetAll() {
  xSemaphoreTake(_lock, portMAX_DELAY);
  _nSaved = 0;
  persistSaved(_p, _saved, 0);
  xSemaphoreGive(_lock);
  Serial.println(WF_TAG "all saved networks forgotten.");
}

void AmelTMWiFi::requestScan(bool printToSerial) {
  _printScan = printToSerial;
  _scanning = true;
  _webScanReq = true;
}

void AmelTMWiFi::reconnectNow() { _reconnectReq = true; }

void AmelTMWiFi::setLowPower(bool lowPower) {
  _lowPower = lowPower;
  WiFi.setSleep(lowPower);
}

void AmelTMWiFi::applyTx(wifi_power_t p) {
  _curTx = p;
  WiFi.setTxPower(p);
}

bool AmelTMWiFi::takeConnectedEdge() { bool v = _edgeConnected; _edgeConnected = false; return v; }
bool AmelTMWiFi::takeLostEdge() { bool v = _edgeLost; _edgeLost = false; return v; }

// ======================================================================
//  begin / update
// ======================================================================
void AmelTMWiFi::begin() {
  if (!_lock) _lock = xSemaphoreCreateMutex();
  loadStore();
  uint32_t now = millis();
  _downSince = now;
  _curTx = _cfg->txPower;

  WiFi.persistent(false);
  WiFi.setHostname(_cfg->hostname);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);                         // WE decide how to reconnect: faster and reason-aware
  WiFi.setSleep(_lowPower);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);            // when the core scans, take the STRONGEST access point
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);

  // Events arrive on the WiFi task: they only raise flags. update() does the work in loop().
  WiFi.onEvent([this](WiFiEvent_t ev, WiFiEventInfo_t info) {
    switch (ev) {
      case ARDUINO_EVENT_WIFI_STA_GOT_IP: _evGotIp = true; break;
      case ARDUINO_EVENT_WIFI_STA_LOST_IP: _evLostIp = true; break;
      case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
        _evReason = info.wifi_sta_disconnected.reason;
        _evDisc = true;
        break;
      default: break;
    }
  });

  startAttempt(now);                                    // first attempt starts NOW (camera init runs meanwhile)
}

bool AmelTMWiFi::waitConnected(uint32_t ms) {
  uint32_t t0 = millis();
  while (!connected() && (uint32_t)(millis() - t0) < ms && _state != ST_IDLE) {
    update();
    delay(10);
  }
  return connected();
}

void AmelTMWiFi::update() {
  uint32_t now = millis();

  // ---- requests from other tasks ----
  if (_reconnectReq) {
    _reconnectReq = false;
    Serial.println(WF_TAG "reconnecting on request...");
    muteDisc(now);
    WiFi.disconnect(false, false);
    if (_state == ST_CONNECTED) { _downSince = now; _edgeLost = true; }
    _state = ST_BACKOFF;
    _skipCache = true; _fails = 0; _forceNow = true; _nextAttempt = now;
  }
  if (_kick) {
    _kick = false;
    if (_state == ST_IDLE || _state == ST_BACKOFF) {
      _state = ST_BACKOFF; _fails = 0; _forceNow = true; _nextAttempt = now;
    }
  }

  // ---- events from the WiFi task ----
  if (_evGotIp) {
    _evGotIp = false;
    if (_state != ST_CONNECTED && WiFi.status() == WL_CONNECTED) onConnected(now);
  }
  if (_evLostIp) {
    _evLostIp = false;
    if (_state == ST_CONNECTED) onLost(now, 0);
  }
  if (_evDisc) {
    _evDisc = false;
    uint8_t reason = _evReason;
    // Our own WiFi.disconnect() comes back as an event with reason 8 (left) / 3 / 1. Ignore only THAT echo.
    // Real failures (AP not found, wrong password, beacon timeout...) must be handled at once, not after a timeout.
    bool echo = (int32_t)(now - _muteUntil) < 0 && (reason == 8 || reason == 3 || reason == 1);
    if (!echo) {
      if (_state == ST_CONNECTED) onLost(now, reason);
      else if (_state == ST_CONNECTING) failAttempt(now, reason);
    }
  }
  if (_state == ST_CONNECTED && WiFi.status() != WL_CONNECTED) onLost(now, 0);   // a missed event

  // ---- state work ----
  switch (_state) {
    case ST_CONNECTING:
      if ((int32_t)(now - _deadline) >= 0) failAttempt(now, 0);
      break;
    case ST_SCAN_SELECT: {
      int n = pollScan(now);
      if (n >= 0) {
        handleScanDone(n, now);
      } else if (n == -2 || n == -3 || (int32_t)(now - _deadline) >= 0) {   // scan failed: just try one by one
        AmelTMNet nets[AMELTM_MAX_NETS];
        int k;
        copyNets(nets, k);
        if (k > 0) { _rr = (uint8_t)((_rr + 1) % k); beginTo(nets[_rr], 0, nullptr, now, 12000, false); }
        else _state = ST_IDLE;
      }
      break;
    }
    case ST_BACKOFF: {
      bool paused = _apOn && !_forceNow && WiFi.softAPgetStationNum() > 0;   // never kick a phone off the hotspot
      if (!paused && (int32_t)(now - _nextAttempt) >= 0) startAttempt(now);
      break;
    }
    default: break;
  }
  housekeeping(now);
}

// ======================================================================
//  Attempts
// ======================================================================
void AmelTMWiFi::startAttempt(uint32_t now) {
  AmelTMNet nets[AMELTM_MAX_NETS];
  int n;
  copyNets(nets, n);
  _attemptStart = now;
  bool force = _forceNow;
  _forceNow = false;
  if (n == 0) {
    _state = ST_IDLE;
    if (!force) Serial.println(WF_TAG "no network configured. Add one in the sketch or on the website.");
    return;
  }

  // 1) Same access point as last time: join it directly, no scan (about 0.3 - 1 s)
  if (_fails == 0 && _cValid && !_skipCache) {
    int j = findNet(nets, n, _cSsid);
    if (j >= 0) { beginTo(nets[j], _cCh, _cBssid, now, 4000, true); return; }
  }
  _skipCache = false;
  // 2) One network: the core scans all channels and takes the strongest access point of that name
  if (n == 1) { beginTo(nets[0], 0, nullptr, now, 15000, false); return; }
  // 3) Several networks: scan, then join the strongest known one
  if (startScan(SC_SELECT, now)) {
    _state = ST_SCAN_SELECT;
    _deadline = now + 9000;
  } else {
    _rr = (uint8_t)((_rr + 1) % n);
    beginTo(nets[_rr], 0, nullptr, now, 12000, false);
  }
}

void AmelTMWiFi::beginTo(const AmelTMNet &net, uint8_t ch, const uint8_t *bssid, uint32_t now, uint32_t timeoutMs, bool fast) {
  muteDisc(now);
  WiFi.disconnect(false, false);
  if (_staticIP) WiFi.config(_ip, _gw, _mask, _dns);
  if (bssid && ch) WiFi.begin(net.ssid, net.pass, ch, bssid, true);
  else WiFi.begin(net.ssid, net.pass);
  WiFi.setTxPower(_curTx);
  _state = ST_CONNECTING;
  _deadline = now + timeoutMs;
  _fastTry = fast;
  Serial.printf(WF_TAG "connecting to \"%s\"%s...\n", net.ssid, fast ? " (fast: known access point)" : "");
}

void AmelTMWiFi::failAttempt(uint32_t now, uint8_t reason) {
  if (_fails < 250) _fails++;
  if (reason) _lastReason = reason;
  bool wrong = isWrongPasswordReason(reason);
  if (wrong && _wrongPass < 250) _wrongPass++;
  muteDisc(now);
  WiFi.disconnect(false, false);
  _roaming = false;

  uint32_t d = 1000UL << (_fails > 5 ? 5 : _fails);       // 2, 4, 8, 16, 30 s
  if (d > 30000UL) d = 30000UL;
  if (wrong && d < 15000UL) d = 15000UL;                  // do not hammer a router that rejects the password
  _nextAttempt = now + d;
  _state = ST_BACKOFF;
  Serial.printf(WF_TAG "attempt %u failed (%s). Next try in %lu s.\n", (unsigned)_fails,
                reason ? reasonText(reason) : "no answer", (unsigned long)(d / 1000));
  if (_wrongPass >= 2) Serial.println(WF_TAG "check the WiFi password in the sketch or on the website.");
  if (_fails % 4 == 0) radioReset(now);                   // 4th, 8th ... failure: restart the radio
}

void AmelTMWiFi::onConnected(uint32_t now) {
  _state = ST_CONNECTED;
  _connectedSince = now;
  _downSince = 0;
  _fails = 0;
  _wrongPass = 0;
  _skipCache = false;
  _forceNow = false;
  _roaming = false;
  _nConnect++;
  _lastConnectMs = now - _attemptStart;
  _lastFast = _fastTry;

  String ssid = WiFi.SSID();
  uint8_t bssid[6] = {0};
  uint8_t *b = WiFi.BSSID();
  if (b) memcpy(bssid, b, 6);
  uint8_t ch = (uint8_t)WiFi.channel();
  saveCache(ssid.c_str(), bssid, ch);                    // next boot / reconnect can skip the scan

  _lastKeep = now;
  _lastRoam = now;
  _lastTxCheck = now;
  if (_apOn) _apStopAt = now + 20000UL;
  _edgeConnected = true;
  Serial.printf(WF_TAG "connected to \"%s\" (channel %u, %d dBm) in %lu ms%s\n", ssid.c_str(), (unsigned)ch,
                (int)WiFi.RSSI(), (unsigned long)_lastConnectMs, _lastFast ? " - fast connect" : "");
}

void AmelTMWiFi::onLost(uint32_t now, uint8_t reason) {
  uint32_t online = (now - _connectedSince) / 1000UL;
  _state = ST_BACKOFF;
  _nextAttempt = now;                                     // retry IMMEDIATELY (cached access point first)
  _downSince = now;
  _fails = 0;
  _nDrops++;
  _lastReason = reason;
  _edgeLost = true;
  Serial.printf(WF_TAG "connection lost: %s (was online %lu s). Reconnecting...\n", reasonText(reason),
                (unsigned long)online);
}

void AmelTMWiFi::radioReset(uint32_t now) {
  Serial.println(WF_TAG "resetting the WiFi radio...");
  muteDisc(now);
  WiFi.mode(WIFI_OFF);
  delay(100);
  WiFi.setHostname(_cfg->hostname);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  WiFi.setSleep(_lowPower);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  _apOn = false;                                          // the hotspot (if wanted) is started again by housekeeping
  _scanPurpose = SC_NONE;
}

// ======================================================================
//  Scanning
// ======================================================================
bool AmelTMWiFi::startScan(Purpose p, uint32_t now) {
  WiFi.scanDelete();
  int r = WiFi.scanNetworks(true, false);                 // asynchronous: never blocks loop()
  if (r == kScanFailed) { _scanPurpose = SC_NONE; return false; }
  _scanPurpose = p;
  _scanStarted = now;
  return true;
}

int AmelTMWiFi::pollScan(uint32_t now) {
  if (_scanPurpose == SC_NONE) return -3;
  int n = WiFi.scanComplete();
  if (n == kScanRunning) {
    if ((uint32_t)(now - _scanStarted) > 10000UL) {
      WiFi.scanDelete();
      if (_scanPurpose == SC_WEB) _scanning = false;
      _scanPurpose = SC_NONE;
      return -2;
    }
    return -1;
  }
  if (n < 0) {
    if (_scanPurpose == SC_WEB) _scanning = false;
    _scanPurpose = SC_NONE;
    return -2;
  }
  return n;
}

void AmelTMWiFi::handleScanDone(int n, uint32_t now) {
  Purpose p = _scanPurpose;
  _scanPurpose = SC_NONE;
  if (p == SC_SELECT) chooseFromScan(n, now);
  else if (p == SC_ROAM) considerRoam(n, now);
  else if (p == SC_WEB) snapshotScan(n);
  WiFi.scanDelete();
}

void AmelTMWiFi::chooseFromScan(int n, uint32_t now) {
  AmelTMNet nets[AMELTM_MAX_NETS];
  int k;
  copyNets(nets, k);
  int bestNet = -1, bestIdx = -1, bestRssi = -1000;
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    int r = WiFi.RSSI(i);
    int j = findNet(nets, k, s.c_str());
    if (j >= 0 && r > bestRssi) { bestRssi = r; bestNet = j; bestIdx = i; }
  }
  if (bestNet >= 0) {
    uint8_t bssid[6] = {0};
    uint8_t *bp = WiFi.BSSID(bestIdx);
    if (bp) memcpy(bssid, bp, 6);
    uint8_t ch = (uint8_t)WiFi.channel(bestIdx);
    Serial.printf(WF_TAG "strongest known network: \"%s\" (%d dBm)\n", nets[bestNet].ssid, bestRssi);
    beginTo(nets[bestNet], ch, bssid, now, 10000, false);
  } else if (k > 0) {                                      // none visible: maybe hidden, try them one by one
    _rr = (uint8_t)((_rr + 1) % k);
    beginTo(nets[_rr], 0, nullptr, now, 12000, false);
  } else {
    _state = ST_IDLE;
  }
}

void AmelTMWiFi::considerRoam(int n, uint32_t now) {
  String ssid = WiFi.SSID();
  int cur = WiFi.RSSI();
  uint8_t curB[6] = {0};
  uint8_t *cb = WiFi.BSSID();
  if (cb) memcpy(curB, cb, 6);
  int best = -1, bestRssi = -1000;
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i) != ssid) continue;
    uint8_t *b = WiFi.BSSID(i);
    if (!b || memcmp(b, curB, 6) == 0) continue;
    int r = WiFi.RSSI(i);
    if (r > bestRssi) { bestRssi = r; best = i; }
  }
  if (best < 0 || bestRssi < cur + 8) return;              // not clearly better: stay (avoids ping-pong)

  AmelTMNet nets[AMELTM_MAX_NETS];
  int k;
  copyNets(nets, k);
  int j = findNet(nets, k, ssid.c_str());
  if (j < 0) return;
  uint8_t nb[6] = {0};
  uint8_t *bp = WiFi.BSSID(best);
  if (bp) memcpy(nb, bp, 6);
  uint8_t ch = (uint8_t)WiFi.channel(best);
  Serial.printf(WF_TAG "roaming to a stronger access point (%d dBm instead of %d dBm)\n", bestRssi, cur);
  _roaming = true;
  _attemptStart = now;
  _downSince = now;
  _edgeLost = true;
  beginTo(nets[j], ch, nb, now, 8000, true);
}

void AmelTMWiFi::snapshotScan(int n) {
  AmelTMScanItem tmp[AMELTM_SCAN_KEEP];
  uint8_t cnt = 0;
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (s.length() == 0 || s.length() > 32) continue;       // hidden network
    int r = WiFi.RSSI(i);
    int dup = -1;
    for (uint8_t j = 0; j < cnt; j++) if (strcmp(tmp[j].ssid, s.c_str()) == 0) dup = j;
    if (dup >= 0) {
      if (r > tmp[dup].rssi) { tmp[dup].rssi = (int8_t)r; tmp[dup].ch = (uint8_t)WiFi.channel(i); }
      continue;
    }
    AmelTMScanItem it;
    strlcpy(it.ssid, s.c_str(), sizeof(it.ssid));
    it.rssi = (int8_t)r;
    it.ch = (uint8_t)WiFi.channel(i);
    it.open = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN);
    if (cnt < AMELTM_SCAN_KEEP) {
      tmp[cnt++] = it;
    } else {                                                 // list full: replace the weakest if this one is stronger
      uint8_t w = 0;
      for (uint8_t j = 1; j < cnt; j++) if (tmp[j].rssi < tmp[w].rssi) w = j;
      if (it.rssi > tmp[w].rssi) tmp[w] = it;
    }
  }
  for (uint8_t i = 1; i < cnt; i++) {                         // strongest first
    AmelTMScanItem key = tmp[i];
    int j = i - 1;
    while (j >= 0 && tmp[j].rssi < key.rssi) { tmp[j + 1] = tmp[j]; j--; }
    tmp[j + 1] = key;
  }
  xSemaphoreTake(_lock, portMAX_DELAY);
  for (uint8_t i = 0; i < cnt; i++) _snap[i] = tmp[i];
  _nSnap = cnt;
  xSemaphoreGive(_lock);
  _scanning = false;
  if (_printScan) {
    _printScan = false;
    Serial.printf(WF_TAG "%u networks found:\n", (unsigned)cnt);
    for (uint8_t i = 0; i < cnt; i++)
      Serial.printf("   %2u. %-32s %4d dBm  ch %2u %s\n", (unsigned)(i + 1), tmp[i].ssid, (int)tmp[i].rssi,
                    (unsigned)tmp[i].ch, tmp[i].open ? "(open)" : "");
  }
}

// ======================================================================
//  Housekeeping: scans, keep-alive, TX power, roaming, setup hotspot, last-resort reboot
// ======================================================================
void AmelTMWiFi::housekeeping(uint32_t now) {
  if (_state != ST_SCAN_SELECT && _scanPurpose != SC_NONE) {
    int n = pollScan(now);
    if (n >= 0) handleScanDone(n, now);
  }
  if (_webScanReq && _scanPurpose == SC_NONE &&
      (_state == ST_CONNECTED || _state == ST_BACKOFF || _state == ST_IDLE)) {
    _webScanReq = false;
    if (!startScan(SC_WEB, now)) { _scanning = false; _printScan = false; }
  }

  if (_state == ST_CONNECTED) {
    // Keep-alive: one tiny packet keeps the router's ARP / client tables fresh while the radio sleeps.
    if (_cfg->wifiKeepAliveSec && (uint32_t)(now - _lastKeep) >= (uint32_t)_cfg->wifiKeepAliveSec * 1000UL) {
      _lastKeep = now;
      IPAddress gw = WiFi.gatewayIP();
      if ((uint32_t)gw != 0) {
        _udp.beginPacket(gw, 9);
        _udp.write((uint8_t)0);
        _udp.endPacket();
      }
    }
    if ((uint32_t)(now - _lastTxCheck) >= 5000UL) {
      _lastTxCheck = now;
      int rssi = WiFi.RSSI();
      if (_cfg->wifiAdaptiveTx) {                           // weak signal -> more power; strong -> back to normal
        if (!_txBoosted && rssi < -75) { _txBoosted = true; applyTx(WIFI_POWER_19_5dBm); }
        else if (_txBoosted && rssi > -65) { _txBoosted = false; applyTx(_cfg->txPower); }
      }
      if (_cfg->wifiRoaming && rssi < _cfg->wifiRoamRSSI && _scanPurpose == SC_NONE &&
          (uint32_t)(now - _lastRoam) >= 60000UL) {
        _lastRoam = now;
        startScan(SC_ROAM, now);
      }
    }
    if (_apOn && (int32_t)(now - _apStopAt) >= 0 && WiFi.softAPgetStationNum() == 0) stopAP();
    return;
  }

  // ---- offline ----
  int total = knownCount();
  if (_cfg->apFallbackSec > 0 && !_apOn && (_state == ST_BACKOFF || _state == ST_IDLE) &&
      (total == 0 || (_downSince && (uint32_t)(now - _downSince) >= (uint32_t)_cfg->apFallbackSec * 1000UL))) {
    startAP(now);
  }
  if (_cfg->wifiRestartAfterSec && total > 0 && _downSince &&
      (uint32_t)(now - _downSince) > (uint32_t)_cfg->wifiRestartAfterSec * 1000UL &&
      !(_apOn && WiFi.softAPgetStationNum() > 0)) {
    Serial.println(WF_TAG "offline too long - restarting the board.");
    delay(200);
    ESP.restart();
  }
}

void AmelTMWiFi::startAP(uint32_t now) {
  (void)now;
  const char *pw = _cfg->apPassword ? _cfg->apPassword : "";
  size_t pl = strlen(pw);
  if (pl < 8 || pl > 63) {
    if (!_apWarned) {
      _apWarned = true;
      Serial.println(WF_TAG "setup hotspot NOT started: config.apPassword must be 8-63 characters.");
    }
    return;
  }
  if (_cfg->apSSID && _cfg->apSSID[0]) {
    strlcpy(_apName, _cfg->apSSID, sizeof(_apName));
  } else {
    String m = WiFi.macAddress();
    String t;
    for (size_t i = (m.length() >= 5 ? m.length() - 5 : 0); i < m.length(); i++) if (m[i] != ':') t += m[i];
    snprintf(_apName, sizeof(_apName), "AmelTech-CAM-%s", t.c_str());
  }
  WiFi.mode(WIFI_AP_STA);
  if (WiFi.softAP(_apName, pw, 1, 0, 2)) {
    _apOn = true;
    Serial.printf(WF_TAG "setup hotspot ON: join \"%s\" and open http://%s\n", _apName, WiFi.softAPIP().toString().c_str());
  } else {
    Serial.println(WF_TAG "could not start the setup hotspot.");
  }
}

void AmelTMWiFi::stopAP() {
  WiFi.softAPdisconnect(true);
  _apOn = false;
  Serial.println(WF_TAG "setup hotspot off (back online).");
}

// ======================================================================
//  Reports
// ======================================================================
String AmelTMWiFi::statusJson() {
  char esc[72];
  bool con = connected();
  String j;
  j.reserve(700);
  j += "{\"con\":";
  j += con ? "1" : "0";
  amtm::jsonEscape(con ? WiFi.SSID().c_str() : "", esc, sizeof(esc));
  j += ",\"ssid\":\""; j += esc; j += "\"";
  j += ",\"ip\":\""; j += con ? WiFi.localIP().toString() : String(""); j += "\"";
  j += ",\"rssi\":"; j += String(con ? (int)WiFi.RSSI() : 0);
  j += ",\"ch\":"; j += String(con ? (int)WiFi.channel() : 0);
  j += ",\"ap\":"; j += _apOn ? "1" : "0";
  amtm::jsonEscape(_apName, esc, sizeof(esc));
  j += ",\"apssid\":\""; j += esc; j += "\"";
  j += ",\"apip\":\""; j += _apOn ? WiFi.softAPIP().toString() : String(""); j += "\"";
  j += ",\"scanning\":"; j += _scanning ? "1" : "0";
  j += ",\"conn\":"; j += String((unsigned long)_nConnect);
  j += ",\"drops\":"; j += String((unsigned long)_nDrops);
  amtm::jsonEscape(_nDrops ? reasonText(_lastReason) : "", esc, sizeof(esc));
  j += ",\"reason\":\""; j += esc; j += "\"";
  j += ",\"up\":"; j += String((unsigned long)(con ? (millis() - _connectedSince) / 1000UL : 0));
  j += ",\"ttc\":"; j += String((unsigned long)_lastConnectMs);
  j += ",\"fast\":"; j += _lastFast ? "1" : "0";
  j += ",\"known\":"; j += String(knownCount());

  xSemaphoreTake(_lock, portMAX_DELAY);
  j += ",\"saved\":[";
  for (uint8_t i = 0; i < _nSaved; i++) {
    amtm::jsonEscape(_saved[i].ssid, esc, sizeof(esc));
    if (i) j += ",";
    j += "\""; j += esc; j += "\"";
  }
  j += "],\"scan\":[";
  for (uint8_t i = 0; i < _nSnap; i++) {
    amtm::jsonEscape(_snap[i].ssid, esc, sizeof(esc));
    if (i) j += ",";
    j += "{\"s\":\""; j += esc; j += "\",\"r\":"; j += String((int)_snap[i].rssi);
    j += ",\"o\":"; j += _snap[i].open ? "1" : "0"; j += "}";
  }
  xSemaphoreGive(_lock);
  j += "]}";
  return j;
}

void AmelTMWiFi::printStatus() {
  if (connected()) {
    Serial.printf(WF_TAG "online \"%s\" | %d dBm | channel %d | IP %s | %lu s\n", WiFi.SSID().c_str(), (int)WiFi.RSSI(),
                  (int)WiFi.channel(), WiFi.localIP().toString().c_str(),
                  (unsigned long)((millis() - _connectedSince) / 1000UL));
  } else {
    Serial.println(WF_TAG "OFFLINE - trying to reconnect (see messages above).");
  }
  Serial.printf(WF_TAG "connections %lu | drops %lu%s%s | last join %lu ms%s | %d networks known\n",
                (unsigned long)_nConnect, (unsigned long)_nDrops, _nDrops ? " | last drop: " : "",
                _nDrops ? reasonText(_lastReason) : "", (unsigned long)_lastConnectMs, _lastFast ? " (fast)" : "",
                knownCount());
  if (_apOn) Serial.printf(WF_TAG "setup hotspot \"%s\" at http://%s\n", _apName, WiFi.softAPIP().toString().c_str());
}
