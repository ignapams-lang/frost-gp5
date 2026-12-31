// Drums page: a live drum machine and a metronome, a port of the MX5 project's Bateria engine
// (drums_engine.js) running in an AudioWorklet (drums_worklet.js), with its 109 written rhythms in 13 styles that
// vary in eight-bar phrases, 28 played by drummers, five synthesized kits, six made of samples (drumkits/, read when chosen) and
// yours (drums_mine.js),
// fills, groove, intensity, humanize, drive, reverb, group mix and 20 presets. The metronome mode plays a click with its own sounds, subdivisions, beats per bar (2-7 or 6/8) and
// count-in. Your own WAV/MP3 loops live in the same IndexedDB loop library as before (mtloops keys,
// beside the looper's session): drop or pick one, pick its tempo, and play it in time with the drum
// machine or click. The tempo itself is the app-wide one (web/tempo.js).
import {
  clampLoopBpm, clampVolume, guessLoopBpm, effectiveLoopTiming, supportsSinkId, LOOP_MODE_FOLLOW_BPM, LOOP_MODE_FOLLOW_LOOP,
} from './metronome.js?v=1.21.25';
import { clockEvent } from './midi_clock.js?v=1.21.25';
import { tempo as globalTempo, clampTempoBpm } from './tempo.js?v=1.21.25';
import {
  KITS, RITMOS, NRITMOS, GENEROS, variaciones, generoDe, kitDeGenero, SUBDIVISIONES, GRUPOS, RELLENOS, RELLENO_AUTO, ACENTOS, GROOVES, CLICS, BAJADA,
  PRESETS, NPRESETS, ESTADO, DrumsEngine, presetSettings, leerKit, ponerPropio, PRIMER_PROPIO, NPROPIOS, PRIMER_KIT_PROPIO, NKITS_PROPIOS,
} from './drums_engine.js?v=1.21.25';

import { golpeMidi } from './drums_files.js?v=1.21.25';
import { openMyDrums } from './drums_mine.js?v=1.21.25';

const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text != null) e.textContent = text; return e; };
const SETTINGS_KEY = 'frost.metronome';
const USER_PRESETS_KEY = 'frost.drums.presets';
const RHYTHMS_KEY = 'frost.drums.rhythms';
const GP5 = /GP-5|Open FW|OpenGP5/i;
// Drum loops in IndexedDB: the looper's own database and store (looper_view.js), our keys beside its session.
const DB = 'frost', STORE = 'looper', LOOP_INDEX_KEY = 'mtloops:index';
const loopKey = id => 'mtloop:' + id;
const kitKey = k => 'mtkit:' + k;              // the user's kits, in the same store
function idb() { return new Promise((ok, no) => { const r = indexedDB.open(DB, 1); r.onupgradeneeded = () => r.result.createObjectStore(STORE); r.onsuccess = () => ok(r.result); r.onerror = () => no(r.error); }); }
async function idbPut(key, value) { const db = await idb(); return new Promise((ok, no) => { const tx = db.transaction(STORE, 'readwrite'); tx.objectStore(STORE).put(value, key); tx.oncomplete = () => ok(); tx.onerror = () => no(tx.error); }); }
async function idbGet(key) { const db = await idb(); return new Promise((ok, no) => { const r = db.transaction(STORE).objectStore(STORE).get(key); r.onsuccess = () => ok(r.result); r.onerror = () => no(r.error); }); }
async function idbKeys() { const db = await idb(); return new Promise((ok, no) => { const r = db.transaction(STORE).objectStore(STORE).getAllKeys(); r.onsuccess = () => ok(r.result); r.onerror = () => no(r.error); }); }
async function idbDel(key) { const db = await idb(); return new Promise((ok, no) => { const tx = db.transaction(STORE, 'readwrite'); tx.objectStore(STORE).delete(key); tx.oncomplete = () => ok(); tx.onerror = () => no(tx.error); }); }
const AUDIO_FILE = /\.(wav|mp3|ogg|m4a|flac)$/i;
const LOOKAHEAD_LOOP = 0.3;
const STOP_MODES = { now: 'Now', bar: 'End of bar', fade: 'Fade out' };

function loadUserPresets() {
  try {
    const list = JSON.parse(localStorage.getItem(USER_PRESETS_KEY) || '[]');
    return Array.isArray(list) ? list.filter(p => p && typeof p === 'object' && typeof p.nombre === 'string') : [];
  } catch { return []; }
}

// The audio side of the page: owns the AudioContext and the frost-drums AudioWorkletNode (or, when the
// browser has no AudioWorklet, a ScriptProcessor driving the same DrumsEngine in the page), settings and
// orders to it, the output device, and the engine's gain (so a loop can play without the drum machine).
class DrumsTransport {
  constructor(view) {
    this.view = view;
    this.ctx = null; this.node = null; this.gain = null;
    this.engine = null; this.usingWorklet = false;
    this.running = false; this.sinkId = '';
    this.state = null;
    this.clockOn = false; this._offset = null;
    this.kit = null; this.kitName = ''; this._kitWanted = ''; this.kitIndex = 0;
  }
  async ensureContext() {
    if (this.ctx) return this.ctx;
    const Ctor = globalThis.AudioContext || globalThis.webkitAudioContext;
    if (!Ctor) throw new Error('Audio is not available in this browser.');
    this.ctx = new Ctor({ latencyHint: 'interactive' });
    return this.ctx;
  }
  async ensureNode() {
    const ctx = await this.ensureContext();
    if (this.node) return this.node;
    if (ctx.audioWorklet && typeof globalThis.AudioWorkletNode === 'function') {
      try {
        await ctx.audioWorklet.addModule(new URL('./drums_worklet.js?v=1.21.25', import.meta.url).href);
        const node = new AudioWorkletNode(ctx, 'frost-drums', { numberOfInputs: 0, numberOfOutputs: 1, outputChannelCount: [2] });
        node.port.onmessage = ev => {
          const st = ev.data && ev.data.state;
          if (st) { this.state = st; this.view._onEngineState(st); }
        };
        this.gain = ctx.createGain();
        this.gain.gain.value = this.view.clickOn ? 1 : 0;
        node.connect(this.gain);
        this.gain.connect(ctx.destination);
        this.node = node; this.usingWorklet = true;
        this.view.ownRhythms.forEach((rhythm, place) => { if (rhythm) node.port.postMessage({ cmd: 'style', place, rhythm }); });
        node.port.postMessage({ cmd: 'settings', settings: this.view.settings });
        if (this.kit) this._sendKit();
        this.setClock(this.clockOn);
        return node;
      } catch (err) {
        // The browser has AudioWorklet but could not load the module (old Safari, blocked file): fall back below.
        if (this.node) { try { this.node.disconnect(); } catch { /* gone */ } this.node = null; }
        if (this.gain) { try { this.gain.disconnect(); } catch { /* gone */ } this.gain = null; }
      }
    }
    if (typeof ctx.createScriptProcessor !== 'function') throw new Error('This browser cannot run the drum machine.');
    const engine = new DrumsEngine(ctx.sampleRate || 48000);
    engine.setSettings(this.view.settings);
    const node = ctx.createScriptProcessor(1024, 0, 2);
    node.onaudioprocess = ev => {
      const buf = ev.outputBuffer;
      const l = buf.getChannelData(0), r = buf.numberOfChannels > 1 ? buf.getChannelData(1) : l;
      l.fill(0); if (r !== l) r.fill(0);
      engine.process(l, r, l.length);
    };
    this.gain = ctx.createGain();
    this.gain.gain.value = this.view.clickOn ? 1 : 0;
    node.connect(this.gain);
    this.gain.connect(ctx.destination);
    this.engine = engine; this.node = node; this.usingWorklet = false;
    if (this.kit) this._sendKit();
    this.state = engine.snapshot();
    return node;
  }
  async setSinkId(id) {
    this.sinkId = id || '';
    if (!this.ctx) return true;
    if (!supportsSinkId(this.ctx)) return false;
    try { await this.ctx.setSinkId(this.sinkId); return true; } catch { return false; }
  }
  setEngineGain(on) {
    if (!this.gain) return;
    try { this.gain.gain.value = on ? 1 : 0; } catch { /* a closed context */ }
  }
  setClock(on) {
    this.clockOn = on; this._offset = null;
    if (this.usingWorklet) this.node.port.postMessage({ cmd: 'clock', on });
  }
  /** A clock message at `ms` (performance time), as the audio frame heard at that moment, so the drums sound with the other device. */
  tick(e, ms, source) {
    const ctx = this.ctx;
    if (!this.clockOn || !this.usingWorklet || ctx?.state !== 'running') return;
    const o = ctx.getOutputTimestamp?.(), now = performance.now();
    const at = o && o.performanceTime > 0 && now - o.performanceTime < 1000 ? o.contextTime - o.performanceTime / 1000
      : ctx.currentTime - (ctx.outputLatency || ctx.baseLatency || 0) - now / 1000;
    if (this._offset === null || Math.abs(at - this._offset) > 0.03) this._offset = at; else this._offset += 0.02 * (at - this._offset);
    this.node.port.postMessage({ cmd: 'tick', type: e.type, data: e.data, source, frame: (this._offset + ms / 1000) * ctx.sampleRate });
  }
  _sendKit() {
    if (!this.node) return;
    if (this.usingWorklet) this.node.port.postMessage({ cmd: 'kit', kit: this.kit, index: this.kitIndex }, [this.kit.audio.buffer]);     // moved, not copied
    else this.engine?.setMuestras(this.kit, this.kitIndex);
    this.kit = null;
  }
  /** One of the user's rhythms changed (null: removed). */
  setRhythm(place, rhythm) { if (this.usingWorklet) this.node.port.postMessage({ cmd: 'style', place, rhythm }); }
  /** A MIDI pad. */
  hit({ piece, velocity }) {
    if (!this.node || this.ctx.state !== 'running') return;
    if (this.usingWorklet) this.node.port.postMessage({ cmd: 'hit', piece, velocity }); else this.engine?.tocarPieza(piece, velocity);
  }
  /** Have the recorded kit `name`, number `index`, in the engine ('' for a synthesized one). Until it is read the kit before it keeps
   *  playing, and then it comes in with the next bar. False if another was asked for meanwhile. */
  async loadKit(name, index) {
    this._kitWanted = name;
    if (name === this.kitName) return true;
    let kit = null;
    if (name[0] === '@') {
      kit = await this._ownKit(Number(name.slice(1)));
      if (this._kitWanted !== name) return false;
    } else if (name) {
      const ctx = await this.ensureContext();
      const get = async (ext) => {
        const r = await fetch(new URL('./drumkits/' + name + ext, import.meta.url).href);
        if (!r.ok) throw new Error('the kit is not on this site (' + r.status + ')');
        return r;
      };
      const text = await (await get('.kit')).text();
      if (this._kitWanted !== name) return false;
      const buf = await ctx.decodeAudioData(await (await get('.flac')).arrayBuffer());
      if (this._kitWanted !== name) return false;
      const l = buf.getChannelData(0), r = buf.numberOfChannels > 1 ? buf.getChannelData(1) : l, audio = new Int16Array(l.length * 2);
      for (let i = 0; i < l.length; i++) {
        audio[2 * i] = Math.max(-32768, Math.min(32767, Math.round(l[i] * 32768)));
        audio[2 * i + 1] = Math.max(-32768, Math.min(32767, Math.round(r[i] * 32768)));
      }
      kit = leerKit(text, audio, buf.sampleRate);
      if (!kit) throw new Error('the kit file is damaged');
    }
    this.kit = kit; this.kitName = name; this.kitIndex = index;
    if (kit) this._sendKit();
    return true;
  }
  /** One of the user's kits, kept at 48 kHz: brought to the rate that plays. */
  async _ownKit(k) {
    const saved = await idbGet(kitKey(k)), ctx = await this.ensureContext();
    if (!saved) throw new Error('it is no longer in this browser');
    let audio = saved.audio;
    if (ctx.sampleRate !== 48000) {
      const n = audio.length / 2, buf = new AudioBuffer({ numberOfChannels: 2, length: n, sampleRate: 48000 });
      for (const c of [0, 1]) { const to = buf.getChannelData(c); for (let i = 0; i < n; i++) to[i] = audio[2 * i + c] / 32768; }
      const off = new OfflineAudioContext(2, Math.ceil(n * ctx.sampleRate / 48000), ctx.sampleRate), src = off.createBufferSource();
      src.buffer = buf; src.connect(off.destination); src.start();
      const out = await off.startRendering(), l = out.getChannelData(0), r = out.getChannelData(1);
      audio = new Int16Array(l.length * 2);
      for (let i = 0; i < l.length; i++) { audio[2 * i] = Math.max(-32768, Math.min(32767, Math.round(l[i] * 32768))); audio[2 * i + 1] = Math.max(-32768, Math.min(32767, Math.round(r[i] * 32768))); }
    }
    const kit = leerKit(saved.texto, audio, ctx.sampleRate);
    if (!kit) throw new Error('the kit is damaged');
    return kit;
  }
  pushSettings() {
    if (!this.node) return;
    if (this.usingWorklet) this.node.port.postMessage({ cmd: 'settings', settings: this.view.settings });
    else if (this.engine) { this.engine.setSettings(this.view.settings); this.state = this.engine.snapshot(); }
  }
  order(o) {
    if (!this.node) return null;
    if (this.usingWorklet) { this.node.port.postMessage({ cmd: 'order', order: o }); return null; }
    if (this.engine) { this.engine.order(o); this.state = this.engine.snapshot(); return this.state; }
    return null;
  }
  async start(order) {
    order = order || 'TOCAR';
    await this.ensureNode();
    const ctx = this.ctx;
    if (this.sinkId && supportsSinkId(ctx)) { try { await ctx.setSinkId(this.sinkId); } catch { this.sinkId = ''; } }
    if ((ctx.state === 'suspended' || ctx.state === 'interrupted') && ctx.resume) { try { await ctx.resume(); } catch { /* starts on a gesture */ } }
    this.pushSettings();
    this.running = true;
    this.order(order);
  }
  stop() {
    if (this.node) this.order('PARAR');
    this.running = false;
  }
  /** Stop at the end of the bar or fading: the engine goes quiet by itself and the page follows its state. */
  stopSoon(mode) { this.order(mode === 'fade' ? 'PARAR_FADE' : 'PARAR_COMPAS'); }
  async preview() {
    await this.ensureNode();
    const ctx = this.ctx;
    if (this.sinkId && supportsSinkId(ctx)) { try { await ctx.setSinkId(this.sinkId); } catch { /* gone */ } }
    if (ctx && (ctx.state === 'suspended' || ctx.state === 'interrupted') && ctx.resume) { try { await ctx.resume(); } catch { /* silent */ } }
    this.pushSettings();
  }
  snapshot() {
    if (!this.usingWorklet && this.engine) return this.engine.snapshot();
    return this.state;
  }
}

