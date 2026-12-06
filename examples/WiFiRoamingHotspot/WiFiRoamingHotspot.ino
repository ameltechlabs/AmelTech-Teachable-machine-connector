/*
  AmelTech Teachable Machine Connector - Reliable WiFi example

  * Two known networks (home + workshop): the STRONGEST one that is in range is used.
  * Fast reconnect: the camera remembers its access point and re-joins it in well under a second.
  * Mesh / repeater friendly: hops to a stronger access point of the same network.
  * Setup hotspot: if no known network works for 2 minutes, the camera opens its own WiFi
    ("AmelTech-CAM-XXXX"). Join it with your phone, open http://192.168.4.1, open the
    WiFi panel (gear icon) and add a new network. No re-flashing needed.
  * Networks added on the website are saved in flash (up to 4) and survive reboots.

  Serial Monitor: type  wifi  for details,  wifi scan  to list networks.
*/
#include <AmelTechTMConnector.h>

const char *TM_MODEL_URL = "https://teachablemachine.withgoogle.com/models/XXXXXXXXX/";

AmelTechTMConnector tm;

void setup() {
  Serial.begin(115200);
  delay(300);

  tm.addWiFi("HomeWiFi", "home-password");
  tm.addWiFi("WorkshopWiFi", "workshop-password");   // up to 4 networks in the sketch

  tm.config.apFallbackSec = 120;                     // 0 = no hotspot. Otherwise open it after 2 min offline
  tm.config.apPassword = "setup-1234";               // 8..63 characters (change it!)

  tm.config.wifiKeepAliveSec = 20;                   // tiny packet to the router keeps the link alive
  tm.config.wifiRoaming = true;                      // hop to a stronger access point of the same network
  tm.config.wifiRoamRSSI = -75;                      // ...when the signal is weaker than this (dBm)
  tm.config.wifiLowLatency = true;                   // radio awake while the web app is open, sleeps when idle
  tm.config.wifiRestartAfterSec = 600;               // last resort: reboot after 10 min offline (0 = never)

  // The FASTEST possible connect is a fixed IP (no DHCP wait):
  // tm.setStaticIP(IPAddress(192,168,1,60), IPAddress(192,168,1,1), IPAddress(255,255,255,0));

  tm.setModelURL(TM_MODEL_URL);
  tm.begin();                                        // networks come from addWiFi() and from the website
}

void loop() {
  tm.loop();
}
