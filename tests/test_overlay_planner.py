"""Optional linked planner regressions; no device IO or physical timing claims.

Set FROST_PLANNER_ELF (and FROST_PLANNER_BASELINE_ELF for the packed-loader
comparison); requires Unicorn.
"""
import os
from pathlib import Path
import random
import re
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))


def align(value, unit):
    return (value + unit - 1) // unit * unit


@unittest.skipUnless(os.environ.get("FROST_PLANNER_ELF") and os.environ.get("FROST_PLANNER_BASELINE_ELF"),
                     "set FROST_PLANNER_ELF and FROST_PLANNER_BASELINE_ELF")
class OverlayPlannerTest(unittest.TestCase):
    def test_planning_and_bounded_copy_match_original_loader(self):
        from emulate_gp5_startup import Target

        old = Target(os.environ["FROST_PLANNER_BASELINE_ELF"])
        new = Target(os.environ["FROST_PLANNER_ELF"])
        for target in (old, new):
            self.assertTrue(target.boot()["reached_audio_poll"])

        def read(target, name):
            s = target.symbols[name]
            return bytes(target.uc.mem_read(s["address"], s["size"]))

        def word(target, name, value):
            target.uc.mem_write(target.symbols[name]["address"], struct.pack("<I", value))

        def call(target, name, *args):
            result = target.call(name, *args)
            self.assertTrue(result["returned"], result)
            return result["r0"]

        table = new.symbols["frost_ovl_modules"]
        cache = new.symbols["frost_ovl_plan_cache"]
        descriptors = read(new, "frost_ovl_modules")
        self.assertEqual(bytes(new.uc.mem_read(cache["address"], len(descriptors))), descriptors)
        rows = list(struct.iter_unpack("<IIII", descriptors))
        effects = new.symbols["frost_load_cost"]["size"] // 4
        index = bytearray(effects)
        for i, (kind, *_rest) in enumerate(rows):
            index[kind] = i + 1
        self.assertEqual(bytes(new.uc.mem_read(cache["address"] + len(descriptors), effects)), bytes(index))

        # Infer ARM instance stride from the linked boot defaults, rather than
        # assuming the host pointer width or maintaining a second struct layout.
        chain = new.symbols["frost_chain"]["address"]
        defaults = (0, 1, 2, 3, 255, 255, 255, 255, 255)
        strides = [stride for stride in range(4, 2048, 4)
                   if tuple(struct.unpack("<I", new.uc.mem_read(chain + stride * i, 4))[0]
                            for i in range(9)) == defaults]
        self.assertEqual(len(strides), 1)
        stride = strides[0]
        names = ["frost_ovl_kernel", "frost_ovl_block", "frost_fcm_block_kernel",
                 "frost_amphead_block_kernel", "frost_sl100_block_kernel", "frost_ts_block_kernel",
                 "frost_dd3_block_kernel", "frost_ovl_loaded_bytes", "frost_ovl_overflows",
                 "frost_ovl_loaded_inv"]
        # Keep-in-place planning (2026-12-07) packs exactly like the original loader
        # when nothing is placed yet; clear the placed set before every load so the
        # comparison below checks that packing, the overflow rule and the copy.
        placed = cache["address"] + align(align(len(descriptors) + effects, 4) + 4, 8)
        for target in (old, new):
            word(target, "frost_ovl_defer", 1)
            word(target, "frost_ovl_overflows", 0xfffffffe)
        self.assertEqual(old.symbols["frost_ovl_pool"]["address"], new.symbols["frost_ovl_pool"]["address"])
        rng = random.Random(0x7f42)
        routes = [[255] * 9, list(range(45, 52)) + [255, 255],
                  [16, 33, 34] + [255] * 6, [16, 32, 17, 33] + [255] * 5]
        routes += [[kind] * 9 for kind in range(effects)]
        choices = list(range(effects)) + [255] * 12 + [0xffffffff]
        for _ in range(1000):
            route = rng.choices(choices, k=9)
            routes += [route, rng.sample(route, len(route))]  # same module set, changed order

        for route in routes:
            for target in (old, new):
                base = target.symbols["frost_chain"]["address"]
                for i, kind in enumerate(route):
                    target.uc.mem_write(base + stride * i, struct.pack("<I", kind))
                if target is new:
                    new.uc.mem_write(placed, bytes(8))
                call(target, "frost_ovl_load", base)
            # The optimized start cursor has already skipped unused modules;
            # the old zero-budget scan brings both to the same public state.
            self.assertEqual(call(old, "frost_ovl_copy_step", 0), call(new, "frost_ovl_copy_step", 0))
            for name in names:
                self.assertEqual(read(old, name), read(new, name), (route, name))
            for budget in (1, 3, 4, 7, 2048, 2048, 2048, 2048, 2048, 2048):
                self.assertEqual(call(old, "frost_ovl_copy_step", budget), call(new, "frost_ovl_copy_step", budget))
                self.assertEqual(call(old, "frost_ovl_copy_step", 0), call(new, "frost_ovl_copy_step", 0))
            self.assertEqual(read(old, "frost_ovl_pool"), read(new, "frost_ovl_pool"), route)
            for name in names:
                self.assertEqual(read(old, name), read(new, name), (route, name))
        for target in (old, new):
            word(target, "frost_ovl_defer", 0)
        for route in routes[:72:3]:
            for target in (old, new):
                base = target.symbols["frost_chain"]["address"]
                for i, kind in enumerate(route):
                    target.uc.mem_write(base + stride * i, struct.pack("<I", kind))
                if target is new:
                    new.uc.mem_write(placed, bytes(8))
                call(target, "frost_ovl_load", base)
            for name in names + ["frost_ovl_pool"]:
                self.assertEqual(read(old, name), read(new, name), (route, name))
        word(new, "frost_ovl_defer", 1)
        # Copy calls still use the unchanged original descriptor table; loader
        # reads are checked separately below with copying deferred.
        table_reads = []
        hook = new.uc.hook_add(new.unicorn.UC_HOOK_MEM_READ,
                               lambda _u, _a, address, _s, _v, _c: table_reads.append(address),
                               begin=table["address"], end=table["address"] + table["size"] - 1)
        new.uc.mem_write(new.symbols["frost_ovl_loaded_inv"]["address"], bytes(8))
        call(new, "frost_ovl_load", chain)
        call(new, "frost_ovl_copy_step", 0)
        new.uc.hook_del(hook)
        self.assertEqual(table_reads, [], "deferred planning must not read flash descriptors")


