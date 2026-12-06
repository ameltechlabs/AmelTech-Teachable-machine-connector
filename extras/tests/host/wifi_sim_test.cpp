#include "Arduino.h"
#include "WiFi.h"
#include "Preferences.h"
#include "freertos/semphr.h"
#include "AmelTMWiFi.h"
#include <map>
#include <vector>
#include <string>
#include <iostream>
#include <cstring>

// ============================ fake platform ============================
uint32_t g_now = 1000;
uint32_t millis() { return g_now; }
void delay(uint32_t ms) { g_now += ms; }
size_t strlcpy(char *d, const char *s, size_t n) { size_t l = strlen(s); if (n) { size_t c = l >= n ? n - 1 : l; memcpy(d, s, c); d[c] = 0; } return l; }
SerialStub Serial;
EspStub ESP; int g_restarts = 0;
void EspStub::restart() { g_restarts++; }
SemaphoreHandle_t xSemaphoreCreateMutex() { return (void *)1; }
int xSemaphoreTake(SemaphoreHandle_t, unsigned) { return 1; }
int xSemaphoreGive(SemaphoreHandle_t) { return 1; }

std::map<std::string, std::string> NVS;
bool Preferences::begin(const char *, bool) { return true; }
String Preferences::getString(const char *k, const String &d) { auto it = NVS.find(k); return it == NVS.end() ? d : String(it->second.c_str()); }
size_t Preferences::putString(const char *k, const String &v) { NVS[k] = v.s; return v.length(); }
bool Preferences::remove(const char *k) { return NVS.erase(k) > 0; }
uint8_t Preferences::getUChar(const char *k, uint8_t d) { auto it = NVS.find(k); return it == NVS.end() ? d : (uint8_t)it->second[0]; }
size_t Preferences::putUChar(const char *k, uint8_t v) { NVS[k] = std::string(1, (char)v); return 1; }
uint16_t Preferences::getUShort(const char *, uint16_t d) { return d; }
size_t Preferences::putUShort(const char *, uint16_t) { return 2; }
size_t Preferences::getBytes(const char *k, void *b, size_t n) { auto it = NVS.find(k); if (it == NVS.end()) return 0; size_t c = it->second.size() < n ? it->second.size() : n; memcpy(b, it->second.data(), c); return c; }
size_t Preferences::putBytes(const char *k, const void *b, size_t n) { NVS[k] = std::string((const char *)b, n); return n; }

struct Call { std::string kind, ssid; int ch; std::string bssid; uint32_t t; };
std::vector<Call> calls;
int g_status = 6, g_rssi = -55, g_channel = 6, g_apClients = 0, g_udp = 0, g_scanState = 0;
uint32_t g_scanStart = 0; uint32_t g_scanLatency = 500;
std::string g_ssid; uint8_t g_bssid[6] = {0}; wifi_power_t g_tx = WIFI_POWER_15dBm; bool g_sleep = true;
std::function<void(WiFiEvent_t, WiFiEventInfo_t)> g_cb;
struct FakeAP { std::string ssid; int rssi; int ch; uint8_t b[6]; bool open; };
std::vector<FakeAP> g_aps;

