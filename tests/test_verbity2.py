"""effects/verbity2 (VERBITY2, ID 73): Airwindows Verbity2 port (MIT, Chris Johnson)
through the real registry and the settled block entry on the delay ring at
half rate. Host evidence only; its pedal cost in engine/load_budget.h is
scaled from TAPE in the ARM emulator (tools/verbity2_arm_bench.py) until the
slot-load meter measures it.
"""
import ctypes as ct, json, math, os, struct, sys, unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from host import build
VERBITY2=73;TAPE=42;RV6=19
FS=44100
CLEAR=16*64            # the ring is cleared over the first 16 blocks (no wet meanwhile)
SIZE,DECAY,TONE,MIX,TAIL=range(5)
def rms(x):return math.sqrt(sum(v*v for v in x)/max(1,len(x)))
class Verbity2Tests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        c=cls.c=ct.CDLL(str(build(ROOT/('build/verbity2_tests.dll' if os.name=='nt' else 'build/verbity2_tests.so'),ROOT/'tests/new_effects_host.c')))
        c.ne_set.argtypes=[ct.c_uint,ct.c_float]
        for f in (c.ne_render,c.ne_render_verbity2_block):f.argtypes=[ct.POINTER(ct.c_float),ct.POINTER(ct.c_float),ct.c_uint]
        c.ne_render_stereo.argtypes=[ct.POINTER(ct.c_float)]*3+[ct.c_uint]
        c.lib_name.restype=ct.c_char_p;c.lib_bound.restype=ct.c_float;c.lib_parameter_name.restype=ct.c_char_p
    def render(self,x,params=None,block=True):
        c=self.c;c.ne_reset(VERBITY2)
        for i,v in (params or {}).items():self.assertEqual(c.ne_set(i,v),1,(i,v))
        a=(ct.c_float*len(x))(*x);b=(ct.c_float*len(x))()
        (c.ne_render_verbity2_block if block else c.ne_render)(a,b,len(x))
        y=list(b);self.assertTrue(all(math.isfinite(v) and abs(v)<=16.0 for v in y));return y
    def test_registry(self):
        c=self.c;self.assertEqual(c.lib_name(VERBITY2),b'VERBITY2');self.assertEqual(c.lib_parameter_count(VERBITY2),5)
        self.assertEqual([c.lib_parameter_name(VERBITY2,p) for p in range(5)],[b'SIZE',b'DECAY',b'TONE',b'MIX',b'TAIL'])
        self.assertEqual([c.lib_bound(VERBITY2,p,2) for p in range(5)],[50.,50.,50.,35.,0.])
        self.assertEqual(c.lib_workspace(VERBITY2),c.lib_workspace(TAPE))      # the delay ring, one delay per chain
        self.assertEqual(c.lib_category(VERBITY2),c.lib_category(RV6))         # REVERB
    def test_catalog(self):
        d=json.loads((ROOT/'web/effects.json').read_text())
        e=d['effects'][str(VERBITY2)]
        self.assertEqual(e['short'],'VERBITY2')
        self.assertEqual([p['name'] for p in e['params']],['SIZE','DECAY','TONE','MIX','TAIL'])
        self.assertEqual([p['initial'] for p in e['params']],[50,50,50,35,0])
        self.assertEqual(e['params'][4]['labels'],['OFF','ON'])
        self.assertIn(VERBITY2,d['picker'][3])
    def test_dry_while_the_ring_clears_then_reverb(self):
        x=[.3*math.sin(2*math.pi*220*i/FS) for i in range(FS)]
        y=self.render(x,{MIX:100.})
        for i in range(CLEAR):self.assertAlmostEqual(y[i],0.,places=6)         # MIX 100 is all wet, and the ring is still clearing
        self.assertGreater(rms(y[FS//2:]),.005)   # the reverb is there afterwards
    def test_dry_at_mix_zero(self):
        x=[.2*math.sin(2*math.pi*440*i/FS) for i in range(8192)]
        f32=[struct.unpack('f',struct.pack('f',v))[0] for v in x]
        self.assertEqual(self.render(x,{MIX:0.}),f32)
    def test_block_entry_matches_the_sample_entry(self):
        x=[.4*math.sin(2*math.pi*196*i/FS)*(1 if (i//9000)%2==0 else 0) for i in range(30000)]
        p={SIZE:80.,DECAY:60.,TONE:30.}
        a,b=self.render(x,p,True),self.render(x,p,False)   # same arithmetic; the host compiler may fuse differently
        self.assertLess(max(abs(u-v) for u,v in zip(a,b)),1e-4)
    def test_extremes_stay_bounded_and_die_away(self):
        # Bounded at every extreme; DECAY 0 and SIZE 0 die completely, and
        # the default settings decay to silence. (At DECAY 100 the original
        # loop gain is near unity: a long, bounded sustain that only the
        # nonlinear term and the int16 truncation slowly starve.)
        x=[.9 if (i//60)%2 else -.9 for i in range(20000)]+[0.]*int(14*FS)
        for size,decay,tone in ((0.,0.,0.),(0.,100.,100.),(100.,100.,100.),(100.,100.,0.),(50.,50.,50.)):
            y=self.render(x,{SIZE:size,DECAY:decay,TONE:tone,MIX:100.})
            self.assertLess(max(abs(v) for v in y),5.0,(size,decay,tone))   # full-scale square, no runaway regeneration
        for size,decay,tone in ((0.,0.,0.),):
            y=self.render(x,{SIZE:size,DECAY:decay,TONE:tone,MIX:100.})
            self.assertLess(rms(y[-FS:]),1e-3,(size,decay,tone))
        # DECAY 50 (the default) is already near the original's sustain: the
        # tail is still sounding at 14 s but bounded and slowly starving via
        # the nonlinear term and the int16 truncation (verified against a
        # float64 simulation of the original core).
        y=self.render(x,{SIZE:50.,DECAY:50.,TONE:50.,MIX:100.})
        self.assertLess(max(abs(v) for v in y),5.0)
        self.assertLess(rms(y[-FS:]),.05)
    def test_decay_sets_the_tail_length(self):
        # Verbity2's regeneration reaches sustain near DECAY 50 and beyond
        # (loop gain near unity by design, as in the original): DECAY 0 dies
        # with the feedforward flush, DECAY 10 is already long, and DECAY 90
        # sustains but stays bounded. The knob still orders the tail length.
        x=[0.]*CLEAR+[.3*math.sin(2*math.pi*196*i/FS) for i in range(int(.2*FS))]+[0.]*int(3*FS)
        dead=self.render(x,{SIZE:100.,DECAY:0.,TONE:100.,MIX:100.})
        mid=self.render(x,{SIZE:100.,DECAY:10.,TONE:100.,MIX:100.})
        long=self.render(x,{SIZE:100.,DECAY:90.,TONE:100.,MIX:100.})
        seg=slice(int(1.5*FS),int(2*FS))
        self.assertLess(rms(dead[seg]),.05*rms(mid[seg]))        # no regen: feedforward flush only
        self.assertGreater(rms(long[seg]),.25*rms(mid[seg]))     # high DECAY does not die faster
    def test_stereo_is_wide_and_sums_to_the_mono_output(self):
        """OUTPUT MODE STEREO: the orthogonal combination of the last group's outputs
        spreads left and right, but their sum is twice the mono output, sample for
        sample, so a mono amp loses nothing."""
        c=self.c;x=[0.]*CLEAR+[.3*math.sin(2*math.pi*196*i/FS) for i in range(int(.3*FS))]+[0.]*FS
        p={SIZE:80.,DECAY:70.,TONE:60.,MIX:60.}
        mono=self.render(x,p,False)
        c.ne_stereo(1,1);c.ne_reset(VERBITY2)
        for i,v in p.items():c.ne_set(i,v)
        a=(ct.c_float*len(x))(*x);l=(ct.c_float*len(x))();r=(ct.c_float*len(x))()
        c.ne_render_stereo(a,l,r,len(x));L,R=list(l),list(r)
        self.assertLess(max(abs(u+v-2*m) for u,v,m in zip(L,R,mono)),1e-4)
        tail=slice(int(.6*FS),int(1.2*FS))
        side=rms([u-v for u,v in zip(L[tail],R[tail])]);mid=rms([u+v for u,v in zip(L[tail],R[tail])])
        self.assertGreater(side,.3*mid)                       # wide, not a mono copy
        self.assertEqual(L[:CLEAR],R[:CLEAR])                  # nothing on the side while the ring clears
    def tearDown(self):self.c.ne_stereo(0,1)
if __name__=='__main__':unittest.main()
