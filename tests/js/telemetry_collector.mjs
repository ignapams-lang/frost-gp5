// tools/telemetry/Code.gs: the collector's rows and its summary (summary_), run outside Apps Script.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';

const code = readFileSync(new URL('../../tools/telemetry/Code.gs', import.meta.url), 'utf8');
const ctx = vm.createContext({});
vm.runInContext(code + '\n;globalThis.reportRow_ = reportRow_; globalThis.summary_ = summary_; globalThis.HEAD = HEAD;', ctx);
const { reportRow_, summary_, HEAD } = ctx;

const id = n => `0000000${n}-0000-4000-8000-000000000000`;
const report = (n, fw, fx) => ({ v: 1, id: id(n), site: '1.18.24', firmware: fw, storage: 4, slots: 60, presets: 5, fx });
const row = (n, fw, fx, last) => { const r = reportRow_(report(n, fw, fx)); r[1] = r[2] = last; return r; };

const r1 = reportRow_(report(1, '0.3.0', [[3, 'CABINET IR', 4, 4], [17, 'DIGITAL DELAY', 2, 0]]));
assert.equal(r1.length, HEAD.length, 'a row fills every column');
assert.equal(r1[10], '3;17', 'effect ids in a preset'); assert.equal(r1[11], '3', 'effect ids switched on');
assert.equal(r1[9], 'CABINET IR', 'names switched on');
assert.equal(reportRow_({ ...report(2, 'x', []), id: 'not-an-id' }), null, 'a bad report is refused');
assert.equal(reportRow_(report(2, '=cmd()', []))[4], "'=cmd()", 'never read as a formula');

const now = new Date('2026-12-21T12:00:00Z'), old = new Date('2026-10-01T00:00:00Z');
const s = summary_([
  row(1, '0.3.0', [[3, 'CAB', 4, 4], [17, 'DIGI', 2, 0]], now),
  row(2, '0.3.0', [[3, 'CAB', 1, 1]], old),
  row(3, '', [[17, 'DIGI', 1, 1]], now),
  ['', null, null],   // an empty line in the sheet
], now);
assert.equal(s.v, 1); assert.equal(s.people, 3); assert.equal(s.active30, 2);
assert.deepEqual(JSON.parse(JSON.stringify(s.firmware)), [['0.3.0', 2], ['unknown', 1]]);
assert.deepEqual(JSON.parse(JSON.stringify(s.fx)), { 3: [2, 2], 17: [2, 1] });
assert.equal(s.updated, now.toISOString());
console.log('collector rows and summary: OK');
