// One global tempo for the whole web app (Metronome, Looper and Editor): one BPM, remembered in this
// browser, with subscribe/notify so a change in one page updates the others live. The range is the pedal
// tap tempo's: 30..300 BPM is a tap every 2000..200 ms (60000/BPM), the interval the firmware accepts.
//
// "Send to pedal" is an option here too (off by default, remembered): the app attaches one sender with
// attachPedalTapSender(), which reuses the pedal's already-open MIDI output (app.js passes
// state.pedal.out while a real pedal is connected, and null in the demo or with nothing connected).
// No second MIDI connection is ever opened, and nothing is sent while the option is off or no pedal
// is there. Each tempo change is debounced (~400 ms after the last change) and then sent as two taps
// (CC 85 = 127 on channel 1, the Frost tap-tempo command) spaced exactly 60000/BPM ms apart: the
// firmware's global tap sets every delay TIME and modulation RATE of the current chain to one TAP NOTE.
export const TEMPO_MIN = 30, TEMPO_MAX = 300, TEMPO_DEFAULT = 100;
export const TEMPO_KEY = 'frost.tempo';
export const SEND_TO_PEDAL_KEY = 'frost.tempo.sendToPedal';
export const TAP_RESET_MS = 2000, TAP_KEEP = 5;
export const PEDAL_TAP_DEBOUNCE_MS = 400;
export const PEDAL_TAP_CC = 85, PEDAL_TAP_MESSAGE = [0xB0, PEDAL_TAP_CC, 127];   // channel 1, value 127 acts

export function clampTempoBpm(value) {
  if (value == null || (typeof value === 'string' && !value.trim())) return TEMPO_DEFAULT;
  const n = Number(value);
  return Math.round(Math.min(TEMPO_MAX, Math.max(TEMPO_MIN, Number.isFinite(n) ? n : TEMPO_DEFAULT)));
}
/** One tap (times in ms, as performance.now() gives): a new array holding the last TAP_KEEP taps; a gap
 *  over TAP_RESET_MS since the previous tap starts over. The input array is not changed. */
export function addTempoTap(taps, atMs) {
  const list = (Array.isArray(taps) ? taps : []).filter(Number.isFinite);
  const at = Number(atMs);
  if (!Number.isFinite(at)) return list.slice(-TAP_KEEP);
  const kept = list.length && at - list[list.length - 1] > TAP_RESET_MS ? [] : list;
  return [...kept, at].slice(-TAP_KEEP);
}
/** The tempo of the last taps: 60000 ms over the average interval between the first and last kept tap,
 *  rounded and held in 30..300. Null with fewer than two taps. */
export function tempoTapBpm(taps) {
  const list = (Array.isArray(taps) ? taps : []).filter(Number.isFinite);
  if (list.length < 2) return null;
  const spanMs = list[list.length - 1] - list[0];
  if (!(spanMs > 0)) return null;
  return clampTempoBpm(60000 * (list.length - 1) / spanMs);
}
/** Milliseconds between two pedal taps at this tempo. */
export function pedalTapIntervalMs(bpm) { return 60000 / clampTempoBpm(bpm); }
/** Whether a tempo can be sent as taps: the taps must be 200..2000 ms apart, which is exactly 30..300 BPM. */
export function canSendPedalTap(bpm) {
  const ms = 60000 / Number(bpm);
  return Number.isFinite(ms) && ms >= 200 && ms <= 2000;
}
/** The two tap messages for a tempo, or [] when the tempo is outside the pedal's tap range. */
export function pedalTapMessages(bpm) {
  return canSendPedalTap(bpm) ? [PEDAL_TAP_MESSAGE.slice(), PEDAL_TAP_MESSAGE.slice()] : [];
}

function storageGet(storage, key) { try { return storage?.getItem?.(key); } catch { return null; } }
function storageSet(storage, key, value) { try { storage?.setItem?.(key, value); } catch { /* private mode */ } }
function defaultStorage() {
  try { return globalThis.localStorage || null; } catch { return null; }
}
/** The BPM a fresh visit starts from: the global tempo if there is one, else the old per-page values. */
function seededBpm(storage) {
  const raw = storageGet(storage, TEMPO_KEY);
  if (raw != null && String(raw).trim() !== '') {
    const n = Number(raw);
    if (Number.isFinite(n)) return clampTempoBpm(n);
    try { const o = JSON.parse(raw); if (o && Number.isFinite(Number(o.bpm))) return clampTempoBpm(o.bpm); } catch { /* fall through */ }
  }
  for (const key of ['frost.metronome', 'frost.looper.tempo']) {
    try {
      const o = JSON.parse(storageGet(storage, key) || '{}');
      if (o && Number.isFinite(Number(o.bpm))) return clampTempoBpm(o.bpm);
    } catch { /* next */ }
  }
  return TEMPO_DEFAULT;
}

