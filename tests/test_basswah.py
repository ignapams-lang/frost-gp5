"""effects/basswah (BASSWAH, ID 87): the bass envelope filter through the real registry and its block entry.
Host evidence only; the DSP cost in engine/load_budget.h comes from the ARM emulator."""
import ctypes as ct,math,unittest
from new_effect_probe import FS,Probe,rms,sine,tone
SENS,FREQ,RES,DECAY,BLEND=range(5)
def saw(f,n,a):return [a*(2*((f*i/FS)%1)-1) for i in range(n)]
def centroid(y,f0=55.):
    h=[(k,tone(y,k*f0)) for k in range(1,40)];return sum(k*a for k,a in h)/sum(a for _,a in h)
class BassWahTests(Probe,unittest.TestCase):
    TYPE=87;NAME='basswah'
    def test_registry(self):
        self.c.lib_bound.restype=ct.c_float
        self.check_registry(b'BASSWAH',['SENS','FREQ','RES','DECAY','BLEND'],'MODULATION',workspace=False)
        self.assertEqual([self.c.lib_bound(87,p,2) for p in range(5)],[50.,200.,40.,150.,70.])
    def test_cutoff_follows_the_envelope(self):
        """Louder playing opens the filter: the spectral centroid of a sawtooth rises with its level."""
        p={SENS:70.,FREQ:150.,RES:40.,BLEND:100.}
        c=[centroid(self.render(saw(55,FS//2,a),p)[FS//4:]) for a in (.01,.05,.2)]
        self.assertTrue(c[0]<c[1]<c[2],c);self.assertGreater(c[2],2*c[0])
        q=[centroid(self.render(saw(55,FS//2,.2),{**p,SENS:s})[FS//4:]) for s in (0.,100.)];self.assertGreater(q[1],2*q[0])
    def test_decay_closes_the_filter(self):
        x=saw(55,FS//10,.3)+saw(55,FS,.01)
        for d,more in ((40.,False),(600.,True)):
            y=self.render(x,{SENS:100.,FREQ:100.,DECAY:d,BLEND:100.});seg=y[FS//10+FS//5:FS//10+FS//5+FS//10]
            setattr(self,'c%d'%d,centroid(seg))
        self.assertGreater(self.c600,1.3*self.c40)
    def test_blend(self):
        x=saw(55,FS//2,.2);self.assertEqual(self.render(x,{BLEND:0.}),self.floats(x))
    def test_stable_at_the_extremes(self):
        x=[0.]*100+[4.]+[0.]*FS+[-4.]*20+[0.]*FS+saw(41.2,FS,3.)+[0.]*(3*FS)
        for p in ({SENS:100.,FREQ:600.,RES:100.,DECAY:600.,BLEND:100.},{SENS:100.,FREQ:80.,RES:100.,DECAY:40.,BLEND:100.},{SENS:0.,FREQ:80.,RES:100.,BLEND:100.}):
            y=self.render(x,p);self.assertLess(max(map(abs,y)),12.,p);self.assertEqual(max(map(abs,y[-FS//4:])),0.,p)
        self.assertEqual(max(map(abs,self.render([0.]*FS,{RES:100.,SENS:100.}))),0.)
        y=self.render(saw(41.2,2*FS,.3),{SENS:100.,RES:100.,BLEND:100.})[FS:];self.assertLess(abs(sum(y)/len(y)),2e-3)
    def test_block_entry_matches_the_sample_entry(self):self.check_parity({SENS:80.,FREQ:250.,RES:70.,DECAY:200.,BLEND:80.})
if __name__=='__main__':unittest.main()
