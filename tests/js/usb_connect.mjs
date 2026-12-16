// web/pedal.js MidiPedal.connect against a fake Web MIDI: the GP-5 ports are opened before use, and a port
// another program holds (Windows lets one program at a time have a MIDI port) gets its own message.
import assert from 'node:assert/strict';
import { MidiPedal, PORT_BUSY } from '../../web/pedal.js';

function port(name, id, { busy = false } = {}) {
  return { name, id, state: 'connected', opened: 0, async open() { if (busy) { const e = new Error('Port is not available'); e.name = 'InvalidAccessError'; throw e; } this.opened++; return this; }, send() {} };
}
function midi(outs, ins) {
  const access = { outputs: new Map(outs.map(p => [p.id, p])), inputs: new Map(ins.map(p => [p.id, p])), onstatechange: null };
  Object.defineProperty(globalThis, 'navigator', { value: { requestMIDIAccess: async () => access }, configurable: true });
  return access;
}

{ // the Frost port is picked and both sides are opened
  const out = port('GP-5 Open FW', 'o1'), inp = port('GP-5 Open FW', 'i1');
  const access = midi([port('Other synth', 'o0'), out], [inp]);
  const p = await MidiPedal.connect();
  assert.equal(p.out, out); assert.equal(p.inp, inp); assert.equal(out.opened, 1); assert.equal(inp.opened, 1);
  let lost = 0; p.onlost = () => lost++;
  access.onstatechange({ port: { id: 'o0', state: 'disconnected' } }); assert.equal(lost, 0, 'another device going away is not the pedal');
  access.onstatechange({ port: { id: 'i1', state: 'disconnected' } }); assert.equal(lost, 1);
  p.close();
}
{ // a port held by another program: said so, instead of "the pedal did not answer"
  midi([port('GP-5 Open FW', 'o1', { busy: true })], [port('GP-5 Open FW', 'i1')]);
  await assert.rejects(MidiPedal.connect(), e => e.message === PORT_BUSY);
}
{ // no GP-5 at all: the old message
  midi([port('Other synth', 'o0')], []);
  await assert.rejects(MidiPedal.connect(), /No GP-5 found on USB/);
}
console.log('USB connect: ports opened first, a busy port named as such (host mocks).');
