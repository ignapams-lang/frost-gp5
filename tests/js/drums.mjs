// Drums engine (web/drums_engine.js): the MX5 Bateria port - 109 written patterns and 28 played ones in 13 styles, 11 kits,
// 20 factory presets, synthesis, fills, groove, humanize, drive, reverb, click mode and orders.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
const version = readFileSync(new URL('../../web/app.js', import.meta.url), 'utf8').match(/export const VERSION = '([^']+)'/)[1];
const E = await import(`../../web/drums_engine.js?v=${version}`);
const {
  RITMOS, NRITMOS, KITS, GENEROS, PRESETS, NPRESETS, SUBDIVISIONES, GRUPOS, RELLENOS, GROOVES, CLICS,
  ESTADO, DrumsEngine, presetSettings, leerKit, kitDeGenero, generoDe, variaciones, otraVariacion, otroGenero,
} = E;

assert.equal(NRITMOS, 141); assert.equal(E.NESCRITOS, 109); assert.equal(E.PRIMER_PROPIO, 137);
assert.equal(RITMOS.length, NRITMOS);
assert.equal(KITS.length, 15);
assert.deepEqual(KITS.map(k => !!k.muestras), KITS.map((_, i) => i > 4));
assert.equal(GENEROS.length, 13);
assert.equal(PRESETS.length, 20);
assert.equal(NPRESETS, 20);
assert.deepEqual(GROOVES, ['Original', '8ths', '16ths', 'Quarters', 'Loose']);
assert.equal(RELLENOS.length, 8);
assert.equal(CLICS.length, 5);
assert.equal(SUBDIVISIONES.length, 4);
assert.deepEqual(GRUPOS, ['Kick', 'Snare', 'Toms', 'Cymbals']);

// Every rhythm has a valid name, steps per bar and one or more rows; every style has variations.
const byGenre = GENEROS.map((_, g) => variaciones(g));
assert.equal(byGenre.reduce((n, list) => n + list.length, 0), E.PRIMER_PROPIO);      // the user's four places are empty
for (const [g, list] of byGenre.entries()) assert.ok(list.length > 0, `style ${GENEROS[g]} has rhythms`);
for (const [i, r] of RITMOS.entries()) {
  assert.ok(typeof r.nombre === 'string' && r.nombre.trim(), `pattern ${i} has a name`);
  assert.ok([12, 16, 24, 32, 48].includes(r.pasosCompas) || r.pasosCompas % 12 === 0 || r.pasosCompas % 16 === 0, r.nombre);
  assert.ok(r.compases >= 1 && r.compases <= 4, r.nombre);
  if (r.genero !== undefined) { assert.ok(r.propio !== undefined ? !r.tocado : r.tocado.rellenos.length >= 2, r.nombre); continue; }
  assert.ok(r.filas.some(f => typeof f === 'string' && /[xX]/.test(f)), `${r.nombre} has hits`);
  assert.ok(generoDe(i) >= 0 && generoDe(i) < GENEROS.length, r.nombre);
}
assert.equal(GENEROS[generoDe(RITMOS.findIndex(r => r.nombre === 'Rock 1'))], 'Rock');
assert.equal(GENEROS[generoDe(RITMOS.findIndex(r => r.nombre === 'Bossa'))], 'Latin');
assert.equal(GENEROS[generoDe(RITMOS.findIndex(r => r.nombre === 'Swing'))], 'Jazz');
assert.equal(GENEROS[generoDe(RITMOS.findIndex(r => r.nombre === 'Waltz 1 (3/4)'))], '3/4');
assert.equal(GENEROS[generoDe(RITMOS.findIndex(r => r.nombre === 'Metronome'))], 'Basics');
assert.equal(variaciones(generoDe(4)).includes(4), true);
assert.ok(otraVariacion(1, 1) !== 1 || variaciones(generoDe(1)).length === 1);
assert.ok(otroGenero(1, 1) !== 1);

// Presets: all 20 are valid styles, tempos and mixes, and apply to the engine as settings.
for (const [i, p] of PRESETS.entries()) {
  assert.ok(p.nombre && p.estilo >= 0 && p.estilo < NRITMOS, `preset ${i}`);
  assert.ok(p.bpm >= 30 && p.bpm <= 300, p.nombre);
  assert.ok(p.kit >= 0 && p.kit < KITS.length, p.nombre);
  assert.ok(p.nivel.length === 4 && p.nivel.every(v => v >= 0 && v <= 150), p.nombre);
  const eng = new DrumsEngine(48000);
  eng.applyPreset(p);
  const s = eng.settings();
  const fromPreset = presetSettings(p);
  assert.equal(s.estilo, fromPreset.estilo);
  assert.equal(s.bpm, fromPreset.bpm);
  assert.equal(s.kit, fromPreset.kit);
  assert.equal(s.volumen, fromPreset.volumen);
  assert.deepEqual(s.nivel, fromPreset.nivel);
}

