// The Drums page's drum machine and metronome: a port of the MX5 project's Bateria engine (bateria.h) to
// JavaScript for an AudioWorklet. It synthesizes five kits, 93 rhythms (ritmos.h plus ritmos_mas.inc),
// fills, groove, groove amount, intensity, humanize, drive and a small reverb, and the metronome click
// with its sounds, subdivisions, beats and count-in. Pure: no DOM, no audio API, no timers. The worklet
// that runs it is drums_worklet.js; the page is metronome_view.js; tests drive process() directly.
import { RITMOS, NRITMOS } from './drums_patterns.js?v=1.21.21';

export { RITMOS, NRITMOS };

// ---- kits: the same synthesis with other measurements (the first is Studio) ----
export const KITS = [
  { nombre: 'Studio', bombo: 48, barrido: 110, cola: 0.16, cuerpo: 185, ruido: 0.55, parche: 0.45, redoble: 0.08, hihat: 0.018, abierto: 0.14, crash: 0.50, brillo: 1.0, tom: 1.00 },
  { nombre: 'Big room', bombo: 44, barrido: 90, cola: 0.26, cuerpo: 170, ruido: 0.60, parche: 0.50, redoble: 0.16, hihat: 0.024, abierto: 0.20, crash: 0.80, brillo: 1.1, tom: 0.85 },
  { nombre: 'Tight', bombo: 58, barrido: 140, cola: 0.09, cuerpo: 230, ruido: 0.50, parche: 0.45, redoble: 0.05, hihat: 0.012, abierto: 0.09, crash: 0.30, brillo: 0.8, tom: 1.15 },
  { nombre: 'Electro', bombo: 42, barrido: 70, cola: 0.42, cuerpo: 175, ruido: 0.45, parche: 0.60, redoble: 0.12, hihat: 0.030, abierto: 0.22, crash: 0.45, brillo: 0.9, tom: 0.75 },
  { nombre: 'Soft', bombo: 52, barrido: 60, cola: 0.12, cuerpo: 160, ruido: 0.35, parche: 0.25, redoble: 0.13, hihat: 0.030, abierto: 0.16, crash: 0.60, brillo: 0.5, tom: 0.95 },
];
export const NKITS = KITS.length;

