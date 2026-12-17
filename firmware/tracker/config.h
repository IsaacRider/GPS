// config.h - defaults and hardware settings. Put your real keys in secrets.h.
#pragma once

// Real values live in secrets.h, which git ignores. Copy secrets.example.h to
// secrets.h and fill it in. Without secrets.h the placeholders below are used
// and the firmware skips the upload.
#if defined(__has_include)
#if __has_include("secrets.h")
#include "secrets.h"
#endif
#endif

// ---------------------------------------------------------------------------
// Bench test
// ---------------------------------------------------------------------------
// Set to 1 to flash the same firmware as a GPS check: it prints the raw NMEA
// stream, the fix quality and the battery every 5 s, and never uploads or
// sleeps. Set back to 0 for normal tracking.
#define GPS_SELF_TEST 0

// ---------------------------------------------------------------------------
// Cellular
// ---------------------------------------------------------------------------
// Hologram Hyper SIM. If your carrier needs a different APN, put it here; an
// empty string leaves the modem's stored/default APN alone.
#ifndef CELLULAR_APN
#define CELLULAR_APN "hologram"
#endif

// ---------------------------------------------------------------------------
// Supabase
// ---------------------------------------------------------------------------
// Project Settings -> API: copy the project URL, then add the function path
// from supabase/schema.sql. It looks like:
//   https://abcdefghijklmnop.supabase.co/rest/v1/rpc/report
#ifndef SUPABASE_INGEST_URL
#define SUPABASE_INGEST_URL "https://YOUR-PROJECT-REF.supabase.co/rest/v1/rpc/report"
#endif

// The publishable key (or the legacy "anon" key). It is safe to ship with the
// device: the database only lets it call the one report() function.
#ifndef SUPABASE_KEY
#define SUPABASE_KEY "sb_publishable_REPLACE_ME"
#endif

// Shown in the database and in emails. Keep it short, no spaces.
#ifndef DEVICE_NAME
#define DEVICE_NAME "tracker"
#endif

// ---------------------------------------------------------------------------
// Check-in timing
// ---------------------------------------------------------------------------
// Any whole number of minutes from 5 (every 5 minutes) to 1440 (once a day).
// 5 is the default while you test. Change it later by email ("interval 30") or
// in Supabase: settings table, interval_minutes column. The device reads the
// new value at its next wake; one wake starts one interval after the last one.
#define DEFAULT_INTERVAL_MINUTES 5
#define MIN_INTERVAL_MINUTES 5
#define MAX_INTERVAL_MINUTES 1440

// ---------------------------------------------------------------------------
// GPS
// ---------------------------------------------------------------------------
// How long to wait for a usable fix before sending a "still alive, no fix"
// report. A cold start usually needs 30-60 s; a warm start a few seconds.
#define GPS_FIX_TIMEOUT_MS 90000

// ---------------------------------------------------------------------------
// Live tracking
// ---------------------------------------------------------------------------
// A new tracker starts in live tracking and stays there until you change the
// interval or turn live off. Email "live" later for a 30-minute window. While
// live is on, the board stays awake with the modem and GPS on, and sends one
// report every minute. It costs a lot of battery; the database decides when
// live ends, not the firmware.
#define LIVE_REPORT_INTERVAL_MS 60000UL

// A fix is only used when it is at least this good.
#define MIN_SATELLITES 4
#define MAX_HDOP 6.0f

// ---------------------------------------------------------------------------
// Network
// ---------------------------------------------------------------------------
#define MODEM_READY_TIMEOUT_MS 20000
#define NETWORK_TIMEOUT_MS 120000
#define PACKET_ATTACH_TIMEOUT_MS 40000
#define UPLOAD_TIMEOUT_MS 90000

// Automatic operator selection fails on some SIMs. After a short automatic try
// the modem selects these LTE networks directly, in order. 7 = LTE (E-UTRAN).
#define LTE_FALLBACK_PLMN_1 "310260"  // T-Mobile US
#define LTE_FALLBACK_PLMN_2 "310410"  // AT&T US
#define LTE_FALLBACK_NAME_1 "T-Mobile"
#define LTE_FALLBACK_NAME_2 "AT&T"
#define AUTO_REGISTRATION_WAIT_MS 10000
#define MANUAL_REGISTRATION_CMD_MS 15000
#define MANUAL_REGISTRATION_WAIT_MS 20000

// Ceiling for one wake cycle. The wait loops shrink to fit it; an upload already
// in flight is allowed to finish, so a wake can run a little past it. For short
// intervals the firmware lowers this to the interval minus one minute, so a slow
// wake cannot run into the next one.
#define WAKE_BUDGET_MS 360000UL

// ---------------------------------------------------------------------------
// Power saving
// ---------------------------------------------------------------------------
#define MODEM_POWER_OFF_ON_SLEEP 1  // ~3 s to switch off, saves tens of mA
#define GPS_STANDBY_ON_SLEEP 1      // L76K standby, keeps its ephemeris for a fast fix

// ---------------------------------------------------------------------------
// Battery
// ---------------------------------------------------------------------------
// The board divides the battery voltage by two before the ADC. The percentage
// is a rough estimate; the voltage is the reliable number.
#define BATTERY_DIVIDER_RATIO 2.0f
#define BATTERY_SAMPLES 8

// ---------------------------------------------------------------------------
// Debug
// ---------------------------------------------------------------------------
#define DEBUG_SERIAL 1
