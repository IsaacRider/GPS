// ingest_url.h - builds the URL the modem posts to.
//
// PostgREST accepts the API key as an `apikey` query parameter and copies it
// into the request header itself, so the device never has to send a custom
// header (which the A7670's HTTP client cannot do). Keeping the key out of
// config.h's URL also means the same URL works for the README curl test.
#pragma once

#include <cstddef>
#include <cstdio>
#include <cstring>

// Appends ?apikey=<key>, or &apikey=<key> when the URL already has a query.
// Returns false for empty inputs or when the buffer is too small.
inline bool buildIngestUrl(char *out, size_t outSize, const char *base, const char *key) {
  if (out == nullptr || outSize == 0 || base == nullptr || key == nullptr) return false;
  if (base[0] == '\0' || key[0] == '\0') return false;

  const char *separator = (strchr(base, '?') == nullptr) ? "?" : "&";
  const int n = snprintf(out, outSize, "%s%sapikey=%s", base, separator, key);
  return n > 0 && static_cast<size_t>(n) < outSize;
}
