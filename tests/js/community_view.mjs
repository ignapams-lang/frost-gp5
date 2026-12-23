// community_view.js: the Effect usage page keeps the last counts and shows them at once.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { cachedCounts, keepCounts, snapshotCounts, CACHE_KEY, DAY } from '../../web/community_view.js?v=1.18.38';
const catalog = JSON.parse(readFileSync(new URL('../../web/effects.json', import.meta.url)));
const mem = new Map(), storage = { getItem: k => mem.get(k) ?? null, setItem: (k, v) => mem.set(k, String(v)) };
assert.equal(cachedCounts(storage), null, 'nothing kept yet');
const counts = { people: 3, firmware: [['0.3.0', 3]], unread: 0, effects: [{ type: 3, name: 'CABINET IR', presets: 3, on: 3 }], catalog };
keepCounts(storage, counts, 1000);
const kept = cachedCounts(storage);
assert.equal(kept.at, 1000); assert.equal(kept.counts.people, 3); assert.equal(kept.counts.catalog, undefined, 'the catalog is not stored');
mem.set(CACHE_KEY, '{broken'); assert.equal(cachedCounts(storage), null, 'a broken entry is ignored');
assert.equal(DAY, 86400000);
const snap = JSON.parse(readFileSync(new URL('../../web/stats_before_sheets.json', import.meta.url)));
const s = snapshotCounts(snap, catalog);
assert.equal(s.people, 7); assert.deepEqual(s.firmware[0], ['0.2.1', 4]);
assert.equal(s.effects[0].type, 3, 'the most used effect first'); assert.equal(s.effects[0].presets, 7);
console.log('community view cache: OK');
