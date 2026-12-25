"""BLE beside Frost's own classic link (firmware/controller/frost_bt_share.c, tools/media_compat.py --ble-beside): the two
drivers' places in the radio's memory don't meet, and on one simulated radio (tests/frost_bt_share_host.c) BLE's events
and the link's turns take turns without a collision, the link waiting to be called, linked, with long packets and across
resets of the classic core."""
import ctypes as ct
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
import unittest
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from host import build, compiler
import media_compat as mc

C = ROOT / 'firmware/controller'
MEDIA = ROOT / '.deps/OpenGP5Media'
OFF, SCAN, FIRST, LINK, GAVE_UP = range(5)
BLE = 'run missed late collide_ble collide_classic stalls gap_most plans claims armed refused withheld withdrawn moved resets offs'.split()
NAMES = '''calls fhs fhs_bad unfinished first first_none links lost offset fine_lt link_ms link_ms_most windows synced missed late
poll null lmp other bad last_status last_lmp gap_most errors why where resets skipped irqs half half_fhs
put sent dropped repeats ops0 ops1 ops2 ops3'''.split()


def value(expr, n=None):
    """A C integer expression of ble.c or frost_btc.c (hex with u, + and *, n)"""
    e = re.sub(r'(0x[0-9A-Fa-f]+|\d+)u\b', r'\1', expr)
    if not re.fullmatch(r'[\s0-9a-fA-FxXn+*()]+', e): raise ValueError(expr)
    return eval(e, {}, {'n': n})


def defines(text):
    return {m[1]: m[3] for m in re.finditer(r'^#define (\w+)(\(n\))?\s+(.+?)\s*(?:/\*.*)?$', text, re.M)}


def classic_places():
    """frost_btc.c's places in the exchange memory: (name, first byte, bytes)"""
    d = defines((C / 'frost_btc.c').read_text(encoding='utf-8'))
    rxn = value(d['RXN']); link = value(d['LINK']); cipher = value(d['CIPHER'])
    l_bytes = int(re.search(r'L_BYTES = (\d+)', (C / 'frost_btc.c').read_text(encoding='utf-8'))[1])
    p = [('LINK', link, l_bytes), ('CIPHER', cipher, 0x1000 - cipher)]
    p += [('TXD%d' % n, value(d['TXD'], n), 10) for n in range(2)] + [('TXCTL%d' % n, value(d['TXCTL'], n), 32) for n in range(2)]
    p += [('TXDATA%d' % n, value(d['TXDATA'], n), 32) for n in range(2)]
    p += [('RXD%d' % n, value(d['RXD'], n), 14) for n in range(rxn)] + [('RXCTL%d' % n, value(d['RXCTL'], n), 32) for n in range(rxn)]
    p += [('RXDATA%d' % n, value(d['RXDATA'], n), 0x400) for n in range(rxn)]
    text = ''.join((C / n).read_text(encoding='utf-8') for n in ('frost_btc_link.c', 'frost_btc_music.c'))
    ring = int(re.search(r'bts_ring \(\(uint32_t \*\)(0x\w+)u', text)[1], 16) - 0x80000000
    l2 = int(re.search(r'l2 \(\*\(frost_l2cap \*\)(0x\w+)u', text)[1], 16) - 0x80000000
    p += [('MUSIC', ring, 4 * int(re.search(r'define PRING (\d+)u', text)[1])), ('L2CAP', l2, 0x2000)]
    return p


def ble_places(text):
    """ble.c's: its two control structures, the core's three areas after them (up to the send descriptors), the
    descriptors and buffers. The window table and the frequency table are both cores' and left out."""
    d = defines(text)
    core = [int(x, 16) for x in re.search(r'R32\(BLE \+ 0xB0\) = (0x\w+); R32\(BLE \+ 0xB4\) = (0x\w+); R32\(BLE \+ 0x120\) = (0x\w+);', text).groups()]
    p = [('CS%d' % n, value(d['CS'], n), 90) for n in range(2)]
    p += [('CORE', core[0], value(d['TXD'], 0) - core[0])]
    p += [('TXD%d' % n, value(d['TXD'], n), 8) for n in range(9)] + [('RXD%d' % n, value(d['RXD'], n), 12) for n in range(value(d['RXN']))]
    p += [('TXBUF%d' % n, value(d['TXBUF'], n), 38) for n in range(4)] + [('TXDBUF%d' % n, value(d['TXDBUF'], n), 0x104) for n in range(3)]
    p += [('RXBUF%d' % n, value(d['RXBUF'], n), 0x104) for n in range(value(d['RXN']))]
    return p, d


