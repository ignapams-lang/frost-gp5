// The approximate DSP cost of each effect: every effect carries one, QUALITY / MODE costs match the knob's positions,
// and the room left follows the pedal's own admission rules (firmware/protocol/slots.c).
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { addCost, chainCost, costList, costText, loadedCost, percent, refusal, roomFor } from '../../web/dsp_cost.js';
const cat = JSON.parse(readFileSync(new URL('../../web/effects.json', import.meta.url)));
const { block, base, limit } = cat.dsp, E = 255;
assert.ok(base > 0 && base < limit && limit < block);
for (const [id, e] of Object.entries(cat.effects)) {
  assert.ok(Number.isInteger(e.load) && e.load > 0 && e.load < block, `${id} ${e.short}`);
  const quality = e.params.findIndex(p => p.name === 'QUALITY');
  if (quality >= 0) assert.equal(e.loadBy?.param, quality, `${e.short}: QUALITY has its costs`);
  if (e.loadBy) assert.equal(e.loadBy.costs.length, e.params[e.loadBy.param].labels.length, e.short);
  assert.match(costText(cat, e), /≈\d+/);
}
const by = s => Object.entries(cat.effects).find(([, e]) => e.short === s);
// STD before HQ whatever the switch's order; a costlier HQ.
assert.match(costText(cat, by('REVERB')[1]), /^STD ≈29% · HQ ≈42%$/);   // pedal-measured 2026-12-17
assert.match(costText(cat, by('NAM')[1]), /^STD ≈15% · HQ ≈28%$/);
assert.match(costText(cat, by('SPACE')[1]), /^≈15–25% DSP$/);
assert.match(costList(cat, by('SPACE')[1]), /^ROOM ≈15% DSP, HALL/);
// The chain: the empty board's cost, then each block at its present quality.
const none = Array(9).fill(E), [rt, rev] = by('REVERB'), types = [Number(rt), ...none.slice(1)];
assert.equal(chainCost(cat, none), base);
const std = [...rev.params.map(p => p.initial)], hq = [...std]; hq[rev.loadBy.param] = 1;
assert.equal(chainCost(cat, types, { 0: { type: Number(rt), values: std } }), base + rev.loadBy.costs[0]);
assert.equal(chainCost(cat, types, { 0: { type: Number(rt), values: hq } }), base + rev.loadBy.costs[1]);
assert.equal(chainCost(cat, types, { 0: { type: 4, values: [1] } }), base + rev.load, 'values of another effect are not used');
assert.equal(loadedCost(rev, undefined), rev.load);
// Room: the block being replaced gives its cost back; a NAM is admitted at STANDARD when ENHANCED does not fit.
const [ot, oct] = by('OCTAVE'), [nt, nam] = by('NAM'), full = [Number(ot), ...none.slice(1)];
assert.equal(roomFor(cat, full, {}, 0).left, percent(cat, limit - base));
assert.equal(roomFor(cat, full, {}, 0).fits(ot, oct), true);
assert.equal(roomFor(cat, full, {}, 1).fits(ot, oct), false);
assert.equal(addCost(nt, nam), Math.min(...nam.loadBy.costs));
// One delay-memory effect at a time (DIGI, SHIMMER, REVERSE, LOFI ...), whatever the DSP left; REVERB has its own room.
const id = s => Number(by(s)[0]), chain = (...s) => [...s.map(id), ...Array(9 - s.length).fill(E)];
for (const s of ['REVERSE', 'LOFI', 'DUCKVERB', 'SHIMMER', 'TAPE']) assert.deepEqual(refusal(cat, chain('DIGI'), {}, 1, id(s)), { kind: 'shared', with: id('DIGI') }, s);
assert.equal(refusal(cat, chain('DIGI'), {}, 0, id('LOFI')), null, 'replacing the delay itself is fine');
assert.equal(refusal(cat, chain('DIGI'), {}, 1, id('SPACE')), null);
// 2026-12-17: the clean amps' code is 1,600 bytes and the lead amps' 3,472 (was 4,440 for all seven): the full chains use a lead amp
assert.equal(refusal({ ...cat, codePool2: undefined }, chain('UK-800', 'IR', 'OBSESS', 'MOUSE'), {}, 4, id('LOFI'))?.kind, 'memory');
assert.equal(refusal(cat, chain('UK-800', 'NAM', 'OCTAVE', 'MOUSE'), {}, 4, id('LOFI'))?.kind, 'memory', 'both pools full');
assert.equal(refusal(cat, chain('US-DLX', 'US-DBL'), {}, 2, id('CHIME')), null, 'the amp heads share their code');
// The second pool (firmware with codePool2): the same chain fits, but an effect never crosses from one pool to the other.
const two = { ...cat, codePool: 10496, codePool2: 7168 };
assert.equal(refusal(two, chain('UK-800', 'IR', 'OBSESS', 'MOUSE'), {}, 4, id('LOFI')), null);
const sized = (pool, pool2, ...sizes) => ({ rooms: [], codePool: pool, codePool2: pool2, effects: Object.fromEntries(sizes.map((n, i) => [i, { code: [i, n] }])) });
assert.equal(refusal(sized(100, 60, 60, 60, 40), [0, 1, E], {}, 2, 2), null, 'an uneven split that fits');
assert.equal(refusal(sized(100, 60, 70, 70), [0, E], {}, 1, 1)?.kind, 'memory', '140 of 160, but neither fits the second pool');
assert.equal(refusal(sized(100, undefined, 60, 60), [0, E], {}, 1, 1)?.kind, 'memory', 'one pool as before');
assert.equal(refusal(cat, chain('OCTAVE', 'SPACE'), {}, 2, id('CALI'))?.kind, 'dsp');
assert.equal(costText(cat, by('SHIMMER')[1]), '≈15% DSP', 'the same cost at both qualities is said once');
// A catalog without costs (an older effects.json) shows nothing.
assert.equal(roomFor({ effects: {} }, none, {}, 0), null); assert.equal(costText({ effects: {} }, rev), '');
console.log(`${Object.keys(cat.effects).length} effects carry a DSP cost; limit ${percent(cat, limit)}%`);
