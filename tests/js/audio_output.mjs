// The website's one audio output (web/audio_output.js) and the guide to backing tracks by cable (web/usb_backing.js):
// which outputs a list offers, the GP-5 found by its name, one saved choice shared by every player (and taken over from
// the Drums page's own), the words where the browser cannot choose, and the DI riff player sent to the chosen output.
import assert from 'node:assert/strict';
import fs from 'node:fs/promises';
const root = new URL('../../web/', import.meta.url);
const app = await fs.readFile(new URL('app.js', root), 'utf8');
const version = app.match(/export const VERSION = '([^']+)'/)[1];
const m = await import(new URL(`audio_output.js?v=${version}`, root));
const { canChooseOutput, outputDevices, namesHidden, gp5Output, outputChoice, OutputChoice, OUTPUT_KEY, browserKind, systemKind, systemOutputStep, noChoiceLine } = m;
const { onPhone } = await import(new URL(`usb_backing.js?v=${version}`, root));
const { DiPlayer } = await import(new URL(`di_player.js?v=${version}`, root));

const dev = (kind, deviceId, label = '') => ({ kind, deviceId, label });
const named = [dev('audioinput', 'mic', 'Microphone'), dev('audiooutput', 'default', 'Default - Speakers'), dev('audiooutput', 'communications', 'Communications - Speakers'),
  dev('audiooutput', 'spk', 'Speakers (Realtek)'), dev('audiooutput', 'gp5', 'Speakers (GP-5 Open FW)')];
const hidden = [dev('audioinput', '', ''), dev('audiooutput', '', '')];   // Chrome before any input was allowed

// Only real outputs: the browser's default and communications entries repeat a device, the page's '' is the system's.
assert.deepEqual(outputDevices(named).map(d => d.deviceId), ['spk', 'gp5']);
assert.equal(gp5Output(named), 'gp5');
assert.equal(gp5Output(named.slice(0, 4)), '', 'no GP-5 plugged in');
assert.equal(namesHidden(named), false);
assert.equal(namesHidden(hidden), true, 'nothing to choose until the names are shown');
assert.equal(outputChoice(named, 'gp5'), 'gp5');
assert.equal(outputChoice(named.slice(0, 4), 'gp5'), '', 'unplugged: the system output, the choice itself is kept');
assert.equal(outputChoice(named, ''), '');

// Choosing needs AudioContext.setSinkId.
assert.equal(canChooseOutput({ AudioContext: class { setSinkId() {} } }), true);
assert.equal(canChooseOutput({ AudioContext: class {} }), false, 'Firefox, Safari');
assert.equal(canChooseOutput({}), false);

// One choice, saved, told to every player; the Drums page's old output is taken over once.
const store = (init = {}) => { const m = new Map(Object.entries(init)); return { getItem: k => (m.has(k) ? m.get(k) : null), setItem: (k, v) => m.set(k, String(v)), m }; };
const s1 = store();
const c1 = new OutputChoice(s1);
assert.equal(c1.id, '');
const heard = [];
c1.subscribe(id => heard.push(id));
c1.set('gp5'); c1.set('gp5'); c1.set('');
assert.deepEqual(heard, ['gp5', ''], 'each change once');
assert.equal(s1.m.get(OUTPUT_KEY), '');
assert.equal(new OutputChoice(store({ [OUTPUT_KEY]: 'gp5' })).id, 'gp5', 'kept for the next visit');
assert.equal(new OutputChoice(store({ 'frost.metronome': JSON.stringify({ bpm: 90, sinkId: 'old' }) })).id, 'old', 'the Drums page\'s output is the starting choice');
assert.equal(new OutputChoice(store({ [OUTPUT_KEY]: '', 'frost.metronome': JSON.stringify({ sinkId: 'old' }) })).id, '', 'once chosen here, the old one is ignored');
assert.equal(new OutputChoice(store({ 'frost.metronome': '{bad' })).id, '');
assert.equal(new OutputChoice(null).id, '');

// Which browser and system, for the words where the page cannot choose.
const ua = s => ({ userAgent: s, maxTouchPoints: 0 });
const FF = ua('Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:133.0) Gecko/20100101 Firefox/133.0');
const SAFARI = ua('Mozilla/5.0 (Macintosh; Intel Mac OS X 14_6) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.1 Safari/605.1.15');
const CHROME = ua('Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0 Safari/537.36');
const IPAD = { userAgent: SAFARI.userAgent, maxTouchPoints: 5 };
const ANDROID = ua('Mozilla/5.0 (Linux; Android 14; Pixel 8) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0 Mobile Safari/537.36');
assert.equal(browserKind(FF), 'firefox');
assert.equal(browserKind(SAFARI), 'safari');
assert.equal(browserKind(CHROME), 'other');
assert.equal(browserKind(IPAD), 'ios', 'an iPad calls itself a Mac');
assert.equal(browserKind(ANDROID), 'android');
assert.equal(systemKind(FF), 'windows'); assert.equal(systemKind(SAFARI), 'mac'); assert.equal(systemKind(CHROME), 'linux');
for (const sys of ['windows', 'mac', 'linux', 'other']) assert.match(systemOutputStep(sys), /GP-5 Open FW/);
assert.match(noChoiceLine(FF), /^Firefox cannot choose/);
assert.match(noChoiceLine(SAFARI), /^Safari cannot choose/);
assert.match(noChoiceLine(ANDROID), /plug the phone into the GP-5/);
assert.match(noChoiceLine(ua('')), /^This browser cannot choose/);
assert.equal(onPhone(ANDROID), true); assert.equal(onPhone(IPAD), true); assert.equal(onPhone(FF), false);

// The DI riff player: an output chosen before the first file is applied when its context is made.
class Ctx {
  constructor() { this.destination = {}; this.sink = null; }
  createGain() { return { gain: { value: 1 }, connect() {} }; }
  async setSinkId(id) { this.sink = id; }
}
const p = new DiPlayer({ AudioContextClass: Ctx });
p.sinkId = 'gp5';
const ctx = p.context();
await Promise.resolve();
assert.equal(ctx.sink, 'gp5');
const q = new DiPlayer({ AudioContextClass: Ctx });
assert.equal(q.context().sink, null, 'the system output: nothing to set');
console.log('audio_output: ok');
