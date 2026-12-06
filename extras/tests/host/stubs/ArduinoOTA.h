#pragma once
#include <functional>
#include "Arduino.h"
typedef int ota_error_t;
struct OTAStub { void setHostname(const char*); void setPassword(const char*); void onStart(std::function<void()>); void onEnd(std::function<void()>); void onError(std::function<void(ota_error_t)>); void begin(); void handle(); };
extern OTAStub ArduinoOTA;
