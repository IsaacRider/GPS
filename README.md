# Battery GPS tracker, controlled by email

A LILYGO T-A7670G R2 that wakes on a timer, fixes its position with GPS, uploads
that to Supabase over LTE, and goes back to sleep. A new tracker starts in live
tracking: it stays awake and saves a new position every minute until you end
live with an interval. Email `locate` to ask where it is, `interval 15` to
change the check-in rate (any whole number from 5 minutes to one day), and
`live` for a 30-minute live window later.

For the complete parts list, wiring, assembly steps, and 3D-print box files,
see [BUILD.md](BUILD.md). The box print file is
[`hardware/box/gps_tracker_box.3mf`](hardware/box/gps_tracker_box.3mf).

This repository contains the build guide and the software:

```
BUILD.md                 Parts list, wiring, assembly steps, and box files
hardware/box/            3MF box file, preview, and generator script
firmware/tracker/        Arduino sketch for the board (no extra libraries)
supabase/schema.sql      Database tables, access rules, and the ingest function
apps_script/             Google Apps Script: email commands and the 24 h alert
firmware/test/           Host-side tests for the GPS parser, battery and JSON
```

Everything was compiled against the ESP32 core 2.0.17 that is already installed,
and the database script was executed against a real PostgreSQL 19 instance.

---

## 1. What you still have to do

The software is done. What is left is the hardware and the two online services:

1. Run the GPS check (section 5) and confirm a fix.
2. Check the battery polarity with the multimeter, connect it, charge it.
3. Create the Supabase project and run `supabase/schema.sql` (section 3).
4. Optional: set up the Google Apps Script for email commands and alerts
   (section 4). You can test uploads and live mode in Supabase first.
5. Copy `firmware/tracker/secrets.example.h` to `firmware/tracker/secrets.h`,
   fill in your URL/key, and flash it (section 6).
6. Walk the end-to-end checklist (section 7), then box it up.

---

## 2. How the pieces fit together

```
   every wake                                    every minute / every hour
┌──────────────────┐   HTTPS POST   ┌───────────┐   REST    ┌──────────────┐
│ tracker firmware │ ─────────────► │ Supabase  │ ◄──────── │ Google Apps  │
│ ESP32+A7670+L76K │  report(...)   │ locations │  reads    │ Script       │
└──────────────────┘                │ settings  │  writes   │ (your Gmail) │
        ▲                           └───────────┘           └──────┬───────┘
        │                sleeps until the interval it was told     │
        └─────────────────────────── you ─────── email: locate ────┘
```

* The first HTTP request of a wake inserts a row **and** returns the current
  settings, so the device learns a new interval or live state in the same round
  trip. If that request fails or there is no network, the report is saved and
  later wakes send up to three saved reports after the new one.
* `locations` keeps one row per wake or live report, including rows where the
  GPS had no fix (`fix_valid = false`). Those rows have `lat` and `lon` NULL on purpose; the
  time, battery and signal fields are still stored. The email "locate" uses the
  newest row with a valid fix, and the battery from the newest row of any kind.
* `settings` is a single row. `interval_minutes` is the rate the device uses
  when live is off: any whole number of minutes from 5 to 1440 (one day), 5 by
  default while you test. Change it by email or in the Supabase table editor
  (both end live tracking); `alert_hours` is when the stale alert fires and is
  edited in the table editor.
* Live tracking has two forms. A new project starts with `settings.live_always`
  true: the tracker stays awake with the modem and GPS on and sends a report
  every minute until you change the interval or turn live off. An email
  `live 60` instead stores a request in `settings.live_request_minutes`; the
  next `report()` turns it into `settings.live_until` and returns the seconds
  left. While either form is on the device stays awake and sends every minute.
  When the time passes, or you turn live off or change the interval, the next
  reply says zero and the normal sleep schedule resumes. A request survives a
  long interval, and a lost reply cannot leave live on by accident.
