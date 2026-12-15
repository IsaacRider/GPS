// json_util.h - reads integer fields out of the small JSON object that the
// database function returns. This is not a general JSON parser; it exists so the
// firmware does not need a library for this.
#pragma once

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// Returns a pointer to the first character of the value for `key`, or nullptr.
inline const char *jsonValueStart(const char *json, const char *key) {
  if (json == nullptr || key == nullptr) return nullptr;

  char pattern[48];
  const int n = snprintf(pattern, sizeof(pattern), "\"%s\"", key);
  if (n <= 0 || static_cast<size_t>(n) >= sizeof(pattern)) return nullptr;

  const char *p = strstr(json, pattern);
  if (p == nullptr) return nullptr;
  p += n;

  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
  if (*p != ':') return nullptr;
  ++p;
  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
  return p;
}

inline bool jsonGetInt(const char *json, const char *key, long &out) {
  const char *value = jsonValueStart(json, key);
  if (value == nullptr) return false;
  char *end = nullptr;
  const long parsed = strtol(value, &end, 10);
  if (end == value) return false;
  out = parsed;
  return true;
}

inline bool jsonGetBool(const char *json, const char *key, bool &out) {
  const char *value = jsonValueStart(json, key);
  if (value == nullptr) return false;
  if (strncmp(value, "true", 4) == 0) {
    out = true;
    return true;
  }
  if (strncmp(value, "false", 5) == 0) {
    out = false;
    return true;
  }
  return false;
}

