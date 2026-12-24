// DI riff player (Looper page): drop a dry guitar recording (.wav or any file the browser can decode), mark the part to
// repeat, and loop it into an output (the GP-5's USB output where the browser can choose one). The GP-5 mixes USB
// playback after the effects chain, so the loop is heard unprocessed. Plays only what was dropped; nothing is recorded or uploaded.
import { audioOutput, mountOutputPicker } from './audio_output.js?v=1.18.44';
import { backingHelpButton } from './usb_backing.js?v=1.18.44';
const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text != null) e.textContent = text; return e; };
/** Shortest loop the player keeps (s): shorter regions are widened from the start. */
export const MIN_LOOP = 0.05;
/** A loop region inside a file of `duration` s: start and end clamped to the file, end at least MIN_LOOP after start. */
export function loopRegion(duration, start, end) {
  const d = Math.max(0, Number(duration) || 0);
  if (d <= MIN_LOOP) return { start: 0, end: d };
  let s = Math.min(Math.max(0, Number(start) || 0), d - MIN_LOOP);
  let e = Number.isFinite(Number(end)) && Number(end) > 0 ? Math.min(Number(end), d) : d;
  if (e - s < MIN_LOOP) e = Math.min(d, s + MIN_LOOP);
  return { start: s, end: e };
}
/** Where a loop playing since `since` (context time) from `offset` is now, folded into the region. */
export function loopPosition({ start, end }, offset, elapsed) {
  const len = end - start, p = offset + Math.max(0, elapsed);
  return p < end || len <= 0 ? p : start + ((p - start) % len);
}
export function clock(s) { const m = Math.floor(s / 60), r = s - 60 * m; return `${m}:${r.toFixed(2).padStart(5, '0')}`; }

export class DiPlayer {
  constructor({ AudioContextClass = globalThis.AudioContext } = {}) { this.AC = AudioContextClass; this.ctx = null; this.buffer = null; this.src = null; this.gainValue = 0.8; this.sinkId = ''; this.region = { start: 0, end: 0 }; this.offset = 0; }
  get duration() { return this.buffer?.duration ?? 0; }
  get playing() { return !!this.src; }
  context() {
    if (!this.ctx) {
      this.ctx = new this.AC({ latencyHint: 'interactive' }); this.gain = this.ctx.createGain(); this.gain.gain.value = this.gainValue; this.gain.connect(this.ctx.destination);
      if (this.sinkId && typeof this.ctx.setSinkId === 'function') this.ctx.setSinkId(this.sinkId).catch(() => {});   // the output chosen before the first file
    }
    return this.ctx;
  }
  async load(bytes) {
    this.stop();
    const buf = await this.context().decodeAudioData(bytes instanceof ArrayBuffer ? bytes : bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength));
    this.buffer = buf; this.region = loopRegion(buf.duration, 0, buf.duration); this.offset = 0;
    return buf.duration;
  }
  setRegion(start, end) {
    const was = this.playing; if (was) this.pause();
    this.region = loopRegion(this.duration, start, end);
    if (this.offset < this.region.start || this.offset >= this.region.end) this.offset = this.region.start;
    if (was) this.play();
    return this.region;
  }
  setGain(v) { this.gainValue = Math.min(1, Math.max(0, Number(v) || 0)); if (this.gain) this.gain.gain.value = this.gainValue; }
  /** Send the player to an output device; false when the browser cannot choose one. */
  async setSink(id) {
    this.sinkId = id || '';
    const c = this.context(); if (typeof c.setSinkId !== 'function') return false;
    await c.setSinkId(this.sinkId); return true;
  }
  play() {
    if (!this.buffer || this.src) return false;
    const c = this.context(); c.resume?.();
    const s = c.createBufferSource(); s.buffer = this.buffer; s.loop = true; s.loopStart = this.region.start; s.loopEnd = this.region.end;
    s.connect(this.gain);
    const from = this.offset >= this.region.start && this.offset < this.region.end ? this.offset : this.region.start;
    s.start(0, from); this.src = s; this.since = c.currentTime; this.from = from;
    return true;
  }
  position() { return this.src ? loopPosition(this.region, this.from, this.ctx.currentTime - this.since) : this.offset; }
  pause() { if (!this.src) return; this.offset = this.position(); this.src.stop(); this.src.disconnect?.(); this.src = null; }
  stop() { this.pause(); this.offset = this.region.start; }
}

