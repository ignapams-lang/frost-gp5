// Frost web on a phone: a page longer than the screen is cut in sections, picked with a row of buttons under the top bar,
// so nothing scrolls but the section on screen. This only builds the buttons and keeps the choice on the page as
// data-section; mobile.css hides the other sections, and hides the buttons on anything wider than a phone.
// The Looper has six sections and needs the height for its loops: there one button names the section and opens the list.
import { dropMenu } from './drop_menu.js?v=1.21.21';

export const SECTIONS = {
  live: [['knobs', 'Knobs'], ['effects', 'Effects']],
  presets: [['list', 'Presets'], ['detail', 'Chain'], ['backup', 'Backup']],
  setlists: [['songs', 'Songs'], ['setlist', 'Setlist']],
  controller: [['buttons', 'Buttons'], ['light', 'Lights'], ['connect', 'Connection']],
  looper: [['tracks', 'Tracks'], ['feet', 'Footswitches'], ['tempo', 'Tempo'], ['drums', 'Drum machine'], ['audio', 'Audio'], ['file', 'DI file']],
  metronome: [['play', 'Play'], ['presets', 'Presets'], ['drums', 'Drums'], ['click', 'Click'], ['loops', 'Loops']],
  firmware: [['install', 'Install'], ['file', 'From a file']],
  about: [['credits', 'Credits'], ['support', 'Support'], ['help', 'Help']],
};

export function startSections(doc = document) {
  for (const [view, list] of Object.entries(SECTIONS)) {
    const page = doc.getElementById(`view-${view}`);
    if (!page) continue;
    if (view === 'looper') { page.querySelector(':scope > .heading').after(sectionMenu(doc, page, list)); continue; }
    const row = doc.createElement('div'); row.className = 'phonesections'; row.setAttribute('role', 'group'); row.setAttribute('aria-label', 'Sections of this page');
    const pick = id => { page.dataset.section = id; for (const b of row.children) b.setAttribute('aria-pressed', String(b.dataset.pick === id)); };
    for (const [id, name] of list) {
      const b = doc.createElement('button'); b.type = 'button'; b.dataset.pick = id; b.textContent = name;
      b.addEventListener('click', () => { pick(id); dispatchEvent(new Event('resize')); });   // what is sized from its box measures again
      row.append(b);
    }
    if (view === 'live') { doc.getElementById('live-panel').prepend(row); followChain(doc, pick); }
    else page.querySelector(':scope > :is(.heading, .libhead)').after(row);
    if (view === 'presets') followList(doc, pick);
    pick(list[0][0]);
  }
}

/** One button with the name of the section shown; it opens the list of all of them (arrows, Home, End, Escape; a tap outside closes). */
function sectionMenu(doc, page, list) {
  const make = (tag, cls, text) => { const e = doc.createElement(tag); e.className = cls; if (text) e.textContent = text; return e; };
  const box = make('div', 'phonepick'), btn = make('button', 'ppbtn'), name = make('span', 'ppname'), caret = make('span', 'ppcaret', '\u25BE');
  const menu = make('div', 'ppmenu'); menu.id = `${page.id}-sections`; menu.setAttribute('aria-label', 'Sections of this page');
  btn.type = 'button';
  caret.setAttribute('aria-hidden', 'true'); btn.append(name, caret);
  const items = list.map(([id, text]) => { const b = make('button', 'ppitem', text); b.type = 'button'; b.tabIndex = -1; b.dataset.pick = id; b.setAttribute('role', 'menuitemradio'); return b; });
  menu.append(...items); box.append(btn, menu);
  const pick = id => { page.dataset.section = id; name.textContent = list.find(([x]) => x === id)[1]; for (const b of items) b.setAttribute('aria-checked', String(b.dataset.pick === id)); };
  const open = dropMenu(btn, menu, { doc, start: () => items.find(b => b.dataset.pick === page.dataset.section) });
  for (const b of items) b.addEventListener('click', () => { pick(b.dataset.pick); open(false); dispatchEvent(new Event('resize')); });
  pick(list[0][0]); return box;
}

/** The Frost skin on a phone (studio-phone.css). */
const frostPhone = doc => doc?.documentElement?.dataset?.skin === 'frost'
  && typeof matchMedia === 'function'
  && matchMedia('(max-width: 760px), (max-width: 1000px) and (max-height: 500px)').matches;

/** Open Effects before the empty block's handler tries to focus its search. */
function followChain(doc, pick) {
  doc.getElementById('chain-strip').addEventListener('click', ev => {
    if (frostPhone(doc) && ev.target.closest('.block.empty')) pick('effects');
  }, true);
}

/** Open Knobs when coming from Effects and reveal the controls after a library edit. */
export function showPhoneControls({ keepScroll = false } = {}, doc = globalThis.document) {
  if (!frostPhone(doc)) return;
  const page = doc.getElementById('view-live');
  if (page.hidden || doc.getElementById('live-panel').hidden) return;
  if (page.dataset.section !== 'knobs') page.querySelector('[data-pick="knobs"]').click();
  else if (keepScroll) return;

  const inspector = doc.getElementById('inspector');
  const first = inspector.querySelector('.picker select, .knobrow > .field, .quality-field') || inspector.firstElementChild;
  if (!first) return;
  const top = doc.querySelector('.topbar').getBoundingClientRect().bottom + 8;
  const bottom = doc.getElementById('savebox').getBoundingClientRect().top - 8;
  const panelOffset = inspector.getBoundingClientRect().top - top;
  const controlOffset = first.getBoundingClientRect().bottom - bottom;
  if (panelOffset >= 0 && controlOffset <= 0) return;

  const heading = inspector.querySelector('h2');
  if (heading) {
    heading.tabIndex = -1;
    heading.focus({ preventScroll: true });
  }
  // Scroll just far enough to expose the first control, keeping the chain in view when there is room.
  doc.defaultView.scrollBy(0, panelOffset < 0 ? panelOffset : Math.min(panelOffset, controlOffset));
}

/** Skin Frost: a tap on a preset in the list opens it (its chain and what can be done with it). */
function followList(doc, pick) {
  doc.getElementById('preset-list').addEventListener('click', ev => {
    if (!frostPhone(doc) || !ev.target.closest('tr[data-i]') || ev.target.closest('.c-check')) return;
    pick('detail'); doc.getElementById('view-presets').scrollIntoView({ block: 'start' });
  });
}
