// The Drums page's drum machine and metronome: a port of the MX5 project's Bateria engine (bateria.h) to
// JavaScript for an AudioWorklet. It synthesizes five kits (and plays six made of samples, or yours), 109 written rhythms in
// eight-bar phrases, 28 played by drummers and four places for yours, fills, groove, groove amount, intensity, humanize, drive and a small reverb, and the metronome click
// with its sounds, subdivisions, beats and count-in. Pure: no DOM, no audio API, no timers. The worklet
// that runs it is drums_worklet.js; the page is metronome_view.js; tests drive process() directly.
import { RITMOS, FRASES, HUMANO, HUMANO_BASE } from './drums_patterns.js?v=1.21.25';
import { TOCADOS } from './drums_played.js?v=1.21.25';
import { TICKS } from './midi_clock.js?v=1.21.25';

export { RITMOS };

// ---- rhythms played by drummers (TOCADOS) and yours, after the written ones so a saved number keeps its rhythm. Their sections are
// lists of hits with their own strength (0 to 255) and place, in 1/96 of a quarter note: 24 a sixteenth. ----
export const NESCRITOS = RITMOS.length, SEMI = 24;
/** A section, 'bars: place,piece,percent ...', or null if something in it is not right. */
function leerSeccion(texto, pasos) {
  const [n, golpes] = String(texto).split(':'), compases = Number(n);
  if (!Number.isInteger(compases) || compases < 1 || compases > 8 || golpes === undefined) return null;
  const s = { compases, golpes: [] };
  for (const g of golpes.trim().split(/\s+/)) {
    if (!g) continue;
    const [pos, pieza, fuerza] = g.split(',').map(Number);
    if (!Number.isInteger(pos) || pos < 0 || pos >= compases * pasos * SEMI || !Number.isInteger(pieza) || pieza < 0 || pieza > 8 || !(fuerza > 0 && fuerza <= 100)) return null;
    s.golpes.push({ pos, pieza, fuerza: Math.round(Math.fround(Math.fround(fuerza / 100) * 255)) });
  }
  s.golpes.sort((a, b) => a.pos - b.pos);
  return s.golpes.length ? s : null;
}
/** A played rhythm ({ nombre, genero, bpm, pasos, secciones: [[A, B, R or F, section]] }) as the engine plays it; null if it is not right. */
export function leerTocado(t) {
  if (!t || typeof t.nombre !== 'string' || !t.nombre || ![12, 16].includes(t.pasos) || !(t.bpm >= 30 && t.bpm <= 300) || !(Number.isInteger(t.genero) && t.genero >= 0 && t.genero < 13) || !Array.isArray(t.secciones)) return null;
  let a = null, b = null, fin = null;
  const rellenos = [];
  for (const [que, texto] of t.secciones) {
    const s = leerSeccion(texto, t.pasos);
    if (!s) return null;
    if (que === 'A') a = s; else if (que === 'B') b = s; else if (que === 'F') fin = s.compases === 1 ? s : null; else if (que === 'R' && s.compases === 1 && rellenos.length < 8) rellenos.push(s);
  }
  if (!a) return null;
  return { nombre: t.nombre.slice(0, 24), pasosCompas: t.pasos, bpm: t.bpm, swing: 0.5, compases: a.compases, filas: new Array(9).fill(''), genero: t.genero, tocado: { a, b: b || a, fin, rellenos } };
}
for (const t of TOCADOS) RITMOS.push(leerTocado(t));
// Four places for the user's rhythms: always there, so no number moves; an empty one is in no style.
export const PRIMER_PROPIO = RITMOS.length, NPROPIOS = 4;
const vacio = k => ({ nombre: 'My rhythm ' + (k + 1), pasosCompas: 16, bpm: 110, swing: 0.5, compases: 1, filas: new Array(9).fill(''), genero: 12, propio: k, tocado: null });
for (let k = 0; k < NPROPIOS; k++) RITMOS.push(vacio(k));
export const NRITMOS = RITMOS.length;
/** Put the user's rhythm t in place k (null empties it). False if it cannot be read. */
export function ponerPropio(k, t) {
  const r = t ? leerTocado(t) : vacio(k);
  if (!r || !(k >= 0 && k < NPROPIOS)) return false;
  const i = PRIMER_PROPIO + k;
  RITMOS[i] = Object.assign(r, { propio: k });
  FAMILIA_DE[i] = FAMILIAS[r.genero]; ESCUELA_DE[i] = ESCUELAS[r.genero];
  return true;
}

// ---- kits: the same synthesis with other measurements (the first is Studio) ----
export const KITS = [
  { nombre: 'Studio', bombo: 48, barrido: 110, cola: 0.16, cuerpo: 185, ruido: 0.55, parche: 0.45, redoble: 0.08, hihat: 0.018, abierto: 0.14, crash: 0.50, brillo: 1.0, tom: 1.00 },
  { nombre: 'Big room', bombo: 44, barrido: 90, cola: 0.26, cuerpo: 170, ruido: 0.60, parche: 0.50, redoble: 0.16, hihat: 0.024, abierto: 0.20, crash: 0.80, brillo: 1.1, tom: 0.85 },
  { nombre: 'Tight', bombo: 58, barrido: 140, cola: 0.09, cuerpo: 230, ruido: 0.50, parche: 0.45, redoble: 0.05, hihat: 0.012, abierto: 0.09, crash: 0.30, brillo: 0.8, tom: 1.15 },
  { nombre: 'Electro', bombo: 42, barrido: 70, cola: 0.42, cuerpo: 175, ruido: 0.45, parche: 0.60, redoble: 0.12, hihat: 0.030, abierto: 0.22, crash: 0.45, brillo: 0.9, tom: 0.75 },
  { nombre: 'Soft', bombo: 52, barrido: 60, cola: 0.12, cuerpo: 160, ruido: 0.35, parche: 0.25, redoble: 0.13, hihat: 0.030, abierto: 0.16, crash: 0.60, brillo: 0.5, tom: 0.95 },
];
// Recorded kits, after the synthesized ones so a saved number keeps its kit: drumkits/<muestras>.kit and .flac. While one loads
// (or if it is missing) Studio plays.
const CAMBIO = ', CC BY 4.0. Changed: mixed, equalized, trimmed and picked down to fewer hits; claps from VCSL (CC0)';
for (const [nombre, muestras, credito] of [
  ['Real rock', 'rock', 'Naked Drums by Wilkinson Audio, SFZ by kinwie' + CAMBIO + '. Accents from Groove MIDI (Google, CC BY 4.0).'],
  ['Real natural', 'natural', 'DRSKit by Lars Muldjord, Bent Bisballe Nyeng and the DrumGizmo team with Jes Eiler, SFZ by kinwie' + CAMBIO + '.'],
  ['Real metal', 'metal', 'MuldjordKit by Lars Muldjord and the DrumGizmo team, SFZ by kinwie' + CAMBIO + '; rim from Virtuosity Drums (CC0).'],
  ['Real jazz', 'jazz', 'Virtuosity Drums by Versilian Studios with Austin McMahon, and VCSL claps (CC0).'],
  ['Real GM rock', 'gmrock', 'GMRockKit by Glen MacArthur and Sebastian Moors, from Hydrogen. GPL-3.0 or later. Changed: levelled, equalized, trimmed and placed in stereo.'],
  ['808 style', 'ochocho', 'Synthesized by ArtemioLabs, from Hydrogen. GPL-3.0 or later. Changed: levelled, equalized, trimmed, placed in stereo and layered.'],
]) KITS.push({ ...KITS[0], nombre, muestras, credito });
// The user's, built in the page from their own sounds and kept in the browser
export const PRIMER_KIT_PROPIO = KITS.length, NKITS_PROPIOS = 4;
for (let k = 0; k < NKITS_PROPIOS; k++) KITS.push({ ...KITS[0], nombre: 'My kit ' + (k + 1), muestras: '@' + k, propio: k });
export const NKITS = KITS.length;

