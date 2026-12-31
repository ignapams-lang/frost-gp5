import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { crc32 } from '../../web/pedal.js?v=1.21.23';
import { Store, checkPreset, copyPresetEffects, defaultCopyPositions, presetEffectPositions, recordStride, samePresetRecord } from '../../web/store.js?v=1.21.23';
import { DemoStore, buildPresetRecord, readPresetRecord } from '../../web/demo_store.js?v=1.21.23';
const seal = r => { new DataView(r.buffer).setUint32(r.length - 4, crc32(r.subarray(0, -4)), true); return r; };
function fixture(name, n, native, source) {
  const types = source ? [29, 42, 3, 255, 1, 19] : [1, 3, 8, 255, 29, 255];
  const chain = { native, types: [...types, ...Array(n-6).fill(255)],
    enabled: [...[1, 0, 1, 0, 1, 1], ...Array(n-6).fill(0)],
    values: Array.from({length:n}, (_, k) => types[k] === 255 || k >= 6 ? [] : [k + 0.125, k + 0.75]),
    order: [...(source ? [5, 1, 2, 0, 4, 3] : [2, 1, 5, 0, 4, 3]), ...Array.from({length:n-6},(_,k)=>k+6)],
    cabs: Array.from({length:n},(_,k)=>types[k]===3?7:0) };
  const r = buildPresetRecord(name, chain);
  r[n===6?27:30] = source ? 2 : 1<<5;  // source TAPE marked CTL, destination empty slot had bit
  r[32 + recordStride(r) * (source ? 1 : 0) + 2] = 1; // bypass field
  return seal(r);
}
for (const [n,native] of [[6,false],[9,false],[9,true]]) {
  const s = fixture('SOURCE', n, native, true), d = fixture('DEST', n, native, false);
  const s0 = s.slice(), d0 = d.slice(), stride = recordStride(d);
  const { record, changes } = copyPresetEffects(s,d,[{from:1,to:2},{from:0,to:0}]);
  assert.deepEqual(changes,[{from:1,to:2,type:42,replaced:null},{from:0,to:0,type:19,replaced:8}]);
  checkPreset(record);
  assert.equal(readPresetRecord(record).name,'DEST');
  assert.deepEqual(readPresetRecord(record).order,readPresetRecord(d).order);
  assert.deepEqual(readPresetRecord(record).cabs,readPresetRecord(d).cabs);
  assert.deepEqual(record.subarray(32+stride*5,32+stride*6),s.subarray(32+stride,32+stride*2)); // exact fractional params, on/off & bypass
  assert.deepEqual(record.subarray(32+stride*2,32+stride*3),s.subarray(32+stride*5,32+stride*6));
  assert.equal(record[n===6?27:30],32); // CTL moved with source, all other bits unchanged
  const allowed = new Set([n===6?27:30,...Array.from({length:stride},(_,k)=>32+stride*5+k),...Array.from({length:stride},(_,k)=>32+stride*2+k),...Array.from({length:4},(_,k)=>record.length-4+k)]);
  for (let k=0;k<record.length;k++) if (!allowed.has(k)) assert.equal(record[k],d[k]);
  assert.deepEqual(s,s0); assert.deepEqual(d,d0);
  assert.throws(()=>copyPresetEffects(s,d,[]),/Select at least/);
  assert.throws(()=>copyPresetEffects(s,d,[{from:1,to:2},{from:0,to:2}]),/different valid/);
  assert.throws(()=>copyPresetEffects(s,d,[{from:2,to:0}]),/Capture and cabinet/);
  assert.throws(()=>copyPresetEffects(s,d,[{from:1,to:1}]),/Capture and cabinet/);
  assert.throws(()=>copyPresetEffects(s,d,[{from:5,to:0}]),/empty block/);
  assert.throws(()=>copyPresetEffects(s,d,[{from:-1,to:0}]),/valid destination/);
  const bad = d.slice(); bad[22]=bad[21]; seal(bad); assert.throws(()=>presetEffectPositions(bad),/Invalid preset block order/);
}
assert.throws(()=>copyPresetEffects(fixture('S',6,false,true),fixture('D',9,false,false),[{from:0,to:0}]),/different record formats/);
const catalog = JSON.parse(readFileSync(new URL('../../web/effects.json',import.meta.url)));
const demo = new DemoStore(catalog), src=await demo.presetGet(0), dst=await demo.presetGet(1);
const patch = copyPresetEffects(src,dst,[{from:5,to:4}]).record;
await demo.presetReplaceChecked(1,dst,patch);
assert.ok(samePresetRecord(await demo.presetGet(1),patch));
assert.ok(samePresetRecord(await demo.presetGet(0),src));
await assert.rejects(demo.presetReplaceChecked(1,dst,patch),/changed since preview/);
// Exercise real Store method with a synthetic grouped file and expected seq.
const store=new Store({},4), G=store.group('pst'); let data=new Uint8Array(G.size*G.slots), writes=0;
data.set(src,0); data.set(dst,G.size);
store.scan=async()=>[{seq:17,firm:G.firm,name:G.prefix+'0'}];
store.readGroup=async()=>data.slice();
store.writeGroup=async(kind,g,updated,say,seq)=>{assert.equal(kind,'pst'); assert.equal(g,0); assert.equal(seq,17);writes++;data=updated.slice();};
await store.presetReplaceChecked(1,dst,patch);
assert.equal(writes,1);assert.deepEqual(data.subarray(0,G.size),src);assert.deepEqual(data.subarray(G.size,2*G.size),patch);
await assert.rejects(store.presetReplaceChecked(1,dst,patch),/changed since preview/);assert.equal(writes,1);
console.log('Preset effect copy: exact slot data, CTL, untouched blocks, stale write guard and validation passed');

