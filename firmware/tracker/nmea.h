// nmea.h - small NMEA 0183 parser for the sentences the L76K sends.
//
// Only GGA (position, altitude, satellites, HDOP) and RMC (position, speed,
// course, UTC date/time) are used, which is all this tracker needs. The parser
// has no Arduino dependency, so it can also be compiled and tested on a laptop.
#pragma once

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

struct GnssFix {
  bool locationValid = false;
  double lat = 0.0;             // degrees, negative = south
  double lon = 0.0;             // degrees, negative = west
  float altitudeM = 0.0f;
  float speedKph = 0.0f;
  float courseDeg = 0.0f;
  float hdop = 99.9f;
  int satellites = 0;
  int fixQuality = 0;           // GGA quality: 0 = no fix, 1 = GPS, 2 = DGPS
  bool timeValid = false;       // true once both date and time have been seen
  int year = 0;
  int month = 0;
  int day = 0;
  int hour = 0;
  int minute = 0;
  int second = 0;
};

namespace nmea_detail {

inline int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

// NMEA checksum: XOR of every character between '$' and '*'.
inline bool checksumMatches(const char *body, size_t bodyLen, const char *sum) {
  if (sum == nullptr || sum[0] == '\0' || sum[1] == '\0') return false;
  const int hi = hexValue(sum[0]);
  const int lo = hexValue(sum[1]);
  if (hi < 0 || lo < 0) return false;
  uint8_t x = 0;
  for (size_t i = 0; i < bodyLen; ++i) x ^= static_cast<uint8_t>(body[i]);
  return x == static_cast<uint8_t>((hi << 4) | lo);
}

// "3723.2475" + "N" -> 37.387458333
inline bool parseDegrees(const char *value, const char *hemisphere, bool isLatitude, double &out) {
  if (value == nullptr || value[0] == '\0' || hemisphere == nullptr || hemisphere[0] == '\0') {
    return false;
  }
  char *end = nullptr;
  const double raw = strtod(value, &end);
  if (end == value || raw < 0.0) return false;

  const double degrees = static_cast<double>(static_cast<long>(raw / 100.0));
  const double minutes = raw - degrees * 100.0;
  if (minutes >= 60.0) return false;

  double result = degrees + minutes / 60.0;
  const char h = hemisphere[0];
  if (h == 'S' || h == 's' || h == 'W' || h == 'w') {
    result = -result;
  } else if (h != 'N' && h != 'n' && h != 'E' && h != 'e') {
    return false;
  }

  const double limit = isLatitude ? 90.0 : 180.0;
  if (result < -limit || result > limit) return false;
  out = result;
  return true;
}

// "hhmmss.ss" -> hour, minute, second.
inline bool parseUtcTime(const char *value, int &hour, int &minute, int &second) {
  if (value == nullptr || strlen(value) < 6) return false;
  for (int i = 0; i < 6; ++i) {
    if (!isdigit(static_cast<unsigned char>(value[i]))) return false;
  }
  hour = (value[0] - '0') * 10 + (value[1] - '0');
  minute = (value[2] - '0') * 10 + (value[3] - '0');
  second = (value[4] - '0') * 10 + (value[5] - '0');
  if (hour > 23 || minute > 59 || second > 60) return false;  // 60 = leap second
  return true;
}

// "ddmmyy" -> day, month, full year.
inline bool parseDate(const char *value, int &day, int &month, int &year) {
  if (value == nullptr || strlen(value) < 6) return false;
  for (int i = 0; i < 6; ++i) {
    if (!isdigit(static_cast<unsigned char>(value[i]))) return false;
  }
  day = (value[0] - '0') * 10 + (value[1] - '0');
  month = (value[2] - '0') * 10 + (value[3] - '0');
  const int yy = (value[4] - '0') * 10 + (value[5] - '0');
  year = 2000 + yy;
  if (month < 1 || month > 12 || day < 1 || day > 31) return false;
  return true;
}

const int kMaxFields = 20;

inline int splitFields(char *s, char **fields, int maxFields) {
  int n = 0;
  fields[n++] = s;
  for (char *p = s; *p != '\0' && n < maxFields; ++p) {
    if (*p == ',') {
      *p = '\0';
      fields[n++] = p + 1;
    }
  }
  return n;
}

inline bool parseGga(char **f, int n, GnssFix &fix) {
  if (n < 10) return false;

  int h = 0, m = 0, s = 0;
  if (parseUtcTime(f[1], h, m, s)) {
    fix.hour = h;
    fix.minute = m;
    fix.second = s;
  }

  const int quality = atoi(f[6]);
  fix.fixQuality = quality;
  fix.satellites = atoi(f[7]);
  if (fix.satellites < 0) fix.satellites = 0;

  const float hdop = static_cast<float>(atof(f[8]));
  if (hdop > 0.0f) fix.hdop = hdop;

  double lat = 0.0;
  double lon = 0.0;
  const bool latOk = parseDegrees(f[2], f[3], true, lat);
  const bool lonOk = parseDegrees(f[4], f[5], false, lon);

  if (quality > 0 && latOk && lonOk) {
    fix.lat = lat;
    fix.lon = lon;
    fix.altitudeM = static_cast<float>(atof(f[9]));
    fix.locationValid = true;
  } else if (quality == 0) {
    // The receiver says it has no fix, so do not keep claiming the old one is
    // current. The caller keeps the last known position separately.
    fix.locationValid = false;
  }
  return true;
}

inline bool parseRmc(char **f, int n, GnssFix &fix) {
  if (n < 10) return false;

  int h = 0, m = 0, s = 0;
  const bool hasTime = parseUtcTime(f[1], h, m, s);
  if (hasTime) {
    fix.hour = h;
    fix.minute = m;
    fix.second = s;
  }

  int d = 0, mo = 0, y = 0;
  const bool hasDate = parseDate(f[9], d, mo, y);
  if (hasDate) {
    fix.day = d;
    fix.month = mo;
    fix.year = y;
  }
  fix.timeValid = hasTime && hasDate;

  const char status = f[2][0];
  const bool active = (status == 'A' || status == 'a');

  double lat = 0.0;
  double lon = 0.0;
  const bool latOk = parseDegrees(f[3], f[4], true, lat);
  const bool lonOk = parseDegrees(f[5], f[6], false, lon);
  if (active && latOk && lonOk) {
    fix.lat = lat;
    fix.lon = lon;
    fix.locationValid = true;
  }

  const float knots = static_cast<float>(atof(f[7]));
  if (knots >= 0.0f) fix.speedKph = knots * 1.852f;  // 1 knot = 1.852 km/h

  const float course = static_cast<float>(atof(f[8]));
  if (course >= 0.0f && course <= 360.0f) fix.courseDeg = course;

  return true;
}

}  // namespace nmea_detail

