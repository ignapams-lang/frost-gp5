"""LINE SELECTOR (ID 78) through the real chain, fw_process and the output packing: ON feeds the next
blocks, OFF goes straight to the output while the blocks after it get silence."""
import ctypes as ct
import math
import os
import struct
import sys
import unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from host import build
GAIN,DELAY,EMPTY,LINESEL,SLOTS=0,5,255,78,9
IDLE=0
def unpack(word):return struct.unpack('<f',struct.pack('<i',word))[0]
def chain(*types):return (ct.c_uint*SLOTS)(*(list(types)+[EMPTY]*(SLOTS-len(types))))
class LineSelTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        c=cls.c=ct.CDLL(str(build(ROOT/('build/linesel'+('.dll' if os.name=='nt' else '.so')),ROOT/'tests/linesel_host.c',includes=[ROOT/'tests/stubs'])))
        c.line_packed_left.restype=c.line_packed_right.restype=ct.c_int32
        c.line_packed.argtypes=[ct.POINTER(ct.c_int32)]
        c.ls_set.argtypes=[ct.c_uint,ct.c_uint,ct.c_float]
        c.protocol_send.argtypes=[ct.c_uint32,ct.POINTER(ct.c_uint8),ct.c_uint]
    def start(self,*types):self.assertEqual(self.c.ls_configure(chain(*types)),1)
    def run_blocks(self,n,level=0.25):
        out=[]
        x=(ct.c_int32*64)(*([int(level*2147483648)]*64))
        for _ in range(n):
            self.c.line_packed(x)
            out+=[unpack(self.c.line_packed_left(i)) for i in range(64)]
        self.assertEqual(self.c.ls_faults(),0)
        return out
    def assertLevel(self,out,level,delta=2e-4):
        self.assertAlmostEqual(min(out),level,delta=delta);self.assertAlmostEqual(max(out),level,delta=delta)
    def test_off_goes_to_the_output_and_on_through_the_next_block(self):
        c=self.c;self.start(LINESEL,GAIN);c.ls_set(1,0,3.0);c.ls_enable(1,1)
        self.run_blocks(60);self.assertLevel(self.run_blocks(2),.25)      # OFF: past the x3 gain
        c.ls_enable(0,1);self.run_blocks(60);self.assertLevel(self.run_blocks(2),.75)
        self.assertEqual(c.ls_used(),0)                                     # nothing leaves the chain while ON
        c.ls_enable(0,0);self.run_blocks(60);self.assertLevel(self.run_blocks(2),.25)
    def test_levels(self):
        c=self.c;self.start(LINESEL);c.ls_set(0,0,50.0);c.ls_set(0,1,150.0)
        self.run_blocks(80);self.assertLevel(self.run_blocks(2),.375)
        c.ls_enable(0,1);self.run_blocks(80);self.assertLevel(self.run_blocks(2),.125)
    def test_switching_at_unity_is_seamless(self):
        c=self.c;self.start(LINESEL);self.run_blocks(60)
        for on in (1,0,1,0):
            c.ls_enable(0,on);self.assertLevel(self.run_blocks(5),.25,1e-6)     # also when turned round mid-fade
    def test_delay_after_it_rings_out_when_off(self):
        c=self.c;self.start(LINESEL,DELAY);c.ls_enable(1,1);c.ls_enable(0,1)
        c.ls_set(1,0,100.0);c.ls_set(1,2,0.5)
        self.run_blocks(600);c.ls_enable(0,0)
        self.run_blocks(20,0.0);tail=self.run_blocks(60,0.0)
        self.assertGreater(max(abs(v) for v in tail),.01)                     # echoes of the past
        self.run_blocks(4000);self.assertLevel(self.run_blocks(4),.25,1e-3)      # then only the straight signal
    def test_two_selectors_and_global_bypass(self):
        c=self.c;self.start(LINESEL,GAIN,LINESEL,GAIN)
        for s in (1,3):c.ls_set(s,0,2.0);c.ls_enable(s,1)
        c.ls_enable(0,1);self.run_blocks(80);self.assertLevel(self.run_blocks(2),.5)    # out at the second
        c.ls_enable(0,0);self.run_blocks(80);self.assertLevel(self.run_blocks(2),.25)   # out at the first
        c.ls_set(0,1,40.0);self.run_blocks(80);self.assertLevel(self.run_blocks(2),.1)
        p=struct.pack('<HH6I',0x7f4a,28,1,77,1,0,0,2);c.protocol_send(0x7f4a,(ct.c_uint8*len(p))(*p),len(p))
        self.run_blocks(2);self.assertLevel(self.run_blocks(2),.25)          # global bypass: the dry input
    def test_route_change_fades_the_straight_signal_too(self):
        c=self.c;self.start(LINESEL,GAIN);self.run_blocks(60)
        self.assertEqual(c.ls_route(chain(LINESEL,GAIN,GAIN)),1)
        out=[]
        while True:
            out+=self.run_blocks(1)
            if c.ls_transition()==IDLE:break
            self.assertLess(len(out),64*200)
        self.assertLess(min(out),.003)                                          # through silence
        self.assertLess(max(abs(b-a) for a,b in zip(out,out[1:])),.005)           # no step, so no click
        self.assertLevel(self.run_blocks(3),.25)
    def test_an_invalid_signal_faults_and_leaves_nothing_behind(self):
        c=self.c;self.start(GAIN,GAIN,LINESEL);c.ls_set(2,1,150.0)
        for s in (0,1):c.ls_set(s,0,4.0);c.ls_enable(s,1)
        x=(ct.c_int32*64)(*([int(.9*2147483648)]*64))                         # 14.4, x1.5 = over the +/-16 limit
        for _ in range(60):c.line_packed(x)
        self.assertNotEqual(c.ls_faults(),0);self.assertEqual(c.ls_used(),0)
if __name__=='__main__':unittest.main()
