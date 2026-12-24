"""Build the experimental Frost 48 kHz native NAM + cab + effects image. Linux/WSL only."""
import argparse
import fnmatch
import hashlib
import json
import math
import os
import re
import shutil
import struct
import sys
import zlib
from pathlib import Path

from build_native_nam_baseline import (
    NAM_LOADER_COMMIT, ROOT, git, require, run, stage_reference, tool_output,
)
from media_compat import adapt as adapt_media
from native_nam_files import header as file_header
from version import build_version

# Stock effect headers the native effects build on.
EFFECT_HEADERS = ("effects/common/frost_dsp.h", "effects/reverb/reverb.h", "effects/reverb/voicing.h")
APP_BASE = 0x10000


def storage_range():
    """The only controller flash this image may write (firmware/native_nam/nds32/storage.h)."""
    text = (ROOT / "firmware/native_nam/nds32/storage.h").read_text()
    base, end = (int(re.search(rf"#define FROST_STORE_{name} (0x[0-9A-F]+)u", text)[1], 16) for name in ("BASE", "END"))
    require(0x40000 <= base < end <= 0x13F000 and not (base | end) & 0xFFF, "Storage would reach firmware or presets.")
    return base, end


def replace_once(text, old, new):
    require(text.count(old) == 1, f"Unexpected pinned platform source: {old}")
    return text.replace(old, new)


def adapt_flash(controller, base, end, also=None):
    """The flash driver writes only base..end, and the second range `also`, in pieces that fit between two audio blocks."""
    flash = controller / "hal/flash.c"
    source = replace_once(flash.read_text(),
        "#define WRITABLE      GP5_FLASH_AREA                  /* files A, store, files B: 0x13F000 .. 0x16FFFF */\n"
        "#define WRITABLE_SIZE GP5_FLASH_AREA_SIZE\n",
        f"#define WRITABLE      0x{base:06X}u\n#define WRITABLE_SIZE 0x{end - base:X}u\n")
    if also:
        first, last = also
        source = replace_once(source, "static int in_store(uint32_t addr, unsigned len)\n{\n",
            "static int in_store(uint32_t addr, unsigned len)\n{\n"
            f"    if (addr >= 0x{first:06X}u && addr < 0x{last:06X}u) return len <= 0x{last:06X}u - addr;\n")
    # An erase or program holds every interrupt while the flash is busy. The audio handler uses up to 93% of a block with
    # USB audio, and the link loses frames once its interrupt comes a tenth of a block late, so each piece of flash work
    # starts right after the handler and ends before the next interrupt. When even the shortest piece may not fit, the
    # block after it stays free, so that a small delay cannot add to the next. A write takes the flash some 4 ms however
    # few bytes it has, so a page goes at once and is suspended like an erase.
    source = replace_once(source, "RAMFUNC int busy(void)", """extern volatile uint32_t gp5_link_blocks, gp5_link_t_in, gp5_link_t_out;
volatile uint32_t gp5_flash_hold_worst;                  /* the longest an operation kept interrupts off, cycles */
static uint32_t turn;                                    /* the block that had the last piece */
#define BLOCK_CYCLES (GP5_CTL_MHZ * 1000000u / GP5_SAMPLE_RATE * 64u)
#define SHORTEST     US(SLICE_MIN_US + SUSPEND_US + 30u)
RAMFUNC_INLINE void wait_turn(void)                      /* interrupts are on; at most 8 ms, should the link stand still */
{
    uint32_t t = now(), n = 0, seen = gp5_link_blocks;
    while (now() - t < US(8000) && ++n < US(8000)) {
        uint32_t block = gp5_link_blocks;
        if (block == seen) continue;
        seen = block;
        if (block - turn >= (gp5_link_t_out - gp5_link_t_in + SHORTEST < BLOCK_CYCLES ? 1u : 2u) && now() - gp5_link_t_out < US(15)) break;
    }
    turn = gp5_link_blocks;
}
RAMFUNC int busy(void)""")
    source = replace_once(source, "if (e >= US(SLICE_MIN_US) && (e >= US(SLICE_MAX_US) || tw)) break;",
                          "if (e >= US(SLICE_MIN_US) && (tw || now() - gp5_link_t_in + US(SUSPEND_US + 30u) >= BLOCK_CYCLES))"
                          " break;")
    source = replace_once(source, "    uint32_t ts = now(), tw = 0; ", "    uint32_t ts = now(), th = t0, tw = 0; ")
    source = replace_once(source, "        if (now() - t0 >= budget) return 1; ",
                          "        if (now() - th > gp5_flash_hold_worst) gp5_flash_hold_worst = now() - th;\n"
                          "        if (now() - t0 >= budget) return 1; ")
    source = replace_once(source, "            __nds32__setgie_dis(); __nds32__dsb();\n            tw = 0;\n        }\n",
                          "            wait_turn();\n            __nds32__setgie_dis(); __nds32__dsb();\n            tw = 0;\n        }\n"
                          "        th = now();\n")
    source = replace_once(source, "    if (tw && now() - tw > gp5_flash_wait_worst) gp5_flash_wait_worst = now() - tw;   /* (it runs",
                          "    if (now() - th > gp5_flash_hold_worst) gp5_flash_hold_worst = now() - th;\n"
                          "    if (tw && now() - tw > gp5_flash_wait_worst) gp5_flash_wait_worst = now() - tw;   /* (it runs")
    source = replace_once(source, "    if (flash_op_ptr(OP_ERASE,", "    wait_turn();\n    if (flash_op_ptr(OP_ERASE,")
    source = replace_once(source, "    flash_op_ptr(OP_RESUME, 0, 0, 0, 0, 0xFFFFFFFFu);",
                          "    wait_turn();\n    flash_op_ptr(OP_RESUME, 0, 0, 0, 0, 0xFFFFFFFFu);")
    source = replace_once(source, "    if (flash_op_ptr(OP_RESUME,", "    wait_turn();\n    if (flash_op_ptr(OP_RESUME,")
    source = replace_once(source, "        if (n > len) n = len;\n        flash_op_ptr(OP_PROGRAM,",
                          "        if (n > len) n = len;\n        wait_turn();\n        flash_op_ptr(OP_PROGRAM,")
    source = replace_once(source, "flash_op_ptr(OP_PROGRAM, addr, src, n, 0, 0);", "flash_op_ptr(OP_PROGRAM, addr, src, n, 0, 0xFFFFFFFFu);")
    source = replace_once(source, "        run(0xFFFFFFFFu, psw & 1u, t0);\n", "        left = run(budget, psw & 1u, t0);\n")
    # A write in the background, as gp5_flash_erase_begin: len bytes inside one page, src in RAM.
    source = replace_once(source, "int gp5_flash_program(uint32_t addr,", """int gp5_flash_program_begin(uint32_t addr, const uint32_t *src, unsigned len, uint32_t budget_us)
{
    if (!len || (len & 3u) || (addr & 3u) || !in_store(addr, len) ||
        (addr & (GP5_FLASH_PAGE - 1u)) + len > GP5_FLASH_PAGE) return -1;
    finish();
    wait_turn();
    if (flash_op_ptr(OP_PROGRAM, addr, src, len, 0, US(budget_us))) { pending = addr & ~(GP5_FLASH_SECTOR - 1u); return 1; }
    forget_cached(addr, len);
    return 0;
}

int gp5_flash_program(uint32_t addr,""")
    header = controller / "hal/flash.h"
    header.write_text(replace_once(header.read_text(), "int gp5_flash_program(uint32_t addr,",
        "int gp5_flash_program_begin(uint32_t addr, const uint32_t *src, unsigned len, uint32_t budget_us);\n"
        "int gp5_flash_program(uint32_t addr,"))
    flash.write_text(source)


