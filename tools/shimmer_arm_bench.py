"""ARM emulator cost of SHIMMER, REVERSE, LOFI, DUCKVERB, CLEARCOAT and DUALECHO against TAPE (same tree), per 64-sample block.

Compiles tools/shimmer_arm_bench.c with the firmware's arm-none-eabi-gcc flags, runs
both settled block entries in the Unicorn Cortex-M4 emulator (as tools/pitch_arm_bench.py)
and prints instructions per block (mean, p99, max over chord/attack input) plus the
overlay module sizes. EMULATOR INSTRUCTION COUNTS, not pedal cycles: the pedal's
slot-load meter decides; TAPE's measured pedal cost (engine/load_budget.h) scales them.

  <emu python> tools/shimmer_arm_bench.py --toolchain <dir with arm-none-eabi-gcc> [--json out.json]
"""
import argparse,json,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import pitch_arm_bench as pab

SETTINGS=[('TAPE default',0,(350.,40.,30.,35.,40.,30.,0.,0.)),('TAPE long, full',0,(800.,100.,100.,100.,100.,100.,0.,0.)),
          ('TAPE STD',0,(350.,40.,30.,35.,40.,30.,0.,1.)),('TAPE STD long, full',0,(800.,100.,100.,100.,100.,100.,0.,1.)),
          ('SHIMMER default',1,(60.,50.,35.,50.,80.,0.)),('SHIMMER full',1,(100.,100.,100.,100.,100.,0.)),('SHIMMER stereo',2,(60.,50.,35.,50.,80.,0.)),
          ('SHIMMER HQ',1,(60.,50.,35.,50.,80.,0.,1.)),('SHIMMER HQ full',1,(100.,100.,100.,100.,100.,0.,1.)),('SHIMMER HQ stereo',2,(60.,50.,35.,50.,80.,0.,1.)),
          ('REVERSE default',3,(400.,75.,50.,60.,0.)),('REVERSE long, full',3,(700.,100.,100.,100.,0.)),
          ('REVERSE HQ',3,(400.,75.,50.,60.,1.)),('REVERSE HQ long, full',3,(700.,100.,100.,100.,1.)),
          ('LOFI default',4,(55.,45.,45.,35.,70.,0.,0.)),('LOFI full',4,(100.,100.,100.,100.,100.,0.,0.)),('LOFI stereo',5,(55.,45.,45.,35.,70.,0.,0.)),('LOFI stereo full',5,(100.,100.,100.,100.,100.,0.,0.)),
          ('LOFI HQ',4,(55.,45.,45.,35.,70.,0.,1.)),('LOFI HQ full',4,(100.,100.,100.,100.,100.,0.,1.)),('LOFI HQ stereo',5,(55.,45.,45.,35.,70.,0.,1.)),('LOFI HQ stereo full',5,(100.,100.,100.,100.,100.,0.,1.)),
          ('DUCKVERB default',6,(60.,50.,70.,40.,40.,0.)),('DUCKVERB full',6,(100.,100.,100.,0.,100.,0.)),('DUCKVERB stereo',7,(60.,50.,70.,40.,40.,0.)),('DUCKVERB stereo full',7,(100.,100.,100.,0.,100.,0.)),
          ('CLEARCOAT STD sel 8',8,(8.,35.,0.,0.)),('CLEARCOAT STD sel 16',8,(16.,100.,0.,0.)),('CLEARCOAT STD sel 0',8,(0.,100.,0.,0.)),
          ('CLEARCOAT STD stereo sel 8',9,(8.,35.,0.,0.)),('CLEARCOAT STD stereo sel 16',9,(16.,100.,0.,0.)),('CLEARCOAT STD stereo sel 0',9,(0.,100.,0.,0.)),
          ('CLEARCOAT HQ sel 8',8,(8.,35.,0.,1.)),('CLEARCOAT HQ sel 16',8,(16.,100.,0.,1.)),('CLEARCOAT HQ sel 0',8,(0.,100.,0.,1.)),
          ('CLEARCOAT HQ stereo sel 8',9,(8.,35.,0.,1.)),('CLEARCOAT HQ stereo sel 16',9,(16.,100.,0.,1.)),('CLEARCOAT HQ stereo sel 0',9,(0.,100.,0.,1.)),
          ('CLIPPER tanh',10,(80.,60.,50.,0.)),('CLIPPER clip',10,(80.,60.,50.,1.)),('CLIPPER heavy',10,(100.,60.,50.,2.)),
          ('DOUBLER default',11,(40.,40.,50.,100.)),('DOUBLER loose',11,(100.,100.,50.,100.)),('DOUBLER stereo',12,(40.,40.,50.,100.)),('DOUBLER stereo loose',12,(100.,100.,50.,100.)),
          ('DUALECHO STD',13,(375.,500.,35.,35.,60.,35.,0.,0.)),('DUALECHO STD full',13,(1000.,990.,100.,100.,100.,100.,1.,0.)),
          ('DUALECHO STD stereo',14,(375.,500.,35.,35.,60.,35.,0.,0.)),('DUALECHO STD stereo full',14,(1000.,990.,100.,100.,100.,100.,1.,0.)),
          ('DUALECHO HQ',13,(375.,500.,35.,35.,60.,35.,0.,1.)),('DUALECHO HQ full',13,(500.,490.,100.,100.,100.,100.,1.,1.)),
          ('DUALECHO HQ stereo',14,(375.,500.,35.,35.,60.,35.,0.,1.)),('DUALECHO HQ stereo full',14,(500.,490.,100.,100.,100.,100.,1.,1.)),
          ('OCTAVIA default',15,(60.,70.,60.,50.)),('OCTAVIA full',15,(100.,100.,100.,100.)),('OCTAVIA low drive',15,(0.,50.,50.,50.)),
          ('SLICER default',16,(2.,2.,100.,25.,0.)),('SLICER fast',16,(3.,5.,100.,0.,100.)),('SLICER stereo',17,(2.,2.,100.,25.,100.)),('SLICER stereo fast',17,(3.,5.,100.,0.,100.)),
          ('OPTO default',18,(50.,6.,100.,20.)),('OPTO clean',18,(50.,6.,100.,0.)),('OPTO full',18,(100.,18.,50.,100.)),
          ('BASSAMP default',19,(50.,50.,50.,50.,50.,50.)),('BASSAMP EQ',19,(100.,100.,80.,30.,70.,60.)),('BASSAMP EQ moving',22,(100.,100.,80.,30.,70.,60.)),
          ('SUBOCT default',20,(100.,70.,0.,30.)),('SUBOCT full',20,(100.,100.,100.,100.)),
          ('BASSWAH default',21,(50.,200.,40.,150.,70.)),('BASSWAH full',21,(100.,600.,100.,40.,100.))]
