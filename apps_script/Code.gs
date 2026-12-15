/**
 * Email control for the battery GPS tracker.
 *
 * Three commands, accepted only from the address in ALLOWED_EMAIL:
 *   locate        reply with the exact coordinates, the age of the fix, the
 *                 battery level and a rough estimate of the battery life
 *   interval 15   change the check-in interval: any whole number of minutes
 *                 from 5 (every 5 minutes) to 1440 (once a day). "15m", "2h"
 *                 and "1d" work too.
 *   live          live tracking for 30 minutes from the next check-in, a new
 *                 position every two minutes. "live 60" for an hour, "live
 *                 off" to stop. A new tracker starts live and stays live until
 *                 you email an interval.
 *
 * Setup is in README.md: add the script properties, then run runSetup() once.
 * The commands are picked up by a one-minute trigger.
 */

var PROPS = PropertiesService.getScriptProperties();

var MIN_INTERVAL_MINUTES = 5;
var MAX_INTERVAL_MINUTES = 1440;

function config_() {
  var url = String(PROPS.getProperty('SUPABASE_URL') || '').trim().replace(/\/+$/, '');
  var key = String(PROPS.getProperty('SUPABASE_SECRET_KEY') || '').trim();
  var owner = String(PROPS.getProperty('ALLOWED_EMAIL') || '').trim().toLowerCase();
  var device = String(PROPS.getProperty('DEVICE_LABEL') || 'the tracker').trim();

  var missing = [];
  if (!url) missing.push('SUPABASE_URL');
  if (!key) missing.push('SUPABASE_SECRET_KEY');
  if (!owner) missing.push('ALLOWED_EMAIL');
  if (missing.length > 0) {
    throw new Error(
      'Missing script property/properties: ' + missing.join(', ') +
      '. Add them under Project Settings > Script properties (see README.md).'
    );
  }

  return { url: url, key: key, owner: owner, device: device };
}

/**
 * Run this once after setting the script properties. Checks the database
 * connection and installs the two time-driven triggers.
 */
function runSetup() {
  var cfg = config_();
  var settings = getSettings_(cfg);
  installTriggers_();
  Logger.log('Supabase OK: check-ins every %s min, alert after %s h.',
             settings.interval_minutes, settings.alert_hours);
  if (settings.live_always) {
    Logger.log('Live tracking is on until you email an interval, for example: interval 30');
  }
  Logger.log('Commands accepted from: %s', cfg.owner);
  Logger.log('Triggers installed: processCommands every minute, hourlyCheck every hour.');
  Logger.log('Test it by emailing yourself a message with the subject: locate');
}

/** One-minute trigger: handle locate / interval commands in the inbox. */
function processCommands() {
  var cfg = config_();
  var query = 'is:unread newer_than:2d from:(' + cfg.owner +
              ') {subject:locate subject:interval subject:live}';
  var threads = GmailApp.search(query, 0, 20);
  var handled = 0;

  for (var i = 0; i < threads.length; i++) {
    var messages = threads[i].getMessages();
    for (var j = 0; j < messages.length; j++) {
      var message = messages[j];
      if (!message.isUnread()) continue;
      if (handleMessage_(cfg, message)) handled++;
      message.markRead();
    }
  }

  if (handled > 0) Logger.log('Handled %s command(s).', handled);
}

/** Logs the reply text without sending anything. Useful while testing. */
function previewLocateReply() {
  Logger.log(locateReplyText_(config_()));
}

