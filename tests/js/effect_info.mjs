// Effect info: every effect in the catalog has a description and a list of references, the "i" button
// opens the panel, and the interface languages translate every description (pedal and plugin names stay).
import assert from 'node:assert/strict';
import fs from 'node:fs/promises';
const root = new URL('../../web/', import.meta.url);
const app = await fs.readFile(new URL('app.js', root), 'utf8');
const version = app.match(/export const VERSION = '([^']+)'/)[1];
const catalog = JSON.parse(await fs.readFile(new URL('effects.json', root), 'utf8'));
// What a pedal with today's firmware shows (live.js useCatalog): it has controls the regular catalog does not, such as SPACE's PREDELAY.
const native = JSON.parse(await fs.readFile(new URL('effects-48k.json', root), 'utf8'));
const { INFO, NOTE, LIKE, effectInfo, likeText, infoButton, likeBlock } = await import(new URL(`effect_info.js?v=${version}`, root));
const { COMMON, CONTROLS, TIPS, controlNotes } = await import(new URL(`effect_controls.js?v=${version}`, root));
const { LANGUAGES } = await import(new URL(`lang/index.js?v=${version}`, root));

// The same IDs as effects.json, no more and no fewer.
const ids = Object.keys(catalog.effects).map(Number).sort((a, b) => a - b);
assert.deepEqual(Object.keys(INFO).map(Number).sort((a, b) => a - b), ids);
for (const id of ids) {
  const i = effectInfo(id);
  assert.ok(i.about.length > 20 && i.about.length < 260, `effect ${id} needs a one- or two-sentence description`);
  assert.ok(/[.!]$/.test(i.about), `effect ${id}: the description ends a sentence`);
  assert.ok(Array.isArray(i.like) && i.like.length <= 3, `effect ${id}: up to three references`);
  for (const n of i.like) assert.ok(n.trim() === n && n.length > 2 && !/https?:/.test(n), `effect ${id}: reference "${n}" is a plain name`);
}
assert.equal(effectInfo(9999), null);

// What the controls do: only real controls of that effect, a tip for every effect, whole sentences.
assert.deepEqual(Object.keys(TIPS).map(Number).sort((a, b) => a - b), ids, 'every effect has a tip');
for (const [id, notes] of Object.entries(CONTROLS)) {
  const names = catalog.effects[id] && [catalog, native].flatMap(c => c.effects[id].params.map(p => p.name));
  assert.ok(names, `controls for unknown effect ${id}`);
  for (const [n, t] of Object.entries(notes)) {
    assert.ok(names.includes(n), `effect ${id}: ${n} is not one of its controls`);
    assert.ok(t.length > 8 && t.length < 200 && /[.!]$/.test(t), `effect ${id} ${n}: one short sentence`);
  }
}
for (const t of [...Object.values(COMMON), ...Object.values(TIPS)]) assert.ok(t.length < 200 && /[.!]$/.test(t), `"${t.slice(0, 40)}" is one short sentence`);
assert.ok(controlNotes(9, catalog.effects[9].params).some(([n]) => n === 'MODEL'), 'the screamer explains MODEL');
assert.ok(controlNotes(9, catalog.effects[9].params).some(([n]) => n === 'INSTR'), 'shared controls are explained too');
assert.ok(!controlNotes(9, catalog.effects[9].params).some(([n]) => n === 'LEVEL'), 'plain controls are left out');
const controlTexts = [...new Set([...Object.values(COMMON), ...Object.values(CONTROLS).flatMap(Object.values), ...Object.values(TIPS)])];
assert.ok(/tube screamer/i.test(likeText(9)), 'search finds the screamer by what it resembles');

// The interface languages translate every description and the panel's own words.
for (const lang of LANGUAGES.filter(l => l.load)) {
  const table = (await lang.load()).default;
  for (const t of [LIKE, NOTE, 'Controls', 'Tip', 'What it does and similar pedals', ...ids.map(id => INFO[id][0]), ...controlTexts])
    assert.ok(table.text[t], `${lang.code}: no translation for "${t.slice(0, 60)}"`);
}

// The button and the references, on a minimal DOM: names are marked so the translation leaves them alone.
class El {
  constructor(tag) { this.tag = tag; this.children = []; this.attrs = {}; this.style = { setProperty() {} }; }
  append(...c) { this.children.push(...c); }
  setAttribute(n, v) { this.attrs[n] = String(v); }
  set textContent(v) { this.text = v; }
  addEventListener() {}
  replaceChildren(...c) { this.children = c; }
  showModal() { this.open = true; }
  close() { this.open = false; }
}
const body = new El('body');
globalThis.document = { createElement: tag => new El(tag), body };
const like = likeBlock(56);
assert.ok(like.children.every(c => typeof c === 'object'), 'no bare text nodes');
const names = like.children.filter(c => c.className === 'fx-about-name');
assert.deepEqual(names.map(n => n.text), INFO[56][1]);
assert.ok(names.every(n => 'data-i18n-skip' in n.attrs));
const b = infoButton(9, catalog);
assert.equal(b.tag, 'button'); assert.equal(b.type, 'button');
assert.match(b.attrs['aria-label'], /^About .+: what it does and similar pedals$/);
let stopped = 0; b.onclick({ stopPropagation: () => stopped++, preventDefault() {} });
assert.equal(stopped, 1, 'the info button never presses the card under it');
const panel = body.children[0];
assert.equal(panel.tag, 'dialog'); assert.ok(panel.open, 'the button opens the panel');
const text = [];const walk = e => { if (e.text) text.push(e.text); (e.children || []).forEach(walk); };walk(panel);
assert.ok(text.includes(catalog.effects[9].name) && text.includes(INFO[9][0]) && text.includes(NOTE), 'name, description and note');
assert.ok(text.includes(TIPS[9]) && text.includes(CONTROLS[9].MODEL) && text.includes('LEVEL'), 'the tip, what MODEL does, and LEVEL by name');
const dts = []; const findDt = e => { if (e.tag === 'dt') dts.push(e); (e.children || []).forEach(findDt); }; findDt(panel);
assert.ok(dts.length && dts.every(d => 'data-i18n-skip' in d.attrs), 'control names are never translated');
console.log(`Version ${version}: ${ids.length} effects described, ${ids.filter(id => INFO[id][1].length).length} with references, ${controlTexts.length} control and tip texts`);
