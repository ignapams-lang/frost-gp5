"""frost_blemidi: BLE-MIDI framing for a Bluetooth stack that is not OpenGP5's driver, against the web editor's codec
(web/ble.js encodeBle / bleDecoder, re-stated here) in both directions."""
import ctypes as ct
import os
from pathlib import Path
import random
import sys
import unittest
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from host import build


def encode_ble(message, ms=0, size=20):
    """web/ble.js encodeBle: one MIDI message as BLE-MIDI packets."""
    header, time = 0x80 | ((ms >> 7) & 0x3F), 0x80 | (ms & 0x7F)
    data = list(message)
    if data[0] != 0xF0: return [bytes([header, time] + data)]
    stream = [time] + data[:-1] + [time, 0xF7]
    packets, at = [], 0
    while at < len(stream):
        end = min(len(stream), at + size - 1)
        if end == len(stream) - 1: end -= 1
        packets.append(bytes([header] + stream[at:end]))
        at = end
    return packets


def decode_ble(packets):
    """web/ble.js bleDecoder: whole SysEx messages from notification values."""
    out, sysex = [], None
    for packet in packets:
        i = 1
        while i < len(packet):
            b = packet[i]
            if b < 0x80:
                if sysex is not None: sysex.append(b)
                i += 1; continue
            if b == 0xF7 and sysex is not None and i == len(packet) - 1: pass
            else:
                i += 1
                if i >= len(packet): break
                b = packet[i]
            if b >= 0xF8: i += 1; continue
            if b == 0xF0: sysex = [0xF0]
            elif b == 0xF7:
                if sysex is not None: out.append(bytes(sysex + [0xF7]))
                sysex = None
            else: sysex = None
            i += 1
    return out


def usb_events(sysex):
    """A SysEx as USB-MIDI events, as the platform's protocol code writes its replies."""
    ev, i = [], 0
    while len(sysex) - i > 3:
        ev += [0x04] + list(sysex[i:i + 3]); i += 3
    rest = list(sysex[i:])
    ev += [0x04 + len(rest)] + rest + [0] * (3 - len(rest))
    return bytes(ev)


def sysex_from_events(ev):
    msg = []
    for k in range(0, len(ev), 4):
        cin = ev[k] & 15
        n = 3 if cin in (4, 7) else 2 if cin == 6 else 1 if cin == 5 else 0
        msg += list(ev[k + 1:k + 1 + n])
    return bytes(msg)


class BleMidiPortTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = ct.CDLL(str(build(ROOT / ('build/ble_midi_port.dll' if os.name == 'nt' else 'build/ble_midi_port.so'),
                                    ROOT / 'tests/ble_midi_port_host.c')))

    def setUp(self):
        self.lib.init()

    def write(self, packet):
        self.lib.write_value(packet, len(packet))

    def events(self, room=4096):
        buf = (ct.c_uint8 * room)()
        n = self.lib.read_events(buf, room)
        return bytes(buf[:n])

    def notifications(self):
        buf = (ct.c_uint8 * 4096)()
        n = self.lib.sent_bytes(buf, 4096)
        raw, out, i = bytes(buf[:n]), [], 0
        while i < len(raw):
            out.append(raw[i + 1:i + 1 + raw[i]]); i += 1 + raw[i]
        return out

    def test_editor_requests_arrive_whole(self):
        pick = random.Random(5)
        for size in list(range(2, 70)) + [200, 400]:
            body = bytes(pick.randrange(128) for _ in range(size))
            message = b'\xF0' + body + b'\xF7'
            ev = b''
            for packet in encode_ble(message, ms=pick.randrange(0x2000)):
                self.assertLessEqual(len(packet), 20)
                self.write(packet)
                ev += self.events()                           # the main loop reads between writes
            self.assertEqual(self.events(), b'')
            self.assertEqual(sysex_from_events(ev), message, size)
            self.assertEqual(ev[-4] & 15, 4 + (len(message) % 3 or 3))   # the closing event says how many bytes
        self.assertEqual(self.lib.stat(3), 0)

    def test_replies_become_notifications_the_editor_reads(self):
        self.lib.set_notify(1)
        pick = random.Random(7)
        for size in list(range(1, 60)) + [189, 300]:
            message = b'\xF0' + bytes(pick.randrange(128) for _ in range(size)) + b'\xF7'
            self.lib.clear_sent()
            ev = usb_events(message)
            self.assertEqual(self.lib.reply(ev, len(ev), pick.randrange(1 << 20)), 1)
            sent = self.notifications()
            self.assertTrue(all(2 <= len(v) <= 20 and v[0] & 0x80 for v in sent), size)
            self.assertEqual(decode_ble(sent), [message], size)
        self.assertEqual(self.lib.stat(2), 61)

    def test_reply_events_split_anywhere_still_decode(self):
        self.lib.set_notify(1)
        message = b'\xF0' + bytes(range(100)) + b'\xF7'
        ev = usb_events(message)
        for cut in range(0, len(ev) + 1, 4):
            self.lib.clear_sent()
            self.lib.reply(ev[:cut], cut, 1234); self.lib.reply(ev[cut:], len(ev) - cut, 1234)
            self.assertEqual(decode_ble(self.notifications()), [message], cut)

    def test_notes_controllers_running_status_and_real_time(self):
        self.write(bytes([0x80, 0x81, 0x90, 60, 100, 61, 101, 0x82, 0xB0, 7, 127, 0x83, 0xC0, 5, 0x84, 0xF8]))
        self.assertEqual(self.events(), bytes([9, 0x90, 60, 100, 9, 0x90, 61, 101, 11, 0xB0, 7, 127, 12, 0xC0, 5, 0,
                                               15, 0xF8, 0, 0]))
        self.write(bytes([0x80, 0x81, 0xF0, 1, 2, 0x82, 0xFA, 3, 4, 0x83, 0xF7]))   # a start inside SysEx
        self.assertEqual(self.events(), bytes([4, 0xF0, 1, 2, 15, 0xFA, 0, 0, 7, 3, 4, 0xF7]))

    def test_nothing_is_sent_while_notifications_are_off(self):
        ev = usb_events(b'\xF0\x01\x02\xF7')
        self.assertEqual(self.lib.reply(ev, len(ev), 0), 0)
        self.assertEqual(self.notifications(), [])

    def test_a_new_connection_drops_half_done_messages(self):
        self.write(encode_ble(b'\xF0' + bytes(40) + b'\xF7')[0])            # the first part of a request only
        self.lib.set_notify(1)
        half = usb_events(b'\xF0' + bytes(30) + b'\xF7')[:8]
        self.lib.reply(half, len(half), 0)
        self.lib.reset()
        self.assertEqual(self.events(), b'')
        self.lib.set_notify(1); self.lib.clear_sent()
        message = b'\xF0\x7E\x00\xF7'
        for packet in encode_ble(message): self.write(packet)
        self.assertEqual(sysex_from_events(self.events()), message)
        ev = usb_events(message); self.lib.reply(ev, len(ev), 0)
        self.assertEqual(decode_ble(self.notifications()), [message])

    def test_full_queue_counts_drops_and_a_refused_notification_is_counted(self):
        for _ in range(60):
            self.write(bytes([0x80, 0x80, 0xF8, 0x80, 0xF8, 0x80, 0xF8]))
        self.assertEqual(self.lib.stat(5), 128); self.assertEqual(self.lib.stat(3), 52)
        self.lib.set_notify(1); self.lib.failing(1)
        ev = usb_events(b'\xF0\x01\xF7'); self.lib.reply(ev, len(ev), 0)
        self.assertEqual(self.lib.stat(4), 1)


if __name__ == '__main__':
    unittest.main()
