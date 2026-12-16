// Anonymous usage report (opt-in): once a week at most, a browser connected to a Frost pedal may send which effects
// its presets use, the pedal's firmware version and this website's version to the project's collector: a Google Form
// whose answers fill a Google Sheet, or the Apps Script web app in tools/telemetry/. Nothing is sent unless TELEMETRY_URL is set AND the person said yes; preset
// names, MODEL / CAB files and knob values are never sent. The id is a random number made in this browser, only to
// count people once; it says nothing about who they are.
import { effectUsage, presetBlocks } from './effect_usage.js?v=1.18.3';

/** The collector's address: a Google Form's .../formResponse URL (with TELEMETRY_FIELD, its question's entry.N), or
 *  an Apps Script web app's .../exec URL (tools/telemetry/Code.gs). Empty: the whole feature stays off. */
export const TELEMETRY_URL = '';
export const TELEMETRY_FIELD = '';
export const KEYS = { consent: 'frost.telemetry', id: 'frost.telemetry.id', sent: 'frost.telemetry.sent' };
export const EVERY = 7 * 24 * 3600 * 1000;

const get = (s, k) => { try { return s?.getItem(k) ?? null; } catch { return null; } };
const put = (s, k, v) => { try { if (v == null) s?.removeItem(k); else s?.setItem(k, v); } catch { /* private mode: nothing kept */ } };

/** 'on', 'off', or null when the person was not asked yet. */
export function consent(storage) { const v = get(storage, KEYS.consent); return v === 'on' || v === 'off' ? v : null; }
export function setConsent(storage, on) { put(storage, KEYS.consent, on ? 'on' : 'off'); if (!on) put(storage, KEYS.sent, null); }
/** This browser's random id (made on first use). */
export function installId(storage, random = () => crypto.randomUUID()) {
  let id = get(storage, KEYS.id);
  if (!/^[0-9a-f-]{36}$/.test(id || '')) { id = random(); put(storage, KEYS.id, id); }
  return id;
}
/** A report is due when none was sent from this browser in the last week. */
export function due(storage, now = Date.now()) { const t = Number(get(storage, KEYS.sent)); return !(t > 0 && now - t < EVERY && t <= now); }

/** The pedal's firmware version (7E 1E "FROST_FW:0.2.1"), '' when it does not say. */
export async function firmwareVersion(ask) {
  try {
    const r = await ask(new Uint8Array([0x7e, 0x1e]));
    if (!r || r.length < 4 || r[2] !== 1) return '';
    return new TextDecoder().decode(r.subarray(3)).replace(/\0.*$/s, '').replace(/^FROST_FW:/, '').replace(/[^\x20-\x7e]/g, '').slice(0, 32);
  } catch { return ''; }
}

/** The report: { v, id, site, firmware, storage, slots, presets, fx: [[type, name, presets, on], ...] }. */
export function usageReport({ id, site, firmware, storage, slots, catalog, records }) {
  const chains = [];
  for (const [k, r] of Object.entries(records || {})) { try { chains.push(presetBlocks(+k, r)); } catch { /* a damaged record is left out */ } }
  const u = effectUsage(catalog, chains);
  return { v: 1, id, site: String(site || ''), firmware: String(firmware || ''), storage: storage | 0, slots: slots | 0, presets: u.presets, fx: u.effects.map(e => [e.type, e.name, e.presets, e.on]) };
}

/** The report as one line for a Google Form answer, split by "|" into the sheet's columns:
 *  v1|id|website|firmware|storage|slots|presets|effects in presets (;)|effects switched on (;) */
export function reportLine(r) {
  const t = x => String(x).replace(/[|;\r\n]/g, ' ').replace(/[^\x20-\x7e]/g, '').trim();
  return ['v1', r.id, t(r.site), t(r.firmware) || 'unknown', r.storage, r.slots, r.presets, r.fx.map(f => t(f[1])).join(';'), r.fx.filter(f => f[3] > 0).map(f => t(f[1])).join(';')].join('|');
}
/** Send a report (a simple POST, so the browser makes no preflight; the answer cannot be read and is not needed):
 *  to a Google Form as its one answer, else as JSON to the Apps Script collector. */
export async function sendReport(report, { url = TELEMETRY_URL, field = TELEMETRY_FIELD, storage, fetchFn = fetch, now = Date.now() } = {}) {
  if (!url) return false;
  const form = /\/formResponse$/.test(url);
  if (form && !/^entry\.\d+$/.test(field)) return false;
  const body = form ? new URLSearchParams({ [field]: reportLine(report) }).toString() : JSON.stringify(report);
  await fetchFn(url, { method: 'POST', mode: 'no-cors', headers: { 'Content-Type': form ? 'application/x-www-form-urlencoded' : 'text/plain;charset=utf-8' }, body, keepalive: true });
  put(storage, KEYS.sent, String(now));
  return true;
}

export const ASK_TITLE = 'Share anonymous effect usage?';
export const ASK_TEXT = 'Help decide which effects to improve: once a week this website can send which effects your presets use and the firmware version. No preset names, no files, nothing about you; a random number counts each browser once. You can turn it off on Presets → Effect usage.';

/** After connecting a pedal: ask once, then report at most weekly. confirm(title, text, ok) -> Promise<boolean>. */
export async function afterConnect({ storage, confirm, pedalAsk, catalog, records, store, site, url = TELEMETRY_URL, field = TELEMETRY_FIELD, fetchFn = fetch, now = Date.now() }) {
  if (!url || !store || !records) return 'off';
  let c = consent(storage);
  if (c === null) { c = (await confirm(ASK_TITLE, ASK_TEXT, 'Share')) ? 'on' : 'off'; setConsent(storage, c === 'on'); }
  if (c !== 'on' || !due(storage, now)) return c;
  const report = usageReport({ id: installId(storage), site, firmware: await firmwareVersion(pedalAsk), storage: store.layout?.storage, slots: store.slots, catalog, records });
  try { return (await sendReport(report, { url, field, storage, fetchFn, now })) ? 'sent' : 'off'; } catch { return 'failed'; }
}