* If there is no data network or the upload fails, the report is saved in flash.
  The next wake that reaches Supabase sends the new report first, then up to three
  saved reports. The queue keeps the newest 8 reports and drops the oldest when
  it is full. The cached interval keeps the schedule while the network is down.
  Google Apps Script is not needed for uploads or live tracking. Without it,
  use the Supabase table editor to check rows and change settings (section 4).
  If Apps Script is down, uploads and the stored locations are not affected.

The interval counts from the start of one wake to the start of the next, so a
5-minute setting gives a position about every 5 minutes, not 5 minutes plus the
time the wake took. Interval changes take effect at the next wake, exactly as
your notes describe. The firmware also caches the interval in flash, so a failed
upload does not change the schedule.

---

## 3. Supabase

1. Create a free project at <https://supabase.com>. Wait until it finishes
   provisioning.
2. Open **SQL Editor → New query**, paste all of `supabase/schema.sql`, and run
   it. It is safe to run more than once.
3. Go to **Project Settings → API** and copy:
   * **Project URL** — looks like `https://abcdefghijklmnop.supabase.co`
   * **Publishable key** (`sb_publishable_...`) — this goes into the firmware.
     The older **anon** key works here too.
   * **Secret key** (`sb_secret_...`, or the older **service_role** key) — this
     goes into the Apps Script only. Never put it in the firmware.

The URL and publishable key go in `firmware/tracker/secrets.h` (ignored by git).
The secret key goes only in Apps Script properties.

The schema creates two tables, one function and one trigger, and turns on row
level security:

| Object | Purpose |
| --- | --- |
| `public.locations` | One row per report: time, position, quality, battery, signal |
| `public.settings` | One row: interval, alert limit, alert state, last report, live state |
| `public.report(...)` | The device's only entry point: insert + return settings |
| `public.settings_interval_change()` | Trigger: an interval change in the table editor ends live tracking |

The publishable key can call `report()` and nothing else: it cannot read your
location history and cannot change the settings. The secret key bypasses those
rules, which is why it only lives in Google's servers.

If you ran an older copy of this file before, this run adds the live columns and
starts live tracking. Email `interval 5` (or any rate) to stop it.

### Test the database before touching the firmware

Replace both placeholders and run this from the terminal:

```bash
curl -sS -X POST \
  'https://<project-ref>.supabase.co/rest/v1/rpc/report?apikey=<publishable-key>' \
  -H 'Content-Type: application/json' \
  -d '{"device":"curl-test","fix":false,"battery_v":4.01,"battery_pct":77}'
```

A `200` with
`{"interval_minutes": 5, "alert_hours": 24, "live_seconds": 0, "live_always": true, "server_time": "..."}`
means the firmware will work. `live_always: true` says the project is in live
tracking, which is how a new tracker starts. The `curl-test` row does not change
that. Check that a row appeared in **Table Editor → locations**, then delete the
test row.

---

## 4. Google Apps Script

You can test the tracker before you set up Apps Script. The board uploads
directly to Supabase and follows the `settings` row. Only the email commands and
the stale-alert email need Apps Script. Without it, view rows in **Table Editor
→ locations**, and change settings in **Table Editor → settings**:
`interval_minutes` (changing it ends live), `live_always` (`true` = live), and
`alert_hours` (24 = one day). The board reads table edits at its next report.

1. Go to <https://script.google.com> → **New project**.
2. Replace the contents of `Code.gs` with `apps_script/Code.gs`.
3. Add two more files (**+ → Script**) named `Supabase` and `Alerts`, and paste
   `apps_script/Supabase.gs` and `apps_script/Alerts.gs`.
4. Show the manifest: **Project Settings → “Show appsscript.json manifest file in
   editor”**, then replace `appsscript.json` with `apps_script/appsscript.json`.
5. **Project Settings → Script properties → Add script property** (five rows; the last two are optional):

