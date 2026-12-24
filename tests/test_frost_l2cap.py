"""L2CAP of the pedal's own Bluetooth stack (firmware/controller/frost_l2cap.c), Basic mode.

tests/frost_audio_host.c plays the phone over ACL fragments: information, echo, connection
(refused for every reason the specification lists), configuration in both directions with
MTU, mode, QoS, unknown options, hints and the continuation flag, reconfiguration, both
disconnections, duplicate requests, cut, overlong, oversized and out-of-order fragments,
several commands per C-frame, "not now" from the radio, the RTX and configuration timers,
the link dropped at every stage, a full input ring and random packets."""
from pathlib import Path
import re
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parent))
from frost_bt_build import build_program, run, every_compiler, option_off_adds_no_code

SCENARIOS = ['basics', 'refusals', 'config', 'fragments', 'duplicates', 'timeouts', 'not_now', 'link_drops', 'overflow']

class L2cap(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.prog, cls.sanitized = build_program('frost_audio_host', 'frost_audio_host.c')

    def test_scenarios(self):
        for name in SCENARIOS:
            with self.subTest(name): run(self, self.prog, name)

    def test_radio_fragment_sizes(self):
        for frag in (17, 27, 121, 339, 1021):
            with self.subTest(frag=frag):
                for name in ('basics', 'fragments', 'not_now'): run(self, self.prog, name, env={'FROST_FRAG': str(frag)})

    def test_random_packets_cannot_break_memory_or_hang_the_link(self):
        for seed in range(1, 9):
            with self.subTest(seed=seed):
                run(self, self.prog, 'fuzz', seed)
                run(self, self.prog, 'fuzz_mid', seed)

    def test_state_size(self):
        out = run(self, self.prog, 'basics')
        self.assertLessEqual(int(re.search(r'l2cap_bytes=(\d+)', out).group(1)), 4200)

    def test_every_compiler_at_o2(self):
        every_compiler(self, SCENARIOS+['fuzz', 'fuzz_mid'])

    def test_option_off_adds_no_code(self):
        option_off_adds_no_code(self, ('frost_l2cap.c',))

if __name__ == '__main__': unittest.main()
