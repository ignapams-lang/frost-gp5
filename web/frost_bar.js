// Frost web, skin Frost on a computer: one bar. The page links share their row with two buttons: Connect (USB cable or
// Bluetooth; once connected, a green light and Reconnect) and the menu (skin, language, Firmware, bug report, GitHub, Ko-fi).
// The connection's state in words and About & credits sit in the footer. The buttons press the page's own controls, which the
// other skins show in their top bar: one behaviour, two places, as in phone_menu.js. studio.css shows it only where it belongs.
import { dropMenu } from './drop_menu.js?v=1.18.40';

const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text) e.textContent = text; return e; };
const item = (text, role = 'menuitem', tag = 'button') => { const b = el(tag, 'fbitem', text); if (tag === 'button') b.type = 'button'; b.tabIndex = -1; b.setAttribute('role', role); return b; };
const GEAR = '<svg viewBox="0 0 24 24" aria-hidden="true" focusable="false"><path d="M4 7h16M4 12h16M4 17h16"/></svg>';

export function startFrostBar() {
  const $ = id => document.getElementById(id), side = document.querySelector('.sidebar');
  const status = $('status'), words = $('status-text'), usbReal = $('connect'), bleReal = document.querySelector('.topright [data-connect-ble]');
  const bar = el('div', 'frostbar');

  // ---- Connect: what it says follows the page's status; what it opens presses the page's own buttons
  const cbox = el('div', 'fbbox'), cbtn = el('button', 'btn fbconnect'), dot = el('span', 'fbdot'), word = el('span', 'fbword', 'Connect'), said = el('span', 'fbsaid'), cmenu = el('div', 'fbmenu');
  cbtn.type = 'button'; cmenu.id = 'frostbar-connect'; cmenu.setAttribute('aria-label', 'Connect GP-5');
  dot.setAttribute('aria-hidden', 'true'); said.setAttribute('data-i18n-skip', ''); said.hidden = true;   // copied already translated
  cbtn.append(dot, word, said);
  const usb = item('USB cable'), ble = item('Bluetooth'), again = item('Reconnect');
  const install = item('Install Frost', 'menuitem', 'a'); install.href = '#firmware';   // a pedal still on Valeton firmware starts here
  cmenu.append(usb, ble, again, install); cbox.append(cbtn, cmenu);
  const fill = () => {
    const on = status.dataset.kind === 'ok' && !status.hasAttribute('data-ready');
    usb.hidden = on; ble.hidden = on || bleReal.hidden; again.hidden = !on; install.hidden = $('install-start').hidden; usb.title = usbReal.title;
  };
  const openConnect = dropMenu(cbtn, cmenu, { before: fill });
  const press = (b, target, shut) => b.addEventListener('click', () => { shut(false); target.click(); });   // inside the press: the browser's own chooser needs it
  press(usb, usbReal, openConnect); press(ble, bleReal, openConnect); press(again, usbReal, openConnect);
  install.addEventListener('click', () => openConnect(false));

  // ---- the menu
  const mbox = el('div', 'fbbox'), mbtn = el('button', 'btn fbmore'), menu = el('div', 'fbmenu');
  mbtn.type = 'button'; mbtn.innerHTML = GEAR; mbtn.title = 'Menu'; mbtn.setAttribute('aria-label', 'Menu'); menu.id = 'frostbar-menu'; menu.setAttribute('aria-label', 'Menu');
  const openMenu = dropMenu(mbtn, menu, { before: () => { for (const p of paints) p(); } }), paints = [];
  // a select of the other skins' top bar as a group of choices
  const choice = (title, select, name) => {
    const box = el('div', 'fbgroup'), row = el('div', 'fbrow'); box.setAttribute('role', 'group'); box.setAttribute('aria-label', title);
    for (const o of select.options) {
      const b = item(name(o), 'menuitemradio'); b.dataset.value = o.value; b.setAttribute('data-i18n-skip', '');
      b.addEventListener('click', () => { openMenu(false); if (select.value === o.value) return; select.value = o.value; select.dispatchEvent(new Event('change', { bubbles: true })); });
      row.append(b);
    }
    paints.push(() => { for (const b of row.children) b.setAttribute('aria-checked', String(b.dataset.value === select.value)); });
    box.append(el('div', 'fbtitle', title), row); return box;
  };
  const link = (text, from) => { const a = item(text, 'menuitem', 'a'); a.href = from.getAttribute('href'); for (const k of ['target', 'rel']) if (from[k]) a[k] = from[k]; a.addEventListener('click', () => openMenu(false)); return a; };
  const firmware = link('Firmware', side.querySelector('a[data-view="firmware"]')), bug = item('Report a bug');
  firmware.dataset.view = 'firmware';   // app.js marks the page shown
  press(bug, $('bug-open'), openMenu);
  menu.append(choice('Skin', $('skin'), o => o.textContent.replace(/^.*·\s*/, '')), choice('Language', document.querySelector('[data-lang-select]'), o => o.textContent),
    firmware, bug, link('Frost on GitHub', $('github-link')), link('♥ Support Frost', side.querySelector('.donate')));
  mbox.append(mbtn, menu); bar.append(cbox, mbox); side.append(bar);

  // ---- the state, on the button and in the footer
  const foot = $('bar-state-text'), footBox = $('bar-state');
  const paint = () => {
    const kind = status.dataset.kind, ready = status.hasAttribute('data-ready'), on = kind === 'ok' && !ready, copy = kind === 'busy' || kind === 'error';
    cbtn.dataset.kind = ready ? 'ready' : kind; cbtn.disabled = usbReal.disabled; cbtn.classList.toggle('primary', ready);
    const text = on ? 'Connected' : 'Connect';
    if (word.dataset.en !== text) { word.dataset.en = text; word.textContent = text; }
    word.hidden = copy; said.hidden = !copy; if (said.textContent !== words.textContent) said.textContent = words.textContent;
    if (cbtn.title !== words.textContent) cbtn.title = words.textContent;
    footBox.dataset.kind = kind; if (foot.textContent !== words.textContent) foot.textContent = words.textContent;
    if (!cmenu.hidden) { if (cbtn.disabled) openConnect(false); else fill(); }
  };
  new MutationObserver(paint).observe(status, { attributes: true, attributeFilter: ['data-kind', 'data-ready'], childList: true, characterData: true, subtree: true });
  new MutationObserver(paint).observe(usbReal, { attributes: true, attributeFilter: ['disabled'] });
  new MutationObserver(paint).observe(bleReal, { attributes: true, attributeFilter: ['hidden'] });
  paint();

  // Where the links show their icons alone (narrow windows), the name is the tooltip
  const narrow = matchMedia('(min-width: 761px) and (max-width: 1000px)'), links = [...document.querySelectorAll('#nav a[data-view]')];
  const hint = $('studio-live-text'), hintText = hint.textContent;   // the footer cuts it when it is short of room
  const tips = () => {
    const frost = document.documentElement.dataset.skin === 'frost', icons = frost && narrow.matches;
    if (!frost) hint.removeAttribute('title'); else if (!hint.title) hint.title = hintText;
    for (const a of links) {
      const name = a.lastChild.textContent.trim();   // the first child is the icon
      if (!icons) a.removeAttribute('title'); else if (a.title !== name) a.title = name;
    }
  };
  narrow.addEventListener('change', tips); new MutationObserver(tips).observe(document.documentElement, { attributes: true, attributeFilter: ['data-skin', 'lang'] });
  new MutationObserver(tips).observe($('nav'), { childList: true, characterData: true, subtree: true }); tips();
}
