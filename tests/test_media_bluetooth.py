"""Bounded BLE stop/resume, queue reset and interrupt-state preservation."""
import ctypes as ct
import os
from pathlib import Path
import sys
import unittest
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from host import build
class BluetoothDriverTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib=ct.CDLL(str(build(ROOT/('build/media_bluetooth.dll' if os.name=='nt' else 'build/media_bluetooth.so'),ROOT/'tests/media_bluetooth_host.c')))
    def values(self):return [self.lib.get(i) for i in range(14)]
    def test_disable_connected_clears_queues_and_events(self):
        c=self.lib;c.init(1,2,1);c.enable(0);v=self.values()
        self.assertEqual(v,[0,1,0x16,1,0,0,0,1,0,0,0,0,0,0])
        c.enable(0);self.assertEqual(self.values(),v)
    def test_resume_advertising_and_preserve_masked_interrupts(self):
        c=self.lib;c.init(1,1,0);c.enable(0);c.enable(1)
        self.assertEqual(self.values(),[1,0,0,0,1,1,1,2,0,1,0,256,0x33A,0])
        before=self.values();c.enable(1);self.assertEqual(self.values(),before)
    def test_uninitialized_or_failed_radio_does_not_touch_registers(self):
        c=self.lib;c.init(0,0,1);before=self.values();c.enable(1);c.enable(0)
        self.assertEqual(self.values(),before)
class ConnectionIntervalTests(unittest.TestCase):
    """frost_ble_ask_interval: one Connection Parameter Update Request per connection, 1.5 s after it starts."""
    @classmethod
    def setUpClass(cls):
        cls.lib=BluetoothDriverTests.lib if hasattr(BluetoothDriverTests,'lib') else ct.CDLL(str(build(ROOT/('build/media_bluetooth.dll' if os.name=='nt' else 'build/media_bluetooth.so'),ROOT/'tests/media_bluetooth_host.c')))
    def setUp(self):
        c=self.lib;c.coexist(0);c.conn(0,0,0);c.ask(0);c.l2cap_reset()   # OFF: forget the last connection
    def sent(self):return self.lib.l2cap(0)
    def test_asks_once_after_the_wait_on_a_slow_connection(self):
        c=self.lib;c.conn(2,1,72)                     # connected, 45 ms = 72 slots of 625 us (Android's own pick)
        c.ask(1000);c.ask(2499);self.assertEqual(self.sent(),0)   # the 1.5 s wait runs from the first call
        c.ask(2500);self.assertEqual(self.sent(),1)
        self.assertEqual((c.l2cap(1),c.l2cap(2)),(5,12))           # LE signaling channel, 12 bytes
        self.assertEqual([c.l2cap(3+i) for i in range(12)],[0x12,0x01,8,0,6,0,12,0,0,0,0xF4,0x01])
        c.ask(9000);self.assertEqual(self.sent(),1)                # once per connection
    def test_a_new_connection_asks_again(self):
        c=self.lib;c.conn(2,1,72);c.ask(0);c.ask(1500);self.assertEqual(self.sent(),1)
        c.conn(2,2,72);c.ask(2000);self.assertEqual(self.sent(),1);c.ask(3500);self.assertEqual(self.sent(),2)
    def test_a_fast_connection_is_left_alone(self):
        c=self.lib;c.conn(2,1,24);c.ask(0);c.ask(5000)             # 24 slots = 15 ms: already fast enough
        self.assertEqual(self.sent(),0)
    def test_a_rejection_asks_once_more_for_15_ms(self):
        c=self.lib;c.conn(2,1,48);c.ask(0);c.ask(1500);self.assertEqual(self.sent(),1)   # an iPhone: 30 ms
        c.ask(1600);self.assertEqual(self.sent(),1)                # no answer yet: wait
        c.answer(0x81);c.ask(1700);self.assertEqual(self.sent(),2) # rejected: 15..15 ms, Apple's minimum
        self.assertEqual([c.l2cap(3+i) for i in range(12)],[0x12,0x02,8,0,12,0,12,0,0,0,0xF4,0x01])
        self.assertEqual(c.retried(),1)
        c.answer(0x81);c.ask(1800);self.assertEqual(self.sent(),2) # rejected again: give up on this connection
    def test_an_accepted_request_is_not_repeated(self):
        c=self.lib;c.conn(2,1,72);c.ask(0);c.ask(1500);c.answer(0x80);c.ask(1600)
        self.assertEqual(self.sent(),1);self.assertEqual(c.retried(),0)
    def test_a_new_connection_clears_the_retry(self):
        c=self.lib;c.conn(2,1,48);c.ask(0);c.ask(1500);c.answer(0x81);c.ask(1600);self.assertEqual(self.sent(),2)
        c.conn(2,2,48);c.ask(2000);self.assertEqual(c.retried(),0)
        c.ask(3500);self.assertEqual(self.sent(),3)
        self.assertEqual(c.l2cap(4),0x01)                          # the first request again, 7.5..15 ms
    def test_not_connected_sends_nothing(self):
        c=self.lib;c.conn(1,1,72);c.ask(0);c.ask(5000);self.assertEqual(self.sent(),0)
