// host_tests.cpp - checks the hardware-independent firmware helpers on a
// laptop, using sentences and server replies captured from the real devices.
//
//   clang++ -std=c++17 -Wall -Wextra -O2 -o /tmp/host_tests firmware/test/host_tests.cpp
//   /tmp/host_tests

#include <cmath>
#include <cstdio>
#include <cstring>

#include "../tracker/battery.h"
#include "../tracker/ingest_url.h"
#include "../tracker/iso8601.h"
#include "../tracker/json_util.h"
#include "../tracker/live_policy.h"
#include "../tracker/nmea.h"
#include "../tracker/outbox_ring.h"
#include "../tracker/report_json.h"

static int failures = 0;

static void check(bool condition, const char *what) {
  if (condition) {
    std::printf("ok   - %s\n", what);
  } else {
    std::printf("FAIL - %s\n", what);
    ++failures;
  }
}

static void checkNear(double actual, double expected, double tolerance, const char *what) {
  const bool ok = std::fabs(actual - expected) <= tolerance;
  if (!ok) std::printf("       got %.9f, wanted %.9f +/- %g\n", actual, expected, tolerance);
  check(ok, what);
}

static void checkText(const char *actual, const char *expected, const char *what) {
  const bool ok = std::strcmp(actual, expected) == 0;
  if (!ok) std::printf("       got:  %s\n       want: %s\n", actual, expected);
  check(ok, what);
}

