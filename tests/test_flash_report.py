"""tools/flash_report.py: free DSP flash and RAM from a build log."""
from pathlib import Path
import sys
import tempfile
import unittest
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import flash_report

LOG = '''== DSP firmware
DSP stack: every function within 512 bytes (largest: fw_process, 200); deepest chain 900
DSP RAM: variables 18000 of 19968 bytes, GP5_LARGE 120000 of 124928 bytes
DSP responder.c: 48776 bytes @0x4400, reset=0x4501, section 0x63 len 0xc348 -> /tmp/x/dsp.bin
== control processor firmware
'''


class FlashReportTests(unittest.TestCase):
    def test_used_and_free_per_region(self):
        rows = flash_report.report(LOG)
        self.assertEqual(rows[0], ('DSP resident flash', 48776, 0xC348 - 0x400))   # 48,968 bytes, 192 free
        self.assertEqual(rows[1][1:], (18000, 19968))
        self.assertEqual(rows[2][1:], (120000, 124928))
        self.assertIn('| DSP resident flash | 48,776 | 48,968 | 192 |', flash_report.table(rows))

    def test_threshold_sets_the_exit_code(self):
        with tempfile.TemporaryDirectory() as tmp:
            log = Path(tmp) / 'build.log'
            log.write_text(LOG)
            self.assertEqual(flash_report.main([str(log), '--min-free', '100']), 0)
            self.assertEqual(flash_report.main([str(log), '--min-free', '256']), 1)

    def test_a_log_without_sizes_is_an_error(self):
        with self.assertRaises(ValueError):
            flash_report.report('nothing built\n')


if __name__ == '__main__':
    unittest.main()
