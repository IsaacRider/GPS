// report_json.h - the JSON body sent to the database.
//
// Kept free of Arduino dependencies so the exact bytes the modem will send can
// be checked on a laptop (see firmware/test/host_tests.cpp).
#pragma once

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>

#include "json_util.h"

struct ReportSample {
  const char *device = "tracker";
  bool fixValid = false;
  double lat = 0.0;
  double lon = 0.0;
  float altitudeM = 0.0f;
  float speedKph = 0.0f;
  float courseDeg = 0.0f;
  float hdop = 0.0f;
  int satellites = 0;
  float batteryVolts = 0.0f;
  int batteryPercent = -1;  // -1 = unknown
  int rssiDbm = -127;       // -127 = unknown
  const char *recordedAt = nullptr;  // nullptr lets the database use now()
};

inline bool jsonAppend(char *out, size_t outSize, size_t &len, const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  const int n = vsnprintf(out + len, outSize - len, fmt, args);
  va_end(args);
  if (n < 0 || static_cast<size_t>(n) >= outSize - len) return false;
  len += static_cast<size_t>(n);
  return true;
}

// Writes the JSON body for the report() function. Returns its length, or 0 if
// the buffer was too small.
inline size_t buildReportJson(char *out, size_t outSize, const ReportSample &s) {
  if (out == nullptr || outSize == 0) return 0;
  out[0] = '\0';
  size_t len = 0;

  if (!jsonAppend(out, outSize, len, "{\"device\":\"%s\",\"fix\":%s", s.device,
                  s.fixValid ? "true" : "false")) {
    return 0;
  }

  if (s.fixValid) {
    if (!jsonAppend(out, outSize, len, ",\"lat\":%.6f,\"lon\":%.6f", s.lat, s.lon)) return 0;
    if (std::isfinite(s.altitudeM) &&
        !jsonAppend(out, outSize, len, ",\"alt\":%.1f", s.altitudeM)) {
      return 0;
    }
    if (std::isfinite(s.speedKph) &&
        !jsonAppend(out, outSize, len, ",\"speed\":%.1f", s.speedKph)) {
      return 0;
    }
    if (std::isfinite(s.courseDeg) &&
        !jsonAppend(out, outSize, len, ",\"course\":%.0f", s.courseDeg)) {
      return 0;
    }
    if (std::isfinite(s.hdop) && !jsonAppend(out, outSize, len, ",\"hdop\":%.1f", s.hdop)) {
      return 0;
    }
    if (!jsonAppend(out, outSize, len, ",\"sats\":%d", s.satellites)) return 0;
  }

  if (std::isfinite(s.batteryVolts) && s.batteryVolts > 0.0f) {
    if (!jsonAppend(out, outSize, len, ",\"battery_v\":%.2f", s.batteryVolts)) return 0;
  }
  if (s.batteryPercent >= 0 && s.batteryPercent <= 100) {
    if (!jsonAppend(out, outSize, len, ",\"battery_pct\":%d", s.batteryPercent)) return 0;
  }
  if (s.rssiDbm > -120 && s.rssiDbm < 0) {
    if (!jsonAppend(out, outSize, len, ",\"rssi\":%d", s.rssiDbm)) return 0;
  }
  if (s.recordedAt != nullptr && s.recordedAt[0] != '\0') {
    if (!jsonAppend(out, outSize, len, ",\"reported_at\":\"%s\"", s.recordedAt)) return 0;
  }
  if (!jsonAppend(out, outSize, len, "}")) return 0;
  return len;
}

struct ServerSettings {
  bool received = false;
  int intervalMinutes = 0;
  int alertHours = 0;
  int liveSeconds = 0;      // > 0 while live tracking is on
  bool liveAlways = false;  // live until an interval or "live off" email
};

inline ServerSettings parseServerSettings(const char *json) {
  ServerSettings settings;
  if (json == nullptr) return settings;

  long value = 0;
  if (jsonGetInt(json, "interval_minutes", value)) {
    settings.intervalMinutes = static_cast<int>(value);
    settings.received = true;
  }
  if (jsonGetInt(json, "alert_hours", value)) {
    settings.alertHours = static_cast<int>(value);
  }
  if (jsonGetInt(json, "live_seconds", value)) {
    settings.liveSeconds = static_cast<int>(value);
  }
  bool flag = false;
  if (jsonGetBool(json, "live_always", flag)) {
    settings.liveAlways = flag;
  }
  return settings;
}