// ---- styles: genre and variation, derived from each rhythm's name, as in bateria.h ----
export const GENEROS = ['Rock', 'Pop', 'Blues', 'Metal', 'Funk & R&B', 'Reggae', 'Punk', 'Latin', 'Country', 'Jazz', 'Dance', '3/4', 'Basics'];
export const NGENEROS = GENEROS.length;
// The kit that suits each style, by name, and the synthesized one for when nothing should be downloaded. Basics keeps the kit in use.
const KIT_ESTILO = {
  Rock: ['Real rock', 'Big room'], Pop: ['Real natural', 'Studio'], Blues: ['Real natural', 'Studio'], Metal: ['Real metal', 'Tight'],
  'Funk & R&B': ['Real natural', 'Studio'], Reggae: ['Real natural', 'Studio'], Punk: ['Real rock', 'Big room'], Latin: ['Real natural', 'Studio'],
  Country: ['Real natural', 'Studio'], Jazz: ['Real jazz', 'Soft'], Dance: ['Electro'], '3/4': ['Real natural', 'Studio'],
};
/** The kit number for style g, or -1 to leave the one in use. sinBajar: only synthesized kits. */
export function kitDeGenero(g, sinBajar = false) {
  const k = KIT_ESTILO[GENEROS[g]];
  return k ? KITS.findIndex(x => x.nombre === (sinBajar && k[1] || k[0])) : -1;
}
const PROPIOS = new Map([
  ['Bossa', 'Latin'], ['Samba', 'Latin'], ['Dembow', 'Latin'], ['Cha-cha', 'Latin'], ['Songo', 'Latin'],
  ['Swing', 'Jazz'], ['Ballad', 'Jazz'], ['Bop', 'Jazz'], ['Brushes', 'Jazz'], ['Second line', 'Jazz'],
  ['Train', 'Country'], ['Two-step', 'Country'], ['Half time', 'Country'], ['Honky tonk', 'Country'],
  ['Four floor', 'Dance'], ['House', 'Dance'], ['Disco', 'Dance'], ['Breakbeat', 'Dance'], ['Trap', 'Dance'],
  ['Sixteenths', 'Funk & R&B'], ['Syncopated', 'Funk & R&B'], ['Half funk', 'Funk & R&B'], ['Slow jam', 'Funk & R&B'],
  ['Driving', 'Rock'], ['Floor tom', 'Rock'], ['Pop ballad', 'Pop'], ['Four snare', 'Pop'], ['Slow blues', 'Blues'], ['Texas shuffle', 'Blues'],
  ['Double kick', 'Metal'], ['Thrash', 'Metal'], ['Gallop', 'Metal'], ['Skate', 'Punk'], ['Rockers', 'Reggae'], ['Steppers', 'Reggae'],
  ['Baiao', 'Latin'], ['Bolero', 'Latin'],
]);
export function generoDe(estilo) {
  const r = RITMOS[Math.max(0, Math.min(NRITMOS - 1, Math.trunc(Number(estilo) || 0)))], n = r.nombre;
  if (r.genero !== undefined) return r.genero;                                 // a played one says it
  let g = '';
  const cut = n.search(/[ 0123456789]*$/);
  if (cut < 0) g = ''; else g = n.slice(0, cut);
  if (n.startsWith('Metronome') || n.startsWith('Hi-Hat')) g = 'Basics';
  else if (n.includes('(3/4)')) g = '3/4';
  else if (g === 'Indie Rock' || g === 'Straight' || g === 'Jam') g = 'Rock';
  else if (g === 'Funk' || g === 'R&B') g = 'Funk & R&B';
  else if (g === 'Cumbia') g = 'Latin';
  if (PROPIOS.has(n)) g = PROPIOS.get(n);
  for (let i = 0; i < NGENEROS; i++) if (g === GENEROS[i]) return i;
  return NGENEROS - 1;
}
export function variaciones(genero) {
  const g = Number(genero), out = [];
  for (let i = 0; i < NRITMOS; i++) if (generoDe(i) === g && (RITMOS[i].propio === undefined || RITMOS[i].tocado)) out.push(i);
  return out;
}
export function otraVariacion(estilo, paso) {
  const v = variaciones(generoDe(estilo));
  const n = v.length;
  if (!n) return Math.max(0, Math.min(NRITMOS - 1, estilo));
  const i = Math.max(0, v.indexOf(estilo));
  return v[((i + Math.trunc(paso)) % n + n) % n];
}
export function otroGenero(estilo, paso) {
  const g = ((generoDe(estilo) + Math.trunc(paso)) % NGENEROS + NGENEROS) % NGENEROS;
  const v = variaciones(g);
  return v.length ? v[0] : Math.max(0, Math.min(NRITMOS - 1, estilo));
}

// ---- how each style is played: how the chorus opens the hi-hat, and whose phrases it uses (FRASES) ----
export const FAMILIA = { ROCK: 0, SUELTA: 1, BAILE: 2, FIJA: 3 };
const E_ROCK = 0, E_METAL = 1, E_PUNK = 2, E_SHUFFLE = 3, E_FUNK = 4, E_JAZZ = 5, E_REGGAE = 6, E_LATIN = 7, E_TREN = 8, E_BAILE = 9, E_VALS = 10, E_NADA = 11;
const FAMILIAS = [0, 0, 0, 0, 1, 3, 0, 3, 3, 3, 2, 0, 3];
const ESCUELAS = [E_ROCK, E_ROCK, E_SHUFFLE, E_METAL, E_FUNK, E_REGGAE, E_PUNK, E_LATIN, E_SHUFFLE, E_JAZZ, E_BAILE, E_VALS, E_NADA];
const ESCUELA_PROPIA = { 'Country 2': E_TREN, Train: E_TREN, 'Two-step': E_ROCK, 'Dance 1': E_FUNK, Breakbeat: E_FUNK, Trap: E_FUNK };
const GENERO_DE = RITMOS.map((_, i) => generoDe(i));
const FAMILIA_DE = RITMOS.map((_, i) => FAMILIAS[generoDe(i)]);
const ESCUELA_DE = RITMOS.map((r, i) => (r.genero === undefined ? ESCUELA_PROPIA[r.nombre] : undefined) ?? ESCUELAS[generoDe(i)]);
export const familiaDe = i => FAMILIA_DE[i];
export const escuelaDe = i => ESCUELA_DE[i];
// a phrase text ("K14t S7u") read once: what happens at each step of each piece
function leerCapa(texto) {
  const capa = Array.from({ length: 9 }, () => new Array(16).fill(''));
  for (const [, letra, n, que] of texto.matchAll(/([KSHOPCLTA])(\d+)(\S)/g)) {
    const p = 'KSHOPCLTA'.indexOf(letra), j = Number(n);
    if (que === '~') for (let k = j; k < 16; k++) { capa[p][k] = '-'; if (letra === 'H') capa[3][k] = '-'; }
    else capa[p][j] = que;
  }
  return capa;
}
const CAPAS = FRASES.map(f => ({ cambios: f.cambios.map(leerCapa), cierres: f.cierres.map(leerCapa), remates: f.remates.map(leerCapa) }));
// The layer of bar c (0 to 7) of phrase f, or null for the bar as written: written, change, written, closing, written, change,
// change, ending. With `cuanto` (Vary) at 10 or less only closings and endings. otra: the next ones, if the first changes nothing.
export function capaDe(e, f, c, cuanto, otra = 0) {
  if (e >= E_NADA || cuanto <= 0) return null;
  const t = CAPAS[e];
  if (c === 3) return t.cierres[(f + otra) % 3];
  if (c === 7) return t.remates[(f + otra) % 4];
  if (cuanto <= 10) return null;
  if (c === 0 || c === 2 || c === 4) { if (!otra) return null; otra--; }
  return t.cambios[(f * 3 + (c === 1 ? 0 : c === 5 ? 1 : 2) + otra) % 4];
}

// ---- metronome constants ----
export const PASOS_NEGRA = 24, SEIS_OCHO = 8;
export const SUBDIVISIONES = ['Off', '8ths', 'Triplets', '16ths'];
export const NSUBDIVISIONES = SUBDIVISIONES.length;
export const GRUPOS = ['Kick', 'Snare', 'Toms', 'Cymbals'];
export const NGRUPOS = GRUPOS.length;
export const RELLENOS = ['SSTTSLLL', 'SSSSSSSS', 'TTTTLLLL', 'S..S..S.', 'S.SST.LL', '..P.P.PP', 'K.SK.STL', 'STSTLLCC'];
export const NRELLENOS = RELLENOS.length;
export const RELLENO_AUTO = [0, 2, 4, 8, 16];       // a fill by itself every so many bars
export const ACENTOS = ['Kick + crash', 'Crash', 'Open hat', 'Kick + open hat', 'Toms'];
export const ELEGIR_RELLENO = NRELLENOS + 2;
export const GROOVES = ['Original', '8ths', '16ths', 'Quarters', 'Loose'];
export const NGROOVES = GROOVES.length;
export const CLICS = ['Wood block', 'Beep', 'Cowbell', 'Hi-hat', 'Sticks'];
export const NCLICS = CLICS.length;

export const PIEZAS = { BOMBO: 0, REDOBLANTE: 1, HIHAT: 2, ABIERTO: 3, PALMAS: 4, CRASH: 5, TOM_BAJO: 6, TOM_ALTO: 7, ARO: 8, PITIDO: 9, CENCERRO: 10, PALITOS: 11 };
export const PIEZAS_BATERIA = 9, SONIDOS = 12;
export const ORDEN = { TOCAR: 0, PARAR: 1, RELLENO: 2, PARTE: 3, FINAL: 4, INTRO: 5, ACENTO: 6, PUENTE: 7, PARAR_COMPAS: 8, PARAR_FADE: 9 };
export const BAJADA = 3;                      // seconds of PARAR_FADE
export const ESTADO = { CALLADA: 0, CUENTA: 1, TOCANDO: 2, TERMINANDO: 3 };
const GRUPO_DE = [0, 1, 3, 3, 1, 3, 2, 2, 1, 1, 1, 1];
const PAN = [0, -0.05, 0.3, 0.3, -0.15, -0.35, 0.35, -0.25, 0.2, 0, 0, 0];
const CLIC_PIEZA = [PIEZAS.ARO, PIEZAS.PITIDO, PIEZAS.CENCERRO, PIEZAS.HIHAT, PIEZAS.PALITOS];
// Up to VOCES sound at once; one more and the oldest fades in FUNDIDO seconds instead of being cut (a cut is a click), in a spare place.
const COLA = 16, VOCES = 32, DE_MAS = 8, FUNDIDO = 0.003;

