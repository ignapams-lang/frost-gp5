// Frost web: the skin of the drawn gear and panels (rig.css, [data-skin] on <html>). Frost is the default; the choice
// is remembered in this browser. "color" and "colordark" are the painted pedals (data-skin="color" data-gear="color",
// data-palette="dark" for the dark one, data-palette="poster" for "poster", the light pedals laid out as a poster (color-poster.css, poster.js): color.js, color-shell.css, color-kit.css, color.css, color-ui.css, color-dark.css).
// "posterdark" is the same poster on a near-black sheet with cream ink (data-palette="poster" data-tone="dark").
// The menu names the two poster skins Flat Lite and Flat Noir; the Color skins left the menu on 2026-12-06 (their users get
// the Flat skin of the same light), their styles stay under the Flat ones.
const SKINS = ['frost', 'poster', 'posterdark'];
const KEY = 'frost.skin';
const OLD = { vintage: 'frost', noir: 'frost', studio: 'poster', real: 'poster', color: 'poster', colordark: 'posterdark' };   // migrate removed skins to their supported replacement
const apply = skin => {
  const d = document.documentElement.dataset, poster = skin === 'poster' || skin === 'posterdark', color = skin === 'color' || skin === 'colordark' || poster;
  if (color) d.gear = 'color'; else delete d.gear;   // before data-skin: what watches the skin reads both
  if (skin === 'posterdark') d.tone = 'dark'; else delete d.tone;
  if (skin === 'colordark') d.palette = 'dark'; else if (poster) d.palette = 'poster'; else delete d.palette;
  d.skin = color ? 'color' : skin;
};

export function startSkins() {
  let skin = 'frost';
  try { skin = localStorage.getItem(KEY) || 'frost'; } catch {}
  skin = OLD[skin] || skin;
  if (!SKINS.includes(skin)) skin = 'frost';
  apply(skin);
  const pick = document.getElementById('skin');
  if (!pick) return;
  pick.value = skin;
  pick.addEventListener('change', () => {
    const next = SKINS.includes(pick.value) ? pick.value : 'frost';
    apply(next);
    try { localStorage.setItem(KEY, next); } catch {}
  });
}
