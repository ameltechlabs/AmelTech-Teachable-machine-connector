#include "AmelTechTMConnector.h"
#include "AmelTMUtil.h"
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"

// ======================================================================
//  Public API
// ======================================================================
void AmelTechTMConnector::setModelURL(const String &url) {
  _codeURL = amtm::normalizeModelURL(url);
  if (_codeURL.length() == 0 && url.length() > 0) {
    Serial.println(AMELTM_TAG "WARNING: setModelURL() ignored. Use https://teachablemachine.withgoogle.com/models/XXXX/");
  }
}

void AmelTechTMConnector::setStaticIP(IPAddress ip, IPAddress gateway, IPAddress subnet, IPAddress dns) {
  _staticIP = true;
  _ip = ip; _gw = gateway; _mask = subnet; _dns = dns;
}

String AmelTechTMConnector::localURL() {
  String u = "http://" + WiFi.localIP().toString();
  if (config.httpPort != 80) u += ":" + String(config.httpPort);
  return u;
}

String AmelTechTMConnector::modelURL() { return _set.url(); }

String AmelTechTMConnector::lastLabel() {
  xSemaphoreTake(_lock, portMAX_DELAY);
  String s = _lastLabel;
  xSemaphoreGive(_lock);
  return s;
}

bool AmelTechTMConnector::applySetting(const String &form) {
  String err;
  if (_set.apply(form.c_str(), &err)) return true;
  Serial.printf(AMELTM_TAG "Not changed: %s\n", err.c_str());
  return false;
}

void AmelTechTMConnector::setAccuracyMode(AmelTMMode m) { applySetting("mode=" + String((int)m)); }
void AmelTechTMConnector::setMinConfidence(uint8_t p) { applySetting("minc=" + String((int)p)); }
void AmelTechTMConnector::setAutoScan(uint16_t s) { applySetting("auto=" + String((int)s)); }

// ======================================================================
//  begin / loop
// ======================================================================
bool AmelTechTMConnector::begin(const char *ssid, const char *password) {
  _ssid = ssid ? ssid : "";
  _pass = password ? password : "";
  if (!_lock) _lock = xSemaphoreCreateMutex();

  if (config.disableBrownout) WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);
  uint8_t mhz = (config.cpuMHz == 80 || config.cpuMHz == 240) ? config.cpuMHz : 160;
  setCpuFrequencyMhz(mhz);

  Serial.printf("\n" AMELTM_TAG "v%s starting (CPU %u MHz)\n", AMELTECH_TM_VERSION, (unsigned)getCpuFrequencyMhz());

  AmelTMDefaults d;
  d.url = _codeURL;
  d.mode = (uint8_t)config.accuracyMode <= 2 ? (uint8_t)config.accuracyMode : 1;
  d.minConf = config.minConfidence <= 100 ? config.minConfidence : 60;
  d.autoSec = (config.autoScanSec >= 2 && config.autoScanSec <= 3600) ? config.autoScanSec : 0;
  _set.begin(d);

  if (config.webPassword && config.webPassword[0]) {
    _authToken = "Basic " + amtm::base64(String(config.webUser) + ":" + String(config.webPassword));
  }

  _cam.attach(&config);
  bool camOK = _cam.begin();
  if (!camOK) {
    Serial.println(AMELTM_TAG "ERROR: camera init failed. Select board 'AI Thinker ESP32-CAM', enable PSRAM, use a solid 5V/2A supply.");
  }
  bool wifiOK = connectWiFi();
  bool srvOK = startServer();

  if (wifiOK) {
    _wasConnected = true;
    startMDNS();
    printBanner();
  } else {
    _wifiDownSince = millis();
    Serial.println(AMELTM_TAG "WiFi not connected yet - retrying in the background.");
  }
  return camOK && wifiOK && srvOK;
}

