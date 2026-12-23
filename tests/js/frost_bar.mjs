// The Frost skin's one bar (frost_bar.js) and its list button (drop_menu.js), without a browser: the keys, the focus, hidden items
// passed over, a press outside; and that every control the bar presses is still on the page.
import assert from 'node:assert/strict';
import fs from 'node:fs/promises';
const root = new URL('../../web/', import.meta.url);
const read = name => fs.readFile(new URL(name, root), 'utf8');
const version = (await read('app.js')).match(/export const VERSION = '([^']+)'/)[1];
const { dropMenu } = await import(new URL(`drop_menu.js?v=${version}`, root));

const doc = { activeElement: null, body: {}, on: {}, addEventListener(k, f) { this.on[k] = f; } };
const node = (more = {}) => ({ attrs: {}, on: {}, hidden: false, disabled: false, setAttribute(k, v) { this.attrs[k] = v; }, addEventListener(k, f) { this.on[k] = f; },
  focus() { doc.activeElement = this; }, contains(x) { return x === this || (this.kids || []).includes(x); }, querySelectorAll() { return this.kids; }, ...more });
const key = k => ({ key: k, preventDefault() {}, stopPropagation() {} });
const [a, b, c, off] = [node(), node({ hidden: true }), node(), node({ disabled: true })], menu = node({ id: 'm', kids: [a, b, c, off] }), btn = node();
let filled = 0;
dropMenu(btn, menu, { doc, before: () => filled++ });
assert.equal(menu.hidden, true); assert.equal(btn.attrs['aria-controls'], 'm'); assert.equal(btn.attrs['aria-haspopup'], 'menu');
btn.on.click(); assert.equal(menu.hidden, false); assert.equal(filled, 1); assert.equal(btn.attrs['aria-expanded'], 'true'); assert.equal(doc.activeElement, a);
menu.on.keydown(key('ArrowDown')); assert.equal(doc.activeElement, c);
menu.on.keydown(key('ArrowDown')); assert.equal(doc.activeElement, a);
menu.on.keydown(key('End')); assert.equal(doc.activeElement, c);
menu.on.keydown(key('Escape')); assert.equal(menu.hidden, true); assert.equal(doc.activeElement, btn);
btn.on.keydown(key('ArrowDown')); assert.equal(menu.hidden, false);
doc.on.pointerdown({ target: a }); assert.equal(menu.hidden, false);
doc.on.pointerdown({ target: node() }); assert.equal(menu.hidden, true); assert.equal(btn.attrs['aria-expanded'], 'false');

const html = await read('index.html');
for (const id of ['status', 'status-text', 'connect', 'install-start', 'skin', 'bug-open', 'github-link', 'bar-state', 'bar-state-text']) assert.ok(html.includes(`id="${id}"`), id);
for (const piece of ['data-connect-ble', 'data-lang-select', 'data-view="firmware"', 'data-view="about"', 'class="btn donate"', 'class="legal"']) assert.ok(html.includes(piece), piece);
// Its words exist in both languages.
for (const code of ['es', 'pt-BR']) { const { text } = (await import(new URL(`lang/${code}.js`, root))).default; for (const w of ['Connect', 'Connected', 'USB cable', 'Reconnect', 'Install Frost', 'Menu', 'Skin', 'Language', 'Report a bug', 'Frost on GitHub', '♥ Support Frost', 'About & credits']) assert.ok(text[w], `${code}: ${w}`); }
console.log('frost_bar ok');
