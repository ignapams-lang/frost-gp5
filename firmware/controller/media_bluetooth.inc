/* Included by the media BLE driver after ble_start. Main loop only.
 * Stop/resume BLE events without touching shared clocks or recalibrating RF.
 * A local OFF drops a connection; the phone will observe link loss. */
void gp5_bt_set_enabled(int on)
{
    unsigned irq;
    if(!frost_ble_ready || (!!on)==(ble.state!=BLE_OFF))return;
    irq=gp5_irq_global_state();gp5_irq_global(0);
    BIT_SET(BLE+0x00,1u<<8,0);
    R32(BLE+0x0C)=0;R32(BT+0x0C)=0;
    clear_entry();ev.pending=0;
    R32(BLE+0x18)=0xFFFFFFFFu;R32(BT+0x18)=0xFFFFFFFFu;
    if(ble.state==BLE_CONNECTED){++ble.disconnects;ble.last_reason=0x16;}
    ble.state=BLE_OFF;
    tx_reset();portq_head=portq_n=0;sxn=in_sx=0;
    cccd[0]=cccd[1]=0;ble.midi_notify=0;
    if(on){
        core_setup();adv_setup();cn.rxi=0;
        BIT_SET(BLE+0x00,1u<<8,1u<<8);
        ble.state=BLE_ADVERTISING;adv_schedule(slot_now());
    }
    if(irq)gp5_irq_global(1);
}

/* Ask the central for a short connection interval. Phones pick ~30-50 ms on their own (Android: 45 ms measured
 * on the pedal, 2026-12-14), and every editor request needs at least two connection events; OpenGP5's driver never
 * asked. 1.5 s after each connection (after service discovery) the L2CAP signaling channel carries a Connection
 * Parameter Update Request: 7.5..15 ms, latency 0, supervision time-out 5 s. The central answers 0x13 (accepted or
 * rejected, kept in frost_ble_upd_result | 0x80) and, if accepted, moves with an LL connection update, which the
 * driver follows (ble.updates). Apple's accessory guidelines want a minimum of 15 ms (a multiple of 15 ms, or
 * 15..15 ms), so an iPhone rejects 7.5..15 ms: after a rejection the pedal asks once more for 15..15 ms
 * (frost_ble_upd_retry). Android keeps the first answer. At most two requests a connection. Main loop only.
 *
 * Beside classic Bluetooth audio (gp5_bt_coexist(1)) the pedal asks for 30..45 ms instead (within Apple's rules:
 * a multiple of 15 ms, max at least 15 ms above min), and advertises every 417.5 ms (one of Apple's recommended
 * intervals) instead of ~100 ms: the BLE link then takes a quarter of the radio time and of the interrupts, and
 * the editor answers a little slower. A change of mode asks again at once on a live connection. */
static uint32_t frost_ble_upd_conn = 0xFFFFFFFFu, frost_ble_upd_since;
uint8_t frost_ble_upd_result;            /* 0 not answered (yet); 0x80 accepted; 0x81 rejected */
uint8_t frost_ble_upd_asked;             /* requests sent (wraps) */
uint8_t frost_ble_upd_retry;             /* 1: the 15 ms request went out on this connection */
uint8_t frost_ble_coex;                  /* 1: classic audio is streaming (gp5_bt_coexist) */
static uint8_t frost_ble_upd_again;      /* the mode changed: ask again on this connection */
uint16_t frost_ble_adv_gap = 160u;       /* slots between advertising events: 160 (100 ms) or 668 (417.5 ms) */
/* The radio interrupts' level beside classic audio. 2 (the default, as without it) runs them above the audio link (3),
 * so they nest on top of it: about 350 bytes more of the shared 4 KB stack at the worst moment (172 for the entry, 176
 * for the deepest call chain). 3 runs them at the link's own level: they wait for the audio block to end (up to
 * ~1.2 ms) and never nest on it, which costs no stack; with 30..45 ms connection events there is time for that
 * wait, but it is untested on the pedal (at 3, behind NAM Loader, older drivers missed most 7.5 ms events). A build
 * whose classic stack owns line 18 leaves 18 out of FROST_BT_LINES (ble.c) and its level alone. */
