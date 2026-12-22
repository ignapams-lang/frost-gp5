// Opt-in usage report (web/telemetry.js) and its Google Sheets collector (tools/telemetry/Code.gs). Host evidence only.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';
import { COLLECTOR, readSummary, KEYS, EVERY, TELEMETRY_URL, consent, setConsent, installId, due, firmwareVersion, usageReport, reportLine, sendReport, afterConnect, COUNTER, FIRMWARE_VERSIONS, counterKeys, sendCounts, readCounts, countsCsv } from '../../web/telemetry.js?v=1.18.20';
import { buildPresetRecord } from '../../web/demo_store.js?v=1.18.20';
const catalog = JSON.parse(readFileSync(new URL('../../web/effects.json', import.meta.url)));
const E = 255;
const rec = (name, types, enabled) => buildPresetRecord(name, { types, enabled, values: types.map(() => []), order: types.map((_, i) => i), cabs: types.map(() => 0) });
const mem = () => { const m = new Map(); return { getItem: k => (m.has(k) ? m.get(k) : null), setItem: (k, v) => m.set(k, String(v)), removeItem: k => m.delete(k), m }; };

assert.ok(TELEMETRY_URL === '' || COUNTER.test(TELEMETRY_URL), 'the collector is off or the free public counters');

// consent, id, weekly
const s = mem();
assert.equal(consent(s), null);
setConsent(s, true); assert.equal(consent(s), 'on');
const id = installId(s, () => '0123abcd-0000-4000-8000-00000000abcd');
assert.equal(installId(s, () => 'other'), id);
assert.equal(due(s, 1000), true);
s.setItem(KEYS.sent, '1000'); assert.equal(due(s, 1000 + EVERY - 1), false); assert.equal(due(s, 1000 + EVERY), true);
setConsent(s, false); assert.equal(consent(s), 'off'); assert.equal(s.getItem(KEYS.sent), null);

// firmware version from 7E 1E
const reply = t => async () => Uint8Array.from([0x7e, 0x1e, 1, ...new TextEncoder().encode(t), 0]);
assert.equal(await firmwareVersion(reply('FROST_FW:0.2.1')), '0.2.1');
assert.equal(await firmwareVersion(async () => null), '');
assert.equal(await firmwareVersion(async () => { throw new Error('x'); }), '');

// the report: effects and counts, never preset names
const records = { 0: rec('MY SECRET NAME', [1, 45, 3, E, 22, 19], [1, 1, 1, 0, 0, 1]), 3: rec('LEAD', [1, 0, 51, 3, E, E], [1, 0, 1, 1, 0, 0]) };
const r = usageReport({ id, site: '1.18.20', firmware: '0.2.1', storage: 4, slots: 6, catalog, records });
assert.equal(r.v, 1); assert.equal(r.presets, 2); assert.equal(r.firmware, '0.2.1');
assert.deepEqual(r.fx.find(f => f[0] === 1), [1, catalog.effects[1].name, 2, 2]);
assert.deepEqual(r.fx.find(f => f[0] === 22), [22, catalog.effects[22].name, 1, 0]);
assert.ok(!JSON.stringify(r).includes('SECRET') && !JSON.stringify(r).includes('LEAD'));

// sending: a plain-text POST, then not again for a week
const calls = [], fetchFn = async (url, o) => { calls.push({ url, o }); return {}; };
const t = mem();
assert.equal(await sendReport(r, { url: '', storage: t, fetchFn }), false); assert.equal(calls.length, 0);
assert.equal(await sendReport(r, { url: 'https://example.invalid/exec', storage: t, fetchFn, now: 5000 }), true);
assert.equal(calls[0].o.method, 'POST'); assert.equal(calls[0].o.mode, 'no-cors'); assert.match(calls[0].o.headers['Content-Type'], /^text\/plain/);
assert.deepEqual(JSON.parse(calls[0].o.body), r); assert.equal(t.getItem(KEYS.sent), '5000');

