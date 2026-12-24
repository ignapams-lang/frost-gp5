// Where the page's own sound goes (the Looper's loops, the Drums page's clicks and loops, the DI riff player): one choice
// for all of them, kept in this browser, so the GP-5 is picked once and every player sends its sound to the pedal's USB
// input (the GP-5 mixes it into its outputs after the effects). Choosing needs AudioContext.setSinkId, which Chrome and
// Edge on a computer have; Firefox, Safari and phone browsers do not, and there the sound follows the system's output.
// The pieces here hold the choice and fill a list; each player applies it to its own AudioContext.
import { GP5_AUDIO, probeAudioInput } from './audio_input.js?v=1.18.44';

export const OUTPUT_KEY = 'frost.audioOutput';
const OLD_METRONOME_KEY = 'frost.metronome';   // the Drums page kept its own output before (sinkId in its settings)

/** Whether the page can send an AudioContext to a chosen output (Chrome and Edge on a computer). */
export const canChooseOutput = (g = globalThis) =>
  typeof g.AudioContext?.prototype?.setSinkId === 'function' || typeof g.webkitAudioContext?.prototype?.setSinkId === 'function';

/** The browser's real outputs: its "default" and "communications" entries only repeat a device, the page offers the
 *  system's output as '' instead. */
export const outputDevices = devices => devices.filter(d => d.kind === 'audiooutput' && d.deviceId && !/^(default|communications)$/.test(d.deviceId));
/** The browser hides the devices (and their names) until the page has been allowed to use an audio input once. */
export const namesHidden = devices => !outputDevices(devices).some(d => d.label);
/** The GP-5's output, or '' when it is not there. */
export const gp5Output = devices => outputDevices(devices).find(d => GP5_AUDIO.test(d.label))?.deviceId || '';

/** The output a list ends on: the saved one while it is plugged in, else the system's (''). The saved choice is kept,
 *  so the GP-5 is picked again when it comes back. */
export const outputChoice = (devices, saved) => outputDevices(devices).some(d => d.deviceId === saved) ? saved : '';

/** The one choice, shared by every player. subscribe(fn) calls fn(id) on each change. */
export class OutputChoice {
  constructor(storage = globalThis.localStorage) {
    this.storage = storage; this.fns = new Set(); this.id = '';
    try {
      const own = storage?.getItem(OUTPUT_KEY);
      if (own !== null && own !== undefined) this.id = own;
      else { const old = JSON.parse(storage?.getItem(OLD_METRONOME_KEY) || '{}').sinkId; if (typeof old === 'string') this.id = old; }
    } catch { this.id = ''; }
  }
  set(id) {
    id = typeof id === 'string' ? id : '';
    if (id === this.id) return;
    this.id = id;
    try { this.storage?.setItem(OUTPUT_KEY, id); } catch { /* private mode: kept for this visit */ }
    for (const fn of this.fns) fn(id);
  }
  subscribe(fn) { this.fns.add(fn); return () => this.fns.delete(fn); }
}
export const audioOutput = new OutputChoice();

/** Fill a select: the system's output first, then every output; it shows `saved` while that device is plugged in. */
export function fillOutputSelect(sel, devices, saved) {
  const outs = outputDevices(devices);
  sel.replaceChildren(new Option('System output', ''), ...outs.map((d, i) => new Option(d.label || `Output ${i + 1}`, d.deviceId)));
  sel.value = outputChoice(devices, saved);
  return sel.value;
}

