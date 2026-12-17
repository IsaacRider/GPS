// outbox.h - small ring of unsent reports stored in NVS.
//
// A report that cannot be uploaded (no data network, failed HTTP request) is
// stored here and sent on a later wake, after the new report for that wake.
// The queue keeps the newest kSlots reports and overwrites the oldest when it
// is full. It shares the "tracker" NVS namespace with the cached interval.
#pragma once

#include <Arduino.h>
#include <Preferences.h>

#include <cstdio>
#include <cstring>

#include "log.h"
#include "outbox_ring.h"

namespace outbox {

constexpr int kSlots = 8;

inline void keyFor(int slot, char *key, size_t keySize) {
  snprintf(key, keySize, "ob_%d", slot);
}

inline void readRing(Preferences &prefs, OutboxRing &ring) {
  ring.head = prefs.getInt("ob_head", 0);
  ring.count = prefs.getInt("ob_count", 0);
  ring.head = outboxSlotOf(ring.head, kSlots);
  ring.count = outboxClampCount(ring.count, kSlots);
}

inline int count() {
  Preferences prefs;
  if (!prefs.begin("tracker", true)) return 0;
  OutboxRing ring;
  readRing(prefs, ring);
  prefs.end();
  return ring.count;
}

inline bool push(const char *json) {
  if (json == nullptr || json[0] == '\0') return false;

  Preferences prefs;
  if (!prefs.begin("tracker", false)) return false;
  OutboxRing ring;
  readRing(prefs, ring);

  bool droppedOldest = false;
  const int slot = outboxPushSlot(ring, kSlots, droppedOldest);
  if (droppedOldest) LOGF("[outbox] full, dropping the oldest report\n");

  char key[8];
  keyFor(slot, key, sizeof(key));
  const bool ok = prefs.putString(key, json) == strlen(json);
  if (ok) {
    prefs.putInt("ob_head", ring.head);
    prefs.putInt("ob_count", ring.count);
  }
  prefs.end();
  return ok;
}

// Copies the oldest stored report into `out` without removing it.
inline bool peek(char *out, size_t outSize) {
  if (out == nullptr || outSize == 0) return false;
  out[0] = '\0';

  Preferences prefs;
  if (!prefs.begin("tracker", true)) return false;
  OutboxRing ring;
  readRing(prefs, ring);
  if (ring.count <= 0) {
    prefs.end();
    return false;
  }

  char key[8];
  keyFor(outboxPeekSlot(ring, kSlots), key, sizeof(key));
  const bool ok = prefs.getString(key, out, outSize) > 0;
  prefs.end();
  return ok;
}

// Removes the oldest stored report.
inline void pop() {
  Preferences prefs;
  if (!prefs.begin("tracker", false)) return;
  OutboxRing ring;
  readRing(prefs, ring);

  const int slot = outboxPopSlot(ring, kSlots);
  if (slot >= 0) {
    char key[8];
    keyFor(slot, key, sizeof(key));
    prefs.remove(key);
    prefs.putInt("ob_head", ring.head);
    prefs.putInt("ob_count", ring.count);
  }
  prefs.end();
}

}  // namespace outbox