export class MetronomeView {
  /** hooks: toast(text, kind), tempoStore (defaults to the app-wide tempo in web/tempo.js) */
  constructor(root, hooks = {}) {
    this.root = root; this.hooks = hooks;
    this.tempoStore = hooks.tempoStore || globalTempo;
    let saved = {};
    try { saved = JSON.parse(localStorage.getItem(SETTINGS_KEY) || '{}') || {}; } catch { saved = {}; }
    this.ownRhythms = new Array(NPROPIOS).fill(null);      // before the settings, which may name one
    this.ownKits = new Array(NKITS_PROPIOS).fill(false);
    try { JSON.parse(localStorage.getItem(RHYTHMS_KEY) || '[]').forEach((r, k) => { if (r && ponerPropio(k, r)) this.ownRhythms[k] = r; }); } catch { /* none */ }
    this._clamp = new DrumsEngine(48000);
    this.settings = this._normalizeSettings(Object.assign({}, saved, { bpm: this.tempoStore.bpm }));
    this.sinkId = typeof saved.sinkId === 'string' ? saved.sinkId : '';
    this.loopMode = saved.loopMode === LOOP_MODE_FOLLOW_BPM ? LOOP_MODE_FOLLOW_BPM : LOOP_MODE_FOLLOW_LOOP;
    this.loopVolume = saved.loopVolume === undefined ? 0.8 : clampVolume(saved.loopVolume);
    this.clickOn = saved.clickOn === undefined ? true : !!saved.clickOn;
    this.stopMode = Object.hasOwn(STOP_MODES, saved.stopMode) ? saved.stopMode : 'now';
    this.stopLooper = saved.stopLooper !== false;
    this.followClock = !!saved.followClock;
    this.midiPads = false;                 // asked for on each visit: it needs the audio on, which needs a click
    this._stopping = false;
    this.userPresets = loadUserPresets();
    this.selectedPreset = '';
    this.genreMemory = new Map();
    this.kitFollows = saved.kitFollows !== false;
    this.kitMemory = new Map();            // style -> the kit chosen by hand while it was playing
    this.loops = [];
    this.selectedLoopId = typeof saved.selectedLoopId === 'string' ? saved.selectedLoopId : null;
    this.loopBuffers = new Map();
    this.loopGain = null; this._loopSources = new Set(); this._loopNextAt = 0; this._loopTimer = null;
    this.transport = new DrumsTransport(this);
    this.transport.sinkId = this.sinkId;
    this.scheduler = this.transport;       // app.js checks .running to know audio is playing
    this.engineState = null;
    this._engineStateAt = 0;
    this._wasPlaying = false;
    this._settingTempo = false;
    this.raf = null;
    this._dotsBeats = 0;
    this.build();
    this.renderPresets();
    this.renderDots(true);
    this.showSettings();
    this.renderStart();
    this.renderLoops();
    this.refreshDevices();
    this.loadLoops();
    idbKeys().then(keys => { this.ownKits = this.ownKits.map((_, k) => keys.includes(kitKey(k))); this._listKits(); this.showSettings(); }).catch(() => {});
    // One global tempo: a change made on the Editor or the Looper lands here (and ours goes out in apply/tap).
    this.tempoStore.subscribe(bpm => this._onGlobalTempo(bpm));
    this.tempoStore.subscribeSend(on => { const c = this.q('sendpedal'); if (c) c.checked = on; });
    try { navigator.mediaDevices?.addEventListener?.('devicechange', () => this.refreshDevices()); } catch { /* unsupported */ }
  }
  q(role) { return this.root.querySelector('[data-role="' + role + '"]'); }
  /** Whether the browser lets the page choose the output device (Chrome's AudioContext.setSinkId). */
  get sinkSupported() {
    return supportsSinkId(globalThis.AudioContext?.prototype) || supportsSinkId(globalThis.webkitAudioContext?.prototype);
  }
  build() {
    this.root.innerHTML = [
      '<div class="mtstage panel pad">',
        '<div class="mttop">',
          '<div class="mtbpm"><output class="mtbpmbig" data-role="bpmbig">100</output><span>BPM</span></div>',
          '<div class="mtbeats" data-role="dots" aria-hidden="true"></div>',
        '</div>',
        '<div class="lptemporow mtbpmrow">',
          '<label><span class="ctllabel">BPM</span><input type="number" min="30" max="300" step="1" data-role="bpm"></label>',
          '<label class="mtbpmrange"><span class="ctllabel">Tempo</span><input type="range" min="30" max="300" step="1" data-role="bpmrange"></label>',
        '</div>',
        '<div class="mtbeatlabel" data-role="beatlabel" role="status">Ready</div>',
        '<div class="mtactions">',
          '<button class="btn primary" type="button" data-role="start">Start</button>',
          '<button class="btn ghost mttap" type="button" data-role="tap" title="Tap the tempo: the average of the last taps sets the BPM">TAP</button>',
          '<button class="btn ghost small" type="button" data-role="intro" title="Count in for one bar, then play">Intro</button>',
          '<button class="btn ghost small" type="button" data-role="fill" title="Play a half-bar fill at the end of this bar">Fill</button>',
          '<button class="btn ghost small" type="button" data-role="part" aria-pressed="false" title="Switch verse A and chorus B at the next fill">Part A</button>',
          '<button class="btn ghost small" type="button" data-role="bridge" aria-pressed="false" title="After a fill, half time over the same rhythm; press again to come back">Bridge</button>',
          '<button class="btn ghost small" type="button" data-role="accent" title="Play the accent chosen under Drum machine">Accent</button>',
          '<button class="btn ghost small" type="button" data-role="final" title="Fill and finish with a last hit">Ending</button>',
        '</div>',
        '<div class="mtstoprow"><label class="mtstop"><span class="ctllabel">Stop</span><select data-role="stopmode"></select></label>',
        '<label class="lpcheck mtcheck"><input type="checkbox" data-role="stoplooper"> Stop the Looper too</label></div>',
        '<div class="mtnow"><span class="mtnowstyle" data-role="nowstyle"></span><span class="mtnowmeta" data-role="nowmeta"></span></div>',
        '<div class="mtprogress" aria-hidden="true"><i data-role="progress"></i></div>',
        '<div class="mtmodes" role="group" aria-label="Drums or metronome">',
          '<label class="lpcheck mtcheck"><input type="radio" name="mtmode" value="drums" data-role="modedrums"> Drums</label>',
          '<label class="lpcheck mtcheck"><input type="radio" name="mtmode" value="click" data-role="modeclick"> Metronome</label>',
          '<label class="lpcheck mtcheck" title="Start counts one bar before the drums come in"><input type="checkbox" data-role="withintro"> Start with the intro</label>',
        '</div>',
        '<div class="mtpicker">',
          '<label><span class="ctllabel">Style</span><select data-role="style"></select></label>',
          '<label><span class="ctllabel">Variation</span><select data-role="variation"></select></label>',
        '</div>',
      '</div>',
      '<fieldset class="ctlpanel mtpresets mtpanel">',
        '<legend>Presets</legend>',
        '<div class="mtpresetrow"><label><span class="ctllabel">Preset</span><select data-role="preset"></select></label>',
          '<button class="btn ghost small" type="button" data-role="mydrums" title="Build a kit from your own sounds, or load a rhythm from a MIDI file">My drums</button></div>',
        '<div class="mtpresetrow">',
          '<label><span class="ctllabel">Save as</span><input type="text" maxlength="32" data-role="presetname" placeholder="Preset name" autocomplete="off"></label>',
          '<button class="btn primary small" type="button" data-role="presetsave">Save</button>',
          '<button class="btn ghost small" type="button" data-role="presetdelete">Delete</button>',
        '</div>',
        '<p class="ctlnote">Save keeps the drum style, tempo, kit, mix and effects in this browser (up to 20 presets).</p>',
      '</fieldset>',
      '<fieldset class="ctlpanel mtdrums mtpanel">',
        '<legend>Drum machine</legend>',
        '<div class="mtgrid2">',
          '<label class="mtfield"><span class="ctllabel">Kit</span><select data-role="kit"></select></label>',
          '<label class="mtfield"><span class="ctllabel">Fill</span><select data-role="fillmode"></select></label>',
          '<label class="mtfield"><span class="ctllabel">Auto fill</span><select data-role="autofill"></select></label>',
          '<label class="mtfield"><span class="ctllabel">Accent</span><select data-role="accentkind"></select></label>',
          '<label class="mtfield"><span class="ctllabel">Groove</span><select data-role="groove"></select></label>',
          '<div class="mtchecks"><label class="lpcheck mtcheck" title="Choosing a style brings the kit that suits it, or the one you last chose for it. The tempo stays"><input type="checkbox" data-role="kitfollows"> Kit follows the style</label><label class="lpcheck mtcheck"><input type="checkbox" data-role="accentbeat"> Accent on the beat</label></div>',
        '</div>',
        '<div class="mtfills" data-role="fillsin" role="group" aria-label="Fills in the rotation"><span class="ctllabel">Fills used</span></div>',
        '<label class="mtrow"><span class="ctllabel">Amount</span><input type="range" min="0" max="100" step="1" data-role="amount"><output data-role="amountv"></output></label>',
        '<label class="mtrow" title="How much each bar changes over an eight-bar phrase. 0 repeats the bar as written"><span class="ctllabel">Vary</span><input type="range" min="0" max="100" step="1" data-role="vary"><output data-role="varyv"></output></label>',
        '<label class="mtrow"><span class="ctllabel">Intensity</span><input type="range" min="0" max="100" step="1" data-role="intensity"><output data-role="intensityv"></output></label>',
        '<label class="mtrow"><span class="ctllabel">Humanize</span><input type="range" min="0" max="100" step="1" data-role="humano"><output data-role="humanov"></output></label>',
        '<label class="mtrow"><span class="ctllabel">Drive</span><input type="range" min="0" max="100" step="1" data-role="drive"><output data-role="drivev"></output></label>',
        '<label class="mtrow"><span class="ctllabel">Reverb</span><input type="range" min="0" max="100" step="1" data-role="reverb"><output data-role="reverbv"></output></label>',
        '<div class="mtmix">',
          '<div class="mtmixhead"><span class="ctllabel">Mix</span><span class="micro">0-150%</span></div>',
          '<label class="mtrow"><span class="ctllabel">Kick</span><input type="range" min="0" max="150" step="1" data-role="mix0"><output data-role="mix0v"></output></label>',
          '<label class="mtrow"><span class="ctllabel">Snare</span><input type="range" min="0" max="150" step="1" data-role="mix1"><output data-role="mix1v"></output></label>',
          '<label class="mtrow"><span class="ctllabel">Toms</span><input type="range" min="0" max="150" step="1" data-role="mix2"><output data-role="mix2v"></output></label>',
          '<label class="mtrow"><span class="ctllabel">Cymbals</span><input type="range" min="0" max="150" step="1" data-role="mix3"><output data-role="mix3v"></output></label>',
        '</div>',
        '<label class="mtrow"><span class="ctllabel">Volume</span><input type="range" min="0" max="1" step="0.05" data-role="volume"><output data-role="volumev"></output></label>',
        '<p class="ctlnote">Style and Variation pick from 137 rhythms in 13 styles; the ones that say played are real drummers, with their own fills. Intro counts in; Fill plays a half-bar fill; Part A/B switches verse and chorus; Bridge plays half time; Ending closes with a fill and a last hit. Vary changes the bar over eight-bar phrases. The Real kits are recordings: each is read (7-14 MB) when you choose it.</p>',
        '<p class="mtcredit micro" data-role="kitcredit" hidden></p>',
      '</fieldset>',
      '<fieldset class="ctlpanel mtclick mtpanel">',
        '<legend>Metronome</legend>',
        '<div class="mtgrid2">',
          '<label class="mtfield"><span class="ctllabel">Click sound</span><select data-role="clicksound"></select></label>',
          '<label class="mtfield"><span class="ctllabel">Subdivision</span><select data-role="subdivision"></select></label>',
          '<label class="mtfield"><span class="ctllabel">Beats per bar</span><select data-role="beats"></select></label>',
        '</div>',
        '<label class="lpcheck mtcheck"><input type="checkbox" data-role="countin"> Count-in before playing</label>',
        '<label class="mtrow"><span class="ctllabel">Click volume</span><input type="range" min="0" max="1" step="0.05" data-role="clickvolume"><output data-role="clickvolumev"></output></label>',
        '<label data-role="outrow" hidden class="mtfield"><span class="ctllabel">Audio output</span><select data-role="out"></select></label>',
        '<label class="lpcheck mtcheck" title="Tempo and beat from another device or program on this computer\'s MIDI inputs"><input type="checkbox" data-role="followclock"> Follow MIDI clock <span class="micro" data-role="clockstate"></span></label>',
        '<label class="lpcheck mtcheck" title="A MIDI pad, keyboard or program plays the chosen kit (General MIDI notes, any channel)"><input type="checkbox" data-role="midipads"> Play the kit from MIDI</label>',
        '<label class="lpcheck mtcheck"><input type="checkbox" data-role="sendpedal"> Send tempo to pedal</label>',
        '<p class="ctlnote">On: a tempo change is tapped to the pedal (two taps), setting every delay and modulation rate to the tap note. Choose the GP-5 USB output above to hear the drums or click through the pedal. Metronome mode clicks each beat (the first beat higher), with optional subdivisions and count-in.</p>',
      '</fieldset>',
      '<fieldset class="ctlpanel mtloops mtpanel">',
        '<legend>Your drum loops</legend>',
        '<div class="mtdrumloops" data-role="dropzone">',
          '<label class="mtloopdrop">',
            '<input type="file" accept="audio/*,.wav,.mp3,.ogg,.m4a,.flac" multiple data-role="loopfile">',
            '<span class="symbol" aria-hidden="true">&#8679;</span>',
            '<b>Drop WAV or MP3 loops</b>',
            '<small>or click to choose - they stay in this browser</small>',
          '</label>',
        '</div>',
        '<div class="mtloopcontrols">',
          '<div class="mtloopmodes" role="group" aria-label="Loop tempo mode">',
            '<label class="lpcheck mtcheck"><input type="radio" name="mtloopmode" value="follow-loop" data-role="modefollowloop"> Follow the loop</label>',
            '<label class="lpcheck mtcheck"><input type="radio" name="mtloopmode" value="follow-bpm" data-role="modefollowbpm"> Follow the BPM</label>',
          '</div>',
          '<label class="lpcheck mtcheck"><input type="checkbox" data-role="clickon"> Drum machine / click with loop</label>',
          '<label class="mtvol mtloopvol"><span class="ctllabel">Loop volume</span><input type="range" min="0" max="1" step="0.05" data-role="loopvolume"><output data-role="loopvolv"></output></label>',
        '</div>',
        '<p class="ctlnote" data-role="loopnote"></p>',
        '<p class="ctlnote" data-role="loopempty">No loops yet. Add a WAV or MP3 loop to play it in time with the drum machine.</p>',
        '<ul class="mtlooplist" data-role="looplist"></ul>',
      '</fieldset>'
    ].join('');
    this.bindControls();
  }
  bindControls() {
    const style = this.q('style');
    style.append(...GENEROS.map((g, i) => new Option(g, String(i))));
    const kit = this.q('kit');
    this._listKits();
    const groove = this.q('groove');
    groove.append(...GROOVES.map((g, i) => new Option(g, String(i))));
    const fillmode = this.q('fillmode');
    fillmode.add(new Option('Rotate through fills', '0'));
    fillmode.add(new Option('Random fill', '1'));
    RELLENOS.forEach((f, i) => fillmode.add(new Option('Fill ' + (i + 1) + ' · ' + f, String(i + 2))));
    const fillsin = this.q('fillsin');
    RELLENOS.forEach((f, i) => {
      const b = el('button', 'btn ghost small', String(i + 1));
      b.type = 'button'; b.dataset.fill = String(i); b.title = 'Fill ' + (i + 1) + ' · ' + f;
      b.onclick = () => this.apply({ rellenosFuera: this.settings.rellenosFuera ^ (1 << i) });
      fillsin.append(b);
    });
    const autofill = this.q('autofill');
    autofill.append(...RELLENO_AUTO.map(n => new Option(n ? 'Every ' + n + ' bars' : 'Off', String(n))));
    autofill.onchange = e => this.apply({ rellenoAuto: Number(e.target.value) });
    const accentkind = this.q('accentkind');
    accentkind.append(...ACENTOS.map((a, i) => new Option(a, String(i))));
    accentkind.onchange = e => this.apply({ acento: Number(e.target.value) });
    this.q('accentbeat').onchange = e => this.apply({ acentoCuantizado: e.target.checked });
    const stopmode = this.q('stopmode');
    stopmode.append(...Object.entries(STOP_MODES).map(([k, t]) => new Option(t, k)));
    stopmode.value = this.stopMode;
    stopmode.onchange = e => { this.stopMode = e.target.value; this.save(); };
    const stoplooper = this.q('stoplooper');
    stoplooper.checked = this.stopLooper;
    stoplooper.onchange = e => { this.stopLooper = e.target.checked; this.save(); };
    const followclock = this.q('followclock');
    followclock.checked = this.followClock;
    followclock.onchange = async e => { this.followClock = e.target.checked; this.save(); await this._listenClock(); };
    this.q('midipads').onchange = async e => {
      this.midiPads = e.target.checked;
      await this._listenClock();
      if (this.midiPads) { try { await this.transport.preview(); await this._loadKit(); } catch (err) { this.hooks.toast?.('Could not reach the drum machine: ' + (err.message || err), 'bad'); } }
    };
    this.q('withintro').onchange = e => this.apply({ conIntro: e.target.checked });
    this.q('mydrums').onclick = () => openMyDrums(this);
    const clicksound = this.q('clicksound');
    clicksound.append(...CLICS.map((c, i) => new Option(c, String(i))));
    const subdivision = this.q('subdivision');
    subdivision.append(...SUBDIVISIONES.map((s, i) => new Option(s, String(i + 1))));
    const beats = this.q('beats');
    for (let i = 2; i <= 7; i++) beats.add(new Option(i + ' beats', String(i)));
    beats.add(new Option('6/8 (six eighths)', '8'));

    const bpm = this.q('bpm');
    bpm.oninput = e => {
      const n = Number(e.target.value);
      if (e.target.value.trim() && Number.isFinite(n)) this.q('bpmrange').value = clampTempoBpm(n);
    };
    bpm.onchange = e => { e.target.value = clampTempoBpm(e.target.value); this.apply({ bpm: Number(e.target.value) }); };
    this.q('bpmrange').oninput = e => this.apply({ bpm: Number(e.target.value) });
    style.onchange = e => this.selectGenre(Number(e.target.value));
    this.q('variation').onchange = e => this.apply({ estilo: Number(e.target.value) });
    kit.onchange = e => {
      const k = Number(e.target.value);
      this.kitMemory.set(generoDe(this.settings.estilo), k);
      this.apply({ kit: k });
    };
    const kitfollows = this.q('kitfollows');
    kitfollows.checked = this.kitFollows;
    kitfollows.onchange = e => { this.kitFollows = e.target.checked; this.save(); };
    groove.onchange = e => this.apply({ groove: Number(e.target.value) });
    fillmode.onchange = e => this.apply({ queRelleno: Number(e.target.value) });
    const range = (role, fn) => { const c = this.q(role); if (c) c.oninput = e => fn(Number(e.target.value)); };
    range('amount', v => this.apply({ cantidad: v }));
    range('vary', v => this.apply({ variacion: v }));
    range('intensity', v => this.apply({ intensidad: v }));
    range('humano', v => this.apply({ humano: v }));
    range('drive', v => this.apply({ drive: v }));
    range('reverb', v => this.apply({ reverb: v }));
    for (let i = 0; i < GRUPOS.length; i++) {
      range('mix' + i, v => { const nivel = this.settings.nivel.slice(); nivel[i] = v; this.apply({ nivel }); });
    }
    range('volume', v => this.apply({ volumen: v }));
    clicksound.onchange = e => this.apply({ sonidoClic: Number(e.target.value) });
    subdivision.onchange = e => this.apply({ subdivision: Number(e.target.value) });
    beats.onchange = e => this.apply({ golpes: Number(e.target.value) });
    this.q('countin').onchange = e => this.apply({ cuentaPrevia: e.target.checked });
    range('clickvolume', v => this.apply({ volClic: v }));
    for (const [role, click] of [['modedrums', false], ['modeclick', true]]) {
      this.q(role).onchange = e => { if (e.target.checked) this.apply({ clic: click }); };
    }
    this.q('start').onclick = () => this.toggle();
    this.q('tap').onclick = () => { this.tempoStore.tap(performance.now()); };
    this.q('intro').onclick = () => this.intro();
    this.q('fill').onclick = () => this.fill();
    this.q('part').onclick = () => this.part();
    this.q('bridge').onclick = () => this.bridge();
    this.q('accent').onclick = () => this.accent();
    this.q('final').onclick = () => this.final();
    this.q('preset').onchange = e => this.loadPresetById(e.target.value);
    this.q('presetsave').onclick = () => this.saveCurrentPreset();
    this.q('presetdelete').onclick = () => this.deleteSelectedPreset();
    this.q('sendpedal').onchange = e => this.tempoStore.setSendToPedal(e.target.checked);
    this.q('out').onchange = async e => {
      this.sinkId = e.target.value; this.save();
      try {
        if (await this.transport.setSinkId(this.sinkId) === false) this.hooks.toast?.('This browser cannot change the output while the drum machine plays. Stop it, choose again, then Start.', 'bad');
      } catch (err) { this.hooks.toast?.('Could not use that output: ' + (err.message || err), 'bad'); }
    };
    this.q('modefollowloop').onchange = e => { if (e.target.checked) this.setLoopMode(LOOP_MODE_FOLLOW_LOOP); };
    this.q('modefollowbpm').onchange = e => { if (e.target.checked) this.setLoopMode(LOOP_MODE_FOLLOW_BPM); };
    this.q('clickon').onchange = e => this.setClickOn(e.target.checked);
    range('loopvolume', v => this.setLoopVolume(v));
    const fileInput = this.q('loopfile');
    fileInput.onchange = async e => { const files = [...e.target.files]; e.target.value = ''; await this.addLoopFiles(files); };
    const zone = this.q('dropzone');
    if (zone) {
      const stop = ev => { ev.preventDefault(); ev.stopPropagation(); };
      zone.ondragover = ev => { stop(ev); zone.classList.add('dragging'); };
      zone.ondragenter = ev => { stop(ev); zone.classList.add('dragging'); };
      zone.ondragleave = ev => { if (!zone.contains(ev.relatedTarget)) zone.classList.remove('dragging'); };
      zone.ondrop = async ev => { stop(ev); zone.classList.remove('dragging'); await this.addLoopFiles(ev.dataTransfer?.files); };
    }
  }
  /** The Kit menu: ours, and the user's that exist. */
  _listKits() {
    const kit = this.q('kit');
    kit.replaceChildren(...KITS.flatMap((k, i) => k.propio === undefined || this.ownKits[k.propio] ? [new Option(k.nombre, String(i))] : []));
    kit.value = String(this.settings.kit);
  }
  /** Keep a kit built from the user's sounds, and choose it. */
  async saveKit(k, kit) {
    await idbPut(kitKey(k), { texto: kit.texto, audio: kit.audio });
    this.ownKits[k] = true; this._listKits();
    if (this.transport.kitName === '@' + k) this.transport.kitName = this.transport._kitWanted = null;       // the one playing changed: read it again
    this.kitMemory.set(generoDe(this.settings.estilo), PRIMER_KIT_PROPIO + k);
    this.apply({ kit: PRIMER_KIT_PROPIO + k, clic: false });
  }
  async removeKit(k) {
    await idbDel(kitKey(k));
    this.ownKits[k] = false;
    for (const [g, i] of this.kitMemory) if (i === PRIMER_KIT_PROPIO + k) this.kitMemory.delete(g);
    if (this.settings.kit === PRIMER_KIT_PROPIO + k) this.apply({ kit: 0 });
    this._listKits();
  }
  /** Keep one of the user's rhythms and choose it; null removes it. */
  saveRhythm(k, rhythm) {
    if (!ponerPropio(k, rhythm)) throw new Error('That file has no usable drum part');
    this.ownRhythms[k] = rhythm;
    try { localStorage.setItem(RHYTHMS_KEY, JSON.stringify(this.ownRhythms)); } catch { this.hooks.toast?.('This browser did not keep the rhythm: it lasts for this visit.', 'bad'); }
    this.transport.setRhythm(k, rhythm);
    this.genreMemory.clear();
    this.q('variation').dataset.genre = '';
    const i = PRIMER_PROPIO + k;
    if (rhythm) this.apply({ estilo: i, clic: false }); else if (this.settings.estilo === i) this.apply({ estilo: 1 }); else this.showSettings();
  }
  save() {
    try {
      localStorage.setItem(SETTINGS_KEY, JSON.stringify(Object.assign({}, this.settings, {
        sinkId: this.sinkId, selectedLoopId: this.selectedLoopId,
        stopMode: this.stopMode, stopLooper: this.stopLooper, followClock: this.followClock, kitFollows: this.kitFollows, loopMode: this.loopMode, loopVolume: this.loopVolume, clickOn: this.clickOn,
      })));
    } catch { /* private mode */ }
  }
  _normalizeSettings(partial = {}) {
    const e = this._clamp;
    e.setDefaults();
    e.setSettings(Object.assign({ humano: 30, variacion: 35 }, partial));
    return e.settings();
  }
  _mergeSettings(partial = {}) { return this._normalizeSettings(Object.assign({}, this.settings, partial)); }
  /** Listen to every MIDI input while its clock is followed or its pads play the kit (asked when it is turned on, or with the first Start). */
  async _listenClock() {
    this.transport.setClock(this.followClock);
    const wire = () => { for (const p of this.midi?.inputs.values() || []) p.onmidimessage = this.followClock || this.midiPads ? e => {
      const c = this.followClock && clockEvent(e.data), g = this.midiPads && golpeMidi(e.data);
      if (c) this.transport.tick(c, e.timeStamp || performance.now(), p.id); else if (g) this.transport.hit(g);
    } : null; };
    if ((this.followClock || this.midiPads) && !this.midi) {
      try {
        if (!navigator.requestMIDIAccess) throw new Error('this browser has no Web MIDI. Use Chrome or Edge on a computer');
        this.midi = await navigator.requestMIDIAccess();
        this.midi.onstatechange = e => { if (e.port.type === 'input') wire(); };
      } catch (err) {
        this.followClock = this.midiPads = false; this.transport.setClock(false);
        for (const r of ['followclock', 'midipads']) this.q(r).checked = false;
        this.save();
        this.hooks.toast?.('Could not listen to MIDI: ' + (err.message || err) + '.', 'bad');
      }
    }
    wire();
  }
  get _clocked() { return !!(this.transport.running && this.engineState?.reloj); }
  /** The loop sets the tempo, unless a MIDI clock does. */
  get _loopLeads() { return this.loopMode === LOOP_MODE_FOLLOW_LOOP && !this._clocked; }
  _pushSettings() { this.transport.pushSettings(); this._loadKit(); }
  /** Bring the chosen kit if it is a recorded one. */
  async _loadKit() {
    const name = this.settings.clic ? this.transport.kitName || '' : KITS[this.settings.kit].muestras || '';
    if (name === this.transport._kitWanted) return this._kitLoading;
    const kit = this.settings.kit;
    this._kitNote(name ? 'Reading ' + KITS[kit].nombre + '…' : '');
    this._kitLoading = this.transport.loadKit(name, kit).then(ok => { if (ok) this._kitNote(''); }, err => {
      this.transport._kitWanted = this.transport.kitName;
      this._kitNote('');
      if (this.settings.kit !== kit) return;
      this.hooks.toast?.('Could not read ' + KITS[kit].nombre + ': ' + (err.message || err) + '. Studio plays instead.', 'bad');
      this.apply({ kit: 0 });
    });
    return this._kitLoading;
  }
  _kitNote(text) { this._kitText = text; this.showSettings(); }
  /** Our tempo change, out to the one global BPM (the subscriber below ignores our own echo). */
  _pushTempo() {
    this._settingTempo = true;
    try { this.tempoStore.setBpm(this.settings.bpm); } finally { this._settingTempo = false; }
  }
  /** A tempo change from elsewhere (Editor, Looper): the drum machine takes it at once. */
  _onGlobalTempo(bpm) {
    if (this._settingTempo) return;
    const rec = this.selectedLoop();
    if (rec && this._loopLeads) {
      if (this.settings.bpm !== rec.bpm) {
        this.settings = this._mergeSettings({ bpm: rec.bpm });
        this.save(); this.showSettings(); this._pushSettings();
      }
      if (bpm !== rec.bpm) {
        this._settingTempo = true;
        try { this.tempoStore.setBpm(rec.bpm); } finally { this._settingTempo = false; }
      }
      return;
    }
    if (this.settings.bpm === bpm) return;
    this.settings = this._mergeSettings({ bpm });
    this.save(); this.showSettings(); this._pushSettings();
    if (this.transport.running) this._resetLoopAlignment();
  }
  apply(partial) {
    partial = partial || {};
    const rec = this.selectedLoop();
    if (partial.bpm !== undefined && rec && this._loopLeads) {
      partial = Object.assign({}, partial, { bpm: rec.bpm });
    }
    if (this._clocked) partial = Object.assign({}, partial, { bpm: this.settings.bpm });      // the clock's tempo
    const prev = this.settings;
    const next = this._mergeSettings(partial);
    const estiloChanged = partial.estilo !== undefined && next.estilo !== prev.estilo;
    this.settings = next;
    if (estiloChanged) this.genreMemory.set(generoDe(next.estilo), next.estilo);
    if (this.selectedPreset) {
      this.selectedPreset = '';
      const sel = this.q('preset'); if (sel) sel.value = '';
      const del = this.q('presetdelete'); if (del) del.disabled = true;
    }
    this.save();
    this._pushSettings();
    this.showSettings();
    if (next.bpm !== prev.bpm) this._pushTempo();
    if (this.transport.running && (next.bpm !== prev.bpm || next.clic !== prev.clic || next.golpes !== prev.golpes)) this._resetLoopAlignment();
  }
  selectGenre(genre) {
    const current = generoDe(this.settings.estilo);
    if (genre === current) { this.showSettings(); return; }
    this.genreMemory.set(current, this.settings.estilo);
    const list = variaciones(genre);
    if (!list.length) { this.showSettings(); return; }
    const remembered = this.genreMemory.get(genre);
    const estilo = remembered !== undefined && generoDe(remembered) === genre ? remembered : list[0];
    const kit = this.kitFollows ? this.kitMemory.get(genre) ?? kitDeGenero(genre, !!navigator.connection?.saveData) : -1;
    this.apply(kit >= 0 ? { estilo, kit } : { estilo });
  }