// ---- 20 factory presets (the pedal keeps its own in its settings; these are the web's curated set) ----
const styleIndex = name => {
  const i = RITMOS.findIndex(r => r.nombre === name);
  return i >= 0 ? i : 1;
};
const preset = (nombre, estilo, bpm, kit, intensidad, relleno, nivel, groove, cantidad, drive, reverb, humano, volumen = 70) => ({
  nombre, estilo: typeof estilo === 'string' ? styleIndex(estilo) : estilo, bpm, volumen, kit,
  intensidad, relleno, nivel: nivel || [100, 100, 100, 100], groove, cantidad, drive, reverb, humano,
});
export const PRESETS = [
  preset('Studio Rock', 'Rock 1', 110, 0, 50, 2, [100, 100, 100, 100], 0, 50, 5, 8, 30),
  preset('Big Room Rock', 'Rock 4', 124, 1, 65, 0, [115, 100, 100, 110], 1, 30, 20, 30, 25),
  preset('Arena Rock', 'Rock 2', 118, 1, 58, 3, [110, 100, 100, 110], 0, 50, 12, 22, 30),
  preset('Punk Blast', 'Punk 1', 185, 2, 75, 2, [105, 105, 100, 100], 0, 50, 20, 5, 15),
  preset('Metal Tight', 'Metal 1', 160, 2, 80, 4, [110, 105, 100, 100], 2, 25, 30, 8, 15),
  preset('Thrash', 'Metal 3', 200, 2, 88, 2, [110, 110, 100, 100], 0, 50, 35, 6, 10),
  preset('Blues Shuffle', 'Blues 1', 96, 0, 45, 2, [100, 100, 100, 100], 0, 50, 8, 12, 40),
  preset('Slow Blues', 'Blues 4', 72, 4, 38, 0, [100, 100, 95, 95], 1, 55, 5, 20, 45),
  preset('Funk Pocket', 'Funk 1', 104, 0, 55, 2, [105, 105, 95, 105], 2, 55, 10, 8, 45),
  preset('Smooth R&B', 'R&B 1', 88, 4, 45, 0, [105, 100, 90, 95], 2, 35, 6, 18, 40),
  preset('Reggae One Drop', 'Reggae 1', 78, 0, 45, 2, [110, 95, 95, 100], 0, 50, 4, 16, 35),
  preset('Ska', 'Reggae 3', 170, 2, 68, 1, [105, 100, 95, 105], 0, 50, 12, 6, 20),
  preset('Country Train', 'Train', 120, 0, 50, 2, [100, 100, 100, 100], 1, 35, 6, 10, 35),
  preset('Jazz Swing', 'Swing', 140, 4, 45, 0, [90, 95, 100, 100], 0, 50, 0, 12, 45),
  preset('Bossa Nova', 'Bossa', 120, 4, 40, 2, [95, 95, 100, 100], 0, 50, 0, 14, 45),
  preset('Samba', 'Samba', 104, 0, 55, 1, [100, 100, 100, 105], 0, 50, 8, 10, 40),
  preset('House', 'House', 124, 3, 65, 2, [110, 100, 95, 110], 2, 30, 18, 22, 20),
  preset('Trap', 'Trap', 140, 3, 60, 0, [115, 95, 90, 105], 0, 50, 18, 18, 20),
  preset('Waltz 3/4', 'Waltz 1 (3/4)', 150, 0, 42, 2, [100, 95, 95, 100], 0, 50, 4, 14, 30),
  preset('Pop Electro', 'Pop 1', 118, 3, 58, 0, [110, 100, 95, 105], 2, 30, 15, 20, 25),
];
export const NPRESETS = PRESETS.length;

// small helper: a delay line of N samples (a comb or an all-pass of the reverb)
class Linea {
  constructor(n) { this.b = new Float32Array(n); this.n = n; this.at = 0; this.luz = 0; }
  clear() { this.b.fill(0); this.at = 0; this.luz = 0; }
  peine(x, vuelta) {
    const y = this.b[this.at];
    this.luz += 0.6 * (y - this.luz);
    this.b[this.at] = x + this.luz * vuelta;
    if (++this.at === this.n) this.at = 0;
    return y;
  }
  pasa(x) {
    const y = this.b[this.at];
    this.b[this.at] = x + y * 0.5;
    if (++this.at === this.n) this.at = 0;
    return y - x;
  }
}

const newVoice = () => ({ pieza: -1, n: 0, fase: 0, previo: 0, fuerza: 1, espera: 0, afina: 1, audio: null, desde: 0, largo: 0, apaga: 0, apagado: 0, color: 0, bajoL: 0, bajoR: 0 });
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const clampInt = (v, lo, hi) => clamp(Math.trunc(Number(v) || 0), lo, hi);
const saturar = (x, d) => {
  const g = 1 + 9 * d, y = x * g;
  return y / (1 + Math.abs(y)) * (1 + 0.5 * g) / g;
};
// Recorded hits peak far above the synthesized ones: what passes 1.7 is rounded and never passes 2.4.
const techo = x => {
  const a = Math.abs(x);
  if (a <= 1.7) return x;
  const d = a - 1.7;
  return Math.sign(x) * (1.7 + d / (1 + d / 0.7));
};
// How much softer than the beat each sixteenth is played (medians of Groove MIDI, Google, CC BY 4.0), for the kits that ask for it.
const ACENTO_DE = { [PIEZAS.HIHAT]: [0.55, 0.44], [PIEZAS.REDOBLANTE]: [0.75, 0.45], [PIEZAS.BOMBO]: [0.88, 0.80], [PIEZAS.ABIERTO]: [0.78, 0.65], [PIEZAS.CRASH]: [0.78, 0.65] };
const SIEMPRE = 3.7 / 32768;                 // recorded kits as loud as Studio
const UMBRAL = 0.04, SUBE = 4, DEVUELVE = 1.48;
const RECUERDA = 5;

/** Read a recorded kit's .kit text: piece, level (dB under its loudest), gain, start and length in frames at 48 kHz.
 *  audio: Int16Array, stereo interleaved, at `rate`. Null if the file is not right. */
export function leerKit(texto, audio, rate = 48000) {
  const escala = rate / 48000, cuadros = audio.length / 2, golpes = [], primero = new Array(PIEZAS_BATERIA + 1).fill(0);
  let mezcla = false, smash = 0, ultima = 0;
  for (const line of String(texto).split(/\r?\n/)) {
    const m = /^#@ mezcla ([\d.]+)/.exec(line);
    if (m) { mezcla = true; smash = clamp(Number(m[1]), 0, 1); }
    if (!line.trim() || line[0] === '#') continue;
    const [pieza, nivel, ganancia, d, l] = line.trim().split(/\s+/).map(Number);
    const desde = Math.round(d * escala), largo = Math.min(Math.round(l * escala), cuadros - desde);
    if (!Number.isInteger(pieza) || pieza < ultima || pieza >= PIEZAS_BATERIA || !Number.isFinite(nivel) || !(ganancia > 0 && ganancia < 100) || !(d >= 0) || !(l >= 1) || largo < l * escala - 64) return null;
    for (; ultima < pieza; ultima++) primero[ultima + 1] = golpes.length;
    golpes.push({ nivel, ganancia, desde, largo });
  }
  for (; ultima < PIEZAS_BATERIA; ultima++) primero[ultima + 1] = golpes.length;
  return golpes.length ? { audio, golpes, primero, mezcla, smash } : null;
}

