// The shared USB audio input (web/audio_input.js): which device a page ends up offering, and what it says when the
// browser will not open the input. The Looper and the tuner pedal both ask this way.
import assert from 'node:assert/strict';
import { GP5_AUDIO, RAW_AUDIO, audioError, deviceChoice, gp5Input } from '../../web/audio_input.js';
const dev = (kind, deviceId, label = '') => ({ kind, deviceId, label });
const inputs = [dev('audioinput', 'mic', 'USB microphone'), dev('audioinput', 'gp5', 'GP-5 guitar'), dev('audiooutput', 'out', 'GP-5')];
assert.equal(deviceChoice(inputs, 'audioinput'), 'gp5', 'the GP-5 is preferred over the first input');
assert.equal(deviceChoice(inputs, 'audioinput', 'mic'), 'mic', 'a choice still there stays chosen');
assert.equal(deviceChoice([dev('audioinput', 'a'), dev('audioinput', 'b', 'Open FW audio')], 'audioinput', 'gone'), 'b', 'a choice that is gone falls back to the GP-5');
assert.equal(deviceChoice([dev('audioinput', 'a'), dev('audioinput', 'b')], 'audioinput'), 'a', 'with no GP-5, the first input');
assert.equal(deviceChoice(inputs, 'audiooutput'), 'out', 'outputs are chosen from outputs only');
assert.equal(deviceChoice([], 'audioinput'), '', 'no devices, no choice');
assert.equal(gp5Input(inputs), 'gp5', 'the tuner listens to the GP-5');
assert.equal(gp5Input([dev('audioinput', 'mic', 'USB microphone'), dev('audiooutput', 'out', 'GP-5')]), '', 'and to nothing else when it is not there');
assert.equal(gp5Input([dev('audioinput', 'default', 'Default - GP-5'), dev('audioinput', 'x', 'GP-5')]), 'x', 'the device itself before the default entry');
assert.ok(GP5_AUDIO.test('OpenGP5 USB'), 'the GP-5 pedal also names itself OpenGP5');
assert.deepEqual(RAW_AUDIO, { echoCancellation: false, noiseSuppression: false, autoGainControl: false, channelCount: 2 }, 'the raw stream, as the Looper asks for it');
const blocked = Object.assign(new Error('denied'), { name: 'NotAllowedError' });
assert.match(audioError(blocked), /blocked the audio input.*choose Start audio again/, 'the Looper words, unchanged by default');
assert.match(audioError(blocked, { again: 'Start the tuner', where: 'the GP-5 input list' }), /choose Start the tuner again/, 'the Tuner words name its own button');
assert.match(audioError({ name: 'NotFoundError' }, { again: 'Start the tuner', where: 'the GP-5 input list' }), /choose it in the GP-5 input list, then Start the tuner again/, 'a missing input names where to choose it');
assert.match(audioError({ name: 'NotReadableError' }), /Close it \(DAW, Valeton Suite\), then Start audio again/, 'a busy input names what to close');
assert.equal(audioError(new Error('other')), 'other', 'anything else keeps the browser words');
assert.equal(audioError(null), 'null');
console.log('Audio input: the GP-5 is preferred, a live choice is kept, and blocked, missing and busy inputs say what to do.');
