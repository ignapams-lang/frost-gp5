/* The air between the pedal and one central that plays music to it (A2DP over the own classic link) and keeps a BLE
 * connection with it too (the web, MIDI): what the music loses, and BLE, with broken packets.
 *
 * tests/frost_bt_share_host.c runs the real classic link (frost_btc.c) on a simulated core, packet by packet, but its caller
 * only polls. This one is a level up: one radio each, slot by slot (625 us), and
 *
 * - the central's A2DP source: an SBC media packet every few frames (5 frames of bitpool 53 = 612 bytes with RTP and L2CAP,
 *   every 14.5 ms), cut into baseband packets as long as the pedal takes (1, 3 or 5 slots, frost_btc_slots), repeated
 *   until acknowledged; a queue that drops its oldest packet when it holds more than so many ms of music (what the pedal
 *   counts as lost: frost_a2dp.c's sequence gaps);
 * - the central's own BLE events at their anchors: it starts no classic packet that would reach into them;
 * - the pedal's window table as frost_bt_share.c fills it (the real file, built beside this one): BLE claims its event
 *   when planned, arms it 8 slots before, leaves events out while music plays (frost_bt_share_skip); the link writes a
 *   window in every turn 2 to 14 slots ahead (keep_windows) where frost_bt_share_may lets it;
 * - broken packets both ways: a packet the pedal doesn't get, or an answer the central doesn't, is sent again.
 *
 * It gives, for each media packet, when its last byte came (or that it was lost), for tests/test_frost_bt_air.py and
 * tools/bt_air.py, which turn that into pauses for a playback buffer. A model: its central is one possible central (how
 * long it holds off before its BLE events, how long it keeps them) and the pedal's radio has no other cost. */
#ifndef FROST_BLE_BESIDE
#define FROST_BLE_BESIDE 1
#endif
#ifndef FROST_BTC_HOST
#define FROST_BTC_HOST 1
#endif
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "firmware/controller/frost_bt_share.c"           /* built in: its state is cleared before each run */
#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API __attribute__((visibility("default")))
#endif

#define CLKM 0x07FFFFFFu
#define MAXQ 64
#define MAXOUT 200000

/* ---- what frost_bt_share.c reads and calls ---- */
static uint16_t table[16 * 2];                                 /* the window table: entry e at byte 4e (state, structure) */
uint16_t btc_host_mem(uint32_t at) { return at < 0x40u ? table[at / 2] : 0; }
void btc_host_mem_set(uint32_t at, uint16_t v) { if (at < 0x40u) table[at / 2] = v; }
uint8_t frost_btc_slots = 3;
static uint32_t given[16];                                     /* the slot each entry was written for */
static uint32_t now_slot;
static int link_ends;                                          /* slot the link's last window ended: refill waits 7 */
static void keep_windows(uint32_t n);
static uint32_t kw_at[4]; static int kw_n;                 /* window ends to come: keep_windows then */
static void later(uint32_t at) { if (kw_n < 4) kw_at[kw_n++] = at; }
void frost_btc_refill(void) { if ((int32_t)(now_slot - (uint32_t)link_ends) >= 7) keep_windows(now_slot); }

