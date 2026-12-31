// The Drums page's "My drums" dialog: build a kit from your own sounds, load rhythms from a MIDI file of your DAW, and take any rhythm
// out as MIDI. Everything stays in this browser. The work is in drums_files.js; what is kept, in metronome_view.js.
import { GENEROS, PRIMER_PROPIO, NPROPIOS, NKITS_PROPIOS, RITMOS } from './drums_engine.js?v=1.21.25';
import { PIEZAS_KIT, armarKit, leerMidi, armarRitmo, ritmoMidi } from './drums_files.js?v=1.21.25';

const PARTES = [['A', 'Verse'], ['B', 'Chorus'], ['R', 'Fill (its last bar)'], ['F', 'Ending (its last bar)']];

/** Any sound file as { l, r } at 48 kHz. */
async function leerSonido(file) {
  const ctx = new OfflineAudioContext(2, 1, 48000);
  let buf;
  try { buf = await ctx.decodeAudioData(await file.arrayBuffer()); } catch { throw new Error('Could not read ' + file.name); }
  const l = buf.getChannelData(0);
  return { l, r: buf.numberOfChannels > 1 ? buf.getChannelData(1) : l };
}

/** view: { settings, ownKits, ownRhythms, saveKit(k, kit), removeKit(k), saveRhythm(k, rhythm or null) } */
export function openMyDrums(view) {
  let dlg = document.getElementById('mydrums-dialog');
  if (!dlg) {
    dlg = document.createElement('dialog'); dlg.id = 'mydrums-dialog'; dlg.className = 'diagdialog mydrums';
    dlg.setAttribute('aria-labelledby', 'mydrums-title');
    dlg.innerHTML = `<form method="dialog" class="diagform">
      <h2 id="mydrums-title">My drums</h2>
      <p class="hint">Your kits and rhythms stay in this browser.</p>
      <div class="mdcols">
      <section aria-labelledby="md-kit"><h3 id="md-kit">Kit from your sounds</h3>
        <label class="mtfield"><span class="ctllabel">Place</span><select data-role="kitplace"></select></label>
        <div class="mdpieces" data-role="pieces"></div>
        <p class="hint">Several files for one piece are its layers, from soft to hard. WAV, FLAC or MP3, up to 64 MB of sound.</p>
        <div class="diagrow"><button type="button" class="btn primary" data-role="kitbuild">Build kit</button><button type="button" class="btn ghost" data-role="kitremove">Remove</button></div>
        <p class="hint" role="status" data-role="kitstatus"></p>
      </section>
      <section aria-labelledby="md-rhythm"><h3 id="md-rhythm">Rhythm from a MIDI file</h3>
        <label class="mtfield"><span class="ctllabel">Place</span><select data-role="place"></select></label>
        <label class="mtfield"><span class="ctllabel">Name</span><input type="text" maxlength="18" data-role="name" autocomplete="off"></label>
        <label class="mtfield"><span class="ctllabel">Style</span><select data-role="genre"></select></label>
        <label class="mtfield"><span class="ctllabel">Part</span><select data-role="part"></select></label>
        <p class="hint">A drum MIDI file from your DAW (General MIDI, 4/4 or 3/4). Load the verse first; the chorus, fills and ending are added to it.</p>
        <div class="diagrow"><label class="btn primary mdfile">Load a MIDI file<input type="file" accept=".mid,.midi,audio/midi" data-role="midi"></label><button type="button" class="btn ghost" data-role="remove">Remove</button></div>
        <p class="hint" role="status" data-role="status"></p>
        <h3>The rhythm playing now</h3>
        <div class="diagrow"><button type="button" class="btn ghost" data-role="download">Download as MIDI</button><span class="micro" data-role="now"></span></div>
      </section></div>
      <div class="diagrow"><button class="btn ghost" value="close">Close</button></div>
    </form>`;
    document.body.append(dlg);
  }
  const q = r => dlg.querySelector('[data-role="' + r + '"]');
  const say = (role, text, bad = false) => { q(role).textContent = text; q(role).classList.toggle('bad', bad); };
  // ---- kits ----
  const files = PIEZAS_KIT.map(() => []);
  q('pieces').replaceChildren(...PIEZAS_KIT.map((name, p) => {
    const row = document.createElement('div'), title = document.createElement('span'), pick = document.createElement('label'), input = document.createElement('input'), count = document.createElement('span');
    row.className = 'mdpiece'; title.className = 'ctllabel'; title.textContent = name;
    pick.className = 'btn ghost small mdfile'; pick.textContent = 'Choose files'; count.className = 'micro';
    Object.assign(input, { type: 'file', multiple: true, accept: 'audio/*,.wav,.flac,.mp3,.ogg' });
    input.setAttribute('aria-label', 'Sounds for ' + name);
    input.onchange = () => { files[p] = [...input.files]; count.textContent = files[p].length || ''; };
    pick.append(input); row.append(title, pick, count);
    return row;
  }));
  const kitplace = q('kitplace');
  const showKits = () => {
    const at = kitplace.value || '0';
    kitplace.replaceChildren(...Array.from({ length: NKITS_PROPIOS }, (_, k) => new Option('My kit ' + (k + 1) + (view.ownKits[k] ? ' ✓' : ''), String(k))));
    kitplace.value = at; q('kitremove').disabled = !view.ownKits[at];
  };
  kitplace.onchange = () => { say('kitstatus', ''); showKits(); };
  q('kitbuild').onclick = async () => {
    const k = Number(kitplace.value), b = q('kitbuild');
    b.disabled = true; say('kitstatus', 'Reading the sounds…');
    try {
      const piezas = [];
      for (const lista of files) { const hechas = []; for (const f of lista) hechas.push(await leerSonido(f)); piezas.push(hechas); }
      const kit = armarKit(piezas);
      await view.saveKit(k, kit);
      showKits(); say('kitstatus', 'My kit ' + (k + 1) + ' is ready and chosen: ' + kit.golpes + ' sounds.');
    } catch (e) { say('kitstatus', e.message || String(e), true); }
    b.disabled = false;
  };
  q('kitremove').onclick = async () => {
    const k = Number(kitplace.value);
    try { await view.removeKit(k); showKits(); say('kitstatus', 'My kit ' + (k + 1) + ' removed.'); } catch (e) { say('kitstatus', e.message || String(e), true); }
  };
  // ---- rhythms ----
  const place = q('place');
  q('genre').replaceChildren(...GENEROS.slice(0, -1).map((g, i) => new Option(g, String(i))));
  q('part').replaceChildren(...PARTES.map(([v, t]) => new Option(t, v)));
  const showNow = () => { q('now').textContent = RITMOS[view.settings.estilo].nombre; };
  const showRhythms = (fields = true) => {
    const at = place.value || '0', r = view.ownRhythms[at];
    place.replaceChildren(...Array.from({ length: NPROPIOS }, (_, k) => new Option(view.ownRhythms[k]?.nombre || 'My rhythm ' + (k + 1), String(k))));
    place.value = at; q('remove').disabled = !r;
    if (fields) { q('name').value = r?.nombre || 'My rhythm ' + (Number(at) + 1); q('genre').value = String(r?.genero ?? 0); q('part').value = 'A'; }
    showNow();
  };
  place.onchange = () => { say('status', ''); showRhythms(); };
  q('midi').onchange = async e => {
    const file = e.target.files[0], k = Number(place.value), part = q('part');
    e.target.value = '';
    if (!file) return;
    try {
      const name = q('name').value.trim() || 'My rhythm ' + (k + 1);
      view.saveRhythm(k, armarRitmo(leerMidi(await file.arrayBuffer()), part.value, name, Number(q('genre').value), view.ownRhythms[k]));
      showRhythms(false);
      say('status', 'Loaded and chosen. You can add another part.');
    } catch (err) { say('status', err.message || String(err), true); }
  };
  q('remove').onclick = () => { view.saveRhythm(Number(place.value), null); showRhythms(); say('status', 'Removed.'); };
  q('download').onclick = () => {
    const a = document.createElement('a'), url = URL.createObjectURL(new Blob([ritmoMidi(view.settings.estilo)], { type: 'audio/midi' }));
    a.href = url; a.download = RITMOS[view.settings.estilo].nombre.replace(/[^\w &-]+/g, '-') + '.mid';
    a.click(); setTimeout(() => URL.revokeObjectURL(url), 10000);
  };
  if (view.settings.estilo >= PRIMER_PROPIO) { showRhythms(); place.value = String(view.settings.estilo - PRIMER_PROPIO); }
  say('status', ''); say('kitstatus', ''); showKits(); showRhythms();
  if (!dlg.open) dlg.showModal();
  return dlg;
}