export class DrumsEngine {
  constructor(rate = 48000) {
    this.rate = Number(rate) > 0 ? Number(rate) : 48000;
    this.fino = 0;                           // the exact tempo while an external MIDI clock sets it; 0: bpm
    this.testigo = null;                     // tests: called with every hit (piece, strength, frames it waits)
    this._muestras = null; this._candidato = null; this._kitSuena = 0;
    this.setDefaults();
    this._initAudio();
  }
  setDefaults() {
    this.estilo = 1; this.bpm = 110; this.volumen = 0.7; this.kit = 0;
    this.intensidad = 50; this.sonidoClic = 0;
    this.nivel = [100, 100, 100, 100];
    this.queRelleno = 2; this.rellenoAuto = 0; this.rellenosFuera = 0; this.groove = 0; this.cantidad = 50;
    this.acento = 0; this.acentoCuantizado = false;
    this.drive = 0; this.reverb = 0; this.humano = 0; this.variacion = 0;
    this.clic = false; this.golpes = 4; this.subdivision = 1; this.cuentaPrevia = false; this.volClic = 0.7; this.conIntro = false;
  }
  _initAudio() {
    this.estado = ESTADO.CALLADA; this.parte = 0; this.pulso = 0; this.avance = 0; this.relleno = false; this.puente = false; this.frenando = false;
    this._queue = [];
    this.sigueReloj = false; this._corrige = 0; this._alPulso = -1; this._ref = null;
    this._ruido = 22222; this._suerte = 0x9E3779B9; this._dado = 0x1234567;
    this._crash = false; this._terminar = false; this._llenando = false; this._acentoPendiente = false; this._cambiarPuente = false;
    this._alCompas = false; this._bajan = 0; this._bajaTotal = 1;
    this._relleno = 0; this._ronda = 0; this._bolsa = []; this._bolsaFuera = 0; this._ultimo = -1;
    this._compases = 0; this._suena = 1; this._parteSuena = 0; this._eraClic = this.clic; this._esperaRelleno = false;
    this._frase = 0; this._enFrase = 0; this._corrido16 = 0; this._capa = null; this._compasDado = '';
    this._voces = Array.from({ length: VOCES + DE_MAS }, newVoice);
    this._vivas = 0; this._paso = 0; this._falta = 0;
    this._salio = Array.from({ length: PIEZAS_BATERIA }, () => new Array(RECUERDA).fill(-1));
    this._pasoCorrido = -1; this._corrido = 0; this._enRitmo = this._escritoAhora = this._enTocado = false;
    this._apBajo = 0; this._apEnv = 0; this._apQuiere = 1; this._apG = 1; this._apN = 0;
    this._c1 = new Linea(1687); this._c2 = new Linea(1759); this._c3 = new Linea(1601); this._c4 = new Linea(1471);
    this._izq = new Linea(601); this._der = new Linea(487);
    this._resto = 0;
  }
  /** Clear sound, voices, reverb, orders and transport; the settings and the recorded kit stay. */
  reset() {
    this._initAudio();
  }
  /** Hand over the recording (leerKit) of kit number `indice`. It waits here and comes in with the next bar if it is still the chosen one. */
  setMuestras(k, indice = this.kit) { this._candidato = k ? Object.assign(k, { indice }) : null; }
  // At every block, and at the one (enUno) the chosen kit comes in if it is here: until then the one before plays, and what it left
  // sounding rings out.
  _cambiarMuestras(enUno) {
    if (this._candidato && this._candidato.indice !== this.kit) this._candidato = null;        // no longer wanted
    if (!enUno || (this.kit === this._kitSuena && !this._candidato) || (KITS[this.kit].muestras && !this._candidato)) return;
    this._muestras = KITS[this.kit].muestras ? this._candidato : null;
    this._candidato = null; this._kitSuena = this.kit;
    for (const s of this._salio) s.fill(-1);
  }
  /** Set any subset of settings, clamped like the pedal's settings loader. */
  setSettings(partial = {}) {
    const o = partial && typeof partial === 'object' ? partial : {};
    if (o.estilo !== undefined) this.estilo = clampInt(o.estilo, 0, NRITMOS - 1);
    if (o.bpm !== undefined && !this.sigueReloj) { const b = clampInt(o.bpm, 30, 300); if (b !== this.bpm) this.fino = 0; this.bpm = b; }
    if (o.volumen !== undefined) this.volumen = clamp(Number(o.volumen) || 0, 0, 1);
    if (o.volClic !== undefined) this.volClic = clamp(Number(o.volClic) || 0, 0, 1);
    if (o.kit !== undefined) this.kit = clampInt(o.kit, 0, NKITS - 1);
    if (o.intensidad !== undefined) this.intensidad = clampInt(o.intensidad, 0, 100);
    if (o.sonidoClic !== undefined) this.sonidoClic = clampInt(o.sonidoClic, 0, NCLICS - 1);
    if (Array.isArray(o.nivel)) this.nivel = Array.from({ length: NGRUPOS }, (_, g) => clampInt(o.nivel[g] ?? this.nivel[g], 0, 150));
    if (o.queRelleno !== undefined) this.queRelleno = clampInt(o.queRelleno, 0, ELEGIR_RELLENO - 1);
    if (o.rellenoAuto !== undefined) this.rellenoAuto = RELLENO_AUTO.includes(Number(o.rellenoAuto)) ? Number(o.rellenoAuto) : 0;
    if (o.rellenosFuera !== undefined) this.rellenosFuera = clampInt(o.rellenosFuera, 0, (1 << NRELLENOS) - 1);
    if (o.acento !== undefined) this.acento = clampInt(o.acento, 0, ACENTOS.length - 1);
    if (o.acentoCuantizado !== undefined) this.acentoCuantizado = !!o.acentoCuantizado;
    if (o.groove !== undefined) this.groove = clampInt(o.groove, 0, NGROOVES - 1);
    if (o.cantidad !== undefined) this.cantidad = clampInt(o.cantidad, 0, 100);
    if (o.drive !== undefined) this.drive = clampInt(o.drive, 0, 100);
    if (o.reverb !== undefined) this.reverb = clampInt(o.reverb, 0, 100);
    if (o.humano !== undefined) this.humano = clampInt(o.humano, 0, 100);
    if (o.variacion !== undefined) this.variacion = clampInt(o.variacion, 0, 100);
    if (o.clic !== undefined) this.clic = !!o.clic;
    if (o.conIntro !== undefined) this.conIntro = !!o.conIntro;
    if (o.golpes !== undefined) this.golpes = clampInt(o.golpes, 2, SEIS_OCHO);
    if (o.subdivision !== undefined) this.subdivision = clampInt(o.subdivision, 1, NSUBDIVISIONES);
    if (o.cuentaPrevia !== undefined) this.cuentaPrevia = !!o.cuentaPrevia;
    return this.settings();
  }
  settings() {
    return {
      estilo: this.estilo, bpm: this.bpm, volumen: this.volumen, kit: this.kit, intensidad: this.intensidad,
      sonidoClic: this.sonidoClic, nivel: this.nivel.slice(), queRelleno: this.queRelleno, rellenoAuto: this.rellenoAuto,
      rellenosFuera: this.rellenosFuera, acento: this.acento, acentoCuantizado: this.acentoCuantizado, groove: this.groove,
      cantidad: this.cantidad, drive: this.drive, reverb: this.reverb, humano: this.humano, variacion: this.variacion,
      clic: this.clic, golpes: this.golpes, subdivision: this.subdivision, cuentaPrevia: this.cuentaPrevia, volClic: this.volClic, conIntro: this.conIntro,
    };
  }
  /** Load a preset (as the pedal's "preset" command does). */
  applyPreset(p) {
    if (!p) return this.settings();
    return this.setSettings(presetSettings(p));
  }
  /** Push an order (number in ORDEN or its name) to the audio thread's short queue. */
  order(o) {
    const n = typeof o === 'string' ? ORDEN[o.toUpperCase()] : o;
    if (n === undefined || !Number.isFinite(n)) return false;
    if (this._queue.length < COLA) this._queue.push(n);
    return true;
  }
  /** A hit from a MIDI pad or keyboard: piece and velocity (1 to 127). It sounds with the chosen kit, playing or not. */
  tocarPieza(pieza, velocidad) {
    if (pieza >= 0 && pieza < PIEZAS_BATERIA && velocidad > 0 && this._queue.length < COLA) this._queue.push({ pieza, fuerza: Math.min(127, velocidad) / 100 });
  }
  /** For tests and the worklet: one line for the page. */
  snapshot() {
    return {
      estado: this.estado, parte: this.parte, puente: this.puente, frenando: this.frenando, pulso: this.pulso, avance: this.avance, relleno: this.relleno,
      compas: this.compas(), hastaCompas: this.hastaCompas(), reloj: this.sigueReloj, tempo: this.fino || this.bpm,
    };
  }
  // in sixteenths; as a metronome, in PASOS_NEGRA a quarter note
  pasos() { return this._pasosDe(this.clic); }
  _pasosDe(metronomo) {
    if (!metronomo) return this.ritmo().pasosCompas;
    return this.golpes === SEIS_OCHO ? 3 * PASOS_NEGRA : clamp(this.golpes, 2, 7) * PASOS_NEGRA;
  }
  compas() { return this.estado === ESTADO.TOCANDO ? this.largoPasos(this.pasos()) : 0; }
  hastaCompas() {
    if (this.estado !== ESTADO.TOCANDO) return 0;
    const por = this.pasos(), quedan = (por - this._paso % por) % por;
    return Math.max(0, this._falta + this.largoPasos(quedan) - (this.clic ? 0 : this._corrido16));
  }
  /** With an external clock (MidiClock), before process(): take its tempo and settle little by little so the beats fall together.
   *  Without a Start its beat is unknown: then only stay where it is. */
  seguir(reloj, ahora) {
    this._corrige = 0; this._alPulso = -1; this.sigueReloj = reloj.active;
    if (!reloj.active) { this._ref = null; return; }
    if (reloj.bpm > 0 && reloj.bpm !== this.fino) { this.fino = reloj.bpm; this.bpm = Math.round(reloj.bpm); }
    if (reloj.hasBeat) this._alPulso = reloj.until(ahora, TICKS);
    if (this.estado !== ESTADO.TOCANDO) { this._ref = null; return; }
    const negra = this.clic ? PASOS_NEGRA : 4, media = this.pasos() % negra ? 2 : 1;       // 7/8 is measured in eighths
    const unidad = this.largoPasos(negra / media);
    let e = this.hastaCompas() % unidad - reloj.until(ahora, TICKS / media);
    if (reloj.hasBeat) this._ref = null; else if (this._ref === null) this._ref = e;
    if (this._ref !== null) e -= this._ref;
    e -= unidad * Math.round(e / unidad);
    if (Math.abs(e) > 0.0004 * this.rate) this._corrige = e;                                // above zero: the drums are late
  }
  /** The external clock started again: if the drums play, back to the one with it. */
  alUno() { if (this.estado === ESTADO.TOCANDO) { this._empezar(ESTADO.TOCANDO); this._enPulso(); } }
  // with a clock that marked its Start, enter on its next beat; if it has just gone by, right now
  _enPulso() {
    const pulso = this.largoPasos(this.clic ? PASOS_NEGRA : 4);
    if (this._alPulso > 0 && pulso - this._alPulso > 0.07 * this.rate) this._falta = Math.trunc(this._alPulso) + 1;
  }
  /** Add the drums/click to l and r (like the pedal's Bateria::process mixing into the output). */
  process(l, r, n) {
    // from drums to metronome or back while it plays: they count differently, so the count is carried over and the beat stays
    if (this.clic !== this._eraClic) { this._eraClic = this.clic; if (this.estado !== ESTADO.CALLADA) this._cambiarClic(); }
    while (this._queue.length) {
      const o = this._queue.shift();
      if (typeof o === 'number') { this._hacer(o); continue; }
      this._enTocado = true; this._golpe(o.pieza, o.fuerza); this._enTocado = false;
    }
    this._cambiarMuestras(this.estado === ESTADO.CALLADA || this.clic);
    const corte = 1 - Math.exp(-2 * Math.PI * 3000 / this.rate);
    const sucio = this.clic ? 0 : this.drive * 0.01, sala = this.clic ? 0 : this.reverb * 0.01;
    if (!sala && this._resto) this._vaciarSala();
    if (this.estado === ESTADO.CALLADA && !this._vivas && !this._resto) return;
    const vol = this.clic ? this.volClic : this.volumen;
    const grupo = this.nivel.map(v => this.clic ? 1 : v * 0.01);
    for (let i = 0; i < n; i++) {
      if (this.estado !== ESTADO.CALLADA && --this._falta <= 0) {
        this._paso_();
        if (this._corrige) {                 // a little at every step: it isn't noticed
          const tope = 0.04 * this._falta, d = Math.max(-tope, Math.min(tope, 0.3 * this._corrige));
          this._falta -= Math.trunc(d); this._corrige -= d;
        }
      }
      let x = 0, y = 0, baja = 1;            // baja: the fading stop, 1 to 0
      if (this._bajan) {
        baja = this._bajan / this._bajaTotal;
        if (!--this._bajan) { this._hacer(ORDEN.PARAR); this._callarTodo(); }
      }
      if (this._vivas) {
        for (const v of this._voces) {
          if (v.pieza < 0) continue;
          if (v.audio) {                     // a recording, already in stereo
            if (v.espera > 0) { v.espera--; continue; }
            let g = v.fuerza * grupo[GRUPO_DE[v.pieza]];
            if (v.apaga) g *= --v.apaga / v.apagado;
            const at = (v.desde + v.n) * 2;
            let a = v.audio[at], c = v.audio[at + 1];
            if (v.color !== 0) {             // a bit brighter or duller, from 3 kHz: no two hits alike
              v.bajoL += corte * (a - v.bajoL); v.bajoR += corte * (c - v.bajoR);
              a += v.color * (a - v.bajoL); c += v.color * (c - v.bajoR);
            }
            x += a * g; y += c * g;
            if (++v.n >= v.largo || (v.apagado && !v.apaga)) { v.pieza = -1; this._vivas--; }
            continue;
          }
          const pieza = v.pieza;
          let s = this._sonido(v);
          if (v.pieza >= 0 && v.apagado && v.espera <= 0) { if (v.apaga) s *= --v.apaga / v.apagado; if (!v.apaga) v.pieza = -1; }
          if (v.pieza < 0) { this._vivas--; continue; }
          s *= grupo[GRUPO_DE[pieza]];
          x += s * (1 - Math.max(0, PAN[pieza]));
          y += s * (1 + Math.min(0, PAN[pieza]));
        }
      }
      if (this._muestras) {
        const junta = this._muestras.mezcla && !this.clic, menos = junta ? 1.4 : 1;
        if (junta) { const g = this._aplastar(x, y); x *= g; y *= g; }
        x = techo(x * menos) / menos; y = techo(y * menos) / menos;
      }
      if (sucio) { x += sucio * (saturar(x, sucio) - x); y += sucio * (saturar(y, sucio) - y); }
      if (sala) {
        if (this._vivas) this._resto = Math.trunc(this.rate * 2);
        else if (this._resto && !--this._resto) this._vaciarSala();
        if (this._resto) {
          const e = (x + y) * 0.5 * 0.25, vuelta = 0.72 + 0.14 * sala;
          const s = this._c1.peine(e, vuelta) + this._c2.peine(e, vuelta) + this._c3.peine(e, vuelta) + this._c4.peine(e, vuelta);
          x += this._izq.pasa(s) * sala;
          y += this._der.pasa(s) * sala;
        }
      }
      l[i] += x * vol * 0.6 * baja;
      r[i] += y * vol * 0.6 * baja;
    }
  }
  // A parallel compressor for the whole kit: a squashed copy under it lifts the room and the tails between hits.
  _aplastar(x, y) {
    const m = (x + y) * 0.5;
    this._apBajo += 0.0065 * (m - this._apBajo);
    const d = Math.abs(m - this._apBajo), golpea = d > this._apEnv;
    this._apEnv += (golpea ? 0.6 : 0.00016) * (d - this._apEnv);
    if (golpea || --this._apN <= 0) {
      this._apN = 16;
      this._apQuiere = this._apEnv > UMBRAL ? Math.pow(UMBRAL / this._apEnv, 0.85) : 1;
    }
    this._apG += (this._apQuiere < this._apG ? 0.3 : 0.02) * (this._apQuiere - this._apG);
    const s = this._muestras.smash;
    return (1 + s * SUBE * this._apG) * DEVUELVE / (1 + s);
  }
  _callar(v, en) { if (!v.apagado) v.apaga = v.apagado = en; }
  _callarTodo() { for (const v of this._voces) v.pieza = -1; this._vivas = 0; this._vaciarSala(); }
  _conReales() { return !!this._muestras; }
  // tarde: frames it waits (where a drummer put it inside its sixteenth)
  _golpe(pieza, fuerza = 1, tarde = 0) {
    let v = null, vieja = null, casi = null, suenan = 0;
    for (const o of this._voces) {
      if (o.pieza < 0) { v ??= o; continue; }
      if (o.apagado) { if (!casi || o.apaga < casi.apaga) casi = o; continue; }
      suenan++;
      if (!vieja || o.n > vieja.n) vieja = o;
    }
    if (suenan >= VOCES) {
      if (vieja.espera > 0) { vieja.pieza = -1; this._vivas--; v ??= vieja; } else this._callar(vieja, Math.max(1, Math.trunc(this.rate * FUNDIDO)));
    }
    v ??= casi ?? vieja;
    if (v.pieza < 0) this._vivas++;
    v.pieza = pieza; v.n = 0; v.fase = 0; v.previo = 0; v.fuerza = fuerza; v.espera = 0; v.afina = 1;
    v.audio = null; v.desde = v.largo = v.apaga = v.apagado = 0; v.color = v.bajoL = v.bajoR = 0;
    const h = this.clic ? 0 : this.humano * 0.01;
    if (h) this._aMano(v, h);
    v.espera += tarde;
    if (this.testigo) this.testigo(pieza, v.fuerza, v.espera);
    // the hi-hat is one cymbal: hitting it again chokes the open one
    if (!this.clic && (pieza === PIEZAS.HIHAT || pieza === PIEZAS.ABIERTO)) {
      for (const o of this._voces) if (o !== v && o.pieza === PIEZAS.ABIERTO) this._callar(o, v.espera + Math.trunc(this.rate * 0.03));
    }
    if (!this.clic && this._conReales()) this._conMuestra(v);
  }
  // By hand: another strength, a hair late, hardly another pitch. The first beat almost doesn't move and the bar keeps its length.
  _aMano(v, h) {
    const uno = this._paso % Math.max(1, this.pasos()) === 0;
    if (this._enTocado) {                    // the drummer already gave it its time and strength
      v.color = h * 0.7 * this._suerte11(); v.afina = 1 + h * 0.01 * this._suerte11();
      return;
    }
    if (this._conReales() && this._muestras.mezcla) {
      const t = this._enRitmo ? Math.min(1, h / 0.3) : 0, a = ACENTO_DE[v.pieza];
      if (a && this._paso % 4 && v.fuerza > 0.4) v.fuerza *= 1 + t * (a[this._paso % 2] - 1);
      const uno1 = this._suerte11(), uno2 = this._suerte11();
      v.fuerza *= 1 + h * (v.pieza === PIEZAS.HIHAT ? 0.9 : 0.6) * 0.5 * (uno1 + uno2);
      if (this._paso !== this._pasoCorrido) { this._pasoCorrido = this._paso; this._corrido = this._suerte01(); }
      v.espera = this._comoBaterista(v.pieza) + Math.trunc(this.rate * h * (uno ? 0.002 * this._suerte01() : 0.004 * this._corrido + 0.003 * this._suerte01()));
      v.color = h * 0.7 * this._suerte11();
      return;
    }
    v.fuerza *= 1 + h * 0.3 * this._suerte11();
    if (v.pieza === PIEZAS.HIHAT && this._paso % 4 && this._enRitmo) v.fuerza *= 1 - h * (this._paso % 2 ? 0.45 : 0.25);
    v.espera = this._comoBaterista(v.pieza) + Math.trunc(this.rate * h * (uno ? 0.002 : 0.006) * this._suerte01());
    v.afina = 1 + h * 0.025 * this._suerte11();
  }
  // Where a drummer of this style puts the piece in that sixteenth, in frames late. Humanize 30 is what was measured; more, up to half as
  // much again. With swing only on the beat, as the swing moves the rest. Only written hits: not fills, not the accent.
  _comoBaterista(pieza) {
    if (!this._escritoAhora || pieza >= PIEZAS_BATERIA || this._suena >= NESCRITOS) return 0;
    const l = this._paso % 4, g = GENERO_DE[this._suena], r = this.ritmo();
    const m = l && (this.groove || r.swing !== 0.5 || (r.swing16 ?? 0.5) !== 0.5) ? 0 : HUMANO[g][pieza][l];
    const f = Math.fround;                   // in single precision, as the original: whole frames come out the same
    return Math.trunc(f(f(this.largoPasos(1) * Math.min(1.5, f(f(this.humano * f(0.01)) / f(0.3)))) * Math.max(0, f(f(HUMANO_BASE[g]) + f(m)))));
  }
  // Recorded hits: the strength picks the layer as well as the volume. Among those alike one at random, never a recent one.
  _conMuestra(v) {
    const k = this._muestras, a = k.primero[v.pieza], b = k.primero[v.pieza + 1];
    if (!(b > a)) return;                    // no such piece: the synthesized one stays
    const pide = Math.min(1, 26 * Math.log10(Math.max(0.02, v.fuerza)) - 5), lejos = i => Math.abs(k.golpes[i].nivel - pide);
    let i = a;
    while (i + 1 < b && lejos(i + 1) < lejos(i)) i++;
    const ventana = k.mezcla ? 12 : 8, evita = k.mezcla ? RECUERDA : 2;
    let j = i + 1;
    while (j - i < ventana && (i > a || j < b)) {
      const antes = i > a ? lejos(i - 1) : 99, sigue = j < b ? lejos(j) : 99;
      if (Math.min(antes, sigue) > 2 && j - i >= 4) break;
      if (antes < sigue) i--; else j++;
    }
    const salio = this._salio[v.pieza];
    let cual = i, libres = 0;
    for (let g = i; g < j; g++) {
      if (j - i > evita && salio.indexOf(g) >= 0 && salio.indexOf(g) < evita) continue;
      let d = this._dado; d ^= d << 13; d ^= d >>> 17; d ^= d << 5; this._dado = d >>> 0;
      if ((this._dado >>> 8) % ++libres === 0) cual = g;
    }
    salio.pop(); salio.unshift(cual);
    const g = k.golpes[cual];
    v.audio = k.audio; v.desde = g.desde; v.largo = g.largo;
    v.fuerza = g.ganancia * Math.pow(10, pide / 20) * SIEMPRE;
    if (k.mezcla && (v.pieza === PIEZAS.REDOBLANTE || v.pieza === PIEZAS.TOM_BAJO || v.pieza === PIEZAS.TOM_ALTO)) v.color += Math.max(-0.6, 0.03 * Math.min(0, pide + 5));
  }
  _vaciarSala() {
    this._c1.clear(); this._c2.clear(); this._c3.clear(); this._c4.clear(); this._izq.clear(); this._der.clear();
    this._resto = 0;
  }
  _azar() {
    this._ruido = (Math.imul(this._ruido, 1103515245) + 12345) >>> 0;
    return (this._ruido >>> 1) / 0x3fffffff - 1;
  }
  // The musical choices have their own dice (xorshift): the same seed varies a rhythm the same way
  _tirar() { let x = this._suerte; x ^= x << 13; x ^= x >>> 17; x ^= x << 5; return this._suerte = x >>> 0; }
  _suerte01() { return (this._tirar() >>> 8) / 16777216; }
  _suerte11() { return this._suerte01() * 2 - 1; }
  _chance(p) { return p > 0 && this._suerte01() < p; }
  _sonido(v) {
    if (v.espera > 0) { v.espera--; return 0; }
    const t = v.n++ / this.rate;
    const tono = f => {
      v.fase += 2 * Math.PI * f * v.afina / this.rate;
      if (v.fase > 2 * Math.PI) v.fase -= 2 * Math.PI;
      return Math.sin(v.fase);
    };
    const siseo = () => { const x = this._azar(), y = x - v.previo; v.previo = x; return y; };
    const k = KITS[this._kitSuena];
    let dura = 0.05;
    switch (v.pieza) {
      case PIEZAS.BOMBO: dura = k.cola * 3.125; break;
      case PIEZAS.REDOBLANTE: dura = k.redoble * 3.75; break;
      case PIEZAS.HIHAT: dura = k.hihat * 4.5; break;
      case PIEZAS.ABIERTO: dura = k.abierto * 3.2; break;
      case PIEZAS.PALMAS: dura = 0.3; break;
      case PIEZAS.CRASH: dura = k.crash * 3.2; break;
      case PIEZAS.TOM_BAJO: dura = 0.5; break;
      case PIEZAS.TOM_ALTO: dura = 0.4; break;
      case PIEZAS.PITIDO: dura = 0.06; break;
      case PIEZAS.CENCERRO: dura = 0.2; break;
      case PIEZAS.PALITOS: dura = 0.04; break;
    }
    if (t > dura) { v.pieza = -1; return 0; }
    let s = 0;
    switch (v.pieza) {
      case PIEZAS.BOMBO: s = tono(k.bombo + k.barrido * Math.exp(-t / 0.03)) * Math.exp(-t / k.cola) * 1.1; break;
      case PIEZAS.REDOBLANTE: s = this._azar() * k.ruido * Math.exp(-t / k.redoble) + tono(k.cuerpo) * k.parche * Math.exp(-t / 0.05); break;
      case PIEZAS.HIHAT: s = siseo() * 0.45 * k.brillo * Math.exp(-t / k.hihat); break;
      case PIEZAS.ABIERTO: s = siseo() * 0.4 * k.brillo * Math.exp(-t / k.abierto); break;
      case PIEZAS.PALMAS: s = this._azar() * 0.6 * (t < 0.03 ? Math.exp(-(t % 0.01) / 0.003) : Math.exp(-(t - 0.03) / 0.08)); break;
      case PIEZAS.CRASH: s = siseo() * 0.35 * k.brillo * Math.exp(-t / k.crash); break;
      case PIEZAS.TOM_BAJO: s = tono((95 + 40 * Math.exp(-t / 0.05)) * k.tom) * 0.8 * Math.exp(-t / 0.18); break;
      case PIEZAS.TOM_ALTO: s = tono((160 + 60 * Math.exp(-t / 0.04)) * k.tom) * 0.7 * Math.exp(-t / 0.14); break;
      case PIEZAS.PITIDO: s = tono(v.fuerza > 1 ? 1760 : 880) * 0.5 * Math.min(1, t / 0.002) * Math.exp(-t / 0.018); break;
      case PIEZAS.CENCERRO: {
        const a = tono(540 * (v.fuerza > 1 ? 1.19 : 1));
        s = Math.tanh(3 * (a + Math.sin(v.fase * 1.48))) * 0.3 * Math.exp(-t / 0.05);
        break;
      }
      case PIEZAS.PALITOS: s = (siseo() * 0.3 + tono(v.fuerza > 1 ? 3400 : 2600) * 0.45) * Math.exp(-t / 0.006); break;
      default: s = (tono(1600) * 0.4 + this._azar() * 0.3) * Math.exp(-t / 0.008); break;
    }
    return s * v.fuerza;
  }
  largoPasos(n) {
    if (this.fino > 0) return Math.round((this.clic ? n * 4 / PASOS_NEGRA : n) * (this.rate * 15 / this.fino));
    const semi = Math.trunc(this.rate * 60 / this.bpm / 4);
    return this.clic ? Math.trunc(n * semi * 4 / PASOS_NEGRA) : n * semi;
  }
  // where the middle of a beat falls: 0.5 straight, 0.67 triplets
  _medioPulso() {
    return this.groove === 1 ? 0.5 + this.cantidad / 600 : this.groove === 0 || this.groove === 4 ? this.ritmo().swing : 0.5;
  }
  // How many frames late sixteenth i of a bar falls; the first is always in place. Swing stretches the first half of a stretch and
  // squeezes the second with everything in it, so no sixteenth is left glued to the next.
  atraso(i, porCompas) {
    if (i <= 0 || i >= porCompas) return 0;
    const semi = this.largoPasos(1), cuanto = this.cantidad * 0.01, r = this.ritmo();
    const estira = (tramo, medio) => {
      const k = i % tramo;
      if (medio === 0.5 || i - k + tramo > porCompas) return 0;
      return semi * (k <= tramo / 2 ? k : tramo - k) * (2 * medio - 1);
    };
    const propio = () => r.swing !== 0.5 ? estira(4, r.swing) : estira(2, r.swing16 ?? 0.5);
    // a hair added: 0.67 - 0.5 and the like land on whole frames in one precision and just under them in another
    const entero = v => Math.trunc(v + (v < 0 ? -1e-3 : 1e-3));
    switch (this.groove) {
      case 1: return entero(estira(4, this._medioPulso()));
      case 2: return entero(estira(2, 0.5 + cuanto / 6));
      case 3: return entero(estira(8, 0.5 + cuanto / 6));
      case 4: return entero(propio() + semi * cuanto * (i % 4 ? 0.15 : 0.075) * (((Math.imul(i, 2654435761) >>> 13) & 15) / 7.5 - 1));
      default: return entero(propio());
    }
  }
  // the one that plays; silent, the chosen one
  ritmo() { return RITMOS[this.estado === ESTADO.CALLADA ? this.estilo : this._suena]; }
  _otraFrase() { this._enFrase = 0; this._frase++; }
  _tomarRitmo() { if (this.estilo !== this._suena) { this._suena = this.estilo; this._paso = 0; this._otraFrase(); } }
  _empezar(nuevo) {
    this.estado = nuevo;
    this._paso = 0; this._falta = 1; this._corrido16 = 0; this._enFrase = 0; this._compasDado = '';
    this._terminar = this._llenando = this._acentoPendiente = this._cambiarPuente = this._esperaRelleno = false;
    this.relleno = this.puente = false; this._compases = 0;
    this._parteSuena = this.parte;
    this._tomarRitmo();
  }
  // From the rhythm's count (sixteenths) to the metronome's (24 a quarter) or back, without moving the beat
  _cambiarClic() {
    const u = PASOS_NEGRA / 4, semi = this.largoPasos(this.clic ? u : 1), por = this._pasosDe(!this.clic), va = this._paso % por;
    if (this.clic) {
      const g = this._falta - this._corrido16;
      let k = 0;
      while (g + Math.trunc(semi * k / u) <= 0) k++;
      this._paso = va * u + k;
      this._falta = g + Math.trunc(semi * k / u);
      this._corrido16 = 0;
    } else {
      const k = (u - va % u) % u;
      this._falta += Math.trunc(semi * (va + k) / u) - Math.trunc(semi * va / u);
      this._suena = this.estilo;
      this._parteSuena = this.parte;
      this._paso = (va + k) / u % this.pasos();
      this._corrido16 = this.atraso(this._paso, this.pasos());
      this._falta += this._corrido16;
      this._otraFrase();
    }
    this.estado = ESTADO.TOCANDO;
    this.relleno = this.puente = false;
    this._esperaRelleno = this._llenando = this._terminar = this._cambiarPuente = this._crash = false;
  }
  // what is written at step j of a row: x a hit, X accented, g soft; '' nothing
  _escrito(r, p, j) { const c = r.filas[p] && r.filas[p][j]; return !c || c === '.' ? '' : c; }
  // the same, with what this bar of the phrase changes
  _tocado(r, p, j, capa, enCompas) {
    const c = this._escrito(r, p, j);
    if (!capa) return c;
    const q = capa[p][enCompas] || '';
    if (p === PIEZAS.HIHAT && !q && capa[PIEZAS.ABIERTO][enCompas] === 'x') return '';
    return !q ? c : q === '-' ? '' : q === 't' ? (c ? '' : 'x') : q === 'u' ? (c ? (c === 'g' ? '' : c) : 'g') : q;
  }
  // at the start of a bar: what changes in it. If it comes out like the bar before, the next variant is tried
  _elegirCapa(r, j, cuanto) {
    const e = escuelaDe(this._suena);
    for (let i = 0; i <= 4; i++) {
      const capa = capaDe(e, this._frase, this._enFrase, cuanto, i);
      let queda = r.pasosCompas + ':';
      for (let p = 0; p < PIEZAS_BATERIA; p++) for (let k = 0; k < r.pasosCompas; k++) queda += this._tocado(r, p, j + k, capa, k) || '.';
      if (queda === this._compasDado && i < 4 && cuanto > 10 && e !== E_NADA) continue;
      this._compasDado = queda;
      this._capa = capa;
      return;
    }
  }
  _acentuar() {
    switch (this.acento) {
      case 0: this._golpe(PIEZAS.BOMBO); this._golpe(PIEZAS.CRASH); break;
      case 1: this._golpe(PIEZAS.CRASH); break;
      case 2: this._golpe(PIEZAS.ABIERTO, 1.2); break;
      case 3: this._golpe(PIEZAS.BOMBO); this._golpe(PIEZAS.ABIERTO, 1.2); break;
      default: this._golpe(PIEZAS.TOM_ALTO); this._golpe(PIEZAS.TOM_BAJO); break;
    }
  }
  // in turn or at random the left-out fills are skipped (all left out: all play); at random, from a bag, never the same twice running
  _elegirRelleno() {
    if (this.queRelleno >= 2) return this.queRelleno - 2;
    const todos = (1 << NRELLENOS) - 1, fuera = this.rellenosFuera === todos ? 0 : this.rellenosFuera;
    if (this.queRelleno === 0) {
      for (let i = 0; i < NRELLENOS; i++) { const r = this._ronda++ % NRELLENOS; if (!(fuera >> r & 1)) return r; }
      return 0;
    }
    if (fuera !== this._bolsaFuera) { this._bolsa = []; this._bolsaFuera = fuera; }
    const b = this._bolsa;
    if (!b.length) {
      for (let i = 0; i < NRELLENOS; i++) if (!(fuera >> i & 1)) b.push(i);
      for (let i = b.length - 1; i > 0; i--) { const k = this._tirar() % (i + 1); [b[i], b[k]] = [b[k], b[i]]; }
      if (b.length > 1 && b[b.length - 1] === this._ultimo) [b[0], b[b.length - 1]] = [b[b.length - 1], b[0]];
    }
    return this._ultimo = b.pop();
  }
  _pasoClic(porCompas, enCompas) {
    const suena = CLIC_PIEZA[this.sonidoClic], seis = this.golpes === SEIS_OCHO, sub = this.subdivision;
    const porPulso = seis ? PASOS_NEGRA / 2 : PASOS_NEGRA, contando = this.estado === ESTADO.CUENTA;
    this._falta += this.largoPasos(enCompas + 1) - this.largoPasos(enCompas);
    this.pulso = Math.trunc(enCompas / porPulso);
    if (enCompas % porPulso === 0) {
      const fuerza = !enCompas ? 1.6 : seis && enCompas === porCompas / 2 ? 1.0 : seis ? 0.6 : 0.8;
      this._golpe(contando ? PIEZAS.PALITOS : suena, fuerza);
    } else if (!contando && sub > 1 && enCompas % Math.trunc(porPulso / sub) === 0) this._golpe(suena, 0.35);
    if (!contando) this.estado = ESTADO.TOCANDO;
    this.relleno = false; this._terminar = false;
    if (++this._paso >= porCompas && contando) { const queda = this._falta; this._empezar(ESTADO.TOCANDO); this._falta = queda; }
  }
  _pasoRelleno(porCompas, enCompas, mano, vari) {
    const k = enCompas - (porCompas - 8), e = escuelaDe(this._suena);
    if (!this._llenando) { this._relleno = this._elegirRelleno(); this._llenando = true; }
    const f = RELLENOS[this._relleno];
    let c = f[k];
    // with triplet swing the fill goes in triplets: three hits a beat, and the fourth's moves to the third if it was free
    if (this._medioPulso() >= 0.6) c = k % 4 === 3 ? '.' : k % 4 === 2 && c === '.' ? f[k + 1] : c;
    const que = { S: PIEZAS.REDOBLANTE, T: PIEZAS.TOM_ALTO, L: PIEZAS.TOM_BAJO, K: PIEZAS.BOMBO, P: PIEZAS.PALMAS, C: PIEZAS.CRASH }[c] ?? -1;
    const fuerza = (0.6 + 0.06 * k) * mano * (1 + 0.15 * vari * this._suerte11());
    const solas = que === PIEZAS.PALMAS && this._conReales();     // claps alone are no drummer's fill
    if (solas) this._golpe(PIEZAS.REDOBLANTE, fuerza);
    if (que >= 0) this._golpe(que, solas ? fuerza * 0.5 : fuerza);
    else if ((e === E_ROCK || e === E_FUNK) && this._chance(0.2 * vari)) this._golpe(PIEZAS.REDOBLANTE, 0.22 * mano);
    if (enCompas % 4 === 0 && que !== PIEZAS.BOMBO) this._golpe(PIEZAS.BOMBO, mano);
  }
  // the bridge: half time over the same rhythm
  _pasoPuente(r, porCompas, enCompas, ganas, mano, platillo) {
    const j = this._paso % (porCompas * r.compases), medio = porCompas % 8 ? porCompas - 4 : porCompas / 2;
    if (enCompas === 0 || (this._escrito(r, PIEZAS.BOMBO, j) && enCompas < medio && enCompas % 2 === 0)) this._golpe(PIEZAS.BOMBO, mano);
    if (enCompas === medio) this._golpe(PIEZAS.REDOBLANTE, mano);
    if (enCompas % 4 === 0 && !platillo) this._golpe(ganas < 25 ? PIEZAS.HIHAT : PIEZAS.ABIERTO, 0.7 * mano);
  }
  _pasoRitmo(r, porCompas, enCompas, ganas, mano, vari, platillo) {
    const j = this._paso % (porCompas * r.compases), sub = enCompas % 4, familia = familiaDe(this._suena), e = escuelaDe(this._suena);
    if (enCompas === 0) this._elegirCapa(r, j, this.variacion);
    const capa = this.relleno && !this._esperaRelleno ? null : this._capa;       // with a fill there is no closing: the fill is it
    if (vari && enCompas === 0 && this._enFrase === 0 && this._compases && this._frase % 2 === 0 && !platillo && ganas >= 25 && familia !== FAMILIA.FIJA) {
      this._golpe(PIEZAS.CRASH, 0.75 * mano); platillo = true;                   // every other phrase
    }
    // how the chorus opens the hi-hat: rock on the beats, dance between them, the rest at the end of each half bar
    const abre = familia === FAMILIA.ROCK ? (this._parteSuena && sub === 0) || (ganas > 75 && enCompas % 2 === 0)
      : (this._parteSuena || ganas > 75) && (familia === FAMILIA.BAILE ? sub === 2 : enCompas % 8 === 6);
    for (let p = 0; p < PIEZAS_BATERIA; p++) {
      const c = this._tocado(r, p, j, capa, enCompas);
      if (!c) continue;
      let pieza = p, fuerza = mano;
      if (c === 'g') fuerza *= p === PIEZAS.REDOBLANTE ? 0.3 : 0.5;
      if (p === PIEZAS.HIHAT || p === PIEZAS.ABIERTO) {
        if (platillo) continue;              // the hand is on the crash
        if (ganas < 25) { if (enCompas % 2) continue; pieza = PIEZAS.HIHAT; }
        else if (abre) pieza = PIEZAS.ABIERTO;
        else if (p === PIEZAS.HIHAT && familia === FAMILIA.ROCK && (this._parteSuena || ganas > 75)) continue;
      } else if (ganas < 25 && p === PIEZAS.REDOBLANTE) pieza = PIEZAS.ARO;
      if (vari && c !== 'g') {
        fuerza *= c === 'X' || sub === 0 ? 1 + 0.08 * vari : sub === 2 ? 1 - 0.12 * vari : 1 - 0.3 * vari;
        fuerza *= 1 + 0.1 * vari * this._suerte11();
      }
      this._enRitmo = c === 'x'; this._escritoAhora = true;
      if (pieza === PIEZAS.PALMAS && sub === 0 && this._conReales() && !this._tocado(r, PIEZAS.REDOBLANTE, j, capa, enCompas)) {
        this._golpe(PIEZAS.REDOBLANTE, fuerza);
        fuerza *= 0.5;
      }
      this._golpe(pieza, fuerza);
    }
    this._enRitmo = this._escritoAhora = false;
    if ((e === E_ROCK || e === E_FUNK) && ganas > 65 && enCompas % 8 === 7
      && !this._tocado(r, PIEZAS.REDOBLANTE, j, capa, enCompas) && !this._tocado(r, PIEZAS.BOMBO, j, capa, enCompas)) this._golpe(PIEZAS.REDOBLANTE, 0.25);
    if (ganas > 85 && enCompas === 0 && this._compases % 2 === 0 && !platillo && familia !== FAMILIA.FIJA) this._golpe(PIEZAS.CRASH, 0.7);
  }
  // One sixteenth of a played rhythm: the verse or the chorus and, with a fill, the whole bar from one of its own (or its ending, when
  // finishing). False if it has no fill: then the usual one plays.
  _tocar(t, enCompas, porCompas, mano, ganas, platillo) {
    const llena = this.relleno && !this._esperaRelleno;
    let s, desde;
    if (llena) {
      if (this._terminar && t.fin) s = t.fin;
      else if (!t.rellenos.length) return false;
      else {
        if (!this._llenando) this._relleno = this._elegirRelleno();
        s = t.rellenos[this._relleno % t.rellenos.length];
      }
      this._llenando = true;
      desde = enCompas * SEMI;
    } else {
      s = this._parteSuena ? t.b : t.a;
      desde = this._paso % (porCompas * s.compases) * SEMI;
    }
    const largo = porCompas * s.compases * SEMI, semi = this.largoPasos(1), g = s.golpes, primero = !llena && this._paso === 0;
    const suena = (o, tarde) => {
      let pieza = o.pieza;
      const fuerza = o.fuerza / 255 * 1.25 * mano;
      if ((pieza === PIEZAS.HIHAT || pieza === PIEZAS.ABIERTO) && platillo) return;             // the hand is on the crash
      if (ganas < 25) { if (pieza === PIEZAS.ABIERTO) pieza = PIEZAS.HIHAT; else if (pieza === PIEZAS.REDOBLANTE && fuerza > 0.5) pieza = PIEZAS.ARO; }
      this._golpe(pieza, fuerza, tarde);
    };
    this._enTocado = true;
    // a hit of the one played a hair early is at the end of the loop: starting, it is not missed
    if (primero) for (let i = g.length - 1; i >= 0 && g[i].pos >= largo - SEMI / 2; i--) suena(g[i], 0);
    let i = 0;
    while (i < g.length && g[i].pos < desde) i++;
    for (; i < g.length && g[i].pos < desde + SEMI; i++) {
      if (primero && g[i].pos >= largo - SEMI / 2) continue;
      suena(g[i], Math.trunc((g[i].pos - desde) * semi / SEMI));
    }
    this._enTocado = false;
    return true;
  }
  _paso_() {
    if (this._paso % this.pasos() === 0) this._cambiarMuestras(true);
    if (!this.clic && this._paso % this.pasos() === 0 && this.estado === ESTADO.TOCANDO) this._tomarRitmo();
    const r = this.ritmo(), porCompas = this.pasos(), enCompas = this._paso % porCompas;
    if (this._alCompas && this._paso && enCompas === 0) { this._hacer(ORDEN.PARAR); return; }
    this.avance = Math.trunc((enCompas + 1) * 100 / porCompas);
    if (this.clic) { this._pasoClic(porCompas, enCompas); return; }
    // what this step was really late is given back, not what it would be now: the swing may have changed in between
    const sigue = this.atraso(enCompas + 1, porCompas);
    this._falta += this.largoPasos(1) + sigue - this._corrido16;
    this._corrido16 = sigue;
    this.pulso = Math.trunc(enCompas / 4);
    if (this.estado === ESTADO.CUENTA) {
      if (enCompas % 4 === 0) this._golpe(PIEZAS.ARO, enCompas ? 0.8 : 1.2);
      if (++this._paso >= porCompas) { const queda = this._falta; this._empezar(ESTADO.TOCANDO); this._crash = true; this._falta = queda; }
      return;
    }
    if (this.estado === ESTADO.TERMINANDO && enCompas === 0 && this._paso) {
      this._golpe(PIEZAS.BOMBO); this._golpe(PIEZAS.CRASH);
      this.estado = ESTADO.CALLADA;
      return;
    }
    const ganas = this.intensidad, mano = 0.4 + 0.012 * ganas, vari = this.variacion * 0.01;
    let platillo = false;
    if (this._crash && enCompas === 0) {     // out of a fill: a crash, with a kick even if none is written
      if (ganas >= 25) {
        const c = this._escrito(r, PIEZAS.BOMBO, this._paso % (porCompas * r.compases));
        this._golpe(PIEZAS.CRASH, 0.9 * mano);
        if (!this.puente && !r.tocado && c !== 'x' && c !== 'X') this._golpe(PIEZAS.BOMBO, mano);
        platillo = true;
      }
      this._crash = false;
    }
    if (r.tocado && (!this.puente || (this.relleno && !this._esperaRelleno)) && this._tocar(r.tocado, enCompas, porCompas, mano, ganas, platillo)) { /* the drummer played it */ }
    else if (this.relleno && !this._esperaRelleno && enCompas >= porCompas - 8) this._pasoRelleno(porCompas, enCompas, mano, vari);
    else if (this.puente) this._pasoPuente(r, porCompas, enCompas, ganas, mano, platillo);
    else this._pasoRitmo(r, porCompas, enCompas, ganas, mano, vari, platillo);
    if (this._acentoPendiente && enCompas % 2 === 0) { this._acentuar(); this._acentoPendiente = false; }
    if (++this._paso % porCompas === 0) this._finCompas(porCompas);
  }
  _finCompas(porCompas) {
    this._compases++;
    if (++this._enFrase === 8) this._otraFrase();
    const sigue = this._esperaRelleno, cada = this.rellenoAuto;                  // sigue: the fill's bar only starts now
    this._esperaRelleno = false;
    if (this.relleno && !sigue) {
      this.relleno = false; this._llenando = false; this._crash = true;
      this._parteSuena = this.parte;
      this._paso = 0;                        // a fill closes what came before: another phrase starts
      this._otraFrase();
      if (this._cambiarPuente) { this.puente = !this.puente; this._cambiarPuente = false; }
    }
    if (this._terminar && !sigue) { this._terminar = false; this.estado = ESTADO.TERMINANDO; this._paso = porCompas; }
    if (cada > 1 && this.estado === ESTADO.TOCANDO && !this.relleno && this._compases % cada === cada - 1) this.relleno = true;
    if (this.estado === ESTADO.TOCANDO) this._tomarRitmo();
  }
  // with less than a beat to go there is no time for a fill: it goes in the next bar
  _pedirRelleno() {
    if (this.relleno) return;
    this.relleno = true;
    const por = this.pasos();
    this._esperaRelleno = !this.clic && this._paso % por > por - 4;
  }
  _hacer(o) {
    const st = this.estado;
    switch (o) {
      case ORDEN.TOCAR:
        if (st === ESTADO.CALLADA) { this._empezar((this.clic ? this.cuentaPrevia : this.conIntro) ? ESTADO.CUENTA : ESTADO.TOCANDO); this._enPulso(); this._crash = false; }
        break;
      case ORDEN.PARAR:
        this.estado = ESTADO.CALLADA; this._alCompas = false; this._bajan = 0; this.frenando = this.relleno = this.puente = false;
        this._esperaRelleno = this._llenando = this._terminar = this._acentoPendiente = this._cambiarPuente = false;
        break;
      case ORDEN.INTRO: if (st === ESTADO.CALLADA) { this._empezar(ESTADO.CUENTA); this._enPulso(); } break;
      case ORDEN.RELLENO: if (st === ESTADO.TOCANDO) this._pedirRelleno(); break;
      case ORDEN.PARTE:
        this.parte = this.parte ? 0 : 1;
        if (st === ESTADO.TOCANDO) this._pedirRelleno(); else this._parteSuena = this.parte;
        break;
      case ORDEN.FINAL:
        if (st === ESTADO.TOCANDO) { this._pedirRelleno(); this._terminar = true; }
        else if (st === ESTADO.CUENTA) this.estado = ESTADO.CALLADA;
        break;
      case ORDEN.ACENTO: if (st === ESTADO.TOCANDO && this.acentoCuantizado) this._acentoPendiente = true; else this._acentuar(); break;
      case ORDEN.PUENTE: if (st === ESTADO.TOCANDO) { this._pedirRelleno(); this._cambiarPuente = !this._cambiarPuente; } break;
      case ORDEN.PARAR_COMPAS:
        if (st === ESTADO.TOCANDO || st === ESTADO.TERMINANDO) this._alCompas = this.frenando = true;
        else if (st === ESTADO.CUENTA) this._hacer(ORDEN.PARAR);
        break;
      case ORDEN.PARAR_FADE:
        if (st !== ESTADO.CALLADA && !this._bajan) { this._bajan = this._bajaTotal = Math.max(1, Math.trunc(this.rate * BAJADA)); this.frenando = true; }
        break;
    }
  }
}

// The helper the page uses to translate a preset into the engine's settings shape (for saving/display). Presets saved before the
// phrases, automatic fills and accents existed get the usual values.
export function presetSettings(p) {
  return {
    estilo: p.estilo, bpm: p.bpm, volumen: (p.volumen ?? 70) / 100, kit: p.kit, intensidad: p.intensidad,
    queRelleno: p.relleno, nivel: (p.nivel || [100, 100, 100, 100]).slice(), groove: p.groove,
    cantidad: p.cantidad, drive: p.drive, reverb: p.reverb, humano: p.humano,
    variacion: p.variacion ?? 35, rellenoAuto: p.rellenoAuto ?? 0, rellenosFuera: p.rellenosFuera ?? 0, acento: p.acento ?? 0,
  };
}
