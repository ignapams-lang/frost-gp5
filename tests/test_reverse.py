"""effects/reverse (REVERSE): a reverse reverb on the delay ring at half rate like TAPE, through
the real registry and the settled block entry. Host evidence only; its pedal DSP cost in
engine/load_budget.h comes from the ARM emulator (tools/shimmer_arm_bench.py)."""
import ctypes as ct,math,os,random,sys,unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from host import build
REVERSE=71;TAPE=42;RV6=19
FS=44100
CLEAR=16*64            # the ring is cleared over the first 16 blocks (dry meanwhile)
def rms(x):return math.sqrt(sum(v*v for v in x)/max(1,len(x)))
def ms(t):return int(t*FS/1000)
class ReverseTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        c=cls.c=ct.CDLL(str(build(ROOT/('build/reverse_tests.dll' if os.name=='nt' else 'build/reverse_tests.so'),ROOT/'tests/new_effects_host.c')))
        c.ne_set.argtypes=[ct.c_uint,ct.c_float]
        for f in (c.ne_render,c.ne_render_reverse_block):f.argtypes=[ct.POINTER(ct.c_float),ct.POINTER(ct.c_float),ct.c_uint]
        c.lib_name.restype=ct.c_char_p;c.lib_bound.restype=ct.c_float;c.lib_parameter_name.restype=ct.c_char_p
    def render(self,x,params=None,block=True):
        c=self.c;c.ne_reset(REVERSE)
        for i,v in (params or {}).items():self.assertEqual(c.ne_set(i,v),1,(i,v))
        a=(ct.c_float*len(x))(*x);b=(ct.c_float*len(x))()
        (c.ne_render_reverse_block if block else c.ne_render)(a,b,len(x))
        y=list(b);self.assertTrue(all(math.isfinite(v) and abs(v)<=8.0 for v in y));return y
    def burst(self,params,after=900):
        """A 5 ms noise burst once the ring is clear, MIX 100: returns the wash from the burst on."""
        r=random.Random(7);x=[0.]*CLEAR+[.5*r.uniform(-1,1) for _ in range(ms(5))]+[0.]*ms(after)
        p={2:100.};p.update(params);return self.render(x,p)[CLEAR:]
    def test_registry(self):
        c=self.c;self.assertEqual(c.lib_name(REVERSE),b'REVERSE');self.assertEqual(c.lib_parameter_count(REVERSE),4)
        self.assertEqual([c.lib_parameter_name(REVERSE,p) for p in range(4)],[b'TIME',b'SHAPE',b'MIX',b'TONE'])
        self.assertEqual([c.lib_bound(REVERSE,p,2) for p in range(4)],[400.,75.,50.,60.])
        self.assertEqual((c.lib_bound(REVERSE,0,0),c.lib_bound(REVERSE,0,1)),(100.,700.))
        self.assertEqual(c.lib_workspace(REVERSE),c.lib_workspace(TAPE))      # the delay ring, one delay per chain
        self.assertEqual(c.lib_category(REVERSE),c.lib_category(RV6))         # REVERB
    def test_dry_while_the_ring_clears(self):
        x=[.3*math.sin(2*math.pi*220*i/FS) for i in range(FS//2)]
        y=self.render(x,{2:100.})
        for i in range(CLEAR):self.assertAlmostEqual(y[i],0.,places=6)            # MIX 100 is all wash
        self.assertGreater(rms(y[FS//4:]),.05)                                  # the wash is there afterwards
        y=self.render(x,{2:0.})
        self.assertLess(max(abs(u-v) for u,v in zip(x,y)),1e-6)                 # MIX 0 is the dry guitar
    def test_the_wash_swells_up_and_stops_dead(self):
        y=self.burst({0:400.,1:100.})
        early,late,after=rms(y[ms(20):ms(120)]),rms(y[ms(300):ms(400)]),rms(y[ms(520):ms(700)])
        self.assertGreater(late,4*early)          # it grows towards TIME
        self.assertLess(after,.05*late)           # and is gone soon after it
    def test_shape_zero_is_a_flat_gated_wash(self):
        y=self.burst({0:400.,1:0.})
        early,late,after=rms(y[ms(40):ms(140)]),rms(y[ms(280):ms(380)]),rms(y[ms(520):ms(700)])
        self.assertLess(late/early,2.5);self.assertGreater(late/early,.4)
        self.assertLess(after,.05*late)
    def test_time_sets_the_length(self):
        short=self.burst({0:200.,1:100.});long=self.burst({0:600.,1:100.})
        self.assertLess(rms(short[ms(320):ms(420)]),.05*rms(short[ms(120):ms(200)]))
        self.assertGreater(rms(long[ms(480):ms(580)]),2*rms(long[ms(40):ms(140)]))
    def test_wash_is_about_as_loud_as_the_guitar(self):
        r=random.Random(3);x=[.2*r.uniform(-1,1) for _ in range(FS)]
        for shape in (0.,100.):
            y=self.render(x,{0:300.,1:shape,2:100.,3:100.})
            g=20*math.log10(rms(y[FS//2:])/rms(x[FS//2:]))
            self.assertGreater(g,-6.,shape);self.assertLess(g,3.,shape)
    def test_block_entry_matches_the_sample_entry(self):
        x=[.4*math.sin(2*math.pi*196*i/FS)*(1 if (i//9000)%2==0 else 0) for i in range(30000)]
        p={0:250.,1:60.,3:30.}
        a,b=self.render(x,p,True),self.render(x,p,False)
        self.assertLess(max(abs(u-v) for u,v in zip(a,b)),1e-4)
    def test_extremes_stay_bounded_and_go_silent(self):
        x=[.9 if (i//60)%2 else -.9 for i in range(20000)]+[0.]*(2*FS)
        for t in (100.,700.):
            y=self.render(x,{0:t,1:100.,2:100.,3:100.})
            self.assertLess(max(abs(v) for v in y),4.0)
            self.assertEqual(max(abs(v) for v in y[-FS//2:]),0.)               # no feedback: exact silence
    def test_turning_time_glides(self):
        """TIME moved while the wash plays: no sample-to-sample jump bigger than the wash makes."""
        r=random.Random(5);x=[.3*r.uniform(-1,1) for _ in range(FS)]
        c=self.c;c.ne_reset(REVERSE);c.ne_set(0,200.);c.ne_set(2,100.)
        a=(ct.c_float*len(x))(*x);b=(ct.c_float*len(x))()
        h=FS//2;c.ne_render_reverse_block(a,b,h)
        c.ne_set(0,700.)
        c.ne_render_reverse_block(ct.cast(ct.byref(a,4*h),ct.POINTER(ct.c_float)),ct.cast(ct.byref(b,4*h),ct.POINTER(ct.c_float)),len(x)-h)
        y=list(b);steady=max(abs(y[i]-y[i-1]) for i in range(h//2,h));moving=max(abs(y[i]-y[i-1]) for i in range(h,h+FS//4))
        self.assertLess(moving,2*steady)
if __name__=='__main__':unittest.main()
