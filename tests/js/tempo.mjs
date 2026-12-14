// The one global tempo (web/tempo.js): 30..300 BPM remembered in the browser, subscribe/notify between
// pages, the tap-tempo average, and the debounced pedal taps (only when the option is on and a pedal is there).
import assert from 'node:assert/strict';
import {
  PEDAL_TAP_MESSAGE, attachPedalTapSender, canSendPedalTap, clampTempoBpm, createTempoStore,
  pedalTapIntervalMs, pedalTapMessages, tempoTapBpm, addTempoTap,
} from '../../web/tempo.js';

const mem = () => { const m = new Map(); return { getItem: k => (m.has(k) ? m.get(k) : null), setItem: (k, v) => m.set(k, String(v)), m }; };

// Range: 30..300, default 100; anything unreadable falls back.
assert.equal(clampTempoBpm(29), 30); assert.equal(clampTempoBpm(301), 300);
assert.equal(clampTempoBpm(120.6), 121); assert.equal(clampTempoBpm('88'), 88); assert.equal(clampTempoBpm('fast'), 100);
assert.equal(clampTempoBpm(null), 100);

// Tap tempo: the average of the last taps, restarting after a gap over 2 s, held in 30..300.
assert.equal(tempoTapBpm([]), null); assert.equal(tempoTapBpm([1000]), null); assert.equal(tempoTapBpm([50, 50]), null);
assert.equal(tempoTapBpm([0, 500, 1000, 1500]), 120);
assert.equal(tempoTapBpm([0, 300]), 200);   // the taps are 300 ms apart: 200 bpm
assert.equal(tempoTapBpm([0, 100]), 300, 'a frantic tap is held at 300');
assert.equal(tempoTapBpm([0, 3000]), 30, 'a slow tap is held at 30');
assert.deepEqual(addTempoTap([0, 500], 2600), [2600], 'a pause over 2 s starts over');
const tapsIn = [1000, 1500]; addTempoTap(tapsIn, 2000); assert.deepEqual(tapsIn, [1000, 1500], 'addTempoTap is pure');

// The pedal tap: CC 85 = 127 on channel 1, two taps 60000/BPM ms apart, which is 200..2000 ms only for 30..300.
assert.deepEqual(PEDAL_TAP_MESSAGE, [0xB0, 85, 127]);
assert.equal(pedalTapIntervalMs(120), 500); assert.equal(pedalTapIntervalMs(60), 1000);
assert.equal(pedalTapIntervalMs(300), 200); assert.equal(pedalTapIntervalMs(30), 2000);
assert.equal(canSendPedalTap(30), true); assert.equal(canSendPedalTap(300), true);
assert.equal(canSendPedalTap(29), false); assert.equal(canSendPedalTap(301), false); assert.equal(canSendPedalTap(NaN), false);
assert.deepEqual(pedalTapMessages(120), [[0xB0, 85, 127], [0xB0, 85, 127]]);
assert.deepEqual(pedalTapMessages(400), [], 'outside 30..300 there are no pedal taps');

// The store: remembers its BPM and the send option, notifies only on a real change, taps set the tempo.
const storage = mem();
const store = createTempoStore({ storage });
assert.equal(store.bpm, 100, 'default'); assert.equal(store.sendToPedal, false, 'sending is off by default');
const seen = []; const off = store.subscribe(bpm => seen.push(bpm));
assert.equal(store.setBpm(120), 120); assert.deepEqual(seen, [120]);
assert.equal(store.setBpm(120), 120); assert.deepEqual(seen, [120], 'no change, no notice (the pages cannot loop)');
assert.equal(store.setBpm(999), 300); assert.deepEqual(seen, [120, 300]);
assert.equal(storage.getItem('frost.tempo'), '300', 'remembered');
assert.equal(createTempoStore({ storage }).bpm, 300, 'a new visit starts from the remembered tempo');
off(); store.setBpm(90); assert.deepEqual(seen, [120, 300], 'unsubscribed listeners hear nothing');
assert.equal(store.tap(0), null, 'one tap gives no tempo');
assert.equal(store.tap(600), 100);
assert.equal(store.bpm, 100);
const sendSeen = []; const offSend = store.subscribeSend(on => sendSeen.push(on));
store.setSendToPedal(true); assert.deepEqual(sendSeen, [true]);
assert.equal(storage.getItem('frost.tempo.sendToPedal'), '1', 'the option is remembered too');
assert.equal(createTempoStore({ storage }).sendToPedal, true);
offSend(); store.setSendToPedal(false); assert.deepEqual(sendSeen, [true]);

// The pedal sender on fake timers: debounced after the last change, spaced exactly, silent when off or absent.
const timers = [];
let nextTimer = 1;
const fakeSet = (fn, ms) => { const t = { id: nextTimer++, fn, ms, cleared: false, fired: false }; timers.push(t); return t.id; };
const fakeClear = id => { const t = timers.find(x => x.id === id); if (t) t.cleared = true; };
const runTimers = () => { for (const t of timers.filter(x => !x.cleared && !x.fired)) { t.fired = true; t.fn(); } };   // snapshot: a timer queued by a firing waits for the next run
const sent = []; let pedalOut = { send: m => sent.push(m.slice()) };
const senderStore = createTempoStore({ storage: mem(), initialBpm: 120 });
const sender = attachPedalTapSender(senderStore, () => pedalOut, { setTimeoutFn: fakeSet, clearTimeoutFn: fakeClear });
senderStore.setBpm(100);
assert.deepEqual(sent, [], 'the option is off: nothing is sent');
runTimers(); assert.deepEqual(sent, [], '...not even after the debounce would have passed');
senderStore.setSendToPedal(true);          // schedules a debounced send of the current tempo
senderStore.setBpm(120);                   // ...and the last change wins
assert.deepEqual(sent, [], 'still debouncing');
runTimers();                               // the debounce fires, then the second tap's timer is queued
assert.deepEqual(sent, [[0xB0, 85, 127]], 'the first tap');
const secondTap = timers[timers.length - 1];
assert.equal(secondTap.ms, 500, 'the second tap is exactly 60000/120 ms later');
runTimers();
assert.deepEqual(sent, [[0xB0, 85, 127], [0xB0, 85, 127]], 'the second tap');
pedalOut = null;                           // no pedal connected (or the demo)
senderStore.setBpm(60);
runTimers();
assert.equal(sent.length, 2, 'with no pedal output, nothing is sent');
pedalOut = { send: m => sent.push(m.slice()) };
senderStore.setSendToPedal(false);
senderStore.setBpm(90);
runTimers();
assert.equal(sent.length, 2, 'turning the option off silences it again');
sender.dispose();
senderStore.setSendToPedal(true); senderStore.setBpm(150); runTimers();
assert.equal(sent.length, 2, 'a disposed sender sends nothing');

console.log('Tempo: one BPM (30..300, remembered), subscribers told of real changes only, tap tempo averages, and the pedal taps are debounced, spaced 60000/BPM, and silent while off or unconnected.');
