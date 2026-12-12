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

// ---- drum loops: the loop's own tempo and how it follows the metronome (the page is metronome_view.js) ----
export const LOOP_BPM_MIN = 30, LOOP_BPM_MAX = 300;
export const LOOP_RATE_MIN = 0.75, LOOP_RATE_MAX = 1.33;   // "Follow the BPM" never pitches a loop further than this
export const LOOP_MODE_FOLLOW_LOOP = 'follow-loop';       // the metronome BPM becomes the loop's; the loop plays naturally
export const LOOP_MODE_FOLLOW_BPM = 'follow-bpm';         // the loop's playbackRate follows the metronome BPM
export const LOOP_MODES = [LOOP_MODE_FOLLOW_LOOP, LOOP_MODE_FOLLOW_BPM];

export function clampLoopBpm(value) {
  const n = Number(value);
  return Math.round(Math.min(LOOP_BPM_MAX, Math.max(LOOP_BPM_MIN, Number.isFinite(n) ? n : DEFAULT_BPM)));
}
/** The BPM in a file name: a number followed by "BPM" (case-insensitive, "80bpm", "[80 BPM]", "80 BPM Neo Soul").
 *  Null when the name carries no such number. */
export function parseLoopBpm(name) {
  if (name == null) return null;
  const m = String(name).match(/(\d+(?:\.\d+)?)\s*bpm\b/i);
  return m ? clampLoopBpm(Number(m[1])) : null;
}
/** Estimate a loop's tempo from its length: assume a whole number of 4/4 bars (beatsPerBar beats a bar) at a tempo
 *  between 60 and 200 BPM, and take the bar count whose BPM is closest to 100. Null for an unusable length. */
export function estimateLoopBpm(durationSeconds, beatsPerBar = DEFAULT_BEATS) {
  const duration = Number(durationSeconds), beats = clampBeats(beatsPerBar);
  if (!Number.isFinite(duration) || duration <= 0) return null;
  let best = null, fallback = null;
  for (let bars = 1; bars <= 10000; bars++) {
    const bpm = bars * beats * 60 / duration;
    if (fallback === null || Math.abs(bpm - 100) < Math.abs(fallback - 100)) fallback = bpm;
    if (bpm >= 60 && bpm <= 200 && (best === null || Math.abs(bpm - 100) < Math.abs(best - 100))) best = bpm;
    if (bpm > 200) break;
  }
  const chosen = best ?? fallback;
  return chosen === null ? null : Math.round(Math.min(200, Math.max(60, chosen)));
}
/** A loop's tempo: the name's BPM when it has one, else the estimate from its length, else 100.
 *  { bpm, source: 'name' | 'length' | 'default', bars } (bars only for an estimate). */
export function guessLoopBpm(name, durationSeconds, beatsPerBar = DEFAULT_BEATS) {
  const fromName = parseLoopBpm(name);
  if (fromName !== null) return { bpm: fromName, source: 'name', bars: null };
  const estimated = estimateLoopBpm(durationSeconds, beatsPerBar);
  if (estimated !== null) {
    const duration = Number(durationSeconds), beats = clampBeats(beatsPerBar);
    return { bpm: estimated, source: 'length', bars: Math.max(1, Math.round(estimated * duration / (beats * 60))) };
  }
  return { bpm: DEFAULT_BPM, source: 'default', bars: null };
}
/** "Follow the BPM": playbackRate = metronome BPM / loop BPM, held inside 0.75..1.33 (the pitch change is small). */
export function loopPlaybackRate(metronomeBpm, loopBpm) {
  const loop = clampLoopBpm(loopBpm), metro = Number(metronomeBpm);
  const raw = Number.isFinite(metro) && metro > 0 ? metro / loop : 1;
  return Math.min(LOOP_RATE_MAX, Math.max(LOOP_RATE_MIN, raw));
}
/** How long one pass of a loop lasts at a playback rate: its natural length divided by the rate. */
export function loopCycleSeconds(durationSeconds, playbackRate) {
  const duration = Number(durationSeconds), rate = Number(playbackRate);
  if (!Number.isFinite(duration) || duration <= 0) return null;
  const r = Number.isFinite(rate) && rate > 0 ? Math.min(LOOP_RATE_MAX, Math.max(LOOP_RATE_MIN, rate)) : 1;
  return duration / r;
}
/** A loop's timing at a metronome tempo: { mode, rate, rawRate, clamped, cycleSeconds }. In "follow-loop" the
 *  rate is 1 (the metronome takes the loop's BPM instead); in "follow-bpm" the rate follows the tempo, clamped. */
