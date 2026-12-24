"""The BLE driver as the 48 kHz builders stage it (lighten_bluetooth): radio interrupts only move packets, main-loop
sections mask only the radio lines, and the receive code really built in passes its host test. Pinned checkout only;
never fetches or accesses hardware."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools')]
from host import compiler
import build_native_nam


def body(source, signature):
    """The text of one function, from its signature to its closing brace at column 0."""
    start = source.index(signature)
    return source[start:source.index('\n}\n', start) + 3]


class StagedDriverTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        media = Path(os.environ.get('FROST_MEDIA_PLATFORM', ROOT / '.deps/OpenGP5Media'))
        if not (media / 'platform/nds32/bt/ble.c').exists(): raise unittest.SkipTest('locked OpenGP5Media checkout required')
        cls.tmp = tempfile.TemporaryDirectory(prefix='frost-ble-')
        cls.addClassCleanup(cls.tmp.cleanup)
        cls.stage = Path(cls.tmp.name)
        shutil.copytree(media / 'platform/nds32', cls.stage / 'platform/nds32')
        build_native_nam.adapt_bluetooth(cls.stage)
        cls.driver = (cls.stage / 'platform/nds32/bt/ble.c').read_text()

    def test_the_interrupt_queues_l2cap_and_the_main_loop_parses_it(self):
        rx = body(self.driver, 'static void rx_service(void)')
        self.assertNotIn('l2cap(', rx)
        self.assertIn('l2q_push(buf, len)', rx)
        self.assertIn('ll_ctrl(buf, len)', rx)                    # instants: still in the interrupt
        self.assertIn('frost_ble_l2cap_poll();', body(self.driver, 'unsigned gp5_midi_port_read('))
        self.assertIn('frost_ble_l2cap_poll();', self.driver[self.driver.index('void ble_poll(void)'):])
        self.assertIn('static uint8_t buf[40];', rx)
        self.assertIn('static uint8_t r[27];', body(self.driver, 'static void ll_ctrl('))

    def test_main_loop_sections_mask_only_the_radio_lines(self):
        for signature in ('static void send(', 'unsigned gp5_midi_port_read(', 'int gp5_midi_port_write(',
                          'static void ble_watchdog(void)'):
            text = body(self.driver, signature)
            self.assertNotIn('gp5_irq_global(0)', text, signature)
            self.assertIn('frost_bt_lock()', text, signature)
            self.assertGreaterEqual(text.count('frost_bt_unlock('), text.count('frost_bt_lock()'), signature)   # every exit
        lock = body(self.driver, 'static uint32_t frost_bt_lock(void)')
        self.assertLess(lock.index('gp5_irq_global(0)'), lock.index('NDS32_SR_INT_MASK2'))
        self.assertIn('if (g) gp5_irq_global(1);', lock)

    def test_queues_and_coexistence_api(self):
        self.assertIn('#define PORTQ 128u', self.driver)
        self.assertIn('#define L2Q 16u', self.driver)
        self.assertIn('frost_ble_adv_gap + (slot_now() & 7u)', body(self.driver, 'static void adv_schedule('))
        header = (self.stage / 'platform/nds32/bt/ble.h').read_text()
        self.assertIn('void gp5_bt_coexist(int classic_busy);', header)
        self.assertIn('extern uint32_t frost_ble_l2q_drop, frost_ble_l2q_peak;', header)
        switch = (self.stage / 'platform/nds32/bt/media_bluetooth.inc').read_text()
        self.assertIn('void gp5_bt_coexist(int classic_busy)', switch)

    def test_receive_code_really_built_in_passes_its_host_test(self):
        """As build_native_nam runs it: the staged rx_service, queue and interrupt entry, on a pretend radio."""
        work = self.stage / 'bluetooth-host'
        work.mkdir()
        parts = (('uint32_t frost_ble_empty', 'static void conn_after_event'), ('static void ble_event', '/* ----'))
        (work / 'ble_receive.h').write_text(''.join(
            self.driver[self.driver.index(a):self.driver.index(b, self.driver.index(a))] for a, b in parts))
        program = work / 'host'
        subprocess.run([compiler(), '-std=gnu11', '-O2', '-ffp-contract=off', '-DGP5_SAMPLE_RATE=48000u',
                        '-DGP5_CTL_MHZ=320u', '-I', str(work), '-I', str(self.stage / 'platform/nds32'),
                        str(ROOT / 'tests/native_nam_bluetooth_host.c'), '-o', str(program)], check=True)
        out = subprocess.run([str(program)], check=True, capture_output=True, text=True).stdout
        self.assertIn('L2CAP waits for the main loop: OK', out)


if __name__ == '__main__':
    unittest.main()
