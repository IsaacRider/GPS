import { PGlite } from '@electric-sql/pglite';
import { readFileSync } from 'node:fs';

const sql = readFileSync(new URL('../../supabase/schema.sql', import.meta.url), 'utf8');
const db = new PGlite();
let failures = 0;

function check(ok, what, extra) {
  console.log((ok ? 'ok   - ' : 'FAIL - ') + what + (ok || !extra ? '' : ' :: ' + extra));
  if (!ok) failures++;
}

async function failsWith(promise, pattern, what) {
  try {
    await promise;
    check(false, what, 'no error raised');
  } catch (err) {
    check(pattern.test(String(err.message)), what, err.message);
  }
}

await db.exec('create role anon; create role authenticated; create role service_role;');
await db.exec(sql);
console.log('schema run 1 ok');

let row = (await db.query(
  'select interval_minutes, alert_hours, live_always from public.settings where id = 1'
)).rows[0];
check(row.interval_minutes === 5, 'fresh settings row defaults to a 5 minute check-in', JSON.stringify(row));
check(row.alert_hours === 24, 'alert default stays 24 h', String(row.alert_hours));
check(row.live_always === true, 'a new project starts in live tracking', JSON.stringify(row));

const def = (await db.query(
  "select column_default from information_schema.columns where table_name = 'settings' and column_name = 'interval_minutes'"
)).rows[0];
check(String(def.column_default).includes('5'), 'column default is 5', String(def.column_default));

const reply = (await db.query(
  "select public.report(device => 'test', fix => true, lat => 37.1, lon => -122.2, battery_v => 4.01, battery_pct => 77) as r"
)).rows[0].r;
check(reply.interval_minutes === 5 && reply.alert_hours === 24, 'report() returns 5 minutes and 24 h', JSON.stringify(reply));
check(reply.live_seconds === 0 && reply.live_always === true,
  'the first report is live until an interval email', JSON.stringify(reply));

const count = (await db.query('select count(*)::int as n from public.locations')).rows[0].n;
check(count === 1, 'report() inserted one row', String(count));

// Every field the firmware can send must land in its own column.
const fullReply = (await db.query(
  "select public.report(device => 'full-test', fix => true, lat => 38.990116, lon => -94.382726, " +
  "alt => 301.5, speed => 12.3, course => 88, hdop => 1.2, sats => 7, battery_v => 4.12, " +
  "battery_pct => 91, rssi => -73, reported_at => now() - interval '10 minutes') as r"
)).rows[0].r;
check(fullReply.interval_minutes === 5, 'full report returns the settings', JSON.stringify(fullReply));
const fullRow = (await db.query(
  "select device, fix_valid, lat, lon, altitude_m, speed_kmh, course_deg, hdop, satellites, " +
  "battery_v::float8 as battery_v, battery_pct, rssi_dbm, " +
  "abs(extract(epoch from (recorded_at - (now() - interval '10 minutes')))) < 5 as time_ok " +
  "from public.locations where device = 'full-test' order by id desc limit 1"
)).rows[0];
check(fullRow.fix_valid === true && Math.abs(fullRow.lat - 38.990116) < 1e-9 &&
  Math.abs(fullRow.lon - (-94.382726)) < 1e-9 && Math.abs(fullRow.altitude_m - 301.5) < 1e-3 &&
  Math.abs(fullRow.speed_kmh - 12.3) < 1e-3 && Math.abs(fullRow.course_deg - 88) < 1e-3 &&
  Math.abs(fullRow.hdop - 1.2) < 1e-3 && fullRow.satellites === 7 &&
  Math.abs(fullRow.battery_v - 4.12) < 1e-6 && fullRow.battery_pct === 91 &&
  fullRow.rssi_dbm === -73 && fullRow.time_ok === true,
  'every report field is stored in its column', JSON.stringify(fullRow));

// What the interval email does: set the rate and clear every live field.
await db.query(
  "update public.settings set interval_minutes = 30, live_always = false, live_until = null, live_request_minutes = 0 where id = 1"
);
const afterInterval = (await db.query("select public.report(device => 'test', fix => false) as r")).rows[0].r;
check(afterInterval.interval_minutes === 30 && afterInterval.live_seconds === 0 &&
  afterInterval.live_always === false,
  'an interval email ends live tracking', JSON.stringify(afterInterval));

await db.query('update public.settings set interval_minutes = 1440 where id = 1');
check(true, '1440 minutes (once a day) accepted');

await failsWith(db.query('update public.settings set interval_minutes = 4 where id = 1'),
  /settings_interval_range/, '4 minutes rejected');
