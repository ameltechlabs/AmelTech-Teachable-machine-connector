#include "AmelTechTMConnector.h"
#include "AmelTechTMWebUI.h"
#include <ESPmDNS.h>
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"

#define TM_TAG "[AmelTech TM] "
#define FLASH_LED_PIN 4

// ======================================================================
//  Small helpers
// ======================================================================
static int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static String urlDecode(const char *s, size_t n) {
  String out;
  out.reserve(n);
  for (size_t i = 0; i < n; i++) {
    char c = s[i];
    if (c == '+') {
      out += ' ';
    } else if (c == '%' && i + 2 < n && hexVal(s[i + 1]) >= 0 && hexVal(s[i + 2]) >= 0) {
      out += (char)(hexVal(s[i + 1]) * 16 + hexVal(s[i + 2]));
      i += 2;
    } else {
      out += c;
    }
  }
  return out;
}

static String formValue(const char *body, const char *key) {
  size_t kl = strlen(key);
  const char *p = body;
  while (*p) {
    if (strncmp(p, key, kl) == 0 && p[kl] == '=') {
      p += kl + 1;
      const char *e = strchr(p, '&');
      return urlDecode(p, e ? (size_t)(e - p) : strlen(p));
    }
    const char *amp = strchr(p, '&');
    if (!amp) break;
    p = amp + 1;
  }
  return String();
}

static void jsonEscape(const char *in, char *out, size_t cap) {
  size_t j = 0;
  for (size_t i = 0; in[i] && j + 2 < cap; i++) {
    if (in[i] == '"' || in[i] == '\\') out[j++] = '\\';
    out[j++] = in[i];
  }
  out[j] = 0;
}

// Reads a small POST body into buf. Returns length, or -1 on error.
static int readBody(httpd_req_t *r, char *buf, size_t cap) {
  size_t total = r->content_len;
  if (total == 0 || total >= cap) return -1;
  size_t got = 0;
  int timeouts = 0;
  while (got < total) {
    int n = httpd_req_recv(r, buf + got, total - got);
    if (n == HTTPD_SOCK_ERR_TIMEOUT) {
      if (++timeouts > 3) return -1;
      continue;
    }
    if (n <= 0) return -1;
    got += n;
  }
  buf[got] = 0;
  return (int)got;
}

// ======================================================================
//  Public API
// ======================================================================
void AmelTechTMConnector::setModelURL(const String &url) {
  _codeURL = normalizeURL(url);
  if (_codeURL.length() == 0 && url.length() > 0) {
    Serial.println(TM_TAG "WARNING: setModelURL() ignored - use https://teachablemachine.withgoogle.com/models/XXXX/");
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

String AmelTechTMConnector::modelURL() {
  String u;
  if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);
  u = _modelURL;
  if (_lock) xSemaphoreGive(_lock);
  return u;
}

String AmelTechTMConnector::lastLabel() {
  String u;
  if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);
  u = _lastLabel;
  if (_lock) xSemaphoreGive(_lock);
  return u;
}

float AmelTechTMConnector::lastConfidence() { return _lastConf; }

bool AmelTechTMConnector::begin(const char *ssid, const char *password) {
  _ssid = ssid ? ssid : "";
  _pass = password ? password : "";
  if (!_lock) _lock = xSemaphoreCreateMutex();

  if (config.disableBrownout) WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);
  setCpuFrequencyMhz(config.cpuMHz);
  pinMode(FLASH_LED_PIN, OUTPUT);
  digitalWrite(FLASH_LED_PIN, LOW);

  Serial.printf("\n" TM_TAG "v%s starting (CPU %u MHz)\n", AMELTECH_TM_VERSION, (unsigned)getCpuFrequencyMhz());

  loadModelURL();

  bool camOK = initCamera();
  if (!camOK) {
    Serial.println(TM_TAG "ERROR: camera init failed. Select board 'AI Thinker ESP32-CAM', enable PSRAM and use a solid 5V/2A supply.");
  }
  bool wifiOK = connectWiFi();
  bool srvOK = startServer();

  if (wifiOK) {
    _wasConnected = true;
    startMDNS();
    printBanner();
  } else {
    _wifiDownSince = millis();
    Serial.println(TM_TAG "WiFi not connected yet - will keep retrying in the background.");
  }
  return camOK && wifiOK && srvOK;
}

void AmelTechTMConnector::loop() {
  handleSerial();
  processResult();
  checkWiFi();
  delay(5);   // lets the CPU idle: less heat, more time for WiFi
}

