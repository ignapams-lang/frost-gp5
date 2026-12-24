import assert from 'node:assert/strict';
import { FILES, PedalFiles, crc32, recordLabel } from '../../web/pedal.js';
import { Store, assetName, groupCache, recordCrc } from '../../web/store.js';

// NOR-like flash with faults at the protocol boundary: a refused pause does
// not write, whereas a lost acknowledgement can follow a completed write.
function pedal(writeDelay = async () => {}) {
  const flash = new Uint8Array(FILES.SECTORS * FILES.SECTOR).fill(255);
  const calls = [], faults = new Map();
  const ask = async q => {
    const command = q[1], addr = (q[2] | q[3] << 8 | q[4] << 16 | q[5] << 24) >>> 0;
    const offset = addr - FILES.BASE, key = `${command}:${addr}`;
    calls.push([...q]);
    const fault = faults.get(key)?.shift();
    if (fault === 'refuse') return Uint8Array.of(0x7e, command, 0);
    if (command === 5) return Uint8Array.of(0x7e, command, 1, ...flash.subarray(offset, offset + q[6]));
    if (command === 7) flash.fill(255, offset, offset + FILES.SECTOR);
    if (command === 8) for (let i = 6; i < q.length; i++) flash[offset + i - 6] &= q[i];
    if (fault === 'lost') return null;
    if (fault === 'corrupt') flash[offset] ^= 1;
    return Uint8Array.of(0x7e, command, 1);
  };
  return { store: new Store(new PedalFiles(ask, 3, { writeDelay })), calls, faults };
}
function record(size, label) {
  const r = new Uint8Array(size);
  r.set(new TextEncoder().encode(label));
  new DataView(r.buffer).setUint32(size - 4, crc32(r.subarray(0, size - 4)), true);
  return r;
}

for (const [kind, size] of [['amp', 400], ['ir', 1048]]) {
  const p = pedal(), rec = record(size, 'TEST');
  // Match the reported xx20b0 chunk offset, with two negative acknowledgements.
  const chunk = FILES.BASE + 0xb0;
  p.faults.set(`7:${FILES.BASE}`, ['refuse']);
  p.faults.set(`8:${chunk}`, ['refuse', 'refuse']);
  // This chunk was programmed, but its acknowledgement never reached the host.
  p.faults.set(`8:${chunk + 56}`, ['lost']);
  if (kind === 'amp') await p.store.ampPut(1, rec); else await p.store.irPut(0, rec);
  assert.deepEqual(await p.store.slot(kind, kind === 'amp' ? 1 : 0), rec);
  const retries = p.calls.filter(q => q[1] === 8 && (q[2] | q[3] << 8 | q[4] << 16 | q[5] << 24) === chunk);
  assert.equal(retries.length, 3);
  assert.deepEqual(retries[1], retries[0]);
  assert.deepEqual(retries[2], retries[0]);

  // A persistent failure must exhaust the limit and leave the previous copy.
  const spare = FILES.BASE + FILES.SECTOR;
  p.faults.set(`8:${spare + 0xb0}`, Array(8).fill('refuse'));
  await assert.rejects(p.store.putSlot(kind, kind === 'amp' ? 1 : 0, record(size, 'REPLACE')), /program failed/);
  assert.deepEqual(await p.store.slot(kind, kind === 'amp' ? 1 : 0), rec);
  assert.equal(p.faults.get(`8:${spare + 0xb0}`).length, 0);
  assert.equal(p.calls.filter(q => q[1] === 7 && (q[2] | q[3] << 8 | q[4] << 16 | q[5] << 24) === FILES.BASE).length, 2,
    'the committed old sector must never be erased during the failed replacement');

  // Successful acknowledgements cannot bypass the full data read-back check.
  p.faults.set(`8:${spare + 64}`, ['corrupt']);
  await assert.rejects(p.store.putSlot(kind, kind === 'amp' ? 1 : 0, record(size, 'CORRUPT')), /read-back failed/);
  assert.deepEqual(await p.store.slot(kind, kind === 'amp' ? 1 : 0), rec);
}

// Erase refusals are bounded too, and ordinary reads retain their behavior.
let attempts = 0;
const refused = new PedalFiles(async q => { attempts++; return Uint8Array.of(q[0], q[1], 0); }, 3, { writeDelay: async () => {} });
await assert.rejects(refused.erase(FILES.BASE), /erase failed/);
assert.equal(attempts, 8);
attempts = 0;
await assert.rejects(refused.read(FILES.BASE, 4), /flash read failed/);
assert.equal(attempts, 1);
// 32s: a long run of refusals (the pedal busy re-syncing with its DSP) is ridden
// out: seven refusals of one chunk, then success, with growing pauses.
{ const waits = [], p = pedal(async ms => { waits.push(ms); }), rec = record(400, 'LONG');
  const chunk = FILES.BASE + 0xb0; p.faults.set(`8:${chunk}`, Array(7).fill('refuse'));
  await p.store.ampPut(2, rec); assert.deepEqual(await p.store.slot('amp', 2), rec);
  assert.deepEqual(waits, [100, 200, 300, 400, 500, 600, 700]); }