#ifndef FROST_BLE_COEX_LEVEL
#define FROST_BLE_COEX_LEVEL 2u
#endif
#ifndef FROST_BT_LINES
#define FROST_BT_LINES ((1u << 18) | (1u << 19))
#endif
void gp5_bt_coexist(int classic_busy)
{
    uint8_t on = (uint8_t)!!classic_busy;
    unsigned level = on ? FROST_BLE_COEX_LEVEL : 2u;
    if (on == frost_ble_coex) return;
    frost_ble_coex = on;
    frost_ble_adv_gap = on ? 668u : 160u;   /* from the next advertising event */
    frost_ble_upd_again = 1;
    if (frost_ble_ready) {
        if (FROST_BT_LINES & (1u << 18)) gp5_irq_priority(18, level);
        gp5_irq_priority(19, level);
    }
}
static void frost_ble_ask_interval(uint32_t now)
{
    static const uint8_t req[12]   = { 0x12, 0x01, 8, 0, 6, 0, 12, 0, 0, 0, 0xF4, 0x01 };    /* 7.5..15 ms */
    static const uint8_t req15[12] = { 0x12, 0x02, 8, 0, 12, 0, 12, 0, 0, 0, 0xF4, 0x01 };   /* 15..15 ms (iOS) */
    static const uint8_t reqco[12] = { 0x12, 0x03, 8, 0, 24, 0, 36, 0, 0, 0, 0xF4, 0x01 };   /* 30..45 ms (classic audio) */
    if (ble.state != BLE_CONNECTED) { frost_ble_upd_conn = 0xFFFFFFFFu; frost_ble_upd_again = 0; return; }
    if (frost_ble_upd_again) {                                   /* asked in the other mode: start over, no wait */
        frost_ble_upd_again = 0;
        if (frost_ble_upd_conn == ble.connects) {
            frost_ble_upd_conn = ble.connects + 0x80000000u; frost_ble_upd_since = now - 1500u;
            frost_ble_upd_result = 0; frost_ble_upd_retry = 0;
        }
    }
    if (frost_ble_upd_conn == ble.connects) {                    /* asked on this connection already */
        if (frost_ble_upd_result == 0x81u && !frost_ble_upd_retry && !frost_ble_coex) {
            l2cap_send(5, req15, sizeof req15);
            frost_ble_upd_retry = 1; frost_ble_upd_result = 0; frost_ble_upd_asked++;
        }
        return;
    }
    if (frost_ble_upd_conn != ble.connects + 0x80000000u) {      /* a new connection: start its 1.5 s wait */
        frost_ble_upd_conn = ble.connects + 0x80000000u; frost_ble_upd_since = now;
        frost_ble_upd_result = 0; frost_ble_upd_retry = 0; return;
    }
    if (now - frost_ble_upd_since < 1500u) return;
    if (frost_ble_coex) {
        if (ble.interval >= 48u && ble.interval <= 72u) { frost_ble_upd_conn = ble.connects; return; }   /* 30..45 ms */
        l2cap_send(5, reqco, sizeof reqco);
        frost_ble_upd_conn = ble.connects; frost_ble_upd_asked++;
        return;
    }
    if (ble.interval && ble.interval <= 24u) { frost_ble_upd_conn = ble.connects; return; }   /* already <= 15 ms */
    l2cap_send(5, req, sizeof req);
    frost_ble_upd_conn = ble.connects; frost_ble_upd_asked++;
}

/* A new connection starts with clean BLE-MIDI parser state. conn_start (ble.c) kept the last connection's
 * half-filled reply notification (ox/oxn: the link dropped between two parts of a reply, which the main loop
 * writes 16 events at a time) and a SysEx or channel message half collected (in_sx/sxn, ch_n/ch_status). The
 * first reply on the next connection then went out with the old bytes in front of its F0, so the editor lost
 * it and waited for its time-out. Events already queued for the main loop stay; the CCCD stays as it was too
 * (every central writes it again on connecting; resetting it is a change to try on the pedal first). Packets of the
 * last connection still waiting for the main loop (l2q, ble.c) are dropped too.
 * BLE interrupt, from conn_start, before the connection's first event. */
static void frost_ble_conn_fresh(void)
{
    oxn = 0; sxn = in_sx = 0; ch_n = ch_status = 0;
#ifdef L2Q                                   /* (builds with lighten_bluetooth) */
    l2q_head = l2q_n = 0;                   /* packets of the last connection the main loop has not taken yet */
#endif
}
