/*
  AmelTech Teachable Machine Connector - camera module
  Owns the OV2640: power-up, warm-up, fresh-frame capture, idle power-down.
  A mutex guarantees that two tasks never use the frame buffer at the same time.
*/
#ifndef AMELTM_CAMERA_H
#define AMELTM_CAMERA_H

#include "AmelTMConfig.h"
#include "esp_camera.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

class AmelTMCamera {
public:
  void attach(const AmelTMConfig *cfg) { _cfg = cfg; }

  bool begin();                 // power up + warm up (boot)
  bool wake();                  // power up if it was sleeping (no-op otherwise)
  void sleepIfIdle();           // power down after config.cameraSleepSec of inactivity (call from loop())
  bool awake() const { return _ready; }

  // grab() returns a FRESH frame and keeps the camera locked until release(fb) is called.
  // Returns nullptr (lock already released) if no frame could be taken.
  camera_fb_t *grab();
  void release(camera_fb_t *fb);

private:
  bool initHW(int warmupFrames);

  const AmelTMConfig *_cfg = nullptr;
  SemaphoreHandle_t _lock = nullptr;
  volatile bool _ready = false;
  volatile uint32_t _lastUse = 0;
  uint8_t _fails = 0;
};

#endif
