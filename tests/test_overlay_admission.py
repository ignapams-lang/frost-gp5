"""Optional linked-firmware regression; set FROST_ADMISSION_ELF and use Unicorn.

The oracle uses the ELF's original module descriptors and linker boundaries,
not the new RAM cache. No device access or physical timing is involved.
"""
import os
from pathlib import Path
import random
import re
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
SOURCE = (Path(__file__).resolve().parents[1] / "firmware/dsp/firmware.h").read_text(encoding="utf-8")
POOL, POOL2 = (int(re.search(r"#define %s (\d+)u" % name, SOURCE).group(1)) for name in ("FROST_OVL_POOL", "FROST_OVL_POOL2"))


def fits(sizes):
    """Whether the modules can be shared out between the two pools (a module never crosses)."""
    first = {0}
    for size in sizes:
        first |= {used + size for used in first if used + size <= POOL}
    return any(sum(sizes) - used <= POOL2 for used in first)


@unittest.skipUnless(os.environ.get("FROST_ADMISSION_ELF"), "set FROST_ADMISSION_ELF")
class OverlayAdmissionTest(unittest.TestCase):
    def test_linked_admission_matches_module_scan(self):
        from emulate_gp5_startup import Target

        target = Target(os.environ["FROST_ADMISSION_ELF"])
        self.assertTrue(target.boot()["reached_audio_poll"])
        baseline = None
        if os.environ.get("FROST_ADMISSION_BASELINE_ELF"):
            baseline = Target(os.environ["FROST_ADMISSION_BASELINE_ELF"])
            self.assertTrue(baseline.boot()["reached_audio_poll"])
        symbols, uc = target.symbols, target.uc
        table = symbols["frost_ovl_modules"]
        rows = list(struct.iter_unpack("<IIII", bytes(uc.mem_read(table["address"], table["size"]))))
        # Check descriptor sizes against independently named linker boundaries.
        boundaries = {
            (s["address"], symbols[name[:-6] + "_end"]["address"])
            for name, s in symbols.items() if name.startswith("__ovl_") and name.endswith("_start")
        }
        self.assertTrue(all((start, end) in boundaries for _, start, end, _ in rows))
        cache = symbols["frost_ovl_units"]
        sizes = struct.unpack("<" + "H" * (cache["size"] // 2), bytes(uc.mem_read(cache["address"], cache["size"])))
        expected_sizes = [0] * len(sizes)
        for index, (kind, start, end, _) in enumerate(rows):
            expected_sizes[kind] = (end - start + 7) // 8 << 6 | index + 1
        expected_sizes[45:52] = [expected_sizes[45]] * 7   # the amp heads share one module
        self.assertEqual(list(sizes), expected_sizes)

        def canonical(kind):
            return 45 if 45 <= kind <= 51 else kind

        def need(route):
            used = set(map(canonical, route))
            return [(end - start + 7) & ~7 for kind, start, end, _ in rows if kind in used]

        routes = [[255] * 9, list(range(45, 52)) + [255, 255]]
        routes += [[kind] * 9 for kind in range(len(sizes))]
        rng = random.Random(0x7f42)
        choices = list(range(len(sizes))) + [255] * 12
        for _ in range(5000):
            route = rng.choices(choices, k=9)
            routes.append(route)
            routes.append(rng.choices(route, k=9))  # many repeated modules
        # Find exact and immediately adjacent pool boundaries, <=9 modules.
        subsets = {0: []}
        for kind, start, end, _ in rows:
            size = (end - start + 7) & ~7
            for total, route in list(subsets.items()):
                if len(route) < 9 and total + size <= POOL + 8:
                    old = subsets.get(total + size)
                    if old is None or len(old) > len(route) + 1:
                        subsets[total + size] = route + [kind]
        # ... and chains whose total fits both pools while no split does, or only an uneven one
        large = [kind for _, kind in sorted(((start - end, kind) for kind, start, end, _ in rows))][:24]
        for _ in range(5000):
            routes.append((rng.sample(large, rng.randrange(3, 9)) + [255] * 9)[:9])
        split = [route for route in routes if sum(need(route)) > POOL]
        self.assertTrue(any(fits(need(route)) for route in split))
        self.assertTrue(any(not fits(need(route)) and sum(need(route)) <= POOL + POOL2 for route in split))
        for total in (POOL - 8, POOL, POOL + 8):
            self.assertIn(total, subsets)
            routes.append(subsets[total] + [255] * (9 - len(subsets[total])))
        flash_tables = [symbols[name] for name in ("frost_ovl_modules", "frost_load_cost",
                                                   "frost_load_rv6_mode", "frost_load_fcm_quality")]
        table_reads = []

        def read_hook(_uc, _access, address, size, _value, _context):
            if any(address < s["address"] + s["size"] and address + size > s["address"] for s in flash_tables):
                table_reads.append(address)

        uc.hook_add(target.unicorn.UC_HOOK_MEM_READ, read_hook)
        scratch = 0x20009000
        for route in routes:
            uc.mem_write(scratch, struct.pack("<9I", *route))
            result = target.call("frost_ovl_fits", scratch)
            self.assertTrue(result["returned"], result)
            self.assertEqual(result["r0"], int(fits(need(route))), route)
            if baseline:
                baseline.uc.mem_write(scratch, struct.pack("<9I", *route))
                old = baseline.call("frost_ovl_fits", scratch)
                self.assertTrue(old["returned"], old)
                self.assertGreaterEqual(result["r0"], old["r0"], route)   # two pools never refuse what one took
        # Every type and mode boundary, then random nine-slot mode mixtures.
        cases = [([kind] * 9, [mode] * 9)
                 for kind in range(len(sizes)) for mode in (0, 1, 2, 3, 4, 5, 255)]
        cases += [(rng.choices(choices, k=9), rng.choices([0, 1, 2, 3, 4, 5, 255], k=9))
                  for _ in range(1000)]
        costs = struct.unpack("<" + "I" * len(sizes), bytes(uc.mem_read(symbols["frost_load_cost"]["address"], 4 * len(sizes))))
        by_mode = {}   # type -> its cost per MODE / QUALITY, from the ELF's own tables
        for kind, name in {19: "rv6_mode", 33: "fcm_quality", 68: "shimmer_quality", 8: "reverb_quality", 71: "reverse_quality",
                           42: "tape_quality", 73: "verbity2_quality", 72: "lofi_quality", 75: "clearcoat_quality",
                           80: "dualecho_quality"}.items():
            s = symbols["frost_load_" + name]
            by_mode[kind] = struct.unpack("<%dI" % (s["size"] // 4), bytes(uc.mem_read(s["address"], s["size"])))
        for route, modes in cases:
            expected = 19000 + sum(by_mode[t][m] if m < len(by_mode.get(t, ())) else costs[t]
                                   for t, m in zip(route, modes) if t < len(sizes))
            for emulator in [target] + ([baseline] if baseline else []):
                emulator.uc.mem_write(scratch, struct.pack("<18I", *(route + modes)))
                result = emulator.call("frost_load_estimate_modes", scratch, scratch + 36)
                self.assertTrue(result["returned"], result)
                self.assertEqual(result["r0"], expected, (route, modes))
        for route in [[kind] * 9 for kind in range(len(sizes))] + routes[:100]:
            expected = 19000 + sum(costs[t] for t in route if t < len(sizes))
            for emulator in [target] + ([baseline] if baseline else []):
                emulator.uc.mem_write(scratch, struct.pack("<9I", *route))
                result = emulator.call("frost_load_estimate_modes", scratch, 0)
                self.assertTrue(result["returned"], result)
                self.assertEqual(result["r0"], expected, route)
        self.assertEqual(table_reads, [], "admission must not read the flash tables")


if __name__ == "__main__":
    unittest.main()