/* ---- the settings of a run ---- */
static struct {
    int slots;              /* 1, 3, 5: frost_btc_slots */
    int edr;                /* 0: basic rate; 2: 2-DHx sizes */
    int bitpool, frames;    /* SBC, 44.1 kHz joint stereo, 8 subbands, 16 blocks; frames per media packet */
    double err, err_ans;    /* a broken packet from the central; a broken answer from the pedal */
    int every;              /* BLE interval in slots; 0: no BLE */
    int ev_slots;           /* the pedal's claim after its receive window (FROST_BLE_EVENT_SLOTS) */
    int c_before, c_hold;   /* the central: slots it keeps free before its anchor, slots its BLE event holds the radio */
    int c_fit;              /* 1: the central sends a shorter packet when a long one wouldn't end before its BLE event */
    int queue_ms;           /* the central's queue: drops its oldest packet past this much music */
    int giveback;           /* 1: at its event's end BLE's slots go back to the link at once */
    int midi_every;         /* a BLE event with data every this many events (traffic for frost_bt_share_skip); 0 never */
    uint32_t seed;
    int burst;              /* broken packets come in runs: mean run length in packets (1: independent) */
    int blind;              /* 1: the music comes from another device (a phone), which knows nothing of BLE's events */
    double wifi;            /* > 0: a Wi-Fi channel covers 22 of the 79 classic channels and breaks this share of what hops there */
    int afh;                /* 1: the link hops only over the other 57 (frost_btc_channels after LMP_set_AFH) */
} P;

/* ---- state ---- */
static uint32_t rng;
static double rnd(void) { rng = rng * 1664525u + 1013904223u; return (rng >> 8) * (1.0 / 16777216.0); }
static int bad_now;                                            /* the channel is in a bad run */
static int broken(double p)
{
    if (P.burst <= 1) return rnd() < p;
    /* two states: a bad run lasts burst packets on average and gives the same mean p */
    { double leave = 1.0 / P.burst, enter = p * leave / (1.0 - p);
      if (bad_now) { if (rnd() < leave) bad_now = 0; } else if (rnd() < enter) bad_now = 1;
      return bad_now; }
}

static int broken_hop(double p)                               /* a classic packet on the channel it hops to */
{
    if (P.wifi > 0.0) { unsigned ch = P.afh ? 22u + (unsigned)(rnd() * 57.0) : (unsigned)(rnd() * 79.0); if (ch < 22u) return rnd() < P.wifi; }
    return broken(p);
}

static struct { double made; int bytes, sent, frag, frag_len, frag_bytes, waiting_ack; } q[MAXQ];
static int qh, qn;                                             /* the central's queue */
static uint32_t made_n;
static double out_made[MAXOUT], out_came[MAXOUT];              /* per media packet: made (us), came (us), -1: lost */
static uint32_t out_n;
static struct { uint32_t turns_central, sent, heard, broken_c, broken_a, unheard, repeats, dropped, polls;
                uint32_t ble_central, ble_pedal, ble_skipped, ble_late, ble_refused, ble_collide, ble_data;
                uint32_t pedal_windows, pedal_withheld; } st;

static uint32_t pedal_busy_to, central_busy_to;                /* first free slot */
static uint32_t anchor;                                        /* the central's next BLE anchor */
static struct { uint32_t slot; int planned, armed, timer_at, skip_to; } ble;

static int pay(int slots)                                      /* payload bytes of the longest packet of that many slots */
{
    if (P.edr == 2) return slots >= 5 ? 679 : slots >= 3 ? 367 : 54;
    return slots >= 5 ? 339 : slots >= 3 ? 183 : 27;
}
static int frame_bytes(void) { return 4 + 8 + (16 * P.bitpool + 8 + 7) / 8; }   /* joint stereo, 8 subbands, 16 blocks */
static double packet_us(void) { return P.frames * 128.0 / 44100.0 * 1e6; }

static int is_turn(uint32_t k) { return !(k & 1u); }           /* the central's slots: the even ones of its clock */

static void keep_windows(uint32_t n)
{
    uint32_t k;
    for (k = 2; k < 15u; k++) {
        uint32_t at = (n + k) & CLKM, e = 4u * (at & 15u);
        unsigned v = table[e / 2];
        if (!is_turn(at) || v == 1u || v == 2u) continue;
        if (k > 8u && v && v != 0x11u && v != 0x21u) continue;
        if (!frost_bt_share_may(at)) { st.pedal_withheld++; continue; }
        table[e / 2] = 1u; table[e / 2 + 1] = 0; given[at & 15u] = at;
    }
}

