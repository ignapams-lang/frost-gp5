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
sys.path.insert(0, str(Path(__file__).resolve().parent))
from overlay_layout import Layout, define   # noqa: E402
SOURCE = (Path(__file__).resolve().parents[1] / "firmware/dsp/firmware.h").read_text(encoding="utf-8")
BASS = 66   # effects/bass: its module also holds BASSAMP, SUBOCT and BASSWAH (85..87)
VOICE = 89   # effects/voice: DEESS's module also holds EXCITER (90)
FILTRAMP, FORMANT = 98, 108   # 2026-12-16: FORMANT has its own module (row 81), no longer FILTRAMP's
POOL, POOL2 = (int(re.search(r"#define %s (\d+)u" % name, SOURCE).group(1)) for name in ("FROST_OVL_POOL", "FROST_OVL_POOL2"))


def _type_ids():
    ids = {}
    for header in ("engine/metadata.h", "engine/library.h"):
        text = (Path(__file__).resolve().parents[1] / header).read_text(encoding="utf-8")
        for body in re.findall(r"enum[^{;]*\{([^}]*)\}", text):
            value = -1
            for item in re.sub(r"/\*.*?\*/", "", body, flags=re.S).split(","):
                name, _, given = (x.strip() for x in item.partition("="))
                if not name:
                    continue
                value = value + 1 if not given else int(given.rstrip("u"), 0) if given[:1].isdigit() else ids.get(given)
                if value is None:
                    break
                ids.setdefault(name, value)
    return ids


_METADATA = (Path(__file__).resolve().parents[1] / "engine/metadata.h").read_text(encoding="utf-8")
_IDS = _type_ids()
ANTDLY = _IDS["FROST_ANTDLY"]
DELAYS = {_IDS[n] for n in re.findall(r"FROST_\w+", re.search(r"case (FROST_DELAY:[^;]*)return FROST_WORKSPACE_DELAY;", _METADATA).group(1))}
PARTNERS = {_IDS[n] for n in re.findall(r"type==(FROST_\w+)", re.search(r"frost_antdly_partner_ok\(unsigned type\)\s*\{([^}]*)\}", _METADATA).group(1))}


def antdly_ok(route):
    """ANT DELAY's rule (engine/metadata.h frost_antdly_step): the release DSP checks it in the same admission."""
    state = 0
    for kind in route:
        if kind == ANTDLY:
            state += 4 if state & 1 else 1
        elif kind in DELAYS and kind not in PARTNERS:
            state |= 2
    return state < 3


TAILS = {_IDS[n] for n in re.findall(r"type==(FROST_\w+)", re.search(r"frost_ring_tail_ok\(unsigned type\)\s*\{([^}]*)\}", _METADATA).group(1))}
OWNERS = PARTNERS | {_IDS[n] for n in re.findall(r"type==(FROST_\w+)", re.search(r"frost_ring_owner_ok\(unsigned type\)\s*\{([^}]*)\}", _METADATA).group(1))}


DUCKVERB = _IDS["FROST_DUCKVERB"]
REVERBS = {_IDS[n] for n in re.findall(r"FROST_\w+", re.search(r"case (FROST_REVERB:[^;]*)return FROST_WORKSPACE_REVERB;", _METADATA).group(1))}


def ring_state(route):
    """The delay ring's rule since 2026-12-20 (engine/metadata.h frost_ring_step / frost_ring_admits /
    frost_ring_layout_of): (admitted, a tail delay beside an owner, a DUCKVERB on the reverb memory). One ANT DELAY
    beside no tail-filling block, or a tail delay (DIGI, TAPE, BBD, PING) beside one owner. Option 2: with no reverb-class
    block, one DUCKVERB beside another delay-class block plays from the reverb memory (no ring user), unless it is the
    owner beside one tail delay."""
    ants = delays = ducks = 0
    tail = owner = whole = rev = False
    for kind in route:
        if kind == ANTDLY:
            ants += 1
        elif kind in REVERBS:
            rev = True
        elif kind == DUCKVERB:
            ducks += 1
        elif kind in DELAYS:
            delays += 1
            tail |= kind in TAILS
            owner |= kind in OWNERS
            whole |= kind not in PARTNERS
    moved = int(bool(ducks) and not rev and delays + ducks >= 2 and not (ducks == 1 and delays == 1 and tail))
    users = delays + ducks - moved
    if ants > 1:
        ok = False
    elif users <= 1:
        ok = not (ants and whole)
    else:
        ok = users == 2 and not ants and tail and (owner or ducks > moved)
    return ok, users == 2, bool(moved)


def ring_ok(route):
    return ring_state(route)[0]


