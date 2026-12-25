"""Backport the locked OpenGP5 1.2.0 USB/BLE drivers onto Frost's base platform.

The two source pins stay independent: Frost keeps its UART/storage/recovery
adaptations and its single SPI/IR IRQ. No device access or generated source
is stored in the product checkout.
"""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

ROOT=Path(__file__).resolve().parents[1]
FILES=('usb_audio.c','usb_audio.h','usb_resample.h','usb_midi.c','usb_midi.h',
       'hal/usb.c','hal/usb.h','proto.c','proto.h','gp5_log.c',
       'bt/radio.c','bt/radio.h','bt/ble.c','bt/ble.h','bt/gp5_bt.c')

def validate(source):
    source=source.resolve()
    lock=json.loads((ROOT/'dependencies.lock.json').read_text())['OpenGP5Media']
    revision=subprocess.check_output(['git','-C',str(source),'rev-parse','HEAD'],text=True).strip()
    if revision!=lock['commit']:raise ValueError('Media source differs from dependencies.lock.json')
    if subprocess.check_output(['git','-C',str(source),'status','--porcelain'],text=True).strip():
        raise ValueError('Use a clean pinned OpenGP5 media checkout')
    return source,revision

def replace(s,old,new):
    if s.count(old)!=1:raise ValueError('Media integration anchor mismatch: '+old[:100])
    return s.replace(old,new)

