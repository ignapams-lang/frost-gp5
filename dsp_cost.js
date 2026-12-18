// What each effect costs the pedal's DSP, in the same percent the pedal's screen shows (100 % = one audio block's time).
// The costs come from the firmware's own admission table (engine/load_budget.h) through effects.json: catalog.dsp
// { block, base, limit } and, per effect, `load` (what the pedal counts when it is added) and `loadBy` { param, costs }
// for the effects whose QUALITY or MODE changes the cost. They are approximate: some are emulator estimates.
const EMPTY = 255;
const WORDS = { ENHANCED: 'HQ', STANDARD: 'STD' };

/** Cycles as whole percent of the block; null when the catalog carries no costs. */
export const percent = (catalog, cycles) => catalog?.dsp ? Math.round(cycles * 100 / catalog.dsp.block) : null;
/** The cost of a loaded effect, with its present QUALITY / MODE when `values` is known. */
export function loadedCost(eff, values) {
  if (!eff) return 0;
  const v = eff.loadBy ? values?.[eff.loadBy.param] : undefined;
  return (v === undefined ? undefined : eff.loadBy.costs[Math.round(v)]) ?? eff.load ?? 0;
}
/** The least the pedal needs free to add the effect: its table cost, except that a NAM starts in STANDARD on a full chain. */
export const addCost = (type, eff) => Number(type) === 33 && eff.loadBy ? Math.min(...eff.loadBy.costs) : eff.load ?? 0;
/** Cycles of the chain. vals: the slots' { type, values } as read from the pedal; skip: a slot to leave out. */
export function chainCost(catalog, types, vals = {}, skip = null) {
  return types.reduce((sum, t, s) => s === skip || t === EMPTY ? sum
    : sum + loadedCost(catalog.effects[t], vals?.[s]?.type === t ? vals[s].values : undefined), catalog.dsp?.base ?? 0);
}
/** "≈15% DSP", "STD ≈24% · HQ ≈40%" (the lighter first) or, over more than two modes, "≈15–25% DSP". Empty without costs. */
export function costText(catalog, eff) {
  if (!catalog?.dsp || eff?.load == null) return '';
  const by = eff.loadBy, pc = c => percent(catalog, c);
  if (!by) return `≈${Math.max(1, pc(eff.load))}% DSP`;
  if (by.costs.length > 2) return `≈${pc(Math.min(...by.costs))}–${pc(Math.max(...by.costs))}% DSP`;
  const p = eff.params[by.param];
  if (new Set(by.costs.map(pc)).size === 1) return `≈${pc(by.costs[0])}% DSP`;   // the switch changes the sound, not the cost
  return by.costs.map((c, i) => ({ c, word: WORDS[p.labels[i]] || p.labels[i] }))
    .sort((a, b) => (b.word === 'STD') - (a.word === 'STD') || a.c - b.c).map(o => `${o.word} ≈${pc(o.c)}%`).join(' · ');
}
/** Every position of the switch that changes the cost, for its tooltip: "ROOM ≈15% DSP, HALL ≈15% DSP, ...". */
export function costList(catalog, eff) {
  const by = eff?.loadBy;
  if (!catalog?.dsp || !by) return '';
  return by.costs.map((c, i) => `${WORDS[eff.params[by.param].labels[i]] || eff.params[by.param].labels[i]} ≈${percent(catalog, c)}% DSP`).join(', ');
}
/** The room for an effect in slot s (what is there now is replaced): percents, and whether the pedal should take it. */
export function roomFor(catalog, types, vals, s) {
  if (!catalog?.dsp) return null;
  const left = catalog.dsp.limit - chainCost(catalog, types, vals, s);
  return { used: percent(catalog, chainCost(catalog, types, vals)), left: Math.max(0, percent(catalog, left)), limit: percent(catalog, catalog.dsp.limit),
    fits: (type, eff) => addCost(type, eff) <= left };
}
/**
 * Whether the types' code fits the pedal's effect memory: effects with the same code (the amp heads) are counted once.
 * With a second pool (codePool2) the code may be shared out between the two, and no effect crosses from one to the other.
 */
function codeFits(catalog, types) {
  const sizes = [...new Map(types.map(t => catalog.effects[t]?.code).filter(Boolean)).values()], total = sizes.reduce((a, b) => a + b, 0);
  let first = new Set([0]);   // every amount the first pool can be filled to
  for (const n of sizes) first = new Set([...first, ...[...first].map(u => u + n).filter(u => u <= catalog.codePool)]);
  return total - Math.max(...first) <= (catalog.codePool2 || 0);
}
/**
 * Why the pedal would refuse effect `type` in slot s, or null. The same checks as the firmware's route admission
 * (firmware/protocol/route_large.c, firmware.h frost_ovl_fits, engine/load_budget.h):
 *  { kind: 'shared', with } the effect `with` (a type on the board) already uses the memory both need,
 *  { kind: 'memory' } the chain's effect code would not fit (CHAIN TOO BIG), { kind: 'dsp' } too heavy (DSP LIMIT).
 */
export function refusal(catalog, types, vals, s, type) {
  const eff = catalog?.effects[type], others = types.filter((t, i) => i !== s && t !== EMPTY);
  if (!eff || types[s] === Number(type)) return null;
  const same = eff.room ? others.filter(t => catalog.effects[t]?.room === eff.room) : [];
  if (eff.room && catalog.rooms && same.length >= catalog.rooms[eff.room]) return { kind: 'shared', with: same[0] };
  if (catalog.codePool && !codeFits(catalog, [...others, Number(type)])) return { kind: 'memory' };
  return roomFor(catalog, types, vals, s)?.fits(type, eff) === false ? { kind: 'dsp' } : null;
}
