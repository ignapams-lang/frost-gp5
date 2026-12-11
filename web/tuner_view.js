// Tuner page: the guitar the GP-5 sends to this computer by USB (the same input the Looper records from, chosen
// the same way in web/audio_input.js), analysed here with web/tuner.js — the note, its cents off and its frequency
// on this page alone, no loop needed. Start opens the input, Stop (and leaving the page) releases it again.
import { RAW_AUDIO, audioError, fillDeviceSelect, listAudioDevices, probeAudioInput } from './audio_input.js?v=1.14.0';
import { detectPitch, noteOf } from './tuner.js?v=1.14.0';

export class TunerView {
  /** hooks: toast(text, kind) */
  constructor(root, hooks) {
    this.root = root; this.hooks = hooks;
    this.ctx = null; this.stream = null; this.tuner = null; this.starting = false; this.abortStart = false;
    this.build(); this.render();
  }
  q(role) { return this.root.querySelector(`[data-role="${role}"]`); }
  build() {
    this.root.innerHTML = `
      <div class="tunerbar">
        <label><span class="ctllabel">GP-5 input (guitar)</span><select data-role="in" aria-label="GP-5 input (guitar)"></select></label>
        <button class="btn primary small" type="button" data-role="start">Start tuner</button>
        <button class="btn ghost small" type="button" data-role="stop" disabled>Stop</button>
        <span class="tstatus" data-role="status" role="status" aria-live="polite"></span>
      </div>
      <div class="tstage">
        <div class="lptuner" data-role="tunerbox" aria-live="polite">
          <div class="lptnote"><span data-role="tnote">—</span><small data-role="toct"></small></div>
          <div class="lptmeter" aria-hidden="true"><span class="lptmark"></span><span class="lptneedle" data-role="tneedle"></span></div>
          <div class="lptinfo"><span data-role="tcents"></span><span data-role="thz">Play a string</span></div>
        </div>
      </div>
      <p class="ctlnote">Keep DIRECT MONITORING on (GLOBAL SETTINGS → AUDIO) so the guitar is heard from the GP-5 while you tune. Stop releases the microphone, and leaving this page stops the tuner too.</p>`;
    this.q('start').onclick = () => this.start();
    this.q('stop').onclick = () => this.stop();
    this.q('in').onchange = () => { if ((this.tuner || this.ctx) && !this.starting) this.stop().then(() => this.start()); };
  }
  render() {
    const on = !!(this.tuner || this.ctx), starting = this.starting;
    this.q('start').disabled = on || starting;
    this.q('stop').disabled = !on || starting;
    const label = this.q('in').selectedOptions?.[0]?.textContent || '';
    this.q('status').textContent = starting ? 'Starting…' : on ? `Listening to ${label || 'the audio input'} — play a string.`
      : 'Audio off. Plug the GP-5 in by USB and choose Start tuner.';
  }
  async devices() {
    fillDeviceSelect(this.q('in'), await listAudioDevices(), 'audioinput');
  }
  async start() {
    if (this.tuner || this.starting) return;
    this.starting = true; this.abortStart = false; this.render();
    try {
      if (!navigator.mediaDevices?.getUserMedia) throw new Error('This browser cannot run the tuner. Use Chrome or Edge on a computer.');
      if (!this.q('in').value) { await probeAudioInput(); await this.devices(); }
      if (this.abortStart) return;   // stopped (or the page was left) while the input was being asked for
      const inId = this.q('in').value;
      this.stream = await navigator.mediaDevices.getUserMedia({ audio: { ...RAW_AUDIO, deviceId: inId ? { exact: inId } : undefined } });
      if (this.abortStart) { this.stream.getTracks().forEach(t => t.stop()); this.stream = null; return; }
      // The context runs at the input's own rate, as the Looper's does (the GP-5 is 44.1 kHz, many interfaces 48 kHz).
      const rate = this.stream.getAudioTracks()[0]?.getSettings?.().sampleRate || 44100;
      let ctx;
      try { ctx = new AudioContext({ latencyHint: 'interactive', sampleRate: rate }); }
      catch { ctx = new AudioContext({ latencyHint: 'interactive' }); }
      this.ctx = ctx;
      const src = ctx.createMediaStreamSource(this.stream), an = ctx.createAnalyser(), sink = ctx.createGain();
      an.fftSize = 4096; sink.gain.value = 0; src.connect(an); an.connect(sink); sink.connect(ctx.destination);   // pulled, silent
      await ctx.resume();
      if (this.abortStart) { await this.stop(); return; }
      const buf = new Float32Array(an.fftSize), recent = [], live = { src, sink, last: 0, timer: null };
      live.timer = setInterval(() => {
        if (this.tuner !== live) return;
        an.getFloatTimeDomainData(buf);
        const hz = detectPitch(buf, ctx.sampleRate), now = performance.now();
        if (hz) { recent.push(hz); if (recent.length > 5) recent.shift(); live.last = now; }
        else if (now - live.last > 600) recent.length = 0;
        this.show(recent.length ? [...recent].sort((a, b) => a - b)[recent.length >> 1] : null);
      }, 50);   // about 20 readings a second, as on the Looper page
      this.tuner = live;
      this.show(null);
    } catch (e) {
      await this.stop();
      this.hooks.toast?.(audioError(e, { again: 'Start the tuner', where: 'the GP-5 input list' }), 'bad');
    } finally {
      this.starting = false; this.render();
    }
  }
  /** Stop listening and give the microphone back: timer, stream tracks and context all go. */
  async stop() {
    this.abortStart = true;   // a start still opening the input gives it straight back (see start())
    const live = this.tuner; this.tuner = null;
    if (live) { clearInterval(live.timer); try { live.src.disconnect(); live.sink.disconnect(); } catch { /* closed */ } }
    const ctx = this.ctx; this.ctx = null;
    this.stream?.getTracks().forEach(t => t.stop()); this.stream = null;
    if (ctx) try { await ctx.close(); } catch { /* closed */ }
    this.show(null); this.render();
  }
  show(hz) {
    const box = this.q('tunerbox'), n = hz ? noteOf(hz) : null, ok = n && Math.abs(n.cents) < 3;
    const c = !n ? '' : ok ? '#3cf0b4' : Math.abs(n.cents) < 15 ? '#ffb020' : '#ff3b5c';
    box.classList.toggle('ok', !!ok); box.style.setProperty('--tc', c || '#8fa5c0');
    this.q('tnote').textContent = n ? n.name : '—'; this.q('toct').textContent = n ? String(n.octave) : '';
    this.q('tneedle').style.left = `${50 + (n ? Math.max(-50, Math.min(50, n.cents)) : 0)}%`;
    const cents = this.q('tcents'), en = !n ? '' : ok ? 'In tune' : `${n.cents > 0 ? '+' : '−'}${Math.abs(n.cents).toFixed(0)} cents`;
    if (cents.dataset.en !== en) { cents.dataset.en = en; cents.textContent = en; }
    const hzText = this.q('thz'), he = n ? `${hz.toFixed(1)} Hz` : 'Play a string';
    if (hzText.dataset.en !== he) { hzText.dataset.en = he; hzText.textContent = he; }
  }
}
