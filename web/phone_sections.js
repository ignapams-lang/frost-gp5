// Frost web on a phone: a page longer than the screen is cut in sections, picked with a row of buttons under the top bar,
// so nothing scrolls but the section on screen. This only builds the buttons and keeps the choice on the page as
// data-section; mobile.css hides the other sections, and hides the buttons on anything wider than a phone.
export const SECTIONS = {
  live: [['chain', 'Pedals'], ['knobs', 'Knobs'], ['effects', 'Effects']],
  presets: [['list', 'Presets'], ['detail', 'Chain'], ['backup', 'Backup']],
  usage: [['effects', 'Effects'], ['people', 'People'], ['firmware', 'Firmware']],
  setlists: [['songs', 'Songs'], ['setlist', 'Setlist']],
  controller: [['buttons', 'Buttons'], ['light', 'Lights'], ['connect', 'Connection']],
  looper: [['tracks', 'Tracks'], ['feet', 'Footswitches'], ['tempo', 'Tempo'], ['drums', 'Drums'], ['audio', 'Audio'], ['file', 'DI file']],
  metronome: [['play', 'Metronome'], ['patterns', 'Patterns']],
  firmware: [['install', 'Install'], ['file', 'From a file']],
  about: [['credits', 'Credits'], ['support', 'Support'], ['help', 'Help']],
};

export function startSections(doc = document) {
  for (const [view, list] of Object.entries(SECTIONS)) {
    const page = doc.getElementById(`view-${view}`);
    if (!page) continue;
    const row = doc.createElement('div'); row.className = 'phonesections'; row.setAttribute('role', 'group'); row.setAttribute('aria-label', 'Sections of this page');
    const pick = id => { page.dataset.section = id; for (const b of row.children) b.setAttribute('aria-pressed', String(b.dataset.pick === id)); };
    for (const [id, name] of list) {
      const b = doc.createElement('button'); b.type = 'button'; b.dataset.pick = id; b.textContent = name;
      b.addEventListener('click', () => { pick(id); dispatchEvent(new Event('resize')); });   // what is sized from its box measures again
      row.append(b);
    }
    if (view === 'live') { doc.getElementById('live-panel').prepend(row); followChain(doc, pick); }
    else page.querySelector(':scope > :is(.heading, .libhead)').after(row);
    pick(list[0][0]);
  }
}

/** Skin Frost: the chain has its own section (big pedals) and stays as a row of names over the other two. A tap on a pedal
 *  opens its knobs, one on the empty block opens the effects, and an effect that was added shows in the chain. */
function followChain(doc, pick) {
  const strip = doc.getElementById('chain-strip'), page = doc.getElementById('view-live');
  const frost = () => doc.documentElement.dataset.skin === 'frost' && matchMedia('(max-width: 760px), (max-width: 1000px) and (max-height: 500px)').matches;
  const show = () => strip.querySelector('.block.active')?.scrollIntoView({ inline: 'center', block: 'nearest' });
  strip.addEventListener('click', ev => {
    const b = ev.target.closest('.block'); if (!b || !frost()) return;
    if (b.classList.contains('empty')) pick('effects');   // before the block's own handler: it opens the list only if it shows
    else if (!ev.target.closest('button') && page.dataset.section === 'chain') { pick('knobs'); setTimeout(show, 60); }
  }, true);
  doc.getElementById('fx-palette').addEventListener('click', ev => {
    const b = ev.target.closest('.fxp-item'); if (!b || !frost() || b.classList.contains('wontfit') || ev.target.closest('.fxp-item > :is(button, [role="button"])')) return;
    pick('chain'); for (const ms of [500, 1000, 1700]) setTimeout(show, ms);   // the pedal answers, then the chain is drawn again
  });
}
