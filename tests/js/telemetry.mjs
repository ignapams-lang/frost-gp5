// Opt-in usage report (web/telemetry.js) and its Google Sheets collector (tools/telemetry/Code.gs). Host evidence only.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';
import { KEYS, EVERY, TELEMETRY_URL, consent, setConsent, installId, due, firmwareVersion, usageReport, reportLine, sendReport, afterConnect } from '../../web/telemetry.js?v=1.18.3';
import { buildPresetRecord } from '../../web/demo_store.js?v=1.18.3';
const catalog = JSON.parse(readFileSync(new URL('../../web/effects.json', import.meta.url)));
const E = 255;
const rec = (name, types, enabled) => buildPresetRecord(name, { types, enabled, values: types.map(() => []), order: types.map((_, i) => i), cabs: types.map(() => 0) });
const mem = () => { const m = new Map(); return { getItem: k => (m.has(k) ? m.get(k) : null), setItem: (k, v) => m.set(k, String(v)), removeItem: k => m.delete(k), m }; };

assert.equal(TELEMETRY_URL, '', 'the collector stays off until its URL is set on purpose');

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
const r = usageReport({ id, site: '1.18.3', firmware: '0.2.1', storage: 4, slots: 6, catalog, records });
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
const base = { pedalAsk: reply('FROST_FW:0.2.1'), catalog, records, store: { slots: 6, layout: { storage: 4 } }, site: '1.18.3', fetchFn };
let asked = 0; const yes = async () => (asked++, true), no = async () => (asked++, false);
calls.length = 0;
assert.equal(await afterConnect({ ...base, storage: mem(), confirm: yes }), 'off'); assert.equal(asked, 0);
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
  getRange: (row, col, nr = 1, nc = 1) => ({
    getValues: () => rows.slice(row - 1, row - 1 + nr).map(x => x.slice(col - 1, col - 1 + nc)),
    getValue: () => rows[row - 1][col - 1],
    setValues: v => { rows[row - 1] = v[0].slice(); },
  }),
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
