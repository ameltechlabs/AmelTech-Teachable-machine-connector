/*
  AmelTech Teachable Machine Connector - Custom settings + result callback

  Shows how to tune the camera / WiFi and how to act on a result,
  for example switching the on-board white LED (GPIO 4) when "Bottle" is seen.
*/
#include <AmelTechTMConnector.h>

const char *WIFI_SSID = "YOUR_WIFI_NAME";
const char *WIFI_PASS = "YOUR_WIFI_PASSWORD";
const char *TM_MODEL_URL = "https://teachablemachine.withgoogle.com/models/XXXXXXXXX/";

AmelTechTMConnector tm;

// Called from loop() each time the website sends a classification result.
void onResult(const String &label, float confidence) {
  Serial.printf("Sketch got: %s (%.1f%%)\n", label.c_str(), confidence);
  bool hit = label.equalsIgnoreCase("Bottle") && confidence > 80.0f;
  digitalWrite(4, hit ? HIGH : LOW);
}

void setup() {
  Serial.begin(115200);
  delay(300);

  // ---- optional tuning (all have good defaults) ----
  tm.config.frameSize = FRAMESIZE_VGA;     // FRAMESIZE_QVGA (cooler) ... FRAMESIZE_SVGA (sharper)
  tm.config.jpegQuality = 12;              // 10 = best quality, higher = smaller/faster
  tm.config.xclkMHz = 10;                  // 20 = faster camera, a little warmer
  tm.config.flashOnCapture = false;        // true = white LED lights during the photo only
  tm.config.vFlip = false;                 // flip if your image is upside down
  tm.config.hMirror = false;
  tm.config.cpuMHz = 160;                  // 80 = coolest, 240 = fastest
  tm.config.txPower = WIFI_POWER_15dBm;    // WIFI_POWER_19_5dBm for long range
  // tm.config.disableBrownout = true;     // only if the board resets because of weak power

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
