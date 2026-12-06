#include "AmelTechTMConnector.h"
#include "AmelTMUtil.h"
#include "AmelTechTMWebUI.h"
#include <lwip/sockets.h>

// ======================================================================
//  Helpers
// ======================================================================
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

static void noStore(httpd_req_t *r) { httpd_resp_set_hdr(r, "Cache-Control", "no-store"); }

// "The web app is being used right now": keeps the WiFi radio awake (fast) instead of modem-sleeping.
static void touch(volatile uint32_t &v) {
  uint32_t n = millis();
  v = n ? n : 1;
}

// Called for every new browser connection.
//  TCP_NODELAY: small replies leave at once (no Nagle / delayed-ACK stall of up to ~200 ms)
//  keep-alive : a browser that vanished (closed laptop, left WiFi) frees its socket within ~25 s
static esp_err_t onSocketOpen(httpd_handle_t, int fd) {
  int one = 1, idle = 10, intvl = 5, cnt = 3;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof(one));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof(cnt));
  return ESP_OK;
}

// ======================================================================
//  Server (ESP-IDF esp_http_server: ONE task, 4 sockets, stale connections purged)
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
  cfg.max_open_sockets = 4;        // never exhausts lwIP sockets (WiFi + mDNS + OTA need some)
  cfg.max_uri_handlers = 14;
  cfg.open_fn = onSocketOpen;
  cfg.lru_purge_enable = true;     // stale / half-open connections are dropped automatically
  cfg.recv_wait_timeout = 5;
  cfg.send_wait_timeout = 5;
  cfg.stack_size = 8192;

  if (httpd_start(&_server, &cfg) != ESP_OK) {
    Serial.println(AMELTM_TAG "ERROR: could not start the web server.");
    return false;
  }
  // One server task = one request at a time: two browsers can never fight over the camera.
  addRoute("/", HTTP_GET, hIndex);
  addRoute("/index.html", HTTP_GET, hIndex);
  addRoute("/style.css", HTTP_GET, hStyle);
  addRoute("/script.js", HTTP_GET, hScript);
  addRoute("/capture", HTTP_GET, hCapture);
  addRoute("/api/state", HTTP_GET, hState);
  addRoute("/api/config", HTTP_POST, hConfig);
  addRoute("/api/result", HTTP_POST, hResult);
  addRoute("/api/wifi", HTTP_GET, hWifiGet);
  addRoute("/api/wifi", HTTP_POST, hWifiPost);
  return true;
}

// Optional HTTP Basic login (config.webPassword). Returns false after sending "401".
bool AmelTechTMConnector::guard(httpd_req_t *r) {
  AmelTechTMConnector *me = (AmelTechTMConnector *)r->user_ctx;
  if (me->_authToken.length() == 0) return true;
  char h[160];
  if (httpd_req_get_hdr_value_str(r, "Authorization", h, sizeof(h)) == ESP_OK &&
      amtm::safeEquals(h, me->_authToken.c_str())) {
    return true;
  }
  httpd_resp_set_status(r, "401 Unauthorized");
  httpd_resp_set_hdr(r, "WWW-Authenticate", "Basic realm=\"AmelTech Cam\"");
  httpd_resp_set_type(r, "text/plain");
  httpd_resp_send(r, "Login required", HTTPD_RESP_USE_STRLEN);
  return false;
}

// Static files: gzip from flash + ETag. The browser re-checks (tiny 304 reply) instead of re-downloading.
esp_err_t AmelTechTMConnector::sendAsset(httpd_req_t *r, const char *type, const uint8_t *data, size_t len) {
  char etag[40];
  snprintf(etag, sizeof(etag), "\"%s-%08lx\"", AMELTECH_TM_VERSION, (unsigned long)amtm::fnv1a(data, len));
  char inm[48];
  httpd_resp_set_hdr(r, "ETag", etag);
  httpd_resp_set_hdr(r, "Cache-Control", "no-cache");
  if (httpd_req_get_hdr_value_str(r, "If-None-Match", inm, sizeof(inm)) == ESP_OK && strcmp(inm, etag) == 0) {
    httpd_resp_set_status(r, "304 Not Modified");
    return httpd_resp_send(r, nullptr, 0);
  }
  httpd_resp_set_type(r, type);
  httpd_resp_set_hdr(r, "Content-Encoding", "gzip");
  return httpd_resp_send(r, (const char *)data, len);
}

