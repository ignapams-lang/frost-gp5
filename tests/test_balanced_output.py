"""OUTPUT MODE BALANCED through the real DSP code (tests/line_host.c, the
LINE_TEST build): fw_process packs the mono signal on the left and the same
signal negated (before packing) on the right, sample for sample; MONO and
STEREO packing is unchanged. The global settings word is set with the real
controller-to-DSP command 0x7f4a: bit 0 stereo, bit 1 global bypass, bit 2
balanced."""
import ctypes as ct
import os
import struct
import sys
import unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from host import build
MONO,STEREO,BYPASS,BALANCED=0,1,2,4
APPLIED,BAD_VALUE=0,10
def unpack(word):return struct.unpack('<f',struct.pack('<i',word))[0]
class BalancedOutputTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        c=cls.lib=ct.CDLL(str(build(ROOT/('build/balanced_output'+('.dll' if os.name=='nt' else '.so')),ROOT/'tests/line_host.c',includes=[ROOT/'tests/stubs'])))
        c.line_sample.restype=ct.c_int32;c.line_right_sample.restype=ct.c_int32
        c.line_packed_left.restype=ct.c_int32;c.line_packed_right.restype=ct.c_int32
        c.line_packed.argtypes=[ct.POINTER(ct.c_int32)]
        c.protocol_send.argtypes=[ct.c_uint32,ct.POINTER(ct.c_uint8),ct.c_uint]
    def setUp(self):self.lib.line_init()
    def set_flags(self,flags):
        """Global settings SET (0x7f4a); returns (status, mode word) from the reply."""
        c=self.lib;p=struct.pack('<HH6I',0x7f4a,28,1,77,1,0,0,flags);a=(ct.c_uint8*len(p))(*p)
        self.assertEqual(c.protocol_send(0x7f4a,a,len(p)),1)
        reply=bytes(c.protocol_reply(i) for i in range(32))
        return struct.unpack_from('<I',reply,12)[0],struct.unpack_from('<I',reply,24)[0]
    def packed(self,x):
        """One fw_process block: the (left, right) float samples packed in the int32 buffers."""
        c=self.lib;c.line_packed((ct.c_int32*64)(*x))
        return ([unpack(c.line_packed_left(i)) for i in range(64)],
                [unpack(c.line_packed_right(i)) for i in range(64)])
    def test_packed_balanced_right_is_minus_left_and_mono_stereo_unchanged(self):
        dc=[int(0.3*2147483648)]*64;outs={}
        for flags in (MONO,STEREO,BALANCED):
            self.lib.line_init();self.assertEqual(self.set_flags(flags),(APPLIED,flags))
            for _ in range(40):self.packed(dc)   # settle the default chain on a steady input
            outs[flags]=self.packed(dc)
        mono=outs[MONO];stereo=outs[STEREO];balanced=outs[BALANCED]
        self.assertGreater(max(abs(v) for v in mono[0]),0.1)
        self.assertEqual(mono[0],mono[1])                 # MONO: the same signal on both outputs
        self.assertEqual(stereo,mono)                     # STEREO: unchanged (no side source in this chain)
        self.assertEqual(balanced[0],mono[0])             # BALANCED: left is the mono signal, unchanged
        self.assertEqual(balanced[1],[-v for v in mono[0]])
        self.lib.line_init();self.assertEqual(self.set_flags(16)[0],BAD_VALUE)   # unknown flag bits rejected
    def test_ping_chain_stereo_still_spreads_and_balanced_runs_mono(self):
        def run(flags):
            self.lib.line_init();self.assertEqual(self.lib.line_ping(),1)
            self.assertEqual(self.set_flags(flags),(APPLIED,flags))
            for _ in range(10):self.packed([0]*64)        # enable fade and parameter smoothing settle
            left,right=[],[]
            for b in range(80):                            # a short burst, then echoes in silence
                l,r=self.packed([int(0.3*2147483648) if b*64+i<200 else 0 for i in range(64)])
                left+=l;right+=r
            return left,right
        mono=run(MONO);stereo=run(STEREO);balanced=run(BALANCED)
        self.assertEqual(mono[0],mono[1])
        self.assertGreater(max(abs(v) for v in mono[0][300:]),0.05)          # the echoes are there
        self.assertTrue(any(l!=r for l,r in zip(stereo[0][300:],stereo[1][300:])))   # STEREO still spreads them
        self.assertGreater(max(abs(v) for v in stereo[0][300:]),0.05)
        self.assertEqual(balanced[0],mono[0])             # BALANCED: mono chain, left unchanged
        self.assertEqual(balanced[1],[-v for v in mono[0]])
    def test_balanced_pcm_after_bypass_and_fault_zeroes_both(self):
        """Through fw_output_block (output level included): balanced+bypass gives the dry
        input on the left and its negation on the right at unity level, and a numeric
        fault still zeroes both channels."""
        c=self.lib;self.assertEqual(self.set_flags(BALANCED|BYPASS),(APPLIED,BALANCED|BYPASS))
        inp=268435456
        for _ in range(257):self.assertEqual(c.line_block(inp,65536,0),1)   # output gain ramps to unity
        self.assertEqual([c.line_sample(i) for i in range(64)],[inp]*64)
        self.assertEqual([c.line_right_sample(i) for i in range(64)],[-inp]*64)
        c.line_eq_nan()
        for _ in range(2):
            self.assertEqual(c.line_block(inp,65536,0),1)
            self.assertEqual([c.line_sample(i) for i in range(64)],[0]*64)
            self.assertEqual([c.line_right_sample(i) for i in range(64)],[0]*64)
if __name__=='__main__':unittest.main()
