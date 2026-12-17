import { readFileSync } from 'node:fs';
import vm from 'node:vm';

const store = { BATTERY_CAPACITY_MAH: '6000' };
const context = {
  PropertiesService: {
    getScriptProperties: () => ({ getProperty: (k) => (k in store ? store[k] : null) }),
  },
  Utilities: { formatDate: () => '2026-12-14 12:00' },
  Logger: { log: () => {} },
  console,
};
vm.createContext(context);
vm.runInContext(
  readFileSync(new URL('../../apps_script/Code.gs', import.meta.url), 'utf8'),
  context
);

let failures = 0;
function check(ok, what, extra) {
  console.log((ok ? 'ok   - ' : 'FAIL - ') + what + (ok || extra === undefined ? '' : ' :: ' + extra));
  if (!ok) failures++;
}
const eq = (actual, expected, what) =>
  check(actual === expected, what, JSON.stringify(actual) + ' wanted ' + JSON.stringify(expected));
const equalLive = (actual, expected) =>
  eq(actual, expected, 'live parse: ' + JSON.stringify(expected));

// parseInterval_ turns subjects into minutes
eq(context.parseInterval_('interval 5'), 5, 'interval 5');
eq(context.parseInterval_('interval 30'), 30, 'interval 30');
eq(context.parseInterval_('Interval 15 Minutes'), 15, 'words and case ignored');
eq(context.parseInterval_('interval 15m'), 15, 'm suffix');
eq(context.parseInterval_('interval 2h'), 120, 'h suffix');
eq(context.parseInterval_('interval 1d'), 1440, 'd suffix equals one day');
eq(context.parseInterval_('interval 4'), 4, 'out of range value still parsed for the check');
eq(context.parseInterval_('interval 2d'), 2880, 'two days is parsed, then rejected');
eq(context.parseInterval_('interval'), null, 'bare interval is not a value');
eq(context.parseInterval_('interval abc'), null, 'text value is not a value');
eq(context.parseInterval_('locate'), null, 'locate is not an interval');

// intervalText_ wording
eq(context.intervalText_(5), 'every 5 minutes', '5 minute wording');
eq(context.intervalText_(60), 'every 1 hour', 'hour wording');
eq(context.intervalText_(120), 'every 2 hours', 'plural hour wording');
eq(context.intervalText_(90), 'every 90 minutes', 'odd minutes wording');
eq(context.intervalText_(1440), 'once a day (1440 minutes)', 'daily wording');

// batteryLifeText_
const short = context.batteryLifeText_({ battery_pct: 78 }, 5);
check(/^Battery life: about \d+ days left/.test(short), '5 minute battery life is days', short);
const daily = context.batteryLifeText_({ battery_pct: 78 }, 1440);
check(/^Battery life: about \d+ days left/.test(daily), 'daily battery life is days', daily);
eq(context.batteryLifeText_({}, 5), '', 'no battery percentage, no estimate');
eq(context.batteryLifeText_({ battery_pct: 0 }, 5), '', '0 percent says nothing');
const low = context.batteryLifeText_({ battery_pct: 2 }, 5);
check(/^Battery life: about \d+ hours left/.test(low), '2 percent at 5 min reads in hours', low);
const empty = context.batteryLifeText_({ battery_pct: 0 }, 5) + context.batteryLifeText_({}, 5);
check(empty === '', 'no percentage means no estimate', JSON.stringify(empty));

// position text
eq(context.positionText_(37.123456, -122.5), '37.123456, -122.500000', 'exact coordinates, 6 decimals');

// range guard on the command
const cfg = { url: 'x', key: 'k', owner: 'a@b.c', device: 'tracker' };
let patch = null;
context.updateSettings_ = (cfg2, payload) => {
  patch = payload;
  return { interval_minutes: payload.interval_minutes || 5 };
};
const rangeText = /from 5 \(every 5 minutes\) to 1440/;
const rejected = context.setIntervalReplyText_(cfg, 4);
check(rangeText.test(rejected) && patch === null, '4 minutes is refused before any write', rejected);
const ok = context.setIntervalReplyText_(cfg, 5);
check(patch !== null && patch.interval_minutes === 5 && patch.live_always === false &&
  patch.live_until === null && patch.live_request_minutes === 0,
  '5 minutes is accepted and ends live tracking', JSON.stringify(patch));