// Defaults and clamping.
{
  const e = new DrumsEngine(48000);
  const d = e.settings();
  assert.equal(d.estilo, 1); assert.equal(d.bpm, 110); assert.equal(d.volumen, 0.7);
  assert.equal(d.kit, 0); assert.equal(d.intensidad, 50); assert.equal(d.relleno, undefined);
  assert.equal(d.queRelleno, 2); assert.equal(d.groove, 0); assert.equal(d.cantidad, 50);
  assert.equal(d.clic, false); assert.equal(d.golpes, 4); assert.equal(d.subdivision, 1);
  assert.deepEqual(d.nivel, [100, 100, 100, 100]);
  const c = e.setSettings({ bpm: 5, kit: 99, intensidad: -4, nivel: [500, -2, 100, 151], golpes: 99, clave: 7 });
  assert.equal(c.bpm, 30); assert.equal(c.kit, 14); assert.equal(c.intensidad, 0);
  assert.deepEqual(c.nivel, [150, 0, 100, 150]); assert.equal(c.golpes, 8); assert.equal(c.clave, undefined);
  e.setSettings({ bpm: 999 }); assert.equal(e.settings().bpm, 300);
  const snap = e.snapshot();
  for (const k of ['estado', 'parte', 'pulso', 'avance', 'relleno', 'compas', 'hastaCompas']) assert.ok(k in snap, k);
  assert.equal(snap.estado, ESTADO.CALLADA);
  assert.equal(snap.compas, 0); assert.equal(snap.hastaCompas, 0);
}

function render(engine, samples, rate = 48000) {
  const l = new Float32Array(samples), r = new Float32Array(samples);
  const chunk = new Float32Array(samples), chunkR = new Float32Array(samples);
  engine.process(chunk, chunkR, samples);
  l.set(chunk); r.set(chunkR);
  return [l, r];
}
function peakOf(l, r) {
  let p = 0; for (let i = 0; i < l.length; i++) { const a = Math.abs(l[i]), b = Math.abs(r[i]); if (a > p) p = a; if (b > p) p = b; } return p;
}
function finite(l, r) { for (let i = 0; i < l.length; i++) if (!Number.isFinite(l[i]) || !Number.isFinite(r[i])) return false; return true; }

// Playing a pattern: bar length follows the tempo, stereo drums are audible, the state advances.
{
  const rate = 48000, e = new DrumsEngine(rate);
  e.setSettings({ estilo: RITMOS.findIndex(r => r.nombre === 'Rock 1'), bpm: 120, volumen: 0.8, reverb: 10, drive: 5 });
  e.order('TOCAR');
  const bar = Math.round(rate * 60 / 120 / 4 * RITMOS[e.settings().estilo].pasosCompas);
  const [l, r] = render(e, bar * 2);
  assert.ok(finite(l, r));
  assert.ok(peakOf(l, r) > 0.05 && peakOf(l, r) < 4, `audible peak ${peakOf(l, r)}`);
  let diff = 0; for (let i = 0; i < l.length; i++) diff = Math.max(diff, Math.abs(l[i] - r[i]));
  assert.ok(diff > 1e-4, 'stereo pan differs');
  const snap = e.snapshot();
  assert.equal(snap.estado, ESTADO.TOCANDO);
  assert.equal(snap.compas, bar);
  assert.ok(snap.avance > 0 && snap.avance <= 100);
  assert.ok(snap.pulso >= 0 && snap.pulso < 4);
  assert.ok(snap.hastaCompas > 0 && snap.hastaCompas <= bar);
  // Stop silences the sequencer, and the tail fades to exact silence when the voices end.
  e.order('PARAR');
  const [l2, r2] = render(e, rate * 2);
  assert.equal(e.snapshot().estado, ESTADO.CALLADA);
  assert.ok(peakOf(l2, r2) > 0);
  const [l3, r3] = render(e, rate);
  assert.ok(peakOf(l3, r3) < 1e-5, 'silence after stop');
}