@unittest.skipUnless(os.environ.get("FROST_PLANNER_ELF"), "set FROST_PLANNER_ELF")
class OverlayKeepTest(unittest.TestCase):
    """Route changes copy only modules that are not already intact in the pool."""

    def test_route_changes_keep_modules_in_place(self):
        from emulate_gp5_startup import Target

        t = Target(os.environ["FROST_PLANNER_ELF"])
        self.assertTrue(t.boot()["reached_audio_poll"])
        sym = t.symbols

        def read(name, size=None, offset=0):
            return bytes(t.uc.mem_read(sym[name]["address"] + offset, size or sym[name]["size"]))

        def call(name, *args):
            result = t.call(name, *args)
            self.assertTrue(result["returned"], result)
            return result["r0"]

        rows = list(struct.iter_unpack("<IIII", read("frost_ovl_modules")))
        count, effects = len(rows), sym["frost_load_cost"]["size"] // 4
        cache = sym["frost_ovl_plan_cache"]["address"]
        placed_at = cache + align(align(16 * count + effects, 4) + 4, 8)
        pool, pool2, pool_size = sym["frost_ovl_pool"]["address"], sym["frost_ovl_pool2"]["address"], None
        for line in (Path(__file__).resolve().parents[1] / "firmware/dsp/firmware.h").read_text().splitlines():
            if line.startswith("#define FROST_OVL_POOL "):
                pool_size = int(line.split()[2].rstrip("u"))
            if line.startswith("#define FROST_OVL_POOL2 "):
                pool2_size = int(line.split()[2].rstrip("u"))
        total_size = pool_size + pool2_size

        def address_of(offset):   # offsets run on from the first pool into the second
            return pool + offset if offset < pool_size else pool2 + offset - pool_size

        def fits(sizes):
            first = {0}
            for size in sizes:
                first |= {used + size for used in first if used + size <= pool_size}
            return any(sum(sizes) - used <= pool2_size for used in first)

        module_of = {kind: i for i, (kind, *_rest) in enumerate(rows)}
        src = (Path(__file__).resolve().parents[1] / "engine/metadata.h").read_text()
        body = re.sub(r"/\*.*?\*/", "", src[src.index("enum { FROST_GAIN"):src.index("FROST_EFFECTS")], flags=re.S)
        names = re.findall(r"FROST_([A-Z0-9_]+)", body)
        deluxe, last_amp = names.index("DELUXE"), names.index("5150")
        chain = sym["frost_chain"]["address"]
        defaults = (0, 1, 2, 3, 255, 255, 255, 255, 255)
        stride = [s for s in range(4, 2048, 4)
                  if tuple(struct.unpack("<I", t.uc.mem_read(chain + s * i, 4))[0] for i in range(9)) == defaults][0]
        kernels = sym["frost_ovl_kernel"]["address"]
        copied = []
        hook = t.uc.hook_add(t.unicorn.UC_HOOK_MEM_WRITE,
                             lambda _u, _a, address, size, _v, _c: copied.append(size),
                             begin=pool, end=pool + pool_size - 1)
        hook2 = t.uc.hook_add(t.unicorn.UC_HOOK_MEM_WRITE,
                              lambda _u, _a, address, size, _v, _c: copied.append(size),
                              begin=pool2, end=pool2 + pool2_size - 1)
        second = 0

        def module_set(route):   # frost_ovl_type: amp heads share the DELUXE module
            kinds = {deluxe if deluxe <= k <= last_amp else k for k in route if k < effects}
            return {module_of[k] for k in kinds if k in module_of}

        def state():
            raw = bytes(t.uc.mem_read(placed_at, 16 + 2 * count))
            placed, mask = struct.unpack_from("<QQ", raw)
            return placed, mask, struct.unpack_from("<%dH" % count, raw, 16)

        rng = random.Random(0x0b1e)
        choices = list(range(effects)) + [255] * 12
        route = [255] * 9
        sizes = [(end - start + 7) & ~7 for _k, start, end, _e in rows]
        loads = kept = 0
        for step in range(1500):
            r = rng.random()
            if r < 0.6:      # one slot changes type (a live route edit)
                route = list(route)
                route[rng.randrange(9)] = rng.choice(choices)
            elif r < 0.75:   # same types, new order
                route = rng.sample(route, 9)
            else:            # preset-like: a new route
                route = rng.choices(choices, k=9)
            before = state()[0]
            overflows = struct.unpack("<I", read("frost_ovl_overflows"))[0]
            for i, kind in enumerate(route):
                t.uc.mem_write(chain + stride * i, struct.pack("<I", kind))
            t.uc.mem_write(sym["frost_ovl_defer"]["address"], struct.pack("<I", 1))
            copied.clear()
            t.uc.mem_write(placed_at + 8, bytes(8))   # copy_mask: an unchanged set returns early
            call("frost_ovl_load", chain)
            while call("frost_ovl_copy_step", rng.choice((4, 7, 512, 2048))):
                pass
            call("frost_ovl_copy_step", 0)
            placed, mask, at = state()
            got = [m for m in range(count) if placed >> m & 1]
            # placed modules are intact, inside the pool and do not overlap
            spans = sorted((at[m], at[m] + sizes[m], m) for m in got if sizes[m])
            for (b0, e0, m0), (b1, e1, m1) in zip(spans, spans[1:]):
                self.assertLessEqual(e0, b1, (step, m0, m1))
            for b, e, m in spans:
                self.assertLessEqual(e, pool_size if b < pool_size else total_size)   # never across the two
                second += b >= pool_size
                _k, start, end, _e = rows[m]
                self.assertEqual(bytes(t.uc.mem_read(address_of(b), end - start)),
                                 bytes(t.uc.mem_read(start, end - start)), (step, m))
            # every module kernel the chain needs points at its intact copy
            for m in got:
                kind, start, end, entry = rows[m]
                k = struct.unpack("<I", t.uc.mem_read(kernels + 4 * kind, 4))[0]
                want_kernel = address_of(at[m]) + (entry - start)
                if k:
                    self.assertEqual(k, want_kernel, (step, m))
            want = module_set(route)
            if fits([sizes[m] for m in want]):   # admissible: everything loads
                self.assertEqual(struct.unpack("<I", read("frost_ovl_overflows"))[0], overflows, step)
                self.assertTrue(all(placed >> m & 1 for m in want), step)
            # exactly the copied modules' bytes were written
            self.assertEqual(sum(copied), sum(rows[m][2] - rows[m][1] for m in range(count) if mask >> m & 1), step)
            if mask & before & placed:   # re-copying an intact module only in the packed fallback
                self.assertEqual(mask, placed, step)
                pos = [0, pool_size]   # each pool packed from its start, in module order
                for m in range(count):
                    if placed >> m & 1:
                        self.assertEqual(at[m], pos[at[m] >= pool_size], step)
                        pos[at[m] >= pool_size] += sizes[m]
            else:
                kept += 1
            loads += 1
        t.uc.hook_del(hook)
        t.uc.hook_del(hook2)
        self.assertEqual(loads, 1500)
        self.assertGreater(second, 50)   # the second pool was used
        self.assertGreater(kept, 1000)   # most route changes copy only new modules


if __name__ == "__main__":
    unittest.main()
