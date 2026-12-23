// Frost web: a button that opens a short list under it (role="menu"). Shared by the phone's Looper sections
// (phone_sections.js) and the Frost skin's one bar (frost_bar.js). Arrows, Home and End move, Escape closes and gives the
// focus back to the button, Tab and a press outside close. Hidden and disabled items are passed over.
export function dropMenu(btn, menu, { doc = document, start = () => null, before = () => {} } = {}) {
  const items = () => [...menu.querySelectorAll('[role^="menuitem"]')].filter(b => !b.hidden && !b.disabled);
  btn.setAttribute('aria-haspopup', 'menu'); btn.setAttribute('aria-expanded', 'false'); btn.setAttribute('aria-controls', menu.id);
  menu.setAttribute('role', 'menu'); menu.hidden = true;
  const open = on => {
    if (menu.hidden !== on) return;
    if (on) before();
    menu.hidden = !on; btn.setAttribute('aria-expanded', String(on));
    if (on) (start() || items()[0])?.focus(); else if (menu.contains(doc.activeElement) || doc.activeElement === doc.body) btn.focus();
  };
  btn.addEventListener('click', () => open(menu.hidden));
  btn.addEventListener('keydown', ev => { if (ev.key === 'ArrowDown' || ev.key === 'ArrowUp') { ev.preventDefault(); open(true); } });
  menu.addEventListener('keydown', ev => {
    const list = items(), at = list.indexOf(doc.activeElement), to = { ArrowDown: at + 1, ArrowUp: at - 1, Home: 0, End: -1 }[ev.key];
    if (to !== undefined) { ev.preventDefault(); list.at(to % list.length)?.focus(); }
    else if (ev.key === 'Escape') { ev.preventDefault(); ev.stopPropagation(); open(false); btn.focus(); }
    else if (ev.key === 'Tab') open(false);
  });
  doc.addEventListener('pointerdown', ev => { if (!menu.hidden && !menu.contains(ev.target) && !btn.contains(ev.target)) { menu.hidden = true; btn.setAttribute('aria-expanded', 'false'); } });
  return open;
}