  // ---- presets (20 factory ones from drums_engine.js plus up to 20 saved in this browser) ----
  renderPresets() {
    const sel = this.q('preset'); if (!sel) return;
    const keep = this.selectedPreset || '';
    const options = [new Option('Current settings', '')];
    const factory = document.createElement('optgroup'); factory.label = 'Factory';
    PRESETS.forEach((p, i) => factory.append(new Option(p.nombre, 'f:' + i)));
    options.push(factory);
    if (this.userPresets.length) {
      const mine = document.createElement('optgroup'); mine.label = 'Saved here';
      this.userPresets.forEach((p, i) => mine.append(new Option(p.nombre || ('Preset ' + (i + 1)), 'u:' + i)));
      options.push(mine);
    }
    sel.replaceChildren(...options);
    sel.value = [...sel.options].some(o => o.value === keep) ? keep : '';
    this.selectedPreset = sel.value;
    const del = this.q('presetdelete'); if (del) del.disabled = !this.selectedPreset.startsWith('u:');
  }
  loadPresetById(id) {
    const parts = String(id || '').split(':');
    const kind = parts[0], rest = parts.slice(1).join(':');
    let p = null;
    if (kind === 'f') p = PRESETS[Number(rest)];
    else if (kind === 'u') p = this.userPresets[Number(rest)];
    if (!p) { this.renderPresets(); return; }
    this.loadPreset(p, String(id));
  }
  loadPreset(p, id = '') {
    const rec = this.selectedLoop();
    // A preset is a drum machine sound: loading one returns to Drums mode.
    let next = this._mergeSettings(Object.assign({ clic: false }, presetSettings(p)));
    if (this._clocked) next = this._mergeSettings(Object.assign({}, next, { bpm: this.settings.bpm }));
    else if (rec && this._loopLeads) next = this._mergeSettings(Object.assign({}, next, { bpm: rec.bpm }));
    this.settings = next;
    this.selectedPreset = id;
    this._pushTempo();
    this.save();
    this._pushSettings();
    this.showSettings();
    this.renderPresets();
    if (this.transport.running) this._resetLoopAlignment();
  }
  saveCurrentPreset() {
    const input = this.q('presetname');
    const name = String(input?.value || '').trim() || RITMOS[this.settings.estilo].nombre;
    const p = {
      nombre: name, estilo: this.settings.estilo, bpm: this.settings.bpm,
      volumen: Math.round(this.settings.volumen * 100), kit: this.settings.kit,
      intensidad: this.settings.intensidad, relleno: this.settings.queRelleno,
      rellenoAuto: this.settings.rellenoAuto, rellenosFuera: this.settings.rellenosFuera,
      acento: this.settings.acento, variacion: this.settings.variacion,
      nivel: this.settings.nivel.slice(), groove: this.settings.groove, cantidad: this.settings.cantidad,
      drive: this.settings.drive, reverb: this.settings.reverb, humano: this.settings.humano,
    };
    let idx = this.userPresets.findIndex(x => x.nombre === name);
    if (idx < 0) {
      if (this.userPresets.length >= NPRESETS) { this.hooks.toast?.('No room for more presets: delete one first.', 'bad'); return; }
      this.userPresets.push(p); idx = this.userPresets.length - 1;
    } else this.userPresets[idx] = p;
    try { localStorage.setItem(USER_PRESETS_KEY, JSON.stringify(this.userPresets)); } catch { /* private mode */ }
    if (input) input.value = '';
    this.selectedPreset = 'u:' + idx;
    this.renderPresets();
    this.hooks.toast?.('"' + name + '" saved.', 'ok');
  }
  deleteSelectedPreset() {
    if (!this.selectedPreset.startsWith('u:')) return;
    const idx = Number(this.selectedPreset.slice(2));
    const removed = this.userPresets.splice(idx, 1)[0];
    try { localStorage.setItem(USER_PRESETS_KEY, JSON.stringify(this.userPresets)); } catch { /* private mode */ }
    this.selectedPreset = '';
    this.renderPresets();
    if (removed) this.hooks.toast?.('Removed "' + removed.nombre + '".');
  }
  // ---- the controls in step with the settings ----
  _dotsCount() {
    if (this.settings.clic) return this.settings.golpes === 8 ? 6 : Math.max(2, Math.min(7, this.settings.golpes));
    const r = RITMOS[this.settings.estilo] || RITMOS[0];
    return Math.max(1, Math.min(12, Math.round((Number(r.pasosCompas) || 16) / 4)));
  }
  renderDots(force = false) {
    const box = this.q('dots'); if (!box) return;
    const beats = this._dotsCount();
    if (!force && beats === this._dotsBeats) return;
    this._dotsBeats = beats;
    box.replaceChildren(...Array.from({ length: beats }, (_, i) => el('span', 'mtbeat' + (i === 0 ? ' first' : ''), String(i + 1))));
  }
  showSettings() {
    const s = this.settings;
    const setVal = (role, value) => {
      const c = this.q(role); if (!c) return;
      if (c.tagName === 'INPUT' && (c.type === 'number' || c.type === 'text' || c.type === 'search') && document.activeElement === c) return;
      c.value = value;
    };
    const setText = (role, text) => { const c = this.q(role); if (c && c.textContent !== text) c.textContent = text; };
    const setLabel = (role, text) => { const c = this.q(role); if (!c) return; if (c.dataset.en !== text) { c.dataset.en = text; c.textContent = text; } };
    setVal('bpm', s.bpm);
    this.q('bpmbig').textContent = s.bpm;
    setVal('bpmrange', s.bpm);
    const genre = generoDe(s.estilo);
    setVal('style', String(genre));
    const vs = this.q('variation');
    if (vs) {
      if (vs.dataset.genre !== String(genre)) {
        vs.replaceChildren(...variaciones(genre).map(i => new Option(RITMOS[i].nombre, String(i))));
        vs.dataset.genre = String(genre);
      }
      vs.value = String(s.estilo);
    }
    const modeD = this.q('modedrums'), modeC = this.q('modeclick');
    if (modeD) modeD.checked = !s.clic;
    if (modeC) modeC.checked = s.clic;
    setVal('kit', String(s.kit));
    setVal('fillmode', String(s.queRelleno));
    setVal('groove', String(s.groove));
    setVal('autofill', String(s.rellenoAuto));
    setVal('accentkind', String(s.acento));
    const accentbeat = this.q('accentbeat'); if (accentbeat) accentbeat.checked = s.acentoCuantizado;
    const fillsin = this.q('fillsin');
    if (fillsin) {
      fillsin.hidden = s.queRelleno > 1;
      for (const b of fillsin.querySelectorAll('[data-fill]')) b.setAttribute('aria-pressed', String(!(s.rellenosFuera >> Number(b.dataset.fill) & 1)));
    }
    const credit = this.q('kitcredit');
    if (credit) { credit.hidden = !KITS[s.kit].credito; setText('kitcredit', KITS[s.kit].credito || ''); }
    setVal('vary', s.variacion); setText('varyv', s.variacion + '%');
    setVal('amount', s.cantidad); setText('amountv', s.cantidad + '%');
    setVal('intensity', s.intensidad); setText('intensityv', s.intensidad + '%');
    setVal('humano', s.humano); setText('humanov', s.humano + '%');
    setVal('drive', s.drive); setText('drivev', s.drive + '%');
    setVal('reverb', s.reverb); setText('reverbv', s.reverb + '%');
    for (let i = 0; i < GRUPOS.length; i++) {
      setVal('mix' + i, s.nivel[i]);
      setText('mix' + i + 'v', s.nivel[i] + '%');
    }
    setVal('volume', s.volumen); setText('volumev', Math.round(s.volumen * 100) + '%');
    setVal('clicksound', String(s.sonidoClic));
    setVal('subdivision', String(s.subdivision));
    setVal('beats', String(s.golpes));
    const withintro = this.q('withintro'); if (withintro) { withintro.checked = s.conIntro; withintro.disabled = s.clic; }
    const countin = this.q('countin'); if (countin) countin.checked = s.cuentaPrevia;
    setVal('clickvolume', s.volClic); setText('clickvolumev', Math.round(s.volClic * 100) + '%');
    const r = RITMOS[s.estilo] || RITMOS[0];
    if (s.clic) {
      setLabel('nowstyle', 'Metronome');
      setLabel('nowmeta', CLICS[s.sonidoClic] + ' · ' + (s.golpes === 8 ? '6/8' : s.golpes + ' beats'));
    } else {
      setLabel('nowstyle', r.nombre);
      setLabel('nowmeta', GENEROS[genre] + ' · ' + (this._kitText || KITS[s.kit].nombre));
    }
    this.renderDots();
    this.showLoopControls();
    this._showState(this.engineState);
  }
  showLoopControls() {
    const followLoop = this.q('modefollowloop'), followBpm = this.q('modefollowbpm');
    if (followLoop) followLoop.checked = this.loopMode === LOOP_MODE_FOLLOW_LOOP;
    if (followBpm) followBpm.checked = this.loopMode === LOOP_MODE_FOLLOW_BPM;
    const click = this.q('clickon'); if (click) click.checked = this.clickOn;
    const vol = this.q('loopvolume');
    if (vol && document.activeElement !== vol) vol.value = this.loopVolume;
    const volv = this.q('loopvolv'); if (volv) volv.textContent = Math.round(this.loopVolume * 100) + '%';
    const send = this.q('sendpedal'); if (send) send.checked = this.tempoStore.sendToPedal;
    this.renderLoopNote();
  }
  sinkLabel() { const s = this.q('out'); return s?.selectedOptions?.[0]?.textContent || ''; }
  /** Fill the output list (only where setSinkId exists): the browser default plus every audio output. */
  async refreshDevices() {
    const row = this.q('outrow'), sel = this.q('out');
    if (!row || !sel) return;
    if (!this.sinkSupported || !navigator.mediaDevices?.enumerateDevices) { row.hidden = true; return; }
    row.hidden = false;
    try {
      const all = await navigator.mediaDevices.enumerateDevices();
      const outs = all.filter(d => d.kind === 'audiooutput');
      sel.replaceChildren(new Option('Default output', ''), ...outs.map((d, i) => new Option(d.label || ('Output ' + (i + 1)), d.deviceId)));
      sel.value = outs.some(d => d.deviceId === this.sinkId) ? this.sinkId : '';
      this.sinkId = sel.value;
      this.transport.sinkId = this.sinkId;
      if (GP5.test(this.sinkLabel())) row.title = "The GP-5's USB output: the drums and click play through the pedal";
    } catch { row.hidden = true; }
  }