# 2026-12-20 (ring parts): the rows after every type's own module, one per type that has one (firmware.h
# FROST_OVL_RING_MODULES). A chain loads them instead of the own modules only for a tail delay beside an owner.
RING_PARTS = {_IDS[n] for n in re.findall(r"M\(\w+,(FROST_\w+),", (re.search(r"#define FROST_OVL_RING_MODULES\(M\)[^\n]*", SOURCE) or re.search("$", SOURCE)).group(0))}


def ring_pair(route):
    """Whether the route loads a ring part: a tail delay beside an owner, or a DUCKVERB on the reverb memory."""
    _ok, pair, moved = ring_state(route)
    return pair or moved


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
        layout = Layout(target)
        baseline_types = Layout(baseline).effects if baseline else 0
        self.assertEqual(layout.cached_rows(), layout.expected_rows())
        sizes = layout.mem(layout.index, layout.effects)   # each type's module (1.., 0: resident)
        expected_sizes = [0] * len(sizes)
        own_rows = rows[:len(rows) - len(RING_PARTS)]   # the ring parts follow every type's own module
        self.assertEqual(sorted(kind for kind, *_row in rows[len(own_rows):]), sorted(RING_PARTS))
        for index, (kind, *_row) in enumerate(own_rows):
            expected_sizes[kind] = index + 1
        lead = expected_sizes[49]   # since 2026-12-17 the lead amps have their own module (ampleads, row of JCM800)
        expected_sizes[45:52] = [expected_sizes[45]] * 7   # the amp heads share one module (until 2026-12-17)
        if lead:
            expected_sizes[49:52] = [lead] * 3
        # BASSAMP, SUBOCT, BASSWAH shared BASS's and EXCITER DEESS's until 2026-12-17; since then each has its own row
        for owner, members in ((BASS, range(85, 88)), (VOICE, (90,))):
            for kind in members:
                if not expected_sizes[kind]:
                    expected_sizes[kind] = expected_sizes[owner]
        self.assertEqual(list(sizes), expected_sizes)
        self.assertLessEqual(len(rows), define("FROST_MODULE_CAPACITY", 0))   # the RAM rows (FrostOvlPlanCache.modules)
        if any(kind == FORMANT for kind, *_row in rows):
            self.assertNotEqual(sizes[FORMANT], sizes[FILTRAMP])

        own = {kind for kind, *_row in rows}

        def canonical(kind):   # the module a type plays from (BASSAMP..BASSWAH and EXCITER have their own since 2026-12-17)
            if kind in own:
                return kind
            return (49 if 49 in own and kind >= 49 else 45) if 45 <= kind <= 51 else BASS if 85 <= kind <= 87 else VOICE if kind == 90 else kind

        def need(route, parts_allowed=True):
            used, (_ok, pair, moved) = set(map(canonical, route)), ring_state(route)
            parts = {kind for kind in used if parts_allowed and kind in RING_PARTS and (moved if kind == DUCKVERB else pair)}   # these play from their ring part
            return [(end - start + 7) & ~7 for index, (kind, start, end, _) in enumerate(rows)
                    if kind in used and (index >= len(own_rows)) == (kind in parts)]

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
        for kind, start, end, _ in own_rows:
            size = (end - start + 7) & ~7
            for total, route in list(subsets.items()):
                if len(route) < 9 and total + size <= POOL + 8:
                    old = subsets.get(total + size)
                    if old is None or len(old) > len(route) + 1:
                        subsets[total + size] = route + [kind]
        # ... and chains whose total fits both pools while no split does, or only an uneven one
        large = [kind for _, kind in sorted(((start - end, kind) for kind, start, end, _ in own_rows))][:24]
        for _ in range(5000):
            routes.append((rng.sample(large, rng.randrange(3, 9)) + [255] * 9)[:9])
        split = [route for route in routes if sum(need(route)) > POOL]
        self.assertTrue(any(fits(need(route)) for route in split))
        self.assertTrue(any(not fits(need(route)) and sum(need(route)) <= POOL + POOL2 for route in split))
        # ANT DELAY: alone, with a partner (SHIMMER), with a second ANT DELAY, with a plain DELAY; refused ones reach the rule
        shimmer, delay = _IDS["FROST_SHIMMER"], _IDS["FROST_DELAY"]
        for route in ([ANTDLY], [shimmer, ANTDLY], [ANTDLY, ANTDLY], [delay, ANTDLY], [ANTDLY, delay], [shimmer, ANTDLY, ANTDLY]):
            routes.append(route + [255] * (9 - len(route)))
        self.assertEqual([antdly_ok(r) for r in routes[-6:]], [True, True, False, False, False, False])
        # 2026-12-20: tail delays beside owners, alone and among the largest modules, so the ring parts' bytes decide some
        for tail in sorted(TAILS):
            for owner in sorted(OWNERS):
                routes.append([owner, tail] + [255] * 7)
                for _ in range(8):
                    routes.append(([owner, tail] + rng.sample(large, 7))[:9])
        # option 2: a DUCKVERB beside other delay-class blocks, with and without a reverb, alone and among the largest
        for other in sorted(DELAYS | {ANTDLY}):
            for extra in ([], [_IDS["FROST_DD3"]], [min(REVERBS)]):
                routes.append(([DUCKVERB, other] + extra + [255] * 9)[:9])
                for _ in range(4):
                    routes.append(([DUCKVERB, other] + extra + rng.sample(large, 6) + [255])[:9])
        if RING_PARTS:   # some pairs fit with the own modules' bytes and not with the ring parts': the test sees the difference
            self.assertTrue(any(ring_pair(r) and ring_ok(r) and fits(need(r, False)) and not fits(need(r)) for r in routes))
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
        bass_refused = []
        ring_refused = []   # routes the delay ring's pairing rule (2026-12-20) refuses that ANT DELAY's rule took
        pair_refused = []   # tail-delay pairs over the pools with their ring parts (the baseline never admitted a pair)
        amps_refused, grown_refused, gained = [], [], []
        base_size = {k: (e - s + 7) & ~7 for k, s, e, _ in Layout(baseline).rows} if baseline else {}

        def base_need(route):   # the bytes the baseline copies for a route (its amp heads share DELUXE's module)
            return sum(base_size.get(k, 0) for k in {45 if 45 <= k <= 51 and 49 not in base_size else k for k in route})
        same_modules = baseline and ([(k, e - s) for k, s, e, _ in Layout(baseline).rows] == [(k, e - s) for k, s, e, _ in rows])
        for route in routes:
            uc.mem_write(scratch, struct.pack("<9I", *route))
            result = target.call("frost_ovl_fits", scratch)
            self.assertTrue(result["returned"], result)
            self.assertEqual(result["r0"], int(fits(need(route)) and ring_ok(route)), route)
            if baseline and max([k for k in route if k != 255], default=0) < baseline_types:   # types the baseline knows
                baseline.uc.mem_write(scratch, struct.pack("<9I", *route))
                old = baseline.call("frost_ovl_fits", scratch)
                self.assertTrue(old["returned"], old)
                if same_modules:
                    self.assertEqual(result["r0"], old["r0"], route)
                elif result["r0"] < old["r0"] and antdly_ok(route) and not ring_ok(route):
                    # first (2026-12-20): two delay-memory blocks that are no tail-delay pair. The baseline's frost_ovl_fits
                    # took them only because it checked ANT DELAY alone; its route admission refuses them by the
                    # delay workspace (one delay-memory block). Not a lost chain, whatever bytes it needs.
                    ring_refused.append(route)
                elif result["r0"] < old["r0"] and ring_pair(route):
                    # a tail delay beside an owner: a chain the baseline never admitted (one delay-memory block), now
                    # counted with its ring parts' bytes
                    pair_refused.append(route)
                elif result["r0"] < old["r0"] and sum(need(route)) > base_need(route):
                    # a route that now needs more bytes: modules that grew (VERBITY2 +88, FORMANT +160 on 2026-12-17) or,
                    # since 2026-12-17, a clean and a lead amp (two modules, 1,600 + 3,472 bytes, were one of 4,440)
                    mixed = {k for k in route if 45 <= k <= 48} and {k for k in route if 49 <= k <= 51}
                    (amps_refused if mixed else grown_refused).append(route)
                elif BASS in route and result["r0"] < old["r0"]:   # a baseline from 2026-12-14..16, where BASS's module held the bass family (648 -> ~4.2 KB)
                    bass_refused.append(route)
                else:
                    self.assertGreaterEqual(result["r0"], old["r0"], route)   # two pools never refuse what one took
                if result["r0"] > old["r0"]:
                    gained.append(route)
        if baseline:
            print("\nroutes the baseline refused and this build takes: %d of %d; refused now, needing more bytes: %d with a clean"
                  " and a lead amp, %d others; refused by the delay memory's rule (the baseline's room rule refuses them"
                  " too): %d; tail-delay pairs over the pools: %d"
                  % (len(gained), len(routes), len(amps_refused), len(grown_refused), len(ring_refused), len(pair_refused)))
            # 2026-12-20 (NOD's gate 1): a route that needs more bytes than in the baseline and that the baseline's whole
            # admission would take (at most one delay-memory block) is a lost chain. Ring parts keep it at none.
            if 49 in base_size:   # a baseline from 2026-12-17 on (the lead amps' own module): main and later
                self.assertEqual(grown_refused, [], "chains the baseline took that need more bytes now (lost chains)")
        if bass_refused:
            print("\nroutes with BASS the baseline took and the bass family refuses: %d of %d" % (len(bass_refused), len(routes)))
        # Every type and mode boundary, then random nine-slot mode mixtures.
        cases = [([kind] * 9, [mode] * 9)
                 for kind in range(len(sizes)) for mode in (0, 1, 2, 3, 4, 5, 6, 7, 255)]
        cases += [(rng.choices(choices, k=9), rng.choices([0, 1, 2, 3, 4, 5, 6, 7, 255], k=9))
                  for _ in range(1000)]
        costs = {}   # each build's own table: a re-measured effect costs differently in the baseline
        for emulator in [target] + ([baseline] if baseline else []):
            s = emulator.symbols["frost_load_cost"]
            costs[emulator] = struct.unpack("<%dI" % (s["size"] // 4), bytes(emulator.uc.mem_read(s["address"], s["size"])))
        hundreds = lambda cycles: (cycles + 99) // 100   # the firmware adds in hundreds, rounded up
        unit = {e: 1 if Layout(e).compact else 100 for e in costs}   # what the estimate counts in: hundreds, earlier cycles
        by_mode = {}   # build -> type -> its cost per MODE / QUALITY, from that ELF's own tables (re-measured 2026-12-17)
        for emulator in costs:
            by_mode[emulator] = {}
            for kind, name in {19: "rv6_mode", 33: "fcm_quality", 68: "shimmer_quality", 8: "reverb_quality", 71: "reverse_quality",
                               42: "tape_quality", 73: "verbity2_quality", 72: "lofi_quality", 75: "clearcoat_quality",
                               80: "dualecho_quality", 113: "dualecho_quality"}.items():   # GRAIN: DUALECHO's (2026-12-20)
                s = emulator.symbols.get("frost_load_" + name)
                if s:
                    by_mode[emulator][kind] = struct.unpack("<%dI" % (s["size"] // 4), bytes(emulator.uc.mem_read(s["address"], s["size"])))
            for kind, name in {112: "whammy_interval", 115: "harmny_voice"}.items():   # 2026-12-22: 16-bit, in hundreds
                s = emulator.symbols.get("frost_load_" + name)
                if s:
                    by_mode[emulator][kind] = [100 * v for v in struct.unpack("<%dH" % (s["size"] // 2), bytes(emulator.uc.mem_read(s["address"], s["size"])))]
        base = {}   # each build's empty chain (FROST_LOAD_BASE_CYCLES: 19,000 cycles until 2026-12-21, then 47,900)
        for emulator in costs:
            emulator.uc.mem_write(scratch, struct.pack("<9I", *[255] * 9))
            base[emulator] = emulator.call("frost_load_estimate_modes", scratch, 0)["r0"] // unit[emulator]
        self.assertEqual(base[target], (int(re.search(r"#define FROST_LOAD_BASE_CYCLES (\d+)u", (Path(__file__).resolve().parents[1] / "engine/load_budget.h").read_text(encoding="utf-8")).group(1)) + 99) // 100)
        for route, modes in cases:
            for emulator in [target] + ([baseline] if baseline else []):
                known = len(sizes) if emulator is target else baseline_types   # types the build knows
                expected = base[emulator] + sum(hundreds(by_mode[emulator][t][m] if m < len(by_mode[emulator].get(t, ())) else costs[emulator][t])
                                       for t, m in zip(route, modes) if t < known)
                emulator.uc.mem_write(scratch, struct.pack("<18I", *(route + modes)))
                result = emulator.call("frost_load_estimate_modes", scratch, scratch + 36)
                self.assertTrue(result["returned"], result)
                self.assertEqual(result["r0"], expected * unit[emulator], (route, modes))
        for route in [[kind] * 9 for kind in range(len(sizes))] + routes[:100]:
            for emulator in [target] + ([baseline] if baseline else []):
                expected = base[emulator] + sum(hundreds(costs[emulator][t]) for t in route if t < (len(sizes) if emulator is target else baseline_types))
                emulator.uc.mem_write(scratch, struct.pack("<9I", *route))
                result = emulator.call("frost_load_estimate_modes", scratch, 0)
                self.assertTrue(result["returned"], result)
                self.assertEqual(result["r0"], expected * unit[emulator], route)
        self.assertEqual(table_reads, [], "admission must not read the flash tables")


if __name__ == "__main__":
    unittest.main()
