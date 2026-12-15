/*
 * Battery GPS tracker - LILYGO T-A7670G R2 (ESP32 + A7670G + L76K GPS)
 *
 * One wake cycle per boot:
 *   1. read the battery, start the GPS and the modem in parallel
 *   2. wait for the modem to register on the cellular network
 *   3. wait for a usable GPS fix (the last known position stays in the database
 *      when this fails, and the row is marked fix=false)
 *   4. POST one JSON report to Supabase; the reply carries the current check-in
 *      interval and live state, which are used for the next sleep
 *   5. switch the modem off, put the GPS in standby, deep sleep
 *
 * Data is never sent when there is no cellular data connection; the next wake
 * simply tries again. See ../../README.md for setup and testing.
 */

#include <Arduino.h>
#include <Preferences.h>
#include <esp_sleep.h>

#include "battery.h"
#include "board.h"
#include "cellular.h"
#include "config.h"
#include "gnss.h"
#include "ingest_url.h"
#include "iso8601.h"
#include "log.h"
#include "nmea.h"
#include "report.h"

HardwareSerial modemSerial(1);
HardwareSerial gpsSerial(2);
AtModem modem;
GnssReceiver gnss;

RTC_DATA_ATTR uint32_t bootCount = 0;
RTC_DATA_ATTR uint32_t uploadFailures = 0;
RTC_DATA_ATTR bool modemIsOff = true;  // survives deep sleep

static uint32_t wakeStartedAt = 0;

// Narrowed in setup() when the interval is short: a wake must end before the
// next one is due.
static uint32_t wakeBudgetMs = WAKE_BUDGET_MS;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

static uint32_t atMost(uint32_t value, uint32_t limit) {
  return value < limit ? value : limit;
}

// Time left in this wake cycle, keeping `reserveMs` for the work that still has
// to follow (upload, sleep). Returns 0 when the budget is already spent.
static uint32_t budgetRemainingMs(uint32_t reserveMs) {
  const uint32_t elapsed = millis() - wakeStartedAt;
  if (elapsed + reserveMs >= wakeBudgetMs) return 0;
  return wakeBudgetMs - elapsed - reserveMs;
}

// One wake per 5 minutes leaves no room for a 6 minute wake: it would delay the
// next check-in and keep the radio on. Keep the last minute of the interval free.
static uint32_t wakeBudgetFor(int minutes) {
  const uint32_t intervalMs = static_cast<uint32_t>(minutes) * 60000UL;
  const uint32_t roomMs = intervalMs > 120000UL ? intervalMs - 60000UL : intervalMs / 2;
  return atMost(WAKE_BUDGET_MS, roomMs);
}

static const char *wakeCauseName(esp_sleep_wakeup_cause_t cause) {
  // This sketch only ever enables the timer, so anything else is a fresh boot.
  return cause == ESP_SLEEP_WAKEUP_TIMER ? "timer" : "power-on";
}

static int clampInterval(int minutes) {
  if (minutes < MIN_INTERVAL_MINUTES) return MIN_INTERVAL_MINUTES;
  if (minutes > MAX_INTERVAL_MINUTES) return MAX_INTERVAL_MINUTES;
  return minutes;
}

// ---------------------------------------------------------------------------
// Battery
// ---------------------------------------------------------------------------

static BatteryReading readBattery() {
  analogSetAttenuation(ADC_11db);
  uint32_t totalMillivolts = 0;
  for (int i = 0; i < BATTERY_SAMPLES; ++i) {
    totalMillivolts += analogReadMilliVolts(board::kBatteryAdcPin);
    delay(4);
  }
  return batteryFromAdcMillivolts(totalMillivolts / BATTERY_SAMPLES, BATTERY_DIVIDER_RATIO);
}

// ---------------------------------------------------------------------------
// Settings cached in NVS, so a failed upload does not change the schedule
// ---------------------------------------------------------------------------

