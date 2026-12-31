// Test the published shell worker with synthetic caches, network and clients.
// No physical pedal, browser storage or external service is accessed.
import assert from 'node:assert/strict';
import { readFile, writeFile, mkdtemp, rm, cp } from 'node:fs/promises';
import { createHash, webcrypto } from 'node:crypto';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import vm from 'node:vm';
import { preparePages, stagePwa } from '../../tools/prepare_pages.mjs';

const temp = await mkdtemp(path.join(tmpdir(), 'frost-pwa-test-'));
const hash = b => createHash('sha256').update(b).digest('hex');
const scope = 'https://example.test/frost-gp5/';
try {
  const a = path.join(temp, 'a'), b = path.join(temp, 'b'), c = path.join(temp, 'c');
  const first = await preparePages({ out: a });
  const same = await preparePages({ out: b });
  assert.equal(first.web.build, same.web.build, 'identical editor must not trigger phantom update');
  await cp(new URL('../../web/', import.meta.url), c, { recursive: true });
  await writeFile(path.join(c, 'style.css'), (await readFile(path.join(c, 'style.css'), 'utf8')) + '\n/* fictional update */\n');
  const changed = await stagePwa(c);
  assert.equal(changed.version, first.web.version);
  assert.notEqual(changed.build, first.web.build, 'different code must update even at same source version');
  const html = await readFile(path.join(a, 'index.html'), 'utf8');
  assert.ok(html.includes('name="frost-build" content="' + first.web.build + '"'));
  assert.ok(html.includes('app.js?v=' + first.web.version + '-' + first.web.build));
  const manifest = JSON.parse(await readFile(path.join(a, 'manifest.webmanifest'), 'utf8'));
  assert.equal(manifest.scope, './'); assert.equal(manifest.start_url, './'); assert.equal(manifest.display, 'standalone');
  // Manifest IDs resolve relative to the start URL's ORIGIN, not the app's
  // directory. "./" collides with other apps sharing a GitHub Pages origin.
  const manifestUrl = new URL('manifest.webmanifest', scope);
  const start = new URL(manifest.start_url, manifestUrl);
  const identity = new URL(manifest.id, start.origin);
  const otherAppStart = new URL('/Fuel-and-Flow/', start.origin);
  const otherIdentity = new URL('./', otherAppStart.origin);
  assert.equal(identity.href, scope, 'dedicated Frost installed-app identity');
  assert.notEqual(identity.href, otherIdentity.href, 'must not replace a same-origin sibling app');
  assert.ok(html.includes('manifest.webmanifest?v=' + first.web.version + '-' + first.web.build), 'manifest shares release fingerprint');

  for (const icon of manifest.icons) {
    const bytes = await readFile(path.join(a, icon.src));
    const size = parseInt(icon.sizes);
    assert.equal(bytes.readUInt32BE(16), size); assert.equal(bytes.readUInt32BE(20), size);
  }
  const cachesData = new Map();
  const caches = {
    async open(name) {
      if (!cachesData.has(name)) cachesData.set(name, new Map());
      const data = cachesData.get(name);
      return { put: async (k, r) => data.set(k, r.clone()), match: async k => data.get(k)?.clone() };
    },
    keys: async () => [...cachesData.keys()],
    delete: async name => cachesData.delete(name)
  };
  await caches.open('other-app:do-not-delete');
  let directory = a, offline = false, invalid = false, network = [], windows = [], activations = 0;
  const fetch = async input => {
    const url = new URL(input.url ?? input);
    network.push(url.pathname);
    if (offline) throw new Error('Offline');
    const file = url.pathname.slice(new URL(scope).pathname.length);
    const bytes = await readFile(path.join(directory, file));
    return new Response(invalid && file === 'app.js' ? 'corrupted' : bytes);
  };
  async function loadWorker(dir) {
    const listeners = {};
    const self = {
      registration: { scope }, clients: { matchAll: async () => windows },
      addEventListener: (type, fn) => { listeners[type] = fn; },
      skipWaiting: async () => { activations++; }
    };
    vm.runInNewContext(await readFile(path.join(dir, 'sw.js'), 'utf8'), { self, caches, fetch, crypto: webcrypto, URL, Request, Response });
    const fire = (type, fields = {}) => {
      let promise;
      listeners[type]({ ...fields, waitUntil: p => { promise = p; }, respondWith: p => { promise = p; } });
      return promise;
    };
    return fire;
  }
  const old = await loadWorker(a);
  await old('install');
  assert.equal(activations, 0, 'new worker must wait');
  const firstCache = (await caches.keys()).find(k => k.includes(first.web.build));
  assert.ok(firstCache);
  assert.ok(!network.some(p => p.includes('/firmware/') || p.endsWith('tone3000_callback.js')));
  // Exact bytes and all versioned resources are in the cache, not only index.
  const entries = cachesData.get(firstCache);
  assert.ok(entries.size > 100);
  for (const [url, response] of entries) {
    const file = new URL(url).pathname.slice(new URL(scope).pathname.length);
    assert.equal(hash(await response.clone().arrayBuffer().then(Buffer.from)), hash(await readFile(path.join(a, file))));
  }
  const req = (suffix, mode = 'cors', method = 'GET') => ({
    url: scope + suffix, method, mode, headers: new Headers()
  });
  offline = true;
  // The editor's own addresses (#live, #presets...) are the same page: request.url keeps the # part.
  for (const page of ['', '#live', '#presets', 'index.html#about']) {
    const reply = old('fetch', { request: req(page, 'navigate') });
    assert.ok(reply, 'worker answers ' + (page || 'the start address'));
    assert.equal(await (await reply).text(), html);
  }
  assert.ok((await old('fetch', { request: req('app.js?v=' + first.web.version + '-' + first.web.build) })).ok);
  assert.ok((await old('fetch', { request: req('effects-48k.json') })).ok);
  // A cold offline skin switch must use the same fingerprint as the cached
  // shell, including dynamically generated knob, switch and enclosure URLs.
  const query = '?v=' + first.web.version + '-' + first.web.build;
  const C = await import(pathToFileURL(path.join(a, 'color.js')).href + query);
  const { isGraphicEq } = await import(pathToFileURL(path.join(a, 'gear.js')).href + query);
  const { effects, colors } = JSON.parse(await readFile(path.join(a, 'effects.json'), 'utf8'));
  const artwork = new Set();
  const collect = markup => {
    for (const m of markup.matchAll(/(?:src|href)="(gear\/[^"]+\.webp[^"]*)"/g)) artwork.add(m[1]);
  };
  try {
    for (const palette of ['poster', 'dark']) {
      globalThis.document = { documentElement: { dataset: { gear: 'color', palette } } };
      collect(C.colorKnobHtml());
      for (const eff of Object.values(effects)) {
        collect(C.colorPedal(eff, colors[eff.category], true, false, C.colorLayout(eff, isGraphicEq(eff))));
      }
    }
  } finally { delete globalThis.document; }
  const poster = await readFile(path.join(a, 'color-poster.css'), 'utf8');
  for (const m of poster.matchAll(/url\("(gear\/poster-board\.webp[^"]*)"\)/g)) artwork.add(m[1]);
  assert.ok(artwork.size > 40, 'covers both skin enclosures, knobs and switches');
  assert.ok(artwork.has('gear/poster-board.webp' + query));
  assert.ok(artwork.has('gear/color/knob-base.webp' + query));
  assert.ok([...artwork].some(url => url.startsWith('gear/color/dark/')));
  const beforeArtwork = network.length;
  for (const url of artwork) {
    assert.equal(new URL(url, scope).search, query, 'exact staged version: ' + url);
    const reply = old('fetch', { request: req(url) });
    assert.ok(reply, 'worker intercepted: ' + url);
    assert.ok((await reply).ok, 'cached artwork: ' + url);
  }
  assert.equal(network.length, beforeArtwork, 'offline artwork never goes to the network');
  for (const request of [req('firmware/manifest.json'), req('firmware/Frost_GP5_test.bin'),
    req('tone3000_callback.html', 'navigate'), req('version.json'), req('app.js?v=unexpected'),
    req('app.js', 'cors', 'POST'), { ...req('app.js'), url: 'https://another.test/app.js' }])
    assert.equal(old('fetch', { request }), undefined, 'do not intercept ' + request.url);
  offline = false; directory = c; invalid = true;
  const next = await loadWorker(c);
  await assert.rejects(next('install'), /Incomplete Frost release/);
  assert.ok(cachesData.has(firstCache));
  assert.equal(cachesData.size, 2, 'failed install must remove only incomplete cache');
  invalid = false; await next('install');
  assert.equal(cachesData.size, 3);
  let message;
  const source = { id: 'one', url: scope, postMessage: value => { message = value; } };
  windows = [source, { id: 'two', url: scope + '#firmware' }];
  await next('message', { data: { type: 'FROST_ACTIVATE_UPDATE' }, source });
  assert.equal(message.type, 'FROST_UPDATE_CLOSE_OTHERS'); assert.equal(activations, 0);
  windows = [source]; await next('message', { data: { type: 'FROST_ACTIVATE_UPDATE' }, source });
  assert.equal(activations, 1);
  await next('activate');
  assert.ok(cachesData.has('other-app:do-not-delete')); assert.ok(!cachesData.has(firstCache));
  // The old coherent navigation remains in the OLD cache until activation;
  // for an evicted entry, mismatched bytes fail safe instead.
  entries.delete(scope + 'style.css');
  // Test against a fresh currently-active cache, simulating partial server content.
  const nextCache = (await caches.keys()).find(k => k.includes(changed.build));
  cachesData.get(nextCache).delete(scope + 'style.css');
  directory = a;
  assert.equal((await next('fetch', { request: req('style.css') })).type, 'error');
  console.log('PWA version fingerprint, offline shell, verified install, network-only firmware and multi-window activation passed');
} finally { await rm(temp, { recursive: true, force: true }); }

// UI lifecycle: a new installation or a different tab must never reload this
// session. Only an explicitly approved update may activate; a busy editor
// and firmware confirmation both use the app's blocked callback.
const element = () => ({ hidden: true, disabled: false, textContent: '', onclick: null });
const elements = new Map();
const byId = id => {
  if (!elements.has(id)) elements.set(id, element());
  return elements.get(id);
};
const swEvents = {}, docEvents = {}, winEvents = {};
const watcher = () => ({ addEventListener() {} });
let reloads = 0, updates = 0, blocked = true, confirms = 0, sent = 0;
const registration = { ...watcher(), active: watcher(), waiting: null, installing: null,
  update: async () => { updates++; } };
Object.defineProperty(globalThis, 'navigator', { configurable: true, value: {
  serviceWorker: { addEventListener: (name, fn) => { swEvents[name] = fn; },
    register: async (url, opts) => {
      assert.equal(url.href, scope + 'sw.js'); assert.equal(opts.updateViaCache, 'none');
      return registration;
    } }
}});
Object.assign(globalThis, {
  document: { baseURI: scope, querySelector: () => ({ content: '123456789abc' }),
    getElementById: byId, body: { inert: false }, addEventListener: (name, fn) => { docEvents[name] = fn; } },
  window: { addEventListener: (name, fn) => { winEvents[name] = fn; } },
  location: { reload: () => { reloads++; } },
  setInterval: () => 0
});
const { initPwa } = await import('../../web/pwa.js');
const { controllerHasWork } = await import('../../web/controller_view.js');
const controller = { dirty: false, busy: false };
await initPwa({ version: '1.21.22', blocked: () => blocked || controllerHasWork(controller), confirm: async () => { confirms++; return true; } });
assert.equal(byId('pwa-badge').hidden, true);
swEvents.controllerchange(); assert.equal(reloads, 0);
await byId('pwa-check').onclick();
assert.equal(updates, 1); assert.match(byId('pwa-status').textContent, /up to date/);
const waiting = { ...watcher(), postMessage: data => { assert.equal(data.type, 'FROST_ACTIVATE_UPDATE'); sent++; } };
registration.waiting = waiting;
await byId('pwa-check').onclick();
assert.equal(byId('pwa-badge').hidden, false);
await byId('pwa-update').onclick();
assert.equal(sent, 0); assert.equal(confirms, 0);
blocked = false;
controller.dirty = true;
await byId('pwa-update').onclick();
assert.equal(sent, 0); assert.equal(confirms, 0);
controller.dirty = false; controller.busy = true;
await byId('pwa-update').onclick();
assert.equal(sent, 0); assert.equal(confirms, 0);
controller.busy = false;
await byId('pwa-update').onclick();
assert.equal(sent, 1); assert.equal(document.body.inert, true);
swEvents.message({ source: waiting, data: { type: 'FROST_UPDATE_CLOSE_OTHERS' } });
assert.equal(document.body.inert, false); assert.equal(reloads, 0);
swEvents.controllerchange(); assert.equal(reloads, 0);
await byId('pwa-update').onclick(); swEvents.controllerchange();
assert.equal(reloads, 1);
console.log('PWA UI: no phantom update, explicit update only, blocked editor and multi-tab warning passed');