check(/every 5 minutes/.test(ok) && /Live tracking is now off/.test(ok),
  'interval reply confirms the rate and live off', ok);
const tooLong = context.setIntervalReplyText_(cfg, 1441);
check(rangeText.test(tooLong), '1441 minutes is refused', tooLong);

// live command parsing and replies
equalLive(context.parseLive_('live'), 30);
equalLive(context.parseLive_('live 60'), 60);
equalLive(context.parseLive_('live 2h'), 120);
equalLive(context.parseLive_('live 1d'), 1440);
equalLive(context.parseLive_('live off'), 0);
equalLive(context.parseLive_('live stop'), 0);
equalLive(context.parseLive_('live abc'), null);
equalLive(context.parseLive_('locate'), null);

context.getSettings_ = () => ({ live_always: true });
patch = null;
const already = context.setLiveReplyText_(cfg, 30, true);
check(patch === null && /already on, continuously/.test(already),
  'a bare live keeps continuous live', already);
const liveOn = context.setLiveReplyText_(cfg, 30);
check(patch !== null && patch.live_request_minutes === 30 && patch.live_always === false,
  'live on stores a 30-minute request and ends continuous live', JSON.stringify(patch));
check(/starting at the next check-in/.test(liveOn) && /replaces the continuous/.test(liveOn),
  'live on reply explains the start and the replacement', liveOn);
const liveOff = context.setLiveReplyText_(cfg, 0);
check(patch !== null && patch.live_request_minutes === 0 && patch.live_until === null &&
  patch.live_always === false && /off/.test(liveOff),
  'live off clears the request, the window and continuous live',
  JSON.stringify(patch) + ' ' + liveOff);

// locate reply, with stubbed database rows
const nowIso = new Date().toISOString();
context.latestFix_ = () => ({ recorded_at: nowIso, lat: 37.123456, lon: -122.5, satellites: 9, hdop: 0.9 });
context.latestReport_ = () => ({ recorded_at: nowIso, battery_v: 4.02, battery_pct: 78 });

context.getSettings_ = () => ({ interval_minutes: 30, live_always: true, live_until: null });
const always = context.locateReplyText_(cfg);
check(/Exact location: 37\.123456, -122\.500000/.test(always), 'locate shows exact coordinates', always);
check(/Battery: 78% \(4\.02 V\)/.test(always), 'locate shows the battery', always);
check(/Battery life: about \d+ hours left/.test(always), 'locate battery life uses the live rate', always);
check(/Live: on until you email an interval or "live off"/.test(always),
  'locate shows continuous live', always);
check(/Check-in when live is off: every 30 minutes/.test(always),
  'locate labels the interval as the rate after live', always);
check(/Live tracking is on: this position is refreshed every minute/.test(always),
  'locate does not call a live trace stale and says it updates every minute', always);

context.getSettings_ = () => ({
  interval_minutes: 30,
  live_always: false,
  live_until: new Date(Date.now() + 12 * 60000).toISOString(),
});
const reply = context.locateReplyText_(cfg);
check(/Check-in when live is off: every 30 minutes/.test(reply),
  'locate shows the check-in rate after live', reply);
check(/Live: on, about 12 more minutes/.test(reply), 'locate shows a timed live window', reply);

context.getSettings_ = () => ({
  interval_minutes: 30,
  live_always: false,
  live_until: null,
  live_request_minutes: 45,
});
const pending = context.locateReplyText_(cfg);
check(/Live: starts at the next check-in, for 45 minutes/.test(pending) &&
  /not a live trace/.test(pending), 'locate shows a pending live request', pending);

context.getSettings_ = () => { throw new Error('offline'); };
const noSettings = context.locateReplyText_(cfg);
check(/Exact location/.test(noSettings) && /Battery: 78%/.test(noSettings) &&
  !/Check-in:/.test(noSettings), 'a settings failure still replies with position and battery', noSettings);

context.latestFix_ = () => null;
context.latestReport_ = () => ({ recorded_at: nowIso, battery_v: 3.9, battery_pct: 55 });
const noFix = context.locateReplyText_(cfg);
check(/No location/.test(noFix) && /Battery: 55%/.test(noFix),
  'a no-fix reply still shows the last battery', noFix);

console.log(failures === 0 ? '\nALL SCRIPT TESTS PASSED' : `\n${failures} SCRIPT TEST(S) FAILED`);
process.exit(failures === 0 ? 0 : 1);
