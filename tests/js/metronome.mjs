// The standalone metronome (web/metronome.js): the ranges, the tap-tempo average, the next beat times, and
// the scheduler writing its clicks on a fake AudioContext's clock (the look-ahead, never a timer's guess).
import assert from 'node:assert/strict';
import {
  ACCENT_FREQ, BEAT_FREQ, BPM_MAX, BPM_MIN, MetronomeScheduler, addTap, beatIntervalSeconds,
  clampBeats, clampBpm, clampVolume, clickFrequencyForBeat, nextBeatTimes, normalizeSettings,
  supportsSinkId, tapTempoBpm,
} from '../../web/metronome.js';

const near = (a, b, msg) => assert.ok(Math.abs(a - b) < 1e-9, `${msg}: ${a} vs ${b}`);

// Ranges: BPM 40-240 (the looper's), beats per bar 1-12, volume 0-1; anything unreadable falls back.
assert.equal(clampBpm(39), BPM_MIN); assert.equal(clampBpm(241), BPM_MAX);
assert.equal(clampBpm(100.6), 101); assert.equal(clampBpm('120'), 120); assert.equal(clampBpm('fast'), 100);
assert.equal(clampBeats(0), 1); assert.equal(clampBeats(13), 12); assert.equal(clampBeats(3.9), 3);
assert.equal(clampBeats('nope'), 4);
assert.equal(clampVolume(-1), 0); assert.equal(clampVolume(2), 1); assert.equal(clampVolume('x'), 0.5);
assert.deepEqual(normalizeSettings(), { bpm: 100, beats: 4, volume: 0.5, accent: true });
assert.deepEqual(normalizeSettings({ bpm: 999, beats: 99, volume: 2, accent: 0 }), { bpm: 240, beats: 12, volume: 1, accent: false });
assert.deepEqual(normalizeSettings({ beatsPerBar: 3, clickGain: 0.25 }).beats, 3);
assert.equal(normalizeSettings({ beatsPerBar: 3, clickGain: 0.25 }).volume, 0.25);

// The beat lengths and the two click pitches (beat 1 higher, as the looper's).
near(beatIntervalSeconds(120), 0.5, '120 bpm is half a second');
near(beatIntervalSeconds(60), 1, '60 bpm is a second');
near(beatIntervalSeconds(1000), 0.25, 'an out-of-range tempo is held at 240');
assert.equal(clickFrequencyForBeat(0, true), ACCENT_FREQ);
assert.equal(clickFrequencyForBeat(1, true), BEAT_FREQ);
assert.equal(clickFrequencyForBeat(0, false), BEAT_FREQ);
assert.notEqual(ACCENT_FREQ, BEAT_FREQ);

// Tap tempo: the average of the last taps (the looper keeps five and restarts after a gap over 2 s).
assert.equal(tapTempoBpm([]), null); assert.equal(tapTempoBpm([1000]), null);
assert.equal(tapTempoBpm([0, 500, 1000, 1500]), 120);
assert.equal(tapTempoBpm([0, 600]), 100);
assert.equal(tapTempoBpm([0, 400, 1000]), 120, 'uneven taps average over the whole span');
assert.equal(tapTempoBpm([0, 100, 200]), BPM_MAX, 'a frantic tap is held at 240');
assert.equal(tapTempoBpm([0, 3000, 6000]), BPM_MIN, 'a slow tap is held at 40');
assert.equal(tapTempoBpm([100, 100]), null, 'two taps at the same instant give no tempo');
const taps0 = [1000, 1500];
const taps1 = addTap(taps0, 2100);
assert.deepEqual(taps0, [1000, 1500], 'addTap does not change the taps it was given');
assert.deepEqual(taps1, [1000, 1500, 2100]);
assert.deepEqual(addTap(taps1, 4200), [4200], 'a pause over 2 s starts over');
let many = [];
for (let i = 0; i < 7; i++) many = addTap(many, i * 500);
assert.deepEqual(many, [1000, 1500, 2000, 2500, 3000], 'only the last five taps are kept');
assert.equal(tapTempoBpm(many), 120);