def adapt_panel_and_storage(platform):
    controller = platform / "platform/nds32"
    main = controller / "main.c"
    source = main.read_text()
    source = replace_once(source, "0x36, 1, 0xA0,", "0x36, 1, 0xA8,")
    source = replace_once(source, "/* 0x36 = 0xA0: rotation; colour order bit clear (0xA8 swapped red and blue) */",
                          "/* Frost RGB565 panel configuration */")
    source = replace_once(source, "((b >> 3) << 11) | ((g >> 2) << 5) | (r >> 3)",
                          "((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)")
    # The upstream storage claim can erase a previous owner's area, and its settings store lies between Frost's files
    # and Valeton's presets. This profile keeps its own files elsewhere and never touches either.
    source = replace_once(source,
        "    gp5_storage_claim();                             /* gp5_files.c: storage belongs to this firmware (0.5) */\n",
        "")
    tidy = source.index("        gp5_store_tidy();")
    diagnose = source.index("        {   static uint32_t wait_logged;", tidy)
    source = replace_once(source, source[tidy:diagnose], "")
    main.write_text(source)

    adapt_flash(controller, *storage_range())

    font = controller / "text.c"
    source = replace_once(font.read_text(), "((b >> 3) << 11) | ((g >> 2) << 5) | (r >> 3)",
                          "((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)")
    source = replace_once(source, "*b = (p >> 11) & 31u; *g = (p >> 5) & 63u; *r = p & 31u;",
                          "*r = (p >> 11) & 31u; *g = (p >> 5) & 63u; *b = p & 31u;")
    source = replace_once(source, "The panel takes blue-green-red 5-6-5", "The Frost panel uses red-green-blue 5-6-5")
    font.write_text(source)


def adapt_bluetooth(platform):
    """Regular Frost's Bluetooth name, factory radio trim, short connection interval and clean reconnects, and its
    SysEx parser per port, which also keeps firmware updates to USB. Both builds pin the same OpenGP5 commit."""
    controller = platform / "platform/nds32"
    for name in ("bt/ble.c", "bt/ble.h", "bt/gp5_bt.c", "proto.c"):
        path = controller / name
        path.write_text(adapt_media(name, path.read_text()))
    shutil.copyfile(ROOT / "firmware/controller/media_bluetooth.inc", controller / "bt/media_bluetooth.inc")
    shorten_request_wait(controller, controller / "bt/media_bluetooth.inc")
    lighten_bluetooth(controller)