def meets(a, b): return a[1] < b[1] + b[2] and b[1] < a[1] + a[2]


def pinned_ble():
    return (MEDIA / 'platform/nds32/bt/ble.c').read_text(encoding='utf-8').replace('\r\n', '\n')


class MemoryMap(unittest.TestCase):
    def test_classic_places_are_apart(self):
        p = classic_places()
        for i, a in enumerate(p):
            self.assertLessEqual(a[1] + a[2], 0x8000, a)
            self.assertGreaterEqual(a[1], 0x90, a)                                  # past the window and frequency tables
            for b in p[i + 1:]: self.assertFalse(meets(a, b), (a, b))

    @unittest.skipUnless(MEDIA.exists(), 'pinned OpenGP5Media checkout not here (tools/fetch_platform.py --component media)')
    def test_ble_beside_the_link_meets_none_of_its_places(self):
        text = mc.beside(mc.own(mc.adapt('bt/ble.c', pinned_ble())))
        ble, d = ble_places(text)
        classic = classic_places()
        for i, a in enumerate(ble):
            self.assertLessEqual(a[1] + a[2], value(d['EM_SIZE']), a)                 # em_clear (at power-up) clears all of it
            self.assertLess(a[1] + a[2], 0x8000, a)                                  # 15-bit pointers in the descriptors
            self.assertGreaterEqual(a[1], 0x90, a)
            for b in ble[i + 1:]: self.assertFalse(meets(a, b), (a, b))
            for b in classic: self.assertFalse(meets(a, b), (a, b))
        self.assertEqual((value(d['EM_EXTAB']), value(d['EM_FREQ'])), (0, 0x40))   # where frost_btc.c finds them too
        below = [a for a in ble if not a[0].startswith('RXBUF')]
        self.assertTrue(all(a[1] + a[2] <= 0x1000 for a in below))                 # structures and send buffers below 4 KB, as before
        self.assertIn('EM16(CS_CONN + C_MINEVT) = 0; EM16(CS_CONN + C_MAXEVT) = FROST_BLE_EVENT_SLOTS;', text)

    @unittest.skipUnless(MEDIA.exists(), 'pinned OpenGP5Media checkout not here')
    def test_without_beside_they_meet(self):
        """Why BLE goes off for good once the link starts in a plain --bt-own image."""
        ble, _ = ble_places(mc.own(mc.adapt('bt/ble.c', pinned_ble())))
        hits = {(a[0], b[0]) for a in ble for b in classic_places() if meets(a, b)}
        self.assertTrue({('CS0', 'LINK'), ('CS1', 'LINK'), ('RXD0', 'RXCTL3')} <= hits, hits)

    @unittest.skipUnless(MEDIA.exists(), 'pinned OpenGP5Media checkout not here')
    def test_ble_takes_only_its_bit_of_line_18(self):
        text = mc.beside(mc.own(mc.adapt('bt/ble.c', pinned_ble())))
        irq = text[text.index('void gp5_bt_irq(void)'):text.index('/* ----', text.index('void gp5_bt_irq(void)'))]
        self.assertIn('R32(BT + 0x10) & FROST_BT_SHARE_BLE_TIMER', irq)
        self.assertNotIn('R32(BT + 0x0C) = 0x200;', text)
        self.assertEqual(text.count('void gp5_bt_irq(void) '), 1)                   # tools/build_native_nam.py looks for it
        self.assertIn('R32(BT + 0x0C) |= 0x200u;', text)
        for hook in ('do bt_irq_once(); while (', 'frost_bt_share_skip(', 'frost_ble_heard = 1;', 'frost_bt_share_claim(slot,', 'frost_bt_share_arm(ev.slot,', 'frost_bt_share_release();',
                     'frost_bt_share_heard(cn.since_rx == 0u);', 'EM16(CS_CONN + C_MAXEVT) = (uint16_t)frost_bt_share_event_slots(frost_ble_music());'): self.assertEqual(text.count(hook), 1, hook)
        inc = (C / 'media_bluetooth.inc').read_text(encoding='utf-8')
        self.assertIn('#define FROST_BT_LINE_OFF() (R32(BT+0x0C)&=~FROST_BT_SHARE_BLE_TIMER)', inc)

    def test_ble_off_and_on_leave_the_link_s_interrupts(self):
        lib = ct.CDLL(str(build(ROOT / ('build/media_bluetooth_beside' + ('.dll' if os.name == 'nt' else '.so')), ROOT / 'tests/media_bluetooth_beside_host.c')))
        link = 1 << 11 | 3 << 14 | 1 << 17                                          # frost_btc.c's: error, window ended, skipped
        for state in (1, 2):
            lib.init(1, state, 1); lib.set_reg(32 + 0x0C, 0x200 | link); lib.set_reg(32 + 0x18, 0)
            lib.enable(0)
            self.assertEqual((lib.reg_at(32 + 0x0C), lib.reg_at(32 + 0x18)), (link, 0x200))   # BT is at 32 in media_bluetooth_host.c
            lib.enable(1)
            self.assertEqual(lib.reg_at(32 + 0x0C) & link, link)

    def test_option_off_adds_no_code(self):
        cc = compiler()
        with tempfile.TemporaryDirectory() as d:
            obj = Path(d) / 'share.o'
            subprocess.run([cc, '-std=c99', '-O2', '-Wall', '-Wextra', '-Werror', '-Wpedantic', '-c', str(C / 'frost_bt_share.c'), '-o', str(obj)], check=True, capture_output=True)
            nm = subprocess.run(['nm', str(obj)], capture_output=True, text=True)
            if nm.returncode == 0: self.assertEqual(nm.stdout.strip(), '')