  // ---- transport: start/stop and the pedal's orders ----
  renderStart() {
    const b = this.q('start'), on = this.transport.running;
    if (!b) return;
    const text = on ? (this._stopping ? 'Stop now' : 'Stop') : 'Start';
    b.textContent = text;
    b.className = 'btn ' + (on ? 'ghost' : 'primary');
    b.setAttribute('aria-pressed', String(on));
  }
  _showState(st) {
    const beats = this.root.querySelectorAll('.mtbeat');
    const active = this.transport.running && st && st.estado !== ESTADO.CALLADA
      ? Math.max(0, Math.min(beats.length - 1, Number(st.pulso) || 0)) : -1;
    beats.forEach((d, i) => d.classList.toggle('on', i === active));
    const label = this.q('beatlabel');
    let text = 'Ready';
    if (this.transport.running) {
      if (!st) text = 'Starting…';
      else if (st.estado === ESTADO.CUENTA) text = 'Count-in';
      else if (st.estado === ESTADO.TERMINANDO) text = 'Ending';
      else if (st.estado === ESTADO.CALLADA) text = 'Starting…';
      else if (st.estado === ESTADO.TOCANDO) {
        const parts = [this.settings.clic ? 'Click' : 'Playing'];
        if (this._stopping) parts[0] = this._stopping === 'fade' ? 'Fading out' : 'Stopping at the bar';
        if (!this.settings.clic && st.parte) parts.push('Part B');
        if (!this.settings.clic && st.puente) parts.push('Bridge');
        if (!this.settings.clic && st.relleno) parts.push('Fill');
        text = parts.join(' · ');
      }
    }
    if (label && label.dataset.en !== text) { label.dataset.en = text; label.textContent = text; }
    const prog = this.q('progress');
    if (prog) prog.style.width = this.transport.running && st && st.estado === ESTADO.TOCANDO
      ? Math.max(0, Math.min(100, Number(st.avance) || 0)) + '%' : '0%';
    const part = this.q('part');
    if (part) {
      const p = st && st.parte ? 'Part B' : 'Part A';
      if (part.dataset.en !== p) { part.dataset.en = p; part.textContent = p; }
      part.setAttribute('aria-pressed', String(!!(st && st.parte)));
    }
    this.q('bridge')?.setAttribute('aria-pressed', String(!!(st && st.puente)));
  }
  _onEngineState(st) {
    if (!st) return;
    const was = this.engineState;
    this.engineState = st;
    const cs = this.q('clockstate'), said = !this.followClock || !this.transport.running ? '' : st.reloj ? st.tempo.toFixed(1) + ' BPM' : 'waiting';
    if (cs && cs.textContent !== said) cs.textContent = said;
    if (st.reloj && this.transport.running) {
      const bpm = Math.round(st.tempo);
      if (bpm !== this.settings.bpm) { this.settings = this._mergeSettings({ bpm }); this.save(); this.showSettings(); this._pushTempo(); }
      if (!was?.reloj || Math.abs(was.tempo - st.tempo) > 0.01) this._resetLoopAlignment();
    }
    this._engineStateAt = performance.now();
    if (this.transport.running) {
      if (st.estado !== ESTADO.CALLADA) this._wasPlaying = true;
      else if (this._wasPlaying) {
        this._wasPlaying = false;
        this._finishPlayback();
        return;
      }
      this._scheduleLoop();
    }
    this._showState(st);
  }
  _finishPlayback() {
    this.transport.running = false;
    this._stopping = false;
    this._stopLoopPlayback();
    this._stopPump();
    this._wasPlaying = false;
    this.renderStart();
    this.renderLoops();
    this._showState(this.engineState);
  }
  _startPump() {
    if (!this.transport.usingWorklet && this.raf == null) this.raf = requestAnimationFrame(() => this._pump());
  }
  _stopPump() { if (this.raf != null) cancelAnimationFrame(this.raf); this.raf = null; }
  _pump() {
    this.raf = null;
    if (!this.transport.running) return;
    if (!this.transport.usingWorklet && this.transport.engine) this._onEngineState(this.transport.engine.snapshot());
    if (this.transport.running) this.raf = requestAnimationFrame(() => this._pump());
  }
  async start(order = 'TOCAR') {
    if (this.transport.running) return;
    this._stopping = false;
    try {
      await this.transport.ensureContext();
      if (this.followClock) await this._listenClock();
      await Promise.race([this._loadKit(), new Promise(ok => setTimeout(ok, 1500))]);   // a slow download: Studio starts, the kit comes in when read
      const rec = this.selectedLoop();
      if (rec) {
        if (this.loopMode === LOOP_MODE_FOLLOW_LOOP && rec.bpm !== this.settings.bpm) {
          this.settings = this._mergeSettings({ bpm: rec.bpm });
          this._pushTempo(); this.save(); this._pushSettings(); this.showSettings();
        }
        try { await this._bufferFor(rec); } catch (e) { this.hooks.toast?.('Could not play that loop: ' + (e.message || e), 'bad'); }
      }
      this._stopLoopSources();
      this._loopNextAt = 0;
      await this.transport.start(order);
      this._wasPlaying = false;
      this.transport.setEngineGain(this.clickOn);
      this.renderStart();
      this._startPump();
      this._startLoopTimer();
      this._showState(this.transport.snapshot());
      this._scheduleLoop();
      this.renderLoops();
    } catch (e) {
      this.hooks.toast?.('Could not start the drum machine: ' + (e.message || e), 'bad');
      this.renderStart();
    }
  }
  /** Stop as the Stop menu says; pressed again while it is on its way, at once. The loop stops with the drums. */
  stop() {
    if (!this.transport.running) return;
    if (this.stopMode !== 'now' && !this._stopping && this._wasPlaying) {
      this._stopping = this.stopMode;
      const ctx = this.transport.ctx, at = this._nextBarTime(), g = this.loopGain?.gain;
      this.transport.stopSoon(this.stopMode);
      if (this.stopLooper) this.hooks.stopLooper?.(this.stopMode, this.stopMode === 'fade' ? BAJADA : at === null ? 0 : at - ctx.currentTime);
      this._stopLoopTimer();
      try {
        if (g && this.stopMode === 'fade') { g.setValueAtTime(g.value, ctx.currentTime); g.linearRampToValueAtTime(0, ctx.currentTime + BAJADA); }
        else if (g && at !== null) g.setValueAtTime(0, at);
      } catch { /* closed */ }
      this.renderStart();
      this._showState(this.engineState);
      return;
    }
    this._stopping = false;
    if (this.stopLooper) this.hooks.stopLooper?.('now');
    this.transport.stop();
    this._stopLoopPlayback();
    this._stopPump();
    this._wasPlaying = false;
    this.engineState = Object.assign({}, this.engineState || {}, { estado: ESTADO.CALLADA, pulso: 0, avance: 0, relleno: false });
    this.renderStart();
    this.renderLoops();
    this._showState(this.engineState);
  }
  async toggle() { if (this.transport.running) this.stop(); else await this.start(); }
  async intro() { if (this.transport.running) this.stop(); else await this.start('INTRO'); }
  async fill() { if (this.transport.running) this.transport.order('RELLENO'); else await this.start('TOCAR'); }
  async part() {
    try {
      await this.transport.preview();
      const st = this.transport.order('PARTE');
      if (st) { this.engineState = st; this._showState(st); }
    } catch (e) { this.hooks.toast?.('Could not reach the drum machine: ' + (e.message || e), 'bad'); }
  }
  async bridge() {
    if (!this.transport.running) { this.hooks.toast?.('Start the drums first: the bridge comes in after a fill.'); return; }
    this.transport.order('PUENTE');
  }
  async accent() {
    try {
      await this.transport.preview();
      await Promise.race([this._loadKit(), new Promise(ok => setTimeout(ok, 1500))]);
      this.transport.order('ACENTO');
    } catch (e) { this.hooks.toast?.('Could not reach the drum machine: ' + (e.message || e), 'bad'); }
  }
  async final() {
    if (!this.transport.running) return;
    this.transport.order('FINAL');
  }
  // ---- drum loops ----
  selectedLoop() { return this.loops.find(x => x.id === this.selectedLoopId) || null; }
  async _saveLoopIndex() { await idbPut(LOOP_INDEX_KEY, this.loops); }
  /** Loops saved in this browser (name, tempo, length in the index; the bytes under their own key). */
  async loadLoops() {
    try {
      const index = await idbGet(LOOP_INDEX_KEY).catch(() => null);
      this.loops = Array.isArray(index) ? index.filter(x => x && x.id) : [];
    } catch { this.loops = []; }
    if (!this.selectedLoop() && this.loops.length) this.selectedLoopId = this.loops[0].id;
    this.renderLoops();
    const rec = this.selectedLoop();
    if (rec) this._bufferFor(rec).catch(() => { /* decoded again when Start is pressed */ });
  }
  /** Decode audio bytes, keeping the file's channels (stereo stays stereo): on the page's context when
   *  it exists, else on an offline one (no sound is made, so no output device is involved). */
  async _decode(bytes) {
    let ctx = this.transport.ctx;
    if (!ctx && typeof OfflineAudioContext !== 'undefined') ctx = new OfflineAudioContext(2, 1, 44100);
    if (!ctx) ctx = await this.transport.ensureContext();
    return ctx.decodeAudioData(bytes.slice(0));   // decodeAudioData detaches what it is given
  }
  async _bufferFor(rec) {
    if (this.loopBuffers.has(rec.id)) return this.loopBuffers.get(rec.id);
    const blob = await idbGet(loopKey(rec.id));
    if (!blob) throw new Error('The loop "' + rec.name + '" is no longer in this browser. Add it again.');
    const buffer = await this._decode(await blob.arrayBuffer());
    if (!rec.duration) { rec.duration = buffer.duration; this._saveLoopIndex().catch(() => {}); }
    this.loopBuffers.set(rec.id, buffer);
    return buffer;
  }
  async addLoopFiles(fileList) {
    const files = [...(fileList || [])].filter(f => f && (/^audio\//.test(f.type || '') || AUDIO_FILE.test(f.name || '')));
    if (!files.length) { this.hooks.toast?.('Those files are not audio loops (WAV or MP3).', 'bad'); return; }
    let added = 0, last = null;
    for (const file of files) {
      try {
        const bytes = await file.arrayBuffer();
        const buffer = await this._decode(bytes);
        const guess = guessLoopBpm(file.name, buffer.duration, 4);
        const rec = {
          id: Date.now() + '-' + Math.random().toString(36).slice(2, 9), name: file.name, bpm: guess.bpm,
          duration: buffer.duration, type: file.type || '', size: file.size, source: guess.source,
        };
        await idbPut(loopKey(rec.id), new Blob([bytes], { type: file.type || 'audio/wav' }));   // the original file bytes, as picked or dropped
        this.loops.push(rec);
        await this._saveLoopIndex();
        this.loopBuffers.set(rec.id, buffer);
        added++; last = rec;
      } catch (err) { this.hooks.toast?.('Could not read ' + file.name + ': ' + (err.message || err), 'bad'); }
    }
    if (added && last) {
      this.selectedLoopId = last.id; this.save();
      this._onSelectedLoopChanged();
      this.renderLoops();
      this.hooks.toast?.(added + ' drum loop' + (added === 1 ? '' : 's') + ' added.', 'ok');
    }
  }
  async selectLoop(id) {
    this.selectedLoopId = id; this.save(); this.renderLoops();
    const rec = this.selectedLoop();
    if (rec) {
      try { await this._bufferFor(rec); }
      catch (e) { this.hooks.toast?.('Could not play that loop: ' + (e.message || e), 'bad'); return; }
    }
    this._onSelectedLoopChanged();
  }
  async removeLoop(id) {
    const rec = this.loops.find(x => x.id === id);
    const wasSelected = id === this.selectedLoopId;
    this.loops = this.loops.filter(x => x.id !== id);
    this.loopBuffers.delete(id);
    try { await idbDel(loopKey(id)); await this._saveLoopIndex(); } catch { /* the list below is still right */ }
    if (wasSelected) this.selectedLoopId = this.loops[0]?.id || null;
    this.save(); this.renderLoops();
    if (wasSelected) {
      const next = this.selectedLoop();
      if (next) this._bufferFor(next).then(() => this._onSelectedLoopChanged()).catch(() => { /* decoded on Start */ });
      else this._onSelectedLoopChanged();
    } else this.renderLoopNote();
    if (rec) this.hooks.toast?.('Removed "' + rec.name + '".');
  }
  /** The picked loop's tempo / mode changed: follow-loop snaps the tempo, and a playing loop re-aligns next bar. */
  _onSelectedLoopChanged() {
    const rec = this.selectedLoop();
    let bpmChanged = false;
    if (rec && this.loopMode === LOOP_MODE_FOLLOW_LOOP && rec.bpm !== this.settings.bpm) {
      this.settings = this._mergeSettings({ bpm: rec.bpm });
      this.save(); this._pushSettings(); this._pushTempo(); this.showSettings();
      bpmChanged = true;
    }
    this.renderLoopNote();
    if (this.transport.running) this._resetLoopAlignment();
    if (bpmChanged) this.renderLoops();
  }
  setLoopMode(mode) {
    const next = mode === LOOP_MODE_FOLLOW_BPM ? LOOP_MODE_FOLLOW_BPM : LOOP_MODE_FOLLOW_LOOP;
    const changed = next !== this.loopMode;
    this.loopMode = next;
    this.save(); this.showLoopControls();
    if (changed) this._onSelectedLoopChanged();
  }
  setClickOn(on) {
    this.clickOn = !!on;
    this.transport.setEngineGain(this.clickOn);
    this.save(); this.showLoopControls();
  }
  setLoopVolume(value) {
    this.loopVolume = clampVolume(value);
    if (this.loopGain && !this._stopping) { try { this.loopGain.gain.value = this.loopVolume; } catch { /* closed */ } }
    this.save(); this.showLoopControls();
  }
  renderLoopNote() {
    const note = this.q('loopnote');
    if (!note) return;
    const rec = this.selectedLoop();
    let text = '';
    if (!rec) text = '';
    else if (this.loopMode === LOOP_MODE_FOLLOW_LOOP) {
      text = 'Follow the loop: the tempo is this loop\'s ' + rec.bpm + ' BPM, played at its natural speed.';
    } else {
      const t = effectiveLoopTiming({ mode: this.loopMode, metronomeBpm: this.settings.bpm, loopBpm: rec.bpm, durationSeconds: rec.duration || 0 });
      text = 'Follow the BPM: this loop plays at \u00d7' + t.rate.toFixed(2) + ' (tempo ' + this.settings.bpm + ' \u00f7 loop ' + rec.bpm + '), so its pitch shifts a little; the rate is limited to 0.75-1.33' + (t.clamped ? ' and is at that limit now' : '') + '.';
    }
    if (note.dataset.en !== text) { note.dataset.en = text; note.textContent = text; }
  }
  renderLoops() {
    const list = this.q('looplist');
    if (!list) return;
    const empty = this.q('loopempty');
    if (empty) empty.hidden = this.loops.length > 0;
    list.replaceChildren(...this.loops.map(rec => {
      const on = rec.id === this.selectedLoopId;
      const playing = on && this.transport.running;
      const li = el('li', 'mtloop' + (on ? ' on' : '') + (playing ? ' playing' : ''));
      const pick = el('label', 'mtloopselect');
      const radio = el('input'); radio.type = 'radio'; radio.name = 'mtloopselect'; radio.checked = on;
      radio.onchange = () => { if (radio.checked) this.selectLoop(rec.id); };
      const name = el('span', 'mtloopname', rec.name); name.title = rec.name;
      pick.append(radio, name);
      const meta = el('span', 'mtloopmeta', rec.duration ? rec.duration.toFixed(1) + 's' : '');
      const bpmLabel = el('label', 'mtloopbpm');
      const bpmInput = el('input'); bpmInput.type = 'number'; bpmInput.min = '30'; bpmInput.max = '300'; bpmInput.step = '1'; bpmInput.value = rec.bpm;
      bpmInput.setAttribute('aria-label', 'Tempo of ' + rec.name + ' in BPM');
      bpmInput.onchange = async () => {
        rec.bpm = clampLoopBpm(bpmInput.value); bpmInput.value = rec.bpm;
        try { await this._saveLoopIndex(); } catch { /* kept for this visit */ }
        if (rec.id === this.selectedLoopId) this._onSelectedLoopChanged(); else this.renderLoopNote();
      };
      bpmLabel.append(el('span', 'ctllabel', 'BPM'), bpmInput);
      const remove = el('button', 'btn ghost small mtloopremove', 'Remove');
      remove.type = 'button';
      remove.onclick = () => this.removeLoop(rec.id);
      li.append(pick, meta, bpmLabel, remove);
      return li;
    }));
    this.renderLoopNote();
  }

  // ---- loop playback on the same audio clock as the drum machine (aligned to bar 1) ----
  _ensureLoopGain() {
    const ctx = this.transport.ctx;
    if (!ctx) return null;
    if (!this.loopGain || this.loopGain.context !== ctx) {
      this.loopGain = ctx.createGain();
      this.loopGain.gain.value = this.loopVolume;
      this.loopGain.connect(ctx.destination);
      this._loopSources.clear();
    }
    return this.loopGain;
  }
  _engineSampleRate() { return this.transport.ctx?.sampleRate || 48000; }
  _nextBarTime() {
    const ctx = this.transport.ctx;
    const st = this.engineState || this.transport.snapshot();
    if (!ctx || !st || st.estado !== ESTADO.TOCANDO || !(st.compas > 0)) return null;
    const sr = this._engineSampleRate();
    const bar = st.compas / sr;
    if (!(bar > 0)) return null;
    const age = Math.max(0, Math.min(0.25, (performance.now() - this._engineStateAt) / 1000));
    const left = Math.max(0, st.hastaCompas / sr - age);
    let at = ctx.currentTime + left;
    const minAt = ctx.currentTime + 0.035;
    while (at < minAt) at += bar;
    return at;
  }
  _startLoopTimer() {
    if (this._loopTimer) return;
    this._loopTimer = setInterval(() => this._scheduleLoop(), 100);
  }
  _stopLoopTimer() { if (this._loopTimer) { clearInterval(this._loopTimer); this._loopTimer = null; } }
  _stopLoopSources() {
    for (const entry of [...this._loopSources]) {
      try { entry.src.stop(); } catch { /* already ended */ }
      try { entry.src.disconnect(); } catch { /* ended */ }
    }
    this._loopSources.clear();
  }
  _stopLoopPlayback() {
    this._stopLoopTimer();
    this._stopLoopSources();
    this._loopNextAt = 0;
  }
  _resetLoopAlignment() {
    // Drop what was queued; the next engine state (or the loop timer) lays it out again on the next bar.
    this._stopLoopSources();
    this._loopNextAt = 0;
  }
  _startLoopSource(buffer, at, rate, gain) {
    const ctx = this.transport.ctx;
    let src;
    try {
      src = ctx.createBufferSource();
      src.buffer = buffer;
      if (src.playbackRate) src.playbackRate.value = rate;
      src.connect(gain);
    } catch { return; }
    const entry = { src, at };
    src.onended = () => { this._loopSources.delete(entry); try { src.disconnect(); } catch { /* ended */ } };
    this._loopSources.add(entry);
    try { src.start(at); } catch { this._loopSources.delete(entry); try { src.disconnect(); } catch { /* ended */ } }
  }
  _scheduleLoop() {
    if (!this.transport.running || !this.transport.ctx || this._stopping) return;
    const rec = this.selectedLoop();
    const buf = rec ? this.loopBuffers.get(rec.id) : null;
    if (!rec || !buf) return;
    const ctx = this.transport.ctx;
    const timing = effectiveLoopTiming({ mode: this._clocked ? LOOP_MODE_FOLLOW_BPM : this.loopMode, metronomeBpm: this._clocked ? this.engineState.tempo : this.settings.bpm, loopBpm: rec.bpm, durationSeconds: buf.duration });
    const cycle = timing.cycleSeconds;
    if (!(cycle > 0)) return;
    const gain = this._ensureLoopGain();
    if (!gain) return;
    try { if (!this._loopNextAt) gain.gain.cancelScheduledValues(0); gain.gain.value = this.loopVolume; } catch { /* closed */ }
    const now = ctx.currentTime;
    if (this._loopNextAt && this._loopNextAt < now - 0.05) this._loopNextAt = 0;
    if (!this._loopNextAt) {
      const at = this._nextBarTime();
      if (at === null) return;
      this._loopNextAt = at;
    }
    const horizon = now + LOOKAHEAD_LOOP + cycle;
    let guard = 0;
    while (this._loopNextAt < horizon && guard++ < 64) {
      const at = this._loopNextAt;
      if (at >= now - 0.05) this._startLoopSource(buf, at, timing.rate, gain);
      this._loopNextAt = at + cycle;
    }
  }
}
