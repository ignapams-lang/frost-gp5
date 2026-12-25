// web/ble.js against a fake GATT pedal: BLE-MIDI framing and one question and answer.
import assert from 'node:assert/strict';
import { encodeBle, bleDecoder, BlePedal, QUERY_TRIES, READS, RECONNECT } from '../../web/ble.js';
import { LiveChain } from '../../web/live.js';
import { buildSysex, parseSysex, PedalFiles } from '../../web/pedal.js';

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
const infoReply = [0x7e, 0x0d, 1, 0, 0, 0, 0];
const request = bleDecoder(m => {
  const q = parseSysex(m);
  const reply = q[1] === 0x0d ? infoReply : [q[0], q[1], 1];
  for (const p of encodeBle(buildSysex(reply))) io.l.characteristicvaluechanged?.({ target: { value: new DataView(p.buffer) } });
});
io.writeValueWithoutResponse = async p => request(p);
const pedal = new BlePedal(device, io);
const replies = await Promise.all([pedal.ask([0x7e, 0x0d]), pedal.ask([0x7e, 0x05, ...new Array(60).fill(7)])]);
assert.deepEqual(replies.map(r => [...r]), [infoReply, [0x7e, 0x05, 1]]);
let lost = 0; pedal.onlost = () => lost++;
pedal.close();