/** The player's panel. hooks: { toast(text, kind), choice (the shared output, audio_output.js) }. */
export function mountDiPlayer(root, hooks = {}, player = new DiPlayer()) {
  root.replaceChildren();
  const choice = hooks.choice || audioOutput;
  const head = el('div', 'panelhead flat'); head.append(el('div')); head.firstChild.append(el('h2', null, 'DI riff player'), el('div', 'micro', 'Loop a dry recording from this computer to play along with.'));
  const drop = el('label', 'drop small'); const input = el('input'); input.type = 'file'; input.accept = 'audio/*,.wav'; input.hidden = true;
  const name = el('b', null, 'Drop a dry guitar or bass recording (.wav)'); drop.append(input, el('span', 'symbol', '♪'), name, el('small', null, 'Mono or stereo, any sample rate · or click to choose'));
  drop.firstChild.nextSibling.setAttribute('aria-hidden', 'true');
  const row = (label, ...kids) => { const r = el('label', 'blendrow'); r.append(el('span', 'inputlabel', label), ...kids); return r; };
  const num = (max) => { const i = el('input'); i.type = 'number'; i.min = '0'; i.step = '0.01'; i.max = String(max); i.value = '0'; return i; };
  const start = num(0), end = num(0), len = el('output', 'micro', '');
  const playBtn = el('button', 'btn primary small', 'Play'); playBtn.type = 'button';
  const stopBtn = el('button', 'btn ghost small', 'Stop'); stopBtn.type = 'button';
  const vol = el('input'); vol.type = 'range'; vol.min = '0'; vol.max = '1'; vol.step = '0.05'; vol.value = String(player.gainValue);
  const outRow = row('Output'); outRow.classList.add('outrow');
  outRow.firstChild.append(' ', backingHelpButton({ toast: hooks.toast }, { link: true }));   // the guide, beside the label: the strip has no room for more
  const pos = el('output', 'micro', '');
  const acts = el('div', 'actions'); acts.append(playBtn, stopBtn, pos);
  const ctrls = el('div', 'blendgrid');
  ctrls.append(row('Loop start (s)', start), row('Loop end (s)', end, len), row('Volume', vol), outRow);
  root.append(head, drop, ctrls, acts, el('p', 'hint', 'The file stays on this computer. With the GP-5 as the output, the loop comes out of the pedal in its USB playback mix, after the effects chain: the preset does not change it.'));
  const enable = on => { for (const e of [start, end, playBtn, stopBtn]) e.disabled = !on; };
  enable(false);
  const show = () => { const r = player.region; len.textContent = `${(r.end - r.start).toFixed(2)} s loop`; playBtn.textContent = player.playing ? 'Pause' : 'Play'; };
  let raf = 0;
  const tick = () => { pos.textContent = player.buffer ? `${clock(player.position())} / ${clock(player.duration)}` : ''; if (player.playing) raf = requestAnimationFrame(tick); };
  async function take(f) {
    if (!f) return;
    try {
      const d = await player.load(await f.arrayBuffer());
      name.textContent = f.name; start.max = end.max = String(d.toFixed(2)); start.value = '0'; end.value = d.toFixed(2); enable(true); show(); tick();
    } catch { hooks.toast?.(`${f.name} could not be read as audio.`, 'bad'); }
  }
  input.onchange = e => { const f = e.target.files[0]; e.target.value = ''; take(f); };
  for (const ev of ['dragenter', 'dragover']) drop.addEventListener(ev, e => { e.preventDefault(); drop.classList.add('over'); });
  for (const ev of ['dragleave', 'drop']) drop.addEventListener(ev, e => { e.preventDefault(); drop.classList.remove('over'); });
  drop.addEventListener('drop', e => { e.stopPropagation(); take(e.dataTransfer.files[0]); });
  const region = () => { const r = player.setRegion(Number(start.value), Number(end.value)); start.value = r.start.toFixed(2); end.value = r.end.toFixed(2); show(); };
  start.onchange = end.onchange = region;
  playBtn.onclick = () => { if (player.playing) player.pause(); else player.play(); show(); cancelAnimationFrame(raf); tick(); };
  stopBtn.onclick = () => { player.stop(); show(); tick(); };
  vol.oninput = () => player.setGain(vol.value);
  // One output for the website's players (audio_output.js): chosen here, on the Drums page, in the Looper or in the guide.
  player.sinkId = choice.id;
  choice.subscribe(async id => { if (!player.ctx) { player.sinkId = id; return; } try { await player.setSink(id); } catch (e) { hooks.toast?.(`Could not use that output: ${e.message || e}`, 'bad'); } });
  mountOutputPicker(outRow, { choice, toast: hooks.toast, mediaDevices: hooks.mediaDevices ?? globalThis.navigator?.mediaDevices, canChoose: hooks.canChoose });
  return player;
}