// Every rhythm is audible with at least one hit over its first bar, at any kit.
for (let i = 0; i < E.PRIMER_PROPIO; i++) {
  const rate = 16000, e = new DrumsEngine(rate);
  const r = RITMOS[i];
  e.setSettings({ estilo: i, bpm: 220, volumen: 1, humano: 0, reverb: 0, drive: 0 });
  e.order('TOCAR');
  const len = Math.ceil(rate * 60 / 220 / 4 * Math.max(r.pasosCompas, 16) * Math.min(2, r.compases));
  const [l, rr] = render(e, len);
  assert.ok(finite(l, rr), r.nombre);
  assert.ok(peakOf(l, rr) > 1e-4, `audible: ${r.nombre}`);
}
// The five synthesized kits sound different (a recorded one plays as Studio until it is read).
{
  const rate = 16000, sigs = new Set();
  for (let k = 0; k < 5; k++) {
    const e = new DrumsEngine(rate);
    e.setSettings({ estilo: 1, bpm: 120, kit: k, reverb: 0, drive: 0, humano: 0, intensidad: 50 });
    e.order('TOCAR');
    const [l, r] = render(e, rate);
    let sum = 0; for (let i = 0; i < l.length; i++) sum += Math.abs(l[i]) + Math.abs(r[i]);
    sigs.add(sum.toFixed(4));
  }
  assert.equal(sigs.size, 5);
}
// Fills: every fill and rotation mode triggers the half-bar fill, and Part A/B toggles with a fill.
{
  const rate = 16000, e = new DrumsEngine(rate);
  e.setSettings({ estilo: 1, bpm: 200, queRelleno: 0 });
  e.order('TOCAR');
  render(e, Math.round(rate * 60 / 200 / 4 * 8));
  e.order('RELLENO');
  render(e, 200);
  assert.equal(e.snapshot().relleno, true);
  e.order('PARTE');
  render(e, 200);
  assert.equal(e.snapshot().parte, 1);
  e.order('PARTE');
  render(e, 200);
  assert.equal(e.snapshot().parte, 0);
  // Ending: FINAL plays the fill, then TERMINANDO, then a last hit stops the sequencer.
  e.order('FINAL');
  render(e, rate * 4);
  assert.equal(e.snapshot().estado, ESTADO.CALLADA);
}
// Intro/count-in, and Accent while stopped.
{
  const rate = 16000, e = new DrumsEngine(rate);
  e.setSettings({ estilo: 1, bpm: 240, cuentaPrevia: false });
  e.order('INTRO');
  render(e, 1000);
  assert.equal(e.snapshot().estado, ESTADO.CUENTA);
  render(e, rate * 2);
  assert.equal(e.snapshot().estado, ESTADO.TOCANDO);
  e.order('PARAR'); render(e, 100);
  const [l, r] = render(e, (() => { e.order('ACENTO'); return 2000; })());
  assert.ok(peakOf(l, r) > 0.01, 'accent sounds while stopped');
}

