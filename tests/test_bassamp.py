"""effects/bassamp (BASSAMP, ID 85): the bass DI preamp through the real registry and its block entry.
Host evidence only; the DSP cost in engine/load_budget.h comes from the ARM emulator."""
import ctypes as ct,math,unittest
from new_effect_probe import FS,Probe,rms,sine,tone
DRIVE,BLEND,BASS,MID,TREBLE,LEVEL=range(6)
def db(a):return 20*math.log10(max(a,1e-12))
def pluck(f,n,a=.35,decay=2.5):return [a*math.exp(-decay*i/FS)*(math.sin(2*math.pi*f*i/FS)+.4*math.sin(4*math.pi*f*i/FS)+.2*math.sin(6*math.pi*f*i/FS)) for i in range(n)]
class BassAmpTests(Probe,unittest.TestCase):
    TYPE=85;NAME='bassamp'
    def test_registry(self):
        self.c.lib_bound.restype=ct.c_float
        self.check_registry(b'BASSAMP',['DRIVE','BLEND','BASS','MID','TREBLE','LEVEL'],'AMP / CAPTURE',workspace=False)
        self.assertEqual([self.c.lib_bound(85,p,2) for p in range(6)],[50.]*6)
    def test_blend_0_is_the_clean_di(self):
        """BLEND 0, EQ flat, LEVEL 50: the dry bass through the gentle 30 Hz high-pass only, whatever DRIVE."""
        x=pluck(82.4,FS);a=self.render(x,{BLEND:0.,DRIVE:0.});b=self.render(x,{BLEND:0.,DRIVE:100.})
        self.assertEqual(a,b);self.assertLess(abs(db(tone(a,82.4)/tone(x,82.4))),.8)   # the high-pass shifts phase, not level
        s=self.render(sine(82.4,FS,.3),{BLEND:0.,DRIVE:100.})[FS//2:];self.assertLess(max(tone(s,k*82.4) for k in (2,3,4))/tone(s,82.4),1e-4)   # no harmonics added
    def test_drive_adds_harmonics_and_keeps_the_level(self):
        x=sine(82.4,FS,.3);lv=[];h3=[]
        for d in (0.,50.,100.):
            y=self.render(x,{BLEND:100.,DRIVE:d})[FS//2:];lv.append(db(rms(y)/rms(x[FS//2:])));h3.append(tone(y,3*82.4)/tone(y,82.4))
        self.assertTrue(all(abs(v)<4.5 for v in lv),lv)                       # loudness makeup
        self.assertGreater(h3[2],h3[0]*5);self.assertGreater(h3[1],h3[0])
        y=self.render(x,{BLEND:100.,DRIVE:70.})[FS//2:];self.assertGreater(tone(y,2*82.4)/tone(y,82.4),.01)   # bias: even harmonics
    def test_eq_bands(self):
        for band,f in ((BASS,60.),(MID,500.),(TREBLE,6000.)):
            x=sine(f,FS//2,.05);flat=rms(self.render(x,{BLEND:0.})[FS//4:])
            up=rms(self.render(x,{BLEND:0.,band:100.})[FS//4:]);dn=rms(self.render(x,{BLEND:0.,band:0.})[FS//4:])
            self.assertGreater(db(up/flat),9.,band);self.assertLess(db(dn/flat),-9.,band)
        x=sine(500,FS//2,.05);self.assertLess(abs(db(rms(self.render(x,{BLEND:0.,BASS:100.})[FS//4:])/rms(self.render(x,{BLEND:0.})[FS//4:]))),1.5)
    def test_level(self):
        x=sine(110,FS//2,.1);a,b=(rms(self.render(x,{LEVEL:v})[FS//4:]) for v in (50.,100.));self.assertAlmostEqual(db(b/a),12.04,places=1)
    def test_silence_dc_and_extremes(self):
        self.assertEqual(max(map(abs,self.render([0.]*FS,{DRIVE:100.,BLEND:100.,BASS:100.,TREBLE:100.}))),0.)
        x=[0.]*100+[4.]+[0.]*FS+[-4.]*30+[0.]*FS+[3.*v for v in sine(41.2,FS,1.)]+[0.]*(2*FS)
        y=self.render(x,{DRIVE:100.,BLEND:100.,BASS:100.,MID:100.,TREBLE:100.,LEVEL:100.})
        self.assertLess(max(map(abs,y)),40.);self.assertEqual(max(map(abs,y[-FS//4:])),0.)   # decays to exact silence
        y=self.render(sine(41,3*FS,.3),{DRIVE:100.,BLEND:100.})[2*FS:];self.assertLess(abs(sum(y)/len(y)),1e-3*rms(y))   # no residual DC (whole periods)
    def test_block_entry_matches_the_sample_entry(self):
        self.check_parity({DRIVE:80.,BLEND:60.,BASS:70.,MID:30.,TREBLE:80.,LEVEL:60.})
        self.check_parity({})                                                  # flat EQ: the bands skipped
if __name__=='__main__':unittest.main()
