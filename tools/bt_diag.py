"""Bluetooth diagnostics over USB (7E 5A, firmware bt/trim-diag or later). Read-only unless a trim is given.

    python bt_diag.py            read the crystal trim choice and the BLE counters
    python bt_diag.py 0x1a       set the trim live (0x05..0x1D, RAM only: a power cycle restores the boot choice)
    python bt_diag.py watch      read every 2 s and show what changed (Ctrl+C to stop)
    python bt_diag.py load       the BLE driver's load beside classic audio (7E 5A 7F, 48 kHz builds)
    python bt_diag.py load-reset the same, then its longest interrupt and fullest queue start again (7E 5A 7E)

Needs the MIDI port free (close the web editor's tab) and PYTHONPATH=frost-perf\\tools, as backup.py."""
import struct, sys, time
from pathlib import Path
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE / "tools"))
import gp5_link

NAMES = ("events", "missed", "late", "errors", "rx_ok", "rx_err", "connects", "disconnects",
         "interval", "tx_ok", "tx_drop", "port_drop", "stalls")
STATES = {0: "OFF", 1: "ADVERTISING", 2: "CONNECTED"}


def read(link, trim=None):
    r = gp5_link.ask(link, [0x7E, 0x5A] + ([trim] if trim is not None else []), timeout=3.0)
    if not r or len(r) < 64 or r[2] != 1:
        raise SystemExit("no 7E 5A reply: is the pedal running the bt/trim-diag firmware?")
    head = dict(trim_now=r[4], trim_boot=r[5], source="factory" if r[6] else "default 0x18",
                factory_byte=r[7], factory_mark=bool(r[8]), state=STATES.get(r[9], r[9]), last_reason=r[10],
                ask=("not answered" if not r[11] & 0x80 else "rejected" if r[11] & 1 else "accepted") + (", after the 15 ms retry" if r[11] & 0x20 else "") + (", updated" if r[11] & 0x40 else ""))
    return head, dict(zip(NAMES, struct.unpack_from("<13I", bytes(r), 12)))


LOAD = ("worst_irq_us", "queue_peak", "queue_drop", "tx_drop", "port_drop", "interval", "updates", "asked",
        "rx_dup", "missed", "late", "sysex_rx", "sysex_tx")


def load(link, reset=False):
    r = gp5_link.ask(link, [0x7E, 0x5A, 0x7E if reset else 0x7F], timeout=3.0)
    if not r or len(r) < 64 or r[2] != 2:
        raise SystemExit("no 7E 5A 7F reply: the firmware was built without lighten_bluetooth")
    c = dict(zip(LOAD, struct.unpack_from("<13I", bytes(r), 8)))
    print("classic audio mode %s, advertising every %.1f ms, interval %.2f ms" % (
        "on" if r[4] else "off", (r[6] | r[7] << 8) * 0.625, c["interval"] * 0.625))
    print("  longest radio interrupt %d us; main-loop queue: most %d of 16, dropped %d" % (
        c["worst_irq_us"], c["queue_peak"], c["queue_drop"]))
    print("  " + ", ".join("%s %d" % (k, v) for k, v in c.items() if k not in ("worst_irq_us", "queue_peak", "queue_drop", "interval")))


def show(head, c):
    print("trim now 0x%02X, at boot 0x%02X (%s); factory byte 0x%02X, MVBT mark %s" % (
        head["trim_now"], head["trim_boot"], head["source"], head["factory_byte"], "found" if head["factory_mark"] else "missing"))
    print("state %s, last end reason 0x%02X, interval %.2f ms (short-interval request: %s)" % (head["state"], head["last_reason"], c["interval"] * 0.625, head["ask"]))
    print("  " + ", ".join("%s %d" % (k, v) for k, v in c.items() if k != "interval"))


link = gp5_link.open_link()
arg = sys.argv[1] if len(sys.argv) > 1 else None
if arg in ("load", "load-reset"):
    load(link, arg == "load-reset")
elif arg == "watch":
    head, last = read(link); show(head, last)
    try:
        while True:
            time.sleep(2)
            head, c = read(link)
            d = {k: c[k] - last[k] for k in NAMES if k != "interval" and c[k] != last[k]}
            print(time.strftime("%H:%M:%S"), head["state"], "trim 0x%02X" % head["trim_now"],
                  " ".join("%s+%d" % kv for kv in d.items()) or "(no change)")
            last = c
    except KeyboardInterrupt:
        pass
else:
    head, c = read(link, int(arg, 0) if arg else None)
    show(head, c)