// Metronome mode: click sounds, subdivisions, beats 2-7 and 6/8, and the click's own count-in.
{
  const rate = 16000, e = new DrumsEngine(rate);
  e.setSettings({ clic: true, bpm: 120, sonidoClic: 1, golpes: 4, subdivision: 4, volClic: 0.8 });
  assert.equal(e.pasos(), 4 * 24);
  e.setSettings({ golpes: 8 });
  assert.equal(e.pasos(), 3 * 24);
  e.setSettings({ golpes: 6 });
  assert.equal(e.pasos(), 6 * 24);
  e.order('TOCAR');
  const [l, r] = render(e, rate * 2);
  assert.ok(finite(l, r));
  assert.ok(peakOf(l, r) > 0.05);
  assert.equal(e.snapshot().estado, ESTADO.TOCANDO);
  // Count-in: starts in CUENTA with wood sticks, then plays.
  const e2 = new DrumsEngine(rate);
  e2.setSettings({ clic: true, bpm: 240, golpes: 4, cuentaPrevia: true });
  e2.order('TOCAR');
  render(e2, 100);
  assert.equal(e2.snapshot().estado, ESTADO.CUENTA);
  render(e2, rate);
  assert.equal(e2.snapshot().estado, ESTADO.TOCANDO);
  // Each click sound is audible.
  for (let s = 0; s < CLICS.length; s++) {
    const e3 = new DrumsEngine(rate);
    e3.setSettings({ clic: true, bpm: 240, sonidoClic: s, golpes: 4, subdivision: 1 });
    e3.order('TOCAR');
    const [a, b] = render(e3, rate / 4);
    assert.ok(peakOf(a, b) > 1e-3, CLICS[s]);
  }
}
// Groove, amount, humanize, drive and reverb change the rendered signal.
{
  const rate = 16000;
  const base = new DrumsEngine(rate);
  base.setSettings({ estilo: 1, bpm: 120, humano: 0, reverb: 0, drive: 0, cantidad: 50, groove: 0 });
  assert.equal(base.atraso(2, 16), 0);
  base.setSettings({ groove: 1, cantidad: 100 });
  assert.ok(base.atraso(2, 16) > 0);
  base.setSettings({ groove: 2, cantidad: 100 }); assert.ok(base.atraso(1, 16) > 0);
  base.setSettings({ groove: 3, cantidad: 100 }); assert.ok(base.atraso(4, 16) > 0);
  base.setSettings({ groove: 4, cantidad: 100 }); assert.equal(typeof base.atraso(3, 16), 'number');
  const sounds = [];
  for (const fx of [{}, { reverb: 80 }, { drive: 80 }, { humano: 80 }, { intensidad: 90 }, { intensidad: 10 }]) {
    const e = new DrumsEngine(rate);
    e.setSettings(Object.assign({ estilo: 1, bpm: 120, humano: 0, reverb: 0, drive: 0, intensidad: 50 }, fx));
    e.order('TOCAR');
    const [l, r] = render(e, rate);
    let sum = 0; for (let i = 0; i < l.length; i++) sum += Math.abs(l[i]) + Math.abs(r[i]);
    sounds.push(sum);
  }
  assert.notEqual(sounds[0], sounds[1]);
  assert.notEqual(sounds[0], sounds[2]);
  assert.notEqual(sounds[0], sounds[3]);
  assert.notEqual(sounds[0], sounds[4]);
  assert.notEqual(sounds[0], sounds[5]);
}
// reset() clears transport state but keeps settings.
{
  const e = new DrumsEngine(16000);
  e.setSettings({ estilo: 5, bpm: 95 });
  e.order('TOCAR'); render(e, 500);
  assert.equal(e.snapshot().estado, ESTADO.TOCANDO);
  e.reset();
  assert.equal(e.snapshot().estado, ESTADO.CALLADA);
  assert.equal(e.settings().estilo, 5); assert.equal(e.settings().bpm, 95);
}
// Swing keeps the bar's length and gives every sixteenth its room; changing groove while playing does not move the beat.
for (let i = 0; i < NRITMOS; i++) for (let groove = 0; groove < GROOVES.length; groove++) {
  const e = new DrumsEngine(48000); e.setSettings({ estilo: i, groove, cantidad: 100 });
  const por = RITMOS[i].pasosCompas, semi = e.largoPasos(1);
  let antes = 0;
  for (let k = 1; k <= por; k++) { const at = k * semi + e.atraso(k, por); assert.ok(at - antes > semi * 0.4, `${RITMOS[i].nombre} step ${k}`); antes = at; }
  assert.equal(antes, por * semi);
}
const hits = (e, samples) => {
  const list = [], b = new Float32Array(1); let t = 0;
  e.testigo = (pieza, fuerza) => list.push({ t, pieza, fuerza });
  for (; t < samples; t++) e.process(b, b, 1);
  return list;
};
{
  const e = new DrumsEngine(8000); e.setSettings({ estilo: 1, bpm: 120 }); e.order('TOCAR');
  const bar = 16000; hits(e, bar * 1.6); e.setSettings({ groove: 1, cantidad: 100 }); hits(e, bar * 0.9); e.setSettings({ groove: 0 });
  hits(e, bar * 0.5); assert.ok(e.hastaCompas() % bar <= 1, 'on the bar after groove changes');
}
// Vary 0 repeats the bar as written; with it, no two bars running are the same in most styles, and the kick on the one stays.
{
  const bars = variacion => {
    const e = new DrumsEngine(8000); e.setSettings({ estilo: RITMOS.findIndex(r => r.nombre === 'Rock 1'), bpm: 120, variacion }); e.order('TOCAR');
    const out = Array.from({ length: 8 }, () => '');
    for (const h of hits(e, 8 * 16000)) out[Math.floor(h.t / 16000)] += h.pieza + '@' + h.t % 16000 + ' ';
    return out;
  };
  const same = bars(0), vary = bars(35);
  assert.equal(new Set(same).size, RITMOS.find(r => r.nombre === 'Rock 1').compases);
  for (let i = 1; i < 8; i++) assert.notEqual(vary[i], vary[i - 1], 'bar ' + i);
}
// Stop at the bar and fading, automatic fills, the bridge and the accent on the beat.
{
  const make = s => { const e = new DrumsEngine(8000); e.setSettings(Object.assign({ estilo: 1, bpm: 120, queRelleno: 2 }, s)); e.order('TOCAR'); return e; };
  let e = make(); hits(e, 5000); e.order('PARAR_COMPAS'); hits(e, 10000);
  assert.equal(e.snapshot().estado, ESTADO.TOCANDO); assert.equal(e.snapshot().frenando, true);
  hits(e, 1100); assert.equal(e.snapshot().estado, ESTADO.CALLADA); assert.equal(e.snapshot().frenando, false);
  e = make(); hits(e, 5000); e.order('PARAR_FADE'); hits(e, 23900); assert.equal(e.snapshot().estado, ESTADO.TOCANDO);
  hits(e, 200); assert.equal(e.snapshot().estado, ESTADO.CALLADA);
  const [l] = render(e, 8000, 8000); assert.equal(peakOf(l, l), 0, 'nothing rings after the fade');
  e = make({ rellenoAuto: 4 }); hits(e, 16000 * 3 + 100); assert.equal(e.snapshot().relleno, true); hits(e, 16000); assert.equal(e.snapshot().relleno, false);
  e = make(); hits(e, 100); e.order('PUENTE'); hits(e, 16000); assert.equal(e.snapshot().puente, true);
  e = make({ acentoCuantizado: true, acento: 4 }); hits(e, 2100); e.order('ACENTO');
  assert.ok(hits(e, 1000).every(h => h.pieza < 6 || h.pieza > 7)); assert.ok(hits(e, 1000).some(h => h.pieza === 6 || h.pieza === 7));
}
// Random fills: each one once before any repeats, never twice running, and none of those left out.
{
  const e = new DrumsEngine(8000); e.setSettings({ queRelleno: 1, rellenosFuera: 0b101 });
  const got = Array.from({ length: 60 }, () => e._elegirRelleno());
  assert.ok(!got.includes(0) && !got.includes(2));
  for (let i = 0; i < 60; i += 6) assert.equal(new Set(got.slice(i, i + 6)).size, 6);
  for (let i = 1; i < 60; i++) assert.notEqual(got[i], got[i - 1]);
}
// Recorded kits: the .kit text, a bad one refused, the strength picks the layer, other rates, and coming in and out while playing.
{
  const audio = new Int16Array(48000 * 2).fill(8000);
  const text = '# c\n0\t0.0\t1\t0\t9600\n0\t-20.0\t0.5\t9600\t9600\n1\t0.0\t1\t19200\t9600\n';
  const kit = leerKit(text, audio);
  assert.deepEqual(kit.primero, [0, 2, 3, 3, 3, 3, 3, 3, 3, 3]);
  assert.equal(leerKit('0\t0\t1\t47000\t9600', audio), null); assert.equal(leerKit('', audio), null); assert.equal(leerKit('1 0 1 0 9\n0 0 1 0 9', audio), null);
  assert.equal(leerKit(text, audio.slice(0, 44100 * 2), 44100).golpes[1].desde, 8820);
  const e = new DrumsEngine(48000); e.setSettings({ estilo: 1, kit: 5 }); e.order('TOCAR'); render(e, 1000);
  e.setMuestras(kit); const [l, r] = render(e, 96000); assert.ok(finite(l, r) && peakOf(l, r) > 0.05);
  e.setMuestras(null); const [a, b] = render(e, 48000); assert.ok(finite(a, b) && peakOf(a, b) > 0.05);
  assert.ok(e._vivas >= 0 && e._vivas === e._voces.filter(v => v.pieza >= 0).length);
}
// Every style but Basics has its kit, and one that needs no download.
for (const [g, n] of GENEROS.entries()) {
  if (n === 'Basics') { assert.equal(kitDeGenero(g), -1); continue; }
  assert.ok(kitDeGenero(g) >= 0, n); assert.ok(kitDeGenero(g, true) >= 0 && !KITS[kitDeGenero(g, true)].muestras, n);
}
// Presets saved before Vary, automatic fills and accents existed.
{
  const p = { ...PRESETS[0] }; const s = presetSettings(p);
  assert.equal(s.variacion, 35); assert.equal(s.rellenoAuto, 0); assert.equal(s.acento, 0);
}
console.log('drums engine ok:', NRITMOS, 'patterns,', GENEROS.length, 'styles,', KITS.length, 'kits,', NPRESETS, 'presets');
