"""The own Bluetooth's music at 48 kHz on this computer: SBC frames in, sound out (frost_btc_music_host.c), and the decoder
against the format description (sbc_host.c)."""
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
BASE, MEDIA = ROOT / ".deps/OpenGP5", ROOT / ".deps/OpenGP5Media"
CC = os.environ.get("CC", "clang")


@unittest.skipUnless(BASE.exists() and MEDIA.exists(), "platform sources not here")
class Music(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from prepare_gp5 import stage
        cls.dir = tempfile.TemporaryDirectory()
        d = Path(cls.dir.name)
        stage(BASE, d / "st", audio_input="adc", audio_output="line-test", control_scheduler=True, large_code=True, xflash=True,
              overlays=True, reverb_int16=True, dsp_usage=True, ir_link=True, media_platform=MEDIA, bt_own=True)
        u = (d / "st/platform/nds32/usb_audio.c").read_text(encoding="utf-8")
        play = (u[u.index("#define RATE "):u.index("/* ---- recording ---- */")] +
                u[u.index("extern unsigned frost_bts_pull"):u.index("/* ---- the link's handler, once a block")])
        play = play[:play.index("#ifdef GP5_USB_DIAG")] + play[play.index("typedef char rs_taps_are_16"):]
        (d / "play.inc").write_text((d / "st/platform/nds32/usb_resample.h").read_text() + play)
        cls.exe = d / "music"
        subprocess.run([CC, "-std=gnu11", "-O2", "-g", "-w", "-fsanitize=address,undefined", "-fno-sanitize=shift", "-I", d, "-I", ROOT / "firmware/controller",
                        ROOT / "tests/frost_btc_music_host.c", "-lm", "-o", cls.exe], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.dir.cleanup()

    def play(self, *args):
        r = subprocess.run([self.exe, *map(str, args)], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        return {k: float(v) for k, v in re.findall(r"(\w+) (-?[\d.]+)", r.stdout)}

    def check(self, r, noise, level=0.3):
        self.assertEqual([r[k] for k in ("silent", "dropped", "dry", "errors", "under")], [0] * 5, r)
        self.assertLess(r["noise"], noise)
        self.assertLess(abs(r["level"]), level)

    def test_44100(self):
        self.check(self.play(2, 1000), -65)

    def test_48000(self):
        self.check(self.play(3, 1000), -65)

    def test_32000(self):
        self.check(self.play(1, 1000), -65)

    def test_treble(self):
        self.check(self.play(2, 10000), -45)

    def test_main_loop_held_up_20_ms(self):
        self.check(self.play(2, 1000, 15), -60)

    def test_preset_change_that_waits_for_the_dsp(self):
        """64 ms, longer than the ring: cut, unless the wait goes on decoding (frost_bts_wait)."""
        self.assertGreater(self.play(2, 1000, 48)["silent"], 0)
        self.check(self.play(2, 1000, 48, 1), -60)


class Decoder(unittest.TestCase):
    def test_every_format(self):
        """1,024 formats against the format description worked out in doubles: at most 3 units of 32,768 off."""
        with tempfile.TemporaryDirectory() as d:
            exe = Path(d) / "sbc"
            subprocess.run([CC, "-std=gnu11", "-O2", "-g", "-w", "-fsanitize=address,undefined",
                            "-fno-sanitize=shift,signed-integer-overflow", "-I", ROOT / "firmware/controller",
                            ROOT / "tests/sbc_host.c", "-lm", "-o", exe], check=True)
            r = subprocess.run([exe], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        v = {k: float(x) for k, x in re.findall(r"(\w+) ([\d.]+)", r.stdout)}
        self.assertEqual((v["sets"], v["bad"]), (1024, 0))
        self.assertLess(v["worst"], 3.5)
        self.assertLess(v["rms"], 1.0)


if __name__ == "__main__":
    unittest.main()
