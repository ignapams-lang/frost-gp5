"""effects/suboct (SUBOCT, ID 86): the OC-2 style octave divider through the real registry and its block entry.
Host evidence only; the DSP cost in engine/load_budget.h comes from the ARM emulator."""
import math,unittest
from new_effect_probe import FS,Probe,rms,sine,tone
DIRECT,OCT1,OCT2,TONE=range(4)
class SubOctTests(Probe,unittest.TestCase):
    TYPE=86;NAME='suboct'
    def test_registry(self):
        self.check_registry(b'SUBOCT',['DIRECT','OCT 1','OCT 2','TONE'],'PITCH',workspace=False)
    def test_one_and_two_octaves_down_over_the_bass_range(self):
        for f in (41.2,55.,73.4,98.,146.8,196.):
            x=[.3*math.sin(2*math.pi*f*i/FS) for i in range(FS)]
            for p,div in (({DIRECT:0.,OCT1:100.,OCT2:0.,TONE:30.},2),({DIRECT:0.,OCT1:0.,OCT2:100.,TONE:30.},4)):
                y=self.render(x,p)[FS//4:];sub=tone(y,f/div)
                self.assertGreater(sub,.05,(f,div))
                self.assertLess(tone(y,f),.25*sub,(f,div))                   # the input pitch is gone
                self.assertLess(tone(y,3*f/div),.4*sub,(f,div))              # a square's third harmonic at most, filtered by TONE
    def test_sweep_tracks(self):
        """A slow sine sweep 40..200 Hz: the one-octave output's zero crossings come at half the input's rate."""
        n=3*FS;ph=0.;x=[]
        for i in range(n):f=40*5**(i/n);ph+=f/FS;x.append(.3*math.sin(2*math.pi*ph))
        y=self.render(x,{DIRECT:0.,OCT1:100.,TONE:0.})
        def ups(v,a,b):return sum(1 for i in range(a+1,b) if v[i-1]<0<=v[i])
        for a in range(FS//2,n-FS//2,FS//2):
            r=ups(y,a,a+FS//2)/ups(x,a,a+FS//2);self.assertAlmostEqual(r,.5,delta=.06)
    def test_direct_and_follows_the_envelope(self):
        x=sine(110,FS,.2);self.assertEqual(self.render(x,{OCT1:0.,OCT2:0.}),self.floats(x))
        q=sine(55,FS,.02);l=sine(55,FS,.2)
        a,b=(rms(self.render(v,{DIRECT:0.,OCT1:100.})[FS//2:]) for v in (q,l));self.assertAlmostEqual(20*math.log10(b/a),20.,delta=2.)
    def test_tone(self):
        x=sine(98,FS,.3);dark,bright=(self.render(x,{DIRECT:0.,OCT1:100.,TONE:t})[FS//2:] for t in (0.,100.))
        self.assertLess(tone(dark,3*49)/tone(dark,49),tone(bright,3*49)/tone(bright,49)/3)
    def test_silence_dc_and_extremes(self):
        self.assertEqual(max(map(abs,self.render([0.]*FS,{OCT1:100.,OCT2:100.,TONE:100.}))),0.)
        x=[0.]*100+[4.]+[0.]*FS+[3.*v for v in sine(41.2,FS,1.)]+[0.]*(3*FS)
        y=self.render(x,{DIRECT:100.,OCT1:100.,OCT2:100.,TONE:100.})
        self.assertLess(max(map(abs,y)),12.);self.assertEqual(max(map(abs,y[-FS//4:])),0.)
        y=self.render(sine(64.,3*FS,.3),{DIRECT:0.,OCT1:100.,OCT2:100.})[2*FS:];self.assertLess(abs(sum(y)/len(y)),1e-3*rms(y))   # whole periods of 16 Hz
    def test_block_entry_matches_the_sample_entry(self):self.check_parity({DIRECT:70.,OCT1:80.,OCT2:60.,TONE:40.})
if __name__=='__main__':unittest.main()
