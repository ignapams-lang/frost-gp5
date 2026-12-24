// Backing tracks through the GP-5 by cable: a short guide in a dialog, opened from the players that make sound (the DI
// riff player, the Drums page, the Looper's Audio panel). With Frost the GP-5 is a class-compliant USB sound card
// (UAC1: stereo, 16-bit, one sample rate, 48 kHz from Frost 0.4.0 and 44.1 kHz before; OpenGP5 platform/nds32/usb_audio.c),
// so a phone plugged into it plays through the pedal with no app or driver, and the GP-5 mixes that sound into its
// outputs after the effects. On a computer the dialog also holds the shared output choice (audio_output.js), or, where
// the browser cannot choose an output, says where to make the GP-5 the system's output.
import { browserKind, canChooseOutput, mountOutputPicker, systemKind, systemOutputStep } from './audio_output.js?v=1.18.44';

const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text) e.textContent = text; return e; };
const steps = (...items) => { const ol = el('ol'); ol.append(...items.map(t => el('li', '', t))); return ol; };

/** On a phone or tablet the phone part comes alone: this page's own output is the phone's. */
export const onPhone = (n = globalThis.navigator) => ['ios', 'android'].includes(browserKind(n));

/** The phone part: Android, then iPhone and iPad (USB-C or Lightning). */
export function phoneGuide() {
  const box = el('section', 'usbhelp-part');
  box.append(el('h3', '', 'From a phone'),
    el('h4', '', 'Android'),
    steps('Plug the phone into the GP-5\'s USB port with a data cable that has USB-C on the phone\'s end (a charge-only cable is not enough).',
      'Play the track in any app: the phone sends its sound to GP-5 Open FW.',
      'Still on the phone\'s speaker? Turn on OTG (USB connection) in the phone\'s settings: some phones turn it off after a few minutes.'),
    el('h4', '', 'iPhone and iPad'),
    steps('With USB-C (iPhone 15 and later): plug it into the GP-5 with the same kind of data cable.',
      'With Lightning: Apple\'s Lightning to USB 3 Camera Adapter, then the GP-5\'s USB cable into it. Its other port charges the phone meanwhile.',
      'Play the track: iOS sends its sound to the GP-5 by itself.'));
  return box;
}

/** The computer part: the shared output list, or where to choose the GP-5 in the system. */
export function computerGuide({ canChoose = canChooseOutput(), nav = globalThis.navigator, toast } = {}) {
  const box = el('section', 'usbhelp-part');
  box.append(el('h3', '', 'From this computer'));
  if (canChoose) {
    box.append(steps('Plug the GP-5 in by USB.', 'Choose GP-5 Open FW here: the Looper, the Drums page and the DI riff player play through the pedal.'));
    const row = el('label', 'usbhelp-out'); row.append(el('span', 'inputlabel', 'Output for this website'));
    box.append(row); mountOutputPicker(row, { toast, nav, canChoose });
    box.append(el('p', 'usbhelp-note', 'A track from another program or tab follows the system\'s output: choose GP-5 Open FW there too.'));
  } else {
    box.append(el('p', '', 'This browser cannot send the website\'s sound to a chosen output. Make the GP-5 the computer\'s output and everything plays through it:'),
      steps('Plug the GP-5 in by USB.', systemOutputStep(systemKind(nav)), 'Play the track, here or in any program.'),
      el('p', 'usbhelp-note', 'In Chrome or Edge the website can choose the GP-5 by itself, without changing the system.'));
  }
  return box;
}

/** What is worth knowing either way. */
export function notes() {
  const box = el('section', 'usbhelp-part'), ul = el('ul', 'usbhelp-list');
  ul.append(...[
    'Keep DIRECT MONITORING on (GLOBAL SETTINGS → AUDIO): with it off you hear the track and not the guitar.',
    'The track joins the pedal\'s outputs after the effects, so the preset does not change it. The GP-5\'s volume knob turns both up or down; set the balance with the phone\'s volume.',
    'The GP-5 takes one format: stereo, 16-bit, 48 kHz from Frost 0.4.0 (44.1 kHz before). Phones and computers convert by themselves.',
    'Everything the phone plays goes to the pedal, notifications too: turn on Do Not Disturb.',
  ].map(t => el('li', '', t)));
  box.append(el('h3', '', 'Good to know'), ul);
  return box;
}

/** The dialog. */
export function showBackingHelp({ toast, nav = globalThis.navigator, canChoose = canChooseOutput() } = {}) {
  document.querySelector('.usbhelp')?.remove();
  const box = el('dialog', 'blehelp usbhelp'), title = el('h2', '', 'Backing tracks through the GP-5'); title.id = 'usbhelp-title';
  box.setAttribute('aria-labelledby', title.id);
  const close = el('button', 'blehelp-close', 'Close'); close.type = 'button'; close.onclick = () => box.close();
  box.append(title, el('p', '', 'With Frost the GP-5 is a USB sound card: a phone or a computer plugged into it plays through the pedal. No app or driver needed. Bluetooth audio is not in Frost yet; the cable works today.'));
  if (onPhone(nav)) box.append(phoneGuide(), notes());
  else box.append(computerGuide({ canChoose, nav, toast }), phoneGuide(), notes());
  box.append(close); box.addEventListener('close', () => box.remove());
  document.body.append(box); box.showModal();
  title.tabIndex = -1; title.focus({ preventScroll: true }); box.scrollTop = 0;   // opens at the top, not at the first button
  return box;
}

/** The button that opens it, for a player's panel; `link` draws it as a small link beside a field's label. */
export function backingHelpButton(hooks = {}, { link = false } = {}) {
  const b = el('button', link ? 'outhelp' : 'btn ghost small usbhelpbtn', 'Backing tracks by cable'); b.type = 'button';
  b.title = 'Play a track from a phone or this computer through the GP-5';
  b.onclick = () => showBackingHelp(hooks);
  return b;
}
