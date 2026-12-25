/* Included by the media BLE driver after ble_start. Main loop only.
 * Stop/resume BLE events without touching shared clocks or recalibrating RF.
 * A local OFF drops a connection; the phone will observe link loss. */
#ifdef FROST_BT_OWN
#include "frost_btc.h"
static uint8_t frost_btc_used;           /* its memory lies over BLE's: no BLE again until the pedal is switched off */
#endif
#ifdef FROST_BLE_BESIDE
/* BLE beside the own classic link (frost_bt_share.h): its memory is moved off the link's (tools/media_compat.py), the two
 * share the window table, and of line 18 only the fine timer's bit is BLE's. */
#include "frost_bt_share.h"
#define FROST_BT_LINE_OFF() (R32(BT+0x0C)&=~FROST_BT_SHARE_BLE_TIMER)
#define FROST_BT_LINE_CLEAR() (R32(BT+0x18)=FROST_BT_SHARE_BLE_TIMER)
#else
#define FROST_BT_LINE_OFF() (R32(BT+0x0C)=0)
#define FROST_BT_LINE_CLEAR() (R32(BT+0x18)=0xFFFFFFFFu)
#endif
void gp5_bt_set_enabled(int on)
{
    unsigned irq;
#ifdef FROST_BT_OWN
    if(on && frost_btc_used)return;
#endif
    if(!frost_ble_ready || (!!on)==(ble.state!=BLE_OFF))return;
    irq=gp5_irq_global_state();gp5_irq_global(0);
    BIT_SET(BLE+0x00,1u<<8,0);
    R32(BLE+0x0C)=0;FROST_BT_LINE_OFF();
    clear_entry();ev.pending=0;
    R32(BLE+0x18)=0xFFFFFFFFu;FROST_BT_LINE_CLEAR();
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

#if defined(FROST_BLE_BESIDE) && defined(FROST_BT_OWN)
/* BLE's own core, stopped in the middle of an event, can stay deaf: it takes no event any more, and neither off and on nor a
 * reset of the classic core helps (seen on the pedal, 2026-12-25: "advertising", and nothing on the air). Its reset clears
 * the radio timing that ble.c's rf_setup wrote once: kept over it. BLE off, and core_setup after. */
static void frost_ble_core_reset(void)
{
    static const uint16_t keep[6]={0x70,0x74,0x78,0x7C,0x80,0x190};
    uint32_t v[6];unsigned i,n,b;
    for(i=0;i<6u;i++)v[i]=R32(BLE+keep[i]);
    for(b=31;b>=30u;b--){BIT_SET(BLE+0x00,1u<<b,1u<<b);for(n=0;n<20000u && (R32(BLE+0x00)&1u<<b);n++){}}
    for(i=0;i<6u;i++)R32(BLE+keep[i])=v[i];
}
static void frost_ble_around(int on)     /* a reset of the core: BLE off before, and on after if it was */
{
    static uint8_t was;
    if(!on){was=(uint8_t)(ble.state!=BLE_OFF);gp5_bt_set_enabled(0);
        {unsigned irq=gp5_irq_global_state();gp5_irq_global(0);frost_ble_core_reset();if(irq)gp5_irq_global(1);}}
    else if(was)gp5_bt_set_enabled(1);
}
/* The classic core was reset (at the link's start, after an error): its fine timer and line 18's enable for it may be gone.
 * An armed event needs neither (its end comes on line 19); a planned one gets its alarm again. */
static void frost_ble_rearm(void)
{
    uint32_t now;
    if(ble.state==BLE_OFF||!ev.pending)return;
    now=slot_now();
    fine_timer(slot_diff(ev.slot,now)>10?ev.slot-8u:now+1u);
}
#endif
#ifdef FROST_BT_OWN
void frost_btc_request(int on)           /* main loop, from the USB command */
{
    uint8_t a[6];unsigned i;
    if(!frost_ble_ready)return;
    if(frost_btc_on())frost_btc_stop();
    if(!on)return;
#ifdef FROST_BLE_BESIDE
    frost_bt_share_rearm=frost_ble_rearm;  /* BLE stays as it is */
    frost_bt_share_ble=frost_ble_around;
#else
    gp5_bt_set_enabled(0);
    frost_btc_used=1;
#endif
    /* The classic address isn't a random one: its top two bits are 0, as in every classic image before. Computers
     * remember it, and pairing computes with all of it. */
    for(i=0;i<6u;i++)a[i]=our_addr[i];
    a[5]&=0x3Fu;
    frost_btc_start(a);
}
#endif

/* Ask the central for a short connection interval. Phones pick ~30-50 ms on their own (Android: 45 ms measured
 * on the pedal, 2026-12-14), and every editor request needs at least two connection events; OpenGP5's driver never
 * asked. 1.5 s after each connection (after service discovery) the L2CAP signaling channel carries a Connection
 * Parameter Update Request: 7.5..15 ms, latency 0, supervision time-out 5 s. The central answers 0x13 (accepted or
 * rejected, kept in frost_ble_upd_result | 0x80) and, if accepted, moves with an LL connection update, which the
 * driver follows (ble.updates). Apple's accessory guidelines want a minimum of 15 ms (a multiple of 15 ms, or
 * 15..15 ms), so an iPhone rejects 7.5..15 ms: after a rejection the pedal asks once more for 15..15 ms
 * (frost_ble_upd_retry). Android keeps the first answer. At most two requests a connection. Main loop only. */
static uint32_t frost_ble_upd_conn = 0xFFFFFFFFu, frost_ble_upd_since;
uint8_t frost_ble_upd_result;            /* 0 not answered (yet); 0x80 accepted; 0x81 rejected */
uint8_t frost_ble_upd_asked;             /* requests sent (wraps) */
uint8_t frost_ble_upd_retry;             /* 1: the 15 ms request went out on this connection */
#ifdef FROST_BLE_BESIDE
static uint8_t frost_ble_awake;          /* an answer or a new interval is on its way: no event may be left out */
static uint32_t frost_ble_awake_since;
static int frost_ble_music(void) { return frost_btc_on() && frost_btc_data.state == 3u; }
#endif
#if defined(FROST_BLE_BESIDE) && defined(FROST_BT_OWN)
/* ble.c's watchdog plans the advertising again when its events stop. When that didn't help three times running, the core
 * itself is stuck: reset it. Not the classic link's, which goes on. Main loop. */
uint8_t frost_ble_revived;               /* wraps */
static void frost_ble_revive(void)
{
    static uint32_t events,again;
    if(ble.state!=BLE_ADVERTISING||ble.events!=events){events=ble.events;again=ble.adv_restarts;return;}
    if(ble.adv_restarts-again<3u)return;
    again=ble.adv_restarts;frost_ble_revived++;
    frost_ble_around(0);frost_ble_around(1);
}
#endif
static void frost_ble_ask_interval(uint32_t now)
{
#if defined(FROST_BLE_BESIDE) && defined(FROST_BT_OWN)
    frost_ble_revive();
#endif
    static const uint8_t req[12]   = { 0x12, 0x01, 8, 0, 6, 0, 12, 0, 0, 0, 0xF4, 0x01 };    /* 7.5..15 ms */
    static const uint8_t req15[12] = { 0x12, 0x02, 8, 0, 12, 0, 12, 0, 0, 0, 0xF4, 0x01 };   /* 15..15 ms (iOS) */
#ifdef FROST_BLE_BESIDE
    unsigned ms = frost_bt_share_ask(ble.state == BLE_CONNECTED, frost_ble_music(), ble.interval, now);
    if (ms) {
        uint8_t r[12] = { 0x12, 0x03, 8, 0, 0, 0, 0, 0, 0, 0, 0xF4, 0x01 };
        r[6] = (uint8_t)(ms * 4u / 5u); r[4] = ms > 15u ? (uint8_t)((ms - 15u) * 4u / 5u) : r[6];     /* 1.25 ms each; a range of 15 ms, as Apple wants */
        l2cap_send(5, r, sizeof r); frost_ble_upd_asked++;
        frost_ble_awake = 1; frost_ble_awake_since = now;
        frost_ble_upd_conn = ble.connects; frost_ble_upd_retry = 1;     /* the request below would undo it */
    }
    if (frost_ble_awake && now - frost_ble_awake_since > 3000u) frost_ble_awake = 0;
#endif
    if (ble.state != BLE_CONNECTED) { frost_ble_upd_conn = 0xFFFFFFFFu; return; }
#ifdef FROST_BLE_BESIDE
    if (frost_ble_music()) return;                               /* not a short one now */
#endif
    if (frost_ble_upd_conn == ble.connects) {                    /* asked on this connection already */
        if (frost_ble_upd_result == 0x81u && !frost_ble_upd_retry) {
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
    if (ble.interval && ble.interval <= 24u) { frost_ble_upd_conn = ble.connects; return; }   /* already <= 15 ms */
    l2cap_send(5, req, sizeof req);
    frost_ble_upd_conn = ble.connects; frost_ble_upd_asked++;
}

/* A new connection starts with clean BLE-MIDI parser state. conn_start (ble.c) kept the last connection's
 * half-filled reply notification (ox/oxn: the link dropped between two parts of a reply, which the main loop
 * writes 16 events at a time) and a SysEx or channel message half collected (in_sx/sxn, ch_n/ch_status). The
 * first reply on the next connection then went out with the old bytes in front of its F0, so the editor lost
 * it and waited for its time-out. Events already queued for the main loop stay; the CCCD stays as it was too
 * (every central writes it again on connecting; resetting it is a change to try on the pedal first).
 * BLE interrupt, from conn_start, before the connection's first event. */
static void frost_ble_conn_fresh(void)
{
    oxn = 0; sxn = in_sx = 0; ch_n = ch_status = 0;
}