void AmelTechTMConnector::requestImage() {
  if (modelURL().length() == 0) {
    Serial.println(TM_TAG "No Teachable Machine URL yet. Type: url https://teachablemachine.withgoogle.com/models/XXXX/");
  }
  _pendingMs = millis() ? millis() : 1;
  bool browserOpen = _lastPollMs != 0 && (millis() - _lastPollMs) < 6000;
  if (browserOpen) {
    Serial.println(TM_TAG "Image requested -> web app will capture & analyze...");
  } else {
    Serial.printf(TM_TAG "No web app is open. Open %s in a browser within 30 s and it will run automatically.\n",
                  localURL().c_str());
  }
}

// ======================================================================
//  Camera
// ======================================================================
bool AmelTechTMConnector::initCamera() {
  if (_camReady) {
    esp_camera_deinit();
    _camReady = false;
  }

  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer = LEDC_TIMER_0;
  // AI Thinker ESP32-CAM pin map
  c.pin_d0 = 5;  c.pin_d1 = 18; c.pin_d2 = 19; c.pin_d3 = 21;
  c.pin_d4 = 36; c.pin_d5 = 39; c.pin_d6 = 34; c.pin_d7 = 35;
  c.pin_xclk = 0;  c.pin_pclk = 22; c.pin_vsync = 25; c.pin_href = 23;
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  c.pin_sccb_sda = 26; c.pin_sccb_scl = 27;
#else
  c.pin_sscb_sda = 26; c.pin_sscb_scl = 27;
#endif
  c.pin_pwdn = 32;
  c.pin_reset = -1;
  c.xclk_freq_hz = config.xclkMHz * 1000000;
  c.pixel_format = PIXFORMAT_JPEG;
  c.jpeg_quality = config.jpegQuality;
  c.fb_count = 1;                         // one buffer: pipeline idles between photos (cooler)
  c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;

  bool ps = psramFound();
  c.fb_location = ps ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  c.frame_size = config.frameSize;
  if (!ps && c.frame_size > FRAMESIZE_SVGA) c.frame_size = FRAMESIZE_SVGA;

  esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) {
    Serial.printf(TM_TAG "esp_camera_init failed (0x%x)\n", (unsigned)err);
    return false;
  }
  _camReady = true;

  sensor_t *s = esp_camera_sensor_get();
  if (s) {
    s->set_whitebal(s, 1);
    s->set_awb_gain(s, 1);
    s->set_exposure_ctrl(s, 1);
    s->set_aec2(s, 1);          // better exposure in dim light
    s->set_gain_ctrl(s, 1);
    s->set_lenc(s, 1);          // lens shading correction
    s->set_bpc(s, 1);
    s->set_wpc(s, 1);
    s->set_hmirror(s, config.hMirror ? 1 : 0);
    s->set_vflip(s, config.vFlip ? 1 : 0);
  }

  // The first frames after start-up have unsettled colour/exposure: throw them away.
  for (int i = 0; i < 2; i++) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (fb) esp_camera_fb_return(fb);
  }
  _lastCaptureMs = millis();
  return true;
}

// Returns a FRESH frame (never a stale one from before the camera went idle).
camera_fb_t *AmelTechTMConnector::grabFrame() {
  if (!_camReady && !initCamera()) return nullptr;

  uint32_t now = millis();
  uint32_t gap = now - _lastCaptureMs;
  if (gap < config.minCaptureGapMs) delay(config.minCaptureGapMs - gap);

  // After a long idle the sensor needs an extra frame for auto exposure to settle.
  int discard = (millis() - _lastCaptureMs > 3000) ? 2 : 1;
  if (config.flashOnCapture) digitalWrite(FLASH_LED_PIN, HIGH);
  for (int i = 0; i < discard; i++) {
    camera_fb_t *old = esp_camera_fb_get();
    if (old) esp_camera_fb_return(old);
  }
  camera_fb_t *fb = esp_camera_fb_get();
  if (config.flashOnCapture) digitalWrite(FLASH_LED_PIN, LOW);

  if (fb) {
    _camFails = 0;
  } else if (++_camFails >= 3) {
    Serial.println(TM_TAG "Camera stopped answering - re-initialising it...");
    _camFails = 0;
    if (!initCamera()) {
      Serial.println(TM_TAG "Camera could not recover - restarting the board.");
      delay(300);
      ESP.restart();
    }
  }
  return fb;
}