void AmelTechTMConnector::loop() {
  handleSerial();
  processResult();
  checkWiFi();
  if (_otaStarted) ArduinoOTA.handle();
  _cam.sleepIfIdle();
  delay(5);   // lets the CPU idle: less heat, more time for WiFi
}

void AmelTechTMConnector::requestImage() {
  if (modelURL().length() == 0) {
    Serial.println(AMELTM_TAG "No Teachable Machine URL yet. Type: url https://teachablemachine.withgoogle.com/models/XXXX/");
  }
  if (!_cam.awake()) {
    Serial.println(AMELTM_TAG "Waking the camera...");
    _cam.wake();                       // hides the power-up time while the browser is notified
  }
  _pendingMs = millis() ? millis() : 1;
  bool browserOpen = _lastPollMs != 0 && (millis() - _lastPollMs) < 6000;
  if (browserOpen) {
    Serial.println(AMELTM_TAG "Image requested -> the web app is capturing and analyzing...");
  } else {
    Serial.printf(AMELTM_TAG "No web app is open. Open %s in a browser within 30 s and it runs automatically.\n",
                  localURL().c_str());
  }
}

// ======================================================================
//  WiFi
// ======================================================================
bool AmelTechTMConnector::connectWiFi() {
  WiFi.persistent(false);
  WiFi.setHostname(config.hostname);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(true);                                   // modem sleep: big heat/power saver
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);             // pick the STRONGEST access point (mesh / repeaters)
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  if (_staticIP) WiFi.config(_ip, _gw, _mask, _dns);
  WiFi.begin(_ssid.c_str(), _pass.c_str());
  WiFi.setTxPower(config.txPower);

  Serial.print(AMELTM_TAG "Connecting to WiFi");
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
    delay(250);
    Serial.print('.');
  }
  Serial.println();
  return WiFi.status() == WL_CONNECTED;
}

void AmelTechTMConnector::startMDNS() {
  if (_mdnsStarted || !config.hostname || !config.hostname[0]) return;
  if (config.enableOTA) {
    ArduinoOTA.setHostname(config.hostname);
    if (config.otaPassword && config.otaPassword[0]) ArduinoOTA.setPassword(config.otaPassword);
    ArduinoOTA.onStart([]() { Serial.println(AMELTM_TAG "OTA update starting..."); });
    ArduinoOTA.onEnd([]() { Serial.println(AMELTM_TAG "OTA update finished, rebooting."); });
    ArduinoOTA.onError([](ota_error_t e) { Serial.printf(AMELTM_TAG "OTA error %u\n", (unsigned)e); });
    ArduinoOTA.begin();                                  // also starts mDNS
    _otaStarted = true;
    _mdnsStarted = true;
    MDNS.addService("http", "tcp", config.httpPort);
  } else if (MDNS.begin(config.hostname)) {
    MDNS.addService("http", "tcp", config.httpPort);
    _mdnsStarted = true;
  }
}

// Reconnects automatically; reboots only if WiFi is gone for 5 minutes.
void AmelTechTMConnector::checkWiFi() {
  uint32_t now = millis();
  if (now - _lastWifiCheck < 2000) return;
  _lastWifiCheck = now;

  if (WiFi.status() == WL_CONNECTED) {
    if (!_wasConnected) {
      _wasConnected = true;
      _wifiDownSince = 0;
      startMDNS();
      Serial.println(AMELTM_TAG "WiFi reconnected.");
      printBanner();
    }
    return;
  }

  if (_wasConnected) {
    _wasConnected = false;
    _wifiDownSince = now;
    Serial.println(AMELTM_TAG "WiFi lost - reconnecting...");
  }
  if (_wifiDownSince == 0) _wifiDownSince = now;

  if (now - _wifiDownSince > 300000UL) {
    Serial.println(AMELTM_TAG "WiFi down for 5 minutes - restarting.");
    delay(200);
    ESP.restart();
  }
  if (now - _lastWifiRetry > 15000UL) {
    _lastWifiRetry = now;
    WiFi.disconnect();
    WiFi.begin(_ssid.c_str(), _pass.c_str());
  }
}