| Property | Value |
| --- | --- |
| `SUPABASE_URL` | `https://abcdefghijklmnop.supabase.co` (no trailing slash) |
| `SUPABASE_SECRET_KEY` | the **secret** key from step 3 |
| `ALLOWED_EMAIL` | your Gmail address — the only sender that can command it |
| `DEVICE_LABEL` | optional, e.g. `the car tracker`; used in emails |
| `BATTERY_CAPACITY_MAH` | optional, your pack's capacity for the "battery life" estimate; `6000` if unset |

6. In the editor, choose the function `runSetup` and press **Run**. Approve the
   permissions Google asks for. The log should say the Supabase connection
   worked and that both triggers were installed.
7. Test: email yourself a message with the subject `locate`. Within about a
   minute you get a reply (it will say no location has been saved yet until the
   tracker has uploaded once).

`runSetup` installs a one-minute trigger for `processCommands` and an hourly
trigger for `hourlyCheck`. If you ever see duplicate replies, run `runSetup`
again: it removes the old triggers first.

### Commands

| Email subject | What happens |
| --- | --- |
| `locate` | Reply with the exact coordinates, a Google Maps link, the age of the fix, satellite/HDOP quality, the battery level and a rough estimate of the battery life. It never wakes the tracker. |
| `interval 15` | Sets the check-in interval to 15 minutes and ends live tracking. Any whole number from 5 to 1440 works, and `15m`, `2h` and `1d` work too. |
| `live` | Live tracking for 30 minutes, starting at the next check-in: a new position every minute. `live 60` gives an hour, `live off` stops it. A new tracker is already live until you email an interval. |
| anything else | Ignored, unless the subject starts with `interval` or `live`, in which case you get a one-line usage reminder. |

Only mail from `ALLOWED_EMAIL` is considered, so a forwarded or spoofed message
cannot move the goalposts.

### Alerts

`hourlyCheck` compares the newest valid fix with `alert_hours` (default 24):

* no fix for longer than the limit **and** no alert outstanding → one email with
  the last known location, then `alert_active = true`;
* a fix arrives while an alert is outstanding → one “back online” email and
  `alert_active = false`.

Because the state lives in the database, a missed or repeated trigger cannot
send duplicates. It sends at most one alert until the tracker recovers, rather
than one per day — quieter, and it still tells you when it comes back.

### Live tracking

A new tracker starts in live tracking (`settings.live_always = true`) and stays
there until you change the interval or turn live off. That is the default for
testing: flash the board, power it, and it sends a new row about every minute.
While live is on, the board stays awake and keeps the modem and GPS on; it does
not deep sleep. Email `interval 30` (or any rate) to stop live and use that rate,
or email `live off` to stop live and keep the current rate. In the table editor,
changing `interval_minutes` ends live, or set `live_always` to false. The live
default belongs to the project, not the board: a second board on the same
project follows the same setting.

Later, email `live` for 30 minutes, `live 60` for an hour, or `live off` to stop.
A timed window starts at the next check-in, whenever that is, so it works at any
interval — even once a day. The database holds the end time, so the device stops
by itself even if your email fails.

If no network is available on a normal wake, that wake falls back to the normal
interval. A live loop that loses the network keeps trying every minute until the
server answers again; a timed live window still ends at its end time. The next
successful check-in picks a pending window up again if time is left; email
`live` for a fresh one if it ran out.

---

## 5. GPS check (do this first)

The firmware has a bench-test mode so you test the exact parser the tracker uses.

1. In `firmware/tracker/config.h` set `#define GPS_SELF_TEST 1`.
2. Open `firmware/tracker/tracker.ino` in Arduino IDE 2.3.11.
   Board: **ESP32 Dev Module**, port: your `/dev/cu.usbserial-...`, upload speed
   **115200**.
3. Upload, open **Tools → Serial Monitor** at **115200**.
4. Put the board by a window or outside, GPS antenna facing up. You should see
   raw `$GNGGA...` / `$GNRMC...` lines immediately, then within 30–60 s:

