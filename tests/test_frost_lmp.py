"""Link manager and Secure Simple Pairing on the pedal's own Bluetooth stack (firmware/controller/frost_lmp.c).

tests/frost_lmp_host.c plays the phone (the Central) PDU by PDU against the pedal's link
manager: first pairing, reconnection with a stored key, a key lost on either side, the link
dropped at every step of the pairing, repeated, cut, overlong and out-of-order PDUs, "not
now" from the radio, the 30 s response timeout, an invalid public key, wrong check values,
short encryption keys, transaction collisions and random PDUs. Built with warnings as errors
and, where the compiler has them, AddressSanitizer and UndefinedBehaviorSanitizer."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tests'))
sys.path.insert(0, str(ROOT/'tools'))
from test_frost_ssp import build_program, candidates

SCENARIOS = ['link_basics', 'no_classification', 'refusals', 'preferred_rate', 'short_and_long', 'first_pairing', 'reconnect', 'pedal_lost_key',
             'phone_lost_key', 'drop_at_every_step', 'repeats', 'not_now', 'timeouts', 'bad_peer_key',
             'bad_checks', 'key_size', 'collisions']

class LinkManager(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.prog, cls.sanitized = build_program('frost_lmp_host', 'frost_lmp_host.c')

    def run_scenario(self, name, *args, env=None):
        e = dict(os.environ, ASAN_OPTIONS='detect_leaks=1', UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1', **(env or {}))
        r = subprocess.run([str(self.prog), name, *map(str, args)], capture_output=True, text=True, env=e, timeout=600)
        self.assertEqual(r.returncode, 0, r.stdout+r.stderr[-3000:])
        self.assertFalse(r.stderr, r.stderr[-3000:])
        self.assertTrue(r.stdout.startswith('ok'), r.stdout)
        return r.stdout

    def test_scenarios(self):
        for name in SCENARIOS:
            with self.subTest(name): self.run_scenario(name)

    def test_random_pdus_cannot_break_memory_or_hang_the_link(self):
        for seed in range(1, 6):
            with self.subTest(seed=seed):
                self.run_scenario('fuzz', seed)
                self.run_scenario('fuzz_mid', seed)

    def test_state_fits_in_2_kb(self):
        out = self.run_scenario('link_basics')
        self.assertLessEqual(int(re.search(r'state_bytes=(\d+)', out).group(1)), 2048)

    def test_elliptic_curve_slices_respect_the_limit(self):
        out = self.run_scenario('first_pairing')
        self.assertLessEqual(int(re.search(r'worst_poll_mul32=(\d+)', out).group(1)), 36)
        for limit in (100, 500, 2000):
            out = self.run_scenario('ecc_limit', env={'FROST_ECC_LIMIT': str(limit)})
            self.assertLessEqual(int(re.search(r'worst_poll_mul32=(\d+)', out).group(1)), limit)

    def test_every_compiler_at_o2(self):
        """Optimizers differ: build with each Clang/GCC found, -O2 and warnings as errors, and run it all."""
        from test_frost_ssp import STRICT
        flags = [f for f in STRICT if f not in ('-O1', '-g')]+['-O2']
        for cc in candidates():
            with self.subTest(cc=cc), tempfile.TemporaryDirectory() as d:
                exe = Path(d)/'lmp'
                try: r = subprocess.run([cc, *flags, '-I'+str(ROOT), str(ROOT/'tests/frost_lmp_host.c'), '-o', str(exe)], capture_output=True, text=True)
                except OSError: continue
                self.assertEqual(r.returncode, 0, r.stderr[-3000:])
                for name in SCENARIOS+['fuzz', 'fuzz_mid']:
                    out = subprocess.run([str(exe), name, '9'], capture_output=True, text=True, timeout=600)
                    self.assertTrue(out.stdout.startswith('ok'), (cc, name, out.stdout))

    def test_option_off_adds_no_code(self):
        """Without FROST_BT_OWN or FROST_LMP_HOST the two files compile to nothing."""
        cc = candidates()[0]
        with tempfile.TemporaryDirectory() as d:
            for src in ('frost_lmp.c', 'frost_ssp.c'):
                obj = Path(d)/(src+'.o')
                subprocess.run([cc, '-std=c99', '-O2', '-Wall', '-Wextra', '-Werror', '-Wpedantic', '-c',
                                str(ROOT/'firmware/controller'/src), '-o', str(obj)], check=True, capture_output=True)
                nm = subprocess.run(['nm', str(obj)], capture_output=True, text=True)
                if nm.returncode == 0: self.assertEqual(nm.stdout.strip(), '', src)

if __name__ == '__main__': unittest.main()