int main() {
  // --- NMEA ---------------------------------------------------------------
  GnssFix fix;
  check(nmeaParseSentence("$GNGGA,183207.00,3723.2475,N,12201.5000,W,1,09,0.9,12.5,M,-32.1,M,,*70",
                          fix),
        "GGA sentence accepted");
  check(fix.locationValid, "GGA marks a valid fix");
  checkNear(fix.lat, 37.3874583333, 1e-7, "latitude converted from ddmm.mmmm");
  checkNear(fix.lon, -122.025, 1e-9, "longitude converted and west negated");
  check(fix.satellites == 9, "satellite count");
  checkNear(fix.hdop, 0.9, 1e-6, "hdop");
  checkNear(fix.altitudeM, 12.5, 1e-6, "altitude");
  check(fix.fixQuality == 1, "fix quality");

  check(nmeaParseSentence("$GNRMC,183207.00,A,3723.2475,N,12201.5000,W,1.944,88.0,041226,,,A*62",
                          fix),
        "RMC sentence accepted");
  check(fix.timeValid, "RMC provides date and time");
  check(fix.year == 2026 && fix.month == 12 && fix.day == 4, "RMC date parsed");
  check(fix.hour == 18 && fix.minute == 32 && fix.second == 7, "RMC time parsed");
  checkNear(fix.speedKph, 3.6003, 0.001, "knots converted to km/h");
  checkNear(fix.courseDeg, 88.0, 1e-6, "course parsed");

  GnssFix rejected;
  check(!nmeaParseSentence(
            "$GNGGA,183207.00,3723.2475,N,12201.5000,W,1,09,0.9,12.5,M,-32.1,M,,*00", rejected),
        "bad checksum rejected");
  check(!rejected.locationValid, "rejected sentence leaves no fix");

  GnssFix noChecksum;
  check(nmeaParseSentence("$GPGGA,183207.00,3723.2475,N,12201.5000,W,1,09,0.9,12.5,M,-32.1,M,,",
                          noChecksum),
        "sentence without a checksum still parsed");

  check(nmeaParseSentence("$GNGGA,183210.00,,,,,0,00,99.9,,,,,,*48", fix),
        "no-fix GGA accepted");
  check(!fix.locationValid, "no-fix GGA clears the fix");
  check(nmeaParseSentence("$GNRMC,183210.00,V,,,,,,,041226,,,N*69", fix), "void RMC accepted");
  check(!fix.locationValid, "void RMC leaves no fix");
  check(!nmeaParseSentence("hello, world", fix), "plain text rejected");
  check(!nmeaParseSentence("$GNVTG,,T,,M,0.0,N,0.0,K,A*00", fix), "unsupported sentence ignored");

  // Real GSV and TXT sentences from the L76K on this board (weak indoor sky).
  check(nmeaParseSentence("$GPGSV,3,1,10,05,54,041,08,11,13,094,,15,48,164,23,18,40,302,27,0*63",
                          fix),
        "GSV sentence accepted");
  check(fix.satellitesInView == 10 && fix.peakSnr == 27,
        "satellites in view and peak signal read from GSV");
  check(nmeaParseSentence("$GLGSV,1,1,01,70,,,29,0*74", fix), "GLONASS GSV accepted");
  check(fix.satellitesInView == 11 && fix.peakSnr == 29,
        "in-view total adds each constellation and keeps the highest signal");
  check(nmeaParseSentence("$GPTXT,01,01,01,ANTENNA OK*35", fix), "TXT sentence accepted");
  checkText(fix.antenna, "OK", "antenna status read from TXT");
  check(nmeaParseSentence("$GPTXT,01,01,01,ANTENNA OPEN", fix), "TXT without checksum accepted");
  checkText(fix.antenna, "OPEN", "antenna open status read");

  // --- Battery ------------------------------------------------------------
  BatteryReading battery = batteryFromAdcMillivolts(2100);  // 2.1 V at the pin
  check(battery.valid, "a 4.2 V pack is plausible");
  check(battery.percent == 100, "4.2 V reads 100%");
  checkNear(battery.volts, 4.2, 1e-4, "divider doubles the ADC reading");

  battery = batteryFromAdcMillivolts(1990);  // 3.98 V
  check(battery.valid && battery.percent >= 74 && battery.percent <= 82, "3.98 V reads about 78%");

  battery = batteryFromAdcMillivolts(1600);  // 3.2 V
  check(battery.valid && battery.percent == 0, "3.2 V reads 0%");

  check(!batteryFromAdcMillivolts(0).valid, "no pack reads as invalid");
  check(!batteryFromAdcMillivolts(2500).valid, "5.0 V is out of range");

  // --- Timestamp ----------------------------------------------------------
  char stamp[24];
  check(formatIso8601Utc(stamp, sizeof(stamp), 2026, 12, 4, 18, 23, 7), "timestamp formatted");
  checkText(stamp, "2026-12-04T18:23:07Z", "timestamp text is ISO 8601 UTC");
  check(!formatIso8601Utc(stamp, sizeof(stamp), 2026, 13, 4, 18, 23, 7), "month 13 rejected");
  check(!formatIso8601Utc(stamp, sizeof(stamp), 2026, 12, 4, 24, 0, 0), "hour 24 rejected");
  char tiny[10];
  check(!formatIso8601Utc(tiny, sizeof(tiny), 2026, 12, 4, 18, 23, 7), "small buffer refused");

  // --- Server reply (this exact text came out of Postgres) ----------------
  const char *reply =
      "{\"interval_minutes\":60,\"alert_hours\":24,\"server_time\":\"2026-12-04T16:16:02Z\"}";
  long number = 0;
  check(jsonGetInt(reply, "interval_minutes", number) && number == 60, "reads interval_minutes");
  check(jsonGetInt(reply, "alert_hours", number) && number == 24, "reads alert_hours");
  ServerSettings settings = parseServerSettings(reply);
  check(settings.received && settings.intervalMinutes == 60 && settings.alertHours == 24,
        "server reply parsed for the device");

  settings = parseServerSettings("{ \"interval_minutes\" : 7 }");
  check(settings.received && settings.intervalMinutes == 7, "spaces in the JSON tolerated");

  settings = parseServerSettings(
      "{\"interval_minutes\":5,\"alert_hours\":24,\"live_seconds\":1710}");
  check(settings.received && settings.liveSeconds == 1710 && !settings.liveAlways,
        "live_seconds read for a timed live window");

  settings = parseServerSettings(
      "{\"interval_minutes\":5,\"alert_hours\":24,\"live_seconds\":0,"
      "\"live_always\":true}");
  check(settings.received && settings.liveSeconds == 0 && settings.liveAlways,
        "continuous live is read from the flag, not a large number");

  settings = parseServerSettings("{\"interval_minutes\":5,\"alert_hours\":24}");
  check(settings.received && settings.liveSeconds == 0 && !settings.liveAlways,
        "a reply without live fields means live off");

  bool flag = false;
  check(jsonGetBool("{\"live_always\":true}", "live_always", flag) && flag,
        "reads a true JSON flag");
  check(jsonGetBool("{\"live_always\":false}", "live_always", flag) && !flag,
        "reads a false JSON flag");
  check(!jsonGetBool("{\"live_seconds\":5}", "live_always", flag),
        "a missing JSON flag is not read");

  settings = parseServerSettings("{\"error\":\"nope\"}");
  check(!settings.received, "a reply without settings is not accepted");

  // --- Live timing rules ------------------------------------------------
  check(liveActive(true, 0) && liveActive(false, 10) && !liveActive(false, 0),
        "live is active with continuous or timed state");
  check(liveDeadlineAt(1000, 60) == 61000 && liveDeadlineAt(1000, 0) == 0,
        "timed live deadline computed from seconds left");
  check(!liveWindowExpired(false, 60, 61000, 60999) &&
            liveWindowExpired(false, 60, 61000, 61000),
        "timed live expires at its deadline");
  check(!liveWindowExpired(true, 60, 61000, 999999),
        "continuous live never expires on the timed deadline");
  check(!liveWindowExpired(false, 0, 0, 999999), "live off has no expiry");
  check(liveWakeAt(60000, true, 60, 30000) == 60000,
        "continuous live wakes for the next report, not the deadline");
  check(liveWakeAt(60000, false, 60, 30000) == 30000 &&
            liveWakeAt(30000, false, 60, 60000) == 30000,
        "timed live wakes at the deadline or the next report, whichever is first");
  check(liveNextReportAt(1000, 5000, 60000) == 61000,
        "next live report stays on the 60 s cadence");
  check(liveNextReportAt(1000, 65000, 60000) == 125000,
        "an overrun live cycle resyncs to one minute from now");
  check(liveNextReportAt(0xFFFFFF00u, 0xFFFFFFF0u, 60000UL) == 0x0000E960u,
        "live cadence handles millis() rollover");
  check(!liveWindowExpired(false, 60, 0x00000100u, 0xFFFFFFF0u) &&
            liveWindowExpired(false, 60, 0x00000100u, 0x00000100u),
        "timed live deadline handles millis() rollover");

  // --- Report body --------------------------------------------------------
  ReportSample sample;
  sample.device = "tracker";
  sample.fixValid = true;
  sample.lat = 37.123456;
  sample.lon = -122.5;
  sample.altitudeM = 12.5f;
  sample.speedKph = 3.2f;
  sample.courseDeg = 88.0f;
  sample.hdop = 0.9f;
  sample.satellites = 9;
  sample.batteryVolts = 4.02f;
  sample.batteryPercent = 78;
  sample.rssiDbm = -71;
  sample.recordedAt = "2026-12-04T18:23:07Z";

  char body[320];
  const size_t bodyLength = buildReportJson(body, sizeof(body), sample);
  check(bodyLength > 0, "report body built");
  check(bodyLength == std::strlen(body), "reported length matches the text");
  checkText(body,
            "{\"device\":\"tracker\",\"fix\":true,\"lat\":37.123456,\"lon\":-122.500000,"
            "\"alt\":12.5,\"speed\":3.2,\"course\":88,\"hdop\":0.9,\"sats\":9,"
            "\"battery_v\":4.02,\"battery_pct\":78,\"rssi\":-71,"
            "\"reported_at\":\"2026-12-04T18:23:07Z\"}",
            "report body is exactly the shape report() expects");

  ReportSample noFix;
  noFix.batteryVolts = 3.9f;
  noFix.batteryPercent = 55;
  buildReportJson(body, sizeof(body), noFix);
  checkText(body, "{\"device\":\"tracker\",\"fix\":false,\"battery_v\":3.90,\"battery_pct\":55}",
            "no-fix body omits position but keeps battery");

  ReportSample bare;
  buildReportJson(body, sizeof(body), bare);
  checkText(body, "{\"device\":\"tracker\",\"fix\":false}", "unknown battery is omitted");

  char tooSmall[20];
  check(buildReportJson(tooSmall, sizeof(tooSmall), sample) == 0, "small buffer refused");

  // --- Ingest URL ---------------------------------------------------------
  char url[256];
  check(buildIngestUrl(url, sizeof(url), "https://abc.supabase.co/rest/v1/rpc/report",
                       "sb_publishable_x"),
        "ingest URL built");
  checkText(url, "https://abc.supabase.co/rest/v1/rpc/report?apikey=sb_publishable_x",
            "key appended with a question mark");
  check(buildIngestUrl(url, sizeof(url), "https://abc.supabase.co/rest/v1/rpc/report?select=1",
                       "k"),
        "ingest URL with an existing query built");
  checkText(url, "https://abc.supabase.co/rest/v1/rpc/report?select=1&apikey=k",
            "existing query gets an ampersand");
  check(!buildIngestUrl(url, sizeof(url), "", "k"), "empty base refused");
  check(!buildIngestUrl(url, sizeof(url), "https://abc.supabase.co/x", ""), "empty key refused");
  char tinyUrl[24];
  check(!buildIngestUrl(tinyUrl, sizeof(tinyUrl), "https://abc.supabase.co/rest/v1/rpc/report",
                        "k"),
        "small URL buffer refused");

  // --- Saved-report ring --------------------------------------------------
  OutboxRing ring;
  bool dropped = false;
  check(ring.count == 0 && outboxPeekSlot(ring, 8) == 0, "empty ring starts at slot 0");
  for (int i = 0; i < 8; ++i) {
    check(outboxPushSlot(ring, 8, dropped) == i && !dropped, "ring fills in order");
  }
  check(ring.count == 8 && ring.head == 0, "full ring has eight reports");
  check(outboxPushSlot(ring, 8, dropped) == 0 && dropped, "ninth report reuses the oldest slot");
  check(ring.count == 8 && ring.head == 1 && outboxPeekSlot(ring, 8) == 1,
        "oldest report advances after overwrite");
  check(outboxPopSlot(ring, 8) == 1 && ring.count == 7 && ring.head == 2,
        "pop returns and removes the oldest");
  for (int i = 0; i < 7; ++i) (void)outboxPopSlot(ring, 8);
  check(ring.count == 0 && outboxPopSlot(ring, 8) == -1, "pop on an empty ring returns -1");

  OutboxRing wrapped;
  wrapped.head = 6;
  for (int i = 0; i < 4; ++i) (void)outboxPushSlot(wrapped, 8, dropped);
  check(wrapped.count == 4 && wrapped.head == 6 && outboxPeekSlot(wrapped, 8) == 6,
        "ring wraps around the end of the slots");
  bool wrappedOrder = true;
  for (int i = 0; i < 4; ++i) {
    wrappedOrder = (outboxPopSlot(wrapped, 8) == (6 + i) % 8) && wrappedOrder;
  }
  check(wrappedOrder, "wrapped pop order");

  OutboxRing bad;
  bad.head = -3;
  bad.count = 99;
  check(outboxSlotOf(bad.head, 8) == 5 && outboxClampCount(bad.count, 8) == 8,
        "invalid saved values are clamped");

  std::printf(failures == 0 ? "\nALL HOST TESTS PASSED\n" : "\n%d HOST TEST(S) FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
