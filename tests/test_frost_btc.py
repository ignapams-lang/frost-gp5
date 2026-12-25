"""Frost's own Bluetooth Classic link (firmware/controller/frost_btc.c) against a simulated radio and caller."""
import ctypes as ct
import os
from pathlib import Path
import struct
import sys
import unittest
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from host import build
NAMES='''calls fhs fhs_bad unfinished first first_none links lost offset fine_lt link_ms link_ms_most windows synced missed late
poll null lmp other bad last_status last_lmp gap_most errors why where resets skipped irqs half half_fhs
put sent dropped repeats ops0 ops1 ops2 ops3 searched quiet64 quiet128 quiet256 quiet512 quiet_slots quiet_heard'''.split()
OFF,SCAN,FIRST,LINK,GAVE_UP=range(5)
CLK=0x7FFFFFF

class FrostBtc(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        c=cls.c=ct.CDLL(str(build(ROOT/('build/frost_btc'+('.dll' if os.name=='nt' else '.so')),ROOT/'tests/frost_btc_host.c',
            flags=('-DFROST_LMP_HOST',*(str(ROOT/'firmware/controller'/n) for n in('frost_lmp.c','frost_ssp.c','frost_l2cap.c','frost_sdp.c','frost_avdtp.c','frost_a2dp.c'))))))
        c.sim_start.argtypes=[ct.c_uint32,ct.c_uint32,ct.c_double,ct.c_double,ct.c_int,ct.c_double]
        c.sim_run.argtypes=[ct.c_double,ct.c_double]
        c.sim_true_offset.restype=c.sim_reg.restype=ct.c_uint32
    def start(self,our=1000,theirs=777778,phase=300.0,ppm=0.0,every=1,delay=60.0):
        self.c.sim_start(our,theirs,phase,ppm,every,delay)
    def set(self,call=0,silent=0,wedge=0,fault=0,parity=0,corrupt=0,only=0):self.c.sim_set(call,silent,wedge,fault,parity,corrupt,only)
    def run_ms(self,ms,loop=200.0):self.c.sim_run(ms,loop)
    def report(self):
        words=[]
        for page in (0,1,2):
            p=(ct.c_uint8*72)();self.assertEqual(self.c.sim_report(p,page),72)
            b=bytes(p);self.assertEqual(b[:4],bytes((0x7E,0x5B,0x0E,page)));words+=struct.unpack('<16I',b[8:])
        r=dict(zip(NAMES,words));r['state']=b[4];return r

    def test_the_place_of_a_packet_at_the_edges_of_our_slot(self):
        o,p=ct.c_uint32(),ct.c_uint32()
        for clk,at,f,off,place in ((100,40,68,60,0),(100,40,67,61,624),(100,40,0,61,557),(100,40,624,60,556),(100,40,692,60,624),
                                   (100,40,693,59,0),(3,CLK,68,4,0),(0,1,68,CLK,0),(0,1,0,0,557)):
            self.c.h_sync(clk,at,f,ct.byref(o),ct.byref(p));self.assertEqual((o.value,p.value),(off,place),(clk,at,f))
    def test_the_window_opens_a_little_before_and_searches_after_a_silence(self):
        def widen(gone,place,off=5):
            o,p=ct.c_uint32(off),ct.c_uint32(place);self.assertEqual(self.c.h_widen(gone,ct.byref(o),ct.byref(p)),60);return o.value,p.value
        self.assertEqual([widen(0,300),widen(159,300),widen(0,4),widen(0,4,CLK)],[(5,291),(5,291),(6,620),(0,620)])
        for gone,far in ((160,8),(800,16),(3200,80)):
            seen={}
            for g in range(gone,gone+40*200 if gone==3200 else gone+100,2):
                if g//40//8==gone//40//8 or gone<3200:seen.setdefault(widen(g,300)[1]-291,0);seen[widen(g,300)[1]-291]+=1
            self.assertEqual({x%8 for x in seen},{0});self.assertLessEqual(max(map(abs,seen)),far+8);self.assertIn(8,seen);self.assertIn(-8,seen);self.assertIn(0,seen)
    def test_waits_without_a_caller(self):
        self.start();self.run_ms(3000);r=self.report()
        self.assertEqual((r['state'],r['calls'],r['errors'],r['resets'],r['late']),(SCAN,0,0,0,0))
        self.assertGreater(r['windows'],130);self.assertEqual(self.c.sim_early(),0)
    def test_the_prepared_memory(self):
        self.start();m=self.c.sim_mem;g=self.c.sim_reg
        self.assertEqual((m(0x100),m(0x11A),m(0x12A),m(0x162),m(0x116)),(5,0x8012,0x0104,0x2808,0x8013))
        self.assertEqual([m(0x11E+i) for i in range(0,10,2)],[0xFFFF]*4+[0x7FFF])
        self.assertEqual((m(0x240),m(0x2A2),m(0x2AC),m(0x114)>>6),(0x24E,0x240,0x3C00,18))
        self.assertEqual((g(0x2C),g(0x98),g(0xB0),g(0x1E0),g(0x00)&0x100),(0x240,0x0F5E,0x81D600E6,0x8028,0x100))
    def check_ten_seconds(self,**k):
        self.start(**k);self.run_ms(60);self.set(call=1);self.run_ms(10500);r=self.report()
        self.assertEqual((r['state'],r['links'],r['lost'],r['errors'],r['resets']),(LINK,1,0,0,0),(k,r))
        self.assertLess(r['gap_most'],3200 if k.get('delay',0)>1000 and k.get('every',1)>1 else 800,k)   # 500 ms, but for a seldom caller and very late interrupts
        self.assertGreater(r['poll'],0);self.assertGreater(r['lmp'],0)
        self.assertEqual((self.c.sim_early(),self.c.sim_wrong_clock()),(0,0));return r
    def test_the_first_messages_are_answered_in_order(self):
        self.addCleanup(self.c.sim_repeat,0)
        for every,repeat in ((1,0),(20,0),(1,1)):
            self.c.sim_repeat(repeat);self.start(every=every);self.run_ms(60);self.set(call=1);self.run_ms(3000);r=self.report()
            log=(ct.c_uint8*400)();n=self.c.sim_replies(log)
            replies=[bytes(log[20*i+1:20*i+1+log[20*i]]) for i in range(n)]
            self.assertEqual([(x[0]>>1,x[0]&1,len(x)) for x in replies],
                             [(38,0,6),(40,0,9),(127,0,12),(3,0,2),(49,1,1),(2,0,17),(4,0,3),(4,0,3)])
            self.assertEqual(replies[1][1:],bytes((0x14,0,0,0,0x18,0,0x18,0x80)))   # one slot, adaptive hopping, tells how it hears the channels
            self.assertEqual(replies[3][1],51);self.assertEqual(replies[5][1:],b'\0\x0bFrost Audio\0\0\0')
            self.assertEqual((replies[6][1:],replies[7][1:]),(bytes((19,0x1A)),bytes((11,6))))    # no role switch; no key
            self.assertEqual((r['put'],r['sent'],r['lmp'],r['repeats']),(8,8,8,8*repeat))
    def test_ten_seconds_at_every_phase(self):
        for phase in (0.0,1.0,67.0,68.0,69.0,300.0,556.0,557.0,612.0,624.0):
            for theirs in (777778,777779):self.check_ten_seconds(phase=phase,theirs=theirs)
    def test_ten_seconds_with_the_clocks_apart(self):
        for ppm in (-40.0,-20.0,20.0,40.0):
            for every in (1,20):self.check_ten_seconds(ppm=ppm,every=every)
    def test_a_caller_that_talks_seldom_is_heard_at_every_phase(self):
        for phase in range(0,1250,31):
            for ppm in (-40.0,40.0):
                for delay in (20.0,400.0,1300.0):self.check_ten_seconds(phase=float(phase),ppm=ppm,every=20,delay=delay)
    def test_the_clock_difference_is_the_callers(self):
        for phase in (0.0,300.0,560.0,624.0):
            r=self.check_ten_seconds(phase=phase);self.assertLessEqual(abs(r['offset']-self.c.sim_true_offset()),1)
    def test_the_first_poll_heard_only_after_some_turns(self):
        for turns in range(15):
            for phase in (0.0,300.0,560.0,624.0):
                self.start(phase=phase);self.run_ms(60);self.set(call=1);self.c.sim_first(turns);self.run_ms(3000);r=self.report()
                self.assertEqual((r['state'],r['links'],r['lost'],self.c.sim_wrong_clock()),(LINK,1,0,0),(turns,phase,r))
    def test_ten_seconds_over_the_clocks_wrap(self):
        self.check_ten_seconds(our=CLK-4000);self.check_ten_seconds(theirs=CLK-4001);self.check_ten_seconds(our=CLK-300,theirs=CLK-5000)
    def test_a_slow_interrupt_only_skips_windows(self):
        for delay in (5.0,400.0,1300.0,3000.0):self.check_ten_seconds(delay=delay)
    def test_hears_every_turn_with_a_normal_interrupt(self):
        for phase in range(0,625,48):
            r=self.check_ten_seconds(phase=float(phase));self.assertGreater(r['synced'],7700 if 9<phase<490 else 3900,phase)          # of 8000 turns; when it opens later in our slot, our answer reaches into the slot of the next window
    def test_a_busy_main_loop_is_no_matter(self):
        self.start();self.run_ms(60);self.set(call=1);self.run_ms(5000,64000.0);r=self.report()
        self.assertEqual((r['state'],r['resets']),(LINK,0))
    def test_a_silent_caller_is_dropped_and_the_next_one_taken(self):
        self.start();self.run_ms(60);self.set(call=1);self.run_ms(1000);self.set(silent=1);self.run_ms(1500)
        self.assertEqual(self.report()['state'],LINK)
        self.run_ms(1000);r=self.report();self.assertEqual((r['state'],r['lost'],r['errors']),(SCAN,1,0));self.assertGreater(r['link_ms'],2000)
        self.set(call=1);self.run_ms(500);r=self.report();self.assertEqual((r['state'],r['links']),(LINK,2))
    def test_a_caller_that_never_polls(self):
        self.start();self.run_ms(60);self.set(call=1,silent=1);self.run_ms(200);r=self.report()
        self.assertEqual((r['state'],r['fhs'],r['first'],r['first_none'],r['links']),(SCAN,1,1,1,0))
    def test_a_short_silence_is_survived(self):
        self.start(ppm=30.0);self.run_ms(60);self.set(call=1);self.run_ms(500);self.set(silent=1);self.run_ms(1500);self.set();self.run_ms(500)
        r=self.report();self.assertEqual((r['state'],r['links'],r['lost']),(LINK,1,0));self.assertGreater(r['gap_most'],2300)
    def test_a_wrong_fhs_goes_back_to_wait(self):
        self.start();self.run_ms(60);self.set(call=1,parity=1);self.run_ms(100);r=self.report()
        self.assertEqual((r['state'],r['fhs'],r['fhs_bad'],r['first']),(SCAN,0,1,0))
        self.set(call=1,corrupt=1);self.run_ms(100);r=self.report();self.assertEqual((r['fhs'],r['bad'],r['state']),(0,1,SCAN))
    def test_a_call_that_stops_half_way(self):
        self.start();self.run_ms(60);self.set(call=1,only=1);self.run_ms(30);self.set();self.run_ms(200);r=self.report()
        self.assertEqual((r['state'],r['unfinished'],r['resets']),(SCAN,1,0))
        self.set(call=1);self.run_ms(300);self.assertEqual(self.report()['state'],LINK)
    def test_an_error_restarts_the_core_and_five_more_give_up(self):
        self.start();self.run_ms(60);self.set(call=1);self.run_ms(300);self.set(fault=1);self.run_ms(50);r=self.report()
        self.assertEqual((r['state'],r['errors'],r['why'],r['where']&15),(SCAN,1,8,LINK))
        self.set(call=1);self.run_ms(300);self.assertEqual(self.report()['state'],LINK)
        for _ in range(5):self.set(fault=1);self.run_ms(50)
        r=self.report();self.assertEqual((r['state'],r['errors']),(GAVE_UP,6));self.assertEqual(self.c.sim_reg(0)&0x100,0)
    def test_windows_that_never_end(self):
        self.start();self.set(wedge=1);self.run_ms(150);r=self.report()
        self.assertGreater(r['resets'],0);self.assertEqual(r['why'],0xFFFFFFFF)
    def test_the_cipher_trial_writes_only_where_it_may(self):
        t=lambda key,rev,a,b,c,d:self.c.sim_try(struct.pack('<HBHHHH',key,rev,a,b,c,d))
        order=lambda key,rev:b''.join((w[::-1] if rev&2 else w) for w in ([key[i:i+2] for i in range(0,16,2)][::-1 if rev&1 else 1]))
        self.assertEqual(order(key:=bytes(range(16)),3),key[::-1])
        for bad in ((0xFE,0,0,0,0,0),(0x158,0,0,0,0,0),(0x1000,0,0,0,0,0),(0x12D,0,0,0,0,0),(0,4,0,0,0,0),(0,0,0x166,1,0,0),(0,0,0,0,0x40,1)):self.assertEqual(t(*bad),0,bad)
        self.addCleanup(t,0,0,0,0,0,0);key=bytes(range(16))
        for rev in range(4):
            self.start();self.run_ms(60);self.assertEqual(t(0x12C,rev,0x108,0x1800,0,0),1);self.c.sim_cipher(key);self.assertEqual(self.c.sim_mem(0x12C),0)     # no link yet
            self.set(call=1);self.run_ms(500);before=self.c.sim_mem(0x108);self.c.sim_cipher(key)
            got=b''.join(struct.pack('<H',self.c.sim_mem(0x12C+i)) for i in range(0,16,2));self.assertEqual(got,order(key,rev))
            self.assertEqual(self.c.sim_mem(0x108),before|0x1800)
            p=(ct.c_uint8*72)()
            for page in (3,4):self.c.sim_report(p,page);self.assertEqual(bytes(p[8:]),bytes(64))              # no key goes out
            self.assertEqual(t(0xF5E,rev,0x128,0x40,0,0),1);self.assertEqual((self.c.sim_mem(0x108),self.c.sim_mem(0x12C),self.c.sim_mem(0x128)),(before,0,0x40))
            got=b''.join(struct.pack('<H',self.c.sim_mem(0xF5E+i)) for i in range(0,16,2));self.assertEqual(got,order(key,rev))
            self.run_ms(100);self.assertEqual(self.report()['state'],LINK)
    def test_a_long_silence_of_the_caller_is_counted_and_that_we_listened(self):
        self.start();self.run_ms(60);self.set(call=1);self.run_ms(1000);a=self.report();self.set(silent=1);self.run_ms(300);self.set();self.run_ms(500);r=self.report()
        d={k:r[k]-a[k] for k in r if k.startswith('quiet')};self.assertEqual((d['quiet64'],d['quiet128'],d['quiet256'],d['quiet512'],r['lost']),(0,0,1,0,0))
        self.assertAlmostEqual(d['quiet_slots'],480,delta=8);self.assertAlmostEqual(d['quiet_heard'],240,delta=8)
    def test_the_tool_reads_the_same_names(self):
        import bt_own;self.assertEqual(bt_own.NAMES,NAMES)
        self.start();self.run_ms(60);self.set(call=1);self.run_ms(3000)
        pages=[]
        for page in (0,1,2):
            p=(ct.c_uint8*72)();self.c.sim_report(p,page);pages.append(bytes(p))
        r=bt_own.parse(pages);self.assertEqual((r['state'],r['links'],r['lt_addr']),(LINK,1,5));self.assertGreater(r['linked_s'],2.5)
    def test_the_service_channel_opens_and_a_question_is_answered(self):
        sig=lambda code,ident,body:struct.pack('<HHBBH',4+len(body),1,code,ident,len(body))+body
        def frames():
            b=(ct.c_uint8*600)();n=self.c.sim_came(b);b=bytes(b[:n]);out=[];i=0
            while i<n:
                k=b[i]>>3;piece=b[i+1:i+1+k];i+=1+k
                if b[i-1-k]&3==2:out.append(piece)
                else:out[-1]+=piece
            return out
        def say(b):
            for i in range(0,len(b),17):self.c.sim_piece(1 if i else 2,b[i:i+17],len(b[i:i+17]))
            self.run_ms(400)
        self.addCleanup(self.c.sim_repeat,0)
        for repeat in (0,1):
            self.start();self.set(call=1);self.run_ms(900);self.c.sim_repeat(repeat)
            say(sig(2,0x78,struct.pack('<HH',1,0x40)))                                          # connect: SDP
            f=frames();self.assertEqual(f[0][4:6],bytes((3,0x78)));dcid,scid,res=struct.unpack('<HHH',f[0][8:14]);self.assertEqual((scid,res),(0x40,0))
            say(sig(4,0x79,struct.pack('<HH',dcid,0)))
            ours=next(x for x in frames() if x[4]==4)
            say(sig(5,ours[5],struct.pack('<HHH',dcid,0,0)))
            q=bytes((6,0,1,0,15,0x35,3,0x19,0x11,0x0B,0,100,0x35,5,0x0A,0,0,0xFF,0xFF,0))       # everything about the audio sink
            say(struct.pack('<HH',len(q),dcid)+q)
            answer=frames()[-1];self.assertEqual(struct.unpack('<HH',answer[:4]),(len(answer)-4,0x40));self.assertEqual(answer[4],7);self.assertIn(b'Frost Audio',b''.join(frames()[-1:]))
            import bt_own;p=(ct.c_uint8*72)();self.c.sim_report(p,9);d=bt_own.data(p)
            self.assertEqual((d['put']==d['sent'],d['got'],d['twice'],d['full']),(True,5,5*repeat,0))
            a,b=((ct.c_uint8*72)() for _ in range(2));self.c.sim_report(a,5);self.c.sim_report(b,6);e=bt_own.events(a,b)['events'];self.assertEqual((e.count('l2cap-up(0)'),e[-1]),(1,'channel-open(0)'));self.assertEqual(self.report()['errors'],0)
    def test_long_packets_one_after_the_other(self):
        for ours in (0,0x7FFF000):
            for delay in (20.0,120.0):
                self.start(ours,every=3,delay=delay);self.c.sim_big();self.set(call=1);self.run_ms(900)
                import bt_own;p=(ct.c_uint8*72)();self.c.sim_report(p,9);a=bt_own.data(p)['got'];self.run_ms(3000);self.c.sim_report(p,9);d=bt_own.data(p)
                self.assertGreater(d['got']-a,3000/3.75*.97);self.assertEqual(self.report()['errors'],0)          # one every six slots
                self.c.sim_report(p,8);w=struct.unpack('<32H',bytes(p)[8:]);self.assertTrue(all(v&1023 and v>>13==0 for v in w))
    def test_a_longer_or_moved_window_keeps_the_link(self):
        self.addCleanup(self.c.sim_tune,0,60);self.addCleanup(self.c.sim_tune,1,9)
        for half,early in ((60,9),(30,9),(200,9),(60,5),(60,13)):
            self.assertGreaterEqual(self.c.sim_tune(0,half),0);self.assertGreaterEqual(self.c.sim_tune(1,early),0)
            for phase in (0.0,5.0,300.0,620.0):
                self.start(phase=phase);self.set(call=1);self.run_ms(2000);r=self.report()
                self.assertEqual((r['state'],r['links'],r['lost'],r['errors']),(LINK,1,0,0),(half,early,phase))
                self.assertGreater(self.c.sim_heard(),600)          # every other turn at worst, near the edge of our slot
        self.assertEqual((self.c.sim_tune(0,5),self.c.sim_tune(1,200),self.c.sim_tune(9,0),self.c.sim_tune(20,0)),(-1,-1,-1,-1))
    def test_a_modem_trial_goes_back_with_the_next(self):
        self.assertEqual(self.c.sim_tune(9,0x140),-1);self.assertGreaterEqual(self.c.sim_tune(9,0x103),0);self.assertEqual(self.c.sim_tune(10,77),0);self.assertEqual(self.c.sim_tune(10,78),77)
        self.assertEqual((self.c.sim_tune(9,0x104),self.c.sim_tune(9,0x103)),(0,0))
    def test_a_search_finds_it_only_while_pairing(self):
        self.start();self.c.sim_search(3);self.run_ms(500);self.assertEqual(self.report()['searched'],0)
        self.c.sim_pair();self.run_ms(500);r=self.report();self.assertEqual((r['searched'],r['errors'],r['state']),(3,0,SCAN))
        b=(ct.c_uint8*80)();n=self.c.sim_found(b);b=bytes(b);self.assertEqual((n,b[0],b[1]),(17,2,3))
        self.assertEqual(b[20:37],b'\x0c\x09Frost Audio\x03\x03\x0b\x11')
        v=int.from_bytes(b[2:20],'little');self.assertEqual((v>>34&0xFFFFFF,v>>58&1,v>>88&0xFFFFFF),(0x030201,1,0x240414))
        self.set(call=1);self.run_ms(900);self.assertEqual((self.report()['state'],self.report()['links']),(LINK,1))      # calls still get through
        self.start();self.c.sim_pair();self.run_ms(121000);n=self.report()['searched'];self.c.sim_search(3);self.run_ms(300);self.assertEqual(self.report()['searched'],n)
    def test_the_grid_moves_over_our_slot_without_touching_the_next_turns(self):
        for ppm,phase in ((40.0,600.0),(40.0,612.0),(-40.0,30.0),(-40.0,15.0),(-20.0,12.0)):
            self.start(phase=phase,ppm=ppm);self.set(call=1);self.run_ms(3000);r=self.report()
            self.assertEqual((r['state'],r['errors'],r['lost'],self.c.sim_early()),(LINK,0,0,0),(ppm,phase))
    def test_a_late_interrupt_never_writes_the_turn_in_use(self):
        for delay in (60.0,1300.0,2600.0,3900.0,5200.0,7000.0):
            for big in (0,1):
                self.start(delay=delay)
                if big:self.c.sim_big()
                self.set(call=1);self.run_ms(4000);r=self.report()
                self.assertEqual((r['state'],r['errors'],self.c.sim_over()),(LINK,0,0),(delay,big))
    def test_counts_what_it_hears_on_each_channel(self):
        def pages():
            b=b''
            for page in range(10,16):
                p=(ct.c_uint8*72)();self.assertEqual(self.c.sim_report(p,page),72);b+=bytes(p)[8:]
            return struct.unpack('<160H',b[:320]),struct.unpack('<64b',b[320:])
        self.start();self.set(call=1);self.run_ms(500);n0,_=pages();r0=self.report();self.run_ms(500);n1,power=pages();r1=self.report()
        got=[(b-a)&0xFFFF for a,b in zip(n0,n1)]
        self.assertEqual([c for c in range(80) if got[2*c]],[0,26,52,78]);self.assertEqual(sum(got[1::2]),0)
        self.assertGreaterEqual(sum(got[0::2]),(r1['poll']+r1['null']-r0['poll']-r0['null'])//2)      # half of the simulated ones say a channel that is none
        self.assertEqual(power[0],-60)
    def test_tells_which_channels_it_hears_badly(self):
        m=(ct.c_uint8*10)()
        def places(ms):
            self.c.sim_classify(m,ct.c_uint32(ms));return [m[i//4]>>(i%4*2)&3 for i in range(40)]
        self.start();self.assertEqual(places(0),[0]*40)
        self.set(call=1);self.run_ms(500);p=places(1000)
        self.assertEqual({i:v for i,v in enumerate(p) if v},{0:1,13:1,26:1,39:1})     # the simulated channels 0, 26, 52 and 78
        self.set(call=1,corrupt=1);self.run_ms(500);p=places(2000)
        self.assertEqual({i:v for i,v in enumerate(p) if v},{0:3,13:3,26:3,39:3})
        self.assertEqual(places(61999)[13],3);self.assertEqual(places(62000)[13],0)   # after a minute it gets another try
    def test_a_bad_channel_rests_longer_each_time(self):
        m=(ct.c_uint8*10)()
        def place(ms):self.c.sim_classify(m,ct.c_uint32(ms));return m[3]>>2&3      # channels 26 and 27
        self.start();self.set(call=1);self.run_ms(500);place(0);self.set(call=1,corrupt=1);t=1000;rests=[]
        for k in range(6):
            self.run_ms(500);self.assertEqual(place(t),3);n=1
            while place(t+n*60000)==3:n+=1
            rests.append(n);t+=n*60000+1000
        self.assertEqual(rests,[1,2,4,8,16,16])
    def test_every_page_can_be_asked_over_usb(self):
        """The filter of the USB questions (media_io.c) lets through every page there is, and no other number below the commands."""
        import re
        text=(ROOT/'firmware/controller/media_io.c').read_text(encoding='utf-8')
        rule=re.search(r'q\[2\]==0x0e && (\(q\[3\].*\))\)\{',text).group(1).replace('||',' or ').replace('&&',' and ').replace('q[3]','q')
        p=(ct.c_uint8*72)();self.start()
        pages=[k for k in range(256) if self.c.sim_report(p,k)==72]
        self.assertEqual(pages,[k for k in range(16) if eval(rule,{'q':k})]);self.assertEqual(pages,list(range(16)))
        self.assertEqual([k for k in range(16,256) if eval(rule,{'q':k})],[0x10,0x11,0x12,0x21,0x23,0x25])
    def test_changes_channels_with_the_caller(self):
        """At the slot it says or a turn later, on and off, also with long packets, at every phase and over the clock's wrap."""
        for theirs in (0x1000,0x7FFFC00):
            for phase in (0.0,200.0,480.0,600.0):
                for big in (0,1):
                    self.start(0x100,theirs,phase)
                    if big:self.c.sim_big()
                    self.set(call=1);self.run_ms(900);before=self.c.sim_heard()
                    for fewer in (1,0,1):self.c.sim_hop(fewer,100);self.run_ms(300)
                    self.assertEqual(self.report()['state'],LINK);self.assertLessEqual(self.c.sim_deaf(),3,(theirs,phase,big));self.assertGreater(self.c.sim_heard()-before,150)
    def test_fixed_places_are_mapped_and_apart(self):
        """The processor sees the radio's 32 KB only at 0x80000000; anywhere else past 0x20048000 it stops (seen on the pedal)."""
        import re
        c=ROOT/'firmware/controller';used=0x2000+8*0x400                                        # the radio's: the last receive buffer's end
        text=''.join((c/n).read_text(encoding='utf-8') for n in('frost_btc.c','frost_btc_link.c','frost_btc_music.c'))
        self.assertEqual(re.findall('0x2004[89A-Fa-f][0-9A-Fa-f]{3}u',text),[])
        ring=int(re.search(r'bts_ring \(\(uint32_t \*\)(0x\w+)u',text)[1],16)-0x80000000;l2=int(re.search(r'l2 \(\*\(frost_l2cap \*\)(0x\w+)u',text)[1],16)-0x80000000
        words=int(re.search(r'define PRING (\d+)u',text)[1]);self.assertIn('RXDATA(n) (0x2000u + 0x400u * (n))',text);self.assertIn('define RXN 8u',text)
        self.assertLessEqual(used,ring);self.assertLessEqual(ring+4*words,l2);self.assertLessEqual(l2+0x2000,0x8000)
    def test_switched_off_in_the_middle_of_a_link_it_links_again(self):
        self.start();self.set(call=1);self.run_ms(503.3);self.assertEqual(self.report()['state'],LINK)
        self.c.sim_stop();self.run_ms(50);self.c.sim_again();self.set(call=1);self.run_ms(600)
        r=self.report();self.assertEqual((r['state'],r['skipped'],r['errors']),(LINK,0,0))
    def test_stop(self):
        self.start();self.run_ms(60);self.c.sim_stop();self.run_ms(50);r=self.report()
        self.assertEqual((r['state'],self.c.sim_reg(0)&0x100,self.c.sim_reg(0x0C)),(OFF,0,0));self.assertEqual([self.c.sim_mem(4*i) for i in range(16)],[0]*16)

if __name__=='__main__':
    unittest.main()