// ---- styles: genre and variation, derived from each rhythm's name, as in bateria.h ----
export const GENEROS = ['Rock', 'Pop', 'Blues', 'Metal', 'Funk & R&B', 'Reggae', 'Punk', 'Latin', 'Country', 'Jazz', 'Dance', '3/4', 'Basics'];
export const NGENEROS = GENEROS.length;
const PROPIOS = new Map([
  ['Bossa', 'Latin'], ['Samba', 'Latin'], ['Dembow', 'Latin'], ['Cha-cha', 'Latin'], ['Songo', 'Latin'],
  ['Swing', 'Jazz'], ['Ballad', 'Jazz'], ['Bop', 'Jazz'], ['Brushes', 'Jazz'], ['Second line', 'Jazz'],
  ['Train', 'Country'], ['Two-step', 'Country'], ['Half time', 'Country'], ['Honky tonk', 'Country'],
  ['Four floor', 'Dance'], ['House', 'Dance'], ['Disco', 'Dance'], ['Breakbeat', 'Dance'], ['Trap', 'Dance'],
  ['Sixteenths', 'Funk & R&B'], ['Syncopated', 'Funk & R&B'], ['Half funk', 'Funk & R&B'], ['Slow jam', 'Funk & R&B'],
]);
export function generoDe(estilo) {
  const n = RITMOS[Math.max(0, Math.min(NRITMOS - 1, Math.trunc(Number(estilo) || 0)))].nombre;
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
  for (let i = 0; i < NRITMOS; i++) if (generoDe(i) === g) out.push(i);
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

// ---- metronome constants ----
export const PASOS_NEGRA = 24, SEIS_OCHO = 8;
export const SUBDIVISIONES = ['Off', '8ths', 'Triplets', '16ths'];
export const NSUBDIVISIONES = SUBDIVISIONES.length;
export const GRUPOS = ['Kick', 'Snare', 'Toms', 'Cymbals'];
export const NGRUPOS = GRUPOS.length;
export const RELLENOS = ['SSTTSLLL', 'SSSSSSSS', 'TTTTLLLL', 'S..S..S.', 'S.SST.LL', '..P.P.PP', 'K.SK.STL', 'STSTLLCC'];
export const NRELLENOS = RELLENOS.length;
export const ELEGIR_RELLENO = NRELLENOS + 2;
export const GROOVES = ['Original', '8ths', '16ths', 'Quarters', 'Loose'];
export const NGROOVES = GROOVES.length;
export const CLICS = ['Wood block', 'Beep', 'Cowbell', 'Hi-hat', 'Sticks'];
export const NCLICS = CLICS.length;

export const PIEZAS = { BOMBO: 0, REDOBLANTE: 1, HIHAT: 2, ABIERTO: 3, PALMAS: 4, CRASH: 5, TOM_BAJO: 6, TOM_ALTO: 7, ARO: 8, PITIDO: 9, CENCERRO: 10, PALITOS: 11 };
export const PIEZAS_BATERIA = 9, SONIDOS = 12;
export const ORDEN = { TOCAR: 0, PARAR: 1, RELLENO: 2, PARTE: 3, FINAL: 4, INTRO: 5, ACENTO: 6 };
export const ESTADO = { CALLADA: 0, CUENTA: 1, TOCANDO: 2, TERMINANDO: 3 };
const ORDEN_NOMBRE = Object.fromEntries(Object.entries(ORDEN).map(([k, v]) => [k, v]));
const GRUPO_DE = [0, 1, 3, 3, 1, 3, 2, 2, 1, 1, 1, 1];
const PAN = [0, -0.05, 0.3, 0.3, -0.15, -0.35, 0.35, -0.25, 0.2, 0, 0, 0];
const CLIC_PIEZA = [PIEZAS.ARO, PIEZAS.PITIDO, PIEZAS.CENCERRO, PIEZAS.HIHAT, PIEZAS.PALITOS];
const COLA = 16, VOCES = 24;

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

const newVoice = () => ({ pieza: -1, n: 0, fase: 0, previo: 0, fuerza: 1, espera: 0, afina: 1 });
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const clampInt = (v, lo, hi) => clamp(Math.trunc(Number(v) || 0), lo, hi);
const saturar = (x, d) => {
  const g = 1 + 9 * d, y = x * g;
  return y / (1 + Math.abs(y)) * (1 + 0.5 * g) / g;
};

export class DrumsEngine {
  constructor(rate = 48000) {
    this.rate = Number(rate) > 0 ? Number(rate) : 48000;
    this.setDefaults();
    this._initAudio();
  }
  setDefaults() {
    this.estilo = 1; this.bpm = 110; this.volumen = 0.7; this.kit = 0;
    this.intensidad = 50; this.sonidoClic = 0;
    this.nivel = [100, 100, 100, 100];
    this.queRelleno = 2; this.groove = 0; this.cantidad = 50;
    this.drive = 0; this.reverb = 0; this.humano = 0;
    this.clic = false; this.golpes = 4; this.subdivision = 1; this.cuentaPrevia = false; this.volClic = 0.7;
  }
  _initAudio() {
    this.estado = ESTADO.CALLADA; this.parte = 0; this.pulso = 0; this.avance = 0; this.relleno = false;
    this._queue = [];
    this._ruido = 22222;
    this._crash = false; this._terminar = false; this._llenando = false;
    this._relleno = 0; this._ronda = 0;
    this._voces = Array.from({ length: VOCES }, newVoice);
    this._vivas = 0; this._paso = 0; this._falta = 0;
    this._c1 = new Linea(1687); this._c2 = new Linea(1759); this._c3 = new Linea(1601); this._c4 = new Linea(1471);
    this._izq = new Linea(601); this._der = new Linea(487);
    this._resto = 0;
  }
  /** Clear sound, voices, reverb, orders and transport; the settings stay. */
  reset() {
    this._initAudio();
  }
  /** Set any subset of settings, clamped like the pedal's settings loader. */
  setSettings(partial = {}) {
    const o = partial && typeof partial === 'object' ? partial : {};
    if (o.estilo !== undefined) this.estilo = clampInt(o.estilo, 0, NRITMOS - 1);
    if (o.bpm !== undefined) this.bpm = clampInt(o.bpm, 30, 300);
    if (o.volumen !== undefined) this.volumen = clamp(Number(o.volumen), 0, 1);
    if (o.volClic !== undefined) this.volClic = clamp(Number(o.volClic), 0, 1);
    if (o.kit !== undefined) this.kit = clampInt(o.kit, 0, NKITS - 1);
    if (o.intensidad !== undefined) this.intensidad = clampInt(o.intensidad, 0, 100);
    if (o.sonidoClic !== undefined) this.sonidoClic = clampInt(o.sonidoClic, 0, NCLICS - 1);
    if (Array.isArray(o.nivel)) this.nivel = Array.from({ length: NGRUPOS }, (_, g) => clampInt(o.nivel[g] ?? this.nivel[g], 0, 150));
    if (o.queRelleno !== undefined) this.queRelleno = clampInt(o.queRelleno, 0, ELEGIR_RELLENO - 1);
    if (o.groove !== undefined) this.groove = clampInt(o.groove, 0, NGROOVES - 1);
    if (o.cantidad !== undefined) this.cantidad = clampInt(o.cantidad, 0, 100);
    if (o.drive !== undefined) this.drive = clampInt(o.drive, 0, 100);
    if (o.reverb !== undefined) this.reverb = clampInt(o.reverb, 0, 100);
    if (o.humano !== undefined) this.humano = clampInt(o.humano, 0, 100);
    if (o.clic !== undefined) this.clic = !!o.clic;
    if (o.golpes !== undefined) this.golpes = clampInt(o.golpes, 2, SEIS_OCHO);
    if (o.subdivision !== undefined) this.subdivision = clampInt(o.subdivision, 1, NSUBDIVISIONES);
    if (o.cuentaPrevia !== undefined) this.cuentaPrevia = !!o.cuentaPrevia;
    return this.settings();
  }
  settings() {
    return {
      estilo: this.estilo, bpm: this.bpm, volumen: this.volumen, kit: this.kit, intensidad: this.intensidad,
      sonidoClic: this.sonidoClic, nivel: this.nivel.slice(), queRelleno: this.queRelleno, groove: this.groove,
      cantidad: this.cantidad, drive: this.drive, reverb: this.reverb, humano: this.humano,
      clic: this.clic, golpes: this.golpes, subdivision: this.subdivision, cuentaPrevia: this.cuentaPrevia, volClic: this.volClic,
    };
  }
  /** Load a preset (as the pedal's "preset" command does). */
  applyPreset(p) {
    if (!p) return this.settings();
    return this.setSettings({
      estilo: p.estilo, bpm: p.bpm, volumen: (p.volumen ?? 70) / 100, kit: p.kit, intensidad: p.intensidad,
      queRelleno: p.relleno, nivel: p.nivel, groove: p.groove, cantidad: p.cantidad,
      drive: p.drive, reverb: p.reverb, humano: p.humano,
    });
  }
  /** Push an order (number in ORDEN or its name) to the audio thread's short queue. */
  order(o) {
    const n = typeof o === 'string' ? ORDEN_NOMBRE[o.toUpperCase()] : o;
    if (n === undefined || !Number.isFinite(n)) return false;
    if (this._queue.length < COLA) this._queue.push(n);
    return true;
  }
  /** For tests and the worklet: one line for the page. */
  snapshot() {
    return {
      estado: this.estado, parte: this.parte, pulso: this.pulso, avance: this.avance, relleno: this.relleno,
      compas: this.compas(), hastaCompas: this.hastaCompas(),
    };
  }
  pasos() {
    if (!this.clic) return this.ritmo().pasosCompas;
    const g = this.golpes;
    return g === SEIS_OCHO ? 3 * PASOS_NEGRA : clamp(g, 2, 7) * PASOS_NEGRA;
  }
  compas() {
    if (this.estado !== ESTADO.TOCANDO) return 0;
    return Math.trunc(this.largoPasos(this.pasos()));
  }
  hastaCompas() {
    if (this.estado !== ESTADO.TOCANDO) return 0;
    const por = this.pasos(), quedan = (por - this._paso % por) % por;
    return Math.max(0, this._falta) + Math.trunc(this.largoPasos(quedan)) - (this.clic ? 0 : this.atraso(this._paso % por, por));
  }
  /** Add the drums/click to l and r (like the pedal's Bateria::process mixing into the output). */
  process(l, r, n) {
    while (this._queue.length) this._hacer(this._queue.shift());
    const sucio = this.clic ? 0 : clamp(this.drive, 0, 100) * 0.01;
    const sala = this.clic ? 0 : clamp(this.reverb, 0, 100) * 0.01;
    if (!sala && this._resto) this._vaciarSala();
    if (this.estado === ESTADO.CALLADA && !this._vivas && !this._resto) return;
    const vol = this.clic ? this.volClic : this.volumen;
    const grupo = new Array(NGRUPOS);
    for (let g = 0; g < NGRUPOS; g++) grupo[g] = this.clic ? 1 : clamp(this.nivel[g], 0, 150) * 0.01;
    for (let i = 0; i < n; i++) {
      if (this.estado !== ESTADO.CALLADA && --this._falta <= 0) this._paso_();
      let x = 0, y = 0;
      if (this._vivas) {
        for (const v of this._voces) {
          if (v.pieza < 0) continue;
          let s = this._sonido(v);
          if (v.pieza < 0) { this._vivas--; continue; }
          s *= grupo[GRUPO_DE[v.pieza]];
          x += s * (1 - Math.max(0, PAN[v.pieza]));
          y += s * (1 + Math.min(0, PAN[v.pieza]));
        }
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
      l[i] += x * vol * 0.6;
      r[i] += y * vol * 0.6;
    }
  }
  _golpe(pieza, fuerza = 1) {
    let libre = this._voces[0];
    for (const v of this._voces) {
      if (v.pieza < 0) { libre = v; break; }
      if (v.n > libre.n) libre = v;
    }
    if (libre.pieza < 0) this._vivas++;
    libre.pieza = pieza; libre.n = 0; libre.fase = 0; libre.previo = 0; libre.fuerza = fuerza; libre.espera = 0; libre.afina = 1;
    const h = this.clic ? 0 : clamp(this.humano, 0, 100) * 0.01;
    if (!h) return;
    const uno = !(this._paso % Math.max(1, this.pasos()));
    libre.fuerza *= 1 + h * 0.3 * this._azar();
    if (pieza === PIEZAS.HIHAT && this._paso % 4) libre.fuerza *= 1 - h * (this._paso % 2 ? 0.45 : 0.25);
    libre.espera = Math.trunc(this.rate * h * (uno ? 0.002 : 0.018) * (this._azar() + 1) / 2);
    libre.afina = 1 + h * 0.025 * this._azar();
  }
  _vaciarSala() {
    this._c1.clear(); this._c2.clear(); this._c3.clear(); this._c4.clear(); this._izq.clear(); this._der.clear();
    this._resto = 0;
  }
  _azar() {
    this._ruido = (Math.imul(this._ruido, 1103515245) + 12345) >>> 0;
    return ((((this._ruido >>> 1) & 0x7fffffff) / 0x3fffffff)) - 1;
  }
  _sonido(v) {
    if (v.espera > 0) { v.espera--; return 0; }
    const t = v.n++ / this.rate;
    const self = this;
    const tono = f => {
      v.fase += 2 * Math.PI * f * v.afina / self.rate;
      if (v.fase > 2 * Math.PI) v.fase -= 2 * Math.PI;
      return Math.sin(v.fase);
    };
    const siseo = () => { const x = self._azar(), y = x - v.previo; v.previo = x; return y; };
    const k = KITS[clampInt(this.kit, 0, NKITS - 1)];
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
        const f = v.fuerza > 1 ? 1.19 : 1;
        const a = tono(540 * f);
        s = Math.tanh(3 * (a + Math.sin(v.fase * 1.48))) * 0.3 * Math.exp(-t / 0.05);
        break;
      }
      case PIEZAS.PALITOS: s = (siseo() * 0.3 + tono(v.fuerza > 1 ? 3400 : 2600) * 0.45) * Math.exp(-t / 0.006); break;
      default: s = (tono(1600) * 0.4 + this._azar() * 0.3) * Math.exp(-t / 0.008); break;
    }
    return s * v.fuerza;
  }
  largoPasos(n) {
    const semi = Math.trunc(this.rate * 60 / clamp(this.bpm, 30, 300) / 4);
    return this.clic ? Math.trunc(n * semi * 4 / PASOS_NEGRA) : n * semi;
  }
  atraso(i, porCompas) {
    if (i <= 0 || i >= porCompas) return 0;
    const semi = this.largoPasos(1), cuanto = clamp(this.cantidad, 0, 100) * 0.01;
    switch (this.groove) {
      case 1: return i % 4 === 2 ? Math.trunc(semi * cuanto * 2 / 3) : 0;
      case 2: return i % 2 ? Math.trunc(semi * cuanto / 3) : 0;
      case 3: return i % 8 === 4 ? Math.trunc(semi * cuanto * 4 / 3) : 0;
      case 4: return Math.trunc(semi * cuanto * 0.25 * (((((Math.imul(i, 2654435761) >>> 0) >>> 13) & 15) / 7.5) - 1));
      default: return i % 4 === 2 ? Math.trunc(semi * (this.ritmo().swing - 0.5) * 4) : 0;
    }
  }
  ritmo() { return RITMOS[clampInt(this.estilo, 0, NRITMOS - 1)]; }
  _empezar(nuevo) {
    this.estado = nuevo;
    this._paso = 0;
    this._falta = 0;
    this._terminar = false;
    this.relleno = false;
    this._llenando = false;
  }
  _paso_() {
    const r = this.ritmo();
    const porCompas = this.pasos(), enCompas = this._paso % porCompas;
    const largo = this.rate * 60 / clamp(this.bpm, 30, 300) / 4;
    this.avance = Math.trunc((enCompas + 1) * 100 / porCompas);
    if (!this.clic) {
      this._falta = Math.trunc(this.largoPasos(1)) + this.atraso(enCompas + 1, porCompas) - this.atraso(enCompas, porCompas);
      this.pulso = Math.trunc(enCompas / 4);
    }
    if (this.clic) {
      const suena = CLIC_PIEZA[clampInt(this.sonidoClic, 0, NCLICS - 1)];
      const seis = this.golpes === SEIS_OCHO;
      const porPulso = seis ? PASOS_NEGRA / 2 : PASOS_NEGRA;
      const sub = clampInt(this.subdivision, 1, NSUBDIVISIONES);
      this._falta = Math.trunc(this.largoPasos(enCompas + 1) - this.largoPasos(enCompas));
      this.pulso = Math.trunc(enCompas / porPulso);
      const contando = this.estado === ESTADO.CUENTA;
      if (enCompas % porPulso === 0) {
        const fuerza = !enCompas ? 1.6 : (seis && enCompas === porCompas / 2 ? 1.0 : seis ? 0.6 : 0.8);
        this._golpe(contando ? PIEZAS.PALITOS : suena, fuerza);
      } else if (!contando && sub > 1 && enCompas % (porPulso / sub) === 0) this._golpe(suena, 0.35);
      if (!contando) this.estado = ESTADO.TOCANDO;
      this.relleno = false;
      this._terminar = false;
      if (++this._paso >= porCompas && contando) {
        this._empezar(ESTADO.TOCANDO);
        this._falta = Math.trunc(this.largoPasos(porCompas) - this.largoPasos(porCompas - 1));
      }
      return;
    }
    if (this.estado === ESTADO.CUENTA) {
      if (enCompas % 4 === 0) this._golpe(PIEZAS.ARO, enCompas ? 0.8 : 1.2);
      if (++this._paso >= porCompas) {
        this._empezar(ESTADO.TOCANDO);
        this._crash = true;
        this._falta = Math.trunc(largo);
      }
      return;
    }
    if (this.estado === ESTADO.TERMINANDO && enCompas === 0 && this._paso) {
      this._golpe(PIEZAS.BOMBO);
      this._golpe(PIEZAS.CRASH);
      this.estado = ESTADO.CALLADA;
      return;
    }
    const llena = this.relleno && enCompas >= porCompas - 8;
    const ganas = clampInt(this.intensidad, 0, 100);
    const mano = 0.4 + 0.012 * ganas;
    if (llena) {
      const k = enCompas - (porCompas - 8);
      if (!this._llenando) {
        const como = clampInt(this.queRelleno, 0, ELEGIR_RELLENO - 1);
        if (como === 0) this._relleno = this._ronda++ % NRELLENOS;
        else if (como === 1) { this._azar(); this._relleno = (this._ruido >> 16) % NRELLENOS; }
        else this._relleno = como - 2;
        this._llenando = true;
      }
      const c = RELLENOS[this._relleno][k] || '.';
      const que = c === 'S' ? PIEZAS.REDOBLANTE : c === 'T' ? PIEZAS.TOM_ALTO : c === 'L' ? PIEZAS.TOM_BAJO : c === 'K' ? PIEZAS.BOMBO : c === 'P' ? PIEZAS.PALMAS : c === 'C' ? PIEZAS.CRASH : -1;
      if (que >= 0) this._golpe(que, (0.6 + 0.06 * k) * mano);
      if (enCompas % 4 === 0 && que !== PIEZAS.BOMBO) this._golpe(PIEZAS.BOMBO, mano);
    } else {
      const j = this._paso % (porCompas * r.compases);
      for (let p = 0; p < PIEZAS_BATERIA; p++) {
        const fila = r.filas[p];
        if (!fila || fila.length <= j || fila[j] !== 'x') continue;
        let pieza = p === PIEZAS.HIHAT && this.parte && enCompas % 4 === 0 ? PIEZAS.ABIERTO : p;
        if (ganas < 25) {
          if (pieza === PIEZAS.REDOBLANTE) pieza = PIEZAS.ARO;
          if (pieza === PIEZAS.ABIERTO) pieza = PIEZAS.HIHAT;
          if (pieza === PIEZAS.HIHAT && enCompas % 2) continue;
        } else if (ganas > 75 && pieza === PIEZAS.HIHAT && enCompas % 4 === 2) pieza = PIEZAS.ABIERTO;
        this._golpe(pieza, mano);
      }
      const filaRed = r.filas[PIEZAS.REDOBLANTE] || '';
      const libre = filaRed.length <= j || filaRed[j] !== 'x';
      if (ganas > 65 && libre && enCompas % 8 === 7) this._golpe(PIEZAS.REDOBLANTE, 0.25);
      if (ganas > 85 && enCompas === 0 && this._paso % (porCompas * 2) === 0) this._golpe(PIEZAS.CRASH, 0.7);
    }
    if (this._crash && enCompas === 0) {
      if (ganas >= 25) this._golpe(PIEZAS.CRASH, 0.9 * mano);
      this._crash = false;
    }
    if (++this._paso % porCompas === 0) {
      if (this.relleno) { this.relleno = false; this._llenando = false; this._crash = true; }
      if (this._terminar) { this._terminar = false; this.estado = ESTADO.TERMINANDO; this._paso = porCompas; }
    }
  }
  _hacer(o) {
    const st = this.estado;
    switch (o) {
      case ORDEN.TOCAR:
        if (st === ESTADO.CALLADA) { this._empezar(this.clic && this.cuentaPrevia ? ESTADO.CUENTA : ESTADO.TOCANDO); this._crash = false; }
        break;
      case ORDEN.PARAR:
        this.estado = ESTADO.CALLADA; this.relleno = false; this._llenando = false; this._terminar = false;
        break;
      case ORDEN.INTRO:
        if (st === ESTADO.CALLADA) this._empezar(ESTADO.CUENTA);
        break;
      case ORDEN.RELLENO:
        if (st === ESTADO.TOCANDO) this.relleno = true;
        break;
      case ORDEN.PARTE:
        this.parte = this.parte ? 0 : 1;
        if (st === ESTADO.TOCANDO) this.relleno = true;
        break;
      case ORDEN.FINAL:
        if (st === ESTADO.TOCANDO) { this.relleno = true; this._terminar = true; }
        else if (st === ESTADO.CUENTA) this.estado = ESTADO.CALLADA;
        break;
      case ORDEN.ACENTO:
        this._golpe(PIEZAS.BOMBO);
        this._golpe(PIEZAS.CRASH);
        break;
    }
  }
}

// The helper the page uses to translate a preset into the engine's settings shape (for saving/display).
export function presetSettings(p) {
  return {
    estilo: p.estilo, bpm: p.bpm, volumen: (p.volumen ?? 70) / 100, kit: p.kit, intensidad: p.intensidad,
    queRelleno: p.relleno, nivel: (p.nivel || [100, 100, 100, 100]).slice(), groove: p.groove,
    cantidad: p.cantidad, drive: p.drive, reverb: p.reverb, humano: p.humano,
  };
}
