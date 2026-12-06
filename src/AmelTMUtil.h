/*
  AmelTech Teachable Machine Connector - small pure helpers
  (no hardware access, so they can be unit-tested on a PC)
*/
#ifndef AMELTM_UTIL_H
#define AMELTM_UTIL_H

#include <Arduino.h>

namespace amtm {

inline int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

inline String urlDecode(const char *s, size_t n) {
  String out;
  out.reserve(n);
  for (size_t i = 0; i < n; i++) {
    char c = s[i];
    if (c == '+') {
      out += ' ';
    } else if (c == '%' && i + 2 < n && hexVal(s[i + 1]) >= 0 && hexVal(s[i + 2]) >= 0) {
      out += (char)(hexVal(s[i + 1]) * 16 + hexVal(s[i + 2]));
      i += 2;
    } else {
      out += c;
    }
  }
  return out;
}

inline String urlEncode(const String &in) {
  static const char H[] = "0123456789ABCDEF";
  String out;
  for (size_t i = 0; i < in.length(); i++) {
    uint8_t c = (uint8_t)in[i];
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_' || c == '.' || c == '~') {
      out += (char)c;
    } else {
      out += '%';
      out += H[c >> 4];
      out += H[c & 15];
    }
  }
  return out;
}

// Reads key=value from an x-www-form-urlencoded body. Returns true if the key exists (even if empty).
inline bool formGet(const char *body, const char *key, String &out) {
  size_t kl = strlen(key);
  const char *p = body;
  while (*p) {
    if (strncmp(p, key, kl) == 0 && p[kl] == '=') {
      p += kl + 1;
      const char *e = strchr(p, '&');
      out = urlDecode(p, e ? (size_t)(e - p) : strlen(p));
      return true;
    }
    const char *amp = strchr(p, '&');
    if (!amp) break;
    p = amp + 1;
  }
  out = "";
  return false;
}

// Parses a plain non-negative integer ("12"). Returns false for anything else.
inline bool parseUInt(const String &s, long &out) {
  if (s.length() == 0 || s.length() > 6) return false;
  long v = 0;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c < '0' || c > '9') return false;
    v = v * 10 + (c - '0');
  }
  out = v;
  return true;
}

inline void jsonEscape(const char *in, char *out, size_t cap) {
  size_t j = 0;
  for (size_t i = 0; in[i] && j + 2 < cap; i++) {
    if (in[i] == '"' || in[i] == '\\') out[j++] = '\\';
    out[j++] = in[i];
  }
  out[j] = 0;
}

inline String base64(const String &in) {
  static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  String out;
  size_t n = in.length();
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = (uint32_t)(uint8_t)in[i] << 16;
    if (i + 1 < n) v |= (uint32_t)(uint8_t)in[i + 1] << 8;
    if (i + 2 < n) v |= (uint32_t)(uint8_t)in[i + 2];
    out += T[(v >> 18) & 63];
    out += T[(v >> 12) & 63];
    out += (i + 1 < n) ? T[(v >> 6) & 63] : '=';
    out += (i + 2 < n) ? T[v & 63] : '=';
  }
  return out;
}

// Constant-time string compare (no early exit) for the login check.
inline bool safeEquals(const char *a, const char *b) {
  size_t la = strlen(a), lb = strlen(b);
  uint8_t diff = (la != lb);
  size_t n = la < lb ? la : lb;
  for (size_t i = 0; i < n; i++) diff |= (uint8_t)(a[i] ^ b[i]);
  return diff == 0;
}

inline uint32_t fnv1a(const uint8_t *d, size_t n) {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < n; i++) {
    h ^= d[i];
    h *= 16777619u;
  }
  return h;
}

// Accepts https://teachablemachine.withgoogle.com/models/XXXX/ (with or without the trailing "/",
// or the full .../model.json link). Returns "" if the link is not usable.
inline String normalizeModelURL(String u) {
  u.trim();
  if (!(u.startsWith("https://") || u.startsWith("http://"))) return "";
  if (u.length() > 200) return "";
  for (size_t i = 0; i < u.length(); i++) {
    char c = u[i];
    if (c <= 32 || c == '"' || c == '\\' || c == '<' || c == '>') return "";
  }
  int q = u.indexOf('#');
  if (q >= 0) u = u.substring(0, q);
  q = u.indexOf('?');
  if (q >= 0) u = u.substring(0, q);
  if (u.endsWith(".json")) u = u.substring(0, u.lastIndexOf('/') + 1);
  if (!u.endsWith("/")) u += "/";
  return u;
}

}  // namespace amtm

#endif