static std::string hex(const uint8_t *b) { char s[20]; snprintf(s, sizeof s, "%02X%02X%02X%02X%02X%02X", b[0], b[1], b[2], b[3], b[4], b[5]); return s; }
WiFiStub WiFi;
void WiFiStub::persistent(bool) {} void WiFiStub::setHostname(const char *) {}
void WiFiStub::mode(int m) { calls.push_back({"mode", std::to_string(m), 0, "", g_now}); if (m == WIFI_OFF) g_status = 6; }
void WiFiStub::setAutoReconnect(bool) {} void WiFiStub::setSleep(bool s) { g_sleep = s; }
void WiFiStub::config(IPAddress, IPAddress, IPAddress, IPAddress) { calls.push_back({"config", "", 0, "", g_now}); }
void WiFiStub::begin(const char *s, const char *) { calls.push_back({"begin", s, 0, "", g_now}); }
void WiFiStub::begin(const char *s, const char *, int32_t ch, const uint8_t *b, bool) { calls.push_back({"begin", s, (int)ch, hex(b), g_now}); }
void WiFiStub::setTxPower(wifi_power_t p) { g_tx = p; }
void WiFiStub::setScanMethod(wifi_scan_method_t) {} void WiFiStub::setSortMethod(wifi_sort_method_t) {}
int WiFiStub::status() { return g_status; } IPAddress WiFiStub::localIP() { return IPAddress(192, 168, 1, 50); }
IPAddress WiFiStub::gatewayIP() { return IPAddress(192, 168, 1, 1); } IPAddress WiFiStub::softAPIP() { return IPAddress(192, 168, 4, 1); }
int WiFiStub::RSSI() { return g_rssi; } int WiFiStub::RSSI(int i) { return g_aps[i].rssi; }
bool WiFiStub::disconnect(bool, bool) { calls.push_back({"disconnect", "", 0, "", g_now}); return true; }
String WiFiStub::SSID() { return String(g_ssid.c_str()); } String WiFiStub::SSID(int i) { return String(g_aps[i].ssid.c_str()); }
uint8_t *WiFiStub::BSSID() { return g_bssid; } uint8_t *WiFiStub::BSSID(int i) { return g_aps[i].b; }
int32_t WiFiStub::channel() { return g_channel; } int32_t WiFiStub::channel(int i) { return g_aps[i].ch; }
int16_t WiFiStub::scanNetworks(bool, bool) { g_scanState = 1; g_scanStart = g_now; calls.push_back({"scan", "", 0, "", g_now}); return -1; }
int16_t WiFiStub::scanComplete() { if (g_scanState == 1) { if (g_now - g_scanStart < g_scanLatency) return -1; g_scanState = 2; } return g_scanState == 2 ? (int16_t)g_aps.size() : -2; }
void WiFiStub::scanDelete() { g_scanState = 0; }
wifi_auth_mode_t WiFiStub::encryptionType(int i) { return g_aps[i].open ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK; }
void WiFiStub::onEvent(std::function<void(WiFiEvent_t, WiFiEventInfo_t)> cb) { g_cb = cb; }
bool WiFiStub::softAP(const char *n, const char *, int, int, int) { calls.push_back({"softAP", n, 0, "", g_now}); return true; }
bool WiFiStub::softAPdisconnect(bool) { calls.push_back({"softAPoff", "", 0, "", g_now}); return true; }
int WiFiStub::softAPgetStationNum() { return g_apClients; } String WiFiStub::macAddress() { return String("AA:BB:CC:DD:EE:FF"); }
int WiFiUDP::beginPacket(IPAddress, uint16_t) { return 1; } size_t WiFiUDP::write(uint8_t) { return 1; } int WiFiUDP::endPacket() { g_udp++; return 1; }

// ============================ test helpers ============================
int fails = 0;
#define CHECK(c) do { if(!(c)) { std::cout << "  FAIL line " << __LINE__ << ": " #c "\n"; fails++; } } while(0)
AmelTMConfig cfg; AmelTMWiFi *W = nullptr;
static const uint8_t BA[6] = {0xAA,1,2,3,4,5}, BB[6] = {0xBB,1,2,3,4,5}, BC[6] = {0xCC,1,2,3,4,5};