// Parses one sentence (with or without CR/LF). Returns true when the line was a
// valid GGA or RMC sentence, false for anything else or a checksum failure.
inline bool nmeaParseSentence(const char *line, GnssFix &fix) {
  using namespace nmea_detail;

  if (line == nullptr) return false;
  while (*line == '\r' || *line == '\n' || *line == ' ') ++line;
  if (*line != '$') return false;

  const char *star = strchr(line, '*');
  const size_t bodyLen = star ? static_cast<size_t>(star - line - 1) : strlen(line) - 1;
  if (bodyLen == 0 || bodyLen >= 96) return false;
  if (star != nullptr && !checksumMatches(line + 1, bodyLen, star + 1)) return false;

  char copy[96];
  memcpy(copy, line + 1, bodyLen);
  copy[bodyLen] = '\0';

  char *fields[kMaxFields];
  const int count = splitFields(copy, fields, kMaxFields);
  if (count < 2) return false;

  const size_t idLen = strlen(fields[0]);
  if (idLen < 3) return false;
  const char *type = fields[0] + idLen - 3;  // GGA / RMC, whatever the talker

  if (strcmp(type, "GGA") == 0) return parseGga(fields, count, fix);
  if (strcmp(type, "RMC") == 0) return parseRmc(fields, count, fix);
  return false;
}