```
FIX 37.387458, -122.025000  sats=9 hdop=0.9 alt=12.5m speed=0.0 km/h
in view=14, peak signal=39 dB-Hz, antenna=OK
battery 4.01 V (79%)
```

If there are no `$` lines at all, the receiver is not talking (section 9).
`antenna=OK` means the L76K sees a working antenna. `in view` is the number of
satellites the receiver hears, and `peak signal` is the strongest signal seen so
far in dB-Hz (above about 30 dB-Hz is a clear view of the sky). If `antenna=OK`
but the peak signal stays below about 30 dB-Hz, the board is indoors or covered:
move it outside or to a window, antenna face up. Set `GPS_SELF_TEST` back to `0`
when you are done; that sketch never uploads or sleeps.

---

## 6. Firmware

Copy `firmware/tracker/secrets.example.h` to `firmware/tracker/secrets.h` and
fill it in:

```c
#define CELLULAR_APN "hologram"                      // Hologram Hyper
#define SUPABASE_INGEST_URL "https://<ref>.supabase.co/rest/v1/rpc/report"
#define SUPABASE_KEY "sb_publishable_..."            // publishable/anon key
#define DEVICE_NAME "tracker"                        // label stored with each row
```

`secrets.h` is listed in `.gitignore`, so your URL and key stay out of the
repository. `config.h` keeps the placeholders and is safe to commit. If
`secrets.h` is missing, the firmware builds with the placeholders and skips the
upload.

The firmware appends `?apikey=<SUPABASE_KEY>` to that URL itself, because the
modem's HTTP client cannot send custom headers; PostgREST turns the query
parameter into the `apikey` header. That is also why the `curl` test above uses
`?apikey=`.

The defaults for everything else are sensible: live tracking until you change
the interval, then a check-in every 5 minutes, a 24 h alert, and a 90 s GPS
timeout. In live mode the board stays awake and sends a report every minute. In
normal mode it switches the modem off and puts the GPS in standby between wakes.
For short intervals the wake ceiling shrinks too (the interval minus one minute),
so a slow wake cannot run into the next check-in. Change the rate later by email
(`interval 30`) or in the Supabase table editor; 5 minutes is the shortest and
1440 (one day) the longest.

The modem is set to LTE-only mode. Automatic operator selection fails on some
SIMs, so after a 10 s automatic try the firmware selects T-Mobile US LTE
(`310260`) and then AT&T US LTE (`310410`) directly. For another carrier, change
`LTE_FALLBACK_PLMN_1`, `LTE_FALLBACK_PLMN_2` and the matching
`LTE_FALLBACK_NAME_1`, `LTE_FALLBACK_NAME_2` in `config.h`. After
registration the firmware attaches to packet data and activates context 1
before it starts the upload.

No libraries to install: the sketch uses only the ESP32 core (UART, `Preferences`
for the cached interval, `esp_sleep` for deep sleep, the ADC). That also means
the “do not update libraries” warning cannot break this build — but keep the
ESP32 core at 2.0.17, which is what it was compiled and tested against.

Upload, then open the Serial Monitor at 115200. A healthy wake looks like:

```
[tracker] wake #1 (power-on), battery 4.01 V (79%)
[config] check-in every 5 min
[modem] ready in 6.4 s
[modem] SIM ready
[modem] auto selection failed; trying T-Mobile LTE (310260)
[modem] registered on T-Mobile LTE
[modem] data network=up, rssi -71 dBm
[gps] fix=yes sats=8 hdop=0.9, 14 in view, antenna OK
[gps] 37.387458, -122.025000
[report] {"device":"tracker","fix":true,"lat":37.387458,"lon":-122.025000,"alt":12.5,"speed":0.0,"course":0,"hdop":0.9,"sats":8,"battery_v":4.01,"battery_pct":79,"rssi":-71,"reported_at":"2026-12-04T18:23:07Z"}
[upload] ok (HTTP 200), stale alert after 24 h
[live] staying awake, one report every 60 s
[live] on until an interval email arrives
```