// ======================================================================
//  WiFi
// ======================================================================
bool AmelTechTMConnector::connectWiFi() {
  WiFi.persistent(false);
  WiFi.setHostname(config.hostname);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(true);                       // modem sleep: big heat/power saver
  if (_staticIP) WiFi.config(_ip, _gw, _mask, _dns);
  WiFi.begin(_ssid.c_str(), _pass.c_str());
  WiFi.setTxPower(config.txPower);

  Serial.print(TM_TAG "Connecting to WiFi");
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
  if (MDNS.begin(config.hostname)) {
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
      Serial.println(TM_TAG "WiFi reconnected.");
      printBanner();
    }
    return;
  }

  if (_wasConnected) {
    _wasConnected = false;
    _wifiDownSince = now;
    Serial.println(TM_TAG "WiFi lost - reconnecting...");
  }
  if (_wifiDownSince == 0) _wifiDownSince = now;

  if (now - _wifiDownSince > 300000UL) {
    Serial.println(TM_TAG "WiFi down for 5 minutes - restarting.");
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
  Serial.println();
  Serial.println(F("============================================================"));
  Serial.println(F("  AmelTech Teachable Machine Connector  (AI Thinker ESP32-CAM)"));
  Serial.printf("  Web app   : %s\n", localURL().c_str());
  if (_mdnsStarted) Serial.printf("  Also at   : http://%s.local\n", config.hostname);
  String m = modelURL();
  Serial.printf("  Model URL : %s\n", m.length() ? m.c_str() : "(not set - add it on the website or: url <link>)");
  Serial.println(F("  Serial    : type 'image' to capture + analyze, 'help' for more"));
  Serial.println(F("============================================================"));
}

// ======================================================================
//  Model URL (code default  ->  website / serial override saved in flash)
// ======================================================================
String AmelTechTMConnector::normalizeURL(String u) {
  u.trim();
  if (!(u.startsWith("https://") || u.startsWith("http://"))) return "";
  if (u.length() > 200) return "";
  for (size_t i = 0; i < u.length(); i++) {
    char c = u[i];
    if (c <= 32 || c == '"' || c == '\\' || c == '<' || c == '>') return "";
  }
  int q = u.indexOf('#');
  if (q >= 0) u = u.substring(0, q);
  q = u.indexOf('?');
  if (q >= 0) u = u.substring(0, q);
  if (u.endsWith(".json")) u = u.substring(0, u.lastIndexOf('/') + 1);  // user pasted .../model.json
  if (!u.endsWith("/")) u += "/";
  return u;
}

void AmelTechTMConnector::loadModelURL() {
  xSemaphoreTake(_lock, portMAX_DELAY);
  _prefs.begin("ameltech_tm", false);
  String storedCode = _prefs.getString("code", "");
  String override_ = _prefs.getString("url", "");
  if (storedCode != _codeURL) {          // you changed the URL in the sketch -> the sketch wins
    _prefs.putString("code", _codeURL);
    _prefs.remove("url");
    override_ = "";
  }
  _modelURL = override_.length() ? override_ : _codeURL;
  xSemaphoreGive(_lock);
}

// Empty / "reset" = go back to the URL written in the sketch.
bool AmelTechTMConnector::applyModelURL(const String &raw) {
  String r = raw;
  r.trim();
  if (r.length() == 0 || r.equalsIgnoreCase("reset")) {
    xSemaphoreTake(_lock, portMAX_DELAY);
    _modelURL = _codeURL;
    _prefs.remove("url");
    xSemaphoreGive(_lock);
    Serial.printf(TM_TAG "Model URL reset to sketch default: %s\n", _codeURL.length() ? _codeURL.c_str() : "(none)");
    return true;
  }
  String n = normalizeURL(r);
  if (n.length() == 0) {
    Serial.println(TM_TAG "Invalid model URL (must start with https:// and be under 200 characters).");
    return false;
  }
  xSemaphoreTake(_lock, portMAX_DELAY);
  _modelURL = n;
  _prefs.putString("url", n);
  xSemaphoreGive(_lock);
  Serial.printf(TM_TAG "Model URL saved: %s\n", n.c_str());
  return true;
}

// ======================================================================
//  Serial Monitor commands
// ======================================================================
void AmelTechTMConnector::handleSerial() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r' || c == '\n') {
      if (_line.length()) {
        String cmd = _line;
        _line = "";
        processCommand(cmd);
      }
    } else if (_line.length() < 256) {
      _line += c;
    }
  }
}

