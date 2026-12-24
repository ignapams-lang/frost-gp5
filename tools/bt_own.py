#!/usr/bin/env python3
"""Frost's own Bluetooth Classic link over USB (a --bt-own test image): start it, watch it, stop it.

  bt_own.py start | stop | read | watch [seconds]
"""
import struct
import sys
import time
STATES=('off','waiting to be called','called: waiting for the first packet','linked','gave up after core errors')
NAMES='''calls fhs fhs_bad unfinished first first_none links lost offset fine_lt link_ms link_ms_most windows synced missed late
poll null lmp other bad last_status last_lmp gap_most errors why where resets skipped irqs half half_fhs
put sent unasked full ops0 ops1 ops2 ops3'''.split()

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
    if what in('start','stop'):ask(bytes((0x7E,0x5B,0x0E,0x10 if what=='start' else 0x11)))
    end=time.time()+(float(argv[1]) if len(argv)>1 else 30.0 if what=='watch' else 0)
    while 1:
        show(parse([ask(bytes((0x7E,0x5B,0x0E,k))) for k in(0,1,2)]))
        if time.time()>=end:return
        time.sleep(1)

if __name__=='__main__':main(sys.argv[1:])
