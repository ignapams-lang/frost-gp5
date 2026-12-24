"""AVDTP and A2DP Sink of the pedal's own Bluetooth stack (firmware/controller/frost_avdtp.c,
frost_a2dp.c).

The simulated phone discovers the Sink stream end point, reads its capabilities, configures
SBC, opens the media channel, streams, suspends, reconfigures, restarts, closes and aborts;
every command is also sent with every error the specifications name for it (AVDTP 8.20.6,
GAVDP 3.3, A2DP 5.1.3), fragmented and broken fragment sequences, the signaling channel, the
media channel and the link dropped at every stage, a phone that never releases the media
channel, and random signaling and media packets. Media packets check sequence numbers, CSRC
lists, padding, the SBC payload header and every SBC frame (length, bitpool, CRC-8); the
frame lengths and bit rates of A2DP Table 4.7 are the official values."""
from pathlib import Path
import re
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parent))
from frost_bt_build import build_program, run, every_compiler, option_off_adds_no_code

SCENARIOS = ['a2dp_sbc', 'avdtp_flow', 'avdtp_errors', 'avdtp_fragments', 'avdtp_drops']

class Avdtp(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.prog, cls.sanitized = build_program('frost_audio_host', 'frost_audio_host.c')

    def test_scenarios(self):
        for name in SCENARIOS:
            with self.subTest(name): run(self, self.prog, name)

    def test_radio_fragment_sizes(self):
        for frag in (17, 121, 339, 1021):
            with self.subTest(frag=frag): run(self, self.prog, 'avdtp_flow', env={'FROST_FRAG': str(frag)})

    def test_random_signaling_and_media(self):
        for seed in range(1, 9):
            with self.subTest(seed=seed): run(self, self.prog, 'avdtp_fuzz', seed)

    def test_state_size(self):
        out = run(self, self.prog, 'avdtp_flow')
        self.assertLessEqual(int(re.search(r'avdtp_bytes=(\d+)', out).group(1)), 256)

    def test_every_compiler_at_o2(self):
        every_compiler(self, SCENARIOS+['avdtp_fuzz'])

    def test_option_off_adds_no_code(self):
        option_off_adds_no_code(self, ('frost_avdtp.c', 'frost_a2dp.c'))

if __name__ == '__main__': unittest.main()