await failsWith(db.query('update public.settings set interval_minutes = 1441 where id = 1'),
  /settings_interval_range/, '1441 minutes rejected');

await db.exec(sql);
row = (await db.query('select interval_minutes, live_always from public.settings where id = 1')).rows[0];
check(row.interval_minutes === 1440, 'running the file again keeps your chosen interval', String(row.interval_minutes));
check(row.live_always === false, 'running the file again keeps live off', JSON.stringify(row));

const bad = (await db.query(
  "select public.report(device => 'test', fix => false) as r"
)).rows[0].r;
check(bad.interval_minutes === 1440 && bad.live_seconds === 0,
  'report() follows the stored interval', JSON.stringify(bad));

await db.query("update public.settings set live_until = now() - interval '1 minute' where id = 1");
const expired = (await db.query("select public.report(device => 'test', fix => false) as r")).rows[0].r;
check(expired.live_seconds === 0, 'an expired live window reports 0', JSON.stringify(expired));

await db.query("update public.settings set live_until = now() + interval '60 minutes' where id = 1");
const live = (await db.query("select public.report(device => 'test', fix => false) as r")).rows[0].r;
check(live.live_seconds >= 3590 && live.live_seconds <= 3600 && live.live_always === false,
  'an open live window reports the seconds left', JSON.stringify(live));

await db.query("update public.settings set live_until = now() + interval '10 minutes' where id = 1");
await db.exec(sql);
const keptLive = (await db.query('select live_until from public.settings where id = 1')).rows[0];
check(keptLive.live_until !== null, 'running the file again keeps an open live window', JSON.stringify(keptLive));

await db.query('update public.settings set live_until = null where id = 1');
const off = (await db.query("select public.report(device => 'test', fix => false) as r")).rows[0].r;
check(off.live_seconds === 0, 'live off stays off', JSON.stringify(off));

// Changing the interval in the table editor ends live tracking too
await db.query(
  "update public.settings set live_always = true, live_until = now() + interval '10 minutes' where id = 1"
);
await db.query('update public.settings set interval_minutes = 60 where id = 1');
row = (await db.query(
  'select live_always, live_until, live_request_minutes from public.settings where id = 1'
)).rows[0];
check(row.live_always === false && row.live_until === null && row.live_request_minutes === 0,
  'changing the interval in the table editor ends live tracking', JSON.stringify(row));

// An emailed request starts at the next report, whatever the interval is
await db.query('update public.settings set interval_minutes = 1440 where id = 1');
await db.query('update public.settings set live_until = null, live_request_minutes = 45 where id = 1');
const requested = (await db.query("select public.report(device => 'test', fix => false) as r")).rows[0].r;
check(requested.interval_minutes === 1440 && requested.live_seconds >= 2690 &&
  requested.live_seconds <= 2700,
  'a pending live request starts at the next report, even at a daily interval', JSON.stringify(requested));
const reqRow = (await db.query('select live_request_minutes from public.settings where id = 1')).rows[0];
check(reqRow.live_request_minutes === 0, 'the live request is cleared after it is used', JSON.stringify(reqRow));

const anonRead = (await db.query(
  "select has_table_privilege('anon', 'public.locations', 'select') as can_read"
)).rows[0];
check(anonRead.can_read === false, 'anon still cannot read locations', JSON.stringify(anonRead));

// A fresh project: the curl test sees the default live mode and changes nothing
const db2 = new PGlite();
await db2.exec('create role anon; create role authenticated; create role service_role;');
await db2.exec(sql);
const curl = (await db2.query("select public.report(device => 'curl-test', fix => false) as r")).rows[0].r;
check(curl.live_always === true && curl.live_seconds === 0,
  'the curl test sees the default live mode', JSON.stringify(curl));
const firstReal = (await db2.query("select public.report(device => 'tracker', fix => false) as r")).rows[0].r;
check(firstReal.live_always === true, 'the first real report is live', JSON.stringify(firstReal));

// An interval email before the first check-in is respected
const db3 = new PGlite();
await db3.exec('create role anon; create role authenticated; create role service_role;');
await db3.exec(sql);
await db3.query("update public.settings set interval_minutes = 30, live_always = false where id = 1");
const early = (await db3.query("select public.report(device => 'tracker', fix => false) as r")).rows[0].r;
check(early.interval_minutes === 30 && early.live_seconds === 0 && early.live_always === false,
  'an interval email before the first check-in is respected', JSON.stringify(early));

console.log(failures === 0 ? '\nALL SQL TESTS PASSED' : `\n${failures} SQL TEST(S) FAILED`);
process.exit(failures === 0 ? 0 : 1);
