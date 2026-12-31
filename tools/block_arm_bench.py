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
  ('SPRING',6,(40.,20.,60.,0.,50.)),('SPRING full',6,(100.,100.,100.,0.,100.)),
  ('HLPF',7,(80.,0.71,18000.,0.71,0.,0.)),('HLPF 12dB',7,(200.,0.71,6000.,0.71,1.,1.)),
  ('GAIN',8,(6.,1.)),('GAIN cut',8,(-12.,0.)),
  ]+[('RAT '+m,9,(d,50.,50.,float(i))) for d in (50.,100.) for i,m in enumerate(('STD %d'%d,'TURBO %d'%d,'DIRTY %d'%d))]+[
  ('BREAK '+m,10,(d,50.,50.,float(i))) for d in (40.,100.) for i,m in enumerate(('OD %d'%d,'BOOST %d'%d,'DIST %d'%d))]+[
  ('CLEAR '+m,11,(d,60.,65.,50.,float(i))) for d in (40.,100.) for i,m in enumerate(('CLEAR %d'%d,'ASYM %d'%d,'RAY %d'%d))]+[
  ('DEESS '+m,12,(50.,100.,100.,float(i))) for i,m in enumerate(('SPLIT','WIDE'))]+[
  ('EXCITE '+m,13,(55.,d,100.,float(i))) for d in (40.,100.) for i,m in enumerate(('AIR %d'%d,'CRISP %d'%d))]+[
  ('STUTTER off',14,(0.,55.,50.,15.,0.,2.)),('STUTTER on',14,(1.,100.,50.,0.,1.,2.)),
  ('TAPESTOP off',15,(0.,1200.,300.,60.,0.,2.)),('TAPESTOP vinyl',15,(1.,1200.,300.,100.,0.,2.)),('TAPESTOP linear',15,(1.,1200.,300.,100.,1.,2.)),
  ('GLITCH off',16,(0.,45.,50.,0.,100.,2.)),('GLITCH on',16,(1.,45.,50.,0.,100.,2.)),('GLITCH 2x slip',16,(1.,8.,100.,100.,100.,2.)),
  ('FRACTURE off',17,(40.,0.,50.,60.,100.,50.)),('FRACTURE 4',17,(100.,4.,20.,100.,100.,50.)),('FRACTURE 2',17,(70.,2.,50.,60.,100.,50.)),
  ('AUTOPAN',18,(0.5,100.,0.,100.)),('AUTOPAN fast',18,(10.,100.,50.,100.))]+[
  ('RICOCHET off',19,(1.,35.,25.,100.,0.,2.)),('RICOCHET on',19,(4.,1500.,25.,50.,1.,2.)),
  ('FILTRAMP off',20,(85.,65.,35.,0.,0.,2.)),('FILTRAMP on',20,(100.,100.,1200.,0.,1.,2.)),
  ('HAVOC off',21,(55.,60.,45.,55.,0.,2.)),('HAVOC on',21,(20.,100.,100.,100.,1.,2.)),
  ('PITCHDLY short',22,(0.,60.,50.,50.,86.,50.)),('PITCHDLY rev',22,(0.,90.,50.,100.,0.,50.)),('PITCHDLY long',22,(100.,70.,50.,50.,24.,50.)),
  ('BASSDRV',23,(50.,50.,50.,50.,50.,50.)),('BASSDRV full',23,(100.,100.,100.,100.,100.,100.)),
  ('FREQOUT',24,(50.,40.,2.,0.)),('FREQOUT full',24,(100.,0.,6.,1.)),('FREQOUT sub',24,(100.,100.,0.,0.)),
  ('POINT',25,(40.,30.,50.)),('POINT full',25,(100.,100.,100.)),('POINT neg',25,(-100.,0.,50.)),
  ('GATELOPE',26,(15.,60.,50.,0.,100.)),('GATELOPE full',26,(100.,100.,100.,100.,50.)),
  ('POWERSAG',27,(30.,100.,50.)),('POWERSAG full',27,(100.,-100.,100.)),
  ('FORMANT',28,(75.,25.,250.,50.,0.,2.,0.,0.,100.,50.)),('FORMANT on',28,(75.,25.,10.,100.,1.,2.,12.,0.,100.,50.)),('FORMANT touch',28,(0.,100.,10.,100.,0.,2.,12.,2.,100.,50.)),
  ('NASTY',29,(12.,0.,25.,50.,50.,50.)),('NASTY full',29,(-12.,100.,100.,100.,100.,100.)),('NASTY grind0',29,(7.,-100.,0.,100.,100.,50.)),
  ('ENSEMBLE',30,(50.,67.,50.)),('ENSEMBLE full',30,(100.,100.,100.)),
  ('FLUTTER',31,(50.,50.,100.)),('FLUTTER full',31,(100.,100.,100.)),
  ('STEPS',32,(2.,7.,2.,30.,60.,60.,20.,0.,100.)),('STEPS random bp',32,(2.,10.,5.,50.,100.,100.,0.,1.,100.)),
  ('SYNTH saw',33,(1.,2.,30.,50.,60.,40.,0.,100.,50.)),('SYNTH pulse glide',33,(2.,3.,60.,100.,100.,100.,100.,100.,50.)),('SYNTH sqr div',33,(0.,0.,30.,50.,60.,40.,0.,100.,50.)),
  ('WHAMMY oct up',34,(4.,100.,0.,0.,100.,50.)),('WHAMMY oct down',34,(0.,100.,0.,0.,100.,50.)),('WHAMMY 2oct up',34,(5.,100.,0.,0.,100.,50.)),
  ('GRAIN eco',35,(300.,80.,1.,1.,0.,20.,30.,0.,50.)),('GRAIN hq 3 grains',35,(300.,80.,2.,3.,50.,100.,90.,1.,50.)),
  ('PAD auto sweep',36,(0.,25.,40.,65.,60.,1.,1.,1.,100.,60.)),
  ('HARMNY 3rd up',37,(0.,0.,0.,50.,50.,50.)),('HARMNY oct up',37,(0.,0.,3.,50.,100.,50.)),
  ('BASSEQ bands',38,(6.,-3.,-4.5,2.,3.,4.,-6.,0.))]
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
        print('%-15s instr max %6d -> %6d   est. cycles mean %6d -> %6d  max %6d -> %6d (%+.0f%%)'%(n,b[1],w[1],b[2],w[2],b[3],w[3],100.*(w[3]/b[3]-1) if b[3] else 0.))
    for m in ('acoustic','vintage_fuzz','univibe','muff','dm2','rat','bb','timmy','deess','exciter','bass','bassamp','suboct','basswah','stutter','tapestop','glitch','fracture','autopan','ricochet','filtramp','havoc','pitchdly','bassdrv','freqout','point','gatelope','powersag'):print('overlay %-13s %5d -> %5d bytes'%(m,r['base'][1].get(m,0),r['work'][1].get(m,0)))
if __name__=='__main__':main()
