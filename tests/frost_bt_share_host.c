/* BLE beside Frost's own classic link, on one simulated radio: the real classic link (frost_btc.c, built with
 * FROST_BLE_BESIDE) against frost_btc_host.c's core and caller, and BLE's event planning as ble.c does it after
 * tools/media_compat.py's beside(): it claims an event's slots when planned, arms its entry with the fine timer on line 18
 * (bit 9) 8 slots before or at once when 12 or fewer are left, and plans the next one at the event's end (line 19). The core
 * starts what the table says at each slot; one side's entry that comes while the other is on air counts as a collision.
 * frost_bt_share.c is built beside this file (tests/test_frost_bt_share.py). */
#define FROST_BLE_BESIDE 1
#ifndef FROST_IRQ_AGAIN
#define FROST_IRQ_AGAIN 0                                      /* gp5_bt_irq looks again before it leaves: off here, to see the main loop find what was missed */
#endif
#include "tests/frost_btc_host.c"
#include "firmware/controller/frost_bt_share.h"

#define BLE_CS 0x3C0u                                          /* CS(0) beside the link (tools/media_compat.py) */
static struct {
    int on, every, adv, run, hook;                             /* interval (slots), advertising, slots on air, rearm after resets */
    uint32_t next, slot;                                       /* the next event's start; the planned one */
    int pending, armed, timer, timer_resets;                   /* the fine timer counts only if set after the core's last reset */
    uint32_t timer_at, planned_at;
    double ends, end_irq;
    int busy, deaf;                                            /* deaf: the core was reset in the middle of its event */
    uint32_t offs, run_n, missed, late, collide_ble, collide_classic, stalls, gap, gap_most, plans;
} b;
static double s_ends = 1e18, s_irq = 1e18; static int s_busy;
static int line18, race;                                       /* line 18 is up: only its rise calls; race: windows end while BLE's timer is being answered */
static void window_over(void) { s_ends = 1e18; s_busy = 0; if (running >= 0) mem[running / 2] = 0x11u; running = -1; if (!wedge) pend |= 1u << 14; }

static int ble_claims;                                         /* slots an event claims, if not the usual: a wide first window */
static unsigned ble_slots(void) { return ble_claims ? (unsigned)ble_claims : b.adv ? 8u : 1u + FROST_BLE_EVENT_SLOTS; }   /* as frost_ble_slots(): a short window */
static void ble_timer(uint32_t at)                             /* fine_timer(): BT+0xB8, BT+0x18 = 0x200, BT+0x0C |= 0x200 */
{ b.timer = 1; b.timer_at = at & CLK; b.timer_resets = resets; pend &= ~FROST_BT_SHARE_BLE_TIMER; reg[IRQ_ON / 4] |= FROST_BT_SHARE_BLE_TIMER; }
static void ble_arm(void)
{
    uint32_t n = slot_at(t), e = 4u * (b.slot & 15u);
    if (!frost_bt_share_arm(b.slot, ble_slots(), n)) { ble_timer(n + 1u); return; }
    mem[(e + 2u) / 2] = (uint16_t)BLE_CS; mem[e / 2] = 2u;
    b.armed = 1; b.pending = 0;
}
static void ble_plan(void)                                     /* schedule() for the next event ahead */
{
    uint32_t n = slot_at(t);
    int32_t d;
    for (;;) {
        d = apart(b.next, n);
        if (d >= 2) break;
        b.next = (b.next + (uint32_t)b.every) & CLK; b.late++; b.gap++;
    }
    b.slot = b.next; b.pending = 1; b.armed = 0; b.plans++; b.planned_at = n;
    frost_bt_share_claim(b.slot, ble_slots(), n);
    if (d <= 12) ble_arm(); else ble_timer(b.slot - 8u);
}
static void ble_next(void)                                     /* after an event or a skipped one */
{
    if (b.gap > b.gap_most) b.gap_most = b.gap;
    b.next = (b.next + (uint32_t)(b.adv ? (uint32_t)b.every + (slot_at(t) & 7u) : (uint32_t)b.every)) & CLK;
    ble_plan();
}
static void ble_rearm(void) { uint32_t n = slot_at(t); if (b.on && b.pending) ble_timer(apart(b.slot, n) > 10 ? b.slot - 8u : n + 1u); }
static void ble_around(int on)                                 /* frost_ble_around(): off before a reset, afresh after */
{
    if (mem[4u * (b.slot & 15u) / 2] == 2u) mem[4u * (b.slot & 15u) / 2] = 0;
    b.pending = b.armed = b.timer = 0; frost_bt_share_release();
    b.on = on; b.busy = 0; b.ends = b.end_irq = 1e18;
    if (on) { b.offs++; b.deaf = 0; b.next = (slot_at(t) + 40u) & CLK; ble_plan(); }
}
static void bt_irq_once(void)                                  /* line 18, as beside() leaves gp5_bt_irq */
{
    uint32_t st = 0, v;
    unsigned k = 0;
    if (frost_btc_on()) { frost_btc_irq(); if (!(btc_host_read(IRQ_NOW) & FROST_BT_SHARE_BLE_TIMER)) return; }
    if (race && s_busy && s.state == FROST_BTC_LINK) window_over();
    while ((v = btc_host_read(IRQ_NOW) & FROST_BT_SHARE_BLE_TIMER) != 0u && ++k < 8u) { btc_host_write(IRQ_CLEAR, v); st |= v; }
    if (!(st & FROST_BT_SHARE_BLE_TIMER) || !b.pending) return;
    if (apart(b.slot, slot_at(t)) < 2) { b.pending = 0; b.late++; b.gap++; ble_next(); return; }   /* too late: skip it */
    ble_arm();
}
static void bt_irq(void) { unsigned k = 0; do bt_irq_once(); while (FROST_IRQ_AGAIN && (pend & reg[IRQ_ON / 4]) && ++k < 4u); }
static void ble_irq(void)                                      /* line 19: the event's end */
{
    if (b.armed) mem[4u * (b.slot & 15u) / 2] = 0;
    b.armed = 0; frost_bt_share_release();
    ble_next();
}

