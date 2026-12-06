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

void AmelTechTMConnector::addWiFi(const char *ssid, const char *password) { _wifi.addNetwork(ssid, password); }

void AmelTechTMConnector::setStaticIP(IPAddress ip, IPAddress gateway, IPAddress subnet, IPAddress dns) {
  _wifi.setStaticIP(ip, gateway, subnet, dns);
}

String AmelTechTMConnector::localURL() {
  String host;
  if (_wifi.connected()) host = WiFi.localIP().toString();
  else if (_wifi.apActive()) host = WiFi.softAPIP().toString();
  else host = "0.0.0.0";
  String u = "http://" + host;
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
  _wifi.addNetwork(ssid, password);
  return beginCommon();
}

bool AmelTechTMConnector::begin() { return beginCommon(); }

bool AmelTechTMConnector::beginCommon() {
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

  // WiFi starts connecting at once (non-blocking) while the camera powers up: boot is faster.
  _wifi.attach(&config);
  _wifi.begin();

  _cam.attach(&config);
  bool camOK = _cam.begin();
  if (!camOK) {
    Serial.println(AMELTM_TAG "ERROR: camera init failed. Select board 'AI Thinker ESP32-CAM', enable PSRAM, use a solid 5V/2A supply.");
  }
  bool srvOK = startServer();

  bool wifiOK = _wifi.waitConnected(20000);
  if (_wifi.takeConnectedEdge()) onWiFiUp();
  else if (!wifiOK) Serial.println(AMELTM_TAG "WiFi is not connected yet. It keeps retrying in the background (type 'wifi').");
  return camOK && wifiOK && srvOK;
}

void AmelTechTMConnector::loop() {
  handleSerial();
  processResult();
  _wifi.update();
  if (_wifi.takeConnectedEdge()) onWiFiUp();
  _wifi.takeLostEdge();                  // already reported by the WiFi module
  adaptivePower();
  if (_otaStarted) ArduinoOTA.handle();
  _cam.sleepIfIdle();
  delay(5);                              // lets the CPU idle: less heat, more time for WiFi
}

void AmelTechTMConnector::requestImage() {
  if (modelURL().length() == 0) {
    Serial.println(AMELTM_TAG "No Teachable Machine URL yet. Type: url https://teachablemachine.withgoogle.com/models/XXXX/");
  }
  if (!_cam.awake()) {
    Serial.println(AMELTM_TAG "Waking the camera...");
    _cam.wake();                         // hides the power-up time while the browser is notified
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
//  Radio power: awake and FAST while the web app is in use, modem-sleep (cool) when idle
// ======================================================================
void AmelTechTMConnector::adaptivePower() {
  if (!config.wifiLowLatency) return;
  uint32_t now = millis();
  if (now - _lastPsCheck < 500) return;
  _lastPsCheck = now;
  bool active = _lastActiveMs != 0 && (now - _lastActiveMs) < 8000;
  if (active != _radioAwake) {
    _radioAwake = active;
    _wifi.setLowPower(!active);          // sleeping radios add ~100 ms to every request
  }
}

// ======================================================================
//  Services that need the network
// ======================================================================
void AmelTechTMConnector::startMDNS() {
  if (_mdnsStarted || !config.hostname || !config.hostname[0]) return;
  if (config.enableOTA) {
    ArduinoOTA.setHostname(config.hostname);
    if (config.otaPassword && config.otaPassword[0]) ArduinoOTA.setPassword(config.otaPassword);
    ArduinoOTA.onStart([]() { Serial.println(AMELTM_TAG "OTA update starting..."); });
    ArduinoOTA.onEnd([]() { Serial.println(AMELTM_TAG "OTA update finished, rebooting."); });
    ArduinoOTA.onError([](ota_error_t e) { Serial.printf(AMELTM_TAG "OTA error %u\n", (unsigned)e); });
    ArduinoOTA.begin();                  // also starts mDNS
    _otaStarted = true;
    _mdnsStarted = true;
    MDNS.addService("http", "tcp", config.httpPort);
  } else if (MDNS.begin(config.hostname)) {
    MDNS.addService("http", "tcp", config.httpPort);
    _mdnsStarted = true;
  }
}

void AmelTechTMConnector::onWiFiUp() {
  startMDNS();
  printBanner();
}

void AmelTechTMConnector::printBanner() {
  static const char *MODE[] = {"FAST (1 photo)", "BALANCED (1-3 photos)", "ACCURATE (1-5 photos)"};
  Serial.println();
  Serial.println(F("============================================================"));
  Serial.println(F("  AmelTech Teachable Machine Connector  (AI Thinker ESP32-CAM)"));
  Serial.printf("  Web app   : %s%s\n", localURL().c_str(), _authToken.length() ? "   (login required)" : "");
  if (_mdnsStarted) Serial.printf("  Also at   : http://%s.local\n", config.hostname);
  if (_wifi.connected()) {
    Serial.printf("  WiFi      : \"%s\"  %d dBm  channel %d  joined in %lu ms%s\n", WiFi.SSID().c_str(), (int)WiFi.RSSI(),
                  (int)WiFi.channel(), (unsigned long)_wifi.lastConnectMs(), _wifi.lastWasFast() ? " (fast connect)" : "");
  }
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