// Review regression: DUALECHO's appended QUALITY is absent in an older
// version-4 record. The controller recalls its default (STD), not eff.load.
import { validatePresetChain, chainCost, tailCap } from '../../web/dsp_cost.js?v=1.21.23';
import { storedValuesToHuman, GATE_KNOB } from '../../web/stored_units.js?v=1.21.23';
import { FILES, PedalFiles } from '../../web/pedal.js?v=1.21.23';
const nativeCatalog=JSON.parse(readFileSync(new URL('../../web/effects-48k.json',import.meta.url)));
const legacyTypes=[80,51,8,3,22,255,255,255,255];
const legacyValues=legacyTypes.map(t=>(nativeCatalog.effects[t]?.params||[]).map(p=>p.initial/p.scale));
legacyValues[0].pop(); // prior seven-parameter DUALECHO
const identity=legacyTypes.map((_,k)=>k);
const legacy=buildPresetRecord('OLD DUAL',{native:true,types:legacyTypes,enabled:legacyTypes.map(t=>t!==255),order:identity,values:legacyValues,cabs:Array(9).fill(0)});
const gate=buildPresetRecord('GATE',{native:true,types:[1,...Array(8).fill(255)],enabled:[1,...Array(8).fill(0)],order:identity,values:[[GATE_KNOB[50]],...Array(8).fill([])]});
function human(rec) { const d=readPresetRecord(rec,{floats:true});d.values=d.values.map((v,k)=>storedValuesToHuman(d.types[k],v));return d; }
validatePresetChain(nativeCatalog,human(legacy)); // 207,600 fits
const legacyCopy=copyPresetEffects(gate,legacy,[{from:0,to:5}]).record, beforeValidation=legacyCopy.slice();
const oldD=human(legacyCopy), oldVals=oldD.values.map((values,k)=>({type:oldD.types[k],values}));
assert.equal(chainCost(nativeCatalog,oldD.types,oldVals),205200);
assert.throws(()=>validatePresetChain(nativeCatalog,oldD),/DSP limit/);
assert.equal(oldD.values[0].length,7,'validation must not pad originals');
assert.deepEqual(legacyCopy,beforeValidation,'raw bytes remain unchanged');
oldD.values[0].push(0);assert.equal(chainCost(nativeCatalog,oldD.types,oldVals),213900);
assert.throws(()=>validatePresetChain(nativeCatalog,oldD),/DSP limit/);
oldD.values[0][7]=NaN;assert.throws(()=>validatePresetChain(nativeCatalog,oldD),/DSP limit/);

