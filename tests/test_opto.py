"""effects/opto (OPTO, ID 83): the optical compressor through the real registry and its block entry.
Host evidence only; the DSP cost in engine/load_budget.h comes from the ARM emulator."""
import math,unittest
from new_effect_probe import FS,Probe,rms,sine,tone
PEAK,GAIN,MIX,WARMTH=range(4)
CLEAN={GAIN:0.,WARMTH:0.}
class OptoTests(Probe,unittest.TestCase):
    TYPE=83;NAME='opto'
    def gr(self,amp,peak,**k):x=sine(220,FS+FS//2,amp);return 20*math.log10(rms(self.render(x,{**CLEAN,PEAK:peak})[FS:])/rms(x[FS:]))
    def test_registry(self):self.check_registry(b'OPTO',['PEAK','GAIN','MIX','WARMTH','INSTR'],'DYNAMICS / EQ',workspace=False)
    def test_peak_reduces_more_and_more(self):
        g=[self.gr(.3,p) for p in (0.,20.,40.,60.,80.,100.)]
        self.assertAlmostEqual(g[0],0.,places=2);self.assertTrue(all(b<a-.5 for a,b in zip(g,g[1:])),g);self.assertLess(g[-1],-15.)
    def test_louder_in_is_louder_out(self):
        """Feedback detector: the ratio never passes about 3:1 (a feed-forward one with this curve would turn over)."""
        out=[20*math.log10(a)+self.gr(a,100.) for a in (.02,.04,.08,.16,.32,.64)]
        steps=[b-a for a,b in zip(out,out[1:])];self.assertTrue(all(1.7<s<5.5 for s in steps),steps)
    def test_attack_and_two_stage_release(self):
        x=sine(440,FS//20,.02)+sine(440,FS,.6)+sine(440,5*FS,.01);y=self.render(x,{**CLEAN,PEAK:60.})
        def g(t,d=.025):a=int(t*FS);b=a+int(d*FS);return 20*math.log10(rms(y[a:b])/rms(x[a:b]))
        self.assertGreater(g(.05,.003),g(.12)+3.)                       # the pick gets through
        end=1.05;deep=g(end-.03);a,b,c=g(end+.15),g(end+1.),g(end+4.)
        self.assertGreater(a-deep,2.5);self.assertLess(a,-4.)           # part of it comes back at once ...
        self.assertGreater(b,a+1.5);self.assertGreater(c,b+1.);self.assertGreater(c,-2.)   # ... the rest over seconds
        self.assertGreater((a-deep)/.15,3*(b-a)/.85)
    def test_gain_mix(self):
        x=sine(220,FS,.1)
        a,b=(rms(self.render(x,{**CLEAN,GAIN:v})[FS//2:]) for v in (0.,12.));self.assertAlmostEqual(20*math.log10(b/a),12.,places=1)
        self.assertEqual(self.render(x,{PEAK:100.,MIX:0.}),self.floats(x))
    def test_warmth_adds_a_soft_second_harmonic(self):
        x=sine(220,FS,.3);clean,warm=(self.render(x,{GAIN:6.,PEAK:30.,WARMTH:w})[FS//2:] for w in (0.,100.))
        h2=20*math.log10(tone(warm,440)/tone(warm,220));self.assertGreater(h2,-45.);self.assertLess(h2,-15.)
        self.assertLess(tone(clean,440)/tone(clean,220),.003);self.assertLess(abs(sum(warm)/len(warm)),1e-4)
    def test_silence_and_hot_input(self):
        self.assertEqual(max(map(abs,self.render([0.]*FS,{WARMTH:100.}))),0.)
        for v in self.render([3.*v for v in sine(82,FS//2,1.)],{PEAK:100.,GAIN:18.,WARMTH:100.}):self.assertLess(abs(v),8.)
    def test_block_entry_matches_the_sample_entry(self):self.check_parity({PEAK:80.,WARMTH:60.})
if __name__=='__main__':unittest.main()
