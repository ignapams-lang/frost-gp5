"""effects/octavia (OCTAVIA, ID 81): the octave-up fuzz through the real registry and its block entry.
Host evidence only; the DSP cost in engine/load_budget.h comes from the ARM emulator."""
import math,unittest
from new_effect_probe import FS,Probe,rms,sine,tone
DRIVE,OCTAVE,TONE,LEVEL=range(4)
class OctaviaTests(Probe,unittest.TestCase):
    TYPE=81;NAME='octavia'
    def test_registry(self):self.check_registry(b'OCTAVIA',['DRIVE','OCTAVE','TONE','LEVEL','INSTR'],'DISTORTION',workspace=False)
    def test_440_becomes_880(self):
        """OCTAVE 100: a pure 440 Hz sine comes out an octave up, at every DRIVE, with no offset."""
        for drive in (0.,50.,100.):
            y=self.render(sine(440,FS),{DRIVE:drive,OCTAVE:100.})[FS//2:]
            up=tone(y,880);self.assertGreater(up,.05)
            self.assertLess(tone(y,440),.001*up,drive);self.assertLess(max(tone(y,880*k) for k in (2,3,4)),.5*up)
            self.assertLess(abs(sum(y)/len(y)),1e-4)
    def test_octave_is_a_mix(self):
        y=self.render(sine(440,FS),{OCTAVE:0.})[FS//2:];self.assertGreater(tone(y,440),5*tone(y,880))
        r=[]
        for o in (0.,30.,60.,100.):y=self.render(sine(440,FS),{OCTAVE:o})[FS//2:];r.append(tone(y,880)/(tone(y,440)+1e-9))
        self.assertEqual(r,sorted(r))
    def test_tone_and_level(self):
        x=sine(330,FS//2)
        dark,bright=(self.render(x,{TONE:t})[FS//4:] for t in (0.,100.))
        self.assertGreater(tone(bright,2640)/tone(bright,660),2*tone(dark,2640)/tone(dark,660))
        a,b=(rms(self.render(x,{LEVEL:v})[FS//4:]) for v in (50.,100.));self.assertAlmostEqual(b/a,4.,places=3)
        self.assertEqual(max(map(abs,self.render(x,{LEVEL:0.}))),0.)
    def test_bounded_and_no_thump(self):
        y=self.render([0.]*FS);self.assertEqual(max(map(abs,y)),0.)
        for o in (0.,100.):
            y=self.render([2.*v for v in sine(110,FS//2,1.)],{DRIVE:100.,OCTAVE:o,TONE:100.});self.assertLess(max(map(abs,y)),1.)
        y=self.render(sine(220,FS//10)+[0.]*FS);self.assertLess(max(map(abs,y[-100:])),1e-6)
    def test_block_entry_matches_the_sample_entry(self):self.check_parity({DRIVE:80.,OCTAVE:60.})
if __name__=='__main__':unittest.main()
