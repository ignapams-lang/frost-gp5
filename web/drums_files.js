// The user's own drums for the Drums page, ported from the MX5 project's editor (kitpropio.js, ritmopropio.js, midibateria.h; MIT):
// a kit built from sound files, a rhythm read from a General MIDI drum file, and any rhythm written out as a .mid. Pure: no DOM; the
// page that uses it is metronome_view.js.
import { RITMOS } from './drums_engine.js?v=1.21.25';

const SR = 48000;
export const PIEZAS_KIT = ['Kick', 'Snare', 'Hi-hat', 'Open hat', 'Clap', 'Crash', 'Low tom', 'High tom', 'Rim'];        // the engine's order
const LARGO = [0.8, 0.75, 0.32, 1.5, 0.5, 3.0, 1.4, 1.2, 0.35];          // seconds at most
const BAL = [0, 0, -11, -8.5, -4, -4, -1, -0.5, -4];                     // dB of each piece's loudest hit in the kit
export const TOPE_KIT = 64 * 1024 * 1024;                                // bytes of sound

// One hit: from its attack (8 % of the peak) to its length, with 10 ms of fade. Null if it is silence.
function prepararGolpe({ l, r }, pieza) {
  let pico = 0;
  for (let i = 0; i < l.length; i++) pico = Math.max(pico, Math.abs(l[i]), Math.abs(r[i]));
  if (pico < 1e-4) return null;
  let ini = 0;
  while (Math.max(Math.abs(l[ini]), Math.abs(r[ini])) < pico * 0.08) ini++;
  const n = Math.min(l.length - ini, Math.round(LARGO[pieza] * SR)), baja = Math.min(n, Math.round(0.01 * SR));
  const a = new Float32Array(n), b = new Float32Array(n);
  for (let i = 0; i < n; i++) { const g = i >= n - baja ? (n - i) / baja : 1; a[i] = l[ini + i] * g; b[i] = r[ini + i] * g; }
  let e = 0;                                                             // how loud: the energy of the first 120 ms
  const m = Math.min(n, Math.round(0.12 * SR));
  for (let i = 0; i < m; i++) e += a[i] * a[i] + b[i] * b[i];
  return { l: a, r: b, pico, fuerte: 10 * Math.log10(e / Math.max(1, m) + 1e-12) };
}
/** piezas: nine lists of { l, r } (Float32Array at 48 kHz). The kit as leerKit takes it: { texto, audio (Int16Array, stereo), golpes }. */
export function armarKit(piezas) {
  const lineas = [], partes = [];
  let at = 0;
  piezas.forEach((lista, p) => {
    const hechos = lista.map(x => prepararGolpe(x, p)).filter(Boolean);
    if (!hechos.length) return;
    hechos.sort((x, y) => y.fuerte - x.fuerte);
    for (const h of hechos) {
      const norma = 0.92 / h.pico, gan = Math.min(50, Math.max(1e-4, 10 ** ((BAL[p] - 12 - h.fuerte) / 20) / norma));
      lineas.push([p, Math.min(0, h.fuerte - hechos[0].fuerte).toFixed(1), gan.toFixed(5), at, h.l.length].join('\t'));
      partes.push([h, norma]);
      at += h.l.length;
    }
  });
  if (!lineas.length) throw new Error('Add at least one sound');
  if (at * 4 > TOPE_KIT) throw new Error('Too much sound for one kit (up to 64 MB): use fewer or shorter hits');
  const audio = new Int16Array(at * 2), s16 = x => Math.max(-32768, Math.min(32767, Math.round(x * 32767)));
  let o = 0;
  for (const [h, norma] of partes) for (let i = 0; i < h.l.length; i++) { audio[o++] = s16(h.l[i] * norma); audio[o++] = s16(h.r[i] * norma); }
  return { texto: lineas.join('\n') + '\n', audio, golpes: lineas.length };
}