def shorten_request_wait(controller, switch):
    """controller: the platform's nds32 folder; switch: its copy of media_bluetooth.inc."""
    # The driver holds up the sound for up to 300 us until the payload of a connection request arrives. Requests to
    # other devices never get one, and three in a row lost blocks on the pedal. Wait 20 us at most, then look again
    # from the radio's timer: the sound goes on, and a late payload still connects. Bad packets and headers left from
    # a buffer's last request don't count as requests.
    driver = controller / "bt/ble.c"
    source = driver.read_text()
    start = source.index("            uint32_t t0 = __nds32__mfsr(NDS32_SR_PFMC0), t = t0;\n")
    end = source.index("        /* free it, with the bytes", start)
    require("GP5_CTL_MHZ * 300u" in source[start:end], "Unexpected pinned platform source: request wait")
    source = source[:start] + """            uint32_t t0 = __nds32__mfsr(NDS32_SR_PFMC0);
            while (!request_ready(ptr) && !frost_ble_later && __nds32__mfsr(NDS32_SR_PFMC0) - t0 < GP5_CTL_MHZ * 20u) { }
            if (!request_ready(ptr)) {
                if (!frost_ble_later) { frost_ble_later = 1; return; }      /* gp5_bt_irq looks again */
                frost_ble_empty++;
            }
            for (unsigned i = 0; i < len; i++) buf[i] = EM8(ptr + i);
            req_wait_us = (__nds32__mfsr(NDS32_SR_PFMC0) - frost_ble_ended) / GP5_CTL_MHZ;
            if (request_ready(ptr)) frost_ble_request_us = req_wait_us;
        }
""" + source[end:]
    source = replace_once(source, "if (ble.state == BLE_ADVERTISING && (ph & 0xFu) == 5u && len >= 34u) {\n"
                          "            /* a CONNECT_IND",
                          "if (ble.state == BLE_ADVERTISING && !(stat & 0x1Eu) && (ph & 0xFu) == 5u && len >= 34u) {\n"
                          "            /* a CONNECT_IND")
    source = replace_once(source, "        EM16(ptr + 12) = 0; EM16(ptr + 14) = 0;",
                          "        EM16(d + 4) = 0;\n        EM16(ptr + 12) = 0; EM16(ptr + 14) = 0;")
    source = replace_once(source, "static void rx_service(void) ", """uint32_t frost_ble_empty, frost_ble_worst_us, frost_ble_request_us;
static uint32_t frost_ble_ended;         /* when the last event ended */
static uint8_t frost_ble_later;          /* a request without its payload yet: 1 until the second look */
static int request_ready(uint32_t ptr)
{
    return (EM8(ptr + 22) | EM8(ptr + 23)) && (EM8(ptr + 12) | EM8(ptr + 13) | EM8(ptr + 14) | EM8(ptr + 15));
}
static void rx_service(void) """)
    source = replace_once(source, "    if (st & (1u << 3)) rx_service();  ",
                          "    if (st & (1u << 3)) frost_ble_ended = __nds32__mfsr(NDS32_SR_PFMC0);\n"
                          "    if (st & (1u << 3)) rx_service();  ")
    source = replace_once(source, "    if (!(st & (1u << 3))) return;\n",
                          "    if (!(st & (1u << 3))) return;\n"
                          "    if (frost_ble_later) { ev.pending = 0; fine_timer(slot_now() + 2u); return; }\n")
    source = replace_once(source, "    if (!(st & 0x200u) || !ev.pending) return;\n",
                          "    if ((st & 0x200u) && frost_ble_later && !ev.pending) {     /* the second look */\n"
                          "        rx_service();\n"
                          "        frost_ble_later = 0;\n"
                          "        if (ble.state == BLE_ADVERTISING && !ev.pending) adv_schedule(slot_now());\n"
                          "        return;\n"
                          "    }\n"
                          "    if (!(st & 0x200u) || !ev.pending) return;\n")
    source = replace_once(source, "void gp5_ble_irq(void) ", "static void ble_event(void) ")
    source = replace_once(source, "void gp5_bt_irq(void) ", """void gp5_ble_irq(void)
{
    uint32_t t = __nds32__mfsr(NDS32_SR_PFMC0);
    ble_event();
    t = (__nds32__mfsr(NDS32_SR_PFMC0) - t) / GP5_CTL_MHZ;
    if (t > frost_ble_worst_us) frost_ble_worst_us = t;
}

void gp5_bt_irq(void) """)
    driver.write_text(source)
    switch.write_text(replace_once(switch.read_text(), "core_setup();adv_setup();cn.rxi=0;",
                                   "core_setup();adv_setup();cn.rxi=0;frost_ble_later=0;"))
    header = controller / "bt/ble.h"
    header.write_text(replace_once(header.read_text(), "extern struct ble_state ble;\n", "extern struct ble_state ble;\n"
        "/* requests whose payload never came; the longest radio interrupt; the last real request's wait (us) */\n"
        "extern uint32_t frost_ble_empty, frost_ble_worst_us, frost_ble_request_us;\n"))



