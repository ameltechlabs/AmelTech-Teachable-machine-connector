/*
  AmelTech Teachable Machine Connector - configuration
  Every field has a safe default. Change fields BEFORE tm.begin().
*/
#ifndef AMELTM_CONFIG_H
#define AMELTM_CONFIG_H

#include <Arduino.h>
#include <WiFi.h>
#include "esp_camera.h"

#define AMELTECH_TM_VERSION "1.2.0"
#define AMELTM_TAG "[AmelTech TM] "

// How many photos are averaged per scan.
//  FAST     : 1 photo
//  BALANCED : 1..3 photos, stops early as soon as the averaged confidence reaches 90 %
//  ACCURATE : 1..5 photos, stops early as soon as the averaged confidence reaches 95 %
enum AmelTMMode : uint8_t { AMELTM_FAST = 0, AMELTM_BALANCED = 1, AMELTM_ACCURATE = 2 };

struct AmelTMConfig {
  // ---------- camera ----------
  framesize_t frameSize       = FRAMESIZE_VGA;   // 640x480: close to a laptop webcam, 2x the model input
  int         jpegQuality     = 12;              // 10 (best) .. 63 (smallest)
  int         xclkMHz         = 20;              // camera clock: 20 = fast frames (the camera sleeps when idle), 10 = cooler
  bool        flashOnCapture  = false;           // white LED (GPIO4) only while the photo is taken
  bool        hMirror         = false;
  bool        vFlip           = false;
  int8_t      brightness      = 0;               // -2 .. 2
  int8_t      contrast        = 0;               // -2 .. 2
  int8_t      saturation      = 0;               // -2 .. 2
  int8_t      aeLevel         = 0;               // -2 .. 2  (auto-exposure target)
  uint32_t    minCaptureGapMs = 100;             // protects the camera from rapid-fire requests
  uint16_t    cameraSleepSec  = 60;              // camera powers down after this much idle time (0 = never)
  uint8_t     coldStartFrames = 5;               // frames thrown away after power-up so exposure can settle

  // ---------- classification defaults (the website / Serial Monitor can override them) ----------
  AmelTMMode  accuracyMode    = AMELTM_BALANCED;
  uint8_t     minConfidence   = 60;              // below this % the answer is reported as "uncertain"
  uint16_t    autoScanSec     = 0;               // 0 = off, otherwise scan every N seconds (2..3600)

  // ---------- WiFi continuity ----------
  uint16_t     wifiKeepAliveSec    = 20;         // tiny packet to the router keeps the link alive (0 = off)
  bool         wifiRoaming         = true;       // hop to a stronger access point of the same network
  int8_t       wifiRoamRSSI        = -75;        // roaming is considered below this signal (dBm)
  bool         wifiAdaptiveTx      = true;       // raise TX power automatically when the signal is weak
  bool         wifiLowLatency      = true;       // radio stays awake while the web app is in use, sleeps when idle
  uint16_t     wifiRestartAfterSec = 600;        // reboot as a last resort if offline this long (0 = never)
  uint16_t     apFallbackSec       = 0;          // 0 = off. Otherwise start a setup hotspot after N s offline
  const char  *apSSID              = "";         // "" = AmelTech-CAM-XXXX
  const char  *apPassword          = "";         // 8..63 characters, required for the hotspot

  // ---------- network ----------
  uint8_t      cpuMHz         = 160;             // 80 / 160 / 240
  wifi_power_t txPower        = WIFI_POWER_15dBm;
  uint16_t     httpPort       = 80;
  const char  *hostname       = "ameltech-cam";  // also http://ameltech-cam.local
  const char  *webUser        = "admin";         // used only if webPassword is not empty
  const char  *webPassword    = "";              // "" = open web app, otherwise HTTP Basic login (max 64 chars)
  bool         enableOTA      = false;           // wireless sketch upload from Arduino IDE
  const char  *otaPassword    = "";

  // ---------- power ----------
  bool        disableBrownout = false;           // only if your board resets because of weak power
};

#endif
