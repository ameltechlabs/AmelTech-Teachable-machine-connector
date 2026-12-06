#pragma once
#include "Arduino.h"
struct Preferences { bool begin(const char *, bool); String getString(const char *, const String &); size_t putString(const char *, const String &); bool remove(const char *);
  uint8_t getUChar(const char *, uint8_t); size_t putUChar(const char *, uint8_t); uint16_t getUShort(const char *, uint16_t); size_t putUShort(const char *, uint16_t);
  size_t getBytes(const char *, void *, size_t); size_t putBytes(const char *, const void *, size_t); };