void AmelTechTMConnector::printBanner() {
  static const char *MODE[] = {"FAST (1 photo)", "BALANCED (1-3 photos)", "ACCURATE (1-5 photos)"};
  Serial.println();
  Serial.println(F("============================================================"));
  Serial.println(F("  AmelTech Teachable Machine Connector  (AI Thinker ESP32-CAM)"));
  Serial.printf("  Web app   : %s%s\n", localURL().c_str(), _authToken.length() ? "   (login required)" : "");
  if (_mdnsStarted) Serial.printf("  Also at   : http://%s.local\n", config.hostname);
  String m = modelURL();
  Serial.printf("  Model URL : %s\n", m.length() ? m.c_str() : "(not set - add it on the website or: url <link>)");
  Serial.printf("  Accuracy  : %s | uncertain below %u%%\n", MODE[_set.mode() <= 2 ? _set.mode() : 1], (unsigned)_set.minConf());
  if (_otaStarted) Serial.printf("  OTA       : wireless upload enabled (network port '%s')\n", config.hostname);
  Serial.println(F("  Serial    : type 'image' to scan, 'help' for all commands"));
  Serial.println(F("============================================================"));
}

// ======================================================================
//  Results coming back from the browser
//  Body format:  optional "#frames=3;stable=3;ms=1200" line, then "label<TAB>percent" lines, best first
// ======================================================================
void AmelTechTMConnector::pushHistory(const char *label, float conf, bool unc) {
  HistEntry &e = _hist[_histHead];
  strlcpy(e.label, label, sizeof(e.label));
  e.conf = conf;
  e.sec = millis() / 1000;
  e.unc = unc;
  _histHead = (_histHead + 1) % 10;
  if (_histCount < 10) _histCount++;
}

void AmelTechTMConnector::processResult() {
  if (!_resultPending) return;
  char local[640];
  xSemaphoreTake(_lock, portMAX_DELAY);
  strlcpy(local, _resultBuf, sizeof(local));
  _resultPending = false;
  xSemaphoreGive(_lock);

  int frames = 0, stable = 0, ms = 0, idx = 0;
  String best;
  float bestConf = 0;
  bool unc = false;
  char *save = nullptr;

  Serial.println();
  Serial.println(AMELTM_TAG "-------- RESULT --------");
  for (char *ln = strtok_r(local, "\n", &save); ln; ln = strtok_r(nullptr, "\n", &save)) {
    if (ln[0] == '#') {
      sscanf(ln, "#frames=%d;stable=%d;ms=%d", &frames, &stable, &ms);
      continue;
    }
    char *tab = strchr(ln, '\t');
    if (!tab) continue;
    *tab = 0;
    float conf = atof(tab + 1);
    if (idx == 0) {
      best = ln;
      bestConf = conf;
      unc = conf < (float)_set.minConf();
      if (unc) Serial.printf("  Best guess: %s (%.1f%%)  <-- UNCERTAIN (below %u%%)\n", ln, conf, (unsigned)_set.minConf());
      else     Serial.printf("  Best match: %s (%.1f%%)\n", ln, conf);
      if (frames > 0) Serial.printf("  Photos    : %d (agreeing %d/%d) in %d ms\n", frames, stable, frames, ms);
      Serial.println("  All classes:");
    }
    Serial.printf("    - %s: %.1f%%\n", ln, conf);
    idx++;
  }
  Serial.println(AMELTM_TAG "------------------------");
  if (idx == 0) return;

  xSemaphoreTake(_lock, portMAX_DELAY);
  _lastLabel = best;
  _lastConf = bestConf;
  _lastUncertain = unc;
  xSemaphoreGive(_lock);
  pushHistory(best.c_str(), bestConf, unc);
  if (_cb) _cb(best, bestConf);
}
