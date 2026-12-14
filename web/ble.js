// The Frost editor over Bluetooth LE (Web Bluetooth). The firmware takes the same
// SysEx protocol over BLE-MIDI as over USB and answers on the port that asked, so
// only the transport differs: this wraps a GATT characteristic as the two "ports"
// MidiPedal (pedal.js) talks to. Firmware installation stays USB-only.
import { MidiPedal } from './pedal.js?v=1.18.3';

export const BLE_MIDI_SERVICE = '03b80e5a-ede8-4b33-a751-6ce34ec4c700';
export const BLE_MIDI_IO = '7772e5db-3868-4112-a1a9-f2669d106bf3';
const READ = 16;     // flash bytes per reply over BLE (USB asks for 64)
const PACKET = 20;   // fits the smallest BLE MTU (23); the browser does not tell us the real one

/** One MIDI message as BLE-MIDI packets. A long SysEx continues in packets that
 *  carry only the header; the closing F7 keeps its timestamp byte beside it. */
export function encodeBle(message, ms = 0, max = PACKET) {
  const header = 0x80 | ((ms >> 7) & 0x3f), time = 0x80 | (ms & 0x7f), bytes = Array.from(message);
  if (bytes[0] !== 0xf0) return [Uint8Array.from([header, time, ...bytes])];
  const stream = [time, ...bytes.slice(0, -1), time, 0xf7], packets = [];
  for (let at = 0; at < stream.length;) {
    let end = Math.min(stream.length, at + max - 1);
    if (end === stream.length - 1) end--;   // do not part the last timestamp from F7
    packets.push(Uint8Array.from([header, ...stream.slice(at, end)]));
    at = end;
  }
  return packets;
}

/** Returns a function that takes notification packets and calls onSysex with each whole message. */
export function bleDecoder(onSysex) {
  let sysex = null;
  return packet => {
    for (let i = 1; i < packet.length; i++) {   // byte 0 is the header
      let b = packet[i];
      if (b < 0x80) { sysex?.push(b); continue; }
      if (b === 0xf7 && sysex && i === packet.length - 1) b = 0xf7;   // F7 parted from its timestamp
      else b = packet[++i];                      // the byte after a timestamp
      if (b === undefined) break;
      if (b >= 0xf8) continue;                   // real-time may sit inside SysEx
      if (b === 0xf0) sysex = [0xf0];
      else if (b === 0xf7) { if (sysex) onSysex(Uint8Array.from([...sysex, 0xf7])); sysex = null; }
      else sysex = null;                         // another message: its data bytes are ignored
    }
  };
}

export class BlePedal extends MidiPedal {
  static supported() { return typeof navigator !== 'undefined' && !!navigator.bluetooth; }

  static async connect() {
    if (!BlePedal.supported()) throw new Error('This browser has no Web Bluetooth. Use Chrome or Edge on a computer or Android.');
    let device;
    try {
      device = await navigator.bluetooth.requestDevice({
        filters: [{ namePrefix: 'Frost' }, { services: [BLE_MIDI_SERVICE] }], optionalServices: [BLE_MIDI_SERVICE],
      });
    } catch (e) {
      if (e.name === 'NotFoundError') throw new Error('No pedal chosen. Turn on SYSTEM > BLUETOOTH on the GP-5, then try again.');
      throw e;
    }
    return BlePedal.attach(device);
  }

  /** Connect (or connect again, no chooser) to a device already chosen. */
  static async attach(device) {
    const open = async () => {
      const server = await device.gatt.connect();
      const service = await server.getPrimaryService(BLE_MIDI_SERVICE);
      const io = await service.getCharacteristic(BLE_MIDI_IO);
      await io.startNotifications();
      return io;
    };
    let io;
    try { io = await open(); }
    catch {   // a first GATT connection often fails, above all on Android: once more
      device.gatt.disconnect();
      await new Promise(resolve => setTimeout(resolve, 600));
      try { io = await open(); } catch (e) { device.gatt.disconnect(); throw e; }
    }
    return new BlePedal(device, io);
  }

  constructor(device, io) {
    let open = true, queue = Promise.resolve();
    const inp = { onmidimessage: null };
    const decode = bleDecoder(data => inp.onmidimessage?.({ data }));
    const out = {
      name: device.name || 'Frost',
      // Messages are written one after another, so their packets never interleave.
      send(message) {
        const packets = encodeBle(message, Math.floor(performance.now()) & 0x1fff);
        queue = queue.then(async () => {
          for (const packet of packets) {
            if (!open) return;
            if (io.writeValueWithoutResponse) await io.writeValueWithoutResponse(packet);
            else await io.writeValue(packet);
          }
        }).catch(() => {});   // the ask times out and is retried
      },
    };
    super(out, inp);
    this.device = device;
    this.readTimeout = 2000;
    const notified = e => { const v = e.target.value; decode(new Uint8Array(v.buffer, v.byteOffset, v.byteLength)); };
    const gone = () => { open = false; this.onlost?.(); };
    io.addEventListener('characteristicvaluechanged', notified);
    device.addEventListener('gattserverdisconnected', gone);
    this.release = () => {
      open = false;
      io.removeEventListener('characteristicvaluechanged', notified);
      device.removeEventListener('gattserverdisconnected', gone);
      device.gatt.disconnect();
    };
  }

  /** BLE is slower than USB and drops replies more easily: one request at a time,
   *  at least 4 s for a reply, and flash reads in small, repeated pieces. */
  ask(payload, timeout = 1500) {
    const turn = (this.turn || Promise.resolve()).then(() =>
      payload[0] === 0x7e && payload[1] === 0x05 ? this.readFlash(payload) : super.ask(payload, Math.max(timeout, 4000)));
    this.turn = turn.catch(() => {});
    return turn;
  }

  /** 7E 05 addr(4) n -> 7E 05 01 data. A reply has no address in it, so a lost one is simply asked again. */
  async readFlash(payload) {
    const [, , a, b, c, d, n] = payload, start = (a | (b << 8) | (c << 16) | (d << 24)) >>> 0, out = [0x7e, 0x05, 1];
    for (let o = 0; o < n; o += READ) {
      const at = start + o, k = Math.min(READ, n - o);
      const request = [0x7e, 0x05, at & 255, (at >>> 8) & 255, (at >>> 16) & 255, (at >>> 24) & 255, k];
      let r = null;
      for (let i = 0; i < 4 && !(r && r.length === 3 + k); i++) r = await super.ask(request, this.readTimeout);
      if (!r || r.length !== 3 + k || r[2] !== 1) return r;
      out.push(...r.subarray(3));
    }
    return Uint8Array.from(out);
  }

  close() { super.close(); this.release?.(); this.release = null; }
}
