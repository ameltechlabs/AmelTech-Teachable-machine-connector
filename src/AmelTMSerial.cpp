#include "AmelTechTMConnector.h"
#include "AmelTMUtil.h"

static const char *modeName(uint8_t m) {
  static const char *N[] = {"fast", "balanced", "accurate"};
  return N[m <= 2 ? m : 1];
}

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
    Serial.printf(AMELTM_TAG "Web app: %s\n", localURL().c_str());

  } else if (low == "url") {
    String m = modelURL();
    Serial.printf(AMELTM_TAG "Model URL: %s\n", m.length() ? m.c_str() : "(not set)");
  } else if (low.startsWith("url ")) {
    String arg = cmd.substring(4);
    if (applySetting("url=" + amtm::urlEncode(arg))) {                  // spaces/specials in the link are rejected by validation
      String m = modelURL();
      Serial.printf(AMELTM_TAG "Model URL: %s\n", m.length() ? m.c_str() : "(sketch default: none)");
    }

  } else if (low.startsWith("mode ")) {
    String a = low.substring(5);
    a.trim();
    int m = -1;
    if (a == "fast" || a == "0") m = 0;
    else if (a == "balanced" || a == "1") m = 1;
    else if (a == "accurate" || a == "2") m = 2;
    if (m < 0) Serial.println(AMELTM_TAG "Use: mode fast | balanced | accurate");
    else if (applySetting("mode=" + String(m))) Serial.printf(AMELTM_TAG "Accuracy mode: %s\n", modeName(m));

  } else if (low.startsWith("conf ")) {
    String a = low.substring(5);
    a.trim();
    if (applySetting("minc=" + amtm::urlEncode(a))) Serial.printf(AMELTM_TAG "Uncertain below: %u%%\n", (unsigned)_set.minConf());

  } else if (low.startsWith("auto ")) {
    String a = low.substring(5);
    a.trim();
    if (a == "off") a = "0";
    if (applySetting("auto=" + amtm::urlEncode(a))) {
      if (_set.autoSec()) Serial.printf(AMELTM_TAG "Auto-scan every %u s (needs the web app open)\n", (unsigned)_set.autoSec());
      else Serial.println(AMELTM_TAG "Auto-scan off");
    }

  } else if (low == "reset") {
    applySetting("reset=1");
    Serial.println(AMELTM_TAG "All settings are back to the sketch defaults.");
    printSettings();

  } else if (low == "config" || low == "settings") {
    printSettings();
  } else if (low == "history") {
    printHistory();
  } else if (low == "status") {
    printStatus();

  } else if (low == "wifi" || low.startsWith("wifi ")) {
    processWifiCommand(cmd);

  } else if (low == "reboot" || low == "restart") {
    Serial.println(AMELTM_TAG "Restarting...");
    delay(200);
    ESP.restart();

  } else if (low == "help" || low == "?") {
    Serial.println(F(AMELTM_TAG "Commands:"));
    Serial.println(F("  image             take photo(s) and classify (result here + on the website)"));
    Serial.println(F("  ip                show the web app address"));
    Serial.println(F("  url [<link>]      show / set the Teachable Machine URL ('url reset' = sketch default)"));
    Serial.println(F("  mode <m>          fast | balanced | accurate  (how many photos are averaged)"));
    Serial.println(F("  conf <0-100>      answers below this % are reported as UNCERTAIN"));
    Serial.println(F("  auto <sec|off>    scan automatically every N seconds (2..3600)"));
    Serial.println(F("  history           last 10 results"));
    Serial.println(F("  config            show all settings"));
    Serial.println(F("  status            WiFi / camera / memory / uptime"));
    Serial.println(F("  wifi              WiFi details: signal, drops, reasons, known networks"));
    Serial.println(F("  wifi scan         list nearby networks"));
    Serial.println(F("  wifi add <name>|<password>   save a network (strongest known one is used)"));
    Serial.println(F("  wifi forget <name> | wifi forgetall | wifi reconnect"));
    Serial.println(F("  reset             back to the sketch defaults"));
    Serial.println(F("  reboot            restart the ESP32-CAM"));

  } else if (cmd.length()) {
    Serial.println(AMELTM_TAG "Unknown command. Type 'help'.");
  }
}