def adapt(name,s):
    """Frost's changes to one driver file; the native NAM build uses the Bluetooth and SysEx ones too."""
    if name=='usb_midi.c':
        s=replace(s,'"OpenGP5", "OpenGP5", USB_SERIAL, 0, "OpenGP5 MIDI"',
                  '"Frost", "GP-5 Open FW", "F144", 0, "Frost MIDI"')
    if name=='bt/ble.c':
        # The GATT Device Name (0x2A00) said "OpenGP5" while the advertising says "Frost": phones and computers
        # keep the GATT name after the first connection, so the pedal showed up as OpenGP5 from then on.
        s=replace(s,'static const char dev_name[] = "OpenGP5";','static const char dev_name[] = "Frost";')
    if name=='bt/gp5_bt.c':
        s=replace(s,"0x08, 0x09, 'O', 'p', 'e', 'n', 'G', 'P', '5'", "0x06, 0x09, 'F', 'r', 'o', 's', 't'")
        s=s.replace('advertising as OpenGP5','advertising as Frost')
    if name=='bt/ble.h':
        s=replace(s,'void ble_poll(void);','void gp5_bt_set_enabled(int on);\nvoid ble_poll(void);')
    if name=='bt/ble.c':
        # Crystal trim: Valeton's V1.0.6 keeps the radio's factory trim in the flash sector at 0x1FF000
        # ("MVBT" at 0x5C, the trim at 0x60). Use it only when the mark is there and the value is in the
        # range the radio takes (0x05..0x1D); anything else (an erased 0xFF, 0x00, another layout) keeps
        # the driver's 0x18, so a bad read can never leave the radio further off than before.
        # 7E 5A (media_io.c) reports what was chosen and can try another value live (RAM only).
        s=replace(s,'static void system_on(void)',
            '''unsigned frost_bt_trim = TRIM, frost_bt_trim_boot = TRIM, frost_bt_trim_src, frost_bt_trim_raw = 0x1FFu;
static void frost_bt_pick_trim(void)   /* src 1: factory value used; 0: the default (raw bit 8: no MVBT mark) */
{
    const volatile uint8_t *s = (const volatile uint8_t *)0x001FF000u;
    unsigned v = s[0x60], marked = s[0x5C] == 'M' && s[0x5D] == 'V' && s[0x5E] == 'B' && s[0x5F] == 'T';
    frost_bt_trim_raw = marked ? v : 0x100u | v;
    frost_bt_trim_src = marked && v >= 0x05u && v <= 0x1Du;
    frost_bt_trim = frost_bt_trim_boot = frost_bt_trim_src ? v : TRIM;
}
static void system_on(void)''')
        s=replace(s,'BIT_SET(0x40021070u, 0x3FFu, (TRIM & 0x1Fu) | ((TRIM & 0x1Fu) << 5));',
            'frost_bt_pick_trim();\n    BIT_SET(0x40021070u, 0x3FFu, (frost_bt_trim & 0x1Fu) | ((frost_bt_trim & 0x1Fu) << 5));')
        s=replace(s,'struct ble_cfg ble_cfg = { 100, 0 };',
            'struct ble_cfg ble_cfg = { 100, 0 };\nstatic void frost_ble_ask_interval(uint32_t now);   /* media_bluetooth.inc */\nstatic void frost_ble_conn_fresh(void);   /* media_bluetooth.inc */\nextern uint8_t frost_ble_upd_result;')
        # A new connection starts with clean BLE-MIDI parser state (media_bluetooth.inc says why).
        s=replace(s,'    tx_reset();\n    ble.state = BLE_CONNECTED; ble.connects++;',
            '    tx_reset();\n    frost_ble_conn_fresh();\n    ble.state = BLE_CONNECTED; ble.connects++;')
        s=replace(s,'int ble_start(const uint8_t addr[6]',
            'static unsigned frost_ble_ready;\nint ble_start(const uint8_t addr[6]')
        # Initialize RF before audio starts, but wait for saved settings
        # before scheduling advertising. ON/OFF never calls radio_start.
        s=replace(s,'BIT_SET(BLE + 0x00, 1u << 8, 1u << 8);',
            'BIT_SET(BLE + 0x00, 1u << 8, 0);')
        s=replace(s,'    ble.state = BLE_ADVERTISING;\n    adv_schedule(slot_now());\n    return 0;',
            '    ble.state = BLE_OFF;\n    frost_ble_ready = 1;\n    return 0;')
        s=replace(s,'void ble_poll(void) {',
            '#include "media_bluetooth.inc"\nvoid ble_poll(void) {')
        s=replace(s,'    uint32_t now = gp5_ms(), on;',
            '    uint32_t now = gp5_ms(), on;\n    if (ble.state == BLE_OFF) return;\n    frost_ble_ask_interval(now);')
        # The central's answer to that request (code 0x13): accepted (0) or rejected (1).
        s=replace(s,'    if (cid == 4) att(p + 4, plen);',
            '    if (cid == 5 && plen >= 6u && p[4] == 0x13) frost_ble_upd_result = (uint8_t)(0x80u | (p[8] & 1u));\n    if (cid == 4) att(p + 4, plen);')
        s=replace(s,'    tr(0x10 | was, st);',
            '    if (was == BLE_OFF) return;\n    tr(0x10 | was, st);')
        s=replace(s,'    tr(0x20, st);',
            '    if (ble.state == BLE_OFF) return;\n    tr(0x20, st);')
    if name=='proto.c':
        # A USB SysEx and a BLE SysEx may be interleaved. Their parser
        # storage must remain separate while replies follow proto_port.
        s=replace(s,'static uint8_t nib[2 * (4 + PROTO_REQ_MAX)];',
                  'static uint8_t port_nib[2][2 * (4 + PROTO_REQ_MAX)];\n#define nib port_nib[proto_port]')
        s=replace(s,'static unsigned nnib;', 'static unsigned port_nnib[2];\n#define nnib port_nnib[proto_port]')
        s=replace(s,'static uint8_t in_frame;', 'static uint8_t port_in_frame[2];\n#define in_frame port_in_frame[proto_port]')
        s=replace(s,'        proto_reply(0x01, 0, ack, 3);',
                  '        if (proto_port) return PROTO_NONE; /* flashing is USB-only */\n        proto_reply(0x01, 0, ack, 3);')
    return s