// public counters: each browser adds 1 to a counter at most once; nothing else (no id, no names) goes out
const cu = 'https://abacus.jasoncameron.dev/frost-test', rep = { ...r, firmware: '9.9.9', fx: [[1, 'A', 2, 1], [5, 'B', 1, 0]] };
assert.deepEqual(counterKeys(rep), ['people', 'fw-9.9.9', 'fw-other', 'fx-1', 'on-1', 'fx-5']);
assert.deepEqual(counterKeys({ ...rep, firmware: FIRMWARE_VERSIONS[0], fx: [] }), ['people', 'fw-' + FIRMWARE_VERSIONS[0]]);
assert.deepEqual(counterKeys({ ...rep, firmware: '', fx: [] }), ['people', 'fw-unknown']);
const hits = [], hitFn = async u => (hits.push(u), { ok: true }), c1 = mem(), nowait = async () => {};
assert.equal(await sendCounts(rep, { url: cu, storage: c1, fetchFn: hitFn, wait: nowait, now: 3 }), true);
assert.deepEqual(hits, counterKeys(rep).map(k => 'https://abacus.jasoncameron.dev/hit/frost-test/' + k));
assert.ok(!hits.join().includes(rep.id)); assert.equal(c1.getItem(KEYS.sent), '3');
hits.length = 0; await sendCounts({ ...rep, fx: [[1, 'A', 2, 1], [7, 'C', 1, 1]] }, { url: cu, storage: c1, fetchFn: hitFn, wait: nowait });
assert.deepEqual(hits, ['fx-7', 'on-7'].map(k => 'https://abacus.jasoncameron.dev/hit/frost-test/' + k));
let n = 0; const flaky = async () => (++n === 3 ? { ok: false, status: 429 } : { ok: true }), c2 = mem();
await assert.rejects(sendCounts(rep, { url: cu, storage: c2, fetchFn: flaky, wait: nowait }));
assert.deepEqual(JSON.parse(c2.getItem(KEYS.counted)), ['people', 'fw-9.9.9']); assert.equal(c2.getItem(KEYS.sent), null);
assert.equal(await sendCounts(rep, { url: 'https://example.invalid/x', storage: mem(), fetchFn: hitFn, wait: nowait }), false);
const vals = { people: 4, 'fw-0.2.1': 3, 'fw-unknown': 1, 'fx-1': 2, 'on-1': 1 };
const getFn = async u => { const k = u.split('/').pop(); return k in vals ? { ok: true, status: 200, json: async () => ({ value: vals[k] }) } : { ok: false, status: 404 }; };
const cnt = await readCounts(catalog, { url: cu, fetchFn: getFn, wait: nowait });
assert.equal(cnt.people, 4); assert.deepEqual(cnt.firmware, [['0.2.1', 3], ['unknown', 1]]);
assert.equal(cnt.effects[0].type, 1); assert.equal(cnt.effects[0].presets, 2); assert.equal(cnt.effects[0].on, 1);
assert.match(countsCsv(cnt), /^effect,people with it in a preset,people with it switched on\n/); assert.match(countsCsv(cnt), /\npeople,4\n$/);
assert.equal(cnt.unread, 0, 'a 404 is a counter nobody hit yet: 0, not unread');
// A busy service (429) is waited for and asked again; a counter that never answers is null (shown as ?), never 0.
let busyCalls = 0; const waits = [];
const busyFn = async u => { const k = u.split('/').pop(); if (k === 'people' && ++busyCalls < 3) return { ok: false, status: 429, headers: { get: h => h === 'Retry-After' ? '2' : null } }; if (k === 'fx-1') return { ok: false, status: 429, headers: { get: () => null } }; return getFn(u); };
const busy = await readCounts(catalog, { url: cu, fetchFn: busyFn, wait: async ms => { waits.push(ms); } });
assert.equal(busy.people, 4, 'retried after the 429s'); assert.equal(busyCalls, 3);
assert.ok(waits.includes(2250), 'Retry-After in seconds is waited for');
assert.equal(busy.unread, 1); assert.equal(busy.effects.find(e => e.type === 1).presets, null, 'never answered: null, not 0');
// The Apps Script collector: the whole summary in one request.
const exec = 'https://script.google.com/macros/s/AKfycbTEST_TEST_TEST_TEST_1234/exec', sumAsked = [];
const sumFn = async (u, o) => { sumAsked.push(u); return { ok: true, status: 200, json: async () => ({ v: 1, people: 3, active30: 2, updated: '2026-12-21T10:00:00.000Z', firmware: [['0.3.0', 2], ['unknown', 1]], fx: { 1: [2, 1] } }) }; };
const sum = await readSummary(catalog, { url: exec, fetchFn: sumFn });
assert.deepEqual(sumAsked, [exec + '?summary=1']); assert.equal(sum.people, 3); assert.equal(sum.active30, 2);
assert.deepEqual(sum.firmware, [['0.3.0', 2], ['unknown', 1]]); assert.equal(sum.effects[0].type, 1); assert.equal(sum.effects[0].presets, 2); assert.equal(sum.effects[0].on, 1);
assert.ok(sum.effects.slice(1).every(e => e.presets === 0 && e.on === 0), 'an effect nobody reported is 0');
await assert.rejects(readSummary(catalog, { url: exec, fetchFn: async () => ({ ok: false, status: 500 }) }));
await assert.rejects(readSummary(catalog, { url: cu, fetchFn: sumFn }), /No collector/);
assert.ok(COLLECTOR.test(exec) && !COLLECTOR.test(cu));
const ca = mem(); hits.length = 0; ca.setItem(KEYS.consent, 'on');
assert.equal(await afterConnect({ pedalAsk: reply('FROST_FW:0.2.1'), catalog, records, store: { slots: 6, layout: { storage: 4 } }, site: '1.18.20', url: cu, storage: ca, confirm: async () => true, fetchFn: hitFn, wait: nowait }), 'sent');
assert.equal(hits[0], 'https://abacus.jasoncameron.dev/hit/frost-test/people'); assert.equal(hits[1], 'https://abacus.jasoncameron.dev/hit/frost-test/fw-0.2.1');

