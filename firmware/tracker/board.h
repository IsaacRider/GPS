// board.h - pin map and power control for the LILYGO T-A7670G R2 (ESP32 version
// with the L76K GPS module).
//
// Pin numbers come from LILYGO's own examples for this board:
//   examples/ExternalGPS_A7670G_Only  (modem + L76K GPS pins)
//   examples/ReadBattery              (battery ADC pin and divider)
//   docs/en/esp32/a7670-esp32/README.MD (GNSS wakeup behaviour)
#pragma once

#include <Arduino.h>
#include <driver/gpio.h>

namespace board {

// --- Cellular modem (A7670) ---
constexpr uint8_t kModemTxPin = 26;
constexpr uint8_t kModemRxPin = 27;
constexpr uint8_t kModemPwrKeyPin = 4;    // pulse to switch the modem on/off
constexpr uint8_t kModemResetPin = 5;     // active HIGH reset pulse
constexpr uint8_t kModemDtrPin = 25;      // LOW keeps the modem awake
constexpr uint8_t kPeripheralPowerPin = 12;  // must be HIGH for the modem to work
constexpr uint32_t kModemBaud = 115200;

// --- L76K GPS (separate chip on the "with GPS" board) ---
constexpr uint8_t kGpsTxPin = 21;      // ESP32 -> GPS
constexpr uint8_t kGpsRxPin = 22;      // GPS -> ESP32
constexpr uint8_t kGpsWakeupPin = 19;  // LOW = standby, HIGH = tracking
constexpr uint32_t kGpsBaud = 9600;

// --- Battery ---
constexpr uint8_t kBatteryAdcPin = 35;  // 1:2 divider, so double the reading

// Pins held through deep sleep stay latched after wake, so the first thing the
// sketch does is release them. Without this the GPS would stay in standby and
// the modem PWRKEY would ignore new pulses.
inline void releaseSleepHolds() {
  gpio_deep_sleep_hold_dis();
  gpio_hold_dis(static_cast<gpio_num_t>(kPeripheralPowerPin));
  gpio_hold_dis(static_cast<gpio_num_t>(kModemPwrKeyPin));
  gpio_hold_dis(static_cast<gpio_num_t>(kModemResetPin));
  gpio_hold_dis(static_cast<gpio_num_t>(kGpsWakeupPin));
}

// The ESP32 version of this board needs IO12 driven HIGH as soon as the sketch
// starts, otherwise a battery-powered board can reset loop.
inline void powerOn() {
  pinMode(kPeripheralPowerPin, OUTPUT);
  digitalWrite(kPeripheralPowerPin, HIGH);
}

inline void modemPreparePins() {
  pinMode(kModemDtrPin, OUTPUT);
  digitalWrite(kModemDtrPin, LOW);  // keep the modem out of sleep
  pinMode(kModemResetPin, OUTPUT);
  digitalWrite(kModemResetPin, LOW);  // reset is active HIGH, so LOW = running
}

// The A7670 switches on when PWRKEY is pulsed; a ~3 s pulse switches it off.
inline void modemPulsePowerKey(uint32_t holdMs) {
  pinMode(kModemPwrKeyPin, OUTPUT);
  digitalWrite(kModemPwrKeyPin, LOW);
  delay(100);
  digitalWrite(kModemPwrKeyPin, HIGH);
  delay(holdMs);
  digitalWrite(kModemPwrKeyPin, LOW);
}

inline void modemPowerOn() { modemPulsePowerKey(100); }
inline void modemPowerOff() { modemPulsePowerKey(3000); }

// Last resort: the same reset pulse LILYGO uses (asserted for 2.6 s).
inline void modemHardReset() {
  pinMode(kModemResetPin, OUTPUT);
  digitalWrite(kModemResetPin, LOW);
  delay(100);
  digitalWrite(kModemResetPin, HIGH);
  delay(2600);
  digitalWrite(kModemResetPin, LOW);
  delay(500);
}

inline void gpsWake() {
  pinMode(kGpsWakeupPin, OUTPUT);
  digitalWrite(kGpsWakeupPin, HIGH);
}

// Pulling the L76K WAKEUP pin low stops satellite tracking (about 8 uA instead
// of ~29 mA). The pin is held low through deep sleep, otherwise the module's
// internal pull-up would wake it again.
inline void gpsStandby() {
  pinMode(kGpsWakeupPin, OUTPUT);
  digitalWrite(kGpsWakeupPin, LOW);
  gpio_hold_en(static_cast<gpio_num_t>(kGpsWakeupPin));
}

// Keep the peripheral rail, PWRKEY and modem reset in a known state while the
// ESP32 sleeps: the modem stays off, the GPS stays in standby, and the reset
// line cannot glitch the modem awake during the wake transition.
inline void holdPinsForSleep() {
  pinMode(kPeripheralPowerPin, OUTPUT);
  digitalWrite(kPeripheralPowerPin, HIGH);
  gpio_hold_en(static_cast<gpio_num_t>(kPeripheralPowerPin));

  pinMode(kModemPwrKeyPin, OUTPUT);
  digitalWrite(kModemPwrKeyPin, LOW);
  gpio_hold_en(static_cast<gpio_num_t>(kModemPwrKeyPin));

  pinMode(kModemResetPin, OUTPUT);
  digitalWrite(kModemResetPin, LOW);
  gpio_hold_en(static_cast<gpio_num_t>(kModemResetPin));

  gpio_deep_sleep_hold_en();
}

}  // namespace board