def own(s):
    """ble.c (after adapt) in a --bt-own image: line 18 goes to the own classic link while it is on."""
    s='#define FROST_BT_OWN 1\n'+s
    s=replace(s,'void gp5_bt_irq(void)                   /* BT core: the fine timer, a few slots before an event */\n{\n',
        'extern int frost_btc_on(void);\nextern void frost_btc_irq(void);\nextern void frost_btc_poll(void);\n'
        'void gp5_bt_irq(void)                   /* BT core: the fine timer, a few slots before an event */\n{\n'
        '    if (frost_btc_on()) { frost_btc_irq(); return; }\n')
    return replace(s,'    uint32_t now = gp5_ms(), on;\n    if (ble.state == BLE_OFF) return;',
        '    uint32_t now = gp5_ms(), on;\n    frost_btc_poll();\n    if (ble.state == BLE_OFF) return;')

# BLE beside the own classic link (--ble-beside, a test image only). frost_btc.c keeps its places in the radio's exchange
# memory: its link structure from 0x100, its descriptors and control buffers up to 0x3BF, its cipher area from 0xF5E, its
# data at 0x1C00 and from 0x2000. ble.c's structures, which lay over those, move together by 0x30A and stay below 4 KB as
# before; only its eight receive buffers go above, as the link's own receive buffers already are. The window table (0x000)
# and the frequency table (0x040) stay where both cores read them. tests/test_frost_bt_share.py checks that no two places
# meet. The core's own three areas (BLE+0xB0, +0xB4, +0x120) move with the structures.
BLE_BESIDE_PLACES={'CS':0x3C0,'TXD':0x534,'TXBUF':0x6A4,'TXDBUF':0x73C,'RXD':0x644,'RXBUF':0x1000}
BLE_BESIDE_CORE=(0x474,0x486,0x498)
BLE_BESIDE_EM_SIZE=0x1820                                     # em_clear (at power-up only): all of BLE's memory

