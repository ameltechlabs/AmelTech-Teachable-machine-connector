#pragma once
#include <functional>
#include "Arduino.h"
enum wifi_power_t { WIFI_POWER_19_5dBm, WIFI_POWER_15dBm };
enum { WL_CONNECTED = 3, WL_DISCONNECTED = 6 };
enum { WIFI_OFF = 0, WIFI_STA = 1, WIFI_AP_STA = 3 };
enum wifi_scan_method_t { WIFI_ALL_CHANNEL_SCAN };
enum wifi_sort_method_t { WIFI_CONNECT_AP_BY_SIGNAL };
enum wifi_auth_mode_t { WIFI_AUTH_OPEN = 0, WIFI_AUTH_WPA2_PSK = 3 };
enum WiFiEvent_t { ARDUINO_EVENT_WIFI_STA_GOT_IP, ARDUINO_EVENT_WIFI_STA_LOST_IP, ARDUINO_EVENT_WIFI_STA_DISCONNECTED, ARDUINO_EVENT_MAX };
struct WiFiEventInfo_t { struct { uint8_t reason; } wifi_sta_disconnected; };
struct IPAddress {
  uint32_t v = 0;
  IPAddress() {}
  IPAddress(int a, int b, int c, int d) { v = a | (b << 8) | (c << 16) | ((uint32_t)d << 24); }
  operator uint32_t() const { return v; }
  String toString() const { return String("1.2.3.4"); }
};
struct WiFiUDP { int beginPacket(IPAddress, uint16_t); size_t write(uint8_t); int endPacket(); };
struct WiFiStub {
  void persistent(bool); void setHostname(const char *); void mode(int); void setAutoReconnect(bool); void setSleep(bool);
  void config(IPAddress, IPAddress, IPAddress, IPAddress);
  void begin(const char *, const char *); void begin(const char *, const char *, int32_t, const uint8_t *, bool);
  void setTxPower(wifi_power_t); void setScanMethod(wifi_scan_method_t); void setSortMethod(wifi_sort_method_t);
  int status(); IPAddress localIP(); IPAddress gatewayIP(); IPAddress softAPIP(); int RSSI(); int RSSI(int);
  bool disconnect(bool = false, bool = false);
  String SSID(); String SSID(int); uint8_t *BSSID(); uint8_t *BSSID(int); int32_t channel(); int32_t channel(int);
  int16_t scanNetworks(bool = false, bool = false); int16_t scanComplete(); void scanDelete(); wifi_auth_mode_t encryptionType(int);
  void onEvent(std::function<void(WiFiEvent_t, WiFiEventInfo_t)>);
  bool softAP(const char *, const char *, int, int, int); bool softAPdisconnect(bool); int softAPgetStationNum(); String macAddress();
};
extern WiFiStub WiFi;
