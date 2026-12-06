/*
  AmelTech Teachable Machine Connector - runtime settings
  Defaults come from the sketch (AmelTMConfig). The website or the Serial Monitor can override
  them; overrides are saved in flash. If you change a default in the sketch and upload again,
  the sketch wins and the old overrides are cleared.
*/
#ifndef AMELTM_SETTINGS_H
#define AMELTM_SETTINGS_H

#include <Arduino.h>
#include <Preferences.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

struct AmelTMDefaults {
  String   url;
  uint8_t  mode = 1;
  uint8_t  minConf = 60;
  uint16_t autoSec = 0;
};

class AmelTMSettings {
public:
  void begin(const AmelTMDefaults &d);

  String   url();
  uint8_t  mode();
  uint8_t  minConf();
  uint16_t autoSec();

  // body is x-www-form-urlencoded: url=..&mode=0..2&minc=0..100&auto=0|2..3600  or  reset=1
  // Nothing is changed if any field is invalid (the reason is written to *err).
  bool apply(const char *body, String *err = nullptr);
  void reset();

private:
  Preferences _p;
  SemaphoreHandle_t _lock = nullptr;
  AmelTMDefaults _def;
  String   _url;
  uint8_t  _mode = 1, _minc = 60;
  uint16_t _auto = 0;
};

#endif