def lighten_bluetooth(controller):
    """Make the BLE driver share the controller with a classic Bluetooth audio stack (run after shorten_request_wait).

    - The radio interrupts only move packets: L2CAP, ATT, BLE-MIDI and the SysEx port run in the main loop, from a
      16-packet queue. LL control stays in the interrupt (connection updates and channel maps have an instant).
      The interrupt's deepest call chain drops from 288 to about 140 bytes of the shared 4 KB stack.
    - Main-loop sections that share queues with the radio interrupts mask only the Bluetooth lines (FROST_BT_LINES,
      18 and 19 unless the build says otherwise) instead of every interrupt: a long reply no longer holds up the
      audio link or a classic stack's interrupt.
    - gp5_bt_coexist(1) (media_bluetooth.inc) asks a connected central for 30..45 ms and advertises every 417.5 ms
      while classic audio streams; gp5_bt_coexist(0) goes back to 7.5..15 ms and 100 ms.
    - The SysEx port queue holds 128 events instead of 256 (the parser now fills it right before the main loop reads
      it, at most 16 events at a time).
    """
    driver = controller / "bt/ble.c"
    source = driver.read_text()
    source = replace_once(source, "static void frost_ble_conn_fresh(void);   /* media_bluetooth.inc */\n",
                          "static void frost_ble_conn_fresh(void);   /* media_bluetooth.inc */\n"
                          "static void frost_ble_l2cap_poll(void);   /* the main loop's share of the radio's packets */\n"
                          "extern uint16_t frost_ble_adv_gap;       /* media_bluetooth.inc: slots between advertising events */\n")
    source = replace_once(source, "    adv_next = (after + 160u + (slot_now() & 7u)) & SLOT_MASK;  /* about every 100 ms */",
                          "    adv_next = (after + frost_ble_adv_gap + (slot_now() & 7u)) & SLOT_MASK;  /* 100 ms; 417.5 ms beside classic audio */")
    source = replace_once(source, "extern unsigned gp5_irq_global_state(void);\n#define TXQ 32u", """extern unsigned gp5_irq_global_state(void);
/* Frost: what the main loop shares with the radio interrupts is guarded by masking only their lines, so the audio link
 * and any other interrupt (a classic Bluetooth stack's, USB) keep running through a long reply. Every interrupt is off
 * only for the few instructions that change the mask. Inside a radio interrupt the lines are masked already (same
 * level): the lock then changes nothing. A build whose classic stack owns line 18 can pass -DFROST_BT_LINES. */
#ifndef FROST_BT_LINES
#define FROST_BT_LINES ((1u << 18) | (1u << 19))
#endif
static uint32_t frost_bt_lock(void)
{
    unsigned g = gp5_irq_global_state();
    uint32_t m;
    gp5_irq_global(0);
    m = __nds32__mfsr(NDS32_SR_INT_MASK2);
    __nds32__mtsr(m & ~(uint32_t)FROST_BT_LINES, NDS32_SR_INT_MASK2);
    __nds32__dsb();
    if (g) gp5_irq_global(1);
    return m & FROST_BT_LINES;
}
static void frost_bt_unlock(uint32_t was)
{
    unsigned g;
    if (!was) return;
    g = gp5_irq_global_state();
    gp5_irq_global(0);
    __nds32__mtsr(__nds32__mfsr(NDS32_SR_INT_MASK2) | was, NDS32_SR_INT_MASK2);
    __nds32__dsb();
    if (g) gp5_irq_global(1);
}
#define TXQ 32u""")
    source = replace_once(source, """    unsigned i;
    unsigned g = gp5_irq_global_state();                         /* also called from the main loop */
    gp5_irq_global(0);
    if (txq_n >= TXQ || len > 27u) { ble.tx_drop++; if (g) gp5_irq_global(1); return; }""", """    unsigned i;
    uint32_t g = frost_bt_lock();                                /* also called from the main loop */
    if (txq_n >= TXQ || len > 27u) { ble.tx_drop++; frost_bt_unlock(g); return; }""")
    source = replace_once(source, "    txq_n++;\n    if (g) gp5_irq_global(1);\n}", "    txq_n++;\n    frost_bt_unlock(g);\n}")
    # LL control replies are built in the interrupt only: a static buffer keeps them off the stack.
    source = replace_once(source, "static void ll_ctrl(const uint8_t *p, unsigned len)\n{\n    uint8_t r[27];",
                          "static void ll_ctrl(const uint8_t *p, unsigned len)\n{\n    static uint8_t r[27];             /* radio interrupts only */")
    source = replace_once(source, "#define PORTQ 256u                       /* events (4 bytes each) waiting for the main loop */",
                          "#define PORTQ 128u                       /* events (4 bytes each) waiting for the main loop (Frost: was 256) */")
    for old in ("        on = gp5_irq_global_state(); gp5_irq_global(0);\n        if (ble.state == BLE_ADVERTISING && ble.events == seen) {",
                "    on = gp5_irq_global_state(); gp5_irq_global(0);\n    if (ble.state == BLE_CONNECTED && ble.events == seen) {"):
        source = replace_once(source, old, old.replace("on = gp5_irq_global_state(); gp5_irq_global(0);", "on = frost_bt_lock();"))
    source = replace_once(source, "        if (on) gp5_irq_global(1);\n        seen = ble.events; since = gp5_ms();\n        return;",
                          "        frost_bt_unlock(on);\n        seen = ble.events; since = gp5_ms();\n        return;")
    source = replace_once(source, "    if (on) gp5_irq_global(1);\n    seen = ble.events; since = gp5_ms();\n}",
                          "    frost_bt_unlock(on);\n    seen = ble.events; since = gp5_ms();\n}")
    source = replace_once(source, """    ble_watchdog();
    unsigned k = 0, g = gp5_irq_global_state();
    gp5_irq_global(0);""", """    ble_watchdog();
    frost_ble_l2cap_poll();
    unsigned k = 0;
    uint32_t g = frost_bt_lock();""")
    source = replace_once(source, "        portq_head = (uint16_t)((portq_head + 1u) % PORTQ); portq_n--; k += 4u;\n    }\n    if (g) gp5_irq_global(1);",
                          "        portq_head = (uint16_t)((portq_head + 1u) % PORTQ); portq_n--; k += 4u;\n    }\n    frost_bt_unlock(g);")
    source = replace_once(source, "    unsigned i, j, g;\n    uint32_t ms;\n    if (ble.state != BLE_CONNECTED || !ble.midi_notify) return 0;",
                          "    unsigned i, j;\n    uint32_t ms, g;\n    if (ble.state != BLE_CONNECTED || !ble.midi_notify) return 0;")
    source = replace_once(source, "    g = gp5_irq_global_state(); gp5_irq_global(0);\n    for (i = 0; i + 4u <= n; i += 4u) {",
                          "    g = frost_bt_lock();\n    for (i = 0; i + 4u <= n; i += 4u) {")
    source = replace_once(source, "            if (b == 0xF7) { ox_flush(); ble.sysex_tx++; }\n        }\n    }\n    if (g) gp5_irq_global(1);",
                          "            if (b == 0xF7) { ox_flush(); ble.sysex_tx++; }\n        }\n    }\n    frost_bt_unlock(g);")
    # The queue between the interrupt and the main loop, inside the part the host test runs (ble_receive.h).
    source = replace_once(source, "static void rx_service(void)            /* every received packet since the last look */", """/* Frost: L2CAP packets (ATT, BLE-MIDI, signaling) received in the radio interrupt wait here for the main loop, so the
 * interrupt never parses MIDI, walks the attribute table or builds replies. Written by the interrupt only; the main
 * loop takes from the front with the radio lines masked. A full queue drops the packet (frost_ble_l2q_drop). */
#define L2Q 16u
static struct { uint8_t len, data[27]; } l2q[L2Q];
static volatile uint8_t l2q_head, l2q_n;
uint32_t frost_ble_l2q_drop, frost_ble_l2q_peak;
static void l2q_push(const uint8_t *p, unsigned len)
{
    unsigned i, at;
    if (l2q_n >= L2Q || len > sizeof l2q[0].data) { frost_ble_l2q_drop++; return; }
    at = (l2q_head + l2q_n) % L2Q;
    l2q[at].len = (uint8_t)len;
    for (i = 0; i < len; i++) l2q[at].data[i] = p[i];
    l2q_n++;
    if (l2q_n > frost_ble_l2q_peak) frost_ble_l2q_peak = l2q_n;
}
/* Main loop: everything waiting, while the SysEx queue has room for one packet's events (at most 9; 16 kept free). */
static void frost_ble_l2cap_poll(void)
{
    uint8_t p[27];
    unsigned len, i;
    uint32_t g;
    while (l2q_n && PORTQ - portq_n >= 16u) {
        g = frost_bt_lock();
        len = l2q[l2q_head].len;
        for (i = 0; i < len; i++) p[i] = l2q[l2q_head].data[i];
        l2q_head = (uint8_t)((l2q_head + 1u) % L2Q); l2q_n--;
        frost_bt_unlock(g);
        l2cap(p, len);
    }
}
static void rx_service(void)            /* every received packet since the last look */""")
    source = replace_once(source, "        uint8_t buf[40];\n        if (!(cntl & 0x8000u)) break;",
                          "        static uint8_t buf[40];          /* radio interrupts only (one level: they never nest) */\n        if (!(cntl & 0x8000u)) break;")
    source = replace_once(source, "            else if ((ph & 3u) == 2u) l2cap(buf, len);",
                          "            else if ((ph & 3u) == 2u) l2q_push(buf, len);   /* the main loop parses it */")
    source = replace_once(source, "void ble_poll(void) { ble.clock = slot_now(); }",
                          "void ble_poll(void) { ble.clock = slot_now(); frost_ble_l2cap_poll(); }")
    driver.write_text(source)
    header = controller / "bt/ble.h"
    header.write_text(replace_once(header.read_text(), "void gp5_bt_set_enabled(int on);\n",
        "void gp5_bt_set_enabled(int on);\n"
        "#define FROST_BLE_LIGHT 1                    /* lighten_bluetooth: 7E 5A 7F (media_io.c) */\n"
        "/* 1 while classic Bluetooth audio streams: a connected central is asked for 30..45 ms and advertising slows to\n"
        " * 417.5 ms, so the BLE link takes less radio time and fewer interrupts; 0 goes back. Main loop only. */\n"
        "void gp5_bt_coexist(int classic_busy);\n"
        "extern uint8_t frost_ble_coex;\n"
        "/* main-loop queue: packets dropped because it was full; the most it held */\n"
        "extern uint32_t frost_ble_l2q_drop, frost_ble_l2q_peak;\n"))