def beside(s):
    """ble.c (after adapt and the bt_own changes) beside the own classic link: frost_bt_share.h says how they share."""
    import re
    s='#define FROST_BLE_BESIDE 1\n#include "frost_bt_share.h"\n'+s
    for name,at in BLE_BESIDE_PLACES.items():
        pattern=r'(#define %s\(n\)\s+\()0x[0-9A-F]+u'%name
        if len(re.findall(pattern,s))!=1:raise ValueError('Media integration anchor mismatch: '+name)
        s=re.sub(pattern,lambda m:m.group(1)+'0x%03Xu'%at,s)
    s=replace(s,'#define EM_SIZE   0x1000u','#define EM_SIZE   0x%04Xu   /* beside the own classic link: all of BLE\'s memory */'%BLE_BESIDE_EM_SIZE)
    s=replace(s,'R32(BLE + 0xB0) = 0x16A; R32(BLE + 0xB4) = 0x17C; R32(BLE + 0x120) = 0x18E;',
        'R32(BLE + 0xB0) = 0x%03X; R32(BLE + 0xB4) = 0x%03X; R32(BLE + 0x120) = 0x%03X;   /* moved with the structures */'%BLE_BESIDE_CORE)
    # An event claims its slots when it is planned, and gets its entry only if no long classic window holds them; else
    # its alarm comes again next slot, until it is too late (gp5_bt_irq's late path skips the event).
    s=replace(s,'static void arm_now(void)                /* the exchange-table entry for ev.slot */\n{\n    uint32_t e = EM_EXTAB + 4u * (ev.slot & 15u);\n',
        'static void fine_timer(uint32_t slot);\n'
        'static int frost_ble_music(void);       /* media_bluetooth.inc */\n'
        '/* Beside the own classic link: the slots an event planned now takes (frost_bt_share.h): its receive window, then\n'
        ' * what C_MAXEVT lets it run, fewer while music plays (frost_bt_share_event) */\n'
        'static unsigned frost_ble_slots(uint16_t cs)\n{\n'
        '    uint32_t w = EM16(cs + C_RXWIN);\n'
        '    if (cs == CS_ADV) return 8u;                                /* its C_MAXEVT */\n'
        '    w = w & 0x8000u ? (w & 0x7FFFu) * 625u : w;\n'
        '    return (EM16(cs + C_FCNTOFF) + w + 624u) / 625u + frost_bt_share_event_slots(frost_ble_music());\n}\n\n'
        'static void arm_now(void)                /* the exchange-table entry for ev.slot */\n{\n    uint32_t e = EM_EXTAB + 4u * (ev.slot & 15u);\n'
        '    if (!frost_bt_share_arm(ev.slot, frost_ble_slots(ev.cs), slot_now())) { fine_timer(slot_now() + 1u); return; }   /* a classic window\'s */\n'
        '    if (ev.cs == CS_CONN) EM16(CS_CONN + C_MAXEVT) = (uint16_t)frost_bt_share_event_slots(frost_ble_music());   /* the claim\'s end */\n')
    s=replace(s,'    ev.slot = slot; ev.cs = cs; ev.pending = 1; ev.armed = 0;\n',
        '    ev.slot = slot; ev.cs = cs; ev.pending = 1; ev.armed = 0;\n    frost_bt_share_claim(slot, frost_ble_slots(cs), slot_now());\n')
    s=replace(s,'static void clear_entry(void) { if (ev.armed) EM16(EM_EXTAB + 4u * (ev.slot & 15u)) = 0; ev.armed = 0; }',
        'static void clear_entry(void) { if (ev.armed) EM16(EM_EXTAB + 4u * (ev.slot & 15u)) = 0; ev.armed = 0; frost_bt_share_release(); }')
    # Line 18: only the fine timer's bit is BLE's; the classic link keeps its own switched on.
    s=replace(s,'    R32(BT + 0x18) = 0x200;\n    R32(BT + 0x0C) = 0x200;\n','    R32(BT + 0x18) = 0x200;\n    R32(BT + 0x0C) |= 0x200u;\n')
    s=replace(s,'    while ((now = R32(BT + 0x10)) != 0u && ++k < 8u) { R32(BT + 0x18) = now; st |= now; }   /* (as gp5_ble_irq) */',
        '    while ((now = R32(BT + 0x10) & FROST_BT_SHARE_BLE_TIMER) != 0u && ++k < 8u) { R32(BT + 0x18) = now; st |= now; }   /* (as gp5_ble_irq) */')
    s=replace(s,'    if (frost_btc_on()) { frost_btc_irq(); return; }\n',
        '    if (frost_btc_on()) { frost_btc_irq(); if (!(R32(BT + 0x10) & FROST_BT_SHARE_BLE_TIMER)) return; }   /* the link\'s bits; BLE\'s timer below */\n')
    # While music plays BLE leaves events out (frost_bt_share_skip), as the late path of conn_schedule does; never over the
    # instant of a new map or interval, nor before the connection's first packet or while a transmit window is open.
    s=replace(s,'    } else {\n        n = cn.interval;\n        window(cn.tw_us, (cn.since_sync + 1u) * n);\n    }\n',
        '    } else {\n        uint32_t k = frost_bt_share_skip(frost_ble_music() && cn.interval < 48u, frost_ble_heard || ble.tx_ok != frost_ble_sent), j;\n'
        '        frost_ble_heard = 0; frost_ble_sent = ble.tx_ok;\n'
        '        if (cn.map_upd || cn.upd || cn.tw_us || !cn.ever_rx || frost_ble_awake) k = 0;\n'
        '        for (j = 0; j < k; j++) { skip_channel(); cn.unmapped = (uint8_t)((cn.unmapped + cn.hop) % 37u); }\n'
        '        cn.evt = (uint16_t)(cn.evt + k); cn.since_rx += k; cn.since_sync += k;\n'
        '        n = (k + 1u) * cn.interval;\n'
        '        window(cn.tw_us, (cn.since_sync + 1u) * cn.interval);\n    }\n')
    s=replace(s,'        } else if (len) {\n            if ((ph & 3u) == 3u) ll_ctrl(buf, len);\n',
        '        } else if (len) {\n            frost_ble_heard = 1;\n            if ((ph & 3u) == 3u) ll_ctrl(buf, len);\n')
    s=replace(s,'static void conn_end(int reason);\n','static void conn_end(int reason);\n#include "frost_btc.h"\nstatic int frost_ble_music(void);       /* media_bluetooth.inc */\nstatic uint8_t frost_ble_awake;\nstatic uint8_t frost_ble_heard;        /* the central sent something */\nstatic uint32_t frost_ble_sent;\n')
    # Line 18 calls when it rises, and both sides' bits hold it up: it must be down when we leave.
    s=replace(s,'void gp5_bt_irq(void)                   /* BT core: the fine timer, a few slots before an event */\n{\n',
        'static void bt_irq_once(void);\nvoid gp5_bt_irq(void)                   /* both cores\' line 18 */\n{\n    unsigned k = 0;\n    do bt_irq_once(); while ((R32(BT + 0x10) & R32(BT + 0x0C)) && ++k < 4u);\n}\n'
        'static void bt_irq_once(void)           /* BT core: the fine timer, a few slots before an event */\n{\n')
    # Whether a connection event heard the central (frost_bt_share_heard: the link's reach before BLE's events).
    s=replace(s,'    cn.got_rx = 0;\n    cn.evt++;\n','    if (ran) frost_bt_share_heard(cn.since_rx == 0u);\n    cn.got_rx = 0;\n    cn.evt++;\n')
    # A connection event ends after a few slots, so the link's next turn finds the radio free.
    s=replace(s,'    EM16(CS_CONN + C_MINEVT) = 0; EM16(CS_CONN + C_MAXEVT) = 0;',
        '    EM16(CS_CONN + C_MINEVT) = 0; EM16(CS_CONN + C_MAXEVT) = FROST_BLE_EVENT_SLOTS;')
    return s

