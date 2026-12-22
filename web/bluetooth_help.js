// Browsers switch Web Bluetooth off on a plain http address (the editor served from a computer on the same Wi-Fi). Instead
// of an error, this says what to do: Chrome on Android can be told to trust that one address. A page cannot open
// chrome://flags itself, so the link and the address have a button that copies them.
export const FLAGS_LINK = 'chrome://flags/#unsafely-treat-insecure-origin-as-secure';
export const HTTPS_PAGE = 'https://freelender.github.io/frost-gp5/';

/** Bluetooth is off because of the address, not because this browser lacks it. */
export const needsSecureAddress = (g = globalThis) => g.isSecureContext === false && !g.navigator?.bluetooth;
/** An iPhone or iPad (a recent iPad calls itself a Mac, but has a touch screen). */
export const isApple = (n = navigator) => /iPhone|iPad|iPod/.test(n.userAgent) || (/Macintosh/.test(n.userAgent) && n.maxTouchPoints > 1);

/** Copy text. The clipboard API is off on http too, so there it goes through a selected field, inside `host` (a modal
 *  dialog: nothing outside it can be selected). */
export async function copyText(text, host = document.body) {
  try { if (navigator.clipboard && isSecureContext) { await navigator.clipboard.writeText(text); return true; } } catch { /* the old way */ }
  const t = document.createElement('textarea'); t.value = text; t.readOnly = true; t.style.cssText = 'position:fixed;top:0;left:0;opacity:0';
  host.append(t); t.focus({ preventScroll: true }); t.select(); t.setSelectionRange(0, text.length);
  let ok = false; try { ok = document.execCommand('copy'); } catch { /* not copied */ }
  t.remove(); return ok;
}

const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text) e.textContent = text; return e; };

export function showBluetoothHelp() {
  document.querySelector('.blehelp')?.remove();
  const box = el('dialog', 'blehelp'), title = el('h2', '', 'Turn on Bluetooth for this page'); title.id = 'blehelp-title';
  box.setAttribute('aria-labelledby', title.id);
  const close = el('button', 'blehelp-close', 'Close'); close.type = 'button'; close.onclick = () => box.close();
  const copyRow = (value, label) => {
    const row = el('div', 'blehelp-copy'), code = el('code', '', value), b = el('button', '', label); code.setAttribute('data-i18n-skip', ''); b.type = 'button';
    b.onclick = async () => {
      const ok = await copyText(value, box);
      b.textContent = ok ? 'Copied' : 'Select and copy it';
      if (!ok) getSelection().selectAllChildren(code);
      b.focus({ preventScroll: true }); clearTimeout(b.timer); b.timer = setTimeout(() => { b.textContent = label; }, 2500);
    };
    row.append(code, b); return row;
  };
  const step = (text, ...more) => { const li = el('li'); li.append(el('span', '', text), ...more); return li; };
  const other = el('p', 'blehelp-note'), link = el('a', '', 'the https page on GitHub'); link.href = HTTPS_PAGE; link.target = '_blank'; link.rel = 'noopener';
  other.append(el('span', '', 'Or skip the steps and open'), ' ', link, '.');
  box.append(title);
  if (isApple()) box.append(el('p', '', 'On iPhone and iPad there is no way: their browsers do not give web pages Bluetooth. Use an Android phone or a computer with Chrome.'));
  else {
    const list = el('ol');
    list.append(
      step('Copy this link, paste it in a new Chrome tab and open it:', copyRow(FLAGS_LINK, 'Copy link')),
      step('Find "Insecure origins treated as secure".'),
      step('Copy this address and paste it in the box under it:', copyRow(location.origin, 'Copy address')),
      step('Change Disabled to Enabled and tap Relaunch.'),
      step('Open this page again and tap Bluetooth.'));
    box.append(el('p', '', 'Chrome blocks Bluetooth on addresses without https. On Android you can allow this one:'), list, other,
      el('p', 'blehelp-note', 'On iPhone there is no way to do it.'));
  }
  box.append(close); box.addEventListener('close', () => box.remove());
  document.body.append(box); box.showModal();
}