class ClassicAudioTests(unittest.TestCase):
    """gp5_bt_coexist: beside classic Bluetooth audio the link asks for 30..45 ms and advertising slows to 417.5 ms."""
    @classmethod
    def setUpClass(cls):
        cls.lib=ct.CDLL(str(build(ROOT/('build/media_bluetooth.dll' if os.name=='nt' else 'build/media_bluetooth.so'),ROOT/'tests/media_bluetooth_host.c')))
    def setUp(self):
        c=self.lib;c.coexist(0);c.conn(0,0,0);c.ask(0);c.l2cap_reset()
    def sent(self):return self.lib.l2cap(0)
    def request(self):return [self.lib.l2cap(3+i) for i in range(12)]
    def test_advertising_gap_follows_the_mode(self):
        c=self.lib;c.ready(1);self.assertEqual((c.coex(0),c.coex(1)),(0,160))
        c.coexist(1);self.assertEqual((c.coex(0),c.coex(1)),(1,668))
        c.coexist(1);self.assertEqual(c.coex(1),668)
        c.coexist(0);self.assertEqual((c.coex(0),c.coex(1)),(0,160))
        self.assertEqual((c.coex(2),c.coex(3)),(2,2))              # the default build keeps both lines at level 2
    def test_a_connection_made_during_classic_audio_asks_for_30_to_45_ms(self):
        c=self.lib;c.coexist(1);c.conn(2,1,12)                    # 7.5 ms: the central's own pick
        c.ask(0);c.ask(1499);self.assertEqual(self.sent(),0)
        c.ask(1500);self.assertEqual(self.sent(),1)
        self.assertEqual(self.request(),[0x12,0x03,8,0,24,0,36,0,0,0,0xF4,0x01])
        c.answer(0x81);c.ask(1600);self.assertEqual(self.sent(),1) # rejected: no 15 ms retry beside classic audio
        c.ask(9000);self.assertEqual(self.sent(),1)
    def test_already_slow_enough_is_left_alone(self):
        c=self.lib;c.coexist(1);c.conn(2,1,72);c.ask(0);c.ask(5000)   # 45 ms (Android's own pick)
        self.assertEqual(self.sent(),0)
    def test_classic_audio_starting_on_a_fast_link_asks_at_once(self):
        c=self.lib;c.conn(2,1,72);c.ask(0);c.ask(1500);self.assertEqual(self.sent(),1)   # 7.5..15 ms asked
        c.answer(0x80);c.conn(2,1,12);c.ask(1600)                  # the central moved to 7.5 ms
        c.coexist(1);c.ask(1601);self.assertEqual(self.sent(),2)   # no new 1.5 s wait
        self.assertEqual(self.request()[1],0x03)
        c.ask(9000);self.assertEqual(self.sent(),2)
    def test_classic_audio_stopping_asks_for_the_short_interval_again(self):
        c=self.lib;c.coexist(1);c.conn(2,1,12);c.ask(0);c.ask(1500);c.answer(0x80);c.conn(2,1,48)
        self.assertEqual(self.sent(),1)
        c.coexist(0);c.ask(1700);self.assertEqual(self.sent(),2)
        self.assertEqual(self.request(),[0x12,0x01,8,0,6,0,12,0,0,0,0xF4,0x01])
        c.answer(0x81);c.ask(1800);self.assertEqual(self.sent(),3) # an iPhone: the 15 ms retry still works
        self.assertEqual(self.request()[1],0x02)
    def test_a_mode_change_while_advertising_waits_for_the_next_connection(self):
        c=self.lib;c.conn(1,1,0);c.coexist(1);c.ask(0);self.assertEqual(self.sent(),0)
        c.conn(2,2,12);c.ask(10);c.ask(1509);self.assertEqual(self.sent(),0)   # the usual 1.5 s wait
        c.ask(1510);self.assertEqual(self.request()[1],0x03)
class ClassicAudioLevelTests(unittest.TestCase):
    """A build that runs the radio interrupt at the audio link's level beside classic audio, its classic stack owning line 18."""
    @classmethod
    def setUpClass(cls):
        cls.lib=ct.CDLL(str(build(ROOT/('build/media_bluetooth_level.dll' if os.name=='nt' else 'build/media_bluetooth_level.so'),
            ROOT/'tests/media_bluetooth_host.c',flags=('-DFROST_BLE_COEX_LEVEL=3u','-DFROST_BT_LINES=(1u<<19)'))))
    def test_only_the_ble_line_moves_and_comes_back(self):
        c=self.lib;c.ready(1);c.coexist(0)
        c.coexist(1);self.assertEqual((c.coex(2),c.coex(3)),(2,3))
        c.coexist(0);self.assertEqual((c.coex(2),c.coex(3)),(2,2))
    def test_not_before_the_radio_is_ready(self):
        c=self.lib;c.ready(0);c.coexist(0);c.coexist(1);self.assertEqual(c.coex(3),2);c.coexist(0)
class NewConnectionTests(unittest.TestCase):
    """frost_ble_conn_fresh: what the last connection left half done is not carried into the next one."""
    @classmethod
    def setUpClass(cls):
        cls.lib=BluetoothDriverTests.lib if hasattr(BluetoothDriverTests,'lib') else ct.CDLL(str(build(ROOT/('build/media_bluetooth.dll' if os.name=='nt' else 'build/media_bluetooth.so'),ROOT/'tests/media_bluetooth_host.c')))
    def test_half_built_reply_and_messages_are_dropped(self):
        c=self.lib;c.stale();c.fresh()
        self.assertEqual([c.parser(i) for i in range(5)],[0,0,0,0,0])
        self.assertEqual(c.parser(8),0)                            # the main loop's packet queue too
    def test_queued_events_and_notifications_are_kept(self):
        c=self.lib;c.stale();c.fresh()
        self.assertEqual([c.parser(i) for i in range(5,8)],[3,1,1])
if __name__=='__main__':unittest.main()