# Everything the audio interrupt runs in each block, in calling order.
HOT_CODE = (
    "gp5_link_irq", "wait_gap", "gp5_spis_cs_idle", "gp5_spis_done", "gp5_spis_flags", "gp5_spis_ch_status",
    "gp5_spis_rearm", "gp5_spis_start", "gp5_tuner_link", "process_frame",
    "frost_native_unpack20", "mix_block", "a2r_run", "room", "cq_rfft*", "cq_irfft*", "gp5_usb_audio_record",
    "usb_audio_link_block", "play_block", "rec_push",
)


def adapt_hot_code(platform, code=HOT_CODE, callers="audio_link.c|spis.c|gp5_tuner.c"):
    """Run the controller's audio from RAM, in one piece. In flash it shared cache lines with itself and with the
    screen code, so its cost moved by 2% of a block whenever unrelated code moved it."""
    controller = platform / "platform/nds32"
    layout = controller / "start/app.ld"
    sections = "".join(f"        *(.text.{name})\n" for name in code)
    layout.write_text(replace_once(layout.read_text(), "    .text : {\n",
        "    .hot : {\n        . = ALIGN(32);\n        __hot_start = .;\n" + sections +
        "        . = ALIGN(32);\n        __hot_end = .;\n    } > RAM AT > APP\n"
        "    __hot_lmastart = LOADADDR(.hot);\n    .text : {\n"))

    startup = controller / "start/startup.c"
    source = replace_once(startup.read_text(), "void gp5_startup(void)\n",
                          "extern char __hot_start[], __hot_end[];\nextern const char __hot_lmastart[];\n"
                          "void gp5_startup(void)\n")
    startup.write_text(replace_once(source, "    for (d = __bss_start; d < _end; ) *d++ = 0;\n",
        "    for (d = __hot_start, s = __hot_lmastart; d < __hot_end; ) *d++ = *s++;\n"
        "    for (d = __hot_start; d < __hot_end; d += 32) {      /* out of the data cache, nothing old in the other */\n"
        "        __nds32__cctlva_wbinval_one_lvl(NDS32_CCTL_L1D_VA_WB, (void *)d);\n"
        "        __nds32__dsb();\n"
        "        __nds32__cctlva_wbinval_one_lvl(NDS32_CCTL_L1I_VA_INVAL, (void *)d);\n"
        "    }\n"
        "    __nds32__isb();\n"
        "    for (d = __bss_start; d < _end; ) *d++ = 0;\n"))

    # Calls between RAM and flash need the long form. Shared instructions (EX9, IFC) would be fetched from flash.
    build = controller / "build.sh"
    source = replace_once(build.read_text(), "  nds32le-elf-gcc $CF $X -I",
        f'  case "$b" in {callers}) X=-mcmodel=large ;; esac\n  nds32le-elf-gcc $CF $X -I')
    build.write_text(replace_once(source, "nds32le-elf-gcc -Os -nostartfiles",
                                  "nds32le-elf-gcc -Os -mno-ex9 -mno-ifc -nostartfiles"))


