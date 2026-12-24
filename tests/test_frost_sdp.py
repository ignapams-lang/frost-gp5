"""SDP server of the pedal's own Bluetooth stack (firmware/controller/frost_sdp.c).

The simulated phone searches for the A2DP Audio Sink with 16-, 32- and 128-bit UUIDs (the
shapes of Core Vol 3 Part B Appendix B.1 and B.2), reads its record whole and in pieces
through continuations with every byte budget and the smallest L2CAP MTU, checks every error
code and feeds random requests."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parent))
from frost_bt_build import build_program, run, every_compiler, option_off_adds_no_code

SCENARIOS = ['sdp_search', 'sdp_attributes', 'sdp_search_attributes']

class Sdp(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.prog, cls.sanitized = build_program('frost_audio_host', 'frost_audio_host.c')

    def test_scenarios(self):
        for name in SCENARIOS:
            with self.subTest(name): run(self, self.prog, name)

    def test_random_requests(self):
        for seed in range(1, 6):
            with self.subTest(seed=seed): run(self, self.prog, 'sdp_fuzz', seed)

    def test_every_compiler_at_o2(self):
        every_compiler(self, SCENARIOS+['sdp_fuzz'])

    def test_option_off_adds_no_code(self):
        option_off_adds_no_code(self, ('frost_sdp.c',))

if __name__ == '__main__': unittest.main()