const U = 96;                                                            // units a quarter note
const GM = { 35: 0, 36: 0, 38: 1, 40: 1, 37: 8, 39: 4, 42: 2, 44: 2, 51: 2, 53: 2, 59: 2, 46: 3, 49: 5, 52: 5, 55: 5, 57: 5, 41: 6, 43: 6, 45: 6, 47: 7, 48: 7, 50: 7 };
/** The piece a General MIDI drum note plays (a ride goes to the hi-hat), or -1. */
export const piezaGM = nota => GM[nota] ?? -1;
/** A note-on as { piece, velocity }, or null: a pad or a program playing the kit, on any channel. */
export function golpeMidi(data) {
  if (!data || (data[0] & 0xf0) !== 0x90 || !data[2]) return null;
  const piece = piezaGM(data[1]);
  return piece < 0 ? null : { piece, velocity: data[2] };
}

/** A standard MIDI file: the notes of every track in 1/96 of a quarter note, the tempo and the time signature. */
export function leerMidi(buf) {
  const d = new Uint8Array(buf), txt = (i, n) => String.fromCharCode(...d.slice(i, i + n));
  const u32 = i => (d[i] << 24 | d[i + 1] << 16 | d[i + 2] << 8 | d[i + 3]) >>> 0;
  if (d.length < 14 || txt(0, 4) !== 'MThd') throw new Error('That is not a MIDI file');
  const tpq = d[12] << 8 | d[13], pistas = d[10] << 8 | d[11];
  if (!tpq || tpq & 0x8000) throw new Error('This MIDI file uses a time format that is not supported');
  let i = 8 + u32(4), bpm = 0, num = 4, den = 4;
  const notas = [];
  for (let k = 0; k < pistas && i + 8 <= d.length; k++) {
    if (txt(i, 4) !== 'MTrk') throw new Error('Damaged MIDI file');
    const fin = Math.min(d.length, i + 8 + u32(i + 4));
    let j = i + 8, t = 0, run = 0;
    const vlq = () => { let v = 0, c; do { c = d[j++]; v = v * 128 + (c & 0x7f); } while (c & 0x80 && j < fin); return v; };
    while (j < fin) {
      t += vlq();
      let st = d[j];
      if (st < 0x80) st = run; else j++;
      if (st === 0xff) {
        const tipo = d[j++], n = vlq();
        if (tipo === 0x51 && n === 3 && !bpm) bpm = Math.round(60000000 / (d[j] << 16 | d[j + 1] << 8 | d[j + 2]));
        if (tipo === 0x58 && n >= 2 && t === 0) { num = d[j]; den = 2 ** d[j + 1]; }
        j += n;
      } else if (st === 0xf0 || st === 0xf7) { const n = vlq(); j += n; } else if (st < 0x80) throw new Error('Damaged MIDI file');
      else {
        run = st;
        const tipo = st & 0xf0, a = d[j++], b = tipo === 0xc0 || tipo === 0xd0 ? 0 : d[j++];
        if (tipo === 0x90 && b > 0) notas.push({ t: t * U / tpq, nota: a, vel: b });
      }
    }
    i = fin;
  }
  return { notas, bpm: Number.isFinite(bpm) && bpm || 120, num, den };
}
/** What was read, as part `como` (A verse, B chorus, R fill, F ending) of a rhythm, added to what it had (`antes`): a rhythm for ponerPropio. */
export function armarRitmo({ notas, bpm, num, den }, como, nombre, genero, antes = null) {
  if (den !== 4 || (num !== 4 && num !== 3)) throw new Error('Only 4/4 and 3/4 are supported');
  const compas = num * U, golpes = notas.filter(n => n.nota in GM), corta = como === 'R' || como === 'F';
  if (!golpes.length) throw new Error('No drum notes in that file (General MIDI)');
  if (antes && antes.pasos !== num * 4 && antes.secciones.some(([q]) => q !== como)) throw new Error('That file is in another time signature than this rhythm');
  const largo = Math.ceil((golpes.reduce((m, n) => Math.max(m, n.t), 0) + 1) / compas), compases = corta ? 1 : Math.min(8, Math.max(1, largo));
  const desde = corta ? (largo - 1) * compas : 0, hasta = desde + compases * compas;                   // of a fill, its last bar
  const lineas = golpes.filter(n => n.t >= desde - 6 && n.t < hasta).map(n => [
    Math.min(hasta - desde - 1, Math.max(0, Math.round(n.t - desde))), GM[n.nota], Math.max(1, Math.round(n.vel / 1.27))]).sort((a, b) => a[0] - b[0] || a[1] - b[1]);
  const quedan = (antes?.secciones || []).filter(([q]) => q !== como || como === 'R');
  if (como === 'R' && quedan.filter(([q]) => q === 'R').length >= 8) throw new Error('This rhythm already has eight fills');
  const secciones = [...quedan, [como, compases + ': ' + lineas.map(g => g.join(',')).join(' ')]].sort((a, b) => 'ABRF'.indexOf(a[0]) - 'ABRF'.indexOf(b[0]));
  if (secciones[0][0] !== 'A') throw new Error('Load the verse first');
  return { nombre, genero, bpm: antes?.bpm ?? Math.max(30, Math.min(300, bpm)), pasos: num * 4, secciones };
}