export function effectiveLoopTiming({ mode, metronomeBpm, loopBpm, durationSeconds } = {}) {
  const m = mode === LOOP_MODE_FOLLOW_BPM ? LOOP_MODE_FOLLOW_BPM : LOOP_MODE_FOLLOW_LOOP;
  const rawRate = m === LOOP_MODE_FOLLOW_BPM ? Number(metronomeBpm) / clampLoopBpm(loopBpm) : 1;
  const rate = m === LOOP_MODE_FOLLOW_BPM ? loopPlaybackRate(metronomeBpm, loopBpm) : 1;
  return {
    mode: m, rate, rawRate: Number.isFinite(rawRate) ? rawRate : 1,
    clamped: rate !== rawRate, cycleSeconds: loopCycleSeconds(durationSeconds, rate),
  };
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
    this.loop = null; this.loopGain = null; this.clickOn = true;
    this._loopVoices = new Map(); this._nextLoopTime = 0;
  }
  /** Merge a partial change ({ bpm } / { beats } or { beatsPerBar } / { volume } / { accent }), clamped. */
  setSettings(partial = {}) {
    const merged = { ...this.settings };
    if (partial.bpm !== undefined) merged.bpm = partial.bpm;
    if (partial.beats !== undefined || partial.beatsPerBar !== undefined) merged.beats = partial.beats ?? partial.beatsPerBar;
    if (partial.volume !== undefined || partial.clickGain !== undefined) merged.volume = partial.volume ?? partial.clickGain;
    if (partial.accent !== undefined) merged.accent = partial.accent;
    this.settings = normalizeSettings(merged);
    // "Follow the loop": the tempo is the loop's own, so a BPM change does not move it (the page shows it snapped back).
    if (this.loop?.mode === LOOP_MODE_FOLLOW_LOOP) this.settings = { ...this.settings, bpm: clampBpm(this.loop.bpm) };
    this.beat = ((this.beat % this.settings.beats) + this.settings.beats) % this.settings.beats;
    try { if (this.output) this.output.gain.value = this.settings.volume; } catch { /* a closed context */ }
    // "Follow the BPM": the next repeat is re-timed onto the new tempo's beat 1 (see _realignLoopBar).
    if (this.loop?.mode === LOOP_MODE_FOLLOW_BPM && this.running) this._realignLoopBar();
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
    this._nextLoopTime = this.nextTime;          // and a loop, when one is set, starts on that same beat 1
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
    this._stopLoopVoices();
  }
  /** Write every click that falls inside the look-ahead window from now (AudioContext.currentTime). */
  scheduleAhead() {
    if (!this.running || !this.ctx) return [];
    const out = nextBeatTimes({
      bpm: this.settings.bpm, beatsPerBar: this.settings.beats,
      nextTime: this.nextTime, beat: this.beat, untilTime: this.ctx.currentTime + this.lookAheadSeconds,
    });
    for (const b of out.beats) { if (this.clickOn) this._click(b.time, b.beat); this._visuals.push(b); }
    this.nextTime = out.nextTime; this.beat = out.beat;
    this._scheduleLoopAhead();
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
    this.loopGain = ctx.createGain();          // the loop's own volume, straight to the (possibly chosen) output
    this.loopGain.gain.value = this.loop ? this.loop.volume : 0.8;
    this.loopGain.connect(ctx.destination);
    return ctx;
  }
  /** The context, created (and resumed) if needed: the page decodes a loop on it before wiring it in. */
  async ensureContext() {
    const ctx = await this._ensureContext();
    if ((ctx.state === 'suspended' || ctx.state === 'interrupted') && ctx.resume) await ctx.resume();
    return ctx;
  }
  /** Hear the clicks or not (the loop keeps playing either way; the beat dots still show). */
  setClickOn(on) {
    this.clickOn = !!on;
    if (this.loop) this.loop.clickOn = this.clickOn;
    return this.clickOn;
  }
  /** Set (or, with null, clear) the drum loop: { buffer, bpm, mode, volume, clickOn }. In 'follow-loop' the
   *  metronome BPM becomes the loop's. While running, the loop starts on the next beat 1 (any repeat already
   *  sounding stops). Buffer is an AudioBuffer (stereo kept as decoded); its duration is one natural pass. */
  setLoop(loop) {
    if (!loop?.buffer || !(Number(loop.buffer.duration) > 0)) return this._clearLoop();
    this._stopLoopVoices();
    this.loop = {
      buffer: loop.buffer, bpm: clampLoopBpm(loop.bpm),
      mode: loop.mode === LOOP_MODE_FOLLOW_BPM ? LOOP_MODE_FOLLOW_BPM : LOOP_MODE_FOLLOW_LOOP,
      volume: loop.volume === undefined ? 0.8 : clampVolume(loop.volume),
      clickOn: loop.clickOn === undefined ? this.clickOn : !!loop.clickOn,
    };
    this.clickOn = this.loop.clickOn;
    try { if (this.loopGain) this.loopGain.gain.value = this.loop.volume; } catch { /* a closed context */ }
    if (this.loop.mode === LOOP_MODE_FOLLOW_LOOP) this.setSettings({ bpm: this.loop.bpm });
    if (this.running) {
      this._nextLoopTime = this._nextBeatOneTime();
      this.scheduleAhead();
    }
    return this.loop;
  }
  /** Change the loop's bpm / mode / volume / clickOn in place. A bpm or mode change while running re-times the
   *  next repeat onto the new tempo's beat 1; volume and the click toggle take hold at once. */
  updateLoop(partial = {}) {
    if (!this.loop) return partial.buffer ? this.setLoop(partial) : null;
    const prev = { bpm: this.loop.bpm, mode: this.loop.mode };
    if (partial.bpm !== undefined) this.loop.bpm = clampLoopBpm(partial.bpm);
    if (partial.mode !== undefined) this.loop.mode = partial.mode === LOOP_MODE_FOLLOW_BPM ? LOOP_MODE_FOLLOW_BPM : LOOP_MODE_FOLLOW_LOOP;
    if (partial.volume !== undefined) {
      this.loop.volume = clampVolume(partial.volume);
      try { if (this.loopGain) this.loopGain.gain.value = this.loop.volume; } catch { /* a closed context */ }
    }
    if (partial.clickOn !== undefined) this.setClickOn(partial.clickOn);
    if (this.loop.mode === LOOP_MODE_FOLLOW_LOOP && this.loop.bpm !== prev.bpm) this.setSettings({ bpm: this.loop.bpm });
    const timingChanged = this.loop.bpm !== prev.bpm || this.loop.mode !== prev.mode;
    if (timingChanged && this.running) this._realignLoopBar();
    return this.loop;
  }
  _clearLoop() {
    this.loop = null;
    this._stopLoopVoices();
    this._nextLoopTime = 0;
    return null;
  }
  _loopTiming() {
    return this.loop ? effectiveLoopTiming({
      mode: this.loop.mode, metronomeBpm: this.settings.bpm,
      loopBpm: this.loop.bpm, durationSeconds: this.loop.buffer.duration,
    }) : null;
  }
  /** The first beat-1 time on the click grid from the next unscheduled beat (not in the past). */
  _nextBeatOneTime() {
    const beats = this.settings.beats, interval = beatIntervalSeconds(this.settings.bpm);
    let t = Number(this.nextTime), b = ((Math.trunc(Number(this.beat) || 0) % beats) + beats) % beats;
    if (!Number.isFinite(t)) return this.ctx ? this.ctx.currentTime + 0.08 : 0;
    while (b !== 0) { t += interval; b = (b + 1) % beats; }
    if (this.ctx) { const bar = interval * beats, min = this.ctx.currentTime + 0.05; while (t < min) t += bar; }
    return t;
  }
  /** The first beat-1 time on the current click grid at or after a given time. */
  _beatOneAtOrAfter(time) {
    const bar = beatIntervalSeconds(this.settings.bpm) * this.settings.beats;
    let t = this._nextBeatOneTime();
    if (!(bar > 0)) return t;
    while (t < Number(time) - 1e-9) t += bar;
    return t;
  }
  _stopLoopVoices() {
    for (const src of this._loopVoices.keys()) {
      try { src.stop(); } catch { /* already ended */ }
      try { src.disconnect?.(); } catch { /* ended */ }
    }
    this._loopVoices.clear();
  }
  /** Stop repeats that have not started yet (the one sounding keeps playing), leaving _nextLoopTime at the
   *  sounding repeat's end (or the earliest stopped repeat, when none is sounding yet). */
  _cancelFutureLoopVoices() {
    if (!this.ctx || !this._loopVoices.size) return this._nextLoopTime;
    let earliest = null;
    for (const [src, info] of [...this._loopVoices]) {
      if (info.time > this.ctx.currentTime) {
        try { src.stop(); } catch { /* already ended */ }
        try { src.disconnect?.(); } catch { /* ended */ }
        this._loopVoices.delete(src);
        if (earliest === null || info.time < earliest) earliest = info.time;
      }
    }
    if (earliest !== null) {
      let end = null;
      for (const info of this._loopVoices.values()) end = end === null ? info.time + info.cycle : Math.max(end, info.time + info.cycle);
      this._nextLoopTime = end ?? earliest;
    }
    return this._nextLoopTime;
  }
  /** After a tempo/mode change while playing: the next repeat starts on the new tempo's next beat 1 at or
   *  after the sounding repeat ends, so clicks and loop stay together from that repeat on (at most a bar
   *  later than the old repeat would have begun; the clicks themselves change tempo at once, as they did). */
  _realignLoopBar() {
    if (!this.running || !this.ctx || !this.loop) return;
    this._cancelFutureLoopVoices();
    this._nextLoopTime = this._beatOneAtOrAfter(this._nextLoopTime);
    this.scheduleAhead();
  }
  /** Write loop repeats on the audio clock, one cycle ahead (like the clicks' look-ahead, a cycle deep):
   *  every repeat starts at the previous repeat's start plus its cycle, with start(when) exact, so repeats
   *  butt together with no gap. The rate is the timing at the moment the repeat is written. */
  _scheduleLoopAhead() {
    if (!this.running || !this.ctx || !this.loop) return [];
    const timing = this._loopTiming(), cycle = timing?.cycleSeconds;
    if (!(cycle > 0)) return [];
    const horizon = this.ctx.currentTime + this.lookAheadSeconds + cycle;
    const written = [];
    let guard = 0;
    while (this._nextLoopTime < horizon && guard++ < 128) {
      const at = this._nextLoopTime;
      this._loopSource(at, timing.rate, cycle);
      written.push(at);
      this._nextLoopTime = at + cycle;
    }
    return written;
  }
  _loopSource(time, rate, cycle) {
    const ctx = this.ctx, src = ctx.createBufferSource();
    src.buffer = this.loop.buffer;
    if (src.playbackRate) src.playbackRate.value = rate;
    src.connect(this.loopGain || this.output);
    src.start(time);
    this._loopVoices.set(src, { time, rate, cycle });
    src.onended = () => {
      this._loopVoices.delete(src);
      try { src.disconnect?.(); } catch { /* ended */ }
    };
    return src;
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
    osc._mtTime = time;
    this._voices.add(osc);
    osc.onended = () => { this._voices.delete(osc); try { gain.disconnect(); } catch { /* ended */ } };
  }
}