// Standalone metronome: the timing rules and the click scheduling, with no DOM and no AudioContext touched
// until Start, so the helpers run in tests (tests/js/metronome.mjs) as they are. The page that draws it is
// metronome_view.js; this file is its engine, as looper_engine.js is the looper's (the two never talk).
//
// Clicks are scheduled on the Web Audio clock, look-ahead fashion: a short timer only decides which beats
// fall inside the next LOOK_AHEAD_SECONDS and writes each click (a short oscillator burst) at its exact
// AudioContext time; the timer never times the sound itself. The pitches are the looper's (looper_engine.js
// clickTick): beat 1 higher than the rest, when the accent is on.
export const BPM_MIN = 40, BPM_MAX = 240, BEATS_MIN = 1, BEATS_MAX = 12;
export const DEFAULT_BPM = 100, DEFAULT_BEATS = 4, DEFAULT_VOLUME = 0.5;
export const ACCENT_FREQ = 1760, BEAT_FREQ = 1175;            // the looper's clicks (looper_engine.js)
export const CLICK_SECONDS = 0.05;
export const LOOK_AHEAD_SECONDS = 0.12, SCHEDULE_INTERVAL_MS = 25;
export const TAP_RESET_MS = 2000, TAP_KEEP = 5;               // the looper tap tempo's rules (looper_view.js)

export function clampBpm(value) {
  const n = Number(value);
  return Math.round(Math.min(BPM_MAX, Math.max(BPM_MIN, Number.isFinite(n) ? n : DEFAULT_BPM)));
}
export function clampBeats(value) {
  const n = Number(value);
  return Math.min(BEATS_MAX, Math.max(BEATS_MIN, Math.trunc(Number.isFinite(n) ? n : DEFAULT_BEATS)));
}
export function clampVolume(value) {
  const n = Number(value);
  return Math.min(1, Math.max(0, Number.isFinite(n) ? n : DEFAULT_VOLUME));
}
/** A settings object with every control inside its range: { bpm, beats, volume, accent }. */
export function normalizeSettings(s = {}) {
  const o = s && typeof s === 'object' ? s : {};
  return {
    bpm: clampBpm(o.bpm), beats: clampBeats(o.beats ?? o.beatsPerBar),
    volume: clampVolume(o.volume ?? o.clickGain), accent: o.accent === undefined ? true : !!o.accent,
  };
}
export function beatIntervalSeconds(bpm) { return 60 / clampBpm(bpm); }
/** Beat 1's pitch is the accent's, every other beat the plain click's (the looper's two frequencies). */
export function clickFrequencyForBeat(beat, accent = true) { return accent && Number(beat) === 0 ? ACCENT_FREQ : BEAT_FREQ; }

/** One tap (times in ms, as performance.now() gives): a new array holding the last TAP_KEEP taps; a gap over
 *  TAP_RESET_MS since the previous tap starts over. The input array is not changed. */
export function addTap(taps, atMs) {
  const list = (Array.isArray(taps) ? taps : []).filter(Number.isFinite);
  const at = Number(atMs);
  if (!Number.isFinite(at)) return list.slice(-TAP_KEEP);
  const kept = list.length && at - list[list.length - 1] > TAP_RESET_MS ? [] : list;
  return [...kept, at].slice(-TAP_KEEP);
}
/** The tempo of the last taps: 60 s over the average interval between the first and last kept tap (the
 *  looper engine's average), rounded and held in 40-240. Null with fewer than two taps. */
export function tapTempoBpm(taps) {
  const list = (Array.isArray(taps) ? taps : []).filter(Number.isFinite);
  if (list.length < 2) return null;
  const spanMs = list[list.length - 1] - list[0];
  if (!(spanMs > 0)) return null;
  return clampBpm(60000 * (list.length - 1) / spanMs);
}

/** The beats that sound before `untilTime`, starting at `nextTime` on beat `beat` (0 is beat 1, the accent):
 *  [{ time, beat, accent }] plus where the next beat after them falls. Pure: the state passed in is not
 *  changed, so the scheduler calls it on every tick with the state it keeps. Times are AudioContext seconds. */
export function nextBeatTimes({ bpm, beatsPerBar = DEFAULT_BEATS, nextTime, beat = 0, untilTime } = {}) {
  const beats = clampBeats(beatsPerBar), interval = beatIntervalSeconds(bpm);
  let time = Number(nextTime), b = ((Math.trunc(Number(beat) || 0) % beats) + beats) % beats;
  const list = [], until = Number(untilTime);
  if (!Number.isFinite(time) || !Number.isFinite(until)) return { beats: list, nextTime: time, beat: b };
  while (time < until) { list.push({ time, beat: b, accent: b === 0 }); time += interval; b = (b + 1) % beats; }
  return { beats: list, nextTime: time, beat: b };
}

/** Whether an AudioContext (or its class) can be sent to a chosen output device with setSinkId(). */
export function supportsSinkId(target) { return !!target && typeof target.setSinkId === 'function'; }

