// Frost web: Skin · Poster (data-palette="poster", color-poster.css). The board is the picture at the top of a poster;
// under it the preset's name is the headline and the pages of the app are the line-up, in columns of two, as on a gig
// poster. This builds that list: links to the same pages as the tab bar (app.js marks the one shown, [data-view]), and
// keeps their names in step with the tab bar's (the language can change). The stylesheet shows it on the poster skin alone,
// at the foot of every page (it replaces the tab bar), with the legal line under it; --pp-foot is its height.
export function startPoster() {
  const head = document.querySelector('#view-live .editor-heading'), nav = document.querySelectorAll('.sidebar .nav a[data-view]');
  if (!head || !nav.length || document.querySelector('.posternav')) return;
  const list = document.createElement('nav');
  list.className = 'posternav'; list.setAttribute('aria-label', 'Pages');
  const foot = document.createElement('div');
  foot.className = 'posterfoot'; foot.append(list);
  (document.querySelector('.app') || document.body).append(foot);
  if (typeof ResizeObserver === 'function') {
    new ResizeObserver(() => document.documentElement.style.setProperty('--pp-foot', `${Math.ceil(foot.getBoundingClientRect().height)}px`)).observe(foot);
    // the Editor's heading stays docked over the line-up on the other pages: they keep its height clear (--pp-sheet)
    new ResizeObserver(() => { const h = Math.ceil(head.getBoundingClientRect().height); if (h) document.documentElement.style.setProperty('--pp-sheet', `${h}px`); }).observe(head);
    // the messages (app.js toast) sit on the board, just above the sheet's edit tools, not behind the line-up at the foot
    const toastAt = () => { const t = head.getBoundingClientRect().top; if (t > 0) document.documentElement.style.setProperty('--pp-toast-bottom', `${Math.round(innerHeight - t + 14)}px`); };
    new ResizeObserver(toastAt).observe(head); addEventListener('resize', toastAt);
    const stage = document.querySelector('.rig .rigstage'); if (stage) new ResizeObserver(toastAt).observe(stage);
  }
  // on the other pages the docked headline names the page, not the preset: each page's name goes in data-p-<view>
  // (color-poster.css shows the one of the page on screen)
  const draw = () => {
    const t = head.querySelector('.studiotitle');
    if (t) for (const a of document.querySelectorAll('.sidebar .nav a[data-view]')) t.setAttribute('data-p-' + a.dataset.view, a.textContent.replace(/^[^\p{L}\p{N}]+/u, '').trim());   // without the link's pictogram
    drawList();
  };
  const drawList = () => list.replaceChildren(...[...document.querySelectorAll('.sidebar .nav a[data-view]')].map(a => {
    const link = document.createElement('a');
    link.href = a.getAttribute('href'); link.dataset.view = a.dataset.view;
    // the pictogram and the name apart: color-poster.css sets every pictogram in the same square
    const icon = document.createElement('span'), name = document.createElement('span');
    icon.className = 'pnicon'; icon.setAttribute('aria-hidden', 'true'); icon.textContent = a.querySelector('.navicon')?.textContent.trim() || '';
    name.className = 'pntext'; name.textContent = a.textContent.replace(/^[^\p{L}\p{N}]+/u, '').trim();
    link.append(icon, name);
    if (a.classList.contains('active')) { link.classList.add('active'); link.setAttribute('aria-current', 'page'); }
    return link;
  }));
  let timer = 0;
  for (const n of document.querySelectorAll('.sidebar .nav')) new MutationObserver(() => { clearTimeout(timer); timer = setTimeout(draw, 30); }).observe(n, { childList: true, subtree: true, characterData: true });
  draw();
  // On a phone the preset's name is the page's title: on one line as wide as the screen (between 34 and 84 px); a name
  // too long for that at 34 px wraps instead. Elsewhere the stylesheet sizes it (the inline size goes).
  const fitName = () => {
    const name = document.getElementById('studio-title-name'), box = name?.closest('.editor-heading');
    if (!name || !box) return;
    name.style.fontSize = ''; name.style.whiteSpace = '';
    if (document.documentElement.dataset.palette !== 'poster' || !matchMedia('(max-width: 760px)').matches || !name.textContent.trim() || name.closest('#view-live')?.hidden) return;   // docked on another page: the stylesheet's slim size
    const pad = parseFloat(getComputedStyle(box).paddingLeft) + parseFloat(getComputedStyle(box).paddingRight);
    const room = box.clientWidth - pad - 18;   // the ® after the name
    name.style.whiteSpace = 'nowrap'; name.style.fontSize = '100px';
    const size = Math.floor(100 * room / Math.max(1, name.scrollWidth));
    if (size >= 34) name.style.fontSize = `${Math.min(84, size)}px`;
    else { name.style.fontSize = '34px'; name.style.whiteSpace = 'normal'; }
  };
  const nameEl = document.getElementById('studio-title-name');
  if (nameEl) {
    new MutationObserver(() => setTimeout(fitName)).observe(nameEl, { childList: true, characterData: true, subtree: true });
    new MutationObserver(() => setTimeout(fitName)).observe(document.documentElement, { attributes: true, attributeFilter: ['data-palette'] });
    addEventListener('resize', () => setTimeout(fitName, 50));
    addEventListener('hashchange', () => setTimeout(fitName, 50));
    if (document.fonts?.ready) document.fonts.ready.then(fitName);
    fitName();
  }
  // Controller: the photo of the Chocolate Plus on its board fills the left of the page, so its words go to the right
  // column: the state and "Send presses" above the footswitch panel, the last press, the note, the GP-5 light and the
  // help under it. Other skins get them back where controller_view.js put them (the nodes move; their handlers stay).
  const ctl = document.getElementById('controller');
  // controller_view.js builds the controller after this runs: wait for it
  const ctlReady = () => ctl.querySelector('.ctlbar') && ctl.querySelector('.ctlpanel');
  const startCtl = () => {
    const bar = ctl.querySelector('.ctlbar'), stage = ctl.querySelector('.ctlstage'), panel = ctl.querySelector('.ctlpanel');
    const top = [...ctl.querySelectorAll('.ctlbar > :is(.ctlstate, .ctlbridge)')];
    const low = [...ctl.querySelectorAll('.ctlstage > :is(.ctllast, .ctlnote, .ctlglow, .ctlhelp)')];
    const side = document.createElement('div'), under = document.createElement('div');
    side.className = 'ctlside'; under.className = 'ctlside ctlunder';
    const place = () => {
      if (!bar || !stage || !panel) return;
      if (document.documentElement.dataset.palette === 'poster') {
        if (side.parentNode !== ctl) { panel.before(side); panel.after(under); }
        side.append(...top); under.append(...low);
      } else if (side.parentNode) {
        bar.prepend(...top); stage.append(...low); side.remove(); under.remove();
      }
    };
    place();
    new MutationObserver(place).observe(document.documentElement, { attributes: true, attributeFilter: ['data-palette'] });
  };
  if (ctl) {
    if (ctlReady()) startCtl();
    else { const wait = new MutationObserver(() => { if (ctlReady()) { wait.disconnect(); startCtl(); } }); wait.observe(ctl, { childList: true }); }
  }
  // a list's names start where its button's text does: --pp-opt-x is the select's own left padding and border, measured as
  // it opens (color-poster.css pads the options with it)
  const alignList = e => {
    const sel = e.target?.closest?.('select');
    if (!sel || document.documentElement.dataset.palette !== 'poster') return;
    const c = getComputedStyle(sel);
    sel.style.setProperty('--pp-opt-x', `${Math.round(parseFloat(c.paddingLeft) + parseFloat(c.borderLeftWidth))}px`);
  };
  document.addEventListener('pointerdown', alignList, true);
  document.addEventListener('focusin', alignList, true);
  // the status pill at the top right is the connect button too: a press (re)connects the GP-5 (the top bar's own
  // Connect / Reconnect button, app.js connect, which the poster hides; it does nothing while that button is disabled)
  const status = document.getElementById('status'), connectBtn = document.getElementById('connect');
  if (status && connectBtn && !status.dataset.poster) {
    status.dataset.poster = '1'; status.tabIndex = 0; status.title = 'Press to reconnect the GP-5';
    const reconnect = () => { if (!connectBtn.disabled && document.documentElement.dataset.palette === 'poster') connectBtn.click(); };
    status.addEventListener('click', reconnect);
    status.addEventListener('keydown', e => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); reconnect(); } });
  }
  // "Search presets" sits with the edit tools at the top right of the sheet, and it is the search box itself: typing in it
  // filters the preset list (app.js pick: its own box is hidden on the poster, this one feeds it), the arrows move in the
  // list, Enter loads, Escape closes. The list opens upwards, its right edge on the pill's.
  const search = document.getElementById('studio-search'), inner = document.getElementById('preset-pick-search'), pickEl = document.getElementById('preset-pick');
  if (search && inner && pickEl && !head.querySelector('.postersearch')) {
    const box = document.createElement('label');
    box.className = 'postersearch'; box.title = 'Search presets (Ctrl+K)';
    box.innerHTML = '<svg viewBox="0 0 20 20" width="16" height="16" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" aria-hidden="true"><circle cx="8.5" cy="8.5" r="5.5"/><path d="M13 13l4 4"/></svg><input type="search" placeholder="Search presets" aria-label="Search presets" autocomplete="off" spellcheck="false" role="combobox" aria-controls="preset-pick-list" aria-expanded="false"><kbd>Ctrl K</kbd>';
    const input = box.querySelector('input');
    head.append(box);
    const shown = () => !!box.offsetParent;
    const place = () => {
      if (!shown()) return;
      const r = box.getBoundingClientRect(), s = document.documentElement.style;
      s.setProperty('--pp-search-r', `${Math.round(innerWidth - r.right)}px`);
      s.setProperty('--pp-search-bottom', `${Math.round(innerHeight - r.top + 8)}px`);
    };
    // the selector's own button opens the list where the page is (the top bar's search would switch to the Editor first)
    const opener = document.getElementById('preset-nav-open');
    const open = () => { if (pickEl.hidden) { place(); (opener || search).click(); } if (shown()) input.focus(); };
    const feed = () => { inner.value = input.value; inner.dispatchEvent(new Event('input', { bubbles: true })); };
    box.addEventListener('pointerdown', e => e.stopPropagation());   // app.js closes the list on a press outside its selector
    input.addEventListener('focus', () => { if (pickEl.hidden) { open(); if (input.value) feed(); } });
    input.addEventListener('click', () => { if (pickEl.hidden) open(); });
    input.addEventListener('input', () => { if (pickEl.hidden) open(); feed(); });
    input.addEventListener('keydown', e => {
      if (!['ArrowDown', 'ArrowUp', 'Enter', 'Escape'].includes(e.key)) return;
      e.preventDefault();
      if (pickEl.hidden) { if (e.key !== 'Escape') open(); return; }
      inner.dispatchEvent(new KeyboardEvent('keydown', { key: e.key, bubbles: true, cancelable: true }));
      if (e.key === 'Escape' || e.key === 'Enter') input.blur();
    });
    // the list opened (here, from Ctrl+K or the top bar) or closed (a preset chosen, a press elsewhere): keep the pill in step
    new MutationObserver(() => {
      input.setAttribute('aria-expanded', String(!pickEl.hidden));
      if (pickEl.hidden) { input.value = ''; return; }
      place();
      if (shown() && document.activeElement !== input) input.focus();
    }).observe(pickEl, { attributes: true, attributeFilter: ['hidden'] });
    addEventListener('resize', place);
  }
  // the arrows beside the number load the previous / next preset: they press the selector's own buttons (#preset-prev /
  // #preset-next, live.js), which the poster hides on the editor
  const title = head.querySelector('.studiotitle'), num = title?.querySelector('.stnum');
  if (num && !title.querySelector('.posterstep')) {
    title.removeAttribute('aria-hidden');
    for (const el of title.querySelectorAll('.stnum, .stname')) el.setAttribute('aria-hidden', 'true');
    const step = document.createElement('span');
    step.className = 'posterstep'; step.setAttribute('role', 'group'); step.setAttribute('aria-label', 'Preset on the pedal');
    const arrow = (dir, label) => {
      const b = document.createElement('button');
      b.type = 'button'; b.className = 'posterarrow ' + dir; b.setAttribute('aria-label', label); b.title = label;
      b.addEventListener('click', () => document.getElementById(dir === 'prev' ? 'preset-prev' : 'preset-next')?.click());
      return b;
    };
    num.before(step);
    step.append(arrow('prev', 'Previous preset'), num, arrow('next', 'Next preset'));
  }
  // a long preset name: the headline gets smaller to fit its column, down to 60 % of its size; past that it is cut with
  // "…" (color-poster.css) instead of running over the buttons beside it
  const name = title?.querySelector('.stname');
  if (name && !name.dataset.fit) {
    name.dataset.fit = '1';
    const fit = () => {
      if (matchMedia('(max-width: 760px)').matches) return;   // a phone: startPoster's fitName sizes it to the screen's width
      name.style.fontSize = '';
      if (document.documentElement.dataset.palette !== 'poster') return;   // the other skins keep their own title
      const room = name.clientWidth, need = name.scrollWidth;
      if (room && need > room) name.style.fontSize = `${Math.max(0.6, room / need).toFixed(3)}em`;
    };
    new MutationObserver(fit).observe(name, { childList: true, characterData: true, subtree: true });
    if (typeof ResizeObserver === 'function') new ResizeObserver(() => requestAnimationFrame(fit)).observe(title);   // next frame: no resize loop
    fit();
  }
}
