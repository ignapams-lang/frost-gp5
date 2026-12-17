"""Regenerate web/effects.json from the firmware control catalog (run after adding or changing an effect)."""
import ctypes as ct,os,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tools'))
from host import build
lib=ct.CDLL(str(build(ROOT/('build/export_effects'+('.dll' if os.name=='nt' else '.so')),ROOT/'tools/export_effects.c',flags=['-Wno-unused-function'])))
out=ROOT/'web/effects.json'
if not lib.export_effects(str(out).encode()):raise SystemExit('could not write '+str(out))
# The code each effect takes of the pedal's effect memory, from the last image (tools/overlay_bytes.py): [module, bytes].
# Types that share a module count its code (firmware.h frost_ovl_type): the amp heads, DELUXE's. Since 2026-12-17
# BASSAMP, SUBOCT, BASSWAH and EXCITER have their own modules (tests/test_catalog_sizes.py checks this against firmware.h).
import json,re
sizes=json.loads((ROOT/'tools/overlay_bytes.json').read_text(encoding='utf-8'))
def code(m):
    t=int(m.group(2));module=45 if 45<=t<=48 else 49 if 49<=t<=51 else t;n=sizes['bytes'].get(str(module))
    return m.group(1)+(f', "code": [{module}, {n}]' if n else '')+m.group(3)
pool2=f'\n "codePool2": {sizes["pool2"]},' if 'pool2' in sizes else ''   # a firmware with the second effect memory
text=re.sub(r'(?m)^(  "(\d+)": .*?)(, "params": \[)',code,out.read_text()).replace('\n "effects": {',f'\n "codePool": {sizes["pool"]},{pool2}\n "effects": {{',1)
out.write_text(text)
d=json.loads(text);print('wrote',out,len(d['effects']),'effects')