esp_err_t AmelTechTMConnector::hIndex(httpd_req_t *r) {
  if (!guard(r)) return ESP_OK;
  return sendAsset(r, "text/html; charset=utf-8", INDEX_HTML_GZ, INDEX_HTML_GZ_LEN);
}
esp_err_t AmelTechTMConnector::hStyle(httpd_req_t *r) {
  if (!guard(r)) return ESP_OK;
  return sendAsset(r, "text/css; charset=utf-8", STYLE_CSS_GZ, STYLE_CSS_GZ_LEN);
}
esp_err_t AmelTechTMConnector::hScript(httpd_req_t *r) {
  if (!guard(r)) return ESP_OK;
  return sendAsset(r, "application/javascript; charset=utf-8", SCRIPT_JS_GZ, SCRIPT_JS_GZ_LEN);
}

// ======================================================================
//  /capture  - one FRESH JPEG
// ======================================================================
esp_err_t AmelTechTMConnector::hCapture(httpd_req_t *r) {
  if (!guard(r)) return ESP_OK;
  AmelTechTMConnector *me = (AmelTechTMConnector *)r->user_ctx;
  uint32_t t0 = millis();
  touch(me->_lastActiveMs);
  bool wasAsleep = !me->_cam.awake();
  camera_fb_t *fb = me->_cam.grab();
  if (!fb) {
    Serial.println(AMELTM_TAG "Photo FAILED (camera returned no frame)");
    httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "camera error");
    return ESP_FAIL;
  }
  httpd_resp_set_type(r, "image/jpeg");
  noStore(r);
  size_t len = fb->len;
  int w = fb->width, h = fb->height;
  esp_err_t res = httpd_resp_send(r, (const char *)fb->buf, len);
  me->_cam.release(fb);
  Serial.printf(AMELTM_TAG "Photo %dx%d, %lu bytes, %lu ms%s\n", w, h, (unsigned long)len,
                (unsigned long)(millis() - t0), wasAsleep ? " (camera woke up)" : "");
  return res;
}

// ======================================================================
//  /api/state  - tiny status message polled by the web app
//  run=1 when "image" was typed in the Serial Monitor (or the auto-scan timer is due)
// ======================================================================
esp_err_t AmelTechTMConnector::hState(httpd_req_t *r) {
  if (!guard(r)) return ESP_OK;
  AmelTechTMConnector *me = (AmelTechTMConnector *)r->user_ctx;
  uint32_t now = millis();
  me->_lastPollMs = now ? now : 1;
  bool hiddenTab = false;                              // a background tab must not keep the radio awake
  char q[24], hv[4];
  if (httpd_req_get_url_query_str(r, q, sizeof(q)) == ESP_OK && httpd_query_key_value(q, "h", hv, sizeof(hv)) == ESP_OK)
    hiddenTab = (hv[0] == '1');
  if (!hiddenTab) touch(me->_lastActiveMs);

  uint32_t p = me->_pendingMs;
  int run = (p != 0 && (now - p) < 30000UL) ? 1 : 0;   // "image" typed in the last 30 s
  me->_pendingMs = 0;                                  // only ONE browser runs it
  uint16_t as = me->_set.autoSec();
  if (!run && as && (now - me->_lastRunMs) >= (uint32_t)as * 1000UL) run = 1;
  if (run) me->_lastRunMs = now;

  String url = me->_set.url();
  char esc[420];
  amtm::jsonEscape(url.c_str(), esc, sizeof(esc));
  char buf[640];
  snprintf(buf, sizeof(buf),
           "{\"run\":%d,\"url\":\"%s\",\"mode\":%u,\"minc\":%u,\"auto\":%u,\"cam\":%d,\"rssi\":%d,\"heap\":%lu,\"v\":\"%s\"}",
           run, esc, (unsigned)me->_set.mode(), (unsigned)me->_set.minConf(), (unsigned)as,
           me->_cam.awake() ? 1 : 0, (int)WiFi.RSSI(), (unsigned long)ESP.getFreeHeap(), AMELTECH_TM_VERSION);
  httpd_resp_set_type(r, "application/json");
  noStore(r);
  return httpd_resp_send(r, buf, HTTPD_RESP_USE_STRLEN);
}

