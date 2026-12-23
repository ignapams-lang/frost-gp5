"""SPLIT (ID 84) through the real chain, fw_process and the output packing: path A is what the blocks before it
made, path B starts again from the clean guitar, and they meet at the output or at a RAINSEL."""
import ctypes as ct
import math
import os
import sys
import unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tests'))
import test_rainsel as rs
from test_rainsel import build,chain,GAIN,DOUBLER,LINESEL,RAINSEL
SPLIT,HPF,SLICER=84,37,82
GATE,EQ,CHORUS=1,2,6
noise=lambda n:((n*7919)%1000)/4000.0
class SplitTests(unittest.TestCase):
    start,run_blocks,assertLevel=rs.RainSelTests.start,rs.RainSelTests.run_blocks,rs.RainSelTests.assertLevel
    @classmethod
    def setUpClass(cls):
        c=cls.c=ct.CDLL(str(build(ROOT/('build/split'+('.dll' if os.name=='nt' else '.so')),ROOT/'tests/linesel_host.c',includes=[ROOT/'tests/stubs'])))
        c.line_packed_left.restype=c.line_packed_right.restype=ct.c_int32
        c.line_packed.argtypes=[ct.POINTER(ct.c_int32)]
        c.ls_set.argtypes=[ct.c_uint,ct.c_uint,ct.c_float];c.ls_wet.restype=ct.c_float
    def two(self,*after,a=3.0,b=2.0):
        """GAIN x a (path A), SPLIT, GAIN x b (path B), then the blocks in after; all ON."""
        c=self.c;self.start(GAIN,SPLIT,GAIN,*after);c.ls_set(0,0,20*math.log10(a));c.ls_set(2,0,20*math.log10(b))
        for s in range(3+len(after)):c.ls_enable(s,1)
        self.run_blocks(80)
    def test_on_sums_two_parallel_paths(self):
        c=self.c;self.two();self.assertLevel(self.run_blocks(2),.25*(3*.5+2*.5))     # not 3 x 2
        for a,b in ((100,0),(0,100),(150,20)):
            c.ls_set(1,0,float(a));c.ls_set(1,1,float(b));self.run_blocks(80)
            self.assertLevel(self.run_blocks(2),.25*(3*a+2*b)/100)
    def test_off_plays_path_a_alone(self):
        c=self.c;self.two();c.ls_enable(1,0);self.run_blocks(60);self.assertLevel(self.run_blocks(2),.375)
        c.ls_enable(1,1);self.run_blocks(60);self.assertLevel(self.run_blocks(2),.625)
    def test_both_paths_are_in_time_with_the_input(self):
        c=self.c;self.start(SPLIT);c.ls_enable(0,1);self.run_blocks(80)
        for join in (0,1):
            if join:
                self.start(SPLIT,RAINSEL)
                for s in (0,1):c.ls_enable(s,1)
                for p in (0,1):c.ls_set(1,p,100.0)
                self.run_blocks(600)
            out=self.run_blocks(6,noise)
            for n in range(len(out)):self.assertAlmostEqual(out[n],noise(n),delta=2e-4)
    def test_rainsel_joins_them_for_the_blocks_after_it(self):
        c=self.c;self.two(RAINSEL,GAIN);c.ls_set(4,0,20*math.log10(.5))
        for p in (0,1):c.ls_set(3,p,100.0)
        self.run_blocks(100);self.assertLevel(self.run_blocks(2),.5*.625)
        c.ls_enable(3,0);self.run_blocks(60);self.assertLevel(self.run_blocks(2),.5*.375)      # A alone
    def test_stereo_width_puts_a_left_and_b_right(self):
        c=self.c;self.two();c.ls_stereo(1);self.run_blocks(3);l,r=self.run_blocks(2,right=True)
        self.assertLevel(l,.75);self.assertLevel(r,.5)
        c.ls_set(1,2,0.0);self.run_blocks(80);l,r=self.run_blocks(2,right=True);self.assertLevel(l,.625);self.assertEqual(l,r)
        c.ls_set(1,2,100.0);c.ls_enable(1,0);self.run_blocks(80);l,r=self.run_blocks(2,right=True);self.assertLevel(l,.375);self.assertEqual(l,r)
    def test_width_through_a_rainsel_needs_mono_safe_blocks_after_it(self):
        c=self.c
        for after,wide in (((RAINSEL,),1),((RAINSEL,GAIN),0),((RAINSEL,SLICER),0)):
            self.two(*after);c.ls_stereo(1)
            if len(after)>1:c.ls_enable(4,0)
            for p in (0,1):c.ls_set(3,p,100.0)
            self.run_blocks(100);l,r=self.run_blocks(2,right=True)
            if wide:self.assertLevel(l,.75);self.assertLevel(r,.5)
            else:self.assertLevel(l,.625);self.assertEqual(l,r)
    def test_stereo_effect_in_path_b_keeps_its_spread(self):
        c=self.c;self.start(SPLIT,DOUBLER);c.ls_stereo(1);self.assertEqual(c.ls_side_ok(),1)
        for s in (0,1):c.ls_enable(s,1)
        c.ls_set(0,2,0.0);c.ls_set(0,0,0.0);c.ls_set(0,1,100.0)
        self.run_blocks(100,noise);l,r=self.run_blocks(4,noise,True);self.assertGreater(max(abs(a-b) for a,b in zip(l,r)),.02)
    def test_two_splits_make_three_paths(self):
        c=self.c;self.start(GAIN,SPLIT,GAIN,SPLIT,GAIN)
        for s,g in ((0,3.0),(2,2.0),(4,.5)):c.ls_set(s,0,20*math.log10(g))
        for s in (1,3):
            for p in (0,1):c.ls_set(s,p,100.0)
        for s in range(5):c.ls_enable(s,1)
        c.ls_set(0,0,0.0);self.run_blocks(100);self.assertLevel(self.run_blocks(2),.25*(1+2+.5))
    def test_linesel_off_in_path_b_still_leaves_by_the_tap(self):
        c=self.c;self.start(GAIN,SPLIT,LINESEL);c.ls_set(0,0,20*math.log10(3.0));c.ls_enable(0,1);c.ls_enable(1,1);self.run_blocks(80)
        self.assertLevel(self.run_blocks(2),.375+.25)          # B straight to the output, at OUT LEVEL
    def test_route_change_fades_without_a_jump(self):
        c=self.c;self.two();self.assertEqual(c.ls_route(chain(GAIN,SPLIT,GAIN,GAIN)),1)
        out=self.run_blocks(60);self.assertEqual(c.ls_transition(),0)
        self.assertLess(max(abs(a-b) for a,b in zip(out,out[1:])),.02);self.assertLess(c.ls_wet(1),1.0)
        self.assertLevel(self.run_blocks(2),.625)
    def test_two_amps_in_parallel_are_the_sum_of_each_alone(self):
        """Two heads in one chain keep their own state: B starts from the clean guitar, not from A's sound."""
        c=self.c;US,CHIME=45,47;f=lambda n:.15*math.sin(n*.063)+.05*math.sin(n*.211)
        def play(*types):
            self.start(*types)
            for s in range(len(types)):c.ls_enable(s,1)
            return self.run_blocks(150,f)[-1280:]
        a,b,both=play(US),play(CHIME),play(US,SPLIT,CHIME)
        self.assertGreater(max(abs(x-y) for x,y in zip(a,b)),.01)
        for x,y,z in zip(a,b,both):self.assertAlmostEqual(z,.5*x+.5*y,delta=5e-4)
    def tap_b(self,*types):
        """Play types with every block ON and each SPLIT before the last one set to MODE TAP B; the rest at defaults."""
        c=self.c;self.start(*types);splits=[i for i,t in enumerate(types) if t==SPLIT]
        for s in range(len(types)):c.ls_enable(s,1)
        for s in splits[:-1]:c.ls_set(s,3,1.0)
        return splits
    def test_tap_b_starts_path_b_where_it_is(self):
        """GAIN x2 (shared), TAP B, GAIN x3 (path A), SPLIT, GAIN x0.5 (path B): the x2 reaches both paths once."""
        c=self.c;self.tap_b(GAIN,SPLIT,GAIN,SPLIT,GAIN)
        for s,g in ((0,2.0),(2,3.0),(4,.5)):c.ls_set(s,0,20*math.log10(g))
        self.run_blocks(100);self.assertLevel(self.run_blocks(2),.25*(2*3*.5+2*.5*.5))
        c.ls_set(1,3,0.0);self.run_blocks(100)                 # MODE SPLIT again: two SPLITs, three paths
        self.assertLevel(self.run_blocks(2),.25*((2*.5+3*.5)*.5+.5*.5))   # (A1 + B1 x AMP B) x AMP A + B2 x AMP B
    def test_tap_b_alone_changes_nothing(self):
        c=self.c;self.tap_b(GAIN,SPLIT);c.ls_set(1,3,1.0);c.ls_set(0,0,20*math.log10(2.0))
        for on in (1,0):
            c.ls_enable(1,on);self.run_blocks(60)
            self.assertLevel(self.run_blocks(2),.5)        # its footswitch and knobs do nothing either
            out=self.run_blocks(6,noise)
            for n in range(len(out)):self.assertAlmostEqual(out[n],2*noise(n),delta=4e-4)
    def test_tap_b_follows_its_footswitch_not(self):
        c=self.c;self.tap_b(GAIN,SPLIT,GAIN,SPLIT,GAIN)
        for s,g in ((0,2.0),(2,3.0),(4,.5)):c.ls_set(s,0,20*math.log10(g))
        self.run_blocks(100);c.ls_enable(1,0);self.run_blocks(100)
        self.assertLevel(self.run_blocks(2),.25*(2*3*.5+2*.5*.5))
    def shared(self,ending,*types):
        """The same chain played as two whole chains, one per amp, then as one chain that shares what types put
        before the TAP B: the parallel chain must be the mix of the two, with nothing played twice."""
        c=self.c;US,CHIME=45,47;f=lambda n:.15*math.sin(n*.063)+.05*math.sin(n*.211)
        def play(*chain_types):
            self.tap_b(*chain_types);return self.run_blocks(150,f)[-1280:]
        a=play(*types,*ending(US));b=play(*types,*ending(CHIME))
        both=play(*types,SPLIT,*ending(US),SPLIT,*ending(CHIME))
        self.assertGreater(max(abs(x-y) for x,y in zip(a,b)),.01)
        for x,y,z in zip(a,b,both):self.assertAlmostEqual(z,.5*x+.5*y,delta=5e-4)
    def test_nene_silva_eq_mod_then_gate_and_amp_on_each_path(self):
        """EQ, MOD -> [A: GATE, AMP] + [B: GATE, AMP]: EQ, CHORUS, TAP B, GATE, US, SPLIT, GATE, CHIME."""
        self.shared(lambda amp:(GATE,amp),EQ,CHORUS)
    def test_nene_silva_eq_mod_gate_then_an_amp_on_each_path(self):
        """EQ, MOD, GATE -> [A: AMP] + [B: AMP]: EQ, CHORUS, GATE, TAP B, US, SPLIT, CHIME."""
        self.shared(lambda amp:(amp,),EQ,CHORUS,GATE)
if __name__=='__main__':unittest.main()
