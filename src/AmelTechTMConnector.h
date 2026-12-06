/*
  AmelTech Teachable Machine Connector  v1.1
  AI Thinker ESP32-CAM  <->  Google Teachable Machine (image models)

  Author : Amel Shaju (AmelTech Lab's)
  YouTube: https://youtube.com/@ameltechlabs
  License: MIT

  Files:
    AmelTMConfig.h     all settings and their defaults
    AmelTMCamera.*     camera power / warm-up / fresh frames / idle sleep
    AmelTMSettings.*   model URL + scan settings saved in flash
    AmelTMUtil.h       small pure helpers
    AmelTechTMConnector.cpp  WiFi, OTA, results, history
    AmelTMWeb.cpp      HTTP server + endpoints
    AmelTMSerial.cpp   Serial Monitor commands
    AmelTechTMWebUI.h  the web app (generated from extras/web)
*/
#ifndef AMELTECH_TM_CONNECTOR_H
#define AMELTECH_TM_CONNECTOR_H

#include <Arduino.h>
#include <WiFi.h>
#include "esp_http_server.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "AmelTMConfig.h"
#include "AmelTMCamera.h"
#include "AmelTMSettings.h"

// Called from loop() (never from the web-server task) when a result arrives.
typedef void (*AmelTMResultCallback)(const String &label, float confidencePercent);

class AmelTechTMConnector {
public:
  AmelTMConfig config;

  // --- setup (call before begin) ---
  void setModelURL(const String &url);          // default model; the website/Serial can replace it later
  void setStaticIP(IPAddress ip, IPAddress gateway, IPAddress subnet, IPAddress dns = IPAddress(8, 8, 8, 8));
  void onResult(AmelTMResultCallback cb) { _cb = cb; }

  bool begin(const char *ssid, const char *password);
  void loop();                                   // call this in your loop()

  // --- runtime ---
  void requestImage();                           // same as typing "image" in the Serial Monitor
  void setAccuracyMode(AmelTMMode m);            // saved in flash, same as the website setting
  void setMinConfidence(uint8_t percent);
  void setAutoScan(uint16_t seconds);            // 0 = off, otherwise 2..3600

  // --- information ---
  String localURL();                             // e.g. http://192.168.1.50
  String modelURL();
  String lastLabel();
  float  lastConfidence() { return _lastConf; }
  bool   lastUncertain() { return _lastUncertain; }
  bool   isConnected() { return WiFi.status() == WL_CONNECTED; }

private:
  struct HistEntry { char label[32]; float conf; uint32_t sec; bool unc; };

  // ---- modules ----
  AmelTMCamera   _cam;
  AmelTMSettings _set;

  // ---- state ----
  String _ssid, _pass, _codeURL, _lastLabel, _line, _authToken;
  float  _lastConf = 0;
  bool   _lastUncertain = false;
  httpd_handle_t _server = nullptr;
  SemaphoreHandle_t _lock = nullptr;
  AmelTMResultCallback _cb = nullptr;

  volatile uint32_t _pendingMs = 0;        // set by "image", consumed by the web app
  volatile uint32_t _lastPollMs = 0;       // last time a browser talked to us
  volatile uint32_t _lastRunMs = 0;        // for auto-scan
  volatile bool     _resultPending = false;
  char _resultBuf[640] = {0};

  HistEntry _hist[10];
  uint8_t   _histCount = 0, _histHead = 0;

  bool _wasConnected = false, _mdnsStarted = false, _otaStarted = false, _staticIP = false;
  uint32_t _lastWifiCheck = 0, _wifiDownSince = 0, _lastWifiRetry = 0;
  IPAddress _ip, _gw, _mask, _dns;

  // ---- core (AmelTechTMConnector.cpp) ----
  bool connectWiFi();
  void checkWiFi();
  void startMDNS();
  void printBanner();
  void processResult();
  void pushHistory(const char *label, float conf, bool unc);
  bool applySetting(const String &form);

  // ---- serial (AmelTMSerial.cpp) ----
  void handleSerial();
  void processCommand(String cmd);
  void printStatus();
  void printSettings();
  void printHistory();

  // ---- web (AmelTMWeb.cpp) ----
  bool startServer();
  void addRoute(const char *uri, httpd_method_t method, esp_err_t (*handler)(httpd_req_t *));
  static bool guard(httpd_req_t *r);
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