/* ---- BLE: the pedal's side as ble.c after media_compat.beside(), the central's anchors ---- */
static int music_on(void) { return 1; }
static void ble_plan(uint32_t n, uint32_t at)
{
    int32_t d;
    ble.slot = at & CLKM; ble.planned = 1; ble.armed = 0;
    frost_bt_share_claim(ble.slot, 1u + frost_bt_share_event_slots(1), n);
    d = (int32_t)(ble.slot - n);
    ble.timer_at = d <= 12 ? (int)n : (int)(ble.slot - 8u);
}
static void ble_next(uint32_t n, uint32_t from, int traffic)
{
    unsigned k = frost_bt_share_skip(music_on() && P.every < 48, traffic);
    uint32_t at = from + (uint32_t)P.every * (k + 1u);
    st.ble_skipped += k;
    while ((int32_t)(at - n) < 2) { at += (uint32_t)P.every; st.ble_late++; }
    ble_plan(n, at);
}
static void ble_timer(uint32_t n)
{
    if (!ble.planned || ble.armed || (int32_t)(n - (uint32_t)ble.timer_at) < 0) return;
    if ((int32_t)(ble.slot - n) < 2) { st.ble_late++; frost_bt_share_release(); ble_next(n, ble.slot, 0); return; }
    if (!frost_bt_share_arm(ble.slot, 1u + frost_bt_share_event_slots(1), n)) { st.ble_refused++; ble.timer_at = (int)(n + 1u); return; }
    { unsigned e = 4u * (ble.slot & 15u); table[e / 2] = 2u; given[ble.slot & 15u] = ble.slot; }
    ble.armed = 1;
}

/* ---- the central ---- */
static void produce(double t)
{
    while (made_n * packet_us() <= t) {
        double age;
        if (qn == MAXQ) { out_made[out_n] = made_n * packet_us(); out_came[out_n++] = -1; st.dropped++; made_n++; continue; }
        {   int i = (qh + qn) % MAXQ;
            memset(&q[i], 0, sizeof q[i]);
            q[i].made = made_n * packet_us(); q[i].bytes = 4 + 13 + P.frames * frame_bytes(); qn++; made_n++; }
        /* the oldest whole packets out while there is too much music waiting (one being sent stays) */
        for (;;) {
            int h = qh;
            age = (qn) * packet_us();
            if (age <= P.queue_ms * 1000.0 || qn < 2) break;
            if (q[h].sent || q[h].waiting_ack) {                /* the head is under way: drop the next one */
                int j = (qh + 1) % MAXQ, m;
                if (out_n < MAXOUT) { out_made[out_n] = q[j].made; out_came[out_n++] = -1; }
                for (m = 1; m < qn - 1; m++) q[(qh + m) % MAXQ] = q[(qh + m + 1) % MAXQ];
                qn--;
            } else {
                if (out_n < MAXOUT) { out_made[out_n] = q[h].made; out_came[out_n++] = -1; }
                qh = (qh + 1) % MAXQ; qn--;
            }
            st.dropped++;
        }
    }
}
static int central_free_until(uint32_t k)                      /* slots from k the central may use before its BLE event */
{
    int32_t d;
    if (!P.every || P.blind) return 1 << 20;
    d = (int32_t)(anchor - k) - P.c_before;
    return d;
}

/* ---- one run ---- */
static void reset(void)
{
    memset(table, 0, sizeof table); memset(given, 0, sizeof given); memset(&st, 0, sizeof st); memset(&ble, 0, sizeof ble);
    memset(q, 0, sizeof q); qh = qn = 0; made_n = 0; out_n = 0; pedal_busy_to = central_busy_to = 0; link_ends = -100;
    { uint8_t r0 = frost_bt_share_rest[0], r1 = frost_bt_share_rest[1], reach = frost_bt_share_reach; int i;
      memset(&sh, 0, sizeof sh); sh.held = -1; sh.far = 0; sh.every = sh.withheld = sh.refused = SLOTS;
      for (i = 0; i < 64; i++) (void)frost_bt_share_skip(0, 0);   /* its count of quiet events back to 0 */
      frost_bt_share_rest[0] = r0; frost_bt_share_rest[1] = r1; frost_bt_share_reach = reach; }
    frost_bt_share_release(); memset(&frost_bt_share_count, 0, sizeof frost_bt_share_count);
    rng = P.seed ? P.seed : 1u; bad_now = 0; now_slot = 0; kw_n = 0;
    frost_btc_slots = (uint8_t)P.slots;
}

