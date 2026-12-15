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
#include "../tracker/nmea.h"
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

  std::printf(failures == 0 ? "\nALL HOST TESTS PASSED\n" : "\n%d HOST TEST(S) FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
