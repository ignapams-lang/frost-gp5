// web/ble.js against a fake GATT pedal: BLE-MIDI framing and one question and answer.
import assert from 'node:assert/strict';
import { encodeBle, bleDecoder, BlePedal, READS, RECONNECT } from '../../web/ble.js';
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
pedal.close();

// ---- a fake pedal on a fake GATT device: flash reads, refused writes, a link that drops ----
const sleep = ms => new Promise(r => setTimeout(r, ms));
const FLASH = Uint8Array.from({ length: 4096 }, (_, i) => (i * 7 + 3) & 255);
function fakeDevice({ maxRead = 64, refuseEvery = 0, opens = Infinity } = {}) {
  const dev = new Target(); dev.name = 'Frost'; dev.reads = []; dev.connects = 0; dev.failOpens = 0;
  let io = null, writes = 0;
  const answer = bleDecoder(m => {
    const q = parseSysex(m); if (!q || dev.down) return;
    let reply = [q[0], q[1], 1];
    if (q[1] === 0x05) {
      const at = q[2] | (q[3] << 8) | (q[4] << 16) | (q[5] << 24), n = q[6]; dev.reads.push(n);
      if (n > maxRead) return;                                // too long for this link: the reply never comes
      reply = [0x7e, 0x05, 1, ...FLASH.subarray(at, at + n)];
    }
    for (const p of encodeBle(buildSysex(reply))) io.l.characteristicvaluechanged?.({ target: { value: new DataView(p.buffer) } });
  });
  const characteristic = () => {
    const c = new Target();
    c.writeValueWithoutResponse = async p => {
      if (dev.down) throw new Error('NetworkError: GATT Server is disconnected.');
      if (refuseEvery && ++writes % refuseEvery === 0) throw new Error('NetworkError: GATT operation already in progress.');
      answer(p);
    };
    c.startNotifications = async () => {}; return c;
  };
  dev.gatt = {
    async connect() {
      if (dev.connects >= opens) { dev.failOpens++; throw new Error('NetworkError: Connection attempt failed.'); }
      dev.connects++; dev.down = false;
      return { getPrimaryService: async () => ({ getCharacteristic: async () => (io = characteristic()) }) };
    },
    disconnect() {},
  };
  dev.drop = () => { dev.down = true; dev.l.gattserverdisconnected?.(); };
  return dev;
}
const flashRead = async (p, at, n) => { const r = await p.ask([0x7e, 0x05, at & 255, (at >> 8) & 255, 0, 0, n]); return r && Array.from(r.subarray(3)); };

{ // a link that takes 64-byte replies: one request per 64 bytes (it was four of 16)
  const dev = fakeDevice(), p = await BlePedal.attach(dev);
  assert.deepEqual(await flashRead(p, 0x100, 64), Array.from(FLASH.subarray(0x100, 0x140)));
  assert.deepEqual(dev.reads, [64]); assert.equal(p.readSize, 64);
  p.close();
}
{ // a link whose 64- and 32-byte replies go missing: two misses in a row step down, and it stays down
  const dev = fakeDevice({ maxRead: 16 }), p = await BlePedal.attach(dev); p.readTimeout = 20;
  assert.deepEqual(await flashRead(p, 0x200, 64), Array.from(FLASH.subarray(0x200, 0x240)));
  assert.equal(p.readSize, 16); assert.deepEqual(dev.reads, [64, 64, 32, 32, 16, 16, 16, 16]);
  dev.reads.length = 0; await flashRead(p, 0x300, 40); assert.deepEqual(dev.reads, [16, 16, 8]);
  assert.equal(READS.at(-1), 16, 'the old fixed size stays the floor');
  p.close();
}
{ // the browser refuses one write in three (its GATT queue busy): the packet is sent again, nothing is lost
  const dev = fakeDevice({ refuseEvery: 3 }), p = await BlePedal.attach(dev);
  for (let i = 0; i < 4; i++) assert.deepEqual(await flashRead(p, 64 * i, 64), Array.from(FLASH.subarray(64 * i, 64 * i + 64)));
  assert.ok(p.writeRetries > 0); assert.equal(p.readSize, 64, 'a refused write is not a lost reply');
  p.close();
}
RECONNECT.splice(0, RECONNECT.length, 10, 20, 30);   // short pauses for the test
{ // the link drops and comes back by itself: the page hears "reconnecting", then "back", never "lost"
  const dev = fakeDevice(), p = await BlePedal.attach(dev), heard = [];
  p.onreconnecting = () => heard.push('reconnecting'); p.onresumed = () => heard.push('back'); p.onlost = () => heard.push('lost');
  dev.drop(); await sleep(60);
  assert.deepEqual(heard, ['reconnecting', 'back']); assert.equal(dev.connects, 2); assert.equal(p.reconnects, 1);
  assert.deepEqual(await flashRead(p, 0, 64), Array.from(FLASH.subarray(0, 64)), 'requests work on the reopened link');
  p.close();
}
{ // a request sent while the link is down is answered after it comes back (the page's retry)
  const dev = fakeDevice(), p = await BlePedal.attach(dev); p.readTimeout = 40;
  dev.drop();
  assert.deepEqual(await flashRead(p, 0x40, 64), Array.from(FLASH.subarray(0x40, 0x80)));
  assert.equal(p.readSize, 64, 'replies lost to a drop do not shrink the pieces');
  p.close();
}
{ // the pedal is gone for good (switched off): every try fails, then the page hears "lost", once
  const dev = fakeDevice({ opens: 1 }), p = await BlePedal.attach(dev), heard = [];
  p.onreconnecting = () => heard.push('reconnecting'); p.onlost = () => heard.push('lost');
  dev.drop(); await sleep(120);
  assert.deepEqual(heard, ['reconnecting', 'lost']); assert.equal(dev.failOpens, 3);
  p.close();
}
{ // closed by the page during a reconnection: no "lost", and no new connection is kept
  const dev = fakeDevice({ opens: 1 }), p = await BlePedal.attach(dev), heard = [];
  p.onlost = () => heard.push('lost'); dev.drop(); p.close(); await sleep(120);
  assert.deepEqual(heard, []); assert.equal(dev.failOpens, 0);
}
console.log('BLE transport: framing, request/reply, 64-byte reads with step-down, write retry and reconnection (host mocks).');
process.exit(0);   // the reply timeouts are still pending
