/**
 * Stale alert and back-online email.
 *
 * hourlyCheck() runs every hour. If there has been no usable GPS fix for
 * `alert_hours`, it sends one alert and sets alert_active. While alert_active is
 * set, no further alerts are sent; when a fix arrives again it sends one
 * "back online" email and clears the flag. Keeping this state in the database
 * means a missed or repeated trigger cannot produce duplicate alerts.
 */

function hourlyCheck() {
  var cfg = config_();
  var settings = getSettings_(cfg);

  var alertMs = Number(settings.alert_hours) * 3600 * 1000;
  var lastFixAt = settings.last_fix_at
    ? new Date(settings.last_fix_at)
    : new Date(settings.created_at || 0);
  var silentMs = Date.now() - lastFixAt.getTime();

  if (silentMs > alertMs && !settings.alert_active) {
    var staleFix = latestFix_(cfg);
    var staleReport = latestReport_(cfg);
    GmailApp.sendEmail(
      cfg.owner,
      '[tracker] no location in ' + settings.alert_hours + ' hours',
      alertText_(cfg, settings, lastFixAt, staleFix, staleReport)
    );
    updateSettings_(cfg, {
      alert_active: true,
      alert_last_sent_at: new Date().toISOString(),
    });
    Logger.log('Stale alert sent. Last fix: %s', lastFixAt.toISOString());
    return;
  }

  if (silentMs <= alertMs && settings.alert_active) {
    var fix = latestFix_(cfg);
    var report = latestReport_(cfg);
    GmailApp.sendEmail(cfg.owner, '[tracker] back online', backOnlineText_(cfg, fix, report));
    updateSettings_(cfg, { alert_active: false });
    Logger.log('Back-online email sent.');
  }
}

/** Logs the alert text without sending anything. */
function previewAlert() {
  var cfg = config_();
  var settings = getSettings_(cfg);
  var lastFixAt = settings.last_fix_at
    ? new Date(settings.last_fix_at)
    : new Date(settings.created_at || 0);
  Logger.log(alertText_(cfg, settings, lastFixAt, latestFix_(cfg), latestReport_(cfg)));
}

function alertText_(cfg, settings, lastFixAt, fix, report) {
  var lines = [
    'No GPS fix from ' + cfg.device + ' in the last ' + settings.alert_hours + ' hours.',
    '',
    'Last fix: ' + formatUtc_(lastFixAt) + ' UTC (' + ageText_(lastFixAt) + ')',
  ];

  if (fix && fix.recorded_at) {
    lines.push('Last known position: ' + positionText_(fix.lat, fix.lon));
    lines.push('Map: ' + mapsLink_(fix.lat, fix.lon));
  }

  var battery = report ? batteryLine_(report) : '';
  if (battery) lines.push(battery + ' at the last check-in');

  lines.push('');
  lines.push('The device may be out of coverage, out of power, indoors, or switched off.');
  lines.push('No further alerts will be sent until it reports a fix again.');
  return lines.join('\n');
}

function backOnlineText_(cfg, fix, report) {
  var lines = [cfg.device + ' is reporting a GPS fix again.', ''];

  if (fix) {
    lines.push('Newest position: ' + positionText_(fix.lat, fix.lon));
    lines.push('Map: ' + mapsLink_(fix.lat, fix.lon));
    lines.push('Time: ' + formatUtc_(new Date(fix.recorded_at)) + ' UTC');
  }

  var battery = report ? batteryLine_(report) : '';
  if (battery) lines.push(battery);
  return lines.join('\n');
}

/** Installs one every-minute and one hourly trigger, replacing old ones. */
function installTriggers_() {
  var triggers = ScriptApp.getProjectTriggers();
  for (var i = 0; i < triggers.length; i++) {
    var handler = triggers[i].getHandlerFunction();
    if (handler === 'processCommands' || handler === 'hourlyCheck') {
      ScriptApp.deleteTrigger(triggers[i]);
    }
  }
  ScriptApp.newTrigger('processCommands').timeBased().everyMinutes(1).create();
  ScriptApp.newTrigger('hourlyCheck').timeBased().everyHours(1).create();
}