The first boot after flashing reports `power-on`; later wakes report `timer`.
A new tracker starts in live tracking, which is why the log above ends with
`[live] staying awake, one report every 60 s`. The board keeps the modem and GPS
on and repeats the report every minute. Change the interval (or turn live off)
and the next reply logs `[live] off`; the board then switches the modem off,
puts the GPS in standby and logs `[sleep] 30 min` or the rate you chose.

The `[report]` line is the exact JSON record built for that report. It is sent when
the upload succeeds, and saved in flash to send later when the network is down
or the upload fails. Position fields (`lat`, `lon`, `alt`, `speed`, `course`,
`hdop`, `sats`, and the GPS time `reported_at`) appear only when `fix=yes`;
battery voltage/percent and `rssi` appear when they were measured. If the URL or
key is still a placeholder the log says so and the upload is skipped.

---

## 7. End-to-end checklist

Do these in order; each one tests a different link in the chain.

1. **Upload** — keep USB connected and watch one wake in the Serial Monitor.
   Confirm `[upload] ok (HTTP 200)`. The Serial Monitor needs USB, so do the
   battery check on the row it writes after you unplug, not on screen.
2. **Database** — unplug USB and let one wake report. Supabase → Table Editor →
   `locations`: a new row with your coordinates, `fix_valid = true`, battery
   voltage and RSSI. The battery can read near 5 V on USB, so look at this
   battery-powered row. `settings.last_fix_at` should be recent.
3. **Live** — a new tracker starts in live tracking. Without Apps Script, watch
   Supabase → Table Editor → `locations`: a new row should appear about every
   minute, and `settings.last_report_at` should update each minute. While live
   is on, `interval_minutes` is not used; changing it would end live. If you use
   email later, `locate` says `Live: on until you email an interval`.
4. **Locate (after Google setup)** — email `locate`; the reply has the exact
   coordinates, a Maps link, the age of the fix, the battery and a rough
   battery-life estimate. Skip this step while testing without Apps Script.
5. **Interval** — email `interval 30`, or change `settings.interval_minutes` in
   the table editor. That also ends live tracking. The email reply confirms. The
   next wake logs `[sleep] 30 min` and the row after that follows 30 minutes
   later. Set the interval back to 5 for the test rate.
6. **Stale alert** — with the normal rate back, set
   `settings.alert_hours = 1` and `settings.last_fix_at` to three hours ago in
   the table editor, then run `hourlyCheck` at once from the Apps Script editor.
   You should get the alert email. Let the tracker report again (or set
   `last_fix_at` back) and run `hourlyCheck` once more: you get the “back
   online” email. Set `alert_hours` back to 24.
7. **Enclosure** — print `hardware/box/gps_tracker_box.3mf` (BUILD section 4),
   then check that the GPS antenna faces up, nothing metal is above it, the
   battery is secured, the cables are strain-relieved, and the hinged lid closes
   without pinching a wire. Then mount it.

---

## 8. Battery life and power

The savings that matter are all in the firmware: the modem is switched off
(~3 s PWRKEY pulse) and the L76K is put in standby (GPIO19 low, held through
deep sleep) before the ESP32 sleeps. Standby keeps the receiver's almanac, so
the next fix is a warm start of a few seconds instead of a 30–60 s cold start.

The shortest interval is 5 minutes; the longest is 1440 (one check a day). The default is 5 minutes while you test, so expect days of runtime, not months. The
`locate` email gives one number, from the same sums, for the normal rate — or
for the 1-minute live rate while live is on.

Live tracking keeps the board awake with the modem and GPS on, so it draws a
steady high current (well over 100 mA). A 6,000 mAh pack gives about a day or
less of live, not months. A new tracker starts live, so turn live off when the
test is done. Use live in short sessions, or with USB power.

