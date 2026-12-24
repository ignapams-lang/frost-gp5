"""Bluetooth Classic spike, milestone A: the sync word of the inquiry access code, the FHS payload and the EIR
(firmware/controller/bt_classic_baseband.h), against the Core specification's sample data. Host checks only."""
import ctypes as ct
import os
from pathlib import Path
import sys
import unittest
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from host import build

def rev64(v):return int(format(v,'064b')[::-1],2)
def field(b,at,n):
    v=int.from_bytes(bytes(b),'little');return (v>>at)&((1<<n)-1)

class BtClassicBasebandTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        c=cls.c=ct.CDLL(str(build(ROOT/('build/bt_classic_baseband'+('.dll' if os.name=='nt' else '.so')),ROOT/'tests/bt_classic_baseband_host.c')))
        c.btb_sync.restype=ct.c_uint64;c.btb_sync.argtypes=[ct.c_uint32]
    def test_sync_words_match_the_specification_sample_data(self):
        # Core spec sample data, written MSB first in air order
        for lap,word in ((0x000000,0x7E7041E34000000D),(0xFFFFFF,0xE758B5227FFFFFF2),(0x9E8B33,0x475C58CC73345E72)):
            self.assertEqual(rev64(self.c.btb_sync(lap)),word,hex(lap))
    def test_sync_word_carries_the_lap_after_the_parity(self):
        pn=0x83848D96BBCC54FC
        for lap in (0x9E8B33,0x123456,0xC0FFEE):
            self.assertEqual(((self.c.btb_sync(lap)^pn)>>34)&0xFFFFFF,lap^((pn>>34)&0xFFFFFF))
    def test_fhs_fields_sit_where_the_specification_puts_them(self):
        bd=(ct.c_uint8*6)(0x33,0x8B,0x9E,0x5A,0x34,0x12);out=(ct.c_uint8*18)()
        self.c.btb_fhs(out,bd,0x240414,1,0x2ABCDEF,1,1)
        lap=0x9E8B33
        self.assertEqual(field(out,0,34),self.c.btb_sync(lap)&((1<<34)-1))
        self.assertEqual(field(out,34,24),lap)
        self.assertEqual(field(out,58,1),1)       # EIR follows
        self.assertEqual(field(out,60,2),1)       # SR = R1
        self.assertEqual(field(out,62,2),2)       # reserved 10
        self.assertEqual(field(out,64,8),0x5A)    # UAP
        self.assertEqual(field(out,72,16),0x1234) # NAP
        self.assertEqual(field(out,88,24),0x240414)
        self.assertEqual(field(out,112,3),1)
        self.assertEqual(field(out,115,26),0x2ABCDEF)
        self.assertEqual(field(out,141,3),0)
    def test_eir_lists_the_name_and_the_audio_sink(self):
        out=(ct.c_uint8*240)();n=self.c.btb_eir(out,240,b'Frost');b=bytes(out)
        ads=[];i=0
        while i<len(b) and b[i]:
            ads.append((b[i+1],b[i+2:i+1+b[i]]));i+=1+b[i]
        self.assertEqual(i,n)
        self.assertEqual(ads,[(0x09,b'Frost'),(0x03,bytes((0x0B,0x11)))])
        self.assertTrue(all(v==0 for v in b[n:]))
        self.assertEqual(self.c.btb_eir(out,7,b'Frost'),0)   # too small: nothing half written

if __name__=='__main__':
    unittest.main()
