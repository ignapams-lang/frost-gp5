// Metronome page: a standalone click, outside the Looper (web/metronome.js holds the timing and the scheduling;
// the looper is untouched). The controls keep the looper tempo panel's shape and words (BPM, beats, click
// volume, TAP); the sound goes to the browser's default output, or to a chosen one when the browser can set
// it (AudioContext.setSinkId), so the clicks can play through the GP-5's USB output. It keeps playing while
// another page is shown (only the beat dots wait for this page to be seen again).
import { MetronomeScheduler, normalizeSettings, clampBpm, supportsSinkId } from './metronome.js?v=1.14.0';

const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text != null) e.textContent = text; return e; };
const SETTINGS_KEY = 'frost.metronome';
const GP5 = /GP-5|Open FW|OpenGP5/i;

export class MetronomeView {
  /** hooks: toast(text, kind) */
  constructor(root, hooks = {}) {
    this.root = root; this.hooks = hooks;
    let saved = {};
    try { saved = JSON.parse(localStorage.getItem(SETTINGS_KEY) || '{}'); } catch { saved = {}; }
    this.settings = normalizeSettings(saved);
    this.sinkId = typeof saved.sinkId === 'string' ? saved.sinkId : '';
    this.scheduler = new MetronomeScheduler({ settings: this.settings, sinkId: this.sinkId });
    this.raf = null;
    this.build(); this.renderDots(); this.showSettings(); this.renderStart();
    this.refreshDevices();
    try { navigator.mediaDevices?.addEventListener?.('devicechange', () => this.refreshDevices()); } catch { /* unsupported */ }
  }
  q(role) { return this.root.querySelector(`[data-role="${role}"]`); }
  /** Whether the browser lets the page choose the output device (Chrome's AudioContext.setSinkId). */
  get sinkSupported() {
    return supportsSinkId(globalThis.AudioContext?.prototype) || supportsSinkId(globalThis.webkitAudioContext?.prototype);
  }
  build() {
    this.root.innerHTML = `
      <div class="mtstage panel pad">
        <div class="mttop">
          <div class="mtbpm"><output class="mtbpmbig" data-role="bpmbig">100</output><span>BPM</span></div>
          <div class="mtbeats" data-role="dots" aria-hidden="true"></div>
        </div>
        <div class="mtbeatlabel" data-role="beatlabel" role="status">Ready</div>
        <div class="mtactions">
          <button class="btn primary" type="button" data-role="start">Start</button>
          <button class="btn ghost mttap" type="button" data-role="tap" title="Tap the tempo: the average of the last taps sets the BPM">TAP</button>
        </div>
      </div>
      <fieldset class="ctlpanel mtsettings"><legend>Metronome</legend>
        <div class="lptemporow">
          <label><span class="ctllabel">BPM</span><input type="number" min="40" max="240" step="1" data-role="bpm"></label>
          <label class="mtbpmrange"><span class="ctllabel">Tempo</span><input type="range" min="40" max="240" step="1" data-role="bpmrange"></label>
        </div>
        <div class="lptemporow">
          <label><span class="ctllabel">Beats per bar</span><select data-role="beats"></select></label>
          <label class="lpcheck mtcheck"><input type="checkbox" data-role="accent"> Accent beat 1</label>
        </div>
        <label class="mtvol"><span class="ctllabel">Click volume</span><input type="range" min="0" max="1" step="0.05" data-role="volume"><output data-role="volv"></output></label>
        <label data-role="outrow" hidden><span class="ctllabel">Click output</span><select data-role="out"></select></label>
        <p class="ctlnote">Beat 1 sounds higher when the accent is on. The clicks keep playing while you use other pages. Choose the GP-5's USB output above to hear them through the pedal; otherwise they play on the browser's default output.</p>
      </fieldset>`;
    const beats = this.q('beats');
    for (let i = 1; i <= 12; i++) beats.add(new Option(String(i), String(i)));
    const bpm = this.q('bpm');
    bpm.oninput = e => {                        // while typing, only the slider follows; the field commits on change
      const n = Number(e.target.value);
      if (e.target.value.trim() && Number.isFinite(n)) this.q('bpmrange').value = clampBpm(n);
    };
    bpm.onchange = e => { e.target.value = clampBpm(e.target.value); this.apply({ bpm: e.target.value }); };
    this.q('bpmrange').oninput = e => this.apply({ bpm: Number(e.target.value) });
    beats.onchange = e => { this.apply({ beats: Number(e.target.value) }); this.renderDots(); this.showBeat(-1); };
    this.q('accent').onchange = e => this.apply({ accent: e.target.checked });
    this.q('volume').oninput = e => this.apply({ volume: Number(e.target.value) });
    this.q('tap').onclick = () => {
      const bpm2 = this.scheduler.tap(performance.now());
      if (bpm2 !== null) { this.settings = this.scheduler.settings; this.save(); this.showSettings(); }
    };
    this.q('start').onclick = () => this.toggle();
    this.q('out').onchange = async e => {
      this.sinkId = e.target.value; this.save();
      try {
        if (!await this.scheduler.setSinkId(this.sinkId)) this.hooks.toast?.('This browser cannot change the output while the metronome plays. Stop it, choose again, then Start.', 'bad');
      } catch (err) { this.hooks.toast?.(`Could not use that output: ${err.message || err}`, 'bad'); }
    };
  }
  save() { try { localStorage.setItem(SETTINGS_KEY, JSON.stringify({ ...this.settings, sinkId: this.sinkId })); } catch { /* private mode */ } }
  apply(partial) { this.settings = this.scheduler.setSettings(partial); this.save(); this.showSettings(); }
  sinkLabel() { const s = this.q('out'); return s?.selectedOptions?.[0]?.textContent || ''; }
  /** Fill the output list (only where setSinkId exists): the browser default plus every audio output. */
  async refreshDevices() {
    const row = this.q('outrow'), sel = this.q('out');
    if (!row || !sel) return;
    if (!this.sinkSupported || !navigator.mediaDevices?.enumerateDevices) { row.hidden = true; return; }
    row.hidden = false;
    try {
      const all = await navigator.mediaDevices.enumerateDevices();
      const outs = all.filter(d => d.kind === 'audiooutput');
      sel.replaceChildren(new Option('Default output', ''), ...outs.map((d, i) => new Option(d.label || `Output ${i + 1}`, d.deviceId)));
      sel.value = outs.some(d => d.deviceId === this.sinkId) ? this.sinkId : '';
      this.sinkId = sel.value;
      this.scheduler.sinkId = this.sinkId;   // a vanished device falls back to the default here too
      if (GP5.test(this.sinkLabel())) row.title = "The GP-5's USB output: the clicks play through the pedal";
    } catch { row.hidden = true; }
  }
  // ---- the beat dots: one per beat, beat 1 ringed; the scheduler's due beat lights the next one
  renderDots() {
    const box = this.q('dots'), beats = this.settings.beats;
    box.replaceChildren(...Array.from({ length: beats }, (_, i) => el('span', 'mtbeat' + (i === 0 ? ' first' : ''), String(i + 1))));
  }
  showBeat(beat) {
    this.root.querySelectorAll('.mtbeat').forEach((d, i) => d.classList.toggle('on', i === beat));
    const label = this.q('beatlabel');
    const text = beat >= 0 ? `Beat ${beat + 1} of ${this.settings.beats}` : this.scheduler.running ? 'Starting…' : 'Ready';
    if (label.dataset.en !== text) { label.dataset.en = text; label.textContent = text; }   // the translator rewrites these texts
  }
  renderStart() {
    const b = this.q('start'), on = this.scheduler.running;
    b.textContent = on ? 'Stop' : 'Start';
    b.className = 'btn ' + (on ? 'ghost' : 'primary');
    b.setAttribute('aria-pressed', String(on));
  }
  async toggle() {
    if (this.scheduler.running) {
      this.scheduler.stop(); this._stopPump(); this.renderStart(); this.showBeat(-1); return;
    }
    try {
      await this.scheduler.start();
      this.renderStart(); this._startPump();
    } catch (e) { this.hooks.toast?.(`Could not start the metronome: ${e.message || e}`, 'bad'); }
  }
  _startPump() { if (this.raf == null) this.raf = requestAnimationFrame(() => this._pump()); }
  _stopPump() { if (this.raf != null) cancelAnimationFrame(this.raf); this.raf = null; }
  _pump() {
    this.raf = null;
    if (!this.scheduler.running) return;
    const due = this.scheduler.takeDueBeat();
    if (due) this.showBeat(due.beat);
    this.raf = requestAnimationFrame(() => this._pump());
  }
  /** The controls in step with the settings (a field being typed in is left alone, as on the Looper page). */
  showSettings() {
    const s = this.settings;
    if (document.activeElement !== this.q('bpm')) this.q('bpm').value = s.bpm;
    this.q('bpmbig').textContent = s.bpm;
    this.q('bpmrange').value = s.bpm;
    this.q('beats').value = String(s.beats);
    this.q('accent').checked = s.accent;
    if (document.activeElement !== this.q('volume')) this.q('volume').value = s.volume;
    this.q('volv').textContent = `${Math.round(s.volume * 100)}%`;
  }
}