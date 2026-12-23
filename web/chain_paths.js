// The routing the chain's selectors make, for drawing it on the board (live.js drawPaths). The pedal plays one
// chain in signal order; three utility blocks change where the sound goes (docs/Effects list.md, engine/effect.c):
//  SPLIT   the blocks before it are path A; the blocks after it start again from the clean guitar and are path B;
//          both are summed at the first RAINSEL after it (the join) or at the output. A second SPLIT before a join
//          sums A and B into the new path A (frost_split_process). A SPLIT set to MODE TAP B parts nothing: the next
//          SPLIT's path B starts where it is, and only the blocks between the two are path A (the ones before it
//          feed both paths).
//  RAINSEL (not a join) mixes the clean guitar (DRY) with what the blocks before it made.
//  LINESEL sends its input straight to the output (OUT LEVEL) as well as on to the next blocks (FX LEVEL).
export const SPLIT = 84, RAINSEL = 79, LINESEL = 78;
export const IN = -1, OUT = Infinity;

/**
 * types: the effect type of each block in signal order (empty blocks left out: they pass the sound through).
 * taps: optional, taps[i] true when block i is a SPLIT set to MODE TAP B.
 * Returns { lanes, arcs }:
 *  lanes[i]  'A' or 'B' for a block on one of a SPLIT's paths, 'A+B' for the RAINSEL that joins them, else null
 *            (the SPLIT itself too: it is where the paths part);
 *  arcs      the routes that skip blocks, each { from, to, kind, label }: from/to are block indexes, IN or OUT;
 *            kind 'clean' (path B leaves the input), 'tap' (path B leaves a TAP B), 'a' (path A goes round path B),
 *            'dry' (a RAINSEL's clean guitar) or 'out' (a LINESEL's output send).
 */
export function chainPaths(types, taps = []) {
  const lanes = types.map(() => null), arcs = [];
  let split = -1, tap = -1;   // the open SPLIT's index and the waiting TAP B's, -1 when none
  const close = to => { arcs.push({ from: split, to, kind: 'a', label: 'A' }); split = -1; };
  types.forEach((t, i) => {
    if (t === SPLIT && taps[i]) {
      if (split >= 0) close(i);   // after a SPLIT: A + B go on together, and path B will start here
      tap = i;
    } else if (t === SPLIT) {
      if (split >= 0) close(i);   // a second SPLIT: A + B become the new path A
      else for (let k = tap + 1; k < i; k++) if (lanes[k] === null && types[k] !== SPLIT) lanes[k] = 'A';
      split = i;
      arcs.push({ from: tap >= 0 ? tap : IN, to: i + 1 < types.length ? i + 1 : OUT, kind: tap >= 0 ? 'tap' : 'clean', label: 'B' });
      tap = -1;
    } else if (t === RAINSEL && split >= 0) {
      lanes[i] = 'A+B'; close(i);
    } else {
      if (split >= 0) lanes[i] = 'B';
      if (t === RAINSEL) arcs.push({ from: IN, to: i, kind: 'dry', label: 'DRY' });
      if (t === LINESEL) arcs.push({ from: i, to: OUT, kind: 'out', label: 'OUT' });
    }
  });
  if (split >= 0) close(OUT);
  return { lanes, arcs };
}

/**
 * Rails for the arcs: each arc gets the lowest level (0 = nearest the blocks) where it does not overlap an arc already
 * placed, the shortest first, so nested routes stack instead of crossing. Positions: IN = -1, OUT = n.
 */
export function railLevels(arcs, n) {
  const span = a => [a.from === IN ? -1 : a.from, a.to === OUT ? n : a.to];
  const order = arcs.map((a, i) => i).sort((x, y) => { const [a0, a1] = span(arcs[x]), [b0, b1] = span(arcs[y]); return (a1 - a0) - (b1 - b0) || x - y; });
  const levels = Array(arcs.length).fill(0), placed = [];
  for (const i of order) {
    const [a0, a1] = span(arcs[i]);
    let level = 0;
    while (placed.some(p => p.level === level && p.a0 < a1 && a0 < p.a1)) level++;
    levels[i] = level; placed.push({ a0, a1, level });
  }
  return levels;
}
