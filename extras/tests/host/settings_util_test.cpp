#include "Arduino.h"
#include "Preferences.h"
#include "freertos/semphr.h"
#include "AmelTMUtil.h"
#include "AmelTMSettings.h"
#include <map>
#include <cassert>
#include <iostream>

// ---- in-memory "flash" (survives across Preferences instances like real NVS) ----
static std::map<std::string, std::string> NVS;
bool Preferences::begin(const char *, bool) { return true; }
String Preferences::getString(const char *k, const String &d) { auto it = NVS.find(k); return it == NVS.end() ? d : String(it->second.c_str()); }
size_t Preferences::putString(const char *k, const String &v) { NVS[k] = v.s; return v.length(); }
bool Preferences::remove(const char *k) { return NVS.erase(k) > 0; }
uint8_t Preferences::getUChar(const char *k, uint8_t d) { auto it = NVS.find(k); return it == NVS.end() ? d : (uint8_t)atoi(it->second.c_str()); }
size_t Preferences::putUChar(const char *k, uint8_t v) { NVS[k] = std::to_string(v); return 1; }
uint16_t Preferences::getUShort(const char *k, uint16_t d) { auto it = NVS.find(k); return it == NVS.end() ? d : (uint16_t)atoi(it->second.c_str()); }
size_t Preferences::putUShort(const char *k, uint16_t v) { NVS[k] = std::to_string(v); return 2; }
SemaphoreHandle_t xSemaphoreCreateMutex() { return (void *)1; }
int xSemaphoreTake(SemaphoreHandle_t, unsigned) { return 1; }
int xSemaphoreGive(SemaphoreHandle_t) { return 1; }

#define CHECK(c) do { if(!(c)) { std::cout << "FAIL line " << __LINE__ << ": " #c "\n"; fails++; } } while(0)
int fails = 0;

