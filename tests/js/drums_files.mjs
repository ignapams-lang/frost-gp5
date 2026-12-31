// The user's own drums (web/drums_files.js): kits from sounds, rhythms from MIDI files, and what the engine does with them.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
const version = readFileSync(new URL('../../web/app.js', import.meta.url), 'utf8').match(/export const VERSION = '([^']+)'/)[1];
const E = await import(`../../web/drums_engine.js?v=${version}`), F = await import(`../../web/drums_files.js?v=${version}`);
const { DrumsEngine, RITMOS, KITS, ESTADO, PRIMER_PROPIO, PRIMER_KIT_PROPIO, ponerPropio, variaciones, generoDe, leerKit } = E;
const run = (e, n) => { const l = new Float32Array(n), r = new Float32Array(n); e.process(l, r, n); return l; };

// Every rhythm written out as MIDI reads back with its hits, tempo and time signature.
for (let i = 0; i < PRIMER_PROPIO; i++) {
  const r = RITMOS[i], m = F.leerMidi(F.ritmoMidi(i));
  const n = r.tocado ? [r.tocado.a, r.tocado.b, ...r.tocado.rellenos, r.tocado.fin].reduce((s, x) => s + (x?.golpes.length || 0), 0) : r.filas.reduce((s, f) => s + f.slice(0, r.pasosCompas * r.compases).replace(/\./g, '').length, 0);
  assert.equal(m.notas.length, n, r.nombre); assert.equal(m.num, r.pasosCompas / 4); assert.ok(Math.abs(m.bpm - r.bpm) <= 1, r.nombre);
}
// A rhythm of one's own: the verse first, then the rest; it plays where the file says, and an empty place is in no style.
const rock = F.leerMidi(F.ritmoMidi(1)), funk = F.leerMidi(F.ritmoMidi(RITMOS.findIndex(r => r.nombre === 'Funk played')));
assert.throws(() => F.armarRitmo(rock, 'B', 'Mine', 4), /verse/);
assert.throws(() => F.armarRitmo({ notas: [{ t: 0, nota: 60, vel: 9 }], bpm: 120, num: 4, den: 4 }, 'A', 'x', 0), /No drum notes/);
assert.throws(() => F.leerMidi(new TextEncoder().encode('hello')), /not a MIDI/);
assert.throws(() => F.armarRitmo({ ...rock, num: 7 }, 'A', 'x', 0), /4\/4/);
let mine = F.armarRitmo(rock, 'A', 'Mine', 4);
mine = F.armarRitmo(funk, 'B', 'Mine', 4, mine); mine = F.armarRitmo(funk, 'R', 'Mine', 4, mine); mine = F.armarRitmo(rock, 'F', 'Mine', 4, mine);
assert.deepEqual(mine.secciones.map(s => s[0]), ['A', 'B', 'R', 'F']);
assert.deepEqual(F.armarRitmo(rock, 'A', 'Mine', 4, mine).secciones.map(s => s[0]), ['A', 'B', 'R', 'F']);
const before = variaciones(4).length;
assert.ok(ponerPropio(0, JSON.parse(JSON.stringify(mine)))); assert.equal(variaciones(4).length, before + 1); assert.equal(generoDe(PRIMER_PROPIO), 4);
{
  const e = new DrumsEngine(48000), hits = [];
  let at = 0;
  e.setSettings({ estilo: PRIMER_PROPIO, bpm: 120 }); e.testigo = (p, f, w) => hits.push([at + w, p]); e.order('TOCAR');
  for (; at < 96000; at++) run(e, 1);
  const kicks = hits.filter(h => h[1] === 0).map(h => h[0]);
  assert.deepEqual(kicks, [0, 60000]);                          // Rock 1: the one and the and of three
}
assert.equal(ponerPropio(1, { ...mine, secciones: [['A', '1: 999,0,50']] }), false);             // outside its bar
assert.ok(ponerPropio(0, null)); assert.equal(variaciones(4).length, before);

// A kit of one's own: the attack found, layers from loud to soft, and it comes in at the bar, not before.
const tone = (n, g) => { const l = new Float32Array(n + 100); for (let i = 0; i < n; i++) l[i + 100] = g * Math.sin(i / 9) * Math.exp(-i / 3000); return { l, r: l }; };
assert.throws(() => F.armarKit(KITS.slice(0, 9).map(() => [])), /at least one/);
const built = F.armarKit([[tone(9000, 0.2), tone(9000, 0.9)], [tone(5000, 0.5)], [], [], [], [], [], [], []]);
assert.equal(built.golpes, 3);
const lines = built.texto.trim().split('\n').map(x => x.split('\t').map(Number));
assert.equal(lines[0][1], 0); assert.ok(lines[1][1] < -12 && lines[1][1] > -14); assert.ok(lines[0][4] < 9000 && lines[0][4] > 8900);
const kit = leerKit(built.texto, built.audio); assert.ok(kit);
{
  const e = new DrumsEngine(48000);
  e.setSettings({ estilo: 1, bpm: 120 }); e.order('TOCAR'); run(e, 1000);
  e.setSettings({ kit: PRIMER_KIT_PROPIO }); e.setMuestras(kit); run(e, 90000); assert.equal(e._muestras, null, 'the bar is not over');
  run(e, 6000); assert.equal(e._muestras, kit);
  e.setSettings({ kit: 2 }); run(e, 96000); assert.equal(e._muestras, null);
  e.setMuestras(kit, PRIMER_KIT_PROPIO); run(e, 1000); assert.equal(e._candidato, null, 'one no longer wanted is dropped');
}
// MIDI pads play it, drums stopped or not.
assert.deepEqual(F.golpeMidi([0x99, 36, 100]), { piece: 0, velocity: 100 });
assert.equal(F.golpeMidi([0x99, 36, 0]), null); assert.equal(F.golpeMidi([0x90, 60, 100]), null); assert.equal(F.golpeMidi([0xf8]), null);
{
  const e = new DrumsEngine(48000);
  e.tocarPieza(1, 100); assert.ok(run(e, 2000).some(x => Math.abs(x) > 0.05)); assert.equal(e.estado, ESTADO.CALLADA);
}
// Forty hits at once: never more than 32 and the ones that fade, and no jump.
{
  const e = new DrumsEngine(48000);
  for (let i = 0; i < 60; i++) { e.tocarPieza(5, 100); run(e, 40); }
  assert.ok(e._voces.filter(v => v.pieza >= 0 && !v.apagado).length <= 32);
}
// Start with the intro.
{
  const e = new DrumsEngine(48000);
  e.setSettings({ conIntro: true, bpm: 240 }); e.order('TOCAR'); run(e, 10); assert.equal(e.estado, ESTADO.CUENTA);
  run(e, 48100); assert.equal(e.estado, ESTADO.TOCANDO);
}
console.log('own drums ok');
