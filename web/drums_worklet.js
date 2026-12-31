// AudioWorklet for the Drums page: runs DrumsEngine (drums_engine.js) on the audio clock and posts
// its state about 20 times a second for the beat dots and the transport. The page sends settings,
// presets and orders; nothing is allocated or timed in the page's main thread while this runs.
import { DrumsEngine, ponerPropio } from './drums_engine.js?v=1.21.25';
import { MidiClock } from './midi_clock.js?v=1.21.25';

class DrumsProcessor extends AudioWorkletProcessor {
  constructor() {
    super();
    this.engine = new DrumsEngine(sampleRate);
    this.next = 0;
    this.clock = new MidiClock(sampleRate); this.starts = 0;     // an external MIDI clock, when the page follows one
    this.port.onmessage = ({ data: m }) => {
      if (m.cmd === 'tick') { this.clock.receive(m); return; }
      switch (m.cmd) {
        case 'clock': this.clock.on = !!m.on; break;
        case 'settings': this.engine.setSettings(m.settings ?? m); break;
        case 'setting': this.engine.setSettings({ [m.key]: m.value }); break;
        case 'preset': this.engine.applyPreset(m.preset); break;
        case 'kit': this.engine.setMuestras(m.kit, m.index); break;            // a recorded kit (leerKit)
        case 'style': ponerPropio(m.place, m.rhythm); break;                   // one of the user's rhythms, or null
        case 'hit': this.engine.tocarPieza(m.piece, m.velocity); return;       // a MIDI pad
        case 'order': this.engine.order(m.order); break;
        case 'reset': this.engine.reset(); break;
        case 'state': break;
      }
      this.post(true);
    };
  }
  post(now) {
    if (!now && currentFrame < this.next) return;
    this.next = currentFrame + sampleRate / 20;
    this.port.postMessage({ state: this.engine.snapshot() });
  }
  process(inputs, outputs) {
    const out = outputs[0];
    if (!out || !out[0]) return true;
    this.clock.advance(currentFrame);
    this.engine.seguir(this.clock, currentFrame);
    if (this.starts !== this.clock.starts) { this.starts = this.clock.starts; this.engine.alUno(); }
    this.engine.process(out[0], out[1] || out[0], out[0].length);
    this.post(false);
    return true;
  }
}
registerProcessor('frost-drums', DrumsProcessor);
