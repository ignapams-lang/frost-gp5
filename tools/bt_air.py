"""The air between the pedal and a central playing music to it beside a BLE connection (tests/frost_bt_air_host.c): music
lost, pauses for a playback buffer, BLE's events.

  python tools/bt_air.py                      the table of tools/bt_air.py's cases (before/after)
  python tools/bt_air.py --sweep              every BLE interval, slots and error rate
"""
import argparse
import ctypes as ct
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from host import build

COUNTS = ('turns sent heard broken_c broken_a unheard repeats dropped polls ble_central ble_pedal ble_skipped ble_late '
          'ble_refused ble_collide ble_data windows withheld made share_withheld share_withdrawn far').split()
C = ROOT / 'firmware/controller'
_lib = None


def lib():
    global _lib
    if _lib is None:
        out = ROOT / ('build/frost_bt_air' + ('.dll' if os.name == 'nt' else '.so'))
        _lib = ct.CDLL(str(build(out, ROOT / 'tests/frost_bt_air_host.c', flags=('-DFROST_BLE_BESIDE', '-DFROST_BTC_HOST=1'))))
        _lib.air_set.argtypes = [ct.c_int, ct.c_int, ct.c_int, ct.c_int, ct.c_double, ct.c_double, ct.c_int, ct.c_int,
                                 ct.c_int, ct.c_int, ct.c_int, ct.c_int, ct.c_int, ct.c_int, ct.c_uint, ct.c_int]
        _lib.air_run.argtypes = [ct.c_double]
        _lib.air_wifi.argtypes = [ct.c_double, ct.c_int]
        _lib.air_packets.argtypes = [ct.POINTER(ct.c_double), ct.POINTER(ct.c_double), ct.c_uint32]
    return _lib


# The pedal as on bt-propio-20261224 (d08c732): a connection event claims its window + 4 slots while music plays. Now + 1
# (frost_bt_share_event). run()'s other defaults are the firmware's: the full reach before BLE's claim, BLE skips {3, 1} of
# its events below 30 ms while music plays. The central: holds 1 slot free before its BLE anchor, its event 2 slots.
BEFORE = dict(ev_slots=4)
AFTER = dict(ev_slots=1)


def run(ms=20000.0, slots=3, edr=0, bitpool=53, frames=5, err=0.15, err_ans=None, every=24, ev_slots=1, reach=0,
        rest=(3, 1), giveback=0, c_before=1, c_hold=2, c_fit=1, queue_ms=120, midi_every=0, seed=1, burst=1, blind=0, wifi=0.0, afh=0):
    L = lib()
    L.air_set(slots, edr, bitpool, frames, err, err / 2 if err_ans is None else err_ans, every, ev_slots, c_before, c_hold,
              c_fit, queue_ms, giveback, midi_every, seed, burst)
    L.air_pedal(reach, rest[0], rest[1]); L.air_blind(blind); L.air_wifi(wifi, afh)
    L.air_run(ms)
    o = (ct.c_uint32 * 32)(); n = L.air_count(o)
    r = dict(zip(COUNTS, o[:n]))
    m = (ct.c_double * 200000)(); c = (ct.c_double * 200000)(); k = L.air_packets(m, c, 200000)
    pk = sorted(zip(m[:k], c[:k]))
    r['packets'] = pk
    r['lost'] = sum(1 for _, x in pk if x < 0) / max(1, len(pk))
    r['ble_kept'] = r['ble_pedal'] / max(1, r['ble_central'])
    r['ble_gap'] = r['ble_collide']
    return r


def playback(packets, aim_ms, packet_ms):
    """frost_btc_music.c's way: start once aim_ms of music waits, play in real time, a dry ring waits for aim_ms again.
    A lost packet is skipped (the next one plays at once). Returns (pauses, ms paused, ms of music played)."""
    came = sorted(c / 1000.0 for _, c in packets if c >= 0)
    if not came: return 0, 0.0, 0.0
    i, have, t, playing, pauses, paused, played = 0, 0.0, came[0], False, 0, 0.0, 0.0
    end = came[-1]
    step = 0.5
    dry_at = None
    while t < end:
        while i < len(came) and came[i] <= t: have += packet_ms; i += 1
        if playing:
            if have >= step: have -= step; played += step
            else: playing = False; pauses += 1; dry_at = t
        elif have >= aim_ms:
            playing = True
            if dry_at is not None: paused += t - dry_at
        t += step
    return pauses, paused, played


def packet_ms(frames=5): return frames * 128 / 44.1


def row(name, r, frames=5, aims=(80, 160, 300)):
    pb = [playback(r['packets'], a, packet_ms(frames)) for a in aims]
    secs = r['made'] * packet_ms(frames) / 1000.0
    p = '  '.join('%3d/%5.0f' % (x[0], x[1]) for x in pb)
    return '%-34s lost %5.1f %%  BLE kept %5.1f %%  pauses (n/ms) at %s ms: %s  (%.0f s)' % (
        name, 100 * r['lost'], 100 * r['ble_kept'], '/'.join(map(str, aims)), p, secs)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--sweep', action='store_true')
    ap.add_argument('--ms', type=float, default=20000.0)
    a = ap.parse_args()
    if a.sweep:
        for slots in (3, 5):
            for err in (0.11, 0.15, 0.25):
                for every in (0, 12, 24, 48, 72, 160):
                    r = run(a.ms, slots=slots, err=err, every=every)
                    print(row('slots %d err %.2f BLE %5.1f ms' % (slots, err, every * .625), r))
        return
    for slots in (3, 5):
        for err in (0.15, 0.25):
            for every in (0, 24, 48, 72):
                for name, p in (('antes', BEFORE), ('ahora', AFTER)):
                    print(row('%s slots %d rotos %.2f BLE %4.1f ms' % (name, slots, err, every * .625), run(a.ms, slots=slots, err=err, every=every, **p)))


if __name__ == '__main__':
    main()