static int loadInterval() {
  Preferences prefs;
  if (!prefs.begin("tracker", true)) return DEFAULT_INTERVAL_MINUTES;
  const int stored = prefs.getInt("interval", DEFAULT_INTERVAL_MINUTES);
  prefs.end();
  return clampInterval(stored);
}

static void saveInterval(int minutes) {
  Preferences prefs;
  if (!prefs.begin("tracker", false)) return;
  prefs.putInt("interval", clampInterval(minutes));
  prefs.end();
}

// ---------------------------------------------------------------------------
// GPS
// ---------------------------------------------------------------------------

static bool usableFix() {
  const GnssFix &fix = gnss.fix();
  return fix.locationValid && fix.satellites >= MIN_SATELLITES && fix.hdop <= MAX_HDOP;
}

// The fix window starts here, not when the GPS was switched on: a slow modem can
// spend almost two minutes registering, and the receiver keeps collecting
// almanac data in the background meanwhile. Capping the window by what is left
// of the wake budget is what stops a wake overrunning.
static bool waitForFix() {
  const uint32_t window = atMost(GPS_FIX_TIMEOUT_MS, budgetRemainingMs(20000));
  const uint32_t deadline = millis() + window;

  uint32_t nextLog = millis() + 10000;
  while (static_cast<int32_t>(millis() - deadline) < 0) {
    gnss.poll();
    if (usableFix()) return true;

    if (static_cast<int32_t>(millis() - nextLog) >= 0) {
      nextLog = millis() + 10000;
      const GnssFix &fix = gnss.fix();
      LOGF("[gps] %u sentences, %d sats, hdop %.1f\n", gnss.sentenceCount(), fix.satellites,
           fix.hdop);
    }
    delay(20);
  }
  return usableFix();
}

// ---------------------------------------------------------------------------
// Sleep
// ---------------------------------------------------------------------------

// `modemUp` says the modem answered AT this wake. The 3 s PWRKEY pulse is only
// safe then: on a modem that is already off it would switch it back on and the
// pack would power the radio until the next check-in.
static void goToSleep(int minutes, int liveSeconds, bool liveAlways, bool modemUp) {
  minutes = clampInterval(minutes);

#if MODEM_POWER_OFF_ON_SLEEP
  if (!modemIsOff && modemUp) {
    LOGF("[sleep] switching modem off\n");
    board::modemPowerOff();
    modemIsOff = true;
  }
#endif

#if GPS_STANDBY_ON_SLEEP
  board::gpsStandby();
  LOGF("[sleep] GPS in standby\n");
#endif

  board::holdPinsForSleep();
  modemSerial.end();
  gpsSerial.end();

  uint32_t sleepMs;
  if (liveAlways || liveSeconds > 0) {
    // Live tracking: one short sleep, then wake and report again.
    sleepMs = static_cast<uint32_t>(LIVE_SLEEP_SECONDS) * 1000UL;
    if (liveAlways) {
      LOGF("[live] on until an interval email arrives\n");
    } else {
      LOGF("[live] on, %d s left\n", liveSeconds);
    }
    LOGF("[sleep] %u s\n", static_cast<unsigned>(LIVE_SLEEP_SECONDS));
  } else {
    // Count the interval from the start of this wake, so check-ins stay on
    // schedule at short intervals. Keep at least 10 s of sleep.
    sleepMs = static_cast<uint32_t>(minutes) * 60000UL;
    const uint32_t awakeMs = millis() - wakeStartedAt;
    sleepMs = sleepMs > awakeMs + 10000UL ? sleepMs - awakeMs : 10000UL;
    LOGF("[sleep] %d min\n", minutes);
  }
#if DEBUG_SERIAL
  Serial.flush();
#endif

  esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(sleepMs) * 1000ULL);
  esp_deep_sleep_start();
}

// ---------------------------------------------------------------------------
// Optional GPS bench test (set GPS_SELF_TEST to 1 in config.h)
// ---------------------------------------------------------------------------

