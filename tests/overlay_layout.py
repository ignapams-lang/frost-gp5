"""Where the linked firmware keeps its overlay tables, for the emulator tests (test_overlay_planner, test_overlay_admission).

Reads both layouts: the compact one (2026-12-14: FrostOvlRow, masks in 32-bit words) and the one before it, so a new
build can be compared with an earlier one.
"""
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / "firmware/dsp/firmware.h").read_text(encoding="utf-8")


def align(value, unit):
    return (value + unit - 1) // unit * unit


def define(name, default):
    for file in ("firmware/dsp/firmware.h", "engine/metadata.h"):
        found = re.search(r"#define %s (\d+)u?\b" % name, (ROOT / file).read_text(encoding="utf-8"))
        if found:
            return int(found.group(1))
    return default


def ring_parts():
    """2026-12-20: the types with a ring part (firmware.h FROST_OVL_RING_MODULES), as names; their rows follow every
    type's own module. Empty for a source without ring parts."""
    found = re.search(r"#define FROST_OVL_RING_MODULES\(M\)[^\n]*", SOURCE)
    return re.findall(r"M\(\w+,FROST_(\w+),", found.group(0)) if found else []


def own_rows(rows):
    """The rows of every type's own module: all but the ring parts at the end (a build without them: all)."""
    count = len(ring_parts())
    return rows[:len(rows) - count] if count and len(rows) > count else rows


class Layout:
    """Addresses and sizes inside frost_ovl_plan_cache (and the loaded set) of one emulated ELF."""

    def __init__(self, target):
        self.target, sym = target, target.symbols
        self.rows = list(struct.iter_unpack("<IIII", self.read("frost_ovl_modules")))   # type, start, end, entry
        self.effects = sym["frost_load_cost"]["size"] // 4
        cache, count = sym["frost_ovl_plan_cache"]["address"], len(self.rows)
        self.compact = "frost_ovl_units" not in sym
        if self.compact:
            capacity = sym["frost_ovl_kernel"]["size"] // 4
            self.index = cache
            self.modules = cache + align(capacity, 2)
            if capacity == self.effects:
                modules = count
            else:
                # Each build has its own row capacity (80 until 2026-12-16, then 108), so this source's define can be
                # wrong for an older ELF. After boot, `first` (just after the rows) holds the module count: use the
                # capacity whose `first` does (its low 16 bits: 32 bits before 2026-12-21). Read before any route load.
                modules = next((c for c in dict.fromkeys((define("FROST_MODULE_CAPACITY", count), 108, 80, count)) if c >= count
                                and struct.unpack("<H", self.mem(align(self.modules + 8 * c, 4), 2))[0] == count), None)
                if modules is None:
                    raise ValueError("cannot tell the module capacity of this build")
            self.mask_bytes = 4 * define("FROST_OVL_MASK_WORDS", 2)
            first = align(self.modules + 8 * modules, 4)
            self.placed = first + 4 if self.mask_bytes > 8 else align(first + 4, 8)
        else:
            self.modules, self.index, self.mask_bytes = cache, cache + 16 * count, 8
            self.placed = align(align(self.index + self.effects, 4) + 4, 8)
        self.copy_mask = self.placed + self.mask_bytes
        # the loaded set's upper half follows copy_mask when a mask is wider than 64 bits
        self.loaded_high = self.copy_mask + self.mask_bytes if self.mask_bytes > 8 else None
        self.at = self.copy_mask + self.mask_bytes + (self.mask_bytes - 8 if self.loaded_high else 0)

    def read(self, name):
        s = self.target.symbols[name]
        return self.mem(s["address"], s["size"])

    def mem(self, address, size):
        return bytes(self.target.uc.mem_read(address, size))

    def cached_rows(self):
        """The RAM copy as (type, start, room in a pool, entry offset)."""
        raw = self.mem(self.modules, (8 if self.compact else 16) * len(self.rows))
        if self.compact:
            return [(kind, start * 8, size, entry) for start, size, entry, kind, _ in struct.iter_unpack("<HHHBB", raw)]
        return [(kind, start, align(end - start, 8), entry - start) for kind, start, end, entry in struct.iter_unpack("<IIII", raw)]

    def expected_rows(self):
        return [(kind, start, align(end - start, 8), entry - start) for kind, start, end, entry in self.rows]

    def mask(self, address):
        return int.from_bytes(self.mem(address, self.mask_bytes), "little")

    def clear_placed(self):
        self.target.uc.mem_write(self.placed, bytes(self.mask_bytes))

    def clear_copy_mask(self):
        self.target.uc.mem_write(self.copy_mask, bytes(self.mask_bytes))

    def loaded(self):
        """The loaded set (kept inverted), one bit per module."""
        raw = self.read("frost_ovl_loaded_inv") + (self.mem(self.loaded_high, self.mask_bytes - 8) if self.loaded_high else b"")
        return ~int.from_bytes(raw, "little") & (1 << 8 * len(raw)) - 1

    def forget_loaded(self):
        s = self.target.symbols["frost_ovl_loaded_inv"]
        self.target.uc.mem_write(s["address"], bytes(8))
        if self.loaded_high:
            self.target.uc.mem_write(self.loaded_high, bytes(self.mask_bytes - 8))