Estimated average current, assuming a ~60 s wake at ~200 mA and ~2 mA asleep
(measure yours, section 9):

| Interval | Average | 10,000 mAh pack | Realistic 6,000 mAh pack |
| --- | --- | --- | --- |
| 1440 min (daily) | ~2.1 mA | ~6 months | ~4 months |
| 60 min | ~5.3 mA | ~2.5 months | ~1.5 months |
| 30 min | ~8.7 mA | ~1.5 months | ~3 weeks |
| 15 min | ~15 mA | ~4 weeks | ~2.5 weeks |
| 5 min | ~42 mA | ~10 days | ~6 days |

To measure the real sleep current: unplug USB, let it go to sleep, put the
multimeter in series with the battery positive (mA range) and wait for the
reading to settle. If it is much more than a few mA, check that the modem really
switched off and that the GPS is in standby; the two `#define`s
`MODEM_POWER_OFF_ON_SLEEP` and `GPS_STANDBY_ON_SLEEP` in `config.h` control them.

Battery percentage is a rough curve from the rested voltage. It reads high while
charging and sags under modem transmit bursts; the voltage in the database is the
number to trust.

---

## 9. Troubleshooting

| Symptom | Likely cause and fix |
| --- | --- |
| `[modem] unavailable this wake` | Antenna not connected, SIM not seated, or the board is on a weak USB supply. The firmware power-cycles and finally hard-resets the modem on its own. Re-run LILYGO's `ATdebug` example if it persists. |
| Modem answers but never registers | The firmware sets LTE-only mode and tries automatic selection, then T-Mobile US LTE (`310260`), then AT&T US LTE (`310410`). Check coverage, antenna and the APN (`CELLULAR_APN`; `hologram` for Hologram). If you use another carrier, change the fallback PLMNs and names in `config.h`. Confirm the SIM is active in the Hologram dashboard. |
| `[modem] SIM not ready: ...` | The message includes the modem's own answer. `+CME ERROR: 10` = no SIM detected (power off, then reseat it), `+CME ERROR: 14` = SIM busy (the firmware already retries for 10 s), `+CPIN: SIM PIN` = the SIM is PIN-locked, `+CME ERROR: 13` = SIM failure. Confirm the SIM is active in the Hologram dashboard. |
| `[upload] failed: HTTP 715` (or 714) | The modem could not resolve the host or open the connection — this is raised inside the A7670, not by Supabase. Check that the SIM has data and the URL is exact, update the modem firmware (LILYGO `docs/update_fw.md`), and separate DNS from TLS with `AT+HTTPPARA="URL","http://example.com"` followed by `AT+HTTPACTION=0`. |
| `[upload] failed: HTTP 401` | Wrong key, or a stray space/newline in `SUPABASE_KEY`. Use the publishable (or anon) key, not the secret. |
| `[upload] failed: HTTP 404` | Wrong URL path (must end in `/rest/v1/rpc/report`) or the SQL was not run. The response body is printed in the log. |
| `[upload] failed: HTTP 400` | A database constraint rejected the row; usually a latitude/longitude out of range. |
| `[outbox] saved report, N waiting` | That wake had no data network or the upload failed. The report is in flash and will be sent after the next successful upload. No action unless the network stays down. |
| No `$` NMEA lines in the GPS check | GPS antenna not connected, or a board without the L76K module. The A7670G has **no** GPS inside; only the “with GPS” version has the separate L76K. |
| NMEA lines but never a fix | Indoors or covered. The raw NMEA (and the normal `[gps]` lines) show `in view` satellites and the antenna status. Take it outside or to a window, antenna face up, and give it 30–120 s from cold. Also confirm `GPS_STANDBY_ON_SLEEP` is not stuck low: in self-test the pin is driven high at boot. |
| `[gps] ... antenna OPEN` or `SHORT` | The L76K does not detect a working antenna. Check the GPS antenna plug and cable; the board feeds an active antenna through that connector. |
| Battery reads 0 V or 5 V | Very early board revisions have no divider fitted, or USB is connected while reading. Measure at the battery with a multimeter instead. |
| Board resets when the modem transmits | Supply sag. Use a charged pack and short, thick battery leads; fit the optional 1000 µF capacitor across the battery terminals. |
| Upload fails only at high speed | Use the USB-A to USB-C **data** cable and keep the upload speed at 115200. |
| `locate` replies “no location saved yet” | No successful upload yet: check steps 1–2, and that `ALLOWED_EMAIL` is the address you are sending from. |
| No reply at all to `locate` | The trigger is missing: run `runSetup` again and check **Triggers** in the Apps Script sidebar. Also check Apps Script → Executions for errors. |