// ======================================================================
//  /api/config  (POST)  url= / mode= / minc= / auto= / reset=1
// ======================================================================
esp_err_t AmelTechTMConnector::hConfig(httpd_req_t *r) {
  if (!guard(r)) return ESP_OK;
  AmelTechTMConnector *me = (AmelTechTMConnector *)r->user_ctx;
  touch(me->_lastActiveMs);
  char body[768];
  if (readBody(r, body, sizeof(body)) < 0) {
    httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "bad request");
    return ESP_FAIL;
  }
  String err;
  bool ok = me->_set.apply(body, &err);
  if (ok) Serial.println(AMELTM_TAG "Settings updated from the website.");
  else Serial.printf(AMELTM_TAG "Website settings rejected: %s\n", err.c_str());

  char esc[160];
  amtm::jsonEscape(err.c_str(), esc, sizeof(esc));
  char out[240];
  snprintf(out, sizeof(out), "{\"ok\":%s,\"err\":\"%s\"}", ok ? "true" : "false", esc);
  httpd_resp_set_type(r, "application/json");
  noStore(r);
  return httpd_resp_send(r, out, HTTPD_RESP_USE_STRLEN);
}

// ======================================================================
//  /api/result  (POST)  the browser reports the classification
// ======================================================================
esp_err_t AmelTechTMConnector::hResult(httpd_req_t *r) {
  if (!guard(r)) return ESP_OK;
  AmelTechTMConnector *me = (AmelTechTMConnector *)r->user_ctx;
  touch(me->_lastActiveMs);
  char body[640];
  if (readBody(r, body, sizeof(body)) < 0) {
    httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "bad request");
    return ESP_FAIL;
  }
  xSemaphoreTake(me->_lock, portMAX_DELAY);
  strlcpy(me->_resultBuf, body, sizeof(me->_resultBuf));
  me->_resultPending = true;
  xSemaphoreGive(me->_lock);       // printed by loop(), so Serial output never interleaves
  me->_lastRunMs = millis();       // auto-scan counts from the END of a scan: scans never pile up
  httpd_resp_set_type(r, "text/plain");
  return httpd_resp_send(r, "ok", 2);
}

// ======================================================================
//  /api/wifi  GET = status, saved networks, last scan      POST = scan / add / forget / connect
// ======================================================================
esp_err_t AmelTechTMConnector::hWifiGet(httpd_req_t *r) {
  if (!guard(r)) return ESP_OK;
  AmelTechTMConnector *me = (AmelTechTMConnector *)r->user_ctx;
  touch(me->_lastActiveMs);
  String j = me->_wifi.statusJson();
  httpd_resp_set_type(r, "application/json");
  noStore(r);
  return httpd_resp_send(r, j.c_str(), HTTPD_RESP_USE_STRLEN);
}

esp_err_t AmelTechTMConnector::hWifiPost(httpd_req_t *r) {
  if (!guard(r)) return ESP_OK;
  AmelTechTMConnector *me = (AmelTechTMConnector *)r->user_ctx;
  touch(me->_lastActiveMs);
  char body[512];
  if (readBody(r, body, sizeof(body)) < 0) {
    httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "bad request");
    return ESP_FAIL;
  }
  String v, err;
  bool ok = true;
  if (amtm::formGet(body, "scan", v) && v == "1") {
    me->_wifi.requestScan();
  } else if (amtm::formGet(body, "add", v) && v == "1") {
    String ssid, pass;
    amtm::formGet(body, "ssid", ssid);
    amtm::formGet(body, "pass", pass);
    ok = me->_wifi.addSaved(ssid, pass, &err);
  } else if (amtm::formGet(body, "forget", v)) {
    ok = me->_wifi.forget(v);
    if (!ok) err = "That network is not saved";
  } else if (amtm::formGet(body, "forgetall", v) && v == "1") {
    me->_wifi.forgetAll();
  } else if (amtm::formGet(body, "connect", v) && v == "1") {
    me->_wifi.reconnectNow();
  } else {
    ok = false;
    err = "Nothing to do";
  }
  char esc[160];
  amtm::jsonEscape(err.c_str(), esc, sizeof(esc));
  char out[240];
  snprintf(out, sizeof(out), "{\"ok\":%s,\"err\":\"%s\"}", ok ? "true" : "false", esc);
  httpd_resp_set_type(r, "application/json");
  noStore(r);
  return httpd_resp_send(r, out, HTTPD_RESP_USE_STRLEN);
}