function handleMessage_(cfg, message) {
  var from = String(message.getFrom() || '').toLowerCase();
  if (from.indexOf(cfg.owner) === -1) return false;  // search filters this too

  var subject = String(message.getSubject() || '').trim();
  if (/^locate$/i.test(subject)) {
    message.reply(locateReplyText_(cfg));
    return true;
  }

  var minutes = parseInterval_(subject);
  if (minutes !== null) {
    if (minutes < MIN_INTERVAL_MINUTES || minutes > MAX_INTERVAL_MINUTES) {
      message.reply(intervalUsage_());
      return true;
    }
    message.reply(setIntervalReplyText_(cfg, minutes));
    return true;
  }

  var liveMinutes = parseLive_(subject);
  if (liveMinutes !== null) {
    if (liveMinutes !== 0 && (liveMinutes < 1 || liveMinutes > MAX_INTERVAL_MINUTES)) {
      message.reply(liveUsage_());
      return true;
    }
    message.reply(setLiveReplyText_(cfg, liveMinutes, /^live$/i.test(subject)));
    return true;
  }

  if (/^interval\b/i.test(subject)) {
    message.reply(intervalUsage_());
    return true;
  }
  if (/^live\b/i.test(subject)) {
    message.reply(liveUsage_());
    return true;
  }
  return false;
}

/**
 * Reads "live" (30 minutes), "live 60" (minutes, or 2h / 1d) and "live off".
 * Returns 0 for off, a number of minutes for on, or null for something else.
 */
function parseLive_(subject) {
  var match = String(subject).trim().match(/^live(\s+(.+))?$/i);
  if (!match) return null;
  var arg = (match[2] || '').trim();
  if (!arg) return 30;
  if (/^(off|stop|0)$/i.test(arg)) return 0;
  return parseInterval_('interval ' + arg);
}

function liveUsage_() {
  return 'Usage: live\n\n' +
    'live = live tracking for 30 minutes, starting at the next check-in\n' +
    'live 60 = for 60 minutes (2h and 1d work too)\n' +
    'live off = stop it now\n\n' +
    'While live is on you get a new position about every 2 minutes.';
}

/**
 * Reads "interval 15", "interval 15m", "interval 2h" or "interval 1d" and
 * returns whole minutes, or null when the subject is not an interval command.
 */
function parseInterval_(subject) {
  var match = String(subject).match(
    /^interval\s+(\d{1,4})\s*(m|min|mins|minute|minutes|h|hr|hrs|hour|hours|d|day|days)?$/i
  );
  if (!match) return null;
  var minutes = parseInt(match[1], 10);
  var unit = (match[2] || 'm').toLowerCase().charAt(0);
  if (unit === 'h') minutes *= 60;
  if (unit === 'd') minutes *= 1440;
  return minutes;
}

function intervalUsage_() {
  return 'Usage: interval 15\n\n' +
    'Use any whole number of minutes from 5 (every 5 minutes) to 1440 ' +
    '(once a day). Add h for hours or d for days.\n\n' +
    'Examples: interval 5, interval 30, interval 2h, interval 1d';
}

