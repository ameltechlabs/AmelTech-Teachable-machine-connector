/*
  AmelTech Teachable Machine Connector - Basic example
  Board: AI Thinker ESP32-CAM  (Tools > Board > ESP32 Arduino > AI Thinker ESP32-CAM)

  1) Fill in your WiFi name + password and your Teachable Machine model link.
  2) Upload, open Serial Monitor at 115200 baud.
  3) Open the http://IP shown in the Serial Monitor in a browser on the same WiFi.
  4) Tap "Capture & Analyze" on the website, or type  image  in the Serial Monitor.
*/
#include <AmelTechTMConnector.h>

const char *WIFI_SSID = "YOUR_WIFI_NAME";
const char *WIFI_PASS = "YOUR_WIFI_PASSWORD";

// Teachable Machine > Export Model > Upload my model > copy the Shareable link
const char *TM_MODEL_URL = "https://teachablemachine.withgoogle.com/models/XXXXXXXXX/";

AmelTechTMConnector tm;

void setup() {
  Serial.begin(115200);
  delay(300);
  tm.setModelURL(TM_MODEL_URL);
  tm.begin(WIFI_SSID, WIFI_PASS);
}

void loop() {
  tm.loop();   // Serial commands, WiFi watchdog, results
}