// a Google Form: the report as one line in the question's field; no field, nothing sent
const line = reportLine({ ...r, site: '1.18|x;y\n', fx: [[1, 'NOISE GATE', 2, 2], [0, 'GAIN|BOOST', 1, 0]] });
assert.match(line, /^v1\|[0-9a-f-]{36}\|1\.18 x y\|/); assert.ok(line.endsWith('|NOISE GATE;GAIN BOOST|NOISE GATE'));
assert.equal(line.split('|').length, 9);
const form = 'https://docs.google.com/forms/d/e/abc/formResponse', f = mem(); calls.length = 0;
assert.equal(await sendReport(r, { url: form, field: '', storage: f, fetchFn }), false); assert.equal(calls.length, 0);
assert.equal(await sendReport(r, { url: form, field: 'entry.123', storage: f, fetchFn, now: 7 }), true);
assert.match(calls[0].o.headers['Content-Type'], /^application\/x-www-form-urlencoded/);
assert.equal(new URLSearchParams(calls[0].o.body).get('entry.123'), reportLine(r)); assert.equal(f.getItem(KEYS.sent), '7');

// after connecting: off without a URL; asks once; a no sends nothing and is not asked again
const base = { pedalAsk: reply('FROST_FW:0.2.1'), catalog, records, store: { slots: 6, layout: { storage: 4 } }, site: '1.18.20', fetchFn };
let asked = 0; const yes = async () => (asked++, true), no = async () => (asked++, false);
calls.length = 0;
assert.equal(await afterConnect({ ...base, url: '', storage: mem(), confirm: yes }), 'off'); assert.equal(asked, 0);
const a = mem(), url = 'https://example.invalid/exec';
assert.equal(await afterConnect({ ...base, url, storage: a, confirm: no }), 'off');
assert.equal(await afterConnect({ ...base, url, storage: a, confirm: yes }), 'off'); assert.equal(asked, 1); assert.equal(calls.length, 0);
const b = mem();
assert.equal(await afterConnect({ ...base, url, storage: b, confirm: yes, now: 10 }), 'sent'); assert.equal(calls.length, 1);
assert.equal(await afterConnect({ ...base, url, storage: b, confirm: yes, now: 20 }), 'on'); assert.equal(calls.length, 1);   // within the week
assert.equal(JSON.parse(calls[0].o.body).firmware, '0.2.1');
assert.equal(await afterConnect({ ...base, url, storage: mem(), confirm: yes, records: null }), 'off');   // the demo has no records

// the collector: one row per id, newest report wins, bad reports refused, no formulas from the outside
const rows = [['id']], sheet = {
  getLastRow: () => rows.length,
  getRange: (row, col, nr = 1, nc = 1) => { const range = {
    getValues: () => rows.slice(row - 1, row - 1 + nr).map(x => x.slice(col - 1, col - 1 + nc)),
    getValue: () => rows[row - 1][col - 1],
    setValues: v => { rows[row - 1] = v[0].slice(); return range; },
    setFontWeight: () => range,   // the collector bolds the head row
  }; return range; },
  appendRow: row => rows.push(row.slice()),
};
const ctx = {
  SpreadsheetApp: { getActiveSpreadsheet: () => ({ getSheetByName: () => sheet }) },
  LockService: { getScriptLock: () => ({ waitLock() {}, releaseLock() {} }) },
  ContentService: { MimeType: { TEXT: 't' }, createTextOutput: x => ({ text: x, setMimeType() { return this; } }) },
};
vm.runInNewContext(readFileSync(new URL('../../tools/telemetry/Code.gs', import.meta.url), 'utf8') + '\nthis.doPost = doPost; this.doGet = doGet;', ctx);
const post = body => ctx.doPost({ postData: { contents: typeof body === 'string' ? body : JSON.stringify(body) } }).text;
assert.equal(post(r), 'ok'); assert.equal(rows.length, 2);
assert.equal(rows[1][0], id); assert.equal(rows[1][4], '0.2.1');
assert.ok(rows[1][8].split(';').includes(catalog.effects[22].name)); assert.ok(!rows[1][9].split(';').includes(catalog.effects[22].name));
const first = rows[1][1];
assert.equal(post({ ...r, firmware: '0.2.2' }), 'ok'); assert.equal(rows.length, 2); assert.equal(rows[1][4], '0.2.2'); assert.equal(rows[1][1], first);
assert.equal(post({ ...r, id: '0123abcd-0000-4000-8000-00000000ffff', firmware: '=HYPERLINK("x")' }), 'ok'); assert.equal(rows.length, 3); assert.equal(rows[2][4][0], "'");
for (const bad of ['not json', { ...r, v: 2 }, { ...r, id: 'x' }, { ...r, fx: 'no' }]) assert.equal(post(bad), 'bad');
assert.equal(rows.length, 3);
assert.equal(ctx.doGet().text, 'Frost usage collector: running');
console.log('telemetry: consent, weekly report, payload and the Sheets collector checks passed');