class SharedRadio(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        c = cls.c = ct.CDLL(str(build(ROOT / ('build/frost_bt_share' + ('.dll' if os.name == 'nt' else '.so')), ROOT / 'tests/frost_bt_share_host.c',
            flags=('-DFROST_LMP_HOST', '-DFROST_BLE_BESIDE', '-DFROST_BTC_HOST=1',
                   *(str(C / n) for n in ('frost_bt_share.c', 'frost_lmp.c', 'frost_ssp.c', 'frost_l2cap.c', 'frost_sdp.c', 'frost_avdtp.c', 'frost_a2dp.c'))))))
        c.share_start.argtypes = [ct.c_uint32, ct.c_uint32, ct.c_double, ct.c_int, ct.c_int, ct.c_int, ct.c_int, ct.c_int, ct.c_double]
        c.share_run.argtypes = [ct.c_double, ct.c_double]

    def ble(self):
        o = (ct.c_uint32 * 16)(); n = self.c.share_report(o); return dict(zip(BLE, o[:n]))

    def link(self):
        w = []
        for page in (0, 1, 2):
            p = (ct.c_uint8 * 72)(); self.c.sim_report(p, page); w += struct.unpack('<16I', bytes(p)[8:])
        r = dict(zip(NAMES, w)); r['state'] = bytes(p)[4]; return r

    def run_case(self, every, adv=0, on_air=2, slots=1, big=0, ms=10000.0, hook=1, faults=0, theirs=777778, phase=300.0):
        c = self.c
        c.share_start(1000, theirs, phase, slots, every, adv, on_air, hook, 60.0)
        if big: c.sim_big()
        c.share_run(60, 200.0); c.sim_set(1, 0, 0, 0, 0, 0, 0)
        for _ in range(faults): c.share_run(ms / (faults + 1), 200.0); c.share_fault()
        c.share_run(ms / (faults + 1), 200.0)
        return self.link(), self.ble(), c.sim_heard()

    def test_linked_beside_a_ble_connection(self):
        heard = {}
        for every in (0, 12, 24, 48, 72):                       # slots: 7.5, 15, 30 and 45 ms (0: no BLE)
            for theirs, phase in ((777778, 300.0), (12345, 17.0)):
                r, b, h = self.run_case(every, theirs=theirs, phase=phase)
                with self.subTest(every=every, theirs=theirs):
                    self.assertEqual((r['state'], r['links'], r['lost'], r['errors'], r['resets']), (LINK, 1, 0, 0, 0), r)
                    self.assertEqual((b['collide_ble'], b['collide_classic'], b['stalls']), (0, 0, 0), b)
                    self.assertGreaterEqual(b['run'], b['plans'] - 12, b)      # only the link's first turns (32 slots, once) skip one
                    self.assertLessEqual(b['gap_most'], 12, b)                 # events in a row without one: far from a 5 s time-out
                heard[every] = h
        for every, least in ((12, .45), (24, .7), (48, .84), (72, .89)): self.assertGreater(heard[every], least * heard[0], heard)

    def test_waiting_to_be_called_beside_ble_advertising_then_a_call(self):
        r, b, _ = self.run_case(160, adv=1, on_air=6)
        self.assertEqual((r['state'], r['links'], r['errors'], r['resets']), (LINK, 1, 0, 0), r)
        self.assertEqual((b['collide_ble'], b['collide_classic'], b['stalls'], b['refused']), (0, 0, 0, 0), b)
        self.assertGreaterEqual(b['moved'], 1, b); self.assertGreaterEqual(b['run'], b['plans'] - 2, b)
        c = self.c; c.share_start(1000, 777778, 300.0, 1, 160, 1, 6, 1, 60.0); c.share_run(5000, 200.0)   # nobody calls: 5 s
        r, b = self.link(), self.ble()
        self.assertEqual((r['state'], r['errors'], r['resets'], b['collide_ble'], b['collide_classic']), (SCAN, 0, 0, 0, 0), (r, b))
        self.assertGreaterEqual(b['run'], b['plans'] - 1, b); self.assertGreater(r['windows'], 200, r)

    def test_long_packets(self):
        """DH5 after DH5: a turn reaches over six slots when the link takes five-slot packets (frost_btc_slots)."""
        r, b, _ = self.run_case(48, slots=5, big=1)
        self.assertEqual((r['state'], r['lost'], r['errors'], b['collide_ble'], b['collide_classic']), (LINK, 0, 0, 0, 0), (r, b))
        self.assertGreaterEqual(b['run'], b['plans'] - 12, b)

    def test_long_packets_beside_advertising(self):
        """An advertising event's 8 slots and a turn of 6 leave none of the next 14 for the link: it must find its turns again after."""
        for phase in (17.0, 300.0, 580.0):
            for on_air in (2, 6):
                r, b, _ = self.run_case(160, adv=1, on_air=on_air, slots=5, big=1, phase=phase)
                self.assertEqual((r['state'], r['links'], r['lost'], r['errors'], r['resets']), (LINK, 1, 0, 0, 0), (phase, r, b))
                self.assertEqual((b['collide_ble'], b['collide_classic'], b['stalls']), (0, 0, 0), b)

    def test_ble_taking_every_turn_for_a_while_is_no_stuck_core(self):
        c = self.c
        for slots in (1, 5):
            r, b, _ = self.run_case(0, slots=slots, big=slots == 5, ms=1000.0); self.assertEqual(r['state'], LINK, r)
            before = [c.share_quiet(k) for k in (0, 1)]
            c.share_hog(300); c.share_run(1000, 200.0); r = self.link()
            self.assertEqual((r['state'], r['links'], r['lost'], r['errors'], r['resets']), (LINK, 1, 0, 0, 0), (slots, r))
            self.assertGreater(c.share_quiet(0), before[0]); self.assertEqual(c.share_quiet(1), before[1])
            c.share_hog(2500); r = self.link(); self.assertEqual((r['lost'], r['resets']), (1, 0), r)       # over 2 s without a packet: the call is over

    def test_a_window_that_ends_while_the_ble_timer_is_answered(self):
        """Line 18 is both cores' and calls when it rises: up for BLE's timer and then for a window's end, it never fell, and no later end
        called again (seen on the pedal: turns done, none heard of, the link reset). The main loop finds it."""
        c = self.c; self.addCleanup(c.share_race, 0)
        r, b, clean = self.run_case(24); before = [c.share_quiet(k) for k in (0, 1, 2)]
        c.share_race(1); r, b, heard = self.run_case(24)
        self.assertEqual((r['state'], r['links'], r['lost'], r['errors'], r['resets']), (LINK, 1, 0, 0, 0), r)
        self.assertGreater(c.share_quiet(2), before[2]); self.assertEqual(c.share_quiet(1), before[1])
        self.assertGreater(heard, .85 * clean, (heard, clean))

    def test_turns_right_before_a_ble_event(self):
        """With a shorter reach the link listens more, and long packets cost BLE some events; neither side is lost."""
        c = self.c; self.addCleanup(c.share_reach, 0x100); heard = {}
        self.assertEqual((c.share_reach(0x107), c.share_reach(2)), (-1, -1))
        for reach in (0, 2):
            c.share_reach(0x100 | reach)
            r, b, heard[reach] = self.run_case(24, slots=5, big=1)
            self.assertEqual((r['state'], r['links'], r['lost'], r['errors'], r['resets'], b['stalls']), (LINK, 1, 0, 0, 0, 0), (r, b))
        self.assertGreater(heard[2], heard[0])

    def test_a_core_that_ends_no_window_is_found_out_beside_ble(self):
        c = self.c
        for every in (0, 24):
            r, b, _ = self.run_case(every, ms=1000.0); self.assertEqual(r['state'], LINK, r)
            c.sim_set(0, 0, 1, 0, 0, 0, 0); c.share_run(300, 200.0); r = self.link()
            self.assertGreater(r['resets'], 0, r); self.assertEqual(r['why'], 0xFFFFFFFF); c.sim_set(0, 0, 0, 0, 0, 0, 0)

    def test_resets_of_the_classic_core(self):
        r, b, _ = self.run_case(48, faults=3)
        self.assertEqual((r['errors'], r['resets'], b['offs']), (3, 3, 3), (r, b))         # BLE off and on again each time
        self.assertGreaterEqual(b['run'], b['plans'] - 15, b)
        self.assertEqual((b['collide_ble'], b['collide_classic'], b['stalls']), (0, 0, 0), b)
        r, b, _ = self.run_case(48, faults=3, hook=0)             # without arming BLE's alarm again it stops each time
        self.assertGreaterEqual(b['stalls'], 2, b)

    def test_the_first_start_keeps_ble_s_connection_and_a_restart_starts_it_afresh(self):
        c = self.c
        for k in range(12):                                       # at any moment of BLE's event
            c.share_start(1000, 777778, 300.0, 1, 24, 0, 2, 1, 60.0); c.share_run(200 + .8 * k, 200.0); before = self.ble()
            self.assertEqual(before['offs'], 0); c.share_first_start(); c.share_run(500, 200.0); b = self.ble()
            self.assertEqual((b['offs'], b['stalls']), (0, 0), b); self.assertGreaterEqual(b['run'] - before['run'], 30, b)
            c.share_restart(); c.share_run(500, 200.0); d = self.ble()
            self.assertEqual((d['offs'], d['stalls']), (1, 0), d); self.assertGreaterEqual(d['run'] - b['run'], 28, d)

    def test_waiting_to_be_called_leaves_a_ble_connection_most_events(self):
        c = self.c
        for every in (12, 24, 48):
            for k in range(12):                                   # whenever it starts: 480 slots are whole intervals of BLE's
                c.share_start(1000, 777778, 300.0, 1, every, 0, 2, 1, 60.0); c.share_run(100 + 1.3 * k, 200.0); c.share_first_start(); c.share_run(3000, 200.0)
                r = self.link(); self.assertGreater(r['windows'], 7, (every, k, r))
            c.share_start(1000, 777778, 300.0, 1, every, 0, 2, 1, 60.0); c.share_run(5000, 200.0); r, b = self.link(), self.ble()
            self.assertEqual((r['state'], r['errors'], b['collide_ble'], b['collide_classic'], b['stalls']), (SCAN, 0, 0, 0, 0), (r, b))
            self.assertGreater(r['windows'], 12, r); self.assertGreater(b['run'], .85 * 8000 / every, b)
            c.sim_set(1, 0, 0, 0, 0, 0, 0); c.share_run(2000, 200.0); r = self.link(); self.assertEqual((r['state'], r['links']), (LINK, 1), r)   # and it is called

    def test_a_lost_link_is_called_again_beside_a_ble_connection(self):
        """The central goes quiet (out of range, its Bluetooth off), the pedal gives the call up after 2 s and waits to be called
        again, BLE's connection running all along; the central comes back and calls. The keys stay in RAM across it
        (frost_btc_link.c), so the LMP's authentication with the stored key (tests/frost_lmp_host.c reconnect) follows."""
        c = self.c
        for every in (0, 24, 72):
            for theirs, phase in ((777778, 300.0), (12345, 17.0)):
                r, b, _ = self.run_case(every, ms=1000.0, theirs=theirs, phase=phase); self.assertEqual(r['state'], LINK, r)
                c.sim_set(0, 1, 0, 0, 0, 0, 0); c.share_run(2600, 200.0); r, b = self.link(), self.ble()
                self.assertEqual((r['state'], r['lost'], r['errors'], r['resets']), (SCAN, 1, 0, 0), (every, r))
                c.share_run(3000, 200.0); r, b = self.link(), self.ble()                # waiting: BLE keeps its events
                self.assertEqual((b['collide_ble'], b['collide_classic'], b['stalls']), (0, 0, 0), (every, b))
                if every: self.assertGreater(b['run'], b['plans'] - 20, b)
                c.sim_set(1, 0, 0, 0, 0, 0, 0); c.share_run(3000, 200.0); r, b = self.link(), self.ble()
                self.assertEqual((r['state'], r['links'], r['errors'], r['resets']), (LINK, 2, 0, 0), (every, theirs, r))
                self.assertEqual((b['collide_ble'], b['collide_classic'], b['stalls']), (0, 0, 0), (every, b))

    def test_ble_leaves_events_out_only_while_music_plays(self):
        c = self.c
        for _ in range(50): c.share_skip(0, 0)
        self.assertEqual([c.share_skip(0, 0), c.share_skip(1, 0), c.share_skip(1, 1), c.share_skip(0, 1)], [0, 3, 1, 0])
        self.assertEqual([c.share_skip(1, 0) for _ in range(41)], [1] * 39 + [3] * 2)          # traffic counts for 40 events
        self.assertEqual((c.share_tune(0), c.share_tune(5), c.share_tune(0x10000 | 2 << 8 | 5), c.share_tune(0)), (0x103, -1, 0x103, 0x205))
        self.assertEqual(c.share_skip(1, 0), 5); c.share_tune(0x10103)

    def test_the_request_for_a_longer_interval(self):
        lib = ct.CDLL(str(build(ROOT / ('build/media_bluetooth_beside_ask' + ('.dll' if os.name == 'nt' else '.so')), ROOT / 'tests/media_bluetooth_beside_host.c')))
        lib.conn(0, 0, 0); lib.ask_for(0, 0); lib.ask(0); lib.l2cap_reset(); lib.conn(2, 1, 72)
        lib.ask_for(45, 1); lib.ask(5000); sent = [lib.l2cap(i) for i in range(1, 15)]
        self.assertEqual((lib.l2cap(0), lib.awake()), (1, 1)); self.assertIn([24, 0, 36, 0, 0, 0, 0xF4, 1], [sent[i:i + 8] for i in range(7)], sent)      # 30 to 45 ms
        lib.ask(7000); lib.ask(20000); self.assertEqual((lib.l2cap(0), lib.awake()), (1, 0))                                       # and no short one while music plays
        lib.ask_for(15, 0); lib.ask(30000); sent = [lib.l2cap(i) for i in range(1, 15)]
        self.assertIn([12, 0, 12, 0, 0, 0, 0xF4, 1], [sent[i:i + 8] for i in range(7)], sent)

    def test_a_longer_interval_is_asked_for_only_while_music_plays(self):
        c = self.c
        def follow(start, end, music, interval):                # one call every 100 ms: when it asked, and for what
            return [(t, m) for t in range(start, end, 100) for m in [c.share_ask(1, music, interval, t)] if m]
        c.share_ask(0, 0, 0, 0); self.assertEqual(follow(1000, 20000, 0, 24), [])                   # no music: the pedal's first request is ble.c's
        self.assertEqual(follow(20000, 60000, 1, 24), [(21000, 45), (29000, 45)])                   # twice, no more
        self.assertEqual(follow(60000, 80000, 1, 72), [])                                          # it moved: 45 ms
        self.assertEqual(follow(80000, 82000, 0, 72), []); self.assertEqual(follow(82000, 90000, 1, 72), [])      # a pause between songs
        self.assertEqual(follow(90000, 97000, 0, 72), [(93000, 15)]); self.assertEqual(follow(97000, 120000, 0, 24), [])
        c.share_ask(0, 0, 0, 0); self.assertEqual(follow(200000, 210000, 1, 24), [(204000, 45)])    # a connection made with music playing
        c.share_ask(0, 0, 0, 0); self.assertEqual(follow(300000, 320000, 1, 72) + follow(320000, 340000, 0, 72), [])     # a phone's own 45 ms

    def test_an_event_longer_than_its_claim_collides(self):
        """Why a connection event is cut at FROST_BLE_EVENT_SLOTS (C_MAXEVT): longer, it runs into the link's next turn."""
        _, b, _ = self.run_case(48, on_air=8)
        self.assertGreater(b['collide_classic'], 100, b)

    def test_line_18_bits(self):
        c = self.c; c.share_start(1000, 777778, 300.0, 1, 0, 0, 2, 1, 60.0)
        self.assertEqual(c.share_bits(0), 0x200 | 1 << 11 | 3 << 14 | 1 << 17)     # the link's start keeps BLE's enable
        self.assertEqual(c.share_bits(1), 0x200)                                    # its stop too
        self.assertTrue(c.share_bits(2) & 0x200)                                    # its interrupt leaves BLE's bit pending
        c.share_start(1000, 777778, 300.0, 1, 0, 0, 2, 1, 60.0)
        self.assertEqual(c.share_bits(3), 2)                                        # its stop leaves BLE's entry

    def test_the_link_writes_none_of_ble_s_memory(self):
        ble, _ = ble_places(mc.beside(mc.own(mc.adapt('bt/ble.c', pinned_ble())))) if MEDIA.exists() else (None, None)
        if ble is None:
            P = mc.BLE_BESIDE_PLACES
            ble = [('CS', P['CS'], 180), ('CORE', mc.BLE_BESIDE_CORE[0], P['TXD'] - mc.BLE_BESIDE_CORE[0]), ('TXD', P['TXD'], 72), ('RXD', P['RXD'], 96),
                   ('TXBUF', P['TXBUF'], 152), ('TXDBUF', P['TXDBUF'], 3 * 0x104), ('RXBUF', P['RXBUF'], 8 * 0x104)]
        c = self.c; c.share_start(1000, 777778, 300.0, 1, 0, 0, 2, 1, 60.0)
        for _, at, n in ble: c.share_fill(at, n, 0xA55A)
        c.share_run(60, 200.0); c.sim_set(1, 0, 0, 0, 0, 0, 0); c.share_run(900, 200.0)
        for k in range(3): c.sim_piece(2 if k == 0 else 1, bytes(range(10 * k, 10 * k + 17)), 17)
        c.sim_cipher(bytes(range(16))); c.share_run(900, 200.0)
        c.share_fault(); c.share_run(300, 200.0); c.sim_stop(); c.share_run(10, 200.0)
        self.assertEqual(self.link()['links'], 1)
        for name, at, n in ble: self.assertEqual(c.share_changed(at, n, 0xA55A), 0, name)


if __name__ == '__main__':
    unittest.main()