API void air_set(int slots, int edr, int bitpool, int frames, double err, double err_ans, int every, int ev_slots,
                 int c_before, int c_hold, int c_fit, int queue_ms, int giveback, int midi_every, unsigned seed, int burst)
{
    P.slots = slots; P.edr = edr; P.bitpool = bitpool; P.frames = frames; P.err = err; P.err_ans = err_ans; P.every = every;
    P.ev_slots = ev_slots; P.c_before = c_before; P.c_hold = c_hold; P.c_fit = c_fit; P.queue_ms = queue_ms;
    P.giveback = giveback; P.midi_every = midi_every; P.seed = seed; P.burst = burst;
    frost_bt_share_event[1] = (uint8_t)ev_slots;
}
API void air_blind(int on) { P.blind = on; }
API void air_wifi(double breaks, int afh) { P.wifi = breaks; P.afh = afh; }
API void air_pedal(int reach, int rest0, int rest1) { frost_bt_share_reach = (uint8_t)reach; frost_bt_share_rest[0] = (uint8_t)rest0; frost_bt_share_rest[1] = (uint8_t)rest1; }

API void air_run(double ms)
{
    uint32_t n, end = (uint32_t)(ms * 1000.0 / 625.0) + 64u, ble_events = 0;
    int cur = -1; uint32_t cur_len = 0; int cur_heard = 0;
    reset();
    if (P.every) { anchor = 40u; ble_plan(0, anchor); }
    for (n = 0; n < end; n++) {
        double t = n * 625.0;
        unsigned e = 4u * (n & 15u), v = table[e / 2];
        now_slot = n;
        produce(t);
        { int i, j = 0; for (i = 0; i < kw_n; i++) { if (kw_at[i] == n) keep_windows(n); else kw_at[j++] = kw_at[i]; } kw_n = j; }
        frost_btc_refill();                                      /* the main loop (frost_btc_poll) */
        /* the pedal's BLE alarm */
        if (P.every) ble_timer(n);
        /* the central's BLE event at its anchor */
        if (P.every && n == anchor) {
            int pedal_there = ble.planned && ble.armed && ble.slot == n && v == 2u && given[n & 15u] == n && pedal_busy_to <= n;
            int data = P.midi_every && (ble_events % (unsigned)P.midi_every) == 0u;
            uint32_t hold = (uint32_t)(pedal_there ? (data ? P.c_hold + 1 : P.c_hold) : 1);
            st.ble_central++; ble_events++;
            if (!P.blind && central_busy_to < n + hold) central_busy_to = n + hold;
            if (pedal_there) {
                st.ble_pedal++; if (data) st.ble_data++;
                frost_bt_share_heard(!broken(P.err));
                pedal_busy_to = n + (data ? 2u : 1u);
                table[e / 2] = 4u;
                frost_bt_share_release();
                if (P.giveback) later(n + (data ? 2u : 1u));         /* the event-end interrupt, a slot later */
                ble_next(n, n, data);
            } else if (ble.planned && ble.slot == n) {
                if (ble.armed) { st.ble_collide++; table[e / 2] = 0; frost_bt_share_heard(0); }   /* the pedal's radio was on a classic packet */
                frost_bt_share_release();
                ble_next(n, n, 0);
            }
            anchor += (uint32_t)P.every;
            if (!P.blind) { if (table[e / 2] == 1u && given[n & 15u] == n) table[e / 2] = 0x11u; continue; }   /* a window of the link here hears nothing */
        }
        /* a pedal BLE entry with no central there (planned off the anchor): never here, the two share the anchors */
        if (v == 2u && given[n & 15u] == n && n != anchor) table[e / 2] = 0;
        /* the classic turn */
        if (!is_turn(n)) continue;
        if (central_busy_to > n) { if (v == 1u && given[n & 15u] == n) table[e / 2] = 0x21u; continue; }
        {
            int listening = v == 1u && given[n & 15u] == n && pedal_busy_to <= n;
            uint32_t len = 0; int bytes = 0, poll = 0, room = central_free_until(n);
            st.turns_central++;
            if (listening) st.pedal_windows++;
            if (v == 1u && given[n & 15u] == n) table[e / 2] = listening ? 0x11u : 0x21u;
            /* what the central sends */
            if (cur >= 0) { len = cur_len; bytes = q[cur].frag_bytes; if ((int)len + 1 > room) len = 0; }
            else if (qn) {
                int left = q[qh].bytes - q[qh].sent, s;
                for (s = P.slots; s >= 1; s -= 2) {
                    if (s != P.slots && !P.c_fit) break;
                    if (s + 1 <= room) { len = (uint32_t)s; break; }
                }
                if (len) {
                    int take = left < pay((int)len) ? left : pay((int)len);
                    while (len > 1 && take <= pay((int)len - 2)) len -= 2;   /* the shortest that holds it */
                    cur = qh; cur_len = len; bytes = take; q[qh].frag_bytes = take; q[qh].waiting_ack = 1;
                }
            } else if (room >= 2) { len = 1; poll = 1; }
            if (!len) { if (listening) link_ends = (int)n; continue; }
            if (poll) st.polls++; else { st.sent++; if (cur_heard) st.repeats++; }
            central_busy_to = n + len + 1u;
            if (!listening) { if (!poll) { st.unheard++; cur_heard = 1; } continue; }
            pedal_busy_to = n + len + 1u; link_ends = (int)(n + len);
            if (broken_hop(P.err)) { if (!poll) { st.broken_c++; cur_heard = 1; } later(n + len); continue; }
            if (!poll) st.heard++;
            if (broken_hop(P.err_ans)) { if (!poll) { st.broken_a++; cur_heard = 1; } later(n + len); continue; }
            if (!poll) {   /* acknowledged */
                q[cur].sent += bytes; q[cur].waiting_ack = 0; cur_heard = 0;
                if (q[cur].sent >= q[cur].bytes) {
                    if (out_n < MAXOUT) { out_made[out_n] = q[cur].made; out_came[out_n++] = (n + len + 1u) * 625.0; }
                    qh = (qh + 1) % MAXQ; qn--;
                }
                cur = -1;
            }
            later(n + len);
        }
    }
}

/* per media packet in the order made: made (us), came (us) or -1 */
API uint32_t air_packets(double *made, double *came, uint32_t max)
{
    uint32_t i, n = out_n < max ? out_n : max;
    /* out_* is in the order packets left the central (came, or dropped); sort by made for the playback model */
    for (i = 0; i < n; i++) { made[i] = out_made[i]; came[i] = out_came[i]; }
    return n;
}
API uint32_t air_count(uint32_t *out)
{
    const uint32_t v[] = { st.turns_central, st.sent, st.heard, st.broken_c, st.broken_a, st.unheard, st.repeats, st.dropped,
                           st.polls, st.ble_central, st.ble_pedal, st.ble_skipped, st.ble_late, st.ble_refused, st.ble_collide,
                           st.ble_data, st.pedal_windows, st.pedal_withheld, made_n,
                           frost_bt_share_count.withheld, frost_bt_share_count.withdrawn, frost_bt_share_count.far };
    memcpy(out, v, sizeof v);
    return (uint32_t)(sizeof v / sizeof v[0]);
}