def check_hot_code(symbols, disassembly, code=HOT_CODE):
    """Every function of code is in RAM, and none fetches shared instructions from flash."""
    placed = {name: int(address, 16) for address, _, name in (line.split()[-3:] for line in symbols.splitlines()
              if len(line.split()) == 3)}
    start, end = placed["__hot_start"], placed["__hot_end"]
    inside = {name for name, address in placed.items() if start <= address < end and not name.startswith("__hot")}
    missing = [name for name in code if not any(fnmatch.fnmatchcase(found, name) for found in inside)]
    require(not missing, f"Audio code left in flash: {missing}")
    require("ex9.it" not in disassembly and "ifcall" not in disassembly, "Audio code shares instructions with flash.")
    return end - start


def adapt_kernel(profile):
    # Two NAM layers on the DSP and 21 on the controller: both peaked below 90% on the pedal with all stages on.
    split = profile / "split.h"
    split.write_text(replace_once(split.read_text(), "#define A2_SPLIT   5  ", "#define A2_SPLIT   2  "))
    # Four bits at a time: the DSP checks a new capture inside one audio block.
    blob = profile / "kernel/a2r_blob.c"
    source = replace_once(blob.read_text(),
        "        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));\n",
        "        c = (c >> 4) ^ table[c & 15u];\n        c = (c >> 4) ^ table[c & 15u];\n")
    table = []
    for value in range(16):
        for _ in range(4):
            value = value >> 1 ^ (0xEDB88320 if value & 1 else 0)
        table.append(f"0x{value:08x}u")
    source = replace_once(source, "    uint32_t c = 0xFFFFFFFFu;\n",
        "    static const uint32_t table[16] = {\n        " + ", ".join(table[:8]) + ",\n        " +
        ", ".join(table[8:]) + ",\n    };\n    uint32_t c = 0xFFFFFFFFu;\n")
    blob.write_text(source)


def write_array(path, ctype, name, values):
    lines = [", ".join(values[start:start + 8]) + "," for start in range(0, len(values), 8)]
    path.write_text(f"static const {ctype} {name}[] = {{\n    " + "\n    ".join(lines) + "\n};\n")


def check_capture(capture):
    require(68 <= len(capture) <= 4608 and len(capture) % 4 == 0,
            "Expected a word-aligned NAM-Loader A2R capture of at most 4608 bytes.")
    magic, length, crc = struct.unpack_from("<4sII", capture)
    require(magic == b"A2R1" and length == len(capture) and capture[12] == 23
            and crc == zlib.crc32(capture[12:]), "Bad A2R1 header or checksum.")
    require(all(math.isfinite(x) for x in struct.unpack_from("<ff", capture, 36)),
            "Non-finite native capture output parameters.")
    return capture


