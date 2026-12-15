// battery.h - convert the board's battery ADC reading into volts and a rough
// state of charge.
//
// The T-A7670G feeds the battery through a 1:2 divider into GPIO35, so the ADC
// pin voltage is multiplied by two. The percentage is an estimate: it is derived
// from the rested open-circuit voltage of a single Li-ion cell, and it reads high
// while the pack is charging. The voltage is the number to trust.
#pragma once

#include <cstddef>
#include <cstdint>

struct BatteryReading {
  float volts = 0.0f;
  int percent = -1;   // -1 = unknown
  bool valid = false;
};

inline BatteryReading batteryFromAdcMillivolts(uint32_t adcMillivolts, float dividerRatio = 2.0f) {
  BatteryReading r;
  const float volts = (static_cast<float>(adcMillivolts) / 1000.0f) * dividerRatio;
  r.volts = volts;

  // Below ~2.6 V there is no pack connected (or the divider is unpopulated);
  // above 4.45 V the reading is not a resting Li-ion cell.
  if (volts < 2.60f || volts > 4.45f) return r;

  struct CurvePoint {
    float volts;
    int percent;
  };
  // Conservative 3.7 V Li-ion discharge curve, highest voltage first.
  static const CurvePoint kCurve[] = {
      {4.20f, 100}, {4.10f, 90}, {4.00f, 80}, {3.93f, 70}, {3.87f, 60},
      {3.82f, 50},  {3.79f, 40}, {3.77f, 30}, {3.74f, 20}, {3.68f, 10},
      {3.45f, 5},   {3.20f, 0},
  };
  const size_t count = sizeof(kCurve) / sizeof(kCurve[0]);

  if (volts >= kCurve[0].volts) {
    r.percent = 100;
  } else if (volts <= kCurve[count - 1].volts) {
    r.percent = 0;
  } else {
    for (size_t i = 1; i < count; ++i) {
      if (volts >= kCurve[i].volts) {
        const float vHigh = kCurve[i - 1].volts;
        const float vLow = kCurve[i].volts;
        const int pHigh = kCurve[i - 1].percent;
        const int pLow = kCurve[i].percent;
        const float t = (volts - vLow) / (vHigh - vLow);
        r.percent = static_cast<int>(pLow + t * static_cast<float>(pHigh - pLow) + 0.5f);
        break;
      }
    }
  }

  if (r.percent < 0) r.percent = 0;
  if (r.percent > 100) r.percent = 100;
  r.valid = true;
  return r;
}
