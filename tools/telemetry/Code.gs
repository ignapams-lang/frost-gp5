// Frost usage collector: a Google Apps Script web app bound to a Google Sheet (see README.md here).
// The website (web/telemetry.js) POSTs, at most weekly per browser and only with the person's yes:
//   { v: 1, id, site, firmware, storage, slots, presets, fx: [[type, name, presets, on], ...] }
// Each browser id keeps ONE row in "Reports" (the newest report replaces the older one), so the
// "Summary" sheet counts people, not visits. Nothing here identifies anyone: the id is random.

const REPORTS = 'Reports', SUMMARY = 'Summary';
const HEAD = ['id', 'first seen', 'last seen', 'website', 'firmware', 'storage', 'slots', 'presets', 'effects', 'effects on'];

/** Text safe for a cell: printable ASCII, short, never read as a formula. */
function clean_(s, n) {
  const t = String(s == null ? '' : s).replace(/[^\x20-\x7e]/g, '').replace(/;/g, ' ').slice(0, n || 40).trim();
  return /^[=+\-@]/.test(t) ? "'" + t : t;
}
/** The report as a row, or null when it is not a valid report. */
function reportRow_(r) {
  if (!r || r.v !== 1 || typeof r.id !== 'string' || !/^[0-9a-f-]{36}$/.test(r.id) || !Array.isArray(r.fx) || r.fx.length > 300) return null;
  const n = x => Math.max(0, Math.min(1000, Math.floor(Number(x) || 0)));
  const fx = r.fx.filter(f => Array.isArray(f) && f.length >= 4);
  const names = list => list.map(f => clean_(f[1])).filter(String).join(';');
  return [r.id, null, null, clean_(r.site, 20), clean_(r.firmware, 32) || 'unknown', n(r.storage), n(r.slots), n(r.presets), names(fx), names(fx.filter(f => n(f[3]) > 0))];
}
function reply_(text) { return ContentService.createTextOutput(text).setMimeType(ContentService.MimeType.TEXT); }

function doPost(e) {
  let r = null;
  try { r = JSON.parse(e.postData.contents); } catch (x) { return reply_('bad'); }
  const row = reportRow_(r);
  if (!row) return reply_('bad');
  const lock = LockService.getScriptLock();
  lock.waitLock(20000);
  try {
    const sh = setup_(), now = new Date(), last = sh.getLastRow();
    const ids = last > 1 ? sh.getRange(2, 1, last - 1, 1).getValues().map(x => x[0]) : [];
    const i = ids.indexOf(row[0]);
    row[1] = i < 0 ? now : sh.getRange(i + 2, 2).getValue(); row[2] = now;
    if (i < 0) sh.appendRow(row); else sh.getRange(i + 2, 1, 1, row.length).setValues([row]);
  } finally { lock.releaseLock(); }
  return reply_('ok');
}
/** Opening the web app's address in a browser shows that it runs. */
function doGet() { return reply_('Frost usage collector: running'); }

/** Makes the two sheets on first use (run it once from the editor too, to see them at once). */
function setup() { setup_(); }
function setup_() {
  const ss = SpreadsheetApp.getActiveSpreadsheet();
  let sh = ss.getSheetByName(REPORTS);
  if (!sh) { sh = ss.insertSheet(REPORTS); sh.getRange(1, 1, 1, HEAD.length).setValues([HEAD]).setFontWeight('bold'); sh.setFrozenRows(1); }
  if (!ss.getSheetByName(SUMMARY)) {
    const s = ss.insertSheet(SUMMARY, 0), R = REPORTS + '!';
    const effects = col => `=IFERROR(QUERY(FLATTEN(ARRAYFORMULA(IFERROR(SPLIT(${R}${col}2:${col}, ";")))), "select Col1, count(Col1) where Col1 is not null and Col1 <> '' group by Col1 order by count(Col1) desc label Col1 'effect', count(Col1) 'people'", 0), "no reports yet")`;
    s.getRange('A1:B2').setValues([['People (browsers)', `=COUNTA(${R}A2:A)`], ['Active in the last 30 days', `=COUNTIF(${R}C2:C, ">="&(TODAY()-30))`]]);
    s.getRange('A4').setValue('Firmware in use'); s.getRange('A5').setFormula(`=IFERROR(QUERY(${R}A2:E, "select E, count(A) where A is not null group by E order by count(A) desc label E 'firmware', count(A) 'people'", 0), "no reports yet")`);
    s.getRange('D4').setValue('Effects in their presets'); s.getRange('D5').setFormula(effects('I'));
    s.getRange('G4').setValue('Effects switched on in a preset'); s.getRange('G5').setFormula(effects('J'));
    s.getRange('A1:G4').setFontWeight('bold');
  }
  return sh;
}
