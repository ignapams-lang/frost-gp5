// Frost web on a phone: the button at the foot (it names the page on screen) opens one full-screen menu with everything
// that is not the page itself: connecting the pedal, the skin, the language, every page, the bug report and GitHub.
// It is a modal dialog, so nothing under it takes a tap, and it stays open until a page is picked or it is closed.
// The menu's buttons press the page's own controls (the top bar keeps them on a computer): one behaviour, two places.
const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text) e.textContent = text; return e; };
const button = (cls, text) => { const b = el('button', cls, text); b.type = 'button'; return b; };
const pageName = a => a.textContent.replace(/^[^\p{L}\p{N}]+/u, '').trim();

export function startPhoneMenu() {
  const menu = el('dialog', 'phonemenu'); menu.setAttribute('aria-label', 'Menu');
  const links = () => [...document.querySelectorAll('.sidebar :is(.nav, .utilitynav) a[data-view]')];

  const head = el('div', 'pmhead'), close = button('pmclose', '×'); close.setAttribute('aria-label', 'Close');
  const state = el('span', 'pmstate'); head.append(state, close);
  const connect = el('div', 'pmrow'), ble = button('pmbtn pmmain', 'Bluetooth'), usb = button('pmbtn', 'USB cable');
  connect.append(ble, usb);

  // a select of the top bar as a row of buttons
  const choice = (title, select, name) => {
    const box = el('div', 'pmchoice'), row = el('div', 'pmrow'); box.setAttribute('role', 'group'); box.setAttribute('aria-label', title);
    const paint = () => { for (const b of row.children) b.setAttribute('aria-pressed', String(b.dataset.value === select.value)); };
    for (const o of select.options) {
      const b = button('pmbtn', name(o)); b.dataset.value = o.value; b.setAttribute('data-i18n-skip', '');
      b.addEventListener('click', () => { select.value = o.value; select.dispatchEvent(new Event('change', { bubbles: true })); paint(); setTimeout(fill, 150); });
      row.append(b);
    }
    box.append(el('div', 'pmtitle', title), row); box.paint = paint; return box;
  };
  const skin = choice('Skin', document.getElementById('skin'), o => o.textContent.replace(/^.*·\s*/, ''));
  const lang = choice('Language', document.querySelector('[data-lang-select]'), o => o.textContent);

  const pages = el('nav', 'pmpages'); pages.setAttribute('aria-label', 'Pages');
  const foot = el('div', 'pmrow'), bug = button('pmbtn', 'Report a bug'), git = el('a', 'pmbtn', 'GitHub');
  git.href = document.getElementById('github-link').href; git.target = '_blank'; git.rel = 'noopener';
  foot.append(bug, git);
  menu.append(head, connect, skin, lang, pages, foot); document.body.append(menu);

  function fill() {
    state.textContent = document.getElementById('status-text').textContent; state.dataset.kind = document.getElementById('status').dataset.kind;
    ble.hidden = document.querySelector('.topright [data-connect-ble]').hidden;
    ble.disabled = usb.disabled = document.getElementById('connect').disabled;
    skin.paint(); lang.paint();
    pages.replaceChildren(...links().map(a => {
      const l = el('a', 'pmpage'); l.href = a.getAttribute('href'); l.setAttribute('data-i18n-skip', '');
      if (a.classList.contains('active')) l.setAttribute('aria-current', 'page');
      const glyph = el('span', 'pmglyph', a.querySelector('.navglyph')?.textContent || ''); glyph.setAttribute('aria-hidden', 'true'); l.append(glyph);   // the Flat skins' pictogram; Frost draws the icon
      const icon = a.querySelector('.navicon svg')?.cloneNode(true); if (icon) l.append(icon);
      l.append(el('span', 'pmname', pageName(a))); return l;
    }));
  }
  const press = (b, target) => b.addEventListener('click', () => { menu.close(); target().click(); });   // inside the tap: the browser's own chooser needs it
  press(ble, () => document.querySelector('.topright [data-connect-ble]'));
  press(usb, () => document.getElementById('connect'));
  press(bug, () => document.getElementById('bug-open'));
  close.addEventListener('click', () => menu.close());
  // Flat on a phone: the state is a light alone (mobile.css). It opens the menu, which says it in words and has both ways to
  // connect; on a computer a press reconnects at once (poster.js), too easy to do by accident under a thumb.
  const light = document.getElementById('status'), flat = () => document.documentElement.dataset.palette === 'poster' && matchMedia('(max-width: 760px), (max-width: 1000px) and (max-height: 500px)').matches;
  const words = document.getElementById('status-text'), tip = light.title;
  const name = () => { if (flat()) { light.title = words.textContent; light.setAttribute('aria-label', words.textContent); } else if (light.hasAttribute('aria-label')) { light.title = tip; light.removeAttribute('aria-label'); } };
  const openFromLight = ev => {
    if (!flat() || (ev.type === 'keydown' && ev.key !== 'Enter' && ev.key !== ' ')) return;
    ev.preventDefault(); ev.stopImmediatePropagation(); fill(); if (!menu.open) menu.showModal();
  };
  for (const type of ['click', 'keydown']) light.addEventListener(type, openFromLight, true);
  new MutationObserver(name).observe(words, { childList: true, characterData: true, subtree: true });
  addEventListener('resize', name); document.addEventListener('skinchange', name); name();
  pages.addEventListener('click', ev => { if (ev.target.closest('a')) menu.close(); });
  matchMedia('(max-width: 760px), (max-width: 1000px) and (max-height: 500px)').addEventListener('change', ev => { if (!ev.matches && menu.open) menu.close(); });

  for (const host of [document.querySelector('.posterfoot'), document.querySelector('.sidebar')].filter(Boolean)) {
    const btn = button('mpagebtn'), icon = el('span', 'mpicon'), name = el('span', 'mpname'), caret = el('span', 'mpcaret', '☰');
    btn.setAttribute('aria-haspopup', 'dialog'); icon.setAttribute('aria-hidden', 'true'); caret.setAttribute('aria-hidden', 'true');
    name.setAttribute('data-i18n-skip', ''); btn.append(icon, name, caret); host.prepend(btn);
    // Flat: on the Editor the button says the preset's name, the headline of a computer (app.js studioTitle)
    const title = host.classList.contains('posterfoot') ? document.getElementById('studio-title-name') : null, panel = document.getElementById('live-panel');
    const label = () => {
      const a = links().find(l => l.classList.contains('active')) || links()[0];
      if (!a) return;
      const preset = title && a.dataset.view === 'live' && !panel.hidden ? title.textContent.trim() : '', text = preset || pageName(a);
      if (name.textContent === text && btn.dataset.page === a.dataset.view && btn.hasAttribute('data-preset') === !!preset) return;
      btn.dataset.page = a.dataset.view; btn.toggleAttribute('data-preset', !!preset); name.textContent = text;
      if (preset) btn.setAttribute('aria-label', `${pageName(a)}: ${preset}`); else btn.removeAttribute('aria-label');
      const svg = a.querySelector('.navicon svg');
      icon.replaceChildren(Object.assign(el('span', 'mpglyph'), { textContent: a.querySelector('.navglyph')?.textContent || '' }), ...(svg ? [svg.cloneNode(true)] : []));
    };
    btn.addEventListener('click', () => { fill(); menu.showModal(); });
    for (const nav of document.querySelectorAll('.sidebar :is(.nav, .utilitynav)')) new MutationObserver(label).observe(nav, { subtree: true, attributes: true, attributeFilter: ['class'], childList: true, characterData: true });   // the page shown, the language
    if (title) {
      new MutationObserver(label).observe(title, { childList: true, characterData: true, subtree: true });
      new MutationObserver(label).observe(panel, { attributes: true, attributeFilter: ['hidden'] });
    }
    label();
  }
}