def compile_tree(tc,out,defs=()):
    out.mkdir(parents=True,exist_ok=True);(out/'bench.ld').write_text(pab.LD);defs=['-D'+d for d in defs]
    bench=pab.wsl_path(ROOT/'tools/shimmer_arm_bench.c');inc=pab.wsl_path(ROOT)
    pab.tool(tc,'arm-none-eabi-gcc',pab.FLAGS+defs+['-I'+inc,'-c',bench,'-o',pab.wsl_path(out/'bench.o')])
    pab.tool(tc,'arm-none-eabi-gcc',pab.FLAGS+defs+['-I'+inc,'-T',pab.wsl_path(out/'bench.ld'),bench,'-lgcc','-o',pab.wsl_path(out/'bench.elf')])
    sizes={}
    for line in pab.tool(tc,'arm-none-eabi-objdump',['-h',pab.wsl_path(out/'bench.o')]).splitlines():
        f=line.split()
        if len(f)>3 and f[1].startswith('.ovl.'):
            m=f[1][5:].split('.')[0];sizes[m]=sizes.get(m,0)+int(f[2],16)
    return out/'bench.elf',sizes
def measure(elf,blocks=1400,only=''):
    e=pab.Emu(elf);res={}
    for name,k,p in SETTINGS:
        if not name.startswith(only) and not name.startswith('TAPE default'):continue
        e.u.mem_write(e.sym['bench_p'],struct.pack('<8f',*(list(p)+[0.]*8)[:8]));e.call('bench_reset',k)
        counts=[(e.call('bench_fill',0 if b<20 else 2),e.call('bench_block',k))[1] for b in range(blocks)]
        s=counts[40:];res[name]=dict(mean=round(sum(s)/len(s)),p99=sorted(s)[int(.99*len(s))],max=max(s))
    return res
