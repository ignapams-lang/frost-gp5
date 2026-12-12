// The standalone metronome (web/metronome.js): the ranges, the tap-tempo average, the next beat times, and
// the scheduler writing its clicks on a fake AudioContext's clock (the look-ahead, never a timer's guess).
import assert from 'node:assert/strict';
import {
  ACCENT_FREQ, BEAT_FREQ, BPM_MAX, BPM_MIN, LOOP_MODE_FOLLOW_BPM, LOOP_MODE_FOLLOW_LOOP, LOOP_RATE_MAX, LOOP_RATE_MIN,
  MetronomeScheduler, addTap, beatIntervalSeconds, clampBeats, clampBpm, clampLoopBpm, clampVolume, clickFrequencyForBeat,
  effectiveLoopTiming, estimateLoopBpm, guessLoopBpm, loopCycleSeconds, loopPlaybackRate, nextBeatTimes, normalizeSettings,
  parseLoopBpm, supportsSinkId, tapTempoBpm,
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

// ---- Drum loops: the tempo in the file name, an estimate from the length, and following the tempo ----
assert.equal(parseLoopBpm('[Free For Profit] 80 BPM Neo Soul DRUMS.mp3'), 80);
assert.equal(parseLoopBpm('Free For Profit 110 BPM Neo Soul Drums.mp3'), 110);
assert.equal(parseLoopBpm('loop 90bpm.wav'), 90, 'no space before bpm');
assert.equal(parseLoopBpm('[80 BPM] neo soul loop.mp3'), 80, 'in brackets');
assert.equal(parseLoopBpm('neo soul 92.5 BPM'), 93, 'a fractional tempo rounds');
assert.equal(parseLoopBpm('neo-soul-drums.wav'), null, 'no number before BPM: no tempo in the name');
assert.equal(parseLoopBpm(''), null); assert.equal(parseLoopBpm(null), null); assert.equal(parseLoopBpm(undefined), null);
assert.equal(parseLoopBpm('999 BPM'), 300, 'a name tempo is held in the loop range');
assert.equal(clampLoopBpm(12), 30); assert.equal(clampLoopBpm(999), 300); assert.equal(clampLoopBpm('fast'), 100);

assert.equal(estimateLoopBpm(6), 80, 'two 4/4 bars in 6 s are 80 bpm');
assert.equal(estimateLoopBpm(2), 120, 'one 4/4 bar in 2 s is 120 bpm');
assert.equal(estimateLoopBpm(9.6), 100, 'four bars in 9.6 s are 100 bpm');
assert.equal(estimateLoopBpm(4), 120, 'of 60 (1 bar) and 120 (2 bars), 120 is closer to 100');
assert.equal(estimateLoopBpm(7), 103, 'three bars in 7 s (102.9) beats two (68.6)');
assert.equal(estimateLoopBpm(0), null); assert.equal(estimateLoopBpm(-3), null); assert.equal(estimateLoopBpm(NaN), null);
assert.deepEqual(guessLoopBpm('80 BPM drums.mp3', 6), { bpm: 80, source: 'name', bars: null }, 'the name wins over the length');
assert.deepEqual(guessLoopBpm('drums.mp3', 6), { bpm: 80, source: 'length', bars: 2 });
assert.deepEqual(guessLoopBpm('drums.wav', 0), { bpm: 100, source: 'default', bars: null });

near(loopPlaybackRate(100, 80), 1.25, '100 over a loop of 80');
near(loopPlaybackRate(80, 80), 1, 'the same tempo plays naturally');
near(loopPlaybackRate(240, 80), LOOP_RATE_MAX, 'the faster ratio is held at 1.33');
near(loopPlaybackRate(40, 100), LOOP_RATE_MIN, 'the slower ratio is held at 0.75');
near(loopCycleSeconds(6, 1.25), 4.8, 'a 6 s loop at rate 1.25 lasts 4.8 s');
near(loopCycleSeconds(6, 3), 6 / LOOP_RATE_MAX, 'a rate past the limit is held before timing a pass');
assert.deepEqual(effectiveLoopTiming({ mode: LOOP_MODE_FOLLOW_LOOP, metronomeBpm: 100, loopBpm: 80, durationSeconds: 6 }),
  { mode: LOOP_MODE_FOLLOW_LOOP, rate: 1, rawRate: 1, clamped: false, cycleSeconds: 6 }, 'follow the loop: natural speed');
const followBpm = effectiveLoopTiming({ mode: LOOP_MODE_FOLLOW_BPM, metronomeBpm: 100, loopBpm: 80, durationSeconds: 6 });
near(followBpm.rate, 1.25, 'follow the BPM: the rate'); near(followBpm.cycleSeconds, 4.8, 'follow the BPM: the pass');
assert.equal(followBpm.clamped, false);
const held = effectiveLoopTiming({ mode: LOOP_MODE_FOLLOW_BPM, metronomeBpm: 240, loopBpm: 80, durationSeconds: 6 });
near(held.rate, LOOP_RATE_MAX, 'held at the limit'); near(held.rawRate, 3, 'the asked-for ratio'); assert.equal(held.clamped, true, 'and it says so');

// The scheduler with a loop: repeats are written one cycle ahead on the audio clock, butt-joined, on beat 1.
const loopSources = [], loopGains = [];
class FakeBufferSource {
  constructor() { this.buffer = null; this.playbackRate = { value: 1 }; this.started = null; this.stopped = null; loopSources.push(this); }
  connect() {} disconnect() {}
  start(t) { this.started = t; } stop(t) { this.stopped = t === undefined ? 'now' : t; }
}
class FakeLoopContext {
  constructor() { this.currentTime = 10; this.state = 'running'; this.destination = {}; }
  createGain() { const g = new FakeGain(); loopGains.push(g); return g; }
  createOscillator() { return new FakeOsc(); }
  createBufferSource() { return new FakeBufferSource(); }
  resume() {}
}
const drumBuffer = { duration: 6 };   // two bars of 4/4 at 80 bpm
const loopSched = new MetronomeScheduler({
  settings: { bpm: 100, beats: 4, volume: 0.5, accent: true }, createContext: () => new FakeLoopContext(), scheduleIntervalMs: 60000,
});
loopSched.setLoop({ buffer: drumBuffer, bpm: 80, mode: LOOP_MODE_FOLLOW_LOOP, volume: 0.7 });
assert.equal(loopSched.settings.bpm, 80, 'follow the loop: the metronome takes the loop tempo');
loopSched.setSettings({ bpm: 120 });
assert.equal(loopSched.settings.bpm, 80, '...and holds it while that mode is on');
const clicksBeforeLoop = clicks.length;
await loopSched.start();
assert.equal(loopSources.length, 2, 'the first repeat and the next one, a cycle ahead, are written at Start');
near(loopSources[0].started, 10.08, 'the loop starts on beat 1 with the clicks');
near(loopSources[1].started, 16.08, 'the next repeat is one natural pass (6 s) later');
assert.equal(loopSources[0].buffer, drumBuffer); near(loopSources[0].playbackRate.value, 1, 'natural speed');
assert.equal(loopGains[1].gain.value, 0.7, 'the loop volume is on its own gain');
loopSched.ctx.currentTime = 16;
loopSched.scheduleAhead();
assert.equal(loopSources.length, 3, 'the following repeat is written as its turn comes inside the cycle-ahead horizon');
near(loopSources[2].started, 22.08, 'repeats butt together, with no gap');
loopSched.updateLoop({ volume: 0.25 });
assert.equal(loopGains[1].gain.value, 0.25, 'the loop volume follows while playing');
assert.equal(loopSources.length, 3, 'a volume change does not rewrite the repeats');
loopSched.stop();
assert.ok(loopSources.every(s => s.stopped !== null), 'Stop silences the loop repeats already written');

// Follow the BPM: the rate follows the tempo (held at 0.75..1.33), and the clicks can be turned off alone.
loopSources.length = 0; loopGains.length = 0;
const bpmSched = new MetronomeScheduler({
  settings: { bpm: 100, beats: 4, volume: 0.5, accent: true }, createContext: () => new FakeLoopContext(), scheduleIntervalMs: 60000,
});
bpmSched.setLoop({ buffer: drumBuffer, bpm: 80, mode: LOOP_MODE_FOLLOW_BPM, volume: 0.8, clickOn: false });
const clicksBeforeBpm = clicks.length;
await bpmSched.start();
assert.equal(clicks.length, clicksBeforeBpm, 'Click off: no clicks are written');
assert.ok(bpmSched.takeDueBeat(10.08), '...but the beat dots still follow the tempo');
near(loopSources[0].playbackRate.value, 1.25, '100 over 80');
near(loopSources[0].started, 10.08, 'on beat 1');
near(loopSources[1].started, 14.88, 'the next repeat after one sped-up pass (4.8 s)');
bpmSched.setClickOn(true);
bpmSched.ctx.currentTime = 10.5;
bpmSched.setSettings({ bpm: 120 });   // ratio 1.5 -> held at 1.33; the sounding repeat (ends 14.88) is kept
assert.ok(loopSources[1].stopped !== null, 'the repeat written at the old tempo is taken back');
bpmSched.ctx.currentTime = 12;
bpmSched.scheduleAhead();
const retimed = loopSources[loopSources.length - 1];
near(retimed.playbackRate.value, LOOP_RATE_MAX, 'the re-timed repeat is held at the 1.33 limit');
near(retimed.started, 16.18, 'on the new tempo beat 1 at or after the sounding repeat ends');
bpmSched.setLoop(null);
assert.equal(bpmSched.loop, null);
assert.ok(loopSources.every(s => s.stopped !== null), 'taking the loop out stops its repeats');
bpmSched.stop();

console.log('Metronome: ranges held, tap tempo averages the last taps, beat times are exact, and the scheduler writes clicks on the audio clock inside its look-ahead only.');