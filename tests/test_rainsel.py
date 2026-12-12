"""RAIN SELECTOR (ID 79) through the real chain, fw_process and the output packing: ON blends the clean
guitar (DRY) with what the blocks before it made (WET), OFF is the clean guitar."""
import ctypes as ct
import os
import struct
import sys
import unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from host import build
GAIN,DELAY,EMPTY,DOUBLER,LINESEL,RAINSEL,SLOTS=0,5,255,77,78,79,9
def unpack(word):return struct.unpack('<f',struct.pack('<i',word))[0]
def chain(*types):return (ct.c_uint*SLOTS)(*(list(types)+[EMPTY]*(SLOTS-len(types))))
class RainSelTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        c=cls.c=ct.CDLL(str(build(ROOT/('build/rainsel'+('.dll' if os.name=='nt' else '.so')),ROOT/'tests/linesel_host.c',includes=[ROOT/'tests/stubs'])))
        c.line_packed_left.restype=c.line_packed_right.restype=ct.c_int32
        c.line_packed.argtypes=[ct.POINTER(ct.c_int32)]
        c.ls_set.argtypes=[ct.c_uint,ct.c_uint,ct.c_float];c.ls_wet.restype=ct.c_float
    def start(self,*types):self.assertEqual(self.c.ls_configure(chain(*types)),1);self.c.ls_stereo(0)
    def run_blocks(self,n,level=0.25,right=False):
        out=[];r=[]
        for b in range(n):
            x=(ct.c_int32*64)(*[int((level(b*64+i) if callable(level) else level)*2147483648) for i in range(64)])
            self.c.line_packed(x)
            out+=[unpack(self.c.line_packed_left(i)) for i in range(64)];r+=[unpack(self.c.line_packed_right(i)) for i in range(64)]
        self.assertEqual(self.c.ls_faults(),0)
        return (out,r) if right else out
    def assertLevel(self,out,level,delta=2e-4):
        self.assertAlmostEqual(min(out),level,delta=delta);self.assertAlmostEqual(max(out),level,delta=delta)
    def test_on_blends_and_off_is_the_clean_guitar(self):
        c=self.c;self.start(GAIN,RAINSEL);c.ls_set(0,0,3.0);c.ls_enable(0,1)
        self.run_blocks(60);self.assertLevel(self.run_blocks(2),.25)       # OFF: not the x3 gain
        c.ls_enable(1,1);self.run_blocks(60);self.assertLevel(self.run_blocks(2),.25*.5+.75*.5)
        for dry,wet in ((100,0),(0,100),(150,20)):
            c.ls_set(1,0,float(dry));c.ls_set(1,1,float(wet));self.run_blocks(80)
            self.assertLevel(self.run_blocks(2),.25*dry/100+.75*wet/100)
        c.ls_enable(1,0);self.run_blocks(60);self.assertLevel(self.run_blocks(2),.25)
    def test_blocks_after_it_still_play(self):
        c=self.c;self.start(GAIN,RAINSEL,GAIN);c.ls_set(0,0,3.0);c.ls_set(2,0,2.0)
        for s in (0,2):c.ls_enable(s,1)
        self.run_blocks(80);self.assertLevel(self.run_blocks(2),.5)
    def test_switching_with_nothing_before_it_is_seamless(self):
        c=self.c;self.start(RAINSEL);self.run_blocks(60)
        for on in (1,0,1,0):
            c.ls_enable(0,on);self.assertLevel(self.run_blocks(5),.25,1e-6)     # also when turned round mid-fade
    def test_dry_is_in_time_with_the_input(self):
        c=self.c;self.start(GAIN,RAINSEL);c.ls_set(1,0,100.0);c.ls_set(1,1,0.0);c.ls_enable(1,1);self.run_blocks(600)
        f=lambda n:((n*7919)%1000)/4000.0
        out=self.run_blocks(6,f)
        for n in range(len(out)):self.assertAlmostEqual(out[n],f(n),delta=2e-4)
    def test_route_commit_keeps_the_block_on_its_own_path(self):
        c=self.c;self.start(GAIN,RAINSEL);c.ls_set(0,0,3.0);c.ls_enable(0,1);c.ls_enable(1,1);self.run_blocks(60)
        self.assertEqual(c.ls_route(chain(GAIN,RAINSEL,GAIN)),1);self.run_blocks(40)
        self.assertEqual(c.ls_transition(),0);self.assertLess(c.ls_wet(1),1.0)
        self.assertLevel(self.run_blocks(2),.5)
    def test_linesel_before_it_follows_wet(self):
        c=self.c;self.start(LINESEL,RAINSEL);c.ls_set(1,0,0.0);c.ls_set(1,1,100.0);c.ls_enable(1,1)
        self.run_blocks(600);self.assertLevel(self.run_blocks(2),.25,1e-3)
        c.ls_enable(1,0);self.run_blocks(60);self.assertLevel(self.run_blocks(2),.25)   # not twice
    def test_stereo_before_it_keeps_its_spread_only_while_on(self):
        c=self.c;self.start(DOUBLER,RAINSEL);c.ls_stereo(1);self.assertEqual(c.ls_side_ok(),1)
        c.ls_enable(0,1);c.ls_enable(1,1);c.ls_set(1,0,0.0);c.ls_set(1,1,100.0)
        f=lambda n:((n*7919)%1000)/4000.0
        self.run_blocks(100,f);l,r=self.run_blocks(4,f,True);self.assertGreater(max(abs(a-b) for a,b in zip(l,r)),.02)
        c.ls_enable(1,0);self.run_blocks(60,f);l,r=self.run_blocks(4,f,True);self.assertEqual(l,r)
        for n in range(len(l)):self.assertAlmostEqual(l[n],f(n),delta=2e-4)
if __name__=='__main__':unittest.main()
