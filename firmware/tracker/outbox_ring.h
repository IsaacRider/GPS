// outbox_ring.h - index math for the small NVS queue of unsent reports.
//
// Kept free of Arduino dependencies so the ring rules can be checked on a
// laptop (see firmware/test/host_tests.cpp).
#pragma once

struct OutboxRing {
  int head = 0;   // slot of the oldest report
  int count = 0;  // number of stored reports, 0..slots
};

inline int outboxClampCount(int count, int slots) {
  if (count < 0) return 0;
  if (count > slots) return slots;
  return count;
}

inline int outboxSlotOf(int value, int slots) {
  const int slot = value % slots;
  return slot < 0 ? slot + slots : slot;
}

// Reserves the slot for a new report and updates the ring. When the ring is
// full the oldest slot is reused, so droppedOldest is set.
inline int outboxPushSlot(OutboxRing &ring, int slots, bool &droppedOldest) {
  ring.head = outboxSlotOf(ring.head, slots);
  ring.count = outboxClampCount(ring.count, slots);

  int slot;
  if (ring.count == slots) {
    slot = ring.head;
    ring.head = outboxSlotOf(ring.head + 1, slots);
    droppedOldest = true;
  } else {
    slot = outboxSlotOf(ring.head + ring.count, slots);
    ++ring.count;
    droppedOldest = false;
  }
  return slot;
}

inline int outboxPeekSlot(const OutboxRing &ring, int slots) {
  return outboxSlotOf(ring.head, slots);
}

// Returns the slot of the oldest report and removes it, or -1 when empty.
inline int outboxPopSlot(OutboxRing &ring, int slots) {
  ring.count = outboxClampCount(ring.count, slots);
  if (ring.count <= 0) return -1;

  ring.head = outboxSlotOf(ring.head, slots);
  const int slot = ring.head;
  ring.head = outboxSlotOf(ring.head + 1, slots);
  --ring.count;
  return slot;
}
