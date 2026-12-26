// Host regression: Frost's panel follows the selected block, not the first amp.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {LiveView, loadCatalog} from '../../web/live.js';
const catalog = JSON.parse(readFileSync(new URL('../../web/effects.json', import.meta.url)));
globalThis.fetch = async () => ({json: async () => catalog});
await loadCatalog();
class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.dataset = {}; this.attrs = {}; this.listeners = {}; this.style = {setProperty() {}}; }
  set textContent(value) { this.text = value; this.children = []; }
  get textContent() { return this.text || ''; }
  append(...children) { this.children.push(...children); }
  prepend(...children) { this.children.unshift(...children); }
  add(child) { this.children.push(child); }
  addEventListener(type, fn) { this.listeners[type] = fn; }
  matches() { return false; }
  setAttribute(name, value) { this.attrs[name] = String(value); }
  getAttribute(name) { return this.attrs[name]; }
}
globalThis.document = {documentElement: {dataset: {skin: 'frost'}}, createElement: tag => new Element(tag)};
globalThis.Option = class { constructor(text, value) { this.text = text; this.value = value; } };
const amp = Object.values(catalog.effects).find(e => /US DELUXE/.test(e.name));
const ampType = Object.entries(catalog.effects).find(([, e]) => e === amp)[0];
const types = [Number(ampType), 3, 255];
const state = {types, order: [0, 1, 2], enabled: [true, true, false], editable: true};
const view = Object.create(LiveView.prototype), fields = [], moves = [], toggles = [];
Object.assign(view, {
  selected: 1, inspector: new Element('div'), chainState: state,
  ui: {}, ctlMask: 0, vals: {},
  live: {slot: async s => ({type: types[s], values: (catalog.effects[types[s]]?.params || []).map(p => p.initial), enabled: !!state.enabled[s]}), cab: async () => ({number: 0})},
  field: (s, p) => { fields.push([s, p]); return new Element('input'); },
  cabField: s => { const e = new Element('select'); e.dataset.cabSlot = s; return e; },
  moveTo: (...a) => moves.push(a), toggle: (...a) => toggles.push(a),
});
assert.equal(view.stripSlot(), 1, 'selecting a cabinet follows the cabinet');
await view.renderInspector();
assert.ok(fields.length > 0);
assert.ok(fields.every(([s]) => s === 1), 'all controls belong to the selected block');
const descendants = e => [e, ...(e.children || []).flatMap(descendants)];
let nodes = descendants(view.inspector);
assert.ok(nodes.some(e => e.dataset.cabSlot === 1), 'CAB selector is in the panel');
nodes.find(e => e.attrs['aria-label'] === 'Move block earlier').onclick();
assert.deepEqual(moves, [[1, 0]]);
nodes.find(e => e.attrs['aria-label']?.endsWith(' on')).onclick();
assert.deepEqual(toggles, [[1, false]], 'panel bypass targets only the selected block');
view.selected = 0; fields.length = 0;
await view.renderInspector();
assert.ok(fields.every(([s]) => s === 0));
nodes = descendants(view.inspector);
assert.equal(nodes.find(e => e.attrs['aria-label'] === 'Move block earlier').disabled, true);
view.selected = 2; fields.length = 0;
await view.renderInspector();
nodes = descendants(view.inspector);
assert.equal(fields.length, 0, 'an empty slot keeps no stale controls');
assert.ok(nodes.some(e => e.textContent === 'Add effect'));
assert.ok(!nodes.some(e => e.textContent === 'Remove'));
assert.equal(nodes.find(e => e.attrs['aria-label'] === 'Move block later').disabled, true);
state.editable = false;
await view.renderInspector();
assert.ok(descendants(view.inspector).filter(e => e.tag === 'button').every(e => e.disabled), 'busy pedal disables every panel action');
const quality = catalog.effects[33].params.find(p => p.name === 'QUALITY'), writes = [];
view.queue = (...args) => writes.push(args);
const field = view.qualityField(0, 6, quality, 0), qualityNodes = descendants(field);
const standard = qualityNodes.find(e => e.tag === 'button' && e.textContent === 'STANDARD');
const enhanced = qualityNodes.find(e => e.tag === 'button' && e.textContent === 'ENHANCED');
const select = qualityNodes.find(e => e.tag === 'select');
assert.equal(enhanced.getAttribute('aria-pressed'), 'true');
standard.onclick(); assert.deepEqual(writes.at(-1), [0, 6, 1]);
assert.equal(standard.getAttribute('aria-pressed'), 'true');
enhanced.onclick(); assert.deepEqual(writes.at(-1), [0, 6, 0]);
select.value = 1; select.listeners.sync();
assert.equal(standard.getAttribute('aria-pressed'), 'true', 'pedal changes update the selected quality button');
const binary = view.workbenchToggleField(0, 4, {name: 'TAIL', min: 0, max: 1, labels: ['ON', 'OFF']}, 1);
const binaryNodes = descendants(binary), switchButton = binaryNodes.find(e => e.tag === 'button'), binarySelect = binaryNodes.find(e => e.tag === 'select');
assert.equal(switchButton.getAttribute('aria-checked'), 'false', 'OFF remains off even when its wire value is 1');
switchButton.onclick(); assert.deepEqual(writes.at(-1), [0, 4, 0]);
assert.equal(switchButton.getAttribute('aria-checked'), 'true');
binarySelect.value = 1; binarySelect.listeners.sync();
assert.equal(switchButton.getAttribute('aria-checked'), 'false', 'pedal-side changes update the Frost switch');
const ctlWrites = [], ctl = Object.create(LiveView.prototype); let ctlEdits = 0;
Object.assign(ctl, {ctlMask: 0, ui: {edited: () => ctlEdits++, refused: () => assert.fail('CTL write refused')},
  live: {setCtl: async mask => { await new Promise(resolve => setTimeout(resolve, 5)); ctlWrites.push(mask); return true; }} });
await Promise.all([ctl.toggleCtl(0), ctl.toggleCtl(1), ctl.toggleCtl(0)]);
assert.deepEqual(ctlWrites, [1, 3, 2], 'rapid assignments preserve every card toggle');
assert.equal(ctl.ctlMask, 2); assert.equal(ctlEdits, 3, 'accepted assignments mark the preset edited');
const queuedCtl = ctl.toggleCtl(2); await ctl.pause(true);
assert.equal(ctl.ctlMask, 6, 'pausing for a save waits for pending CTL assignments'); await queuedCtl;
const unavailable = new Element('button'); unavailable.dataset.slot = 0;
ctl.ctlMask = null; ctl.paintCtl(unavailable, {editable: true});
assert.equal(unavailable.disabled, true, 'old firmware cannot assign CTL');
ctl.ctlMask = 0; ctl.paintCtl(unavailable, {editable: false});
assert.equal(unavailable.disabled, true, 'busy pedal cannot assign CTL');
// The remaining drawn-gear skins do not show a separate control panel.
document.documentElement.dataset.skin = 'color';
document.documentElement.dataset.gear = 'color';
view.selected = 2;
assert.equal(view.stripSlot(), null);
console.log('Frost workbench selection, controls, bypass, move bounds and busy state passed');