---

## 10. Limits, safety, security

* **Location freshness.** `locate` answers from the last saved check-in and never
  wakes the device, so it is as fresh as the last wake. Live tracking is the only
  near-real-time mode, and it costs a lot of battery.
* **Needs cellular data and a view of the sky.** Dead zones lose that wake, and
  GPS does not work indoors, in a garage, or under heavy cover. The last good
  position stays in the database and the alert fires if fixes stop.
* **One alert, then silence** until the tracker reports again — by design,
  instead of one email per day.
* **Battery is an estimate** until you measure the real sleep current. The
  "battery life" line in the email is a rough sum from the percentage and the
  check-in rate, not a measurement.
* Use a protected Li-ion pack, never a swollen or damaged cell, and never charge
  below 0 °C. Check polarity before the first connection. Do not leave the first
  charge unattended.
* **Keys.** The publishable key is compiled into the firmware from `secrets.h`
  and can only insert rows through `report()`. The secret key lives only in Apps
  Script properties. Anyone with the device can read the publishable key; keep
  the physical device and the tracking target under your control.
* **TLS.** The modem's HTTP client uses its default SSL context: the connection is
  encrypted, but the server certificate is not authenticated. The payload is only
  position and battery data, and the key in the URL is public by design.
* Only track property you own or people who have agreed to it. In many places,
  tracking a person without consent is illegal.

---

## 11. Verifying the code

The GPS parsing, battery curve, timestamp formatting and report JSON are covered
by host tests. The database script and the Apps Script logic have their own
harnesses in `tests/`.

```bash
# Firmware helpers on your Mac (Xcode command line tools are enough)
clang++ -std=c++17 -Wall -Wextra -O2 \
  -o /tmp/host_tests firmware/test/host_tests.cpp && /tmp/host_tests

# Database (Node 18+; npm install once)
(cd tests/sql && npm install && npm test)

# Apps Script logic (no install)
node tests/apps_script/logic.mjs

# Firmware for the board (ESP32 core 2.0.17)
arduino-cli compile --fqbn esp32:esp32:esp32 firmware/tracker
```

The usual way to build is the **Verify** button in Arduino IDE 2.3.11, with the
board and port selected. Arduino IDE does not put `arduino-cli` on your PATH, so
install that tool separately if you want the command above.

Expected: `ALL HOST TESTS PASSED`, `ALL SQL TESTS PASSED` and `ALL SCRIPT TESTS
PASSED`, and a sketch around 330 KB that fits easily in the default 1.3 MB app
partition. The build works with or without `secrets.h`; without it, the upload
is skipped.

---

## 12. Putting it on GitHub

The folder contains everything for a repository. `.gitignore` keeps your secrets
and build output out of it.

```bash
git init
git add .
git status        # secrets.h must not be listed
git commit -m "Battery GPS tracker"
git branch -M main
git remote add origin https://github.com/<you>/<repo>.git
git push -u origin main
```

Before the first push, check that `git status` does not list `secrets.h`. The
publishable key is designed to be public, but keep it out of the repository
anyway. The secret key must never be in any file here.
