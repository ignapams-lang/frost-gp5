"""effects/basseq (BASSEQ, ID 110): the seven-band bass EQ (GEB-7-style bands) through the real registry and its
block entry (tests/new_effects_host.c). The 9-BAND EQ's Regalia-Mitra sections on the bass pedal's centres: every
band gives its setting at its centre, flat is the input, LEVEL moves everything. Host evidence only; the DSP cost in
engine/load_budget.h is an estimate until the pedal measures it."""
import math,unittest
from new_effect_probe import FS,Probe,rms,sine,tone
CENTRES=(50.,120.,400.,500.,800.,4500.,10000.);LEVEL=7
class BassEqTests(Probe,unittest.TestCase):
    TYPE=110;NAME='basseq'
    def test_registry(self):
        self.check_registry(b'BASSEQ',['50','120','400','500','800','4.5K','10K','LEVEL'],'DYNAMICS / EQ',workspace=False)
    def gain(self,f,params):
        x=sine(f,FS,.2);y=self.render(x,params);a=FS//2
        return 20*math.log10(tone(y[a:],f)/tone(x[a:],f))
    def test_flat_is_the_input(self):
        x=sine(220,FS//2,.4);y=self.render(x)
        self.assertLess(max(abs(a-b) for a,b in zip(y,self.floats(x))),1e-6)
    def test_each_band_hits_its_centre(self):
        for i,f in enumerate(CENTRES):
            for db in (12.,-12.):
                g=self.gain(f,{i:db});self.assertAlmostEqual(g,db,delta=.3,msg=(f,db,g))
    def test_low_band_leaves_the_highs(self):
        self.assertAlmostEqual(self.gain(4000.,{0:15.}),0.,delta=.2)
        self.assertGreater(self.gain(41.2,{0:15.}),10.)   # the low E string comes up with the 50 Hz band
    def test_level(self):
        self.assertAlmostEqual(self.gain(1000.,{LEVEL:-6.}),-6.,delta=.1)
    def test_hot_input_is_bounded(self):
        for v in self.render([3.*v for v in sine(50,FS//2,1.)],{0:15.,1:15.,LEVEL:15.}):self.assertLessEqual(abs(v),12.)
    def test_block_entry_matches_the_sample_entry(self):
        self.check_parity({0:6.,1:-4.5,2:3.,4:-9.,5:12.,6:-15.,LEVEL:2.})
if __name__=='__main__':unittest.main()