/** A tempo store: { bpm, sendToPedal, setBpm, setSendToPedal, tap, subscribe, subscribeSend }.
 *  storage is a localStorage-like object (or null); setBpm clamps to 30..300, remembers the value and
 *  notifies subscribers only when it actually changes. tap(atMs) applies the tap-tempo average. */
export function createTempoStore({ storage = defaultStorage(), initialBpm = null, initialSendToPedal = null } = {}) {
  let bpm = clampTempoBpm(initialBpm ?? seededBpm(storage));
  let sendToPedal = initialSendToPedal ?? (storageGet(storage, SEND_TO_PEDAL_KEY) === '1' || storageGet(storage, SEND_TO_PEDAL_KEY) === 'true');
  let taps = [];
  const bpmListeners = new Set(), sendListeners = new Set();
  const store = {
    get bpm() { return bpm; },
    get sendToPedal() { return !!sendToPedal; },
    setBpm(value) {
      const next = clampTempoBpm(value);
      if (next === bpm) return bpm;
      bpm = next;
      storageSet(storage, TEMPO_KEY, String(bpm));
      for (const fn of [...bpmListeners]) { try { fn(bpm, store); } catch { /* a listener went away */ } }
      return bpm;
    },
    setSendToPedal(on) {
      const next = !!on;
      if (next === sendToPedal) return sendToPedal;
      sendToPedal = next;
      storageSet(storage, SEND_TO_PEDAL_KEY, next ? '1' : '0');
      for (const fn of [...sendListeners]) { try { fn(sendToPedal, store); } catch { /* a listener went away */ } }
      return sendToPedal;
    },
    /** One TAP press: sets the tempo and returns it, or null after one tap (the metronome's rule). */
    tap(atMs) {
      taps = addTempoTap(taps, atMs);
      const next = tempoTapBpm(taps);
      return next === null ? null : store.setBpm(next);
    },
    get taps() { return taps.slice(); },
    subscribe(fn) { bpmListeners.add(fn); return () => bpmListeners.delete(fn); },
    subscribeSend(fn) { sendListeners.add(fn); return () => sendListeners.delete(fn); },
  };
  return store;
}

/** The app-wide tempo: every page reads and writes this one instance. Page modules import it directly;
 *  app.js additionally attaches the pedal sender below to it, once. */
export const tempo = createTempoStore();

/** Send the global tempo to the pedal as two taps, debounced after the last change.
 *  getOutput() -> the pedal's MIDIOutput or null (app.js: the connected pedal's own output, null in the
 *  demo and with nothing connected). Nothing is sent while sendToPedal is off or getOutput() is null;
 *  the second tap is spaced exactly 60000/BPM ms after the first. Returns { flush, dispose }. */
export function attachPedalTapSender(store, getOutput, {
  debounceMs = PEDAL_TAP_DEBOUNCE_MS,
  setTimeoutFn = (fn, ms) => setTimeout(fn, ms),
  clearTimeoutFn = id => clearTimeout(id),
} = {}) {
  let debounce = null, second = null, disposed = false;
  const cancelSecond = () => { if (second !== null) { clearTimeoutFn(second); second = null; } };
  const sendPair = () => {
    debounce = null;
    if (disposed || !store.sendToPedal) return;
    const bpm = store.bpm;
    if (!canSendPedalTap(bpm)) return;
    let out = null;
    try { out = getOutput?.(); } catch { out = null; }
    if (!out || typeof out.send !== 'function') return;
    try { out.send(PEDAL_TAP_MESSAGE.slice()); } catch { return; }   // the pedal went away
    const fresh = out;
    cancelSecond();
    second = setTimeoutFn(() => {
      second = null;
      if (disposed || !store.sendToPedal) return;
      try { fresh.send(PEDAL_TAP_MESSAGE.slice()); } catch { /* gone */ }
    }, pedalTapIntervalMs(bpm));
  };
  const schedule = () => {
    if (disposed) return;
    cancelSecond();
    if (debounce !== null) clearTimeoutFn(debounce);
    debounce = setTimeoutFn(sendPair, debounceMs);
  };
  const offBpm = store.subscribe(() => schedule());
  const offSend = store.subscribeSend(on => { if (on) schedule(); else { if (debounce !== null) { clearTimeoutFn(debounce); debounce = null; } cancelSecond(); } });
  return {
    /** Send the current tempo now (still respecting the option and a connected pedal), skipping the debounce. */
    flush() { if (debounce !== null) { clearTimeoutFn(debounce); debounce = null; } sendPair(); },
    dispose() {
      disposed = true;
      if (debounce !== null) clearTimeoutFn(debounce); debounce = null;
      cancelSecond();
      offBpm?.(); offSend?.();
    },
  };
}