// The scheduler: it owns the AudioContext, the look-ahead timer and the clicks already written. Settings
// changed while it runs take hold from the next beat it schedules; the clicks written in the look-ahead
// window (an eighth of a second) keep the tempo they were written with, which keeps the beat unbroken.
export class MetronomeScheduler {
  /** createContext(sinkId) -> an AudioContext (the browser's by default; the tests pass a fake). */
  constructor({ settings = {}, sinkId = '', createContext = null, lookAheadSeconds = LOOK_AHEAD_SECONDS, scheduleIntervalMs = SCHEDULE_INTERVAL_MS } = {}) {
    this.settings = normalizeSettings(settings);
    this.sinkId = sinkId || '';
    this._createContext = createContext;
    this.lookAheadSeconds = Number(lookAheadSeconds) > 0 ? Number(lookAheadSeconds) : LOOK_AHEAD_SECONDS;
    this.scheduleIntervalMs = Number(scheduleIntervalMs) > 0 ? Number(scheduleIntervalMs) : SCHEDULE_INTERVAL_MS;
    this.ctx = null; this.output = null; this.running = false;
    this.nextTime = 0; this.beat = 0; this.taps = [];
    this._visuals = []; this._voices = new Set(); this._timer = null;
  }
  /** Merge a partial change ({ bpm } / { beats } or { beatsPerBar } / { volume } / { accent }), clamped. */
  setSettings(partial = {}) {
    const merged = { ...this.settings };
    if (partial.bpm !== undefined) merged.bpm = partial.bpm;
    if (partial.beats !== undefined || partial.beatsPerBar !== undefined) merged.beats = partial.beats ?? partial.beatsPerBar;
    if (partial.volume !== undefined || partial.clickGain !== undefined) merged.volume = partial.volume ?? partial.clickGain;
    if (partial.accent !== undefined) merged.accent = partial.accent;
    this.settings = normalizeSettings(merged);
    this.beat = ((this.beat % this.settings.beats) + this.settings.beats) % this.settings.beats;
    try { if (this.output) this.output.gain.value = this.settings.volume; } catch { /* a closed context */ }
    return this.settings;
  }
  /** One TAP press (atMs in performance.now() milliseconds): sets the tempo and returns it, or null after one tap. */
  tap(atMs) {
    this.taps = addTap(this.taps, atMs);
    const bpm = tapTempoBpm(this.taps);
    if (bpm !== null) this.setSettings({ bpm });
    return bpm;
  }
  /** Choose the output device ('' is the browser default): applied at once when the context exists, else at
   *  Start. False only when a context exists and cannot be sent elsewhere. */
  async setSinkId(sinkId) {
    this.sinkId = sinkId || '';
    if (!this.ctx) return true;
    if (!supportsSinkId(this.ctx)) return false;
    await this.ctx.setSinkId(this.sinkId);
    return true;
  }
  async start() {
    if (this.running) return true;
    const ctx = await this._ensureContext();
    if ((ctx.state === 'suspended' || ctx.state === 'interrupted') && ctx.resume) await ctx.resume();
    this.nextTime = ctx.currentTime + 0.08;      // the first click lands just after Start, on beat 1
    this.beat = 0; this._visuals.length = 0;
    this.running = true;
    this.scheduleAhead();                        // the first beat is written now, on the audio clock
    this._timer = setInterval(() => this.scheduleAhead(), this.scheduleIntervalMs);
    return true;
  }
  stop() {
    this.running = false;
    if (this._timer) { clearInterval(this._timer); this._timer = null; }
    this._visuals.length = 0;
    for (const osc of this._voices) { try { osc.stop(); } catch { /* already ended */ } try { osc.disconnect?.(); } catch { /* ended */ } }
    this._voices.clear();
  }
  /** Write every click that falls inside the look-ahead window from now (AudioContext.currentTime). */
  scheduleAhead() {
    if (!this.running || !this.ctx) return [];
    const out = nextBeatTimes({
      bpm: this.settings.bpm, beatsPerBar: this.settings.beats,
      nextTime: this.nextTime, beat: this.beat, untilTime: this.ctx.currentTime + this.lookAheadSeconds,
    });
    for (const b of out.beats) { this._click(b.time, b.beat); this._visuals.push(b); }
    this.nextTime = out.nextTime; this.beat = out.beat;
    return out.beats;
  }
  /** The beat the eye should show now (its click time has been reached), or null. Beats passed while the
   *  page was hidden are skipped: only the latest due beat is returned. */
  takeDueBeat(atTime = this.ctx ? this.ctx.currentTime : NaN) {
    const t = Number(atTime);
    if (!Number.isFinite(t)) return null;
    let due = null;
    while (this._visuals.length && this._visuals[0].time <= t) due = this._visuals.shift();
    return due;
  }
  async _ensureContext() {
    if (this.ctx) return this.ctx;
    let ctx;
    if (this._createContext) ctx = this._createContext(this.sinkId);
    else {
      const AC = globalThis.AudioContext || globalThis.webkitAudioContext;
      if (!AC) throw new Error('This browser has no Web Audio. Use Chrome or Edge on a computer.');
      try { ctx = this.sinkId ? new AC({ latencyHint: 'interactive', sinkId: this.sinkId }) : new AC({ latencyHint: 'interactive' }); }
      catch { ctx = new AC({ latencyHint: 'interactive' }); if (this.sinkId && supportsSinkId(ctx)) await ctx.setSinkId(this.sinkId); }
    }
    this.ctx = ctx;
    this.output = ctx.createGain();
    this.output.gain.value = this.settings.volume;
    this.output.connect(ctx.destination);
    return ctx;
  }
  /** One click at an exact audio time: a short oscillator burst with a fast exponential envelope, through
   *  the volume gain to the (possibly chosen) output. */
  _click(time, beat) {
    const ctx = this.ctx, osc = ctx.createOscillator(), gain = ctx.createGain();
    osc.type = 'sine';
    osc.frequency.value = clickFrequencyForBeat(beat, this.settings.accent);
    gain.gain.setValueAtTime(1, time);
    gain.gain.exponentialRampToValueAtTime(0.001, time + CLICK_SECONDS);
    osc.connect(gain); gain.connect(this.output);
    osc.start(time); osc.stop(time + CLICK_SECONDS + 0.01);
    this._voices.add(osc);
    osc.onended = () => { this._voices.delete(osc); try { gain.disconnect(); } catch { /* ended */ } };
  }
}