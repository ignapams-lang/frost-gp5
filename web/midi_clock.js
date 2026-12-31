// An external MIDI clock (24 ticks a quarter note): its tempo and where its beats fall, ported from the MX5 project's relojmidi.h.
// Ticks come with jitter (USB, a busy computer), so a line is fitted to the last eight beats instead of measuring one to the next.
// When the tempo changes the ticks drift to the same side of the line and another line starts from the newest; when they only moved
// (an audio gap, a frozen moment) the tempo stays and the whole line moves. If the clock stops, the last tempo stays.
// Pure: runs inside the drums' AudioWorklet and in the tests. Times are in audio frames.
export const CLOCK = { TICK: 0, START: 1, CONTINUE: 2, STOP: 3, POSITION: 4 };
export const TICKS = 24;
const N = 8 * TICKS, NEW = 6, MIN = 12, BPM_MIN = 30, BPM_MAX = 300, GONE = 1.5;     // GONE: seconds without ticks
const middle = i => (NEW - 1) / 2 - i;

/** A MIDI message as a clock event { type, data }, or null when it is not one. */
export function clockEvent(data) {
  const type = { 0xf8: CLOCK.TICK, 0xfa: CLOCK.START, 0xfb: CLOCK.CONTINUE, 0xfc: CLOCK.STOP, 0xf2: CLOCK.POSITION }[data?.[0]];
  return type === undefined ? null : { type, data: type === CLOCK.POSITION ? (data[1] || 0) | (data[2] || 0) << 7 : 0 };
}

