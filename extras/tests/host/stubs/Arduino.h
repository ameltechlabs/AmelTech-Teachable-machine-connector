#pragma once
#include <string>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <cstdarg>
#define PROGMEM
#define HIGH 1
#define LOW 0
#define OUTPUT 1
struct __FlashStringHelper;
#define F(s) (reinterpret_cast<const __FlashStringHelper *>(s))
class String {
 public:
  std::string s;
  String() {}
  String(const char *c) : s(c ? c : "") {}
  String(int v) : s(std::to_string(v)) {}
  String(unsigned v) : s(std::to_string(v)) {}
  String(unsigned short v) : s(std::to_string(v)) {}
  String(long v) : s(std::to_string(v)) {}
  String(unsigned long v) : s(std::to_string(v)) {}
  void reserve(size_t n) { s.reserve(n); }
  size_t length() const { return s.size(); }
  const char *c_str() const { return s.c_str(); }
  void trim() { size_t a = s.find_first_not_of(" \t\r\n"); if (a == std::string::npos) { s.clear(); return; } size_t b = s.find_last_not_of(" \t\r\n"); s = s.substr(a, b - a + 1); }
  bool startsWith(const char *p) const { return s.rfind(p, 0) == 0; }
  bool endsWith(const char *p) const { size_t n = strlen(p); return s.size() >= n && s.compare(s.size() - n, n, p) == 0; }
  int indexOf(char c) const { size_t p = s.find(c); return p == std::string::npos ? -1 : (int)p; }
  int lastIndexOf(char c) const { size_t p = s.rfind(c); return p == std::string::npos ? -1 : (int)p; }
  String substring(unsigned a) const { String r; r.s = s.substr(a); return r; }
  String substring(unsigned a, unsigned b) const { String r; r.s = s.substr(a, b - a); return r; }
  bool equalsIgnoreCase(const String &o) const { if (s.size() != o.s.size()) return false; for (size_t i = 0; i < s.size(); i++) if (tolower(s[i]) != tolower(o.s[i])) return false; return true; }
  void toLowerCase() { for (auto &c : s) c = tolower(c); }
  String &operator+=(char c) { s += c; return *this; }
  String &operator+=(const char *c) { s += c; return *this; }
  String &operator+=(const String &o) { s += o.s; return *this; }
  char operator[](size_t i) const { return s[i]; }
  bool operator==(const char *c) const { return s == c; }
  bool operator==(const String &o) const { return s == o.s; }
  bool operator!=(const String &o) const { return s != o.s; }
  bool operator!=(const char *c) const { return s != c; }
  friend String operator+(const String &a, const String &b) { String r; r.s = a.s + b.s; return r; }
  friend String operator+(const char *a, const String &b) { String r; r.s = std::string(a) + b.s; return r; }
  friend String operator+(const String &a, const char *b) { String r; r.s = a.s + b; return r; }
};
struct SerialStub {
  void begin(int) {}
  int available() { return 0; }
  int read() { return -1; }
  void print(const char *) {}
  void print(char) {}
  void println() {}
  void println(const char *) {}
  void println(const __FlashStringHelper *) {}
  __attribute__((format(printf, 2, 3))) int printf(const char *, ...) { return 0; }
};
extern SerialStub Serial;
uint32_t millis(); void delay(uint32_t); void pinMode(int, int); void digitalWrite(int, int);
bool psramFound(); uint32_t getCpuFrequencyMhz(); bool setCpuFrequencyMhz(uint32_t);
struct EspStub { uint32_t getFreeHeap(); uint32_t getFreePsram(); void restart(); };
extern EspStub ESP;
size_t strlcpy(char *, const char *, size_t);
void setup(); void loop();
