#include "AmelTMSettings.h"
#include "AmelTMConfig.h"
#include "AmelTMUtil.h"

#define NS "ameltech_tm"

void AmelTMSettings::begin(const AmelTMDefaults &d) {
  if (!_lock) _lock = xSemaphoreCreateMutex();
  xSemaphoreTake(_lock, portMAX_DELAY);
  _def = d;
  _p.begin(NS, false);
  _p.remove("code");   // key used by v1.0

  // A signature of the sketch defaults. If it changed, the sketch was edited: drop old overrides.
  String sig = d.url + "|" + String(d.mode) + "|" + String(d.minConf) + "|" + String(d.autoSec);
  if (_p.getString("sig", "") != sig) {
    _p.remove("url");
    _p.remove("mode");
    _p.remove("minc");
    _p.remove("auto");
    _p.putString("sig", sig);
  }

  String u = _p.getString("url", "");
  uint8_t m = _p.getUChar("mode", 255);
  uint8_t c = _p.getUChar("minc", 255);
  uint16_t a = _p.getUShort("auto", 0xFFFF);
  _url = u.length() ? u : d.url;
  _mode = (m <= 2) ? m : d.mode;
  _minc = (c <= 100) ? c : d.minConf;
  _auto = (a == 0 || (a >= 2 && a <= 3600)) ? a : d.autoSec;
  xSemaphoreGive(_lock);
}

String AmelTMSettings::url() {
  xSemaphoreTake(_lock, portMAX_DELAY);
  String v = _url;
  xSemaphoreGive(_lock);
  return v;
}
uint8_t AmelTMSettings::mode() { return _mode; }
uint8_t AmelTMSettings::minConf() { return _minc; }
uint16_t AmelTMSettings::autoSec() { return _auto; }

void AmelTMSettings::reset() {
  xSemaphoreTake(_lock, portMAX_DELAY);
  _p.remove("url");
  _p.remove("mode");
  _p.remove("minc");
  _p.remove("auto");
  _url = _def.url;
  _mode = _def.mode;
  _minc = _def.minConf;
  _auto = _def.autoSec;
  xSemaphoreGive(_lock);
}

bool AmelTMSettings::apply(const char *body, String *err) {
  String v;
  if (amtm::formGet(body, "reset", v) && v == "1") {
    reset();
    return true;
  }

  // ---- 1) validate everything first ----
  bool hasUrl = amtm::formGet(body, "url", v);
  bool urlReset = false;
  String newUrl;
  if (hasUrl) {
    v.trim();
    if (v.length() == 0 || v.equalsIgnoreCase("reset")) {
      urlReset = true;
    } else {
      newUrl = amtm::normalizeModelURL(v);
      if (newUrl.length() == 0) {
        if (err) *err = "Invalid URL. Use https://teachablemachine.withgoogle.com/models/XXXX/";
        return false;
      }
    }
  }

  long n = 0;
  bool hasMode = amtm::formGet(body, "mode", v);
  long newMode = 0;
  if (hasMode) {
    if (!amtm::parseUInt(v, n) || n > 2) { if (err) *err = "mode must be 0 (fast), 1 (balanced) or 2 (accurate)"; return false; }
    newMode = n;
  }
  bool hasMinc = amtm::formGet(body, "minc", v);
  long newMinc = 0;
  if (hasMinc) {
    if (!amtm::parseUInt(v, n) || n > 100) { if (err) *err = "min confidence must be 0..100"; return false; }
    newMinc = n;
  }
  bool hasAuto = amtm::formGet(body, "auto", v);
  long newAuto = 0;
  if (hasAuto) {
    if (!amtm::parseUInt(v, n) || (n != 0 && (n < 2 || n > 3600))) { if (err) *err = "auto-scan must be 0 (off) or 2..3600 seconds"; return false; }
    newAuto = n;
  }

  // ---- 2) apply + save ----
  xSemaphoreTake(_lock, portMAX_DELAY);
  if (hasUrl) {
    if (urlReset) { _p.remove("url"); _url = _def.url; }
    else { _p.putString("url", newUrl); _url = newUrl; }
  }
  if (hasMode) { _mode = (uint8_t)newMode; _p.putUChar("mode", _mode); }
  if (hasMinc) { _minc = (uint8_t)newMinc; _p.putUChar("minc", _minc); }
  if (hasAuto) { _auto = (uint16_t)newAuto; _p.putUShort("auto", _auto); }
  xSemaphoreGive(_lock);
  return true;
}
