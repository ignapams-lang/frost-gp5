// GAIN (type 0) and HLPF (type 37) took the places of two pairs of effects: GAIN + BOOST (57) and HPF + LPF (38).
// effects.json describes the merged ones. A pedal with an earlier Frost still has the old pairs, with GAIN as 0..100
// (not decibels) and HPF with three settings, so the page follows the pedal it is connected to: the number of settings
// a block answers with (7E 14) says which of the two it has.
const OLD = {
  0: { short: 'GAIN', name: 'INPUT GAIN', category: 6, load: 3700, params: [{ name: 'GAIN', unit: '', min: 0, max: 100, step: 1, initial: 25, scale: 1 }] },
  37: { short: 'HPF', name: 'HIGH PASS FILTER', category: 6, load: 12800, code: [37, 288], params: [
    { name: 'FREQ', unit: 'HZ', min: 20, max: 18000, step: 10, initial: 80, scale: 1 },
    { name: 'Q', unit: '', min: 50, max: 200, step: 1, initial: 71, scale: 100 },
    { name: 'SLOPE', unit: '', min: 0, max: 1, step: 1, initial: 0, scale: 1, labels: ['12 DB', '24 DB'] }] },
};
const merged = new WeakMap();   // catalog -> its own entries and picker, to go back to
/** Whether `catalog` now describes the separate GAIN, BOOST, HPF and LPF of an earlier Frost. */
export const isOld = catalog => merged.has(catalog);
/** Which ones a pedal has, from a block it reported: true = the old pairs, false = merged, null = the block does not tell. */
export function oldPair(type, count) {
  if (type === 38 || type === 57) return true;
  if (type === 0) return count === 1 ? true : count === 2 ? false : null;
  if (type === 37) return count === 3 ? true : count === 6 ? false : null;
  return null;
}
/** Make `catalog` describe the old pairs or the merged effects. Returns whether anything changed. */
export function useOldPairs(catalog, old) {
  if (!catalog || old == null || old === isOld(catalog)) return false;
  if (old) {
    merged.set(catalog, { 0: catalog.effects[0], 37: catalog.effects[37], picker: catalog.picker });
    Object.assign(catalog.effects, OLD);
    const after = (list, type, add) => list.includes(type) && !catalog.picker.flat().includes(add) ? list.flatMap(t => t === type ? [t, add] : [t]) : list;
    catalog.picker = catalog.picker.map(list => after(after(list, 37, 38), 40, 57));   // LPF beside HPF, BOOST beside RANGER, as they were
  } else {
    const m = merged.get(catalog); catalog.effects[0] = m[0]; catalog.effects[37] = m[37]; catalog.picker = m.picker; merged.delete(catalog);
  }
  return true;
}
// Settings added at the end of an effect: BREAK (12) and MOUSE (15) got a switch as their fourth setting, and the
// guitar models INSTR (GTR / BASS) as their last. A pedal with an earlier Frost answers a block with fewer settings.
const SWITCHED = { 12: [3], 15: [3] };   // earlier counts besides the one without INSTR
const whole = new WeakMap();   // the entry without its trailing settings -> the whole one
/** Show only the settings the pedal's block has (count = its settings): the switch of BREAK or MOUSE, INSTR.
 *  Returns whether anything changed. */
export function fitSwitch(catalog, type, count) {
  const now = catalog?.effects[type];
  if (!now || !count) return false;
  const e = whole.get(now) || now, allowed = [...(SWITCHED[type] || [])];
  if (e.params[e.params.length - 1]?.name === 'INSTR') allowed.push(e.params.length - 1);
  if (count !== e.params.length && !allowed.includes(count)) return false;
  if (count === now.params.length) return false;
  if (count === e.params.length) { catalog.effects[type] = e; return true; }
  const old = { ...e, params: e.params.slice(0, count) }; whole.set(old, e); catalog.effects[type] = old;
  return true;
}
/** Back to the effects of effects.json, before another pedal is read. */
export function wholeCatalog(catalog) {
  for (const t in catalog?.effects || {}) if (whole.has(catalog.effects[t])) catalog.effects[t] = whole.get(catalog.effects[t]);
  return useOldPairs(catalog, false);
}
/** What a pedal with the merged effects plays for a block of an earlier preset: { type, values }, floats as stored
 *  (firmware/controller/preset_store.h store_record_to_words does the same when it loads one). */
export function playedBlock(type, v) {
  if (type === 38) return { type: 37, values: [20, 0.71, v[0] ?? 8000, v[1] ?? 0.71, 0, v[2] ?? 0] };
  if (type === 37 && v.length <= 3) return { type, values: [v[0] ?? 80, v[1] ?? 0.71, 18000, 0.71, v[2] ?? 0, v[2] ?? 0] };
  if (type === 57) return { type: 0, values: [v[0] ?? 0, v[1] ?? 0] };
  if (type === 0 && v.length < 2) { const g = v[0] ?? 1; return { type, values: [g > 0.0001 ? Math.max(-24, Math.min(24, 20 * Math.log10(g))) : -24, 0] }; }
  return { type, values: v };
}