void resetWorld(bool clearNvs = true) {
  if (clearNvs) NVS.clear();
  calls.clear(); g_status = 6; g_rssi = -55; g_channel = 6; g_apClients = 0; g_udp = 0; g_scanState = 0; g_restarts = 0; g_aps.clear();
  g_now += 100000; g_tx = WIFI_POWER_15dBm; cfg = AmelTMConfig();
}
int count(const char *kind) { int n = 0; for (auto &c : calls) if (c.kind == kind) n++; return n; }
std::vector<Call> begins() { std::vector<Call> v; for (auto &c : calls) if (c.kind == "begin") v.push_back(c); return v; }
void run(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 50) { g_now += 50; W->update(); } }
void fire(WiFiEvent_t e, uint8_t reason = 0) { WiFiEventInfo_t i; i.wifi_sta_disconnected.reason = reason; g_cb(e, i); }
void joinOk(const char *ssid, const uint8_t *b, int ch) { g_ssid = ssid; memcpy(g_bssid, b, 6); g_channel = ch; g_status = 3; fire(ARDUINO_EVENT_WIFI_STA_GOT_IP); }
void dropEvent(uint8_t reason) { g_status = 6; fire(ARDUINO_EVENT_WIFI_STA_DISCONNECTED, reason); }
void addAP(const char *s, int rssi, int ch, const uint8_t *b, bool open = false) { FakeAP a; a.ssid = s; a.rssi = rssi; a.ch = ch; memcpy(a.b, b, 6); a.open = open; g_aps.push_back(a); }
AmelTMWiFi *fresh() { delete W; W = new AmelTMWiFi(); W->attach(&cfg); return W; }