def main():
    a=argparse.ArgumentParser(description=__doc__,formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--toolchain',required=True);a.add_argument('--json')
    a.add_argument('--define',action='append',default=[],help='extra -D for the bench build (e.g. LF_STD_CUTS=1)')
    a.add_argument('--only',default='',help='measure only the settings whose name starts with this (and TAPE default)');o=a.parse_args()
    elf,sizes=compile_tree(o.toolchain,ROOT/'build/shimmer/arm',o.define);r=measure(elf,only=o.only)
    if o.only:
        for name in r:print('%-20s instructions/block mean %6d  p99 %6d  max %6d'%(name,r[name]['mean'],r[name]['p99'],r[name]['max']))
        for m in sorted(sizes):print('overlay %-8s %5d bytes'%(m,sizes[m]))
        return
    for name,_,_ in SETTINGS:print('%-20s instructions/block mean %6d  p99 %6d  max %6d'%(name,r[name]['mean'],r[name]['p99'],r[name]['max']))
    t,s=r['TAPE default']['max'],r['SHIMMER default']['max']
    print('SHIMMER/TAPE max ratio %.3f'%(s/t))
    print('REVERSE STD/TAPE max ratio %.3f, HQ %.3f'%(max(r['REVERSE default']['max'],r['REVERSE long, full']['max'])/t,max(r['REVERSE HQ']['max'],r['REVERSE HQ long, full']['max'])/t))
    print('TAPE STD/HQ max ratio %.3f'%(max(r['TAPE STD']['max'],r['TAPE STD long, full']['max'])/max(t,r['TAPE long, full']['max'])))
    print('LOFI/TAPE max ratio %.3f mono, %.3f stereo'%(max(r['LOFI default']['max'],r['LOFI full']['max'])/t,max(r['LOFI stereo']['max'],r['LOFI stereo full']['max'])/t))
    print('DUCKVERB/TAPE max ratio %.3f mono, %.3f stereo'%(max(r['DUCKVERB default']['max'],r['DUCKVERB full']['max'])/t,max(r['DUCKVERB stereo']['max'],r['DUCKVERB stereo full']['max'])/t))
    for q in ('STD','HQ'):
        cm=max(r[n]['max'] for n in r if n.startswith('CLEARCOAT '+q) and 'stereo' not in n);cs=max(r[n]['max'] for n in r if n.startswith('CLEARCOAT '+q+' stereo'))
        print('CLEARCOAT %s/TAPE max ratio %.3f mono (%d), %.3f stereo (%d); load = 28,200 x %d / %d = %d'%(q,cm/t,cm,cs/t,cs,cs,t,28200*cs/t))
    for q in ('STD','HQ'):
        dm=max(r[n]['max'] for n in r if n.startswith('DUALECHO '+q) and 'stereo' not in n);ds=max(r[n]['max'] for n in r if n.startswith('DUALECHO '+q+' stereo'))
        print('DUALECHO %s/TAPE max ratio %.3f mono (%d), %.3f stereo (%d); load = 28,200 x %d / %d = %d'%(q,dm/t,dm,ds/t,ds,ds,t,28200*ds/t))
    for m in sorted(sizes):print('overlay %-8s %5d bytes'%(m,sizes[m]))
    if o.json:Path(o.json).write_text(json.dumps(dict(blocks=r,overlay_bytes=sizes),indent=1))
if __name__=='__main__':main()