function locateReplyText_(cfg) {
  var fix = latestFix_(cfg);
  var report = latestReport_(cfg);
  var settings = null;
  try {
    settings = getSettings_(cfg);
  } catch (err) {
    Logger.log('Could not read settings: %s', err);  // reply with what we have
  }
  var minutes = settings ? Number(settings.interval_minutes) || MIN_INTERVAL_MINUTES : 0;
  var liveAlways = !!(settings && settings.live_always);
  var liveLeft = liveMinutesLeft_(settings);
  var liveOn = liveAlways || liveLeft > 0;
  var pendingLive = settings ? Number(settings.live_request_minutes) || 0 : 0;
  var lifeRate = liveOn ? 2 : minutes;  // live checks in about every 2 minutes

  if (!fix) {
    var noFix = [
      'No location has been saved yet.',
      '',
      cfg.device + ' has not sent a usable GPS fix. Check that it is charged, ' +
        'has a SIM with data, and can see the sky.',
    ];
    if (report) {
      var seenAt = new Date(report.recorded_at);
      noFix.push('');
      noFix.push('Last check-in: ' + ageText_(seenAt) + ' (' + formatUtc_(seenAt) + ' UTC)');
      var batteryNow = batteryLine_(report);
      if (batteryNow) noFix.push(batteryNow);
      var lifeNow = batteryLifeText_(report, lifeRate);
      if (lifeNow) noFix.push(lifeNow);
    }
    return noFix.join('\n');
  }

  var fixTime = new Date(fix.recorded_at);
  var lines = [
    'Last known location - ' + ageText_(fixTime),
    '',
    'Exact location: ' + positionText_(fix.lat, fix.lon),
    'Map: ' + mapsLink_(fix.lat, fix.lon),
    '',
    'Fix: ' + formatUtc_(fixTime) + ' UTC',
  ];

  if (fix.satellites !== null && fix.satellites !== undefined) {
    lines.push('Quality: ' + fix.satellites + ' satellites, hdop ' + number_(fix.hdop, 1));
  }

  if (report) {
    var battery = batteryLine_(report);
    if (battery) lines.push(battery);
    var life = batteryLifeText_(report, lifeRate);
    if (life) lines.push(life);
  }

  if (minutes > 0) {
    lines.push((liveOn ? 'Check-in when live is off: ' : 'Check-in: ') +
      intervalText_(minutes));
    lines.push('Change it with an email subject such as: interval 30');
  }
  if (liveAlways) {
    lines.push('Live: on until you email an interval or "live off" ' +
      '(a new position every 2 minutes)');
  } else if (liveLeft > 0) {
    lines.push('Live: on, about ' + liveLeft + ' more minute' + (liveLeft === 1 ? '' : 's') +
      ' (a new position every 2 minutes)');
  } else if (pendingLive > 0) {
    lines.push('Live: starts at the next check-in, for ' + pendingLive + ' minutes');
  }

  if (report) {
    var lastSeen = new Date(report.recorded_at);
    if (lastSeen.getTime() !== fixTime.getTime()) {
      lines.push('');
      lines.push('Last check-in: ' + ageText_(lastSeen));
    }
  }

  lines.push('');
  lines.push(liveOn
    ? 'Live tracking is on: this position is refreshed about every 2 minutes.'
    : 'This is the last saved position, not a live trace.');
  return lines.join('\n');
}

function setLiveReplyText_(cfg, minutes, bare) {
  if (minutes === 0) {
    updateSettings_(cfg, {
      live_request_minutes: 0,
      live_until: null,
      live_always: false,
    });
    return 'Live tracking is off.\n\n' +
      'The tracker goes back to its normal check-in rate at its next wake.';
  }
  if (!isFinite(minutes) || minutes < 1 || minutes > MAX_INTERVAL_MINUTES) {
    return liveUsage_();
  }

  var wasAlways = false;
  try {
    wasAlways = !!getSettings_(cfg).live_always;
  } catch (err) {
    Logger.log('Could not read settings: %s', err);
  }

  // A bare "live" must not shorten the continuous live a new tracker starts
  // with. Only an explicit "live 30" sets a timed window.
  if (bare && wasAlways) {
    return 'Live tracking is already on, continuously.\n\n' +
      'It stays on until you email an interval (for example: interval 30) or "live off".';
  }

  // A request, not a start time: the window opens at the next check-in, so it
  // works the same at a 5-minute interval and at once a day. It also replaces
  // the continuous live tracking a new tracker starts with.
  updateSettings_(cfg, { live_request_minutes: minutes, live_always: false });
  var lines = [
    'Live tracking will run for ' + minutes + ' minute' +
      (minutes === 1 ? '' : 's') + ', starting at the next check-in.',
    'A new position about every 2 minutes while it runs.',
  ];
  if (wasAlways) {
    lines.push('');
    lines.push('This replaces the continuous live tracking the tracker starts with.');
  }
  lines.push('');
  lines.push('Live uses much more battery than normal. Email "live off" to stop it.');
  return lines.join('\n');
}

/** Minutes of live tracking left, or 0 when it is off or finished. */
function liveMinutesLeft_(settings) {
  if (!settings || !settings.live_until) return 0;
  var leftMs = new Date(settings.live_until).getTime() - Date.now();
  return leftMs > 0 ? Math.ceil(leftMs / 60000) : 0;
}