// ---- a fake pedal on a fake GATT device: flash reads, refused writes, a link that drops ----
const sleep = ms => new Promise(r => setTimeout(r, ms));
const FLASH = Uint8Array.from({ length: 4096 }, (_, i) => (i * 7 + 3) & 255);
function fakeDevice({ maxRead = 64, refuseEvery = 0, opens = Infinity, lateFirst = 0, delay = 0, replyTimes, lose = [] } = {}) {
  let started;
  const dev = new Target(); dev.name = 'Frost'; dev.reads = []; dev.connects = 0; dev.failOpens = 0;
  let io = null, writes = 0;
  const answer = bleDecoder(m => {
    const q = parseSysex(m); if (!q || dev.down) return;
    let reply = infoReply;
    if (q[1] === 0x05) {
      const at = q[2] | (q[3] << 8) | (q[4] << 16) | (q[5] << 24), n = q[6]; dev.reads.push(n);
      if (lose.includes(dev.reads.length)) return;            // this reply (counted from 1) is lost
      if (n > maxRead) return;                                // too long for this link: the reply never comes
      reply = [0x7e, 0x05, 1, ...FLASH.subarray(at, at + n)];
    }
    const send = () => { for (const p of encodeBle(buildSysex(reply))) io.l.characteristicvaluechanged?.({ target: { value: new DataView(p.buffer) } }); };
    if (q[1] === 0x05 && lateFirst && !dev.lateDone) { dev.lateDone = true; setTimeout(send, lateFirst); return; }   // a slow radio: the first reply comes after the page gave up on it
    if (replyTimes) {
      started ??= performance.now();
      setTimeout(send, started + replyTimes.shift() - performance.now());
    } else if (delay) setTimeout(send, delay); else send();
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
{ // three pieces asked at once, and the short last one
  const dev = fakeDevice({ delay: 5 }), p = await BlePedal.attach(dev), f = new PedalFiles(q => p.ask(q), 3, { piece: 192 });
  assert.deepEqual([...await f.read(10, 700)], [...FLASH.subarray(10, 710)]);
  assert.deepEqual(dev.reads, [...new Array(10).fill(64), 60]); p.close();
}
for (const which of [1, 2, 3]) { // one of the three replies is lost, whichever: nothing lands at another address
  const dev = fakeDevice({ lose: [which] }), p = await BlePedal.attach(dev), f = new PedalFiles(q => p.ask(q), 3, { piece: 192 }); p.readTimeout = 60;
  assert.deepEqual([...await f.read(0, 384)], [...FLASH.subarray(0, 384)]);
  assert.equal(dev.reads.length, 9); assert.equal(p.together, true); p.close();
}
{ // losing replies again and again: one by one from then on
  const dev = fakeDevice({ lose: [2, 8] }), p = await BlePedal.attach(dev), f = new PedalFiles(q => p.ask(q), 3, { piece: 192 }); p.readTimeout = 60;
  assert.deepEqual([...await f.read(0, 768)], [...FLASH.subarray(0, 768)]); assert.equal(p.together, false); assert.equal(dev.reads.length, 18); p.close();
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
{ // the link drops in the middle of a long load and stays down longer than every retry: the load goes on, whole
  const dev = fakeDevice({ delay: 5 }), p = await BlePedal.attach(dev), files = new PedalFiles(q => p.ask(q)); p.readTimeout = 40;
  RECONNECT.splice(0, RECONNECT.length, 300);
  setTimeout(() => dev.drop(), 60);
  assert.deepEqual([...await files.read(0, 2048)], [...FLASH.subarray(0, 2048)]);
  assert.equal(p.reconnects, 1); assert.equal(p.readSize, 64);
  RECONNECT.splice(0, RECONNECT.length, 10, 20, 30);
  p.close();
}
{ // gone for good while a question waits: it ends without an answer, it does not hang
  const dev = fakeDevice({ opens: 1 }), p = await BlePedal.attach(dev); dev.drop();
  assert.equal(await p.ask([0x7e, 0x18]), null);
  p.close();
}
{ // a reply that comes late, after the page asked again: the next address must not get it (it has no address in it)
  const dev = fakeDevice({ lateFirst: 45, delay: 20 }), p = await BlePedal.attach(dev); p.readTimeout = 30;
  assert.deepEqual(await flashRead(p, 0x000, 64), Array.from(FLASH.subarray(0x000, 0x040)));
  assert.deepEqual(await flashRead(p, 0x040, 64), Array.from(FLASH.subarray(0x040, 0x080)), 'the late reply of 0x000 is not taken as 0x040');
  assert.deepEqual(await flashRead(p, 0x080, 64), Array.from(FLASH.subarray(0x080, 0x0c0)), 'later reads stay in step');
  p.close();
}
{ // A times out at 500 ms. Its first reply triggers sync at 650 ms, which times out at 1650 ms.
  // The duplicate A, sync reply and any B reply would arrive in order at 1900, 1950 and 2000 ms.
  const replyTimes = [650, 1900, 1950, 2000];
  const dev = fakeDevice({ replyTimes }), p = await BlePedal.attach(dev); p.readTimeout = 500;
  await assert.rejects(flashRead(p, 0, 128), /sync.*reconnect/i);
  await assert.rejects(flashRead(p, 64, 64), /sync.*reconnect/i);
  assert.deepEqual(dev.reads, [64, 64]);
  assert.deepEqual(replyTimes, [2000], 'sync was requested and B was never sent');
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
// ---- the editor's questions over a link that loses replies: asked again, and never answered with another block's ----
function questionDevice(reply) {
  const dev = new Target(); dev.name = 'Frost'; dev.asked = []; let c = null;
  const say = r => { for (const p of encodeBle(buildSysex(r))) c.l.characteristicvaluechanged?.({ target: { value: new DataView(p.buffer) } }); };
  const answer = bleDecoder(m => { const q = [...parseSysex(m)]; dev.asked.push(q.join(' ')); reply(q, dev.asked.length, say); });
  c = new Target(); c.startNotifications = async () => {}; c.writeValueWithoutResponse = async p => answer(p);
  dev.gatt = { connect: async () => ({ getPrimaryService: async () => ({ getCharacteristic: async () => c }) }), disconnect() {} };
  return dev;
}
const chainReply = [0x7e, 0x18, 1, 34, 13, 255, 255, 255, 255, 255, 255, 255, 0, 1, 2, 3, 4, 5, 6, 7, 8, 1, 1, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 1, 0, 0];
{ // two lost replies to the chain: the third brings it
  const dev = questionDevice((q, n, say) => { if (n > 2) say(chainReply); }), p = await BlePedal.attach(dev); p.readTimeout = 20;
  const c = await new LiveChain(q => p.ask(q)).chain();
  assert.deepEqual(c.types.slice(0, 3), [34, 13, 255]); assert.equal(dev.asked.length, 3);
  p.close();
}
{ // a pedal that never answers: three times, then null; an edit is sent once only
  const dev = questionDevice(() => {}), p = await BlePedal.attach(dev); p.readTimeout = 10;
  assert.equal(await p.ask([0x7e, 0x18]), null); assert.equal(dev.asked.length, QUERY_TRIES);
  p.ask([0x7e, 0x15, 0, 0, 1, 0]); await sleep(60); assert.equal(dev.asked.length, QUERY_TRIES + 1);
  p.close();
}
{ // block 0 answers late, after it was asked again: its second answer is not taken for block 1
  const slot = s => [0x7e, 0x14, 1, s, 10 + s, 1, s, 0, ...new Array(16).fill(0)];
  const dev = questionDevice((q, n, say) => setTimeout(() => say(slot(q[2])), n === 1 ? 30 : 15)), p = await BlePedal.attach(dev); p.readTimeout = 25;
  const live = new LiveChain(q => p.ask(q));
  for (const s of [0, 1, 2]) assert.equal((await live.slot(s)).type, 10 + s);
  p.close();
}
console.log('BLE transport: framing, request/reply, 64-byte reads with step-down, write retry and reconnection (host mocks).');
process.exit(0);   // the reply timeouts are still pending
