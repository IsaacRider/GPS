// live_policy.h - pure timing rules for continuous live tracking.
//
// Kept free of Arduino dependencies so host_tests.cpp can check cadence,
// deadline and exit behavior on a laptop.
#pragma once

#include <cstdint>

inline bool liveActive(bool liveAlways, int liveSeconds) {
  return liveAlways || liveSeconds > 0;
}

// Deadline for a timed live window, or 0 when there is no window.
inline uint32_t liveDeadlineAt(uint32_t nowMs, int liveSeconds) {
  return liveSeconds > 0 ? nowMs + static_cast<uint32_t>(liveSeconds) * 1000UL : 0;
}

// Continuous live never expires. A timed window expires at its deadline, even
// when the server cannot be reached.
inline bool liveWindowExpired(bool liveAlways, int liveSeconds, uint32_t deadlineMs,
                              uint32_t nowMs) {
  if (liveAlways || liveSeconds <= 0) return false;
  return static_cast<int32_t>(nowMs - deadlineMs) >= 0;
}

// The earlier of the next report time and the end of a timed live window.
inline uint32_t liveWakeAt(uint32_t nextReportAt, bool liveAlways, int liveSeconds,
                           uint32_t deadlineMs) {
  if (!liveAlways && liveSeconds > 0 &&
      static_cast<int32_t>(deadlineMs - nextReportAt) < 0) {
    return deadlineMs;
  }
  return nextReportAt;
}

// Next report time, counted from the start of this report cycle. If the upload
// or an outbox send already used the whole minute, wait a full minute from now.
inline uint32_t liveNextReportAt(uint32_t cycleStartedAt, uint32_t nowMs,
                                 uint32_t intervalMs) {
  const uint32_t planned = cycleStartedAt + intervalMs;
  if (static_cast<int32_t>(nowMs - planned) >= 0) return nowMs + intervalMs;
  return planned;
}