const NOTA = [36, 38, 42, 46, 39, 49, 45, 48, 37];                       // our nine pieces in General MIDI
/** Rhythm number `estilo` as a .mid (Uint8Array): written ones with their swing; played ones part after part, with a marker each. */
export function ritmoMidi(estilo) {
  const r = RITMOS[estilo], ev = [], semi = U / 4;
  let largo = 0;
  if (r.tocado) {
    const parte = (s, marca) => {
      if (!s) return;
      ev.push({ t: largo, marca });
      for (const g of s.golpes) ev.push({ t: largo + g.pos, nota: NOTA[g.pieza], vel: Math.max(1, Math.trunc(g.fuerza * 127 / 255)) });
      largo += s.compases * r.pasosCompas * semi;
    };
    parte(r.tocado.a, 'Verse'); parte(r.tocado.b, 'Chorus');
    r.tocado.rellenos.forEach((s, k) => parte(s, 'Fill ' + (k + 1)));
    parte(r.tocado.fin, 'Ending');
  } else {
    const sw = Math.max(0.5, Math.min(0.75, r.swing)), lugar = [0, sw / 2, sw, sw + (1 - sw) / 2], pasos = r.pasosCompas * r.compases;
    r.filas.forEach((f, p) => {
      for (let k = 0; k < Math.min(pasos, f.length); k++) if (f[k] !== '.') ev.push({ t: Math.trunc(k / 4) * U + Math.trunc(lugar[k % 4] * U + 0.5), nota: NOTA[p], vel: f[k] === 'X' ? 120 : f[k] === 'g' ? 45 : 96 });
    });
    largo = pasos * semi;
  }
  const todo = ev.flatMap(e => e.marca ? [e] : [e, { t: e.t + U / 8, nota: e.nota, vel: 0 }]).sort((a, b) => a.t - b.t || (b.vel === 0) - (a.vel === 0));
  const bytes = [], vlq = v => { const b = [v & 0x7f]; while (v >>= 7) b.unshift(0x80 | (v & 0x7f)); bytes.push(...b); }, letras = s => [...s].map(c => c.charCodeAt(0) & 0x7f);
  const meta = (tipo, d) => { bytes.push(0xff, tipo); vlq(d.length); bytes.push(...d); };
  const us = Math.trunc(60000000 / r.bpm);
  vlq(0); meta(3, letras(r.nombre)); vlq(0); meta(0x51, [us >> 16, us >> 8 & 255, us & 255]); vlq(0); meta(0x58, [r.pasosCompas / 4, 2, 24, 8]);
  let ahora = 0;
  for (const e of todo) {
    vlq(e.t - ahora); ahora = e.t;
    if (e.marca) meta(6, letras(e.marca)); else bytes.push(e.vel ? 0x99 : 0x89, e.nota, e.vel || 64);
  }
  vlq(Math.max(0, largo - ahora)); meta(0x2f, []);
  const n = bytes.length;
  return new Uint8Array([...letras('MThd'), 0, 0, 0, 6, 0, 0, 0, 1, 0, U, ...letras('MTrk'), n >>> 24, n >> 16 & 255, n >> 8 & 255, n & 255, ...bytes]);
}