API void share_start(uint32_t our, uint32_t theirs, double phase, int slots, int every, int adv, int run, int hook, double delay)
{
    frost_bt_share_rearm = 0; frost_btc_slots = (uint8_t)slots; ble_claims = 0; line18 = 0;
    sim_start(our, theirs, phase, 0.0, 1, delay);
    memset(&b, 0, sizeof b); memset(&frost_bt_share_count, 0, sizeof frost_bt_share_count);
    frost_bt_share_release();
    s_ends = s_irq = 1e18; s_busy = 0;
    b.every = every; b.adv = adv; b.run = run; b.hook = hook; b.ends = b.end_irq = 1e18;
    frost_bt_share_rearm = hook ? ble_rearm : 0; frost_bt_share_ble = hook && every ? ble_around : 0;
    if (every) { b.on = 1; b.next = (slot_at(t) + 40u) & CLK; ble_plan(); }
}
/* Runs that many ms, as sim_run, with BLE's events beside. */
API void share_run(double ms, double loop)
{
    double end = t + ms * 1000.0, mainloop = t + loop;
    int seen_resets = resets;
    while (t < end) {
        if (resets != seen_resets) { seen_resets = resets; if (b.busy) b.deaf = 1; }
        double slot_next = 625.0 * ((double)(uint64_t)(t / 625.0) + 1.0), n = slot_next;
        if (s_ends < n) n = s_ends;
        if (b.ends < n) n = b.ends;
        if (s_irq < n) n = s_irq;
        if (b.end_irq < n) n = b.end_irq;
        if (mainloop < n) n = mainloop;
        t = n;
        if (t >= s_ends) window_over();
        if (t >= b.ends) { b.ends = 1e18; b.busy = 0; b.end_irq = t + irq_delay; }
        if (t == slot_next) {
            uint32_t sl = slot_at(t + 0.5), e = 4u * (sl & 15u);
            if (b.timer && b.timer_resets == resets && (reg[IRQ_ON / 4] & FROST_BT_SHARE_BLE_TIMER) && apart(sl, b.timer_at) >= 0) { b.timer = 0; pend |= FROST_BT_SHARE_BLE_TIMER; }
            if (b.on && b.pending && !b.armed && apart(sl, b.slot) > 64) { b.stalls++; b.pending = 0; b.gap++; b.next = sl; ble_next(); }   /* its alarm never came */
            if (mem[e / 2] == 2u) {
                mem[e / 2] = 4u;
                if (b.deaf) { }                                 /* never runs, never ends */
                else if (s_busy || b.busy) { b.collide_ble++; b.missed++; b.gap++; b.end_irq = t + irq_delay; }
                else { b.busy = 1; b.run_n++; b.gap = 0; b.ends = t + 625.0 * b.run - 150.0; }
            } else if (mem[e / 2] == 1u && b.busy) { b.collide_classic++; mem[e / 2] = 0x21u; pend |= I_SKIPPED; }
            else if (s_busy && mem[e / 2] == 1u) { mem[e / 2] = 0x21u; pend |= I_SKIPPED; }
            else if (!s_busy && (reg[CTRL / 4] & CTRL_ON)) {
                if (mem[e / 2] == 1u && stuck) pend |= I_SKIPPED;
                else if (mem[e / 2] == 1u) { s_busy = 1; mem[e / 2] = 3u; running = (int)e; s_ends = window(e, t); if (s_ends < t) s_ends = t; }
            }
        }
        if (fault_at) { fault_at = 0; reg[WHY / 4] = 1u << 3; pend |= I_ERROR; s_ends = 1e18; s_busy = 0; running = -1; }
        if (!(reg[CTRL / 4] & CTRL_ON)) { if (s_busy) stuck = 1; s_busy = 0; s_ends = 1e18; running = -1; }
        if ((pend & reg[IRQ_ON / 4]) && !line18) { line18 = 1; s_irq = t + irq_delay; }
        if (t >= s_irq) { s_irq = 1e18; sim.irq_calls++; bt_irq(); }
        if (!(pend & reg[IRQ_ON / 4])) line18 = 0;
        if (t >= b.end_irq) { b.end_irq = 1e18; ble_irq(); }
        if (t >= mainloop) { mainloop = t + loop; frost_btc_poll(); }
        if (s_busy && s_ends > t + 1e8 && s.state == FROST_BTC_SCAN && mem[LINK / 2] == M_WAIT) { s_busy = 0; s_ends = 1e18; running = -1; }
    }
}
/* BLE's side, then the table's counters (frost_bt_share_count) */
API unsigned share_report(uint32_t *out)
{
    const uint32_t v[] = { b.run_n, b.missed, b.late, b.collide_ble, b.collide_classic, b.stalls, b.gap_most, b.plans,
                           frost_bt_share_count.claims, frost_bt_share_count.armed, frost_bt_share_count.refused,
                           frost_bt_share_count.withheld, frost_bt_share_count.withdrawn, frost_bt_share_count.moved,
                           frost_bt_share_count.resets, b.offs };
    memcpy(out, v, sizeof v);
    return (unsigned)(sizeof v / sizeof v[0]);
}
/* From now on: a BLE connection whose events come every that many slots and claim that many; every 0: none any more */
API void share_ble(int every, int claims)
{
    ble_claims = claims;
    if (mem[4u * (b.slot & 15u) / 2] == 2u) mem[4u * (b.slot & 15u) / 2] = 0;
    b.pending = b.armed = b.timer = b.adv = b.busy = 0; b.ends = b.end_irq = 1e18; frost_bt_share_release(); b.on = every != 0; b.every = every; b.run = claims;
    if (every) { b.next = (slot_at(t) + 16u) & CLK; ble_plan(); }
}
/* BLE claims all the slots ahead for that many ms */
API void share_race(int on) { race = on; }
API void share_hog(int ms) { while (ms--) { frost_bt_share_claim(slot_at(t) + 1u, 30u, slot_at(t)); share_run(1.0, 200.0); } frost_bt_share_release(); }
API unsigned share_quiet(unsigned what) { return what == 2u ? frost_btc_quiet.missed : what ? frost_btc_quiet.stuck : frost_btc_quiet.times; }
API void share_restart(void) { static const uint8_t a[6] = { 1, 2, 3, 4, 5, 6 }; frost_btc_stop(); frost_btc_start(a); }
API void share_first_start(void) { static const uint8_t a[6] = { 1, 2, 3, 4, 5, 6 }; frost_btc_stop(); s.ran = 0; s.scanned = 0; s.scan_at = s.scan_try = 0; reg[CTRL / 4] &= ~CTRL_ON; frost_btc_start(a); }
API unsigned share_skip(int music, int traffic) { return frost_bt_share_skip(music, traffic); }
API unsigned share_ask(int linked, int music, unsigned interval, unsigned ms) { return frost_bt_share_ask(linked, music, interval, ms); }
API int share_reach(uint32_t v) { uint32_t was = 0; return frost_btc_tune(5, v, &was) ? (int)was : -1; }
API int share_tune(uint32_t v) { uint32_t was = 0; return frost_btc_tune(4, v, &was) ? (int)was : -1; }
API void share_fault(void) { fault_at = 1; }
API void share_fill(unsigned at, unsigned bytes, unsigned v) { unsigned i; for (i = 0; i < bytes; i += 2u) mem[(at + i) / 2] = (uint16_t)v; }
API unsigned share_changed(unsigned at, unsigned bytes, unsigned v) { unsigned i, c = 0; for (i = 0; i < bytes; i += 2u) c += mem[(at + i) / 2] != (uint16_t)v; return c; }
/* Line 18's bits: what the link leaves of BLE's timer bit */
API unsigned share_bits(unsigned what)
{
    static const uint8_t a[6] = { 1, 2, 3, 4, 5, 6 };
    if (what == 0) { reg[IRQ_ON / 4] |= FROST_BT_SHARE_BLE_TIMER; frost_btc_start(a); return reg[IRQ_ON / 4]; }   /* start: its enable stays */
    if (what == 1) { reg[IRQ_ON / 4] |= FROST_BT_SHARE_BLE_TIMER; frost_btc_stop(); return reg[IRQ_ON / 4]; }     /* stop */
    if (what == 2) { pend |= FROST_BT_SHARE_BLE_TIMER | I_ENDED; reg[IRQ_ON / 4] |= FROST_BT_SHARE_BLE_TIMER; frost_btc_irq(); return pend; }   /* its interrupt: the bit stays pending */
    if (what == 3) { b.armed = 1; b.slot = slot_at(t) + 30u; mem[4u * (b.slot & 15u) / 2] = 2u; frost_bt_share_arm(b.slot, 1u, slot_at(t)); frost_btc_stop(); return mem[4u * (b.slot & 15u) / 2]; }   /* the link's stop leaves BLE's entry */
    return 0;
}