def apply(stage,source,bt_own=False,ble_beside=False):
    # bt_own: a local test image with Frost's own Bluetooth Classic link (firmware/controller/frost_btc.c), started by a
    # USB command only. Off by default; with it off nothing here changes.
    # ble_beside (needs bt_own): BLE-MIDI stays on beside that link (beside() above, frost_bt_share.h). Off by default.
    if ble_beside and not bt_own:raise ValueError('ble_beside needs bt_own')
    source,revision=validate(source)
    app=stage/'platform/nds32';up=source/'platform/nds32'
    hashes={}
    for name in FILES:
        original=(up/name).read_bytes();hashes[name]=hashlib.sha256(original).hexdigest()
        p=app/name;p.parent.mkdir(parents=True,exist_ok=True)
        s=original.decode('utf-8').replace('\r\n','\n')
        # The base linker has ample ordinary RAM but no .lowram region.
        s=s.replace('#define LOWRAM __attribute__((section(".lowram")))','#define LOWRAM')
        s=adapt(name,s)
        if bt_own and name=='bt/ble.c':
            s=own(s)
            if ble_beside:s=beside(s)
        if name=='usb_audio.c' and bt_own:
            # Music from the stack goes in where the computer's playback does (USB first), once an audio block.
            s=replace(s,'/* ---- the link\'s handler, once a block, after the firmware\'s on_block ---- */','''extern unsigned frost_bts_pull(uint32_t *, unsigned);
static volatile uint8_t bts_play;                /* the playback in use is Bluetooth's */
int frost_bts_play(int on)                       /* main loop; 1: the playback is Bluetooth's */
{
    unsigned g = gp5_irq_global_state(), i;
    if (on ? play_on : !bts_play) return bts_play;
    if (on) for (i = 0; i < (RS_PHASES + 1u) * RS_TAPS; i++) rs_ram[i / RS_TAPS][i % RS_TAPS] = rs_table[i / RS_TAPS][i % RS_TAPS];
    gp5_irq_global(0);
    play_on = 0; p_head = p_tail = 0; p_pos = 0; p_primed = 0; p_nom = 0x100000000LL; p_adj = 0; p_sum = 0;
    for (i = 0; i < RING; i++) pring[i] = 0;
    bts_play = (uint8_t)on; play_on = (uint8_t)on;
    if (g) gp5_irq_global(1);
    return bts_play;
}
/* The phone's rate: play_block steps through its frames that much slower (p_nom) and so makes the pedal's rate itself. */
void frost_bts_rate(uint32_t rate)               /* main loop */
{
    unsigned g = gp5_irq_global_state();
    gp5_irq_global(0);
    if (bts_play) p_nom = (int64_t)(((uint64_t)rate << 32) / RATE);
    if (g) gp5_irq_global(1);
}
static void bts_feed(void)
{
    static uint32_t f[GP5_BLOCK + 4u];
    unsigned i, n;
    uint32_t h = p_head;
    if (!bts_play) return;
    n = frost_bts_pull(f, GP5_BLOCK + 4u);
    if (!n) { return; }
    if (h + n - (p_tail - HALF) > RING) { usb_audio_p_over++; return; }
    for (i = 0; i < n; i++) pring[(h + i) & (RING - 1u)] = f[i];
    p_tpkt = __nds32__mfsr(NDS32_SR_PFMC0);
    p_head = h + n;
}

/* ---- the link\'s handler, once a block, after the firmware\'s on_block ---- */''')
            s=replace(s,'    play_block(out + GP5_USB_PLAY_AT, t0);','    bts_feed();\n    play_block(out + GP5_USB_PLAY_AT, t0);')
            s=replace(s,'        play_on = 0; p_head = p_tail = 0;','        play_on = 0; bts_play = 0; p_nom = 0x100000000LL; p_head = p_tail = 0;')
            s=replace(s,'static int64_t p_sum;  ','static int64_t p_nom = 0x100000000LL;            /* playback frames an output frame (Q32): 1 but for Bluetooth */\n'
                '/* Another rate reads two rows at every output, and from flash each one can be a cache miss: a copy in RAM */\n'
                'static int16_t rs_ram[RS_PHASES + 1u][RS_TAPS] __attribute__((aligned(4), section(".lowram")));\nstatic volatile uint8_t bts_play;\nstatic int64_t p_sum;  ')
            s=replace(s,'(const uint32_t *)rs_table[p], *b = (const uint32_t *)rs_table[p + 1u];','(const uint32_t *)tab[p], *b = (const uint32_t *)tab[p + 1u];')
            s=replace(s,'        const uint64_t step4 = (uint64_t)((int64_t)0x100000000LL + p_adj) * CHUNK;','        const uint32_t chunk = p_nom == 0x100000000LL ? CHUNK : 1u;      /* another rate: every output has its own phase */\n        const int16_t (*const tab)[RS_TAPS] = bts_play ? (const int16_t (*)[RS_TAPS])rs_ram : rs_table;\n        const uint64_t step4 = (uint64_t)(p_nom + p_adj) * chunk;')
            s=replace(s,'        for (i = 0; i < GP5_BLOCK; i += CHUNK) {','        for (i = 0; i < GP5_BLOCK; i += chunk) {')
            s=replace(s,'            for (k = 0; k < CHUNK; k++, L++, R++) {','            for (k = 0; k < chunk; k++, L++, R++) {')
        p.write_text(s,encoding='utf-8',newline='\n')
    shutil.copy2(source/'platform/dsp/gp5_fmt.h',app/'gp5_fmt.h')
    # Add only the API declarations the imported drivers use. Frost's own
    # firmware API and defaults remain those of the base platform.
    p=app/'gp5_firmware.h';s=p.read_text();s+='''
#ifndef FROST_MEDIA_PLATFORM_API
#define FROST_MEDIA_PLATFORM_API
#define GP5_SAMPLE_RATE 44100u
#define GP5_BLOCK 64u
#define GP5_CTL_MHZ 288u
void gp5_log(const char *,...);
void gp5_bt_start(void);
void ble_poll(void);
uint32_t gp5_ms(void);
#endif
''';p.write_text(s,newline='\n')
    p=app/'dsp_ctl.h';s=p.read_text();s+='\nextern volatile uint8_t dsp_ctl_direct_off;\n';p.write_text(s,newline='\n')
    p=app/'main.c';s=p.read_text()
    s=replace(s,'#include "led.h"', '#include "led.h"\n#include "usb_audio.h"')
    s=replace(s,'    int dsp_show = 0, host_asked, status = 0;',
              '    unsigned asked_port=0;\n    int dsp_show = 0, host_asked, status = 0;')
    s=replace(s,'        n = usb_midi_read(mbuf);\n        host_asked = 0;',
              '        usb_audio_poll();ble_poll();\n        host_asked = 0;\n        for(unsigned port=0;port<2u;++port){\n        proto_port=(uint8_t)port;\n        n=port?gp5_midi_port_read(mbuf,sizeof mbuf):usb_midi_read(mbuf);')
    s=replace(s,'if (proto_req[1] == 0x00) host_asked = 1;',
              'if (proto_req[1] == 0x00) { host_asked = 1;asked_port=port; }')
    s=replace(s,'        dsp_link_poll();', '        }\n        proto_port=0;\n        dsp_link_poll();')
    s=replace(s,'                proto_reply(0x01, 0, pl, 7);',
              '                proto_port=(uint8_t)asked_port;proto_reply(0x01, 0, pl, 7);proto_port=0;')
    # Start radio after the tick and interrupt mask, before the DSP/IR link
    # starts. It calibrates for about 1.1 s; never inside the audio callback.
    s=replace(s,'    usb_midi_init();','    gp5_bt_start();\n    usb_midi_init();')
    p.write_text(s,newline='\n')
    p=app/'start/irq.c';s=p.read_text();s=replace(s,'extern void Timer2Interrupt(void);',
        'extern void gp5_usb_irq(void);\nextern void gp5_bt_irq(void);\nextern void gp5_ble_irq(void);\nextern void Timer2Interrupt(void);')
    s=replace(s,'    [GP5_IRQ_TIMER2] = H(Timer2Interrupt),',
        '    [GP5_IRQ_TIMER2] = H(Timer2Interrupt),\n    [GP5_IRQ_USB] = H(gp5_usb_irq),\n    [18] = H(gp5_bt_irq),\n    [19] = H(gp5_ble_irq),')
    p.write_text(s,newline='\n')
    p=app/'build.sh';s=p.read_text();s=replace(s,'# Platform (start-up,',
        'CF="$CF -DFROST_USB_AUDIO=1 -DGP5_USB_AUDIO=1 -DGP5_USB_PLAY_AT=166u -DGP5_USB_REC_AT=166u"\n\n# Platform (start-up,')
    s=replace(s,'"$APP/main.c"', '"$APP/usb_audio.c" "$APP/gp5_log.c" "$APP/bt/radio.c" "$APP/bt/ble.c" "$APP/bt/gp5_bt.c" "$APP/main.c"')
    p.write_text(s,newline='\n')
    if bt_own:
        shutil.copy2(ROOT/'firmware/controller/sbc.h',stage/'firmwares/frost/nds32/sbc.h')
        p=app/'start/app.ld';s=p.read_text();s+='\nASSERT(ADDR(.lowram) + SIZEOF(.lowram) <= 0x20003000, "low memory runs into the stack")\n';p.write_text(s,newline='\n')
        for name in('media_io.c','frost_btc.c','frost_btc_link.c','frost_lmp.c','frost_ssp.c','frost_l2cap.c','frost_sdp.c','frost_avdtp.c','frost_a2dp.c','frost_btc_music.c'):
            p=stage/'firmwares/frost/nds32'/name;p.write_text('#define FROST_BT_OWN 1\n'+p.read_text(),newline='\n')
        for name in(('media_io.c','frost_btc.c','frost_bt_share.c') if ble_beside else ()):
            p=stage/'firmwares/frost/nds32'/name;p.write_text('#define FROST_BLE_BESIDE 1\n'+p.read_text(),newline='\n')
    p=stage/'platform/dsp/responder.c';p.write_text('#define FROST_USB_AUDIO 1\n'+p.read_text(),newline='\n')
    p=stage/'firmwares/frost/nds32/firmware.c';p.write_text('#define FROST_USB_AUDIO 1\n'+p.read_text(),newline='\n')
    return dict(commit=revision,source_sha256=hashes,usb_audio='stereo-16bit-44100',bluetooth=('BLE-MIDI beside the own classic link (test)' if ble_beside else 'BLE-MIDI + own classic link (test)') if bt_own else 'BLE-MIDI',
                recording='post-effects/pre-master/pre-playback',physical_validation=False)
