// A Frost build whose controller program reaches the stored NAM captures (one with a Bluetooth audio stack, say):
// the installer says which capture slots it erases, the pedal's 7E 0D names the first slot it leaves free, and the
// NAMs & IRs page neither offers, reads, erases nor writes the slots before it.
import assert from 'node:assert/strict';
import { storedCrc } from '../../web/flasher/gp5flash.js';
import { capturesWarning } from '../../web/firmware.js';
import { BASE, KINDS, CaptureFiles, coveredPlaces, makeHeader } from '../../web/native/files.js?v=1.19.1';
import { PedalFiles } from '../../web/pedal.js?v=1.19.1';
import { assignSlots } from '../../web/native/library.js?v=1.19.1';

// An HTFW container with one bootable-looking app section of appBytes.
function image(appBytes) {
  const app = new Uint8Array(appBytes);
  for (let o = 0; o < 0xA4; o += 4) app.set([0x48, 0, 0, 0x80], o);          // jumps to 0x100
  new DataView(app.buffer).setUint32(0xC0, 0xB0BEBDC9, true);
  const head = new Uint8Array(0x38 + 16), d = new DataView(head.buffer), crc = storedCrc(app);
  d.setUint32(0, 0x57465448, true); d.setUint32(8, head.length + app.length, true);
  head.set(new TextEncoder().encode('GP-5'), 0x0C); head[0x22] = 1;
  d.setUint16(0x38, crc, true); head[0x3B] = 0x62; d.setUint32(0x3C, 0, true); d.setUint32(0x40, 0, true); d.setUint32(0x44, app.length, true);
  const out = new Uint8Array(head.length + app.length); out.set(head); out.set(app, head.length);
  return out;
}

// Slots cover 16 KB each from 0x060000; the app is written from 0x010000.
assert.equal(coveredPlaces(0x36020), 0);                 // the 0.4.0 efficiency build: 221,216 bytes
assert.equal(coveredPlaces(0x50000), 0);                 // ends exactly where the captures start
assert.equal(coveredPlaces(0x50001), 1);
assert.equal(coveredPlaces(0x8FFFF), 16);
assert.equal(coveredPlaces(0x200000), 55);
assert.equal(capturesWarning(image(0x36020)), '');
assert.match(capturesWarning(image(0x8F000)), /NAM capture slots 1 to 16\. Installing it erases/);

// 7E 0D: the byte after the storage version; older firmware sends none (every slot free).
const who = async reply => new PedalFiles(async () => reply).who();
const name = [...new TextEncoder().encode('frost'), 0];
assert.deepEqual(await who(Uint8Array.of(0x7e, 0x0d, 1, 0, 2, 1, ...name, 6, 17)), { platform: [0, 2, 1], firmware: 'frost', storage: 6, firstCapture: 17 });
assert.equal((await who(Uint8Array.of(0x7e, 0x0d, 1, 0, 2, 1, ...name, 6))).firstCapture, 1);
assert.equal((await who(Uint8Array.of(0x7e, 0x0d, 1, 0, 2, 1, ...name, 6, 0))).firstCapture, 1);

// The captures' flash, with the program over slots 1 to 16: the firmware refuses writes there, as the real one does.
const first = 17, codeEnd = BASE + (first - 1) * 2 * KINDS.nam.bank;
const flash = new Uint8Array(0x13c000 - BASE).fill(0xff);
flash.fill(0x5a, 0, codeEnd - BASE);                      // program code where slots 1..16 were
const calls = [];
const ask = async q => {
  const op = q[1], a = (q[2] | q[3] << 8 | q[4] << 16 | q[5] << 24) >>> 0, at = a - BASE;
  calls.push([op, a]);
  if (op === 0x05) return Uint8Array.of(0x7e, op, 1, ...flash.subarray(at, at + q[6]));
  if (op === 0x07) { if (a < codeEnd) return Uint8Array.of(0x7e, op, 0); flash.fill(0xff, at, at + 0x1000); return Uint8Array.of(0x7e, op, 1); }
  if (op === 0x08) { if (a < codeEnd) return Uint8Array.of(0x7e, op, 0); for (let i = 6; i < q.length; i++) flash[at + i - 6] &= q[i]; return Uint8Array.of(0x7e, op, 1); }
  if (op === 0x0e) return Uint8Array.of(0x7e, op, 1);
  return null;
};
const files = new CaptureFiles(new PedalFiles(ask), async () => {}, first);
assert.equal(files.taken(16), true); assert.equal(files.taken(17), false);
await assert.rejects(files.add('nam', 1, new Uint8Array(64), 'Ampeg SVT'), /slots 1 to 16 hold this firmware's own code\. Choose slot 17/);
assert.equal(calls.length, 0, 'nothing is read, erased or written for a slot with code');
await assert.rejects(files.erase('nam', BASE + 0x2000), /own code/);
await assert.rejects(files.program(BASE + 0x2000, new Uint8Array(4)), /own code/);
assert.equal(calls.length, 0);

const capture = new Uint8Array(64).map((_, i) => i);
await files.add('nam', 17, capture, 'Ampeg SVT');
assert.equal((await files.get('nam', 17)).name, 'Ampeg SVT');
const listed = await files.entries('nam');
assert.deepEqual([...listed.keys()], [17]);
assert.ok(calls.every(([op, a]) => op === 0x0e || a >= codeEnd), 'every command stays out of the code');
assert.ok(makeHeader('nam', 17, 1, 'x', capture).length === 64);

// A file queued for the library takes the first free slot after the code, and a choice of a code slot is dropped.
const queue = [{ kind: 'nam', state: 'ready' }, { kind: 'nam', state: 'ready', chosen: true, slot: 3 }];
assignSlots(queue, { 17: {} }, first);
assert.deepEqual(queue.map(q => q.slot), [18, 19]);
assignSlots(queue, {}, 1);                                 // a pedal with every slot free keeps the choices it gets
assert.deepEqual(queue.map(q => q.slot), [1, 2]);

console.log('capture places: ok');
