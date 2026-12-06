/*
  AmelTech Teachable Machine Connector - Custom settings + result callback

  Shows how to tune the camera, accuracy and WiFi, and how to act on a result,
  for example switching the on-board white LED (GPIO 4) when "Bottle" is seen.
*/
#include <AmelTechTMConnector.h>

const char *WIFI_SSID = "YOUR_WIFI_NAME";
const char *WIFI_PASS = "YOUR_WIFI_PASSWORD";
const char *TM_MODEL_URL = "https://teachablemachine.withgoogle.com/models/XXXXXXXXX/";

AmelTechTMConnector tm;

// Called from loop() each time a classification result arrives.
void onResult(const String &label, float confidence) {
  if (tm.lastUncertain()) {                      // below the "uncertain" threshold
    Serial.printf("Sketch: not sure (best guess %s, %.1f%%)\n", label.c_str(), confidence);
    digitalWrite(4, LOW);
    return;
  }
  Serial.printf("Sketch got: %s (%.1f%%)\n", label.c_str(), confidence);
  digitalWrite(4, label.equalsIgnoreCase("Bottle") ? HIGH : LOW);
}

void setup() {
  Serial.begin(115200);
  delay(300);

  // ---- classification (defaults; the website / Serial Monitor can still override them) ----
  tm.config.accuracyMode = AMELTM_BALANCED;  // AMELTM_FAST (1 photo) | BALANCED (1-3) | ACCURATE (1-5)
  tm.config.minConfidence = 60;              // answers below 60 % are reported as "uncertain"

  // ---- camera (all have good defaults) ----
  tm.config.frameSize = FRAMESIZE_VGA;       // FRAMESIZE_QVGA (cooler) ... FRAMESIZE_SVGA (sharper)
  tm.config.jpegQuality = 12;                // 10 = best quality, higher = smaller/faster
  tm.config.xclkMHz = 20;                    // 20 = fast frames (the camera sleeps when idle), 10 = a little cooler
  tm.config.cameraSleepSec = 60;             // camera powers down after 60 s idle (0 = never)
  tm.config.flashOnCapture = false;          // true = white LED lights during the photo only
  tm.config.brightness = 0;                  // -2 .. 2  (also contrast, saturation, aeLevel)
  tm.config.vFlip = false;                   // flip if your image is upside down
  tm.config.hMirror = false;

  // ---- power / WiFi ----
  tm.config.cpuMHz = 160;                    // 80 = coolest, 240 = fastest
  tm.config.txPower = WIFI_POWER_15dBm;      // WIFI_POWER_19_5dBm for long range (raised automatically for weak signals)
  tm.config.wifiLowLatency = true;           // radio awake while the web app is open, sleeps when idle
  // tm.config.disableBrownout = true;       // only if the board resets because of weak power

  // Optional fixed IP (otherwise DHCP picks one):
  // tm.setStaticIP(IPAddress(192,168,1,60), IPAddress(192,168,1,1), IPAddress(255,255,255,0));

  pinMode(4, OUTPUT);
  tm.setModelURL(TM_MODEL_URL);
  tm.onResult(onResult);
  tm.begin(WIFI_SSID, WIFI_PASS);
}

void loop() {
  tm.loop();
}
