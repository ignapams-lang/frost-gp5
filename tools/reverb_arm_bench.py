"""ARM emulator cost of the plain REVERB kernel, base revision vs working tree.

Compiles tools/reverb_arm_bench.c with the firmware's arm-none-eabi-gcc flags
for both trees, runs settled 64-sample blocks in the Unicorn Cortex-M4
emulator and prints instructions per block (mean, p99, max over chord/attack
input). These are EMULATOR INSTRUCTION COUNTS, not pedal cycles; the pedal's
slot-load meter decides (see engine/load_budget.h).

Needs unicorn and pyelftools, and the Linux ARM toolchain (run through WSL
on Windows). Usage:

  python3 tools/reverb_arm_bench.py --toolchain /usr/bin [--base HEAD] [--json out.json]
"""
import argparse,json,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import pitch_arm_bench as pab

SETTINGS=[('HQ default .75/.5/.25',(0.75,0.5,0.25,1.0)),('HQ long .9/.5/1',(0.9,0.5,1.0,1.0)),
          ('HQ max .95/0/1',(0.95,0.0,1.0,1.0)),('HQ decay0',(0.0,0.5,1.0,1.0)),
          ('STD default .75/.5/.25',(0.75,0.5,0.25,0.0)),('STD long .9/.5/1',(0.9,0.5,1.0,0.0)),
          ('STD max .95/0/1',(0.95,0.0,1.0,0.0)),('STD decay0',(0.0,0.5,1.0,0.0))]

def compile_tree(tc,src,out):
    out.mkdir(parents=True,exist_ok=True);(out/'bench.ld').write_text(pab.LD)
    bench=pab.wsl_path(ROOT/'tools/reverb_arm_bench.c');inc=pab.wsl_path(src)
    pab.tool(tc,'arm-none-eabi-gcc',pab.FLAGS+['-I'+inc,'-c',bench,'-o',pab.wsl_path(out/'bench.o')])
    pab.tool(tc,'arm-none-eabi-gcc',pab.FLAGS+['-I'+inc,'-T',pab.wsl_path(out/'bench.ld'),bench,'-lgcc','-o',pab.wsl_path(out/'bench.elf')])
    return out/'bench.elf'

def measure(elf,blocks=1400):
    e=pab.Emu(elf);res={}
    for name,p in SETTINGS:
        e.u.mem_write(e.sym['bench_p'],struct.pack('<4f',*list(p)))
        e.call('bench_reset',0)
        counts=[(e.call('bench_fill',0 if b<20 else 2),e.call('bench_block',0))[1] for b in range(blocks)]
        s=counts[40:];res[name]=dict(mean=round(sum(s)/len(s)),p99=sorted(s)[int(.99*len(s))],max=max(s))
    return res

def main():
    a=argparse.ArgumentParser(description=__doc__,formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--toolchain',required=True);a.add_argument('--base',default='HEAD');a.add_argument('--json');a.add_argument('--work-only',action='store_true')
    o=a.parse_args()
    tags=(('work',ROOT),) if o.work_only else None
    if tags is None:
        from pitch_harness import export_tree
        base=export_tree(o.base,ROOT/'build/reverb-bench/base-src')
        tags=(('base',base),('work',ROOT))
    out={}
    for tag,src in tags:
        elf=compile_tree(o.toolchain,src,ROOT/('build/reverb-bench/arm-'+tag))
        out[tag]=measure(elf)
        for name,_ in SETTINGS:
            r=out[tag][name];print('REVERB %-22s [%s] instructions/block mean %6d p99 %6d max %6d'%(name,tag,r['mean'],r['p99'],r['max']))
    if not o.work_only:
        for name,_ in SETTINGS:
            b,w=out['base'][name],out['work'][name]
            print('REVERB %-22s instructions/block mean %6d -> %6d   p99 %6d -> %6d   max %6d -> %6d'%(name,b['mean'],w['mean'],b['p99'],w['p99'],b['max'],w['max']))
    if o.json:Path(o.json).write_text(json.dumps(out,indent=1))

if __name__=='__main__':main()