// Maintainer regression: a previously capped delay remains playable at the same
// effective time. Test the complete copy plan including non-identity slot order.
for (const cat of [catalog, nativeCatalog]) {
  const chain = (types, order = [0,1,2,3,4,5,6,7,8]) => ({
    native: cat.rate === 48000, types: [...types,...Array(9-types.length).fill(255)],
    enabled: [...types.map(t=>t !== 255),...Array(9-types.length).fill(0)],
    values: [...types.map(t=>(cat.effects[t]?.params||[]).map(p=>p.initial)),...Array(9-types.length).fill([])],
    order,
  });
  const copy = (srcChain, dstChain, instructions) => {
    const sr=buildPresetRecord('SRC',srcChain),dr=buildPresetRecord('DST',dstChain);
    const plan=copyPresetEffects(sr,dr,instructions);
    const source=readPresetRecord(sr,{floats:true}),destination=readPresetRecord(dr,{floats:true}),after=readPresetRecord(plan.record,{floats:true});
    return {after, destination, source, changes:plan.changes, check:()=>validatePresetChain(cat,after,{source,destination,changes:plan.changes})};
  };
  const capped = chain([68,17,255],[2,1,0,3,4,5,6,7,8]), gain=chain([0]);
  const max = d => tailCap(cat,d.types,d.types.map((type,k)=>({type,values:d.values[k]})),1)?.ms;
  const same=copy(gain,capped,[{from:0,to:0}]);
  assert.ok(max(same.destination)<same.destination.values[1][2]);
  assert.equal(max(same.destination),max(same.after)); same.check();
  assert.equal(same.after.values[1][2],same.destination.values[1][2],'stored TIME unchanged');
  // Replacing the owner with the high-quality version really reduces playback.
  const hq=chain([68]); hq.values[0][6]=1;
  const short=copy(hq,capped,[{from:0,to:2}]);
  assert.ok(max(short.after)<max(short.destination)); assert.throws(short.check,/shorten a delay/);
  const shortTime=structuredClone(capped); shortTime.values[1][2]=80;
  const ok=copy(hq,shortTime,[{from:0,to:2}]);
  assert.ok(max(ok.after)<max(ok.destination) && max(ok.after)>=80); ok.check();
  // Newly adding SHIMMER reduces an otherwise uncapped delay.
  const uncapped=chain([255,17,255]);
  assert.throws(copy(chain([68]),uncapped,[{from:0,to:0}]).check,/shorten a delay/);
  // Incoming delays use their own source baseline, never the prior target's
  // shorter unrelated TIME. Copying the already-capped source is permitted
  // if its actual sound isn't shortened further.
  const src=chain([68,17,255],[1,2,0,3,4,5,6,7,8]);
  const dst=chain([68,17,255],[2,0,1,3,4,5,6,7,8]); dst.values[1][2]=80;
  copy(src,dst,[{from:0,to:2}]).check();
  const d=chain([68,17]); d.values[1][2]=80;
  assert.throws(copy(chain([17]),d,[{from:0,to:1}]).check,/shorten a delay/);
  // Missing parameter defaults are applied to both sides.
  const missing=structuredClone(capped); missing.values[0].pop();
  copy(gain,missing,[{from:0,to:0}]).check();
}
// Presets of regular Frost stay in their old format on a 48 kHz pedal, which corrects them at each load: the first NAM and
// IR stay, and the IR moves next to the NAM. They are valid destinations; the copy leaves those blocks as stored.
for (const native of [false, true]) {
  const N = 255, slots = [0,1,2,3,4,5,6,7,8];
  const chain = (types, order = slots) => ({ native, order, types: [...types,...Array(9-types.length).fill(N)],
    enabled: [...types.map(t=>t !== N),...Array(9-types.length).fill(0)],
    values: [...types.map(t=>(nativeCatalog.effects[t]?.params||[]).map(p=>p.initial)),...Array(9-types.length).fill([])] });
  const check = (from, to, at) => {
    const sr=buildPresetRecord('SRC',from), dr=buildPresetRecord('DST',to), plan=copyPresetEffects(sr,dr,[{from:0,to:at}]);
    const read=r=>readPresetRecord(r,{floats:true}), after=read(plan.record);
    validatePresetChain(nativeCatalog,after,{source:read(sr),destination:read(dr),changes:plan.changes});
    assert.deepEqual(after.types.filter(t=>t===3||t===33),to.types.filter(t=>t===3||t===33),'NAM and IR blocks stay as stored');
  };
  const gain = chain([0]);
  check(gain, chain([33,3]), 2);
  check(gain, chain([33,0,3]), 3);                    // IR away from its NAM
  check(gain, chain([3,33]), 2);                      // IR before the NAM
  check(gain, chain([3,33,N],[1,2,0,3,4,5,6,7,8]), 3);  // the same rule by position, not by slot
  check(gain, chain([3,3]), 2);                       // two cabinets
  check(gain, chain([33,33]), 2);                     // two NAM blocks
  check(gain, chain([33,3,0,3]), 4);
  check(chain([0,3,3]), chain([33,3]), 2);            // the source may be one too
  // An effect put between the NAM and its IR really does move the cabinet, and real limits still hold.
  assert.throws(()=>check(gain, chain([33,N,3]), 1),/move a cabinet block/);
  assert.throws(()=>check(chain([68]), chain([3,3,68]), 3),/effect memory/);
}
// Reserve exact matches before assigning unmatched effects to empties or
// replacements: early position 0 is protected, position 1 is an exact match.
assert.deepEqual(defaultCopyPositions([0,1],[{position:1,type:1},{position:2,type:2}]),[2,1]);
assert.deepEqual(defaultCopyPositions([0,1],[{position:1,type:1},{position:2,type:2},{position:3,type:255}]),[3,1]);
assert.deepEqual(defaultCopyPositions([0,1],[{position:0,type:2},{position:1,type:1}]),[0,1]);
assert.throws(()=>defaultCopyPositions([0,1],[{position:1,type:1}]),/Not enough/);
console.log('Effect-copy review: retained and incoming delay baselines, normalized defaults, exact position reservation passed');

