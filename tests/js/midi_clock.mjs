// The external MIDI clock (web/midi_clock.js) and the drum engine following it: tempo under jitter, changes, gaps, lost ticks, a second
// clock, and the beat held for minutes. Simulated time; the cases of the MX5 project's prueba_reloj.cpp.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
const version = readFileSync(new URL('../../web/app.js', import.meta.url), 'utf8').match(/export const VERSION = '([^']+)'/)[1];
const { MidiClock, CLOCK, clockEvent } = await import(`../../web/midi_clock.js?v=${version}`);
const { DrumsEngine, ESTADO } = await import(`../../web/drums_engine.js?v=${version}`);
const RATE = 48000, B = 128;
let seed = 1;
const rnd = () => { seed ^= seed << 13; seed ^= seed >>> 17; seed ^= seed << 5; return (seed >>> 0) / 4294967296; };

assert.deepEqual(clockEvent([0xf8]), { type: CLOCK.TICK, data: 0 });
assert.deepEqual(clockEvent([0xf2, 6, 1]), { type: CLOCK.POSITION, data: 134 });
assert.equal(clockEvent([0x90, 60, 100]), null);

class World {
  constructor(o = {}) {
    Object.assign(this, { t: 0, next: 1000, bpm: 120, jitter: 0, ticks: 0, going: true, beat: 0, seen: 0, lose: () => false, queue: [] }, o);
    this.r = new MidiClock(RATE); this.r.on = true;
    this.e = new DrumsEngine(RATE); this.l = new Float32Array(B);
  }
  event(type, data = 0) { this.r.receive({ frame: this.t, type, data }); }
  block() {
    while (this.going && this.next < this.t + B) {
      const frame = this.next + this.jitter * rnd();
      if (!this.lose()) this.queue.push(frame);
      if (this.ticks++ % 24 === 0) this.beat = this.next;
      this.next += RATE * 60 / (this.bpm * 24);
    }
    this.queue = this.queue.filter(f => { if (f >= this.t + B) return true; this.r.receive({ frame: f, type: CLOCK.TICK }); return false; });
    this.r.advance(this.t); this.e.seguir(this.r, this.t);
    if (this.seen !== this.r.starts) { this.seen = this.r.starts; this.e.alUno(); }
    this.e.process(this.l, this.l, B);
    this.t += B;
  }
  run(s) { for (let i = 0; i < s * RATE / B; i++) this.block(); }
  /** How far the drums' beat is from the clock's, in ms. */
  error() { const p = RATE * 60 / this.bpm; let e = (this.t + this.e.hastaCompas() - this.beat) % p; if (e > p / 2) e -= p; return e / 48; }
}
const near = (a, b, by, what) => assert.ok(Math.abs(a - b) <= by, `${what}: ${a} is not ${b} ± ${by}`);

for (const bpm of [40, 92.5, 120, 174.3, 240]) { const m = new World({ bpm, jitter: 240 }); m.run(12); assert.ok(m.r.active); near(m.r.bpm, bpm, 0.0006 * bpm, '5 ms of jitter'); }
{
  const m = new World({ jitter: 48 }); m.run(0.8); assert.ok(m.r.active); near(m.r.bpm, 120, 1, 'known in under a second');
  m.run(8); let changes = 0, was = m.r.bpm;
  for (let i = 0; i < 30 * 375; i++) { m.block(); if (m.r.bpm !== was) { changes++; was = m.r.bpm; } }
  assert.equal(changes, 0, 'a steady clock does not wobble'); assert.equal(m.r.bpm, 120);
  m.bpm = 121; m.run(6); near(m.r.bpm, 121, 0.05, '1 BPM more');
  m.bpm = 90; m.run(1.5); near(m.r.bpm, 90, 1, 'a jump, in a second and a half'); m.run(6); assert.equal(m.r.bpm, 90);
  let worst = 0; for (let i = 0; i < 80; i++) { m.bpm += 0.5; m.run(0.25); worst = Math.max(worst, Math.abs(m.r.bpm - m.bpm)); }
  assert.ok(worst < 4, 'speeding up: ' + worst);
}
for (const frames of [256, 1100, 2000]) for (let k = 0; k < 6; k++) {               // a frozen moment: the tempo stays
  seed = 1000 + k * 77; const m = new World({ bpm: 150, jitter: 48 }); m.event(CLOCK.START); m.run(8 + rnd());
  m.next += frames; m.beat += frames; let far = 0;
  for (let i = 0; i < 1500; i++) { m.block(); far = Math.max(far, Math.abs(m.r.bpm / 150 - 1)); }
  assert.ok(far <= 0.00025, `${frames} frames late: ${far}`);
}
{
  const m = new World({ bpm: 133.7 }); m.run(8); m.going = false; m.run(1); assert.ok(m.r.active, 'one second quiet: it waits');
  m.run(1); assert.ok(!m.r.active); near(m.e.fino, 133.7, 0.05, 'the last tempo stays');
  m.e.setSettings({ bpm: 77 }); assert.equal(m.e.fino, 0); assert.equal(m.e.bpm, 77, 'and can be set by hand again');
  m.going = true; m.next = m.t + 100; m.bpm = 100; m.run(8); assert.equal(m.r.bpm, 100);
  m.e.setSettings({ bpm: 77 }); assert.equal(m.e.bpm, 100, 'the clock leads'); m.r.on = false; m.run(0.1); assert.ok(!m.r.active);
}
{
  const m = new World({ jitter: 20 }); m.event(CLOCK.START); m.run(5); m.e.order('TOCAR'); m.run(8);
  let left = 3; m.lose = () => left > 0 && left-- > 0; m.run(6);
  near(m.r.bpm, 120, 0.05, 'three ticks lost'); near(m.error(), 0, 1.5, 'and the beat holds');
  for (let i = 0; i < 400; i++) { m.r.receive({ frame: m.t, type: CLOCK.TICK, source: 7 }); m.block(); }
  assert.equal(m.r.bpm, 120, 'a second clock does not disturb');
}
{ const m = new World({ bpm: 500 }); m.run(6); assert.ok(!m.r.active, 'an impossible tempo is not followed'); }
for (const clic of [false, true]) for (const bpm of [97.3, 141]) {
  const m = new World({ bpm: bpm * 1.0001, jitter: 96 }); m.e.setSettings({ clic }); m.event(CLOCK.START); m.run(4); m.e.order('TOCAR'); m.run(6);
  let worst = 0; for (let i = 0; i < 60 * 375; i++) { m.block(); worst = Math.max(worst, Math.abs(m.error())); }
  assert.ok(worst < 3.5, `a minute on the beat, ms: ${worst}`);
}
{
  const m = new World(); m.event(CLOCK.START); m.run(4.3); m.e.order('TOCAR'); m.block(); near(m.error(), 0, 1, 'started off the beat: enters on the next');
  m.run(4.7); m.event(CLOCK.STOP); m.going = false; m.run(0.4); assert.equal(m.e.estado, ESTADO.TOCANDO, 'a Stop outside does not stop the drums');
  m.event(CLOCK.START); m.going = true; m.next = m.t + 10; m.ticks = 0; m.run(0.02);
  assert.equal(m.e.pulso, 0); near(m.e.hastaCompas() / 48, 1980, 25, 'a Start: back to the one'); m.run(3); near(m.error(), 0, 1, 'on the beat');
}
console.log('midi clock ok');
