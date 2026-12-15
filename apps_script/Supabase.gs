/**
 * Supabase REST helpers.
 *
 * These use the secret (service_role) key, which bypasses row level security.
 * That is why the key lives in Script Properties and never in the firmware:
 * the device only has the publishable key, which can call report() and nothing
 * else.
 */

function sbRequest_(cfg, path, options) {
  var opts = options || {};
  var headers = {
    apikey: cfg.key,
    Accept: 'application/json',
    'Content-Type': 'application/json',
    Prefer: 'return=representation',
  };
  // Legacy keys are JWTs and are also accepted as a bearer token. The newer
  // sb_secret_... keys must be sent on the apikey header only.
  if (cfg.key.indexOf('eyJ') === 0) headers.Authorization = 'Bearer ' + cfg.key;

  var params = {
    method: opts.method || 'get',
    headers: headers,
    muteHttpExceptions: true,
  };
  if (opts.payload !== undefined) params.payload = JSON.stringify(opts.payload);

  var response = UrlFetchApp.fetch(cfg.url + path, params);
  var code = response.getResponseCode();
  var body = response.getContentText();

  if (code < 200 || code >= 300) {
    throw new Error('Supabase request failed (' + code + ') for ' + path + ': ' + body);
  }
  if (!body) return null;
  try {
    return JSON.parse(body);
  } catch (err) {
    throw new Error('Supabase sent something that is not JSON: ' + body);
  }
}

function getSettings_(cfg) {
  var rows = sbRequest_(
    cfg,
    '/rest/v1/settings?id=eq.1&select=interval_minutes,alert_hours,alert_active,' +
      'alert_last_sent_at,last_report_at,last_fix_at,live_until,live_request_minutes,' +
      'live_always,created_at'
  );
  if (!rows || rows.length === 0) {
    throw new Error('The settings row is missing. Run supabase/schema.sql first.');
  }
  return rows[0];
}

function updateSettings_(cfg, patch) {
  var rows = sbRequest_(cfg, '/rest/v1/settings?id=eq.1', { method: 'patch', payload: patch });
  if (!rows || rows.length === 0) {
    throw new Error('The settings row was not updated.');
  }
  return rows[0];
}

function latestFix_(cfg) {
  var rows = sbRequest_(
    cfg,
    '/rest/v1/locations?fix_valid=eq.true&select=recorded_at,lat,lon,hdop,satellites' +
      '&order=recorded_at.desc&limit=1'
  );
  return rows && rows.length > 0 ? rows[0] : null;
}

function latestReport_(cfg) {
  var rows = sbRequest_(
    cfg,
    '/rest/v1/locations?select=recorded_at,battery_v,battery_pct&order=recorded_at.desc&limit=1'
  );
  return rows && rows.length > 0 ? rows[0] : null;
}