#if GPS_SELF_TEST
static void runGpsSelfTest() {
  Serial.println();
  Serial.println("GPS self test - prints NMEA, never uploads or sleeps");
  Serial.printf("GPS UART: RX %u, TX %u at %u baud\n", board::kGpsRxPin, board::kGpsTxPin,
                board::kGpsBaud);

  gpsSerial.begin(board::kGpsBaud, SERIAL_8N1, board::kGpsRxPin, board::kGpsTxPin);
  gnss.begin(&gpsSerial);
  gnss.setEcho(&Serial);
  board::gpsWake();
  analogSetAttenuation(ADC_11db);

  uint32_t nextReport = 0;
  for (;;) {
    gnss.poll();
    if (static_cast<int32_t>(millis() - nextReport) >= 0) {
      nextReport = millis() + 5000;
      const GnssFix &fix = gnss.fix();
      const BatteryReading battery = readBattery();
      if (gnss.hasFix()) {
        Serial.printf("\nFIX %.6f, %.6f  sats=%d hdop=%.1f alt=%.1fm speed=%.1f km/h\n", fix.lat,
                      fix.lon, fix.satellites, fix.hdop, fix.altitudeM, fix.speedKph);
      } else {
        Serial.printf("\nno fix yet  sentences=%u sats=%d hdop=%.1f\n", gnss.sentenceCount(),
                      fix.satellites, fix.hdop);
      }
      if (battery.valid) {
        Serial.printf("battery %.2f V (%d%%)\n", battery.volts, battery.percent);
      } else {
        Serial.printf("battery %.2f V (no pack, or USB power)\n", battery.volts);
      }
      Serial.println();
    }
    delay(5);
  }
}
#endif

// ---------------------------------------------------------------------------
// One wake cycle
// ---------------------------------------------------------------------------

