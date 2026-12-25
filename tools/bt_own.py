#!/usr/bin/env python3
"""Frost's own Bluetooth Classic link over USB (a --bt-own test image): start it, watch it, stop it.

  bt_own.py start | pair | stop | read | watch [seconds] | share

share: with --ble-beside, how BLE and the link shared the radio's window table (7E 5B 10; frost_bt_share.h).
"""
import struct
import sys
import time
STATES=('off','waiting to be called','called: waiting for the first packet','linked','gave up after core errors')
NAMES='''calls fhs fhs_bad unfinished first first_none links lost offset fine_lt link_ms link_ms_most windows synced missed late
poll null lmp other bad last_status last_lmp gap_most errors why where resets skipped irqs half half_fhs
put sent dropped repeats ops0 ops1 ops2 ops3 searched quiet64 quiet128 quiet256 quiet512 quiet_slots quiet_heard'''.split()

def parse(pages):
    words=[]
    for k,b in enumerate(pages):
        if len(b)<72 or bytes(b[:4])!=bytes((0x7E,0x5B,0x0E,k)):raise ValueError('Not a report of the own Bluetooth link')
        words+=struct.unpack('<16I',bytes(b[8:72]))
    r=dict(zip(NAMES,words));ops=b''.join(struct.pack('<I',r.pop('ops%d'%k)) for k in range(4))
    n=r['lmp'];r['ops']=[ops[k%16] for k in range(max(0,n-16),n)]           # 0x80 on: an extended message
    r['state']=pages[0][4];r['linked_s']=pages[0][5]/4.0
    r['fine'],r['lt_addr']=r['fine_lt']&0xFFFF,r.pop('fine_lt')>>16
    return r

EVENTS='''- link-up connected pairing-started paired pairing-failed auth-answered key-missing central-verified central-key-missing
auth-failed encryption-on encryption-off supervision max-slots-tx max-slots-rx poll-interval detached drop-link link-down overflow packet-table rate-asked'''.split()

EVENTS+=['?']*(0x40-len(EVENTS))+'- l2cap-up l2cap-down channel-open channel-closed channel-refused rx-overflow bad-pdu l2cap-timeout'.split()
EVENTS+=['?']*(0x60-len(EVENTS))+'- signaling-up signaling-down stream-state sbc-configured media-up media-down rejected'.split()
DATA='put sent got twice full media frames bad_frames lost_media rate state played unread dropped dry hops'.split()
def data(b):return dict(zip(DATA,struct.unpack('<16I',bytes(b[8:72]))))        # report page 9

def events(a,b):
    """The link manager's last events, from report pages 5 and 6."""
    n,cipher=struct.unpack('<2I',bytes(b[8:16]));log=struct.unpack('<32H',bytes(a[8:72]))
    names=['%s(%d)'%(EVENTS[v&255] if v&255<len(EVENTS) else v&255,v>>8) for v in(log[k%32] for k in range(max(0,n-32),n))]
    after=['%04x:%04x'%(w>>16,w&0xFFFF) for w in struct.unpack('<12I',bytes(b[20:68]))[:min(b[18],12)]]     # header:status
    return dict(events=names,cipher=cipher,pairing=b[16],keys=b[17],after=after)

SHARE='claims armed refused withheld withdrawn moved resets'.split()
BLE_STATES=('off','advertising','connected')
def share(b):
    """7E 5B 10: BLE's state, then the window table's counters"""
    if len(b)<32 or bytes(b[:3])!=bytes((0x7E,0x5B,0x10)):raise ValueError('Not a report of BLE beside the link (--ble-beside)')
    r=dict(zip(SHARE,struct.unpack('<7I',bytes(b[4:32]))));r['ble']=BLE_STATES[b[3]] if b[3]<3 else b[3]
    if len(b)>=72:r['quiet'],v=struct.unpack('<2I',bytes(b[32:40]));r['stuck'],r['ends_missed']=v&255,v>>8;r['table']=['%x@%d'%(t,a-256 if a>127 else a) for t,a in zip(b[40:56],b[56:72]) if t]
    return r

def show(r):
    print(STATES[r['state']],'| linked now %.1f s'%r['linked_s'],'| longest gap %.0f ms'%(r['gap_most']*0.625))
    print(' '.join('%s=%s'%(k,hex(v) if k in('why','where','last_status') else v) for k,v in r.items() if k not in('state','linked_s')))

def main(argv):
    import gp5_link                                             # needs the MIDI port free: close the web editor's tab
    link=gp5_link.open_link()
    def ask(q):
        r=gp5_link.ask(link,list(q),timeout=3.0)
        if not r:raise SystemExit('No answer: is this the --bt-own test image?')
        return r
    what=argv[0] if argv else 'read'
    if what=='share':print(share(ask(bytes((0x7E,0x5B,0x10)))));return
    if what in('start','stop','pair'):ask(bytes((0x7E,0x5B,0x0E,dict(start=0x10,stop=0x11,pair=0x12)[what])))
    end=time.time()+(float(argv[1]) if len(argv)>1 else 30.0 if what=='watch' else 0)
    while 1:
        page=lambda k:ask(bytes((0x7E,0x5B,0x0E,k)))
        show(parse([page(k) for k in(0,1,2)]));print(events(page(5),page(6)));print(data(page(9)))
        if time.time()>=end:return
        time.sleep(1)

if __name__=='__main__':main(sys.argv[1:])
