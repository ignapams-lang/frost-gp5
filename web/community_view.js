// The Effect usage page: what everyone who shares anonymous usage reports (telemetry.js) runs: how many people,
// which firmware version, and which effects their presets use. It shows the last counts at once (kept in this browser,
// or on a first visit the reading shipped with the site) and reads them again in the background at most once a day.
import { TELEMETRY_URL, COUNTER, COLLECTOR, readCounts, readSummary } from './telemetry.js?v=1.18.42';
import { pickable } from './effect_usage.js?v=1.18.42';

export const CACHE_KEY = 'frost-usage-counts', DAY = 24 * 3600 * 1000;
/** The counts kept from the last reading: { at, counts } or null. */
export function cachedCounts(storage) { try { const c = JSON.parse(storage?.getItem(CACHE_KEY) || 'null'); return c && c.at && c.counts?.effects ? c : null; } catch { return null; } }
export function keepCounts(storage, counts, at = Date.now()) { try { storage?.setItem(CACHE_KEY, JSON.stringify({ at, counts: { ...counts, catalog: undefined } })); } catch { /* full or blocked: read again next time */ } }
/** A reading saved with the site (stats_before_sheets.json: people, firmware, fx { type: [presets, on] }) in the counts' shape. */
export function snapshotCounts(snap, catalog) {
  return { people: snap.people, firmware: snap.firmware, unread: 0,
    effects: pickable(catalog).map(t => ({ type: t, name: catalog.effects?.[t]?.name || String(t), presets: snap.fx?.[t]?.[0] ?? 0, on: snap.fx?.[t]?.[1] ?? 0 })).sort((a, b) => b.presets - a.presets || b.on - a.on) };
}
const day = at => { const d = new Date(at); return `${d.getFullYear()}-${String(d.getMonth() + 1).padStart(2, '0')}-${String(d.getDate()).padStart(2, '0')}`; };   // this computer's date

const el = (tag, text, cls) => { const e = document.createElement(tag); if (text != null) e.textContent = text; if (cls) e.className = cls; return e; };
/** A table; with max, a last column of bars sized by the second column. */
function table(head, rows, max, label) {
  const t = el('table', null, 'cvtable'); if (label) t.setAttribute('aria-label', label);
  const h = t.createTHead().insertRow();
  head.forEach((x, i) => h.appendChild(el('th', x, i ? 'n' : '')));
  if (max) { const th = el('th'); th.setAttribute('aria-hidden', 'true'); h.appendChild(th); }
  const body = t.createTBody();
  for (const r of rows) {
    const tr = body.insertRow();
    r.forEach((x, i) => { const c = tr.insertCell(); c.textContent = x == null ? '?' : String(x); if (i) c.className = 'n'; });
    if (max) { const c = tr.insertCell(), b = el('i', null, 'cvbar'); c.className = 'cvbarcell'; c.setAttribute('aria-hidden', 'true'); b.style.width = (100 * (r[1] || 0) / max) + '%'; c.appendChild(b); }
  }
  return t;
}

export class CommunityView {
  /** root: the page's container. catalog: () => effects.json (live.js loadCatalog), for the effect names. */
  constructor(root, { catalog, url = TELEMETRY_URL, storage = globalThis.localStorage, snapshot = 'stats_before_sheets.json?v=1.18.42', now = () => Date.now() } = {}) {
    this.root = root; this.catalog = catalog; this.url = url; this.storage = storage; this.snapshot = snapshot; this.now = now;
    this.loaded = false; this.busy = false; this.shown = false;
    root.replaceChildren();
    this.bar = el('div', null, 'cvbar-row');
    this.reload = el('button', 'Load again', 'btn ghost small'); this.reload.type = 'button'; this.reload.hidden = true;
    this.reload.onclick = () => this.load();
    this.status = el('p', '', 'muted cvstatus'); this.status.setAttribute('role', 'status');
    this.bar.append(this.status, this.reload);
    this.out = el('div', null, 'cvout');
    root.append(this.bar, this.out);
    if (!COLLECTOR.test(url) && !COUNTER.test(url)) this.status.textContent = 'Usage sharing is not set up on this website.';
  }
  /** The page was opened: show the last counts at once, and read them again when they are a day old (or never read). */
  async open() {
    if (this.loaded || this.busy) return;
    const kept = cachedCounts(this.storage);
    if (kept && !this.shown) { this.render(kept.counts); this.shown = true; this.status.textContent = `Updated ${day(kept.at)}`; }
    else if (!this.shown) await this.showSnapshot();
    if (!kept || this.now() - kept.at >= DAY) this.load(); else { this.loaded = true; this.reload.hidden = false; }
  }
  /** First visit: the reading saved with the site, while the live counts load. */
  async showSnapshot() {
    try {
      const snap = await (await fetch(this.snapshot, { cache: 'no-store' })).json();
      this.render(snapshotCounts(snap, await this.catalog())); this.shown = true; this.status.textContent = `Updated ${snap.read}`;
    } catch { /* no saved reading: the page fills when the counts arrive */ }
  }
  async load() {
    if (this.busy || (!COLLECTOR.test(this.url) && !COUNTER.test(this.url))) return;
    this.busy = true; this.reload.hidden = true;
    // what is on screen stays while the new counts load; the line says it is updating
    const updating = pct => { this.status.textContent = this.shown ? (pct == null ? 'Updating…' : `Updating… ${pct}%`) : (pct == null ? 'Loading…' : `Loading… ${pct}%`); };
    updating(null);
    try {
      const catalog = await this.catalog();
      // the collector answers at once; the public counters one by one (about 230 reads, a few minutes)
      const c = COLLECTOR.test(this.url) ? await readSummary(catalog, { url: this.url })
        : await readCounts(catalog, { url: this.url, progress: (i, n) => updating(Math.round(100 * i / n)) });
      this.render(c); this.shown = true; this.loaded = true;
      if (!c.unread) keepCounts(this.storage, c, this.now());
      this.status.textContent = c.unread ? `${c.unread} counts could not be read (the service was busy): they show ?. Load again in a minute.` : `Updated ${day(this.now())}`;
    } catch (e) { this.status.textContent = (this.shown ? 'Could not update the counts: ' : 'Could not load the counts: ') + (e.message || e); }
    this.busy = false; this.reload.hidden = false;
  }
  render(c) {
    const used = c.effects.filter(e => e.presets !== 0);
    const people = el('section', null, 'cvcard cvpeople');
    people.append(el('h2', 'People sharing'), el('p', c.people == null ? '?' : String(c.people), 'cvbig'),
      el('p', c.active30 != null ? `${c.active30} active in the last 30 days` : 'Each browser counts once.', 'muted'));
    const fw = el('section', null, 'cvcard cvfirmware');
    fw.append(el('h2', 'Firmware version'), c.firmware.length ? table(['Version', 'People'], c.firmware, Math.max(1, ...c.firmware.map(r => r[1])), 'Firmware version') : el('p', 'No reports yet.', 'muted'));
    const fx = el('section', null, 'cvcard cveffects');
    fx.append(el('h2', 'Effects in their presets'),
      used.length ? Object.assign(el('div', null, 'cvscroll'), { tabIndex: 0 }) : el('p', 'No reports yet.', 'muted'));
    if (used.length) { const box = fx.lastChild; box.setAttribute('aria-label', 'Effects in their presets'); box.append(table(['Effect', 'People', 'Switched on'], used.map(e => [e.name, e.presets, e.on]), Math.max(1, ...used.map(e => e.presets || 0)), 'Effects in their presets')); }
    this.out.replaceChildren(people, fw, fx);
  }
}
