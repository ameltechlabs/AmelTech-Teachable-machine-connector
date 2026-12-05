/*
  AmelTech Teachable Machine Connector
  AI Thinker ESP32-CAM  <->  Google Teachable Machine (image models)

  Author : Amel Shaju (AmelTech Lab's)
  YouTube: https://youtube.com/@ameltechlabs
  License: MIT
*/
#ifndef AMELTECH_TM_CONNECTOR_H
#define AMELTECH_TM_CONNECTOR_H

#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include "esp_camera.h"
#include "esp_http_server.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define AMELTECH_TM_VERSION "1.0.0"

// Called from loop() (never from the web-server task) when a result arrives.
typedef void (*AmelTMResultCallback)(const String &label, float confidencePercent);

// Every field has a safe, cool-running default. Change them BEFORE tm.begin().
struct AmelTMConfig {
  framesize_t  frameSize       = FRAMESIZE_VGA;      // 640x480: sharp enough for the 224x224 model input
  int          jpegQuality     = 12;                 // 10 (best) .. 63 (smallest)
  int          xclkMHz         = 10;                 // camera clock: 10 = cooler, 20 = faster frames
  bool         flashOnCapture  = false;              // white LED (GPIO4) during capture only
  bool         hMirror         = false;
  bool         vFlip           = false;
  uint8_t      cpuMHz          = 160;                // 80 / 160 / 240. 160 is the cool + fast sweet spot
  wifi_power_t txPower         = WIFI_POWER_15dBm;   // lower TX power = less heat, plenty for a room
  uint16_t     httpPort        = 80;
  const char  *hostname        = "ameltech-cam";     // also http://ameltech-cam.local
  uint32_t     minCaptureGapMs = 250;                // protects the camera from rapid-fire requests
  bool         disableBrownout = false;              // only if your board resets on weak power
};

class AmelTechTMConnector {
public:
  AmelTMConfig config;

  AmelTechTMConnector() {}

  // Default Teachable Machine model URL (can be replaced later from the website / Serial Monitor).
  void setModelURL(const String &url);
  // Optional fixed IP address (call before begin()).
  void setStaticIP(IPAddress ip, IPAddress gateway, IPAddress subnet, IPAddress dns = IPAddress(8, 8, 8, 8));
  void onResult(AmelTMResultCallback cb) { _cb = cb; }

  bool begin(const char *ssid, const char *password);
  void loop();                       // call this in your loop()

  void requestImage();               // same as typing "image" in the Serial Monitor

  String localURL();                 // e.g. http://192.168.1.50
  String modelURL();
  String lastLabel();
  float  lastConfidence();
  bool   isConnected() { return WiFi.status() == WL_CONNECTED; }

private:
  // ---- state ----
  String _ssid, _pass, _codeURL, _modelURL, _lastLabel, _line;
  float  _lastConf = 0;
  Preferences _prefs;
  httpd_handle_t _server = nullptr;
  SemaphoreHandle_t _lock = nullptr;
  AmelTMResultCallback _cb = nullptr;

  volatile uint32_t _pendingMs = 0;       // set by "image" command, consumed by the web app
  volatile uint32_t _lastPollMs = 0;      // last time a browser talked to us
  volatile uint32_t _lastCaptureMs = 0;
  volatile bool     _resultPending = false;
  char     _resultBuf[640] = {0};

  bool     _camReady = false;
  uint8_t  _camFails = 0;
  bool     _wasConnected = false, _mdnsStarted = false, _staticIP = false;
  uint32_t _lastWifiCheck = 0, _wifiDownSince = 0, _lastWifiRetry = 0;
  IPAddress _ip, _gw, _mask, _dns;

  // ---- setup ----
  bool initCamera();
  bool connectWiFi();
  bool startServer();
  void startMDNS();
  void loadModelURL();
  void printBanner();

  // ---- runtime ----
  camera_fb_t *grabFrame();
  void handleSerial();
  void processCommand(String cmd);
  void processResult();
  void checkWiFi();
  bool applyModelURL(const String &raw);
  static String normalizeURL(String url);
  void addRoute(const char *uri, httpd_method_t method, esp_err_t (*handler)(httpd_req_t *));

  // ---- HTTP handlers ----
  static esp_err_t sendAsset(httpd_req_t *r, const char *type, const uint8_t *data, size_t len);
  static esp_err_t hIndex(httpd_req_t *r);
  static esp_err_t hStyle(httpd_req_t *r);
  static esp_err_t hScript(httpd_req_t *r);
  static esp_err_t hCapture(httpd_req_t *r);
  static esp_err_t hState(httpd_req_t *r);
  static esp_err_t hConfig(httpd_req_t *r);
  static esp_err_t hResult(httpd_req_t *r);
};

#endif
