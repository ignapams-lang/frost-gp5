"""The website's catalog (web/effects.json) and the overlay sizes it copies (tools/overlay_bytes.json) agree with the
firmware sources: every effect has a DSP cost, every effect whose code is an overlay module has its code size, and the
size file lists exactly the modules of firmware/dsp/firmware.h FROST_OVL_MODULES. On 2026-12-16 the size file still
had 65 modules against the image's 81, and FILTRAMP and 105-108 had no code size, so the website admitted chains
without counting their memory. This test does not build: a size that is stale but present passes. The firmware CI
job regenerates both files from the image it built and fails if they differ (.github/workflows/firmware.yml)."""
import json
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def enum_ids():
    ids = {}
    for body in re.findall(r'enum[^{;]*\{([^}]*)\}', (ROOT / 'engine/metadata.h').read_text(encoding='utf-8')):
        value = -1
        for item in re.sub(r'/\*.*?\*/', '', body, flags=re.S).split(','):
            name, _, given = (x.strip() for x in item.partition('='))
            if not name:
                continue
            value = value + 1 if not given else int(given.rstrip('u'), 0) if given[0].isdigit() else ids[given]
            ids.setdefault(name, value)
    return ids


class CatalogSizesTest(unittest.TestCase):
    def setUp(self):
        self.catalog = json.loads((ROOT / 'web/effects.json').read_text(encoding='utf-8'))['effects']
        self.sizes = json.loads((ROOT / 'tools/overlay_bytes.json').read_text(encoding='utf-8'))
        source = (ROOT / 'firmware/dsp/firmware.h').read_text(encoding='utf-8')
        block = re.search(r'#define FROST_OVL_MODULES\(M\)(?:[^\n]*\\\n)+[^\n]*', source).group(0)
        ids = enum_ids()
        self.modules = [ids[n] for n in re.findall(r'M\(\w+,(FROST_\w+),', block)]
        self.amp_heads = range(ids['FROST_DELUXE'], ids['FROST_5150'] + 1)   # frost_ovl_type: clean ones DELUXE's module,
        self.lead = ids['FROST_JCM800']   # the lead ones (JCM800 on) JCM800's (ampleads, 2026-12-17)

    def module_of(self, kind):
        if kind in self.amp_heads:
            return self.lead if kind >= self.lead and self.lead in self.modules else self.amp_heads[0]
        return kind

    def test_every_effect_has_a_cost(self):
        missing = [v['short'] for v in self.catalog.values() if not v.get('load')]
        self.assertEqual(missing, [], 'effects without a load_budget.h cost in web/effects.json')

    def test_size_file_lists_the_modules(self):
        self.assertEqual(sorted(int(k) for k in self.sizes['bytes']), sorted(self.modules),
                         'tools/overlay_bytes.json is from another module table: run tools/overlay_bytes.py on a new image')
        self.assertTrue(all(n > 0 and n % 8 == 0 for n in self.sizes['bytes'].values()))

    def test_every_overlay_effect_has_its_code_size(self):
        for key, effect in self.catalog.items():
            kind = int(key)
            module = self.module_of(kind)
            with self.subTest(effect=effect['short']):
                if module in self.modules:
                    self.assertEqual(effect.get('code'), [module, self.sizes['bytes'][str(module)]],
                                     'run tools/export_effects.py after tools/overlay_bytes.py')
                else:
                    self.assertNotIn('code', effect)   # resident code takes nothing of the pool


if __name__ == '__main__':
    unittest.main()