/** Which kind of browser this is, for the words when it cannot choose. */
export function browserKind(n = globalThis.navigator) {
  const ua = n?.userAgent || '';
  if (/iPhone|iPad|iPod/.test(ua) || (/Macintosh/.test(ua) && n.maxTouchPoints > 1)) return 'ios';
  if (/Android/.test(ua)) return 'android';
  if (/Firefox\//.test(ua)) return 'firefox';
  if (/Safari\//.test(ua) && !/Chrome\/|Chromium\/|Edg\//.test(ua)) return 'safari';
  return 'other';
}
/** Which system's sound settings to describe. */
export function systemKind(n = globalThis.navigator) {
  const ua = n?.userAgent || '';
  return /Windows/.test(ua) ? 'windows' : /Macintosh|Mac OS X/.test(ua) ? 'mac' : /Linux|X11/.test(ua) ? 'linux' : 'other';
}
/** Where to make the GP-5 the computer's output, when the page cannot choose it. */
export function systemOutputStep(system) {
  return system === 'windows' ? 'Windows: Settings → System → Sound → Output, choose GP-5 Open FW (or the speaker icon on the taskbar).'
    : system === 'mac' ? 'Mac: System Settings → Sound → Output, choose GP-5 Open FW (or Option-click the volume icon in the menu bar).'
    : system === 'linux' ? 'Linux: the sound settings (or pavucontrol) → Output, choose GP-5 Open FW.'
    : 'In the computer\'s sound settings, choose GP-5 Open FW as the output.';
}
/** One line for a player when this browser cannot choose the output. */
export function noChoiceLine(n = globalThis.navigator) {
  const kind = browserKind(n);
  return kind === 'firefox' ? 'Firefox cannot choose the output here: the sound follows the system\'s. Make the GP-5 the system\'s output, or use Chrome or Edge.'
    : kind === 'safari' ? 'Safari cannot choose the output here: the sound follows the system\'s. Make the GP-5 the system\'s output, or use Chrome or Edge.'
    : kind === 'ios' || kind === 'android' ? 'On a phone the sound follows the phone\'s output: plug the phone into the GP-5 and it plays through the pedal.'
    : 'This browser cannot choose the output here: the sound follows the system\'s. Make the GP-5 the system\'s output, or use Chrome or Edge.';
}

/** A compact output picker for a player: a list (where the browser can choose), a button that names the devices when
 *  the browser hides them, or the line that says what to do instead. It reads and sets the shared choice. */
export function mountOutputPicker(row, { choice = audioOutput, toast, mediaDevices = globalThis.navigator?.mediaDevices, canChoose = canChooseOutput(), nav = globalThis.navigator } = {}) {
  const pick = document.createElement('span'), sel = document.createElement('select'), find = document.createElement('button'), note = document.createElement('span');
  pick.className = 'outpick';
  find.type = 'button'; find.className = 'btn ghost small outfind'; find.textContent = 'Find the GP-5';
  find.title = 'The browser names the audio devices once the page may use an audio input: it asks once.';
  note.className = 'micro outnote';
  pick.append(sel, find); row.append(pick);
  if (!canChoose || !mediaDevices?.enumerateDevices) {
    note.textContent = noChoiceLine(nav); pick.replaceWith(note); row.classList.add('nochoice');
    return { refresh: async () => {}, sel, note };
  }
  let devices = [];
  const show = () => {
    fillOutputSelect(sel, devices, choice.id);
    find.hidden = !namesHidden(devices);
    sel.title = GP5_AUDIO.test(sel.selectedOptions[0]?.textContent || '') ? 'The sound plays through the GP-5.' : '';
  };
  const refresh = async () => { try { devices = await mediaDevices.enumerateDevices(); } catch { devices = []; } show(); };
  sel.onchange = () => { choice.set(sel.value); show(); };
  find.onclick = async () => {
    try {
      await probeAudioInput(); await refresh();
      const gp5 = gp5Output(devices);
      if (gp5) { choice.set(gp5); show(); } else toast?.('No GP-5 among the outputs. Plug it in by USB with a data cable and try again.', 'bad');
    } catch { toast?.('The browser did not allow the audio input, so it keeps the device names hidden. Allow the microphone for this page and try again.', 'bad'); }
  };
  choice.subscribe(() => show());
  try { mediaDevices.addEventListener?.('devicechange', refresh); } catch { /* unsupported */ }
  refresh();
  return { refresh, sel, note };
}