// The next beat times: exact audio-clock times, the bar wrapping onto the accent, nothing past the window.
const win = nextBeatTimes({ bpm: 120, beatsPerBar: 4, nextTime: 10, beat: 0, untilTime: 12 });
assert.deepEqual(win.beats.map(b => b.beat), [0, 1, 2, 3]);
assert.deepEqual(win.beats.map(b => b.accent), [true, false, false, false]);
[10, 10.5, 11, 11.5].forEach((t, i) => near(win.beats[i].time, t, `beat ${i} time`));
near(win.nextTime, 12, 'the next beat after the window');
assert.equal(win.beat, 0, 'the bar wraps to beat 1');
const mid = nextBeatTimes({ bpm: 120, beatsPerBar: 4, nextTime: 10, beat: 2, untilTime: 12 });
assert.deepEqual(mid.beats.map(b => b.beat), [2, 3, 0, 1]);
assert.equal(mid.beat, 2);
assert.deepEqual(nextBeatTimes({ bpm: 120, beatsPerBar: 4, nextTime: 10, untilTime: 10 }).beats, [], 'a beat exactly at the window end waits');
const one = nextBeatTimes({ bpm: 60, beatsPerBar: 1, nextTime: 0, untilTime: 3.5 });
assert.deepEqual(one.beats.map(b => b.accent), [true, true, true, true], 'one beat per bar: every beat is the accent');
const stateIn = { bpm: 120, beatsPerBar: 4, nextTime: 10, beat: 0, untilTime: 11 };
nextBeatTimes(stateIn);
assert.deepEqual(stateIn, { bpm: 120, beatsPerBar: 4, nextTime: 10, beat: 0, untilTime: 11 }, 'nextBeatTimes changes nothing it was given');

// Choosing the output device is there only where the browser supports it.
assert.equal(supportsSinkId(null), false);
assert.equal(supportsSinkId({}), false);
assert.equal(supportsSinkId({ setSinkId: async () => {} }), true);

// The scheduler on a fake audio clock: a tick writes only the beats inside the look-ahead window, at their
// exact times, and Stop silences what is written but not yet heard.
const clicks = [];
class FakeGain {
  constructor() { this.gain = { value: 0, setValueAtTime() {}, exponentialRampToValueAtTime() {} }; }
  connect() {} disconnect() {}
}
class FakeOsc {
  constructor() { this.frequency = { value: 0 }; this.started = null; this.stopped = null; clicks.push(this); }
  connect() {} disconnect() {}
  start(t) { this.started = t; } stop(t) { this.stopped = t; }
}
class FakeContext {
  constructor() { this.currentTime = 10; this.state = 'running'; this.destination = {}; }
  createGain() { return new FakeGain(); } createOscillator() { return new FakeOsc(); } resume() {}
}
const sched = new MetronomeScheduler({
  settings: { bpm: 120, beats: 3, volume: 0.5, accent: true }, createContext: () => new FakeContext(), scheduleIntervalMs: 60000,
});
assert.equal(sched.tap(0), null);
assert.equal(sched.tap(500), 120);
await sched.start();
assert.equal(clicks.length, 1, 'only the first beat falls in the 0.12 s look-ahead from 10 s');
near(clicks[0].started, 10.08, 'the first click');
assert.equal(clicks[0].frequency.value, ACCENT_FREQ, 'beat 1 is higher');
assert.equal(sched.takeDueBeat(10), null, 'no beat is due before its click time');
assert.equal(sched.takeDueBeat(10.08).beat, 0);
assert.equal(sched.takeDueBeat(10.08), null, 'a due beat is handed over once');
sched.ctx.currentTime = 10.5;               // the next 0.12 s window reaches the beat at 10.58
assert.equal(sched.scheduleAhead().length, 1);
assert.equal(clicks.length, 2);
near(clicks[1].started, 10.58, 'the second click');
assert.equal(clicks[1].frequency.value, BEAT_FREQ);
sched.setSettings({ bpm: 60, beatsPerBar: 2 });  // from the next scheduled beat: a second a beat, two beats a bar
sched.ctx.currentTime = 11.5;
sched.scheduleAhead();
assert.equal(clicks.length, 3);
near(clicks[2].started, 11.08, 'the next beat keeps the time it was due at when the tempo changed');
assert.equal(clicks[2].frequency.value, ACCENT_FREQ, 'beat 2 of 3 wraps to beat 1 of the shorter bar');
sched.ctx.currentTime = 12.6;
sched.scheduleAhead();
assert.equal(clicks.length, 4);
near(clicks[3].started, 12.08, 'the beat after that is a full new interval (60 bpm) on');
assert.equal(clicks[3].frequency.value, BEAT_FREQ, 'the second beat of the shorter bar');
sched.stop();
assert.equal(sched.running, false);
assert.ok(clicks.every(c => c.stopped !== null), 'Stop silences the clicks already written');
assert.equal(sched.takeDueBeat(999), null, 'nothing is due after Stop');

console.log('Metronome: ranges held, tap tempo averages the last taps, beat times are exact, and the scheduler writes clicks on the audio clock inside its look-ahead only.');