export class MidiClock {
  constructor(rate = 48000) {
    this.rate = rate; this.on = false; this.active = false; this.bpm = 0; this.starts = 0;
    this.source = null; this.last = 0; this.count = 0; this.base = 0; this.place = 0;
    this.runs = false; this.begins = false; this.isStart = false;
    this.step = 0; this.midX = 0; this.midT = 0; this.sigma = 0; this.corrected = -N; this.wait = 0; this.firm = 0; this.jitter = 0;
    this.fresh = []; this._zero();
  }
  /** At the start of each audio block. */
  advance(now) { if (this.source !== null && (!this.on || now - this.last > GONE * this.rate)) this._letGo(); }
  /** One event at a frame; with two clocks at once the first is followed until it goes quiet. */
  receive({ frame, type, source = 0, data = 0 }) {
    if (!this.on || (this.source !== null && source !== this.source)) return;
    if (this.source === null) { this.source = source; this.last = frame; }
    switch (type) {
      case CLOCK.TICK: this._tick(frame); break;
      case CLOCK.START: this.place = 0; this.begins = this.isStart = true; break;           // the next tick is the first beat
      case CLOCK.CONTINUE: if (!this.runs) this.begins = true; break;
      case CLOCK.STOP: if (this.runs) { this.place = this.count + 1 - this.base; this.runs = false; } this.begins = false; break;
      case CLOCK.POSITION: if (!this.runs) this.place = data * 6; break;                    // in sixteenths
    }
  }
  /** Is it known which ticks are the beats? Only after a Start (or Continue). */
  get hasBeat() { return this.runs && this.active; }
  /** Frames from `now` to the next tick that is a multiple of `every` (24: the beat). Without a Start the count begins anywhere. */
  until(now, every) {
    if (!this.active || this.step <= 0 || every <= 0) return -1;
    const at = (this.midX + (now - this.midT) / this.step - this.base) / every;
    return (Math.ceil(at) - at) * every * this.step;
  }
  _zero() { this.points = []; this.far = []; this.streak = this.measured = 0; this.next = MIN; }
  _letGo() {
    this.active = false; this.source = null; this._zero(); this.fresh = []; this.firm = 0; this.step = 0;
    if (this.runs) { this.place = this.count + 1 - this.base; this.runs = false; }
    this.begins = this.isStart = false;
  }
  _floor() { return Math.max(this.sigma, 0.00012 * this.rate); }
  _tick(t) {
    const gap = t - this.last;
    this.last = t; this.count++;
    if (this.begins) {
      this.base = this.count - this.place; this.runs = true; this.begins = false;
      if (this.isStart) { this.isStart = false; this.starts++; }
    }
    if (this.fresh.length && gap > Math.max(0.25 * this.rate, 6 * this.step)) { this._zero(); this.fresh = []; }      // it stopped and came back
    const p = { x: this.count, t };
    this.fresh.unshift(p); this.fresh.length = Math.min(this.fresh.length, MIN);
    if (this.points.length >= NEW + 2) {
      const r = t - (this.midT + (this.count - this.midX) * this.step), floor = this._floor();
      this.far.unshift(r); this.far.length = Math.min(this.far.length, NEW + 1);
      this.streak++;
      const f = this.far.slice(0, NEW), sum = f.reduce((a, x) => a + Math.abs(x), 0), most = Math.max(...f.map(Math.abs));
      // the last ones all off to the same side; after a mere hold-up the ticks behind come together and it returns to the line
      if (this.streak >= NEW && f.every(x => Math.abs(x) > 1.5 * floor && x > 0 === r > 0) && sum > 2.5 * NEW * floor && Math.abs(r) > 0.6 * most) { this._other(r); return; }
      this.wait = 0;
      if (Math.abs(r) > Math.max(5 * floor, 0.002 * this.rate)) return;                     // a stray one is not used
    }
    this._add(p); this._fit(); this._publish();
  }
  _add(p) { this.points.push({ ...p }); if (this.points.length > N) this.points.shift(); this.measured++; }
  // the tempo changed, or a tick was lost, or a moment
  _other(r) {
    const f = this.far, floor = this._floor();
    let m = 0, b = 0, bent = 0;
    for (let i = 0; i < NEW; i++) { m += f[i] / NEW; b += f[i] * middle(i) / (NEW * (NEW * NEW - 1) / 12); }
    for (let i = 0; i < NEW; i++) bent = Math.max(bent, Math.abs(f[i] - m - b * middle(i)));
    if (bent > 2.5 * floor && ++this.wait <= MIN) return;                                   // old ones still among the last
    this.wait = 0;
    // a clean step (those before in place, the last all off by the same): the tempo is the same
    if (this.measured >= 2 * TICKS && this.count - this.corrected >= MIN && Math.abs(m) > Math.max(4 * floor, 2 * NEW * Math.abs(b)) && Math.abs(f[NEW] ?? 0) < 0.5 * Math.abs(m)) { this._shift(m); return; }
    const before = this.step, w = this.fresh;
    // speeding up, no line lasts long enough to be told: the average of the last half beat is
    const steady = this.measured < MIN && w.length === MIN && this._straight();
    this._zero();
    if (steady && this._tell(this.rate * 60 / TICKS * (MIN - 1) / (w[0].t - w[MIN - 1].t))) this.firm = 0;
    for (let i = NEW - 1; i >= 0; i--) this._add(w[i]);
    this._fit();
    if (Math.abs(this.step / before - 1) < 0.03) this._lost(r / before);
  }
  _straight() {
    const w = this.fresh, step = (w[0].t - w[MIN - 1].t) / (w[0].x - w[MIN - 1].x);
    let low = 0, high = 0;
    for (const p of w) { const e = p.t - w[0].t - step * (p.x - w[0].x); low = Math.min(low, e); high = Math.max(high, e); }
    return high - low < 6 * Math.max(this.jitter, 0.00012 * this.rate);
  }
  // the same tempo off by a whole number of ticks: they were lost on the way
  _lost(ticks) { const k = Math.round(ticks); if (k && Math.abs(ticks - k) < 0.2) this.base -= k; }
  _shift(m) {
    const w = this.fresh;
    while (this.points.length && this.points.at(-1).x >= w[NEW - 1].x) { this.points.pop(); this.measured--; }
    for (const p of this.points) p.t += Math.round(m);
    for (let i = NEW - 1; i >= 0; i--) this._add(w[i]);
    this._lost(m / this.step);
    this.streak = 0; this.far = []; this.corrected = this.count;
    this._fit();
  }
  _fit() {
    const ps = this.points, n = ps.length, o = ps[n - 1];
    let mx = 0, mt = 0, xx = 0, xt = 0, s = 0, before = 0;
    for (const p of ps) { mx += (p.x - o.x) / n; mt += (p.t - o.t) / n; }
    this.midX = o.x + mx; this.midT = o.t + mt;
    if (n < 2) return;
    for (const p of ps) { const x = p.x - o.x - mx; xx += x * x; xt += x * (p.t - o.t - mt); }
    this.step = xt / xx;
    ps.forEach((p, i) => { const e = p.t - o.t - (p.x - o.x) * this.step; if (i) s += (e - before) ** 2; before = e; });
    this.sigma = Math.sqrt(s / (2 * (n - 1)));
  }
  // told as the measure gets better, not at every tick
  _publish() {
    if (this.step <= 0 || this.measured < this.next) return;
    while (this.next <= this.measured) this.next += Math.min(this.next, N);
    if (this.sigma >= 0.3 * this.step) return;                                              // that is no clock
    const v = this.rate * 60 / (this.step * TICKS), n = this.points.length;
    if (this.measured < this.firm && (this.sigma > 1.5 * Math.max(this.jitter, 0.00012 * this.rate)
      || Math.abs(v / this.bpm - 1) < 4 * Math.max(this.sigma, this.jitter) / this.step * Math.sqrt(12 / n ** 3))) return;
    if (!this._tell(v)) return;
    this.firm = Math.min(this.measured, N); this.jitter = this.sigma;
  }
  _tell(v) {
    if (!(v > BPM_MIN - 0.5 && v < BPM_MAX + 0.5)) return false;
    v = Math.min(BPM_MAX, Math.max(BPM_MIN, v));
    const whole = Math.round(v);
    if (this.measured >= 2 * TICKS && Math.abs(v - whole) < 0.03) v = whole;                // nearly always a round number
    if (v === whole ? this.bpm !== v : Math.abs(v - this.bpm) > 0.0001 * v) this.bpm = v;
    return this.active = true;
  }
}