void AmelTechTMConnector::processCommand(String cmd) {
  cmd.trim();
  String low = cmd;
  low.toLowerCase();

  if (low == "image" || low == "capture" || low == "scan") {
    requestImage();
  } else if (low == "ip" || low == "web") {
    Serial.printf(TM_TAG "Web app: %s\n", localURL().c_str());
  } else if (low == "url") {
    String m = modelURL();
    Serial.printf(TM_TAG "Model URL: %s\n", m.length() ? m.c_str() : "(not set)");
  } else if (low.startsWith("url ")) {
    String arg = cmd.substring(4);
    applyModelURL(arg);
  } else if (low == "status") {
    Serial.printf(TM_TAG "WiFi %s | RSSI %d dBm | IP %s\n", isConnected() ? "connected" : "DOWN",
                  WiFi.RSSI(), WiFi.localIP().toString().c_str());
    Serial.printf(TM_TAG "Free heap %lu B | PSRAM %lu B | CPU %u MHz | Uptime %lu s\n",
                  (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getFreePsram(),
                  (unsigned)getCpuFrequencyMhz(), (unsigned long)(millis() / 1000));
    String m = modelURL();
    Serial.printf(TM_TAG "Model URL: %s\n", m.length() ? m.c_str() : "(not set)");
  } else if (low == "reboot" || low == "restart") {
    Serial.println(TM_TAG "Restarting...");
    delay(200);
    ESP.restart();
  } else if (low == "help" || low == "?") {
    Serial.println(F(TM_TAG "Commands:"));
    Serial.println(F("  image          capture a photo and classify it (result shown here + on the website)"));
    Serial.println(F("  ip             show the web app address"));
    Serial.println(F("  url            show the Teachable Machine URL"));
    Serial.println(F("  url <link>     set a new Teachable Machine URL (saved in flash)"));
    Serial.println(F("  url reset      go back to the URL written in the sketch"));
    Serial.println(F("  status         WiFi / memory / uptime"));
    Serial.println(F("  reboot         restart the ESP32-CAM"));
  } else if (cmd.length()) {
    Serial.println(TM_TAG "Unknown command. Type 'help'.");
  }
}

// ======================================================================
//  Results coming back from the browser
// ======================================================================
void AmelTechTMConnector::processResult() {
  if (!_resultPending) return;
  char local[640];
  xSemaphoreTake(_lock, portMAX_DELAY);
  strlcpy(local, _resultBuf, sizeof(local));
  _resultPending = false;
  xSemaphoreGive(_lock);

  String bestLabel;
  float bestConf = 0;
  int idx = 0;
  char *save = nullptr;
  Serial.println();
  Serial.println(TM_TAG "-------- RESULT --------");
  for (char *ln = strtok_r(local, "\n", &save); ln; ln = strtok_r(nullptr, "\n", &save)) {
    char *tab = strchr(ln, '\t');
    if (!tab) continue;
    *tab = 0;
    float conf = atof(tab + 1);
    if (idx == 0) {
      bestLabel = ln;
      bestConf = conf;
      Serial.printf("  Best match: %s (%.1f%%)\n", ln, conf);
      Serial.println("  All classes:");
    }
    Serial.printf("    - %s: %.1f%%\n", ln, conf);
    idx++;
  }
  Serial.println(TM_TAG "------------------------");
  if (idx == 0) return;

  xSemaphoreTake(_lock, portMAX_DELAY);
  _lastLabel = bestLabel;
  _lastConf = bestConf;
  xSemaphoreGive(_lock);
  if (_cb) _cb(bestLabel, bestConf);
}

// ======================================================================
//  HTTP server (ESP-IDF esp_http_server: one task, 4 sockets, auto-purge)
// ======================================================================
void AmelTechTMConnector::addRoute(const char *uri, httpd_method_t method, esp_err_t (*handler)(httpd_req_t *)) {
  httpd_uri_t u = {};
  u.uri = uri;
  u.method = method;
  u.handler = handler;
  u.user_ctx = this;
  httpd_register_uri_handler(_server, &u);
}

bool AmelTechTMConnector::startServer() {
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.server_port = config.httpPort;
  cfg.max_open_sockets = 4;        // never exhausts lwIP sockets (WiFi + mDNS need some)
  cfg.max_uri_handlers = 10;
  cfg.lru_purge_enable = true;     // stale/half-open connections are dropped automatically
  cfg.recv_wait_timeout = 5;
  cfg.send_wait_timeout = 5;
  cfg.stack_size = 8192;

  if (httpd_start(&_server, &cfg) != ESP_OK) {
    Serial.println(TM_TAG "ERROR: could not start the web server.");
    return false;
  }
  // Single server task = requests are handled one at a time, so two clients can never
  // fight over the camera frame buffer.
  addRoute("/", HTTP_GET, hIndex);
  addRoute("/index.html", HTTP_GET, hIndex);
  addRoute("/style.css", HTTP_GET, hStyle);
  addRoute("/script.js", HTTP_GET, hScript);
  addRoute("/capture", HTTP_GET, hCapture);
  addRoute("/api/state", HTTP_GET, hState);
  addRoute("/api/config", HTTP_POST, hConfig);
  addRoute("/api/result", HTTP_POST, hResult);
  return true;
}

esp_err_t AmelTechTMConnector::sendAsset(httpd_req_t *r, const char *type, const uint8_t *data, size_t len) {
  httpd_resp_set_type(r, type);
  httpd_resp_set_hdr(r, "Content-Encoding", "gzip");
  httpd_resp_set_hdr(r, "Cache-Control", "max-age=120");
  return httpd_resp_send(r, (const char *)data, len);
}

esp_err_t AmelTechTMConnector::hIndex(httpd_req_t *r) {
  return sendAsset(r, "text/html; charset=utf-8", INDEX_HTML_GZ, INDEX_HTML_GZ_LEN);
}
esp_err_t AmelTechTMConnector::hStyle(httpd_req_t *r) {
  return sendAsset(r, "text/css; charset=utf-8", STYLE_CSS_GZ, STYLE_CSS_GZ_LEN);
}
esp_err_t AmelTechTMConnector::hScript(httpd_req_t *r) {
  return sendAsset(r, "application/javascript; charset=utf-8", SCRIPT_JS_GZ, SCRIPT_JS_GZ_LEN);
}

esp_err_t AmelTechTMConnector::hCapture(httpd_req_t *r) {
  AmelTechTMConnector *me = (AmelTechTMConnector *)r->user_ctx;
  uint32_t t0 = millis();
  camera_fb_t *fb = me->grabFrame();
  if (!fb) {
    Serial.println(TM_TAG "Photo FAILED (camera returned no frame)");
    httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "camera error");
    return ESP_FAIL;
  }
  httpd_resp_set_type(r, "image/jpeg");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  size_t len = fb->len;
  int w = fb->width, h = fb->height;
  esp_err_t res = httpd_resp_send(r, (const char *)fb->buf, len);
  esp_camera_fb_return(fb);                 // give the buffer back immediately -> camera idles
  me->_lastCaptureMs = millis();
  Serial.printf(TM_TAG "Photo captured %dx%d, %lu bytes, %lu ms\n", w, h, (unsigned long)len,
                (unsigned long)(millis() - t0));
  return res;
}