int main() {
  using namespace amtm;
  // ---------- util ----------
  CHECK(urlDecode("a%2Fb+c%3A", 10).s == "a/b c:");
  String v;
  CHECK(formGet("url=https%3A%2F%2Fx.com%2Fm%2F&mode=2", "url", v) && v.s == "https://x.com/m/");
  CHECK(formGet("url=a&mode=2", "mode", v) && v.s == "2");
  CHECK(!formGet("url=a&mode=2", "minc", v));
  CHECK(!formGet("xurl=a", "url", v));                       // key must match exactly
  CHECK(formGet("url=&mode=1", "url", v) && v.length() == 0); // present but empty
  CHECK(base64("admin:pass").s == "YWRtaW46cGFzcw==");
  CHECK(base64("a").s == "YQ==");
  CHECK(base64("ab").s == "YWI=");
  CHECK(base64("abc").s == "YWJj");
  CHECK(safeEquals("Basic abc", "Basic abc"));
  CHECK(!safeEquals("Basic abc", "Basic abd"));
  CHECK(!safeEquals("Basic abc", "Basic abcd"));
  CHECK(normalizeModelURL("https://teachablemachine.withgoogle.com/models/AbC/").s == "https://teachablemachine.withgoogle.com/models/AbC/");
  CHECK(normalizeModelURL("  https://teachablemachine.withgoogle.com/models/AbC  ").s == "https://teachablemachine.withgoogle.com/models/AbC/");
  CHECK(normalizeModelURL("https://teachablemachine.withgoogle.com/models/AbC/model.json").s == "https://teachablemachine.withgoogle.com/models/AbC/");
  CHECK(normalizeModelURL("https://t.com/models/AbC/?x=1#y").s == "https://t.com/models/AbC/");
  CHECK(normalizeModelURL("ftp://x/").length() == 0);
  CHECK(normalizeModelURL("https://x.com/a\"b/").length() == 0);
  CHECK(normalizeModelURL("https://x.com/a b/").length() == 0);
  CHECK(normalizeModelURL(String(("https://x.com/" + std::string(250, 'a')).c_str())).length() == 0);
  long n = 0;
  CHECK(parseUInt("42", n) && n == 42);
  CHECK(!parseUInt("", n)); CHECK(!parseUInt("4x", n)); CHECK(!parseUInt("-1", n)); CHECK(!parseUInt("1234567", n));
  CHECK(urlDecode(urlEncode("https://a.b/c d&e=f/?x").c_str(), urlEncode("https://a.b/c d&e=f/?x").length()).s == "https://a.b/c d&e=f/?x");
  char esc[32]; jsonEscape("a\"b\\c", esc, sizeof esc); CHECK(std::string(esc) == "a\\\"b\\\\c");
  char tiny[4]; jsonEscape("abcdefgh", tiny, sizeof tiny); CHECK(strlen(tiny) <= 3);
  uint8_t d1[] = {'a'}; CHECK(fnv1a(d1, 1) == 0xe40c292cu);

  // ---------- settings ----------
  AmelTMDefaults def; def.url = "https://t.com/models/CODE/"; def.mode = 1; def.minConf = 60; def.autoSec = 0;
  {
    AmelTMSettings s; s.begin(def);
    CHECK(s.url().s == def.url.s && s.mode() == 1 && s.minConf() == 60 && s.autoSec() == 0);
    String err;
    CHECK(s.apply("url=https%3A%2F%2Ft.com%2Fmodels%2FWEB&mode=2&minc=75&auto=5", &err));
    CHECK(s.url().s == "https://t.com/models/WEB/" && s.mode() == 2 && s.minConf() == 75 && s.autoSec() == 5);
    // atomic: bad auto must leave EVERYTHING unchanged
    CHECK(!s.apply("url=https%3A%2F%2Ft.com%2Fmodels%2FOTHER&mode=0&auto=1", &err));
    CHECK(s.url().s == "https://t.com/models/WEB/" && s.mode() == 2 && s.autoSec() == 5 && err.length() > 0);
    CHECK(!s.apply("mode=3", &err)); CHECK(!s.apply("minc=101", &err)); CHECK(!s.apply("auto=3601", &err)); CHECK(!s.apply("url=notaurl", &err));
    CHECK(s.apply("auto=0")); CHECK(s.autoSec() == 0);
    CHECK(s.apply("auto=2")); CHECK(s.autoSec() == 2);
  }
  {   // reboot with SAME sketch defaults -> overrides persist
    AmelTMSettings s; s.begin(def);
    CHECK(s.url().s == "https://t.com/models/WEB/" && s.mode() == 2 && s.minConf() == 75 && s.autoSec() == 2);
    CHECK(s.apply("url=")); CHECK(s.url().s == def.url.s);          // empty url = back to sketch URL
    CHECK(s.mode() == 2);                                          // other overrides untouched
    CHECK(s.apply("reset=1")); CHECK(s.mode() == 1 && s.minConf() == 60 && s.autoSec() == 0);
    CHECK(s.apply("url=https%3A%2F%2Ft.com%2Fmodels%2FWEB2")); CHECK(s.apply("mode=0"));
  }
  {   // user edits the sketch default -> sketch wins, old overrides cleared
    AmelTMDefaults d2 = def; d2.url = "https://t.com/models/NEWCODE/";
    AmelTMSettings s; s.begin(d2);
    CHECK(s.url().s == d2.url.s && s.mode() == 1);
  }
  {   // corrupted values in flash are ignored
    NVS["mode"] = "9"; NVS["minc"] = "200"; NVS["auto"] = "1";
    AmelTMDefaults d2 = def; d2.url = "https://t.com/models/NEWCODE/";
    AmelTMSettings s; s.begin(d2);
    CHECK(s.mode() == 1 && s.minConf() == 60 && s.autoSec() == 0);
  }
  std::cout << (fails ? "SOME TESTS FAILED\n" : "ALL TESTS PASSED\n");
  return fails;
}
