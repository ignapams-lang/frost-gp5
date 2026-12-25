"""The simulated air between the pedal and a central playing music beside a BLE connection (tests/frost_bt_air_host.c,
tools/bt_air.py), with the real window table (firmware/controller/frost_bt_share.c): what the defaults give the music and
BLE, and why they are what they are (2026-12-25)."""
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import bt_air as air

MS = 20000.0


class Air(unittest.TestCase):
    def test_without_ble_the_music_gets_across(self):
        for slots in (3, 5):
            for err in (0.11, 0.15):
                r = air.run(MS, slots=slots, err=err, every=0)
                self.assertEqual(r['lost'], 0.0, (slots, err))

    def test_a_short_event_while_music_plays_loses_less(self):
        """frost_bt_share_event[1]: a connection event claims its window and one slot while music plays. With four, the
        central's first turn after its own short event lands in the claim and is lost, at every event."""
        for central in (dict(), dict(c_before=0, c_hold=1), dict(c_before=2, c_hold=4), dict(midi_every=2), dict(blind=1)):
            for slots, err, every in ((3, 0.15, 48), (3, 0.25, 72), (5, 0.25, 24), (5, 0.25, 48)):
                four = air.run(MS, slots=slots, err=err, every=every, ev_slots=4, **central)
                one = air.run(MS, slots=slots, err=err, every=every, ev_slots=1, **central)
                self.assertLessEqual(one['lost'], four['lost'], (central, slots, err, every))
                self.assertEqual(one['ble_kept'], four['ble_kept'], (central, slots, err, every))
        r = air.run(MS, slots=3, err=0.15, every=48, ev_slots=4); self.assertGreater(r['lost'], .03)
        r = air.run(MS, slots=3, err=0.15, every=48, ev_slots=1); self.assertEqual(r['lost'], 0.0)

    def test_five_slot_packets_leave_room(self):
        for every in (24, 48):
            three = air.run(MS, slots=3, err=0.15, every=every, ev_slots=1)
            five = air.run(MS, slots=5, err=0.15, every=every, ev_slots=1)
            self.assertLess(five['lost'], three['lost'] + 1e-9, every); self.assertEqual(five['lost'], 0.0)

    def test_afh_takes_the_wifi_out(self):
        """Wi-Fi over 22 channels breaking 70 % of what hops there: about a fifth of the packets broken, as on the pedal;
        with the map the central sends (LMP_set_AFH, applied by frost_btc_channels) none."""
        no = air.run(MS, slots=3, err=0.03, every=72, ev_slots=1, wifi=0.7, afh=0)
        yes = air.run(MS, slots=3, err=0.03, every=72, ev_slots=1, wifi=0.7, afh=1)
        self.assertGreater(no['broken_c'] / (no['heard'] + no['broken_c']), .15)
        self.assertGreater(no['lost'], .05); self.assertEqual(yes['lost'], 0.0)

    def test_a_longer_interval_beats_leaving_events_out(self):
        """The central sends at every connection event whether the pedal listens or not: 45 ms (frost_bt_share_ask) gives
        the music more than 15 ms with events left out (frost_bt_share_rest, or a slave latency), and BLE all its events."""
        for slots, err in ((3, 0.25), (5, 0.25)):
            short = air.run(MS, slots=slots, err=err, every=24, ev_slots=1, rest=(5, 5))
            long = air.run(MS, slots=slots, err=err, every=72, ev_slots=1, rest=(0, 0))
            self.assertLess(long['lost'], short['lost']); self.assertEqual(long['ble_kept'], 1.0)

    def test_the_reach_by_itself_never_starves_ble(self):
        """frost_bt_share_reach 1: music from a phone runs long packets into BLE's events; after three unheard ones the link
        keeps the full reach again, and BLE keeps most of its events."""
        fixed = air.run(MS, slots=5, err=0.15, every=72, ev_slots=1, reach=2, blind=1)
        auto = air.run(MS, slots=5, err=0.15, every=72, ev_slots=1, reach=1, blind=1)
        full = air.run(MS, slots=5, err=0.15, every=72, ev_slots=1, reach=0, blind=1)
        self.assertLess(fixed['ble_kept'], .7); self.assertGreater(auto['ble_kept'], .85); self.assertGreater(auto['far'], 0)
        self.assertEqual((full['ble_kept'], full['ble_collide']), (1.0, 0))
        same = air.run(MS, slots=5, err=0.15, every=12, ev_slots=1, reach=1, c_before=0, c_hold=1)
        self.assertEqual(same['ble_collide'], 0)                       # the central that is BLE's too never runs into it

    def test_a_longer_wait_bridges_bursts(self):
        """frost_bts_aim_cs: 160 ms instead of 80 halves the pauses when broken packets come in runs; with too little air
        no wait helps."""
        r = air.run(60000.0, slots=5, err=0.25, every=48, ev_slots=1, burst=4)
        p80 = air.playback(r['packets'], 80, air.packet_ms())[0]; p160 = air.playback(r['packets'], 160, air.packet_ms())[0]
        self.assertGreater(p80, 2); self.assertLessEqual(p160, p80 / 2)
        r = air.run(60000.0, slots=3, err=0.25, every=0)
        ms80 = air.playback(r['packets'], 80, air.packet_ms())[1]; ms300 = air.playback(r['packets'], 300, air.packet_ms())[1]
        self.assertGreater(ms300, .8 * ms80)


if __name__ == '__main__':
    unittest.main()