def read_cab(path):
    cabinet = path.read_bytes()
    require(len(cabinet) == 16 + 512 * 4 and struct.unpack_from("<4sIII", cabinet) == (b"CAB1", 512, 48000, 0),
            "Expected a 512-tap CAB1 file at 48 kHz.")
    taps = struct.unpack_from("<512f", cabinet, 16)
    require(all(math.isfinite(x) for x in taps) and 0 < sum(map(abs, taps)) <= 32,
            "Cabinet coefficients are silent, non-finite or outside profile headroom.")
    return cabinet, taps


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", required=True, type=Path, help="new directory outside Frost")
    parser.add_argument("--toolchains", required=True, type=Path)
    parser.add_argument("--capture", required=True, type=Path, help="NAM-Loader A2R1 file")
    parser.add_argument("--cab", required=True, type=Path, help="512-tap 48 kHz CAB1 file")
    options = parser.parse_args()
    capture = check_capture(options.capture.read_bytes())
    cabinet, taps = read_cab(options.cab)
    work = options.work.resolve()
    tools = options.toolchains.resolve()
    reference, platform, platform_commit = stage_reference(work, tools)
    adapt_panel_and_storage(platform)
    adapt_bluetooth(platform)
    adapt_hot_code(platform)

    profile = work / "frost-native"
    shutil.copytree(ROOT / "firmware/native_nam", profile)
    for name in ("kernel", "cab"):
        shutil.copytree(reference / name, profile / name)
    shutil.copyfile(reference / "split.h", profile / "split.h")
    adapt_kernel(profile)
    for name in ("display_color.h", "boot_logo.h"):
        shutil.copyfile(ROOT / "firmware/controller" / name, profile / "nds32" / name)
    for name in EFFECT_HEADERS:
        (profile / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / name, profile / name)
    shutil.copyfile(reference / "LICENSE", work / "NAM-Loader-LICENSE")
    write_array(profile / "native_model.h", "uint32_t", "frost_native_model",
                [f"0x{word:08x}u" for (word,) in struct.iter_unpack("<I", capture)])
    write_array(profile / "native_cab.h", "float", "frost_native_cab", [f"{tap.hex()}f" for tap in taps])

    manifest = {
        "id": "frost-native",
        "name": "Frost Native NAM 48 kHz",
        "version": build_version(),
        "description": "Experimental GP-5 analog route with native A2-Lite, a 512-tap cabinet, eight effects, "
                       "USB audio and Bluetooth MIDI at 48 kHz.",
        "platform": "1.2",
        "audio": {"sample_rate": 48000, "link_words": 208, "link_early": True, "commands_in_ram": True},
        # The DSP finishes the sound but both sides are equal, so 32 words of our own carry it instead of the platform's
        # 64, which would not fit the link. The controller hands it to USB.
        "usb_audio": {"record_from": "control"},
        "bluetooth": True,
        "control": {"mhz": 320},
    }
    (profile / "firmware.json").write_text(json.dumps(manifest, indent=2) + "\n")

    env = os.environ.copy()
    env["GP5_KEEP_ELF"] = str(work / "dsp.elf")
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    platform_nds = platform / "platform/nds32"
    host = work / "native-profile-host"
    host_source = ROOT / "tests/native_nam_profile_host.c"
    dsp_host = work / "native-dsp-host.o"
    cc = (os.environ.get("CC", "cc"), "-std=gnu11", "-O2", "-ffp-contract=off",
        "-DGP5_SAMPLE_RATE=48000u", "-DGP5_LINK_WORDS=208u", "-DGP5_CTL_MHZ=320u",
        "-DGP5_LINK_TOTAL=264u", "-DGP5_USB_PLAY_AT=200u", "-DGP5_USB_AUDIO", "-DGP5_USB_RECORD_CONTROL", "-I", profile, "-I", platform_nds,
    )
    run(*cc, "-DFROST_TEST_DSP", "-c", host_source, "-o", dsp_host, cwd=work)
    run(*cc, host_source, dsp_host, profile / "nds32/native_audio.c", "-DFROST_FLASH_AT=frost_test_flash_at",
        "-include", ROOT / "tests/native_nam_flash_host.h", profile / "nds32/storage.c", "-lm", "-o", host, cwd=work)
    # The storage test runs the address check of the flash driver that is really built in.
    driver = (platform_nds / "hal/flash.c").read_text()
    start = driver.index("#define WRITABLE ")
    (profile / "flash_range.h").write_text(driver[start:driver.index("static void forget_cached", start)])
    storage_host = work / "native-storage-host"
    run(*cc, "-DFROST_FLASH_AT=frost_test_flash_at", "-include", ROOT / "tests/native_nam_flash_host.h",
        ROOT / "tests/native_nam_storage_host.c", profile / "nds32/storage.c", profile / "kernel/a2r_blob.c",
        "-o", storage_host, cwd=work)
    effects_host = work / "native-post-effects-host"
    run(*cc[:4], "-I", ROOT, ROOT / "tests/native_nam_post_effects_host.c", "-lm", "-o", effects_host, cwd=work)
    inserts_host = work / "native-insert-effects-host"
    run(*cc[:4], "-I", ROOT, ROOT / "tests/native_nam_insert_effects_host.c", "-lm", "-o", inserts_host, cwd=work)
    # The Bluetooth test runs the receive code that is really built in.
    driver = (platform_nds / "bt/ble.c").read_text()
    parts = (("uint32_t frost_ble_empty", "static void conn_after_event"), ("static void ble_event", "/* ----"))
    (profile / "ble_receive.h").write_text("".join(
        driver[driver.index(first):driver.index(after, driver.index(first))] for first, after in parts))
    bluetooth_host = work / "native-bluetooth-host"
    run(*cc, ROOT / "tests/native_nam_bluetooth_host.c", "-o", bluetooth_host, cwd=work)
    settings_host = work / "native-settings-host"
    run(*cc[:4], "-I", ROOT, ROOT / "tests/native_nam_settings_host.c", "-lm", "-o", settings_host, cwd=work)
    controls_host = work / "native-controls-host"
    run(*cc, "-DFROST_FLASH_AT=frost_test_flash_at", "-include", ROOT / "tests/native_nam_flash_host.h",
        ROOT / "tests/native_nam_controls_host.c", profile / "nds32/firmware.c", profile / "nds32/settings.c",
        profile / "nds32/storage.c",
        profile / "kernel/a2r_blob.c", platform_nds / "text.c", "-o", controls_host, cwd=work)
    dump = work / "file-storage.bin"
    flash_image = bytearray(b"\xff" * 0x200000)
    for address, kind, slot, name, data in ((0x0D6000, "nam", 30, "Last capture", capture),
                                            (0x0FF000, "cab", 20, "Last cab", cabinet)):
        content = file_header(kind, slot, 7, name, data) + data
        flash_image[address:address + len(content)] = content
    dump.write_bytes(flash_image)
    renders = work / "renders"
    renders.mkdir()
    host_result = "\n\n".join((tool_output(host, renders), tool_output(effects_host),
                               tool_output(inserts_host), tool_output(settings_host), tool_output(bluetooth_host),
                               tool_output(storage_host, dump), tool_output(controls_host, renders)))
    print(host_result, flush=True)
    (work / "host-verification.txt").write_text(host_result + "\n")

    image = work / "GP-5_Frost_Native_NAM_48k.bin"
    run("bash", "platform/build_firmware.sh", profile, image, cwd=platform, env=env)
    run(sys.executable, "-B", "tools/gp5tool.py", "check", image, cwd=platform)
    info = tool_output(sys.executable, "-B", platform / "tools/gp5tool.py", "info", image)
    require("Frost Native NAM 48 kHz" in info and "48000 Hz" in info, "Wrong embedded firmware identity.")
    (work / "image-inspection.txt").write_text(info + "\n")

    controller = shutil.copyfile(platform_nds / "out/app.elf", work / "controller.elf")
    shutil.copyfile(platform_nds / "out/app.map", work / "controller.map")
    for elf, prefix, bin_dir, expected in (
        (work / "dsp.elf", "arm-none-eabi", tools / "arm/bin",
         {"a2r_run", "capture", "first", "frost_effects_front", "frost_effects_back", "frost_gate_block",
          "frost_drive_block", "frost_eq_block", "frost_chorus_block", "frost_post_delay_block",
          "frost_post_reverb_block"}),
        (controller, "nds32le-elf", tools / "andes/v3s/nds32le-elf-mculib-v3s/bin",
         {"a2r_run", "frost_native_start", "process_frame", "fw_draw", "cab", "frost_store_scan", "gp5_flash_program",
          "usb_audio_link_block", "gp5_usb_audio_record", "gp5_bt_set_enabled", "fw_midi"}),
    ):
        symbols = tool_output(bin_dir / f"{prefix}-nm", "--defined-only", elf)
        names = {line.split()[-1] for line in symbols.splitlines() if line.strip()}
        require(expected <= names, f"{elf.name} missing native symbols: {sorted(expected - names)}")
        require(not names & {"gp5_storage_claim", "gp5_store_tidy", "gp5_store_save"},
                f"{elf.name} can write outside its own storage.")
        elf.with_suffix(".symbols.txt").write_text(symbols + "\n")
        sections = tool_output(bin_dir / f"{prefix}-objdump", "-h", elf)
        elf.with_suffix(".sections.txt").write_text(sections + "\n")

    andes = tools / "andes/v3s/nds32le-elf-mculib-v3s/bin/nds32le-elf-objdump"
    hot = check_hot_code(controller.with_suffix(".symbols.txt").read_text(),
                         tool_output(andes, "-d", "-j", ".hot", controller))
    print(f"controller audio code: {hot} bytes, all in RAM")

    app = (platform_nds / "out/app.bin").stat().st_size
    require(APP_BASE + app <= storage_range()[0], f"The controller image ({app} bytes) reaches the file storage.")

    tracked_inputs = sorted(path for path in (ROOT / "firmware/native_nam").rglob("*") if path.is_file())
    tracked_inputs.extend(ROOT / path for path in (
        "firmware/controller/boot_logo.h", "firmware/controller/display_color.h",
        "firmware/controller/media_bluetooth.inc", "tools/media_compat.py",
        "firmware/version.h", "tests/native_nam_profile_host.c", "tests/native_nam_post_effects_host.c",
        "tests/native_nam_insert_effects_host.c", "tests/native_nam_storage_host.c",
        "tests/native_nam_settings_host.c", "tests/native_nam_bluetooth_host.c", "tests/native_nam_controls_host.c", "tests/native_nam_flash_host.h", "tools/build_native_nam.py",
        "tools/native_nam_files.py", "tools/build_native_nam_baseline.py",
        *EFFECT_HEADERS,
    ))
    metadata = {
        "frost_revision": git(ROOT, "rev-parse", "HEAD"),
        "nam_loader_revision": NAM_LOADER_COMMIT,
        "platform_revision": platform_commit,
        "manifest": manifest,
        "inputs": {str(path.relative_to(ROOT)): hashlib.sha256(path.read_bytes()).hexdigest()
                   for path in tracked_inputs},
        "capture_sha256": hashlib.sha256(capture).hexdigest(),
        "cab_sha256": hashlib.sha256(cabinet).hexdigest(),
        "image": image.name,
        "bytes": image.stat().st_size,
        "sha256": hashlib.sha256(image.read_bytes()).hexdigest(),
    }
    (work / "build-input.json").write_text(json.dumps(metadata, indent=2) + "\n")
    print(f"Frost image: {image}\nSHA-256: {metadata['sha256']}")


if __name__ == "__main__":
    main()
