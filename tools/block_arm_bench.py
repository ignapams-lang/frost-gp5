"""ARM emulator cost of ACOUST, FACE, VIBE, BIG PI, BBD and SPRING: working tree vs a Git revision.

Compiles tools/block_arm_bench.c with the firmware's flags for both trees and runs 64-sample blocks in
the Unicorn Cortex-M4 emulator. Prints instructions a block and an estimate that adds 13 cycles for
each VDIV/VSQRT (14 cycles on the M4, one instruction). EMULATOR NUMBERS, not pedal cycles.

  <emu python> tools/block_arm_bench.py --toolchain <dir with arm-none-eabi-gcc> [--base <rev or folder>]
"""
import argparse,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import pitch_arm_bench as pab
SETTINGS=[('TAPE',0,(350.,40.,30.,35.,40.,30.,0.,0.)),
  ('ACOUST',1,(50.,60.,0.,100.,50.)),('ACOUST enhance',1,(100.,100.,3.,100.,50.)),('ACOUST piezo',1,(50.,60.,2.,100.,50.)),
  ('FACE',2,(60.,50.,50.)),('FACE full',2,(100.,50.,100.)),
  ('VIBE',3,(1.5,70.,0.,50.)),('VIBE fast',3,(10.,100.,1.,50.)),
  ('BIG PI',4,(60.,50.,50.)),('BIG PI full',4,(100.,100.,50.)),
  ('BBD',5,(150.,50.,40.,0.)),('BBD full',5,(300.,100.,100.,0.)),
  ('SPRING',6,(40.,20.,60.,0.)),('SPRING full',6,(100.,100.,100.,0.))]
class Emu(pab.Emu):
    """Also counts VDIV.F32 / VSQRT.F32."""
    def __init__(s,path):
        s.d=0;s.kind={};super().__init__(path)
    def _count(s,uc,a,size,ud):
        s.n+=1
        k=s.kind.get(a)
        if k is None:
            k=0
            if size==4:
                h,l=struct.unpack('<HH',uc.mem_read(a,4))
                if (h&0xffb0)==0xee80 and (l&0x0f50)==0x0a00:k=1
                elif (h&0xffbf)==0xeeb1 and (l&0x0fd0)==0x0ac0:k=1
            s.kind[a]=k
        s.d+=k
def compile_tree(tc,src,out):
    out.mkdir(parents=True,exist_ok=True);(out/'bench.ld').write_text(pab.LD)
    bench=pab.wsl_path(ROOT/'tools/block_arm_bench.c')
    f=pab.FLAGS+['-I'+pab.wsl_path(src)]+(['-DBENCH_BLOCKS'] if 'frost_acoustic_block' in (src/'effects/acoustic/acoustic.h').read_text() else [])
    pab.tool(tc,'arm-none-eabi-gcc',f+['-c',bench,'-o',pab.wsl_path(out/'bench.o')])
    pab.tool(tc,'arm-none-eabi-gcc',f+['-T',pab.wsl_path(out/'bench.ld'),bench,'-lgcc','-o',pab.wsl_path(out/'bench.elf')])
    sizes={}
    for line in pab.tool(tc,'arm-none-eabi-objdump',['-h',pab.wsl_path(out/'bench.o')]).splitlines():
        w=line.split()
        if len(w)>3 and w[1].startswith('.ovl.'):m=w[1][5:].split('.')[0];sizes[m]=sizes.get(m,0)+int(w[2],16)
    return out/'bench.elf',sizes
def measure(elf,blocks):
    e=Emu(elf);res={}
    for name,k,p in SETTINGS:
        e.u.mem_write(e.sym['bench_p'],struct.pack('<12f',*(list(p)+[0.]*12)[:12]));e.call('bench_reset',k);n=[];c=[]
        for b in range(blocks):
            e.call('bench_fill',0 if b<20 else 2);e.d=0;i=e.call('bench_block',k);n.append(i);c.append(i+13*e.d)
        res[name]=(round(sum(n[40:])/len(n[40:])),max(n[40:]),round(sum(c[40:])/len(c[40:])),max(c[40:]))
    return res
def main():
    a=argparse.ArgumentParser(description=__doc__,formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--toolchain',required=True);a.add_argument('--base',default='HEAD');a.add_argument('--blocks',type=int,default=700);o=a.parse_args()
    base=Path(o.base)
    if not base.is_dir():
        from pitch_harness import export_tree
        base=export_tree(o.base,ROOT/'build/block/base-src')
    r={}
    for tag,src in (('base',base),('work',ROOT)):
        elf,sizes=compile_tree(o.toolchain,src,ROOT/'build/block'/tag);r[tag]=(measure(elf,o.blocks),sizes)
    for n,_,_ in SETTINGS:
        b,w=r['base'][0][n],r['work'][0][n]
        print('%-15s instr max %6d -> %6d   est. cycles mean %6d -> %6d  max %6d -> %6d (%+.0f%%)'%(n,b[1],w[1],b[2],w[2],b[3],w[3],100.*(w[3]/b[3]-1)))
    for m in ('acoustic','vintage_fuzz','univibe','muff','dm2'):print('overlay %-13s %5d -> %5d bytes'%(m,r['base'][1].get(m,0),r['work'][1].get(m,0)))
if __name__=='__main__':main()