void AmelTechTMConnector::printSettings() {
  String m = modelURL();
  Serial.printf(AMELTM_TAG "Model URL     : %s\n", m.length() ? m.c_str() : "(not set)");
  Serial.printf(AMELTM_TAG "Accuracy mode : %s\n", modeName(_set.mode()));
  Serial.printf(AMELTM_TAG "Uncertain <   : %u%%\n", (unsigned)_set.minConf());
  if (_set.autoSec()) Serial.printf(AMELTM_TAG "Auto-scan      : every %u s\n", (unsigned)_set.autoSec());
  else Serial.println(AMELTM_TAG "Auto-scan      : off");
  Serial.printf(AMELTM_TAG "Camera sleep  : %s\n", config.cameraSleepSec ? (String(config.cameraSleepSec) + " s idle").c_str() : "never");
  Serial.printf(AMELTM_TAG "Login / OTA   : %s / %s\n", _authToken.length() ? "on" : "off", _otaStarted ? "on" : "off");
}

void AmelTechTMConnector::printStatus() {
  _wifi.printStatus();
  Serial.printf(AMELTM_TAG "Camera %s | Free heap %lu B | PSRAM %lu B | CPU %u MHz | Uptime %lu s\n",
                _cam.awake() ? "awake" : "asleep", (unsigned long)ESP.getFreeHeap(),
                (unsigned long)ESP.getFreePsram(), (unsigned)getCpuFrequencyMhz(), (unsigned long)(millis() / 1000));
  printSettings();
}

void AmelTechTMConnector::printHistory() {
  if (_histCount == 0) {
    Serial.println(AMELTM_TAG "No results yet. Type 'image'.");
    return;
  }
  Serial.println(AMELTM_TAG "Recent results (newest first):");
  for (uint8_t i = 0; i < _histCount; i++) {
    const HistEntry &e = _hist[(_histHead + 10 - 1 - i) % 10];
    Serial.printf("  %2u. %-24s %5.1f%%%s   (at %lu s uptime)\n", (unsigned)(i + 1), e.label, e.conf,
                  e.unc ? "  uncertain" : "", (unsigned long)e.sec);
  }
}

// wifi | wifi scan | wifi add <ssid>|<password> | wifi forget <ssid> | wifi forgetall | wifi reconnect
void AmelTechTMConnector::processWifiCommand(const String &cmd) {
  String rest = cmd.length() > 4 ? cmd.substring(4) : String("");
  rest.trim();
  String low = rest;
  low.toLowerCase();

  if (rest.length() == 0) {
    _wifi.printStatus();
  } else if (low == "scan") {
    Serial.println(AMELTM_TAG "Scanning...");
    _wifi.requestScan(true);
  } else if (low == "reconnect") {
    _wifi.reconnectNow();
  } else if (low == "forgetall") {
    _wifi.forgetAll();
  } else if (low.startsWith("forget ")) {
    String name = rest.substring(7);
    name.trim();
    if (!_wifi.forget(name)) Serial.println(AMELTM_TAG "That network is not saved.");
  } else if (low.startsWith("add ")) {
    String arg = rest.substring(4);
    int bar = arg.indexOf('|');
    String ssid = bar >= 0 ? arg.substring(0, bar) : arg;
    String pass = bar >= 0 ? arg.substring(bar + 1) : String("");
    String err;
    if (!_wifi.addSaved(ssid, pass, &err)) Serial.printf(AMELTM_TAG "Not saved: %s\n", err.c_str());
  } else {
    Serial.println(AMELTM_TAG "Use: wifi | wifi scan | wifi add <name>|<password> | wifi forget <name> | wifi forgetall | wifi reconnect");
  }
}