int main() {
  // ---------- T1: first boot, one network, no cache -> normal connect, cache saved ----------
  std::cout << "T1 first boot\n";
  resetWorld(); fresh(); W->addNetwork("Home", "password1"); W->begin();
  CHECK(begins().size() == 1 && begins()[0].ssid == "Home" && begins()[0].bssid == "");
  run(700); joinOk("Home", BA, 6); W->update();
  CHECK(W->connected()); CHECK(W->takeConnectedEdge()); CHECK(!W->takeConnectedEdge());
  CHECK(NVS.count("cb") && NVS["cb"].size() == 6 && NVS["cc"][0] == 6);
  CHECK(!W->lastWasFast());

  // ---------- T2: reboot -> FAST connect straight to the remembered access point ----------
  std::cout << "T2 fast connect after reboot\n";
  calls.clear(); g_status = 6; fresh(); W->addNetwork("Home", "password1"); W->begin();
  CHECK(begins().size() == 1 && begins()[0].bssid == hex(BA) && begins()[0].ch == 6);
  run(350); joinOk("Home", BA, 6); W->update();
  CHECK(W->connected() && W->lastWasFast() && W->lastConnectMs() >= 300 && W->lastConnectMs() <= 400);
  int writesBefore = (int)NVS.size();
  W->update(); CHECK((int)NVS.size() == writesBefore);

  // ---------- T3: back-off ladder 2,4,8,16,30,30 s + radio reset on 4th failure ----------
  std::cout << "T3 back-off ladder\n";
  resetWorld(); fresh(); W->addNetwork("Home", "password1"); W->begin();
  std::vector<uint32_t> t;
  size_t seen = 0; t.push_back(begins()[0].t); seen = 1;
  for (uint32_t s = 0; s < 140000 && t.size() < 7; s += 50) {
    g_now += 50; W->update();
    if (begins().size() > seen) { seen = begins().size(); t.push_back(begins().back().t); }
    if (W->connected() == false && seen && g_now - t.back() == 100) dropEvent(201);   // AP not found 100 ms after each try
  }
  CHECK(t.size() == 7);
  uint32_t expect[] = {2000, 4000, 8000, 16000, 30000, 30000};
  for (int i = 0; i + 1 < (int)t.size() && i < 6; i++) { long gap = (long)(t[i + 1] - t[i]) - 100; CHECK(labs(gap - (long)expect[i]) <= 100); if (labs(gap - (long)expect[i]) > 100) std::cout << "    gap " << i << " = " << gap << " expected " << expect[i] << "\n"; }
  bool sawOff = false; for (auto &c : calls) if (c.kind == "mode" && c.ssid == "0") sawOff = true; CHECK(sawOff);
  CHECK(g_restarts == 0);   // restart policy only after 600 s

  // ---------- T4: drop -> immediate fast re-join of the same access point ----------
  std::cout << "T4 drop and instant rejoin\n";
  resetWorld(); fresh(); W->addNetwork("Home", "password1"); W->begin(); run(300); joinOk("Home", BA, 6); W->update(); W->takeConnectedEdge();
  calls.clear(); run(5000); dropEvent(200); W->update();
  CHECK(W->takeLostEdge()); CHECK(begins().size() == 1 && begins()[0].bssid == hex(BA));
  String js = W->statusJson(); CHECK(js.s.find("\"drops\":1") != std::string::npos); CHECK(js.s.find("beacon timeout") != std::string::npos);
  run(300); joinOk("Home", BA, 6); W->update(); CHECK(W->connected());

  // ---------- T5: wrong password -> never faster than 15 s ----------
  std::cout << "T5 wrong password\n";
  resetWorld(); fresh(); W->addNetwork("Home", "badpassword"); W->begin(); run(300); dropEvent(202);
  size_t b0 = begins().size(); run(14000); CHECK(begins().size() == b0); run(1500); CHECK(begins().size() == b0 + 1);

  // ---------- T6: several networks -> scan and take the strongest KNOWN one ----------
  std::cout << "T6 strongest known network\n";
  resetWorld(); fresh(); W->addNetwork("Home", "password1"); W->addNetwork("Office", "password2"); W->begin();
  CHECK(begins().size() == 0 && count("scan") == 1);
  addAP("Home", -70, 1, BA); addAP("Office", -50, 11, BB); addAP("Neighbour", -30, 6, BC);
  run(700);
  CHECK(begins().size() == 1 && begins()[0].ssid == "Office" && begins()[0].ch == 11 && begins()[0].bssid == hex(BB));
  resetWorld(); fresh(); W->addNetwork("Home", "password1"); W->addNetwork("Office", "password2"); W->begin(); addAP("Neighbour", -30, 6, BC); run(700);
  CHECK(begins().size() == 1 && begins()[0].bssid == "");   // none visible (maybe hidden): tried one by one

  // ---------- T7: cache wins on the first try even with several networks ----------
  std::cout << "T7 cache first\n";
  resetWorld(); NVS["cs"] = "Home"; NVS["cb"] = std::string((const char *)BA, 6); NVS["cc"] = std::string(1, (char)6);
  fresh(); W->addNetwork("Home", "password1"); W->addNetwork("Office", "password2"); W->begin();
  CHECK(begins().size() == 1 && begins()[0].ssid == "Home" && begins()[0].bssid == hex(BA) && count("scan") == 0);

  // ---------- T8: setup hotspot ----------
  std::cout << "T8 setup hotspot\n";
  resetWorld(); cfg.apFallbackSec = 30; cfg.apPassword = "12345678"; fresh(); W->addNetwork("Home", "password1"); W->begin();
  run(20000); CHECK(count("softAP") == 0); run(30000); CHECK(count("softAP") == 1);   // starts at the next idle moment after 30 s
  bool nameOk = false; for (auto &c : calls) if (c.kind == "softAP" && c.ssid == "AmelTech-CAM-EEFF") nameOk = true; CHECK(nameOk); CHECK(W->apActive());
  g_apClients = 1; size_t bb = begins().size(); run(90000); CHECK(begins().size() == bb);          // a phone is on the hotspot: never kicked off
  g_apClients = 0; run(35000); CHECK(begins().size() > bb);                                          // phone left: retries resume
  joinOk("Home", BA, 6); run(100); CHECK(W->connected() && W->apActive()); run(21000); CHECK(!W->apActive() && count("softAPoff") == 1);
  resetWorld(); cfg.apFallbackSec = 30; cfg.apPassword = "short"; fresh(); W->addNetwork("Home", "password1"); W->begin(); run(60000); CHECK(count("softAP") == 0);  // bad password: refuses
  resetWorld(); cfg.apFallbackSec = 30; cfg.apPassword = "12345678"; fresh(); W->begin(); run(100); CHECK(count("softAP") == 1);     // no networks at all: hotspot at once
  g_apClients = 1; String js2; 
  { String j = W->statusJson(); CHECK(j.s.find("\"ap\":1") != std::string::npos); CHECK(j.s.find("\"apip\":\"1.2.3.4\"") != std::string::npos); }   // (the fake IPAddress prints 1.2.3.4)

  // ---------- T9: last-resort reboot ----------
  std::cout << "T9 reboot policy\n";
  resetWorld(); cfg.wifiRestartAfterSec = 60; fresh(); W->addNetwork("Home", "password1"); W->begin(); run(59000); CHECK(g_restarts == 0); run(3000); CHECK(g_restarts >= 1);   // (the fake restart() does not halt, so it may repeat)
  resetWorld(); cfg.wifiRestartAfterSec = 0; fresh(); W->addNetwork("Home", "password1"); W->begin(); run(900000); CHECK(g_restarts == 0);

  // ---------- T10: keep-alive ----------
  std::cout << "T10 keep-alive\n";
  resetWorld(); fresh(); W->addNetwork("Home", "password1"); W->begin(); joinOk("Home", BA, 6); W->update(); g_udp = 0; run(61000); CHECK(g_udp >= 2 && g_udp <= 4);
  resetWorld(); cfg.wifiKeepAliveSec = 0; fresh(); W->addNetwork("Home", "password1"); W->begin(); joinOk("Home", BA, 6); W->update(); g_udp = 0; run(61000); CHECK(g_udp == 0);

  // ---------- T11: roaming ----------
  std::cout << "T11 roaming\n";
  resetWorld(); fresh(); W->addNetwork("Mesh", "password1"); W->begin(); g_rssi = -80; joinOk("Mesh", BA, 1); W->update(); calls.clear();
  addAP("Mesh", -80, 1, BA); addAP("Mesh", -60, 11, BB);
  run(30000); CHECK(count("scan") == 0);                                       // not before 60 s online
  run(40000); CHECK(begins().size() == 1 && begins()[0].bssid == hex(BB) && begins()[0].ch == 11);
  resetWorld(); fresh(); W->addNetwork("Mesh", "password1"); W->begin(); g_rssi = -80; joinOk("Mesh", BA, 1); W->update(); calls.clear();
  addAP("Mesh", -80, 1, BA); addAP("Mesh", -74, 11, BB); run(70000); CHECK(count("scan") >= 1 && begins().size() == 0);   // only 6 dB better: stay
  resetWorld(); fresh(); W->addNetwork("Mesh", "password1"); W->begin(); g_rssi = -50; joinOk("Mesh", BA, 1); W->update(); calls.clear(); run(130000); CHECK(count("scan") == 0);   // strong signal: never scans
  resetWorld(); cfg.wifiRoaming = false; fresh(); W->addNetwork("Mesh", "password1"); W->begin(); g_rssi = -85; joinOk("Mesh", BA, 1); W->update(); calls.clear(); run(130000); CHECK(count("scan") == 0);

  // ---------- T12: adaptive TX power ----------
  std::cout << "T12 adaptive TX\n";
  resetWorld(); cfg.wifiRoaming = false; fresh(); W->addNetwork("Home", "password1"); W->begin(); g_rssi = -80; joinOk("Home", BA, 6); W->update();
  run(6000); CHECK(g_tx == WIFI_POWER_19_5dBm); g_rssi = -60; run(6000); CHECK(g_tx == WIFI_POWER_15dBm);

  // ---------- T13: the echo of our own disconnect() must not fail an attempt ----------
  std::cout << "T13 own disconnect echo\n";
  resetWorld(); fresh(); W->addNetwork("Home", "password1"); W->begin(); dropEvent(8); run(500); CHECK(begins().size() == 1);   // muted: still connecting
  run(1500); dropEvent(201); run(100); CHECK(begins().size() == 1);                                                          // real failure: now back-off (2 s)
  run(2100); CHECK(begins().size() == 2);

  // ---------- T14: saved networks (website / Serial) ----------
  std::cout << "T14 saved networks\n";
  resetWorld(); fresh(); W->begin(); run(100); CHECK(begins().size() == 0);                                                  // nothing configured: idle
  String err;
  CHECK(!W->addSaved("", "12345678", &err)); CHECK(!W->addSaved("Cafe", "123", &err)); CHECK(!W->addSaved(String(std::string(40, 'x').c_str()), "", &err));
  CHECK(W->addSaved("Cafe", "12345678", &err)); run(100); CHECK(begins().size() == 1 && begins()[0].ssid == "Cafe");        // tried right away
  CHECK(W->addSaved("Cafe", "87654321", &err)); CHECK(W->knownCount() == 1);                                                // same name = update
  CHECK(W->addSaved("A1", "", &err)); CHECK(W->addSaved("A2", "12345678", &err)); CHECK(W->addSaved("A3", "12345678", &err));
  CHECK(!W->addSaved("A4", "12345678", &err) && err.length() > 0);                                                           // 4 max
  fresh(); W->begin(); CHECK(W->knownCount() == 4);                                                                          // survives reboot
  CHECK(W->forget("A2")); CHECK(!W->forget("nope")); CHECK(W->knownCount() == 3); W->forgetAll(); CHECK(W->knownCount() == 0);
  fresh(); W->addNetwork("FromSketch", "password1"); W->begin(); W->addSaved("FromSketch", "password1", &err); CHECK(W->knownCount() == 2);   // counted twice in storage, deduplicated when connecting
  { String j = W->statusJson(); CHECK(j.s.find("\"saved\":[\"FromSketch\"]") != std::string::npos); }

  // ---------- T15: reconnect now skips the cache and re-evaluates ----------
  std::cout << "T15 reconnect now\n";
  resetWorld(); fresh(); W->addNetwork("Home", "password1"); W->begin(); run(300); joinOk("Home", BA, 6); W->update(); calls.clear();
  W->reconnectNow(); run(100);
  CHECK(!W->connected() && begins().size() == 1 && begins()[0].bssid == "");

  // ---------- T16: web scan list ----------
  std::cout << "T16 scan list\n";
  resetWorld(); cfg.wifiRoaming = false; fresh(); W->addNetwork("Home", "password1"); W->begin(); joinOk("Home", BA, 6); W->update();
  addAP("Weak", -85, 1, BA); addAP("Strong", -40, 6, BB); addAP("Strong", -60, 6, BC); addAP("", -30, 6, BC); addAP("Open", -70, 3, BC, true);
  W->requestScan(); { String j = W->statusJson(); CHECK(j.s.find("\"scanning\":1") != std::string::npos); }
  run(1000);
  { String j = W->statusJson(); CHECK(j.s.find("\"scanning\":0") != std::string::npos);
    size_t s1 = j.s.find("\"s\":\"Strong\""), s2 = j.s.find("\"s\":\"Open\""), s3 = j.s.find("\"s\":\"Weak\"");
    CHECK(s1 != std::string::npos && s2 != std::string::npos && s3 != std::string::npos && s1 < s2 && s2 < s3);        // strongest first
    CHECK(j.s.find("\"r\":-40") != std::string::npos && j.s.find("\"r\":-60") == std::string::npos);                   // duplicates merged, hidden skipped
    CHECK(j.s.find("\"s\":\"\"") == std::string::npos); }

  // ---------- T17: static IP is applied before every join ----------
  std::cout << "T17 static ip\n";
  resetWorld(); fresh(); W->setStaticIP(IPAddress(192,168,1,60), IPAddress(192,168,1,1), IPAddress(255,255,255,0), IPAddress(8,8,8,8)); W->addNetwork("Home", "password1"); W->begin();
  CHECK(calls.size() >= 2); bool cfgBeforeBegin = false; for (size_t i = 0; i + 1 < calls.size(); i++) if (calls[i].kind == "config" && calls[i + 1].kind == "begin") cfgBeforeBegin = true; CHECK(cfgBeforeBegin);

  // ---------- T18: waitConnected ----------
  std::cout << "T18 waitConnected\n";
  resetWorld(); fresh(); W->begin(); uint32_t t0 = g_now; CHECK(!W->waitConnected(20000) && g_now - t0 < 100);               // no networks: returns at once
  resetWorld(); fresh(); W->addNetwork("Home", "password1"); W->begin(); t0 = g_now; CHECK(!W->waitConnected(3000) && g_now - t0 >= 3000);

  std::cout << (fails ? "\nWIFI TESTS FAILED\n" : "\nALL WIFI STATE-MACHINE TESTS PASSED\n");
  return fails ? 1 : 0;
}