function setIntervalReplyText_(cfg, minutes) {
  if (!isFinite(minutes) || minutes < MIN_INTERVAL_MINUTES ||
      minutes > MAX_INTERVAL_MINUTES) {
    return intervalUsage_();
  }

  var settings = updateSettings_(cfg, {
    interval_minutes: minutes,
    live_always: false,
    live_until: null,
    live_request_minutes: 0,
  });
  var lines = [
    'Check-in interval set to ' + intervalText_(settings.interval_minutes) + '.',
    'Live tracking is now off.',
    '',
    'The tracker reads this at its next check-in and sleeps that long afterwards.',
    'You can also change it directly in Supabase: settings table, interval_minutes column.',
  ];
  if (minutes <= 15) {
    lines.push('');
    lines.push('Heads up: at 15 minutes or less the battery lasts days, not weeks.');
  }
  return lines.join('\n');
}

function intervalText_(minutes) {
  var m = Number(minutes);
  if (m === 1440) return 'once a day (1440 minutes)';
  if (m % 60 === 0) return 'every ' + (m / 60) + ' hour' + (m === 60 ? '' : 's');
  return 'every ' + m + ' minute' + (m === 1 ? '' : 's');
}

function batteryLine_(report) {
  if (report.battery_v === null || report.battery_v === undefined) return '';
  var volts = Number(report.battery_v).toFixed(2);
  if (report.battery_pct === null || report.battery_pct === undefined) {
    return 'Battery: ' + volts + ' V';
  }
  return 'Battery: ' + Math.round(Number(report.battery_pct)) + '% (' + volts + ' V)';
}

/**
 * Rough runtime left, from the battery percentage and the check-in rate. One
 * wake costs about 200 mA for a minute; sleep costs about 2 mA. Set the script
 * property BATTERY_CAPACITY_MAH if your pack is not 6,000 mAh.
 */
function batteryLifeText_(report, minutes) {
  if (!report || report.battery_pct === null || report.battery_pct === undefined) return '';
  var pct = Number(report.battery_pct);
  var capacity = Number(PROPS.getProperty('BATTERY_CAPACITY_MAH') || 6000);
  var interval = Number(minutes);
  if (!isFinite(capacity) || capacity <= 0) capacity = 6000;
  if (!isFinite(interval) || interval < 1) interval = 60;
  if (!isFinite(pct) || pct <= 0) return '';

  var averageMa = 2 + 198 / interval;  // about one minute awake at 200 mA per interval
  var hoursLeft = (pct / 100) * capacity / averageMa;
  var pack = PROPS.getProperty('BATTERY_CAPACITY_MAH')
    ? 'for your ' + Math.round(capacity) + ' mAh pack'
    : 'assuming a 6000 mAh pack';
  return 'Battery life: about ' + durationText_(hoursLeft) + ' left at this rate ' +
    '(rough estimate, ' + pack + ')';
}

function durationText_(hours) {
  if (hours >= 48) return Math.round(hours / 24) + ' days';
  if (hours >= 2) return Math.round(hours) + ' hours';
  return Math.max(1, Math.round(hours * 60)) + ' minutes';
}

function positionText_(lat, lon) {
  return Number(lat).toFixed(6) + ', ' + Number(lon).toFixed(6);
}

function mapsLink_(lat, lon) {
  return 'https://www.google.com/maps?q=' + Number(lat).toFixed(6) + ',' + Number(lon).toFixed(6);
}

function formatUtc_(date) {
  return Utilities.formatDate(date, 'UTC', 'yyyy-MM-dd HH:mm');
}

function number_(value, decimals) {
  if (value === null || value === undefined) return '?';
  return Number(value).toFixed(decimals);
}

function ageText_(date) {
  var minutes = Math.floor((Date.now() - date.getTime()) / 60000);
  if (minutes < 1) return 'just now';
  if (minutes < 60) return minutes + ' minute' + (minutes === 1 ? '' : 's') + ' ago';
  var hours = Math.floor(minutes / 60);
  if (hours < 48) return hours + ' hour' + (hours === 1 ? '' : 's') + ' ago';
  var days = Math.floor(hours / 24);
  return days + ' days ago';
}
