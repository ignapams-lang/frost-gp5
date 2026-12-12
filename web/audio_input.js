// The GP-5 as the computer's USB audio device, shared by the Looper and the tuner pedal: which input (or output)
// a page offers, the raw (no echo cancellation, no gain) stream both ask for, and what to say when the browser will
// not open it. The Looper's device lists and start/stop flow are the originals; this only holds the pieces they and
// the Tuner have in common, so the two cannot drift apart on which device is picked or how it is asked for.

/** The GP-5 by USB, as an audio device label names it. */
export const GP5_AUDIO = /GP-5|Open FW|OpenGP5/i;
/** The stream the GP-5 is asked for: the guitar as it is, stereo, nothing cleaned up (cleaned-up pitch reads wrong). */
export const RAW_AUDIO = { echoCancellation: false, noiseSuppression: false, autoGainControl: false, channelCount: 2 };

/** What to do when the audio does not start, in words (the browser's own messages say little). */
export function audioError(e, { again = 'Start audio', where = 'AUDIO' } = {}) {
  return e?.name === 'NotAllowedError' ? `The browser blocked the audio input. Allow the microphone for this page (the icon at the left of the address bar, and Windows Settings → Privacy → Microphone), then choose ${again} again.`
    : e?.name === 'NotFoundError' || e?.name === 'OverconstrainedError' ? `The chosen audio input is not there. Plug the GP-5 in by USB, choose it in ${where}, then ${again} again.`
    : e?.name === 'NotReadableError' ? `Another program is using the audio input. Close it (DAW, Valeton Suite), then ${again} again.`
    : e?.message || String(e);
}

/** The device a list should end up on: the one already chosen when it is still there, else the GP-5, else the first. */
export function deviceChoice(devices, kind, keep = '') {
  const list = devices.filter(d => d.kind === kind);
  return keep && list.some(d => d.deviceId === keep) ? keep : (list.find(d => GP5_AUDIO.test(d.label))?.deviceId || list[0]?.deviceId || '');
}

/** The GP-5's own input, or '' when it is not there (the tuner never falls back to another microphone). The browser's
 *  "default" and "communications" entries repeat a device: the device itself comes first. */
export function gp5Input(devices) {
  const mine = devices.filter(d => d.kind === 'audioinput' && GP5_AUDIO.test(d.label));
  return (mine.find(d => !/^(default|communications)$/.test(d.deviceId)) || mine[0])?.deviceId || '';
}

/** Fill a device select from enumerated devices, keeping its choice where it can (see deviceChoice). */
export function fillDeviceSelect(sel, devices, kind) {
  const list = devices.filter(d => d.kind === kind);
  sel.replaceChildren(...list.map(d => new Option(d.label || d.deviceId, d.deviceId)));
  sel.value = deviceChoice(devices, kind, sel.value);
}

/** Every audio device the browser will name (labels stay empty until a stream has been allowed once). */
export function listAudioDevices() {
  return navigator.mediaDevices.enumerateDevices();
}

/** Open the input once, silently, so the browser names the devices (and the page can then list and choose them). */
export async function probeAudioInput() {
  const s = await navigator.mediaDevices.getUserMedia({ audio: RAW_AUDIO });
  s.getTracks().forEach(t => t.stop());
}
