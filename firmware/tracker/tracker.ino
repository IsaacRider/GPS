/*
 * Battery GPS tracker - LILYGO T-A7670G R2 (ESP32 + A7670G + L76K GPS)
 *
 * One wake cycle per boot:
 *   1. read the battery, start the GPS and the modem in parallel
 *   2. wait for the modem to register on the cellular network
 *   3. wait for a usable GPS fix (the last known position stays in the database
 *      when this fails, and the row is marked fix=false)
 *   4. POST the JSON report to Supabase; the reply carries the current check-in
 *      interval and live state, which are used for the next sleep. A few older
 *      reports saved from failed wakes are sent after it.
 *   5. if live is on, stay awake with the modem and GPS on and post a new report
 *      every minute until the reply says live is off. Otherwise switch the
 *      modem off, put the GPS in standby and deep sleep until the next check-in.
 *
 * If there is no cellular data connection or the upload fails, the report is
 * saved in flash and sent on a later wake. See ../../README.md for setup and
 * testing.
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
#include "live_policy.h"
#include "log.h"
#include "nmea.h"
#include "outbox.h"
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
// next one is due. Live mode does not use this budget after its first report.
static uint32_t wakeBudgetMs = WAKE_BUDGET_MS;

// Result of one report attempt. Defined here, before the first function, so the
// Arduino sketch preprocessor can place the publishReport() prototype safely.
struct PublishOutcome {
  bool sent = false;         // the current report reached the server
  ServerSettings settings;   // parsed reply, valid when settings.received
};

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
// Saved reports
// ---------------------------------------------------------------------------
// Reports that could not be uploaded live in the NVS ring in outbox.h. After
// the current wake's report has gone through, a few of them are sent too. The
// current reply has already supplied the settings, so replies to old rows are
// ignored. On the first failure the rest stay queued for the next wake.

static const int kOutboxSendsPerWake = 3;

static int sendOutbox(const char *url, int maxSends, bool useWakeBudget) {
  int sent = 0;
  for (int attempt = 0; attempt < maxSends; ++attempt) {
    uint32_t timeout = UPLOAD_TIMEOUT_MS;
    if (useWakeBudget) {
      // Do not let a backlog eat the next check-in: leave room in the wake budget.
      const uint32_t left = budgetRemainingMs(15000);
      if (left < 30000) break;
      timeout = left < UPLOAD_TIMEOUT_MS ? left : UPLOAD_TIMEOUT_MS;
    } else {
      // Live mode sends one saved report at most per live cycle, with a short limit.
      timeout = atMost(UPLOAD_TIMEOUT_MS, 30000UL);
    }

    char queued[320];
    if (!outbox::peek(queued, sizeof(queued))) {
      if (outbox::count() == 0) break;
      outbox::pop();  // drop a missing/corrupt entry and try the next one
      continue;
    }

    char response[320];
    const HttpResult http =
        modemHttpPostJson(modem, url, queued, response, sizeof(response), timeout);
    if (!http.ok) {
      LOGF("[outbox] send failed: %s, %d still waiting\n", http.error, outbox::count());
      break;
    }
    outbox::pop();
    ++sent;
  }
  if (sent > 0) LOGF("[outbox] sent %d saved report(s), %d left\n", sent, outbox::count());
  return sent;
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
      LOGF("[gps] %d in view, peak %d dB-Hz, antenna %s, %d sats used, hdop %.1f\n",
           fix.satellitesInView, fix.peakSnr, gnssAntennaLabel(fix), fix.satellites, fix.hdop);
    }
    delay(20);
  }
  return usableFix();
}

// ---------------------------------------------------------------------------
// One report
// ---------------------------------------------------------------------------

// Takes the newest GPS fix and battery reading, builds one report, and sends it
// (or saves it in the outbox). Updates the cached interval when the reply has a
// new one. In a live loop the upload timeout is capped to one report period.
static PublishOutcome publishReport(const char *ingestUrl, bool uploadConfigured, bool networkUp,
                                    int &interval, int rssi, bool liveLoop) {
  PublishOutcome outcome;

  const bool fixOk = usableFix();
  const GnssFix fix = gnss.fix();
  LOGF("[gps] fix=%s sats=%d hdop=%.1f, %d in view, antenna %s\n", fixOk ? "yes" : "no",
       fix.satellites, fix.hdop, fix.satellitesInView, gnssAntennaLabel(fix));
  if (fixOk) LOGF("[gps] %.6f, %.6f\n", fix.lat, fix.lon);

  const BatteryReading battery = readBattery();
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
  const bool bodyOk = buildReportJson(body, sizeof(body), sample) > 0;
  if (bodyOk) LOGF("[report] %s\n", body);
  if (!bodyOk) {
    LOGF("[upload] report too long, skipped\n");
  } else if (!uploadConfigured) {
    LOGF("[upload] skipped, secrets.h still has the Supabase placeholders\n");
  } else if (!networkUp) {
    LOGF("[upload] skipped, no data network\n");
    if (outbox::push(body)) LOGF("[outbox] saved report, %d waiting\n", outbox::count());
  } else {
    char response[320];
    uint32_t uploadTimeout;
    if (liveLoop) {
      uploadTimeout = atMost(UPLOAD_TIMEOUT_MS, static_cast<uint32_t>(LIVE_REPORT_INTERVAL_MS));
    } else {
      // Bound the upload by what is left of the wake. The 20 s floor still gives
      // an almost spent budget one try instead of no upload at all.
      uploadTimeout = budgetRemainingMs(15000);
      if (uploadTimeout < 20000) uploadTimeout = 20000;
      if (uploadTimeout > UPLOAD_TIMEOUT_MS) uploadTimeout = UPLOAD_TIMEOUT_MS;
    }
    const HttpResult http = modemHttpPostJson(modem, ingestUrl, body, response,
                                              sizeof(response), uploadTimeout);
    if (http.ok) {
      outcome.sent = true;
      uploadFailures = 0;
      outcome.settings = parseServerSettings(response);
      if (outcome.settings.received) {
        const int requested = clampInterval(outcome.settings.intervalMinutes);
        if (requested != interval) {
          LOGF("[upload] interval changed to %d min\n", requested);
          interval = requested;
          saveInterval(interval);  // only on change: flash has a finite write budget
        }
      }
      if (outcome.settings.alertHours > 0) {
        LOGF("[upload] ok (HTTP %d), stale alert after %d h\n", http.status,
             outcome.settings.alertHours);
      } else {
        LOGF("[upload] ok (HTTP %d)\n", http.status);
      }
    } else {
      ++uploadFailures;
      LOGF("[upload] failed: %s (%u in a row)\n", http.error, uploadFailures);
      if (response[0] != '\0') LOGF("[upload] server said: %s\n", response);
      if (outbox::push(body)) LOGF("[outbox] saved report, %d waiting\n", outbox::count());
    }
  }
  return outcome;
}

// Called from the live loop after a failed upload. One error can be transient,
// so this runs from the second failure on. Every fourth failure in a row also
// resets the modem, which recovers a wedged HTTP stack without a power cycle.
static void recoverLiveNetwork() {
  if (uploadFailures >= 4 && uploadFailures % 4 == 0) {
    LOGF("[live] modem reset after %u failed uploads\n",
         static_cast<unsigned>(uploadFailures));
    board::modemHardReset();
    if (!cellular::bringUp(modem, gnss, modemSerial, modemIsOff, MODEM_READY_TIMEOUT_MS)) {
      LOGF("[live] modem did not answer after reset\n");
      return;
    }
    cellular::configure(modem);
  }

  LOGF("[live] checking network registration and data\n");
  if (!cellular::waitForRegistration(modem, gnss, NETWORK_TIMEOUT_MS)) {
    LOGF("[live] network registration failed\n");
    return;
  }
  if (!cellular::waitForPacketAttach(modem, gnss, PACKET_ATTACH_TIMEOUT_MS)) {
    LOGF("[live] packet attach failed\n");
    return;
  }
  LOGF("[live] network check ok\n");
}

// ---------------------------------------------------------------------------
// Sleep
// ---------------------------------------------------------------------------

// `modemUp` says the modem answered AT this wake. The 3 s PWRKEY pulse is only
// safe then: on a modem that is already off it would switch it back on and the
// pack would power the radio until the next check-in.
static void goToSleep(int minutes, bool modemUp, bool afterLive) {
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

  uint32_t sleepMs = static_cast<uint32_t>(minutes) * 60000UL;
  if (!afterLive) {
    // Count the interval from the start of this wake, so check-ins stay on
    // schedule at short intervals. Keep at least 10 s of sleep.
    const uint32_t awakeMs = millis() - wakeStartedAt;
    sleepMs = sleepMs > awakeMs + 10000UL ? sleepMs - awakeMs : 10000UL;
  }
  LOGF("[sleep] %d min\n", minutes);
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
      Serial.printf("in view=%d, peak signal=%d dB-Hz, antenna=%s\n", fix.satellitesInView,
                    fix.peakSnr, gnssAntennaLabel(fix));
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

    const uint32_t registrationTimeout = atMost(NETWORK_TIMEOUT_MS, budgetRemainingMs(30000));
    networkUp =
        registrationTimeout > 0 && cellular::waitForRegistration(modem, gnss, registrationTimeout);
    if (networkUp) {
      const uint32_t attachTimeout = atMost(PACKET_ATTACH_TIMEOUT_MS, budgetRemainingMs(25000));
      networkUp =
          attachTimeout > 0 && cellular::waitForPacketAttach(modem, gnss, attachTimeout);
    }
    // Read the signal after registration and attach; before that the modem
    // usually answers 99 (unknown) and the row would have no RSSI.
    if (networkUp) rssi = cellular::readRssi(modem);
    LOGF("[modem] data network=%s, rssi %d dBm\n", networkUp ? "up" : "down", rssi);
  } else {
    LOGF("[modem] unavailable this wake\n");
  }

  waitForFix();
  const uint32_t initialReportAt = millis();
  const PublishOutcome initial =
      publishReport(ingestUrl, uploadConfigured, networkUp, interval, rssi, false);

  if (initial.sent) {
    if (initial.settings.received) {
      liveSeconds = initial.settings.liveSeconds > 0 ? initial.settings.liveSeconds : 0;
      liveAlways = initial.settings.liveAlways;
    }
    // Send older saved reports only after this wake's report went through, so
    // the newest position and the current settings are never delayed by a backlog.
    if (outbox::count() > 0) sendOutbox(ingestUrl, kOutboxSendsPerWake, true);
  }

  bool liveEnded = false;
  const uint32_t liveIntervalMs = static_cast<uint32_t>(LIVE_REPORT_INTERVAL_MS);
  if (liveActive(liveAlways, liveSeconds)) {
    liveEnded = true;
    LOGF("[live] staying awake, one report every %u s\n", static_cast<unsigned>(liveIntervalMs / 1000UL));
    if (liveAlways) {
      LOGF("[live] on until an interval email arrives\n");
    } else {
      LOGF("[live] on, %d s left\n", liveSeconds);
    }

    uint32_t liveDeadlineMs = liveDeadlineAt(millis(), liveSeconds);
    uint32_t nextReportAt = liveNextReportAt(initialReportAt, millis(), liveIntervalMs);

    while (liveActive(liveAlways, liveSeconds)) {
      // Wait for the next minute, or for a timed live window to expire. Keep
      // reading NMEA so the GPS fix stays current and ready.
      const uint32_t wakeAt = liveWakeAt(nextReportAt, liveAlways, liveSeconds, liveDeadlineMs);
      while (static_cast<int32_t>(millis() - wakeAt) < 0) {
        gnss.poll();
        delay(20);
      }

      if (liveWindowExpired(liveAlways, liveSeconds, liveDeadlineMs, millis())) {
        LOGF("[live] timed window ended\n");
        break;
      }

      if (networkUp) {
        const int newRssi = cellular::readRssi(modem);
        if (newRssi > -120) rssi = newRssi;
      }
      const uint32_t cycleStartedAt = millis();
      const PublishOutcome outcome =
          publishReport(ingestUrl, uploadConfigured, networkUp, interval, rssi, true);

      if (outcome.sent) {
        if (outbox::count() > 0) sendOutbox(ingestUrl, 1, false);
        if (outcome.settings.received) {
          liveAlways = outcome.settings.liveAlways;
          liveSeconds = outcome.settings.liveSeconds > 0 ? outcome.settings.liveSeconds : 0;
          if (liveAlways) {
            liveDeadlineMs = 0;
            LOGF("[live] on until an interval email arrives\n");
          } else if (liveSeconds > 0) {
            liveDeadlineMs = liveDeadlineAt(millis(), liveSeconds);
            LOGF("[live] on, %d s left\n", liveSeconds);
          } else {
            liveDeadlineMs = 0;
            LOGF("[live] off\n");
            break;
          }
        }
      } else if (uploadFailures >= 2) {
        recoverLiveNetwork();
      }

      if (liveWindowExpired(liveAlways, liveSeconds, liveDeadlineMs, millis())) {
        LOGF("[live] timed window ended\n");
        break;
      }

      nextReportAt = liveNextReportAt(cycleStartedAt, millis(), liveIntervalMs);
    }
  }

  goToSleep(interval, modemUp, liveEnded);
}

void loop() {
  // Never reached: setup() stays awake in live mode or deep sleeps otherwise.
}
