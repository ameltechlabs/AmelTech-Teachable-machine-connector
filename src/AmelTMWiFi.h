/*
  AmelTech Teachable Machine Connector - WiFi manager

  An event-driven, NON-BLOCKING state machine that keeps the ESP32-CAM online:

    * fast connect   : remembers the access point (BSSID + channel) and joins it directly, no scan
    * many networks  : sketch networks + networks saved from the website, strongest one first
    * recovery       : immediate retry, then 2 / 4 / 8 / 16 / 30 s back-off, radio reset, optional reboot
    * smart handling : knows WHY a drop happened (wrong password, AP gone, weak signal...)
    * keep-alive     : a tiny packet to the router keeps the link in its tables
    * roaming        : hops to a stronger access point of the same network (mesh / repeaters)
    * adaptive TX    : more power only when the signal is weak
    * setup hotspot  : optional, so WiFi can be changed from a phone without re-flashing
*/
#ifndef AMELTM_WIFI_H
#define AMELTM_WIFI_H

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "AmelTMConfig.h"

#define AMELTM_MAX_SKETCH 4
#define AMELTM_MAX_SAVED  4
#define AMELTM_MAX_NETS   (AMELTM_MAX_SKETCH + AMELTM_MAX_SAVED)
#define AMELTM_SCAN_KEEP  12

struct AmelTMNet { char ssid[33]; char pass[64]; };
struct AmelTMScanItem { char ssid[33]; int8_t rssi; uint8_t ch; bool open; };

class AmelTMWiFi {
public:
  void attach(const AmelTMConfig *cfg) { _cfg = cfg; }
  void addNetwork(const char *ssid, const char *pass);                     // from the sketch (before begin)
  void setStaticIP(IPAddress ip, IPAddress gw, IPAddress mask, IPAddress dns);

  void begin();                         // starts connecting and returns at once
  void update();                        // call from loop(): drives everything
  bool waitConnected(uint32_t ms);      // boot helper (keeps calling update())

  bool connected() const { return _state == ST_CONNECTED; }
  bool apActive() const { return _apOn; }
  bool takeConnectedEdge();             // true once after every (re)connect
  bool takeLostEdge();                  // true once after every drop
  uint32_t lastConnectMs() const { return _lastConnectMs; }
  bool lastWasFast() const { return _lastFast; }
  void setLowPower(bool lowPower);      // modem sleep on/off (the connector switches it with activity)

  // ---- from the website / Serial Monitor (thread-safe) ----
  bool addSaved(const String &ssid, const String &pass, String *err);
  bool forget(const String &ssid);
  void forgetAll();
  void requestScan(bool printToSerial = false);
  void reconnectNow();
  int  knownCount();
  String statusJson();
  void printStatus();

  static const char *reasonText(uint8_t reason);

private:
  enum State : uint8_t { ST_IDLE, ST_SCAN_SELECT, ST_CONNECTING, ST_CONNECTED, ST_BACKOFF };
  enum Purpose : uint8_t { SC_NONE, SC_SELECT, SC_ROAM, SC_WEB };

  const AmelTMConfig *_cfg = nullptr;
  Preferences _p;
  SemaphoreHandle_t _lock = nullptr;
  WiFiUDP _udp;

  // networks
  AmelTMNet _sketch[AMELTM_MAX_SKETCH];
  uint8_t   _nSketch = 0;
  AmelTMNet _saved[AMELTM_MAX_SAVED];
  uint8_t   _nSaved = 0;
  bool _staticIP = false;
  IPAddress _ip, _gw, _mask, _dns;

  // fast-connect cache (also kept in flash)
  bool    _cValid = false;
  char    _cSsid[33] = {0};
  uint8_t _cBssid[6] = {0};
  uint8_t _cCh = 0;

  // state machine
  volatile State _state = ST_IDLE;
  uint32_t _attemptStart = 0, _deadline = 0, _nextAttempt = 0, _muteUntil = 0;
  uint32_t _connectedSince = 0, _downSince = 0;
  uint8_t  _fails = 0, _wrongPass = 0, _rr = 0;
  bool     _skipCache = false, _forceNow = false, _roaming = false, _fastTry = false;
  volatile bool _reconnectReq = false, _kick = false;   // set by other tasks, handled in update()

  // events (written by the WiFi task, read in update())
  volatile bool    _evGotIp = false, _evLostIp = false, _evDisc = false;
  volatile uint8_t _evReason = 0;
  volatile bool    _edgeConnected = false, _edgeLost = false;

  // statistics
  uint32_t _nConnect = 0, _nDrops = 0, _lastConnectMs = 0;
  uint8_t  _lastReason = 0;
  bool     _lastFast = false;

  // scanning
  Purpose  _scanPurpose = SC_NONE;
  uint32_t _scanStarted = 0;
  bool     _webScanReq = false, _printScan = false, _scanning = false;
  AmelTMScanItem _snap[AMELTM_SCAN_KEEP];
  uint8_t  _nSnap = 0;

  // housekeeping
  uint32_t _lastKeep = 0, _lastRoam = 0, _lastTxCheck = 0;
  bool     _lowPower = true, _txBoosted = false;
  wifi_power_t _curTx = WIFI_POWER_15dBm;

  // setup hotspot
  bool     _apOn = false, _apWarned = false;
  uint32_t _apStopAt = 0;
  char     _apName[34] = {0};

  void loadStore();
  void copyNets(AmelTMNet *out, int &n);
  int  findNet(const AmelTMNet *nets, int n, const char *ssid);
  void saveCache(const char *ssid, const uint8_t *bssid, uint8_t ch);
  void muteDisc(uint32_t now) { _muteUntil = now + 1000; }

  void startAttempt(uint32_t now);
  void beginTo(const AmelTMNet &net, uint8_t ch, const uint8_t *bssid, uint32_t now, uint32_t timeoutMs, bool fast);
  void failAttempt(uint32_t now, uint8_t reason);
  void onConnected(uint32_t now);
  void onLost(uint32_t now, uint8_t reason);
  void radioReset(uint32_t now);

  bool startScan(Purpose p, uint32_t now);
  int  pollScan(uint32_t now);                      // >=0 results ready, -1 running, -2 failed, -3 none
  void handleScanDone(int n, uint32_t now);
  void chooseFromScan(int n, uint32_t now);
  void considerRoam(int n, uint32_t now);
  void snapshotScan(int n);

  void housekeeping(uint32_t now);
  void startAP(uint32_t now);
  void stopAP();
  void applyTx(wifi_power_t p);
};

#endif