// A real Store/PedalFiles path with NOR-like flash. Recall during the slow
// initial file reads must refuse prior to erase; recall after data programming
// and before publishing the header must keep the prior committed preset.
{
  const flash=new Uint8Array(FILES.SECTOR*FILES.SECTORS).fill(255), calls=[];
  let phase='seed', active=0, queued=255, wrote=false, denyGuard=false;
  const ask=async q=>{
    const command=q[1], addr=(q[2]|q[3]<<8|q[4]<<16|q[5]<<24)>>>0, offset=addr-FILES.BASE;
    calls.push(command);
    if(command===0x0e) return Uint8Array.of(0x7e,command,denyGuard?0:1);
    if(command===0x1c){assert.equal(calls.at(-2),0x0e,'status must follow refreshed controller guard');return Uint8Array.of(0x7e,command,1,active,queued,0,0,0,100,1);}
    if(command===5){
      if(phase==='initial-read' && offset%FILES.SECTOR >=64) active=1;
      if(phase==='readback' && wrote) active=1;
      return Uint8Array.of(0x7e,command,1,...flash.subarray(offset,offset+q[6]));
    }
    if(command===7){wrote=true;flash.fill(255,offset,offset+FILES.SECTOR);}
    if(command===8){
      // A refused header write followed by a queued recall must not be
      // blindly retried after the guard might have elapsed.
      if(phase==='header-retry' && offset%FILES.SECTOR===0){queued=1;return Uint8Array.of(0x7e,command,0);}
      wrote=true;q.slice(6).forEach((v,k)=>flash[offset+k]&=v);
    }
    return Uint8Array.of(0x7e,command,1);
  };
  const real=new Store(new PedalFiles(ask,1,{writeDelay:async()=>{}}),4);
  await real.presetPut(0,src);await real.presetPut(1,dst);
  const countWrites=()=>calls.filter(c=>c===7||c===8).length;
  let count=countWrites();phase='initial-read';active=0;wrote=false;
  await assert.rejects(real.presetReplaceChecked(1,dst,patch),/may now be playing/);
  assert.equal(countWrites(),count,'no flash writes when recalled during pre-write read');
  phase='idle';active=0;queued=1;await assert.rejects(real.presetReplaceChecked(1,dst,patch),/may now be playing/);
  assert.equal(countWrites(),count,'no writes when preset is queued');
  queued=255;denyGuard=true;await assert.rejects(real.presetReplaceChecked(1,dst,patch),/storage guard/);
  assert.equal(countWrites(),count,'no writes without guard acknowledgement');denyGuard=false;
  phase='readback';wrote=false;active=0;
  await assert.rejects(real.presetReplaceChecked(1,dst,patch),/may now be playing/);
  assert.ok(countWrites()>count,'uncommitted data was written');
  phase='idle';active=0;assert.ok(samePresetRecord(await real.presetGet(1),dst),'old preset remains because the new header was not published');
  assert.ok(samePresetRecord(await real.presetGet(0),src),'other preset unchanged');
  phase='header-retry';queued=255;active=0;wrote=false;
  await assert.rejects(real.presetReplaceChecked(1,dst,patch),/may now be playing/);
  phase='idle';queued=255;assert.ok(samePresetRecord(await real.presetGet(1),dst),'refused header retry was not committed');
  await real.presetReplaceChecked(1,dst,patch);
  assert.ok(samePresetRecord(await real.presetGet(1),patch),'idle write succeeds');
}
console.log('Review regressions passed: legacy firmware defaults and guarded pre-write/commit recall checks');
