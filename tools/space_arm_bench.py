"""ARM emulator cost of SPACE (RV-6, int16 storage) by MODE, working tree vs a Git revision.

Compiles tools/space_arm_bench.c with the firmware's arm-none-eabi-gcc flags for both trees,
runs frost_16_rv6_block on 64-sample blocks in the Unicorn Cortex-M4 emulator (as
tools/pitch_arm_bench.py) and prints instructions per block (mean, p99, max over chord/attack
input). EMULATOR INSTRUCTION COUNTS, not pedal cycles: the pedal's slot-load meter decides.

  <emu python> tools/space_arm_bench.py --toolchain <dir with arm-none-eabi-gcc> [--base HEAD] [--json out.json]
"""
import argparse,json,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import pitch_arm_bench as pab

# p: MIX, TONE, TIME, MODE, TAIL, PREDELAY, then the output mode (1 stereo)
SETTINGS=[(m+s,(50.,50.,50.,float(i),0.,d,o)) for i,m in enumerate(('ROOM','HALL','PLATE','MOD'))
          for s,d,o in (('',0.,0),(' pre',30.,0),(' stereo',0.,1),(' pre stereo',30.,1))]
def compile_tree(tc,src,out):
    out.mkdir(parents=True,exist_ok=True);(out/'bench.ld').write_text(pab.LD)
    bench=pab.wsl_path(ROOT/'tools/space_arm_bench.c');inc=pab.wsl_path(src)
    pab.tool(tc,'arm-none-eabi-gcc',pab.FLAGS+['-I'+inc,'-T',pab.wsl_path(out/'bench.ld'),bench,'-lgcc','-o',pab.wsl_path(out/'bench.elf')])
    return out/'bench.elf'
def measure(elf,blocks=1400):
    e=pab.Emu(elf);res={}
    for name,p in SETTINGS:
        e.u.mem_write(e.sym['bench_p'],struct.pack('<11f',*p[:6],0.,0.,0.,0.,1.));e.u.mem_write(e.sym['frost_stereo_output'],struct.pack('<I',p[6]));e.call('bench_reset',0)
        counts=[(e.call('bench_fill',0 if b<20 else 2),e.call('bench_block',0))[1] for b in range(blocks)]
        s=counts[40:];res[name]=dict(mean=round(sum(s)/len(s)),p99=sorted(s)[int(.99*len(s))],max=max(s))
    return res
def main():
    a=argparse.ArgumentParser(description=__doc__,formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--toolchain',required=True);a.add_argument('--base',default='HEAD');a.add_argument('--json')
    o=a.parse_args()
    from pitch_harness import export_tree
    base=export_tree(o.base,ROOT/'build/space/base-src')
    out={}
    for tag,src in (('base',base),('work',ROOT)):
        out[tag]=measure(compile_tree(o.toolchain,src,ROOT/('build/space/arm-'+tag)))
    for name,_ in SETTINGS:
        b,w=out['base'][name],out['work'][name]
        print('%-16s instructions/block mean %6d -> %6d   p99 %6d -> %6d   max %6d -> %6d'%(name,b['mean'],w['mean'],b['p99'],w['p99'],b['max'],w['max']))
    if o.json:Path(o.json).write_text(json.dumps(out,indent=1))
if __name__=='__main__':main()