void setup() {
  board::releaseSleepHolds();  // undo the holds that kept pins stable while asleep
  board::powerOn();            // must happen first on this board when on battery
  wakeStartedAt = millis();
  ++bootCount;

#if DEBUG_SERIAL
  Serial.begin(115200);
  delay(50);
#endif

#if GPS_SELF_TEST
  runGpsSelfTest();  // never returns
#endif

  const esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  const BatteryReading battery = readBattery();
  LOGF("\n[tracker] wake #%u (%s), battery %.2f V (%d%%)\n", bootCount, wakeCauseName(cause),
       battery.volts, battery.percent);

  // The key travels as ?apikey=..., which PostgREST turns into the header itself.
  const bool configPlaceholder =
      strstr(SUPABASE_INGEST_URL, "YOUR-PROJECT-REF") != nullptr ||
      strstr(SUPABASE_KEY, "REPLACE_ME") != nullptr;
  char ingestUrl[384];
  const bool uploadConfigured = !configPlaceholder && buildIngestUrl(ingestUrl, sizeof(ingestUrl),
                                                                     SUPABASE_INGEST_URL,
                                                                     SUPABASE_KEY);
  if (!uploadConfigured) {
    LOGF("[config] Supabase URL or key is still a placeholder - edit config.h\n");
  }

  int interval = loadInterval();
  wakeBudgetMs = wakeBudgetFor(interval);
  int liveSeconds = 0;
  bool liveAlways = false;
  LOGF("[config] check-in every %d min\n", interval);

  // Both radios take tens of seconds to settle, so start them before waiting on
  // either one. GPS sentences are consumed inside the modem wait loops.
  gpsSerial.begin(board::kGpsBaud, SERIAL_8N1, board::kGpsRxPin, board::kGpsTxPin);
  gnss.begin(&gpsSerial);
  board::gpsWake();

  const bool modemUp =
      cellular::bringUp(modem, gnss, modemSerial, modemIsOff, MODEM_READY_TIMEOUT_MS);
  int rssi = -127;
  bool networkUp = false;
  if (modemUp) {
    cellular::configure(modem);
    rssi = cellular::readRssi(modem);

    const uint32_t registrationTimeout = atMost(NETWORK_TIMEOUT_MS, budgetRemainingMs(30000));
    networkUp =
        registrationTimeout > 0 && cellular::waitForRegistration(modem, gnss, registrationTimeout);
    if (networkUp) {
      const uint32_t attachTimeout = atMost(20000, budgetRemainingMs(25000));
      networkUp =
          attachTimeout > 0 && cellular::waitForPacketAttach(modem, gnss, attachTimeout);
    }
    LOGF("[modem] data network=%s, rssi %d dBm\n", networkUp ? "up" : "down", rssi);
  } else {
    LOGF("[modem] unavailable this wake\n");
  }

  waitForFix();
  const bool fixOk = usableFix();
  const GnssFix fix = gnss.fix();
  LOGF("[gps] fix=%s sats=%d hdop=%.1f\n", fixOk ? "yes" : "no", fix.satellites, fix.hdop);
  if (fixOk) LOGF("[gps] %.6f, %.6f\n", fix.lat, fix.lon);

  if (!networkUp) {
    LOGF("[upload] skipped, no data network\n");
  } else if (!uploadConfigured) {
    LOGF("[upload] skipped, config.h still has the Supabase placeholders\n");
  } else {
    ReportSample sample;
    sample.device = DEVICE_NAME;
    sample.fixValid = fixOk;
    if (fixOk) {
      sample.lat = fix.lat;
      sample.lon = fix.lon;
      sample.altitudeM = fix.altitudeM;
      sample.speedKph = fix.speedKph;
      sample.courseDeg = fix.courseDeg;
      sample.hdop = fix.hdop;
      sample.satellites = fix.satellites;
    }
    if (battery.valid) {  // on USB power the divider can read near 5 V; do not store that
      sample.batteryVolts = battery.volts;
      sample.batteryPercent = battery.percent;
    }
    sample.rssiDbm = rssi;

    char timestamp[24] = {0};
    if (fixOk && fix.timeValid &&
        formatIso8601Utc(timestamp, sizeof(timestamp), fix.year, fix.month, fix.day, fix.hour,
                         fix.minute, fix.second)) {
      sample.recordedAt = timestamp;
    }

    char body[320];
    if (buildReportJson(body, sizeof(body), sample) == 0) {
      LOGF("[upload] report too long, skipped\n");
    } else {
      char response[320];
      // Bound the upload by what is left of the wake. The 20 s floor still gives
      // an almost spent budget one try instead of no upload at all.
      uint32_t uploadTimeout = budgetRemainingMs(15000);
      if (uploadTimeout < 20000) uploadTimeout = 20000;
      if (uploadTimeout > UPLOAD_TIMEOUT_MS) uploadTimeout = UPLOAD_TIMEOUT_MS;
      const HttpResult http = modemHttpPostJson(modem, ingestUrl, body, response,
                                                sizeof(response), uploadTimeout);
      if (http.ok) {
        uploadFailures = 0;
        const ServerSettings settings = parseServerSettings(response);
        if (settings.received) {
          const int requested = clampInterval(settings.intervalMinutes);
          if (requested != interval) {
            LOGF("[upload] interval changed to %d min\n", requested);
            interval = requested;
            saveInterval(interval);  // only on change: flash has a finite write budget
          }
        }
        liveSeconds = settings.liveSeconds > 0 ? settings.liveSeconds : 0;
        liveAlways = settings.liveAlways;
        if (settings.alertHours > 0) {
          LOGF("[upload] ok (HTTP %d), stale alert after %d h\n", http.status, settings.alertHours);
        } else {
          LOGF("[upload] ok (HTTP %d)\n", http.status);
        }
      } else {
        ++uploadFailures;
        LOGF("[upload] failed: %s (%u in a row)\n", http.error, uploadFailures);
        if (response[0] != '\0') LOGF("[upload] server said: %s\n", response);
      }
    }
  }

  goToSleep(interval, liveSeconds, liveAlways, modemUp);
}

void loop() {
  // Never reached: setup() always ends in deep sleep.
}
