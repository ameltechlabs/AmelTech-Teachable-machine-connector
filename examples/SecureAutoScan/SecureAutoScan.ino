/*
  AmelTech Teachable Machine Connector - Secure + auto-scan + wireless upload

  * The web app asks for a login (user: admin).
  * Scans automatically every 10 seconds while the web app is open (no typing needed).
  * Wireless sketch upload (OTA): after the first USB upload, choose
    Tools > Port > "ameltech-cam at <IP>" in the Arduino IDE and upload without any cable.

  Auto-scan, accuracy and the URL can still be changed live from the website or Serial Monitor.
  Use auto-scan intervals of 5 s or more to keep the board cool.
*/
#include <AmelTechTMConnector.h>

const char *WIFI_SSID = "YOUR_WIFI_NAME";
const char *WIFI_PASS = "YOUR_WIFI_PASSWORD";
const char *TM_MODEL_URL = "https://teachablemachine.withgoogle.com/models/XXXXXXXXX/";

const int RELAY_PIN = 13;   // example output pin (free on the AI Thinker board)

AmelTechTMConnector tm;

void onResult(const String &label, float confidence) {
  bool personSeen = !tm.lastUncertain() && label.equalsIgnoreCase("Person");
  digitalWrite(RELAY_PIN, personSeen ? HIGH : LOW);
}

void setup() {
  Serial.begin(115200);
  delay(300);
  pinMode(RELAY_PIN, OUTPUT);

  tm.config.webUser = "admin";
  tm.config.webPassword = "change-me-please";     // max 64 characters; "" = no login
  tm.config.enableOTA = true;
  tm.config.otaPassword = "change-me-too";
  tm.config.autoScanSec = 10;                     // 0 = off, 2..3600 seconds
  tm.config.accuracyMode = AMELTM_ACCURATE;

  tm.setModelURL(TM_MODEL_URL);
  tm.onResult(onResult);
  tm.begin(WIFI_SSID, WIFI_PASS);
}

void loop() {
  tm.loop();
}
