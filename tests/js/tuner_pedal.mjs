// The tuner pedal (web/tuner_view.js): it listens to the GP-5's input only, gives it back when it stops, and a stop
// while the input is still opening wins.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
const version = readFileSync(new URL('../../web/app.js', import.meta.url), 'utf8').match(/export const VERSION = '([^']+)'/)[1];
let devices = [], asked = [], open = 0, hold = null;
const media = { enumerateDevices: async () => devices, getUserMedia: async o => { asked.push(o.audio.deviceId?.exact ?? 'any'); if (hold) await hold; open++; return { getTracks: () => [{ stop: () => { open--; } }], getAudioTracks: () => [{ getSettings: () => ({ sampleRate: 44100 }) }] }; } };
Object.defineProperty(globalThis, 'navigator', { value: { mediaDevices: media }, configurable: true });
const node = () => ({ connect() {}, disconnect() {}, gain: {}, getFloatTimeDomainData() {} });
globalThis.AudioContext = class { sampleRate = 44100; createMediaStreamSource = node; createAnalyser = node; createGain = node; destination = {}; async resume() {} async close() {} };
const { TunerPedal, clampRef, screenArt } = await import(`../../web/tuner_view.js?v=${version}`);
const said = [], t = new TunerPedal({ toast: text => said.push(text) });
const mic = { kind: 'audioinput', deviceId: 'mic', label: 'USB microphone' }, gp5 = { kind: 'audioinput', deviceId: 'gp5', label: 'GP-5' };
devices = [mic, gp5]; await t.start();
assert.deepEqual(asked, ['gp5']); assert.equal(t.on, true); assert.equal(open, 1);
t.stop(); assert.equal(t.on, false); assert.equal(open, 0);
// no GP-5: the probe closes again, no other microphone is kept, and the page says why
devices = [mic]; asked = []; await t.start();
assert.deepEqual(asked, ['any']); assert.equal(open, 0); assert.equal(t.on, false); assert.match(said.pop(), /GP-5 audio input is not there/);
// stopped while the input opens
devices = [gp5]; let go; hold = new Promise(r => { go = r; }); const starting = t.start(); t.stop(); go(); await starting; hold = null;
assert.equal(open, 0); assert.equal(t.on, false); assert.equal(said.length, 0);
assert.ok(screenArt('PLAY', 110).includes('#3cf0b4') && !screenArt('PLAY', null).includes('#ff5a4d') && screenArt('PLAY', 113).includes('#ff5a4d'), 'green in tune, red far off');
// the A4 reference: 425 to 450 Hz as on the pedal, 440 unless one was kept
assert.deepEqual([null, '', 'x', '432', 400, 999].map(clampRef), [440, 440, 440, 432, 425, 450]);
assert.equal(t.ref, 440); t.setRef(432); assert.equal(t.ref, 432); t.setRef(500); assert.equal(t.ref, 450);
assert.ok(screenArt('PLAY', 108, 432).includes('#3cf0b4"') && !screenArt('PLAY', 108, 440).includes('OK') && screenArt('PLAY', 108, 440).includes('#ff5a4d'), '108 Hz is A2 in tune at 432, flat at 440');
console.log('tuner pedal: GP-5 input only, released on stop');