for (const [kind, size, index] of [['amp', 400, 1], ['ir', 1048, 0]]) {
  const p = pedal(), original = record(size, 'ORIGINAL'), neighbour = record(size, 'NEIGHBOUR');
  // Put non-zero synthetic audio data in the records so preserving it is tested.
  original.fill(37,16,size-4);new DataView(original.buffer).setUint32(size-4,crc32(original.subarray(0,size-4)),true);
  await p.store.putSlot(kind,index,original);await p.store.putSlot(kind,index+1,neighbour);
  const rename = (name, expected=undefined) => kind==='amp' ? p.store.ampRename(index,name,expected) : p.store.irRename(index,name,expected);
  assert.equal(await rename('  NEW NAME  ',recordCrc(original)),true);
  const renamed=await p.store.slot(kind,index);
  assert.equal(recordLabel(renamed),'NEW NAME');
  assert.deepEqual(renamed.subarray(16,size-4),original.subarray(16,size-4));
  assert.equal(recordCrc(renamed),crc32(renamed.subarray(0,size-4)));
  assert.deepEqual(await p.store.slot(kind,index+1),neighbour);
  const writes=()=>p.calls.filter(q=>q[1]===7 || q[1]===8).length, before=writes();
  assert.equal(await rename('NEW NAME'),false);
  for(const name of ['', '   ', '1234567890123456', 'Bad\nName', 'Guitár']) await assert.rejects(()=>rename(name));
  await assert.rejects(()=>rename('STALE',recordCrc(original)),/changed on the pedal/);
  assert.equal(writes(),before,'no writes for invalid, stale or unchanged names');
  // Refuse programming in whichever sector the next copy-on-write will use.
  const files=await p.store.scan(),used=new Set(files.flatMap(h=>Array.from({length:h.sectors},(_,k)=>h.sector+k)));
  const spare=Array.from({length:FILES.SECTORS},(_,i)=>i).find(i=>!used.has(i));
  p.faults.set(`8:${FILES.BASE+spare*FILES.SECTOR+0xb0}`,Array(8).fill('refuse'));
  await assert.rejects(()=>rename('FAILED'),/program failed/);
  assert.deepEqual(await p.store.slot(kind,index),renamed);
  assert.deepEqual(await p.store.slot(kind,index+1),neighbour);
  // A group changed after the rename read: reject its stale snapshot instead
  // of overwriting the concurrent neighbour update.
  const write=p.store.writeGroup,concurrent=record(size,'CONCURRENT');
  p.store.writeGroup=async(...args)=>{
    p.store.writeGroup=write;await p.store.putSlot(kind,index+1,concurrent);
    return write.apply(p.store,args);
  };
  await assert.rejects(()=>rename('CONFLICT'),/group changed/);
  assert.deepEqual(await p.store.slot(kind,index),renamed);
  assert.deepEqual(await p.store.slot(kind,index+1),concurrent);
}
assert.equal(assetName('123456789012345'),'123456789012345');
const empty=pedal();await assert.rejects(()=>empty.store.irRename(0,'EMPTY'),/missing or damaged/);
await assert.rejects(()=>empty.store.ampRename(0,'BUILT IN'),/stored user/);
await assert.rejects(()=>empty.store.irRename(63,'OUTSIDE'),/stored user/);
// ---- a group that reads back wrong (a Bluetooth reply gone astray) is never taken as an empty one ----
for (const lasting of [false, true]) {
  const p = pedal(), a = record(400, 'KEEP A'), b = record(400, 'KEEP B');
  await p.store.ampPut(1, a); await p.store.ampPut(2, b);
  const h = (await p.store.scan())[0], real = p.store.f.read.bind(p.store.f); let bad = lasting ? Infinity : 1;
  p.store.f.read = async (addr, n) => { const d = await real(addr, n); if (n === h.length && bad-- > 0) d[500] ^= 1; return d; };
  const writes = () => p.calls.filter(q => q[1] === 7 || q[1] === 8).length, before = writes();
  if (lasting) {
    await assert.rejects(p.store.ampPut(3, record(400, 'NEW')), /could not be read correctly/);
    assert.equal(writes(), before, 'nothing erased or written');
    assert.deepEqual((await p.store.amps()).models, {}); assert.deepEqual([...p.store.damaged], ['amp-0'], 'the list says what is missing');
    bad = 0; assert.equal(Object.keys((await p.store.amps()).models).length, 2); assert.equal(p.store.damaged.size, 0);
  } else {
    await p.store.ampPut(3, record(400, 'NEW'));
    assert.deepEqual(Object.values((await p.store.amps()).models).map(m => m.label), ['KEEP A', 'KEEP B', 'NEW']);
  }
}
{ // the pedal rewrites a group (a save on the pedal) after the page looked at the file list: found at its new place
  const p = pedal(); await p.store.ampPut(1, record(400, 'ONE'));
  const files = await p.store.scan(); await p.store.ampPut(2, record(400, 'TWO'));
  assert.deepEqual(Object.values((await p.store.amps(undefined, files)).models).map(m => m.label), ['ONE', 'TWO']);
}
{ // the browser's copy: the second connection reads only the file list; a changed group and a spoiled copy are read again
  const box = {}, storage = { getItem: k => box[k] ?? null, setItem: (k, v) => { box[k] = v; } }, p = pedal();
  const open = () => { const s = new Store(p.store.f, 2, groupCache(storage)); s.count = async () => { p.calls.length = 0; const m = (await s.amps()).models; return [Object.values(m).map(x => x.label).join(), p.calls.length]; }; return s; };
  await p.store.ampPut(1, record(400, 'ONE'));
  const [, first] = await open().count(); assert.ok(first > FILES.SECTORS);
  assert.deepEqual(await open().count(), ['ONE', FILES.SECTORS]);
  await p.store.ampPut(1, record(400, 'CHANGED')); assert.deepEqual(await open().count(), ['CHANGED', first]);
  const all = JSON.parse(box['frost.groups']); all['amp-0'].data = all['amp-0'].data.replace(/A/, 'B'); box['frost.groups'] = JSON.stringify(all);
  assert.deepEqual(await open().count(), ['CHANGED', first]);
}
console.log('AMP/CAB write recovery, rename payload/checksums, validation and copy preservation checks passed');
