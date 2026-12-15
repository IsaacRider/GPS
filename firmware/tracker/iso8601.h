// iso8601.h - format a UTC timestamp for the database.
//
// Supabase (Postgres) accepts "2026-12-04T18:23:07Z" directly for a timestamptz
// column, so the firmware sends exactly that instead of shipping an epoch value.
#pragma once

#include <cstddef>
#include <cstdio>

inline bool formatIso8601Utc(char *out, size_t size, int year, int month, int day, int hour,
                             int minute, int second) {
  if (out == nullptr || size < 21) return false;
  if (year < 2000 || year > 2099) return false;
  if (month < 1 || month > 12 || day < 1 || day > 31) return false;
  if (hour < 0 || hour > 23 || minute < 0 || minute > 59) return false;
  if (second < 0 || second > 60) return false;

  const int written = snprintf(out, size, "%04d-%02d-%02dT%02d:%02d:%02dZ", year, month, day, hour,
                               minute, second);
  return written == 20;
}
