// web/ble.js against a fake GATT pedal: BLE-MIDI framing and one question and answer.
import assert from 'node:assert/strict';
import { encodeBle, bleDecoder, BlePedal } from '../../web/ble.js';
import { buildSysex, parseSysex } from '../../web/pedal.js';

for (let n = 0; n <= 100; n++) {   // every split position, the longest frames included
  const msg = buildSysex(Array.from({ length: n }, (_, i) => i & 255)), got = [];
  const packets = encodeBle(msg, 0x1fff), decode = bleDecoder(m => got.push(m));
  for (const p of packets) { assert.ok(p.length <= 20 && p[0] >= 0x80); decode(p); }
  const last = packets.at(-1);
  assert.equal(last.at(-1), 0xf7); assert.ok(last.length >= 3 && last.at(-2) >= 0x80);
  assert.deepEqual(got, [msg]);
}

class Target { constructor() { this.l = {}; } addEventListener(t, f) { this.l[t] = f; } removeEventListener(t) { delete this.l[t]; } }
const io = new Target(), device = new Target();
device.name = 'Frost'; device.gatt = { disconnect() {} };
const request = bleDecoder(m => {   // the fake pedal echoes the command with one data byte
  const q = parseSysex(m);
  for (const p of encodeBle(buildSysex([q[0], q[1], 1]))) io.l.characteristicvaluechanged?.({ target: { value: new DataView(p.buffer) } });
});
io.writeValueWithoutResponse = async p => request(p);
const pedal = new BlePedal(device, io);
const replies = await Promise.all([pedal.ask([0x7e, 0x0d]), pedal.ask([0x7e, 0x05, ...new Array(60).fill(7)])]);
assert.deepEqual(replies.map(r => [...r]), [[0x7e, 0x0d, 1], [0x7e, 0x05, 1]]);
let lost = 0; pedal.onlost = () => lost++;
device.l.gattserverdisconnected(); assert.equal(lost, 1);
pedal.close();
console.log('BLE transport: framing and request/reply checks passed (host mocks).');
process.exit(0);   // the reply timeouts are still pending
