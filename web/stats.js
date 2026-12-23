// The stats page: reads the public usage counters (telemetry.js) and shows people, firmware versions and effects.
import { TELEMETRY_URL, COUNTER, COLLECTOR, readCounts, readSummary, countsCsv } from './telemetry.js?v=1.18.37';

const $ = id => document.getElementById(id), status = $('status'), out = $('out');
let counts = null;

function el(tag, text, cls) { const e = document.createElement(tag); if (text != null) e.textContent = text; if (cls) e.className = cls; return e; }
function table(head, rows, max) {
  const t = el('table'), h = t.insertRow();
  head.forEach((x, i) => h.appendChild(el('th', x, i ? 'n' : ''))); if (max) h.appendChild(el('th'));
  for (const r of rows) {
    const tr = t.insertRow();
    r.forEach((x, i) => { const c = tr.insertCell(); c.textContent = x == null ? '?' : String(x); if (i) c.className = 'n'; });
    if (max) { const c = tr.insertCell(), b = el('div', null, 'bar'); b.style.width = (100 * (r[1] || 0) / max) + '%'; c.style.width = '30%'; c.appendChild(b); }
  }
  return t;
}
function render(c) {
  // ? = a counter the service did not answer (it allows 30 reads per 10 s); never shown as a zero
  out.replaceChildren(...(c.unread ? [el('p', `${c.unread} counter${c.unread > 1 ? 's' : ''} could not be read: the counter service was busy. They show ? (not 0). Load again in a minute.`, 'warn')] : []),
    el('h2', 'People'), el('p', c.people == null ? '?' : String(c.people), 'big'),
    ...(c.active30 != null ? [el('p', `${c.active30} active in the last 30 days${c.updated ? ` · counted ${c.updated.slice(0, 16).replace('T', ' ')} UTC` : ''}`, 'muted')] : []),
    el('h2', 'Firmware'), c.firmware.length ? table(['Version', 'People'], c.firmware) : el('p', 'No reports yet.', 'muted'),
    el('h2', 'Effects in presets'),
    table(['Effect', 'In a preset', 'Switched on'], c.effects.filter(e => e.presets !== 0).map(e => [e.name, e.presets, e.on]), Math.max(1, ...c.effects.map(e => e.presets || 0))),
    el('h2', 'In nobody\'s presets'), el('p', c.effects.filter(e => e.presets === 0).map(e => e.name).join(', ') || 'None.', 'muted'));
  if (before) out.append(beforeBlock(before, c.catalog));
}
/** The public counters' last reading, kept from before the move to the collector (stats_before_sheets.json). */
function beforeBlock(b, catalog) {
  const d = el('details'), rows = Object.entries(b.fx).map(([t, [p, on]]) => [catalog?.effects?.[t]?.name || t, p, on]).filter(r => r[1] > 0).sort((x, y) => y[1] - x[1] || y[2] - x[2]);
  d.append(el('summary', `Before the move: the public counters, read ${b.read} (${b.people} people)`),
    el('p', 'Each browser was counted once, with no id, so these cannot be added to the counts above: someone may be in both.', 'muted'),
    table(['Firmware', 'People'], b.firmware),
    table(['Effect', 'In a preset', 'Switched on'], rows, Math.max(1, ...rows.map(r => r[1]))));
  return d;
}
let before = null;

const collector = COLLECTOR.test(TELEMETRY_URL);
if (collector) document.querySelector('p.muted').textContent = 'Anonymous reports sent by people who said yes to sharing, at most once a week per browser. Each browser counts once: its newest report.';
if (!collector && !COUNTER.test(TELEMETRY_URL)) { status.textContent = 'The counters are not set up on this website.'; $('load').disabled = true; }
$('load').onclick = async () => {
  $('load').disabled = true; status.textContent = 'Loading…';
  try {
    const catalog = await (await fetch('effects.json?v=1.18.37')).json();
    // the collector answers everything at once; the public counters one by one, slowly
    counts = collector ? await readSummary(catalog) : await readCounts(catalog, { progress: (i, n) => { status.textContent = `Loading… ${Math.round(100 * i / n)}%`; } });
    if (collector && !before) { try { before = await (await fetch('stats_before_sheets.json?v=1.18.37', { cache: 'no-store' })).json(); } catch { before = null; } }
    counts.catalog = catalog;
    render(counts); status.textContent = ''; $('csv').hidden = false;
  } catch (e) { status.textContent = 'Could not load the counts: ' + e.message; }
  $('load').disabled = false;
};
$('csv').onclick = () => {
  const a = el('a'); a.href = URL.createObjectURL(new Blob([countsCsv(counts)], { type: 'text/csv' })); a.download = 'frost-effect-usage.csv'; a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 1000);
};