esp_err_t AmelTechTMConnector::hState(httpd_req_t *r) {
  AmelTechTMConnector *me = (AmelTechTMConnector *)r->user_ctx;
  me->_lastPollMs = millis() ? millis() : 1;

  uint32_t p = me->_pendingMs;
  int run = (p != 0 && (millis() - p) < 30000UL) ? 1 : 0;   // "image" typed in the last 30 s
  me->_pendingMs = 0;                                       // only ONE browser runs it

  String url = me->modelURL();
  char esc[420];
  jsonEscape(url.c_str(), esc, sizeof(esc));
  char buf[560];
  snprintf(buf, sizeof(buf), "{\"run\":%d,\"url\":\"%s\",\"rssi\":%d,\"heap\":%lu,\"v\":\"%s\"}",
           run, esc, (int)WiFi.RSSI(), (unsigned long)ESP.getFreeHeap(), AMELTECH_TM_VERSION);
  httpd_resp_set_type(r, "application/json");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  return httpd_resp_send(r, buf, HTTPD_RESP_USE_STRLEN);
}

esp_err_t AmelTechTMConnector::hConfig(httpd_req_t *r) {
  AmelTechTMConnector *me = (AmelTechTMConnector *)r->user_ctx;
  char body[400];
  if (readBody(r, body, sizeof(body)) < 0) {
    httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "bad request");
    return ESP_FAIL;
  }
  bool ok = me->applyModelURL(formValue(body, "url"));
  httpd_resp_set_type(r, "application/json");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  return httpd_resp_send(r, ok ? "{\"ok\":true}" : "{\"ok\":false}", HTTPD_RESP_USE_STRLEN);
}

esp_err_t AmelTechTMConnector::hResult(httpd_req_t *r) {
  AmelTechTMConnector *me = (AmelTechTMConnector *)r->user_ctx;
  char body[640];
  if (readBody(r, body, sizeof(body)) < 0) {
    httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "bad request");
    return ESP_FAIL;
  }
  xSemaphoreTake(me->_lock, portMAX_DELAY);
  strlcpy(me->_resultBuf, body, sizeof(me->_resultBuf));
  me->_resultPending = true;
  xSemaphoreGive(me->_lock);       // printed by loop() so Serial output never interleaves
  httpd_resp_set_type(r, "text/plain");
  return httpd_resp_send(r, "ok", 2);
}
