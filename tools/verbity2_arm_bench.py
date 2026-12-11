"""ARM emulator cost of VERBITY2 against TAPE (same tree), per 64-sample block.

Compiles tools/verbity2_arm_bench.c with the firmware's arm-none-eabi-gcc flags,
runs both settled block entries in the Unicorn Cortex-M4 emulator and prints
instructions per block (mean, p99, max over chord/attack input) plus the
overlay module sizes. EMULATOR INSTRUCTION COUNTS, not pedal cycles: the
pedal's slot-load meter decides; TAPE's measured pedal cost
(engine/load_budget.h) scales them.

  <emu python> tools/verbity2_arm_bench.py --toolchain <dir with arm-none-eabi-gcc> [--json out.json]
"""
import argparse,json,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import pitch_arm_bench as pab

SETTINGS=[('TAPE default',0,(350.,40.,30.,35.,40.,30.,0.)),('TAPE long, full',0,(800.,100.,100.,100.,100.,100.,0.)),
          ('VERBITY2 HQ default',1,(50.,50.,50.,35.,0.,0.)),('VERBITY2 HQ full',1,(100.,100.,100.,100.,0.,0.)),('VERBITY2 HQ stereo',2,(50.,50.,50.,35.,0.,0.)),
          ('VERBITY2 HQ small dark',1,(0.,0.,0.,100.,0.,0.)),('VERBITY2 HQ max',1,(100.,100.,100.,100.,0.,0.)),
          ('VERBITY2 STD default',1,(50.,50.,50.,35.,0.,1.)),('VERBITY2 STD full',1,(100.,100.,100.,100.,0.,1.)),('VERBITY2 STD stereo',2,(50.,50.,50.,35.,0.,1.))]
def compile_tree(tc,out,defs=()):
    out.mkdir(parents=True,exist_ok=True);(out/'bench.ld').write_text(pab.LD);defs=['-D'+d for d in defs]
    bench=pab.wsl_path(ROOT/'tools/verbity2_arm_bench.c');inc=pab.wsl_path(ROOT)
    pab.tool(tc,'arm-none-eabi-gcc',pab.FLAGS+defs+['-I'+inc,'-c',bench,'-o',pab.wsl_path(out/'bench.o')])
    pab.tool(tc,'arm-none-eabi-gcc',pab.FLAGS+defs+['-I'+inc,'-T',pab.wsl_path(out/'bench.ld'),bench,'-lgcc','-o',pab.wsl_path(out/'bench.elf')])
    sizes={}
    for line in pab.tool(tc,'arm-none-eabi-objdump',['-h',pab.wsl_path(out/'bench.o')]).splitlines():
        f=line.split()
        if len(f)>3 and f[1].startswith('.ovl.'):
            m=f[1][5:].split('.')[0];sizes[m]=sizes.get(m,0)+int(f[2],16)
    return out/'bench.elf',sizes
def measure(elf,blocks=1400):
    e=pab.Emu(elf);res={}
    for name,k,p in SETTINGS:
        e.u.mem_write(e.sym['bench_p'],struct.pack('<8f',*(list(p)+[0.]*8)[:8]));e.call('bench_reset',k)
        counts=[(e.call('bench_fill',0 if b<20 else 2),e.call('bench_block',k))[1] for b in range(blocks)]
        s=counts[40:];res[name]=dict(mean=round(sum(s)/len(s)),p99=sorted(s)[int(.99*len(s))],max=max(s))
    return res
def main():
    a=argparse.ArgumentParser(description=__doc__,formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--toolchain',required=True);a.add_argument('--json')
    a.add_argument('--define',action='append',default=[],help='extra -D for the bench build (e.g. VB_STD_G=5u)');o=a.parse_args()
    elf,sizes=compile_tree(o.toolchain,ROOT/'build/verbity2/arm',o.define);r=measure(elf)
    for name,_,_ in SETTINGS:print('%-20s instructions/block mean %6d  p99 %6d  max %6d'%(name,r[name]['mean'],r[name]['p99'],r[name]['max']))
    t=r['TAPE default']['max']
    print('VERBITY2 HQ/TAPE max ratio %.3f'%(r['VERBITY2 HQ default']['max']/t))
    print('VERBITY2 STD/HQ max ratio %.3f'%(r['VERBITY2 STD default']['max']/r['VERBITY2 HQ default']['max']))
    for m in sorted(sizes):print('overlay %-8s %5d bytes'%(m,sizes[m]))
    if o.json:Path(o.json).write_text(json.dumps(dict(blocks=r,overlay_bytes=sizes),indent=1))
if __name__=='__main__':main()
