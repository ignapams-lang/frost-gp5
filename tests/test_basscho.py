"""effects/basscho (BASSCHO, ID 109): the CEB-3-style bass chorus through the real registry and its block entry
(tests/new_effects_host.c). Only what is above LOW FILT is chorused: the low end passes as it came in, the chorus
voice is added on top of the untouched direct signal. Host evidence only; the DSP cost in engine/load_budget.h is
a static estimate until the ARM emulator and the pedal measure it."""
import math,unittest
from new_effect_probe import FS,Probe,rms,sine
RATE,DEPTH,LEVEL,LOW,HIGH=range(5)
class BassChorusTests(Probe,unittest.TestCase):
    TYPE=109;NAME='basscho'
    def test_registry(self):
        self.check_registry(b'BASSCHO',['RATE','DEPTH','E.LEVEL','LOW FILT','HI FILT'],'MODULATION',workspace=True)
    def test_level_zero_is_the_input(self):
        x=sine(196,FS//2,.4);self.assertEqual(self.render(x,{LEVEL:0.}),self.floats(x))
    def added(self,f,params):
        """How loud the chorus voice is next to the input, at one frequency (after the start-up)."""
        x=sine(f,FS*2,.3);y=self.render(x,params)
        return rms([a-b for a,b in zip(y[FS:],x[FS:])])/rms(x[FS:])
    def test_lows_stay_dry(self):
        """LOW FILT 400 Hz: a 41 Hz low E gets almost no chorus, a 1 kHz note gets the whole voice. LOW FILT 20 Hz
        choruses the low E too."""
        p={LEVEL:100.,DEPTH:100.,LOW:400.,HIGH:10000.}
        low,high=self.added(41.2,p),self.added(1000.,p)
        self.assertLess(low,.03,low);self.assertGreater(high,.5,high)
        self.assertGreater(self.added(41.2,{**p,LOW:20.}),10*low)
    def test_high_filter_trims_the_voice(self):
        p={LEVEL:100.,LOW:20.}
        dark,bright=self.added(6000.,{**p,HIGH:1000.}),self.added(6000.,{**p,HIGH:10000.})
        self.assertLess(dark,.25*bright,(dark,bright))
    def test_held_note_beats(self):
        x=sine(440,FS*2,.3);y=self.render(x,{LEVEL:100.,DEPTH:100.,RATE:2.})
        win=FS//50;env=[rms(y[i:i+win]) for i in range(FS//2,len(y)-win,win)]
        self.assertGreater(max(env)/min(env),1.3)
    def test_depth_zero_does_not_move_the_pitch(self):
        """DEPTH 0: a fixed 6.5 ms copy, so the level of a held note does not wander."""
        x=sine(440,FS*2,.3);y=self.render(x,{LEVEL:100.,DEPTH:0.})
        win=FS//50;env=[rms(y[i:i+win]) for i in range(FS//2,len(y)-win,win)]
        self.assertLess(max(env)/min(env),1.02)
    def test_silence_and_hot_input(self):
        y=self.render(sine(110,FS//4,.6)+[0.]*FS*3,{LEVEL:100.,DEPTH:100.,RATE:8.,LOW:20.})
        self.assertEqual(max(map(abs,y[-FS//2:])),0.)
        for v in self.render([3.*v for v in sine(82,FS//2,1.)],{LEVEL:100.,DEPTH:100.,LOW:20.}):self.assertLess(abs(v),8.)
    def test_block_entry_matches_the_sample_entry(self):
        self.check_parity({DEPTH:80.,LEVEL:70.,RATE:3.,LOW:120.,HIGH:4000.})
    def test_moving_knobs_keep_block_equal_to_sample(self):
        """LOW FILT and HI FILT are cached by the knob: moving them every block keeps the entries identical."""
        import ctypes as ct
        x=sine(220,64*200,.3);n=64
        def render(sample):
            self.setup_effect({LEVEL:100.});out=[]
            for k in range(200):
                self.assertEqual(self.c.ne_set(LOW,20.+(k*37)%780),1);self.assertEqual(self.c.ne_set(HIGH,1000.+(k*211)%9000),1)
                a=(ct.c_float*n)(*x[n*k:n*k+n]);l=(ct.c_float*n)();r=(ct.c_float*n)()
                if sample:self.c.ne_render_stereo(a,l,r,n)
                else:type(self).chunked(a,l,r,n,64)
                out+=list(l)
            return out
        want=render(True);self.assertTrue(all(map(math.isfinite,want)));self.assertEqual(render(False),want)
if __name__=='__main__':unittest.main()
