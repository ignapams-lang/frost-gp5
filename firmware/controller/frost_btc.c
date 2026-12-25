/* Frost's own Bluetooth Classic link, first step (a test image only, FROST_BT_OWN): the pedal waits to be called
 * (page scan), takes the caller's FHS, follows it to its channel and keeps the link in step. The
 * messages of the link itself go to frost_btc_link.c; what happened is counted here and read over USB.
 *
 * The core finds the access code, answers with the ID packet, hops and checks the CRC. This file prepares its memory,
 * places each receive window (the window table, 16 entries, one a slot) and corrects the clock from what came in.
 * Clocks count slots (625 us) and wrap at 27 bits. Everything but start, stop and the time-outs runs in the interrupt. */
#if defined(FROST_BT_OWN) || defined(FROST_BTC_HOST)
#include <stdint.h>
#include <string.h>
#include "bt_classic_baseband.h"
#include "frost_btc.h"

#ifdef FROST_BTC_HOST                                          /* tests/frost_btc_host.c: a simulated radio */
extern uint32_t btc_host_read(uint32_t reg);
extern void btc_host_write(uint32_t reg, uint32_t v);
extern uint16_t btc_host_mem(uint32_t at);
extern void btc_host_mem_set(uint32_t at, uint16_t v);
#define REG(a) btc_host_read(a)
#define SETREG(a, v) btc_host_write(a, v)
#define MEM(a) btc_host_mem(a)
#define SETMEM(a, v) btc_host_mem_set(a, (uint16_t)(v))
#else
#define REG(a) (*(volatile uint32_t *)(0x40008000u + (a)))
#define SETREG(a, v) (*(volatile uint32_t *)(0x40008000u + (a)) = (v))
#define MEM(a) (*(volatile uint16_t *)(0x80000000u + (a)))
#define SETMEM(a, v) (*(volatile uint16_t *)(0x80000000u + (a)) = (uint16_t)(v))
#endif
#ifdef FROST_BLE_BESIDE                                        /* BLE beside the link: the window table and line 18 are shared */
#include "frost_bt_share.h"
#define BTC_MINE (~FROST_BT_SHARE_BLE_TIMER)                   /* line 18's bits that are the link's */
#else
#define BTC_MINE 0xFFFFFFFFu
#define frost_bt_share_from(slot, length, now, wait) 1
#define frost_bt_share_may(slot) 1
#define frost_bt_share_ours(at) 1
#define frost_bt_share_often(now) 0
#define frost_bt_share_after_reset() ((void)0)
#endif
extern uint32_t gp5_ms(void);
extern unsigned gp5_irq_global_state(void);
extern void gp5_irq_global(int on);

/* registers */
enum { CTRL = 0x00, IRQ_ON = 0x0C, IRQ_NOW = 0x10, IRQ_CLEAR = 0x18, CLOCK = 0x1C, RADIO = 0x28, RX_FIRST = 0x2C, WAKE = 0x30,
       DIAG = 0x50, WHY = 0x60, TIMES = 0x80, CIPHER_AT = 0x98, PREFETCH = 0xB0, ARBITER = 0x1E0 };
#define CTRL_ON (1u << 8)
#define I_ERROR (1u << 11)
#define I_ENDED (3u << 14)
#define I_SKIPPED (1u << 17)
/* the exchange memory: 0x040..0x08F is the frequency table (ble.c fills it in the classic core's order too) */
#define LINK 0x100u                                            /* 102 bytes */
#define RXN 8u                                                 /* a window uses one, heard or not: 10 ms of a late interrupt */
#define RXD(n) (0x240u + 14u * (n))
#define TXD(n) (0x190u + 10u * (n))
#define RXCTL(n) (0x2C0u + 32u * (n))
#define TXCTL(n) (0x1F0u + 32u * (n))
#define RXDATA(n) (0x2000u + 0x400u * (n))
#define TXDATA(n) (0x1C00u + 32u * (n))
#define CIPHER 0x0F5Eu
#define FROST_BTC_COD 0x240414u                                /* a loudspeaker that plays audio (Assigned Numbers) */
#define HOP_FEWER 0x4000u                                      /* in L_ID: only the map's channels */
enum { L_MODE = 0x00, L_FINE = 0x02, L_OFF0 = 0x04, L_OFF1 = 0x06, L_ID = 0x08, L_ADDR = 0x0A, L_PAR0 = 0x10, L_PAR1 = 0x12,
       L_PAR2_MAX = 0x14, L_POWER_HOP = 0x16, L_OPTIONS = 0x18, L_WINDOW = 0x1A, L_TX = 0x1C, L_MAP = 0x1E, L_TRIES = 0x2A,
       L_AT0 = 0x52, L_AT1 = 0x54, L_AT_FINE = 0x56, L_TXSTATE = 0x5E, L_PRIO = 0x62, L_BYTES = 102 };
enum { M_LINK = 3, M_WAIT = 5, M_ANSWER = 7, M_SHOWN = 9 };     /* 9: waits for a search, and answers it */
#define POWER 19u                                              /* 0 dBm, as BLE */
#define CLK 0x07FFFFFFu
#define AHEAD 1                                                /* slots from now(), which rounds up: a window is placed 312 us or more
                                                                * before it starts; the core reads it 230 us before (PREFETCH) */
#define SCAN_AHEAD 2u
#define SCAN_SLOTS 18u
#define SCAN_REST 480u                                         /* between windows beside a BLE connection: they are longer than what is
                                                                  free between two of its events. Callers allow 1.28 s */
#define FIRST_SLOTS 32u                                        /* the caller's first POLL comes within these (Core spec) */
#define STUCK 64u                                              /* a window that hasn't ended this much after its time */
#define LOST 3200u                                             /* 2 s without a packet: over */
#define SPAN 60u                                               /* us, a window */
#define OPENS 9u                                               /* us before the packet is due */
#define SPAN_SLOTS 40u                                         /* 1 us of doubt more for each: 40 ppm */
#define RESETS 5u

struct frost_btc_count frost_btc_count;
struct frost_btc_data frost_btc_data;
struct frost_btc_try frost_btc_try = { LINK + 0x2Eu, { LINK + L_OPTIONS, 0 }, { 0x101u, 0 }, 0 };   /* measured on the pedal, 2026-12-24 */
static uint8_t cipher_key[16], ciphered, undo_n;
static struct { uint16_t at, was; } undo[10];
uint32_t frost_btc_after[12]; uint8_t frost_btc_afters = 255;
static struct {
    volatile uint8_t state;
    uint8_t addr[6], lt, rx, tx, armed, resets;
    uint8_t pend;                                              /* bit n: TXD(n) holds a message the PC hasn't taken */
    uint8_t peer[6], data, again, head[2][2];
    uint32_t sum; uint8_t hit, steady;                         /* the last window had a packet; windows in every turn */
                /* the caller; the start of each message in TXD(n) */
    uint32_t slot, until;                                      /* the placed window; when it must have ended */
    uint32_t off, fine;                                        /* the caller's clock minus ours; our place in its slot */
    uint32_t seen, began, began_ms;                            /* our slot at the last packet, at the link's start */
    uint32_t used_off;                                         /* the difference the placed window was made with */
    uint32_t saved[6], skips;
    uint32_t scan_at, scan_try; uint8_t scanned;                         /* the last window that waited for a call or a search */
    uint8_t redo, ran;                                         /* beside BLE: the main loop is to reset the core; it was on before */
    uint8_t shown, search;                                     /* a search finds us; this window waits for one */
    uint32_t afh_at; uint8_t afh, map[10];                     /* 1: the caller changes channels at that slot of its clock; the new ones */
} s;
#ifdef FROST_BLE_BESIDE
static uint32_t given[16];                                     /* the slot each entry of ours was written for */
struct frost_btc_quiet frost_btc_quiet;
#endif
static const uint8_t keep[6] = { 0x28, 0x70, 0x74, 0x78, 0x7C, 0x80 };

static uint32_t now(void)
{
    unsigned n = 0;
    SETREG(CLOCK, REG(CLOCK) | 1u << 31);
    while ((REG(CLOCK) & 1u << 31) && ++n < 10000u) { }
    return (((REG(CLOCK) & 0x0FFFFFFFu) + 1u) >> 1) & CLK;
}
static int32_t apart(uint32_t a, uint32_t b) { return (int32_t)((a - b) << 5) >> 5; }     /* a - b, 27 bits */
static void bits(uint32_t reg, uint32_t mask, uint32_t v) { SETREG(reg, (REG(reg) & ~mask) | v); }

/* A packet that came at our slot `at`, `fine` us into it, when the caller's clock said `clk`: its slot grid starts 68 us
 * before (preamble and sync word), and that can be in our slot before. */
void frost_btc_sync(uint32_t clk, uint32_t at, uint32_t fine, uint32_t *off, uint32_t *place)
{
    int32_t f = (int32_t)(fine & 0x3FFu) - 68;
    *off = (clk - at) & CLK;
    if (f < 0) { f += 625; *off = (*off + 1u) & CLK; }
    else if (f >= 625) { f -= 625; *off = (*off - 1u) & CLK; }
    *place = (uint32_t)f;
}
/* The window's length and how much before the packet it opens, in us; both can be tried live over USB. Measured on the pedal,
 * 2026-12-25: opened 5 to 13 us before, every packet is heard; 0 to 3 loses some; from 14 on it hears less and less, from 16
 * nothing. How long it stays open is no matter. */
static uint8_t span = SPAN, opens = OPENS;
uint8_t frost_btc_bitpool = 53;
/* 2 Mb/s packets: the word of the link's structure and its bits to set while the caller uses them. Found on the pedal,
 * 2026-12-25: bit 11 of L_ID (without it every such packet is broken). Another can be tried over USB; 0: none. */
static uint16_t edr_at = L_ID, edr_set = 0x800u;
#ifdef FROST_BTC_HOST
static uint32_t modem_host[64];
#define MODEM(i) modem_host[i]
#else
#define MODEM(i) (*(volatile uint32_t *)((i) < 32u ? 0x4000B800u + 4u * (i) : 0x4000C000u + 4u * ((i) - 32u)))   /* OpenGP5's ble.c names both */
#endif
static uint32_t modem_was; static uint8_t modem_i = 255;       /* a trial: one register changed at a time, the one before goes back */
static uint8_t edr_now;
static void edr_bits(int on)                                   /* interrupts off */
{
    if (edr_at) SETMEM(LINK + edr_at, on ? MEM(LINK + edr_at) | edr_set : MEM(LINK + edr_at) & ~edr_set);
}
void frost_btc_packets(int edr)
{
    unsigned g = gp5_irq_global_state();
    gp5_irq_global(0);
    edr_now = edr != 0; edr_bits(edr_now);
    if (g) gp5_irq_global(1);
}
int frost_btc_tune(unsigned what, uint32_t v, uint32_t *was)
{
    if (what == 0u) { *was = span; if (v) { if (v < 20u || v > 250u) return 0; span = (uint8_t)v; } return 1; }
    if (what == 1u) { *was = opens; if (v) { if (v > 100u) return 0; opens = (uint8_t)v; } return 1; }
    if (what == 3u) { *was = frost_btc_bitpool; if (v) { if (v < 20u || v > 53u) return 0; frost_btc_bitpool = (uint8_t)v; } return 1; }   /* from the next start */
    if (what == 11u) { *was = frost_btc_rate; if (v) { if (v < 0x100u || v > 0x17Fu) return 0; frost_btc_prefer((uint8_t)v); } return 1; }   /* + 0x100; declared from the next start if it was 0 */
    if (what == 7u) { *was = frost_btc_edr; if (v) { if (v < 0x100u || v > 0x101u) return 0; frost_btc_edr = (uint8_t)v; } return 1; }   /* + 0x100; from the next start */
    if (what == 9u) {                                          /* which register, + 0x100; gives its value. The one tried before goes back */
        if (v < 0x100u || v >= 0x140u) return 0;
        if (modem_i < 64u) MODEM(modem_i) = modem_was;
        modem_i = (uint8_t)(v & 63u); *was = modem_was = MODEM(modem_i); return 1;
    }
    if (what == 10u) { if (modem_i > 63u) return 0; *was = MODEM(modem_i); MODEM(modem_i) = v; return 1; }
    if (what == 8u) {                                          /* place in the link's structure << 16 | bits; place 0xFF: none */
        unsigned g = gp5_irq_global_state(), at = v >> 16;
        *was = (uint32_t)edr_at << 16 | edr_set;
        if (!v) return 1;
        if (at != 0xFFu && (!at || at & 1u || at + 2u > L_BYTES)) return 0;
        gp5_irq_global(0);
        if (edr_now) edr_bits(0);
        edr_at = at == 0xFFu ? 0 : (uint16_t)at; edr_set = (uint16_t)v;
        if (edr_now) edr_bits(1);
        if (g) gp5_irq_global(1);
        return 1;
    }
#ifdef FROST_BLE_BESIDE
    if (what == 6u) { *was = frost_bt_share_interval; if (v) { if (v < 0x100u || v > 0x1C8u) return 0; frost_bt_share_interval = (uint8_t)v; } return 1; }   /* ms + 0x100 */
    if (what == 5u) { *was = frost_bt_share_reach; if (v) { if (v < 0x100u || v > 0x106u) return 0; frost_bt_share_reach = (uint8_t)v; } return 1; }   /* + 0x100 */
    if (what == 12u) {                                         /* a trial, main loop: 0x101 resets BLE's core only, 0x102 both */
        if (v == 0x101u && frost_bt_share_ble) { frost_bt_share_ble(0); frost_bt_share_ble(1); return 1; }
        if (v == 0x102u && s.state != FROST_BTC_OFF) { s.redo = 1; return 1; }
        return 0;
    }
    if (what == 4u) {                                          /* BLE's events left out while music plays: idle, with traffic << 8, + 0x10000 */
        *was = frost_bt_share_rest[0] | (uint32_t)frost_bt_share_rest[1] << 8;
        if (v) { if ((v & 255u) > 20u || (v >> 8 & 255u) > 20u || v >> 16 != 1u) return 0; frost_bt_share_rest[0] = (uint8_t)v; frost_bt_share_rest[1] = (uint8_t)(v >> 8); }
        return 1;
    }
#endif
    if (what == 2u) { *was = REG(TIMES); if (v) SETREG(TIMES, v); return 1; }
    return 0;
}
/* The window `gone` slots after the last packet. The two clocks may have moved apart by then: since opening too early is as bad
 * as too late, the later windows try places around the expected one, in no order, further away the longer the silence. Returns
 * the length's field. */
unsigned frost_btc_widen(uint32_t gone, uint32_t *off, uint32_t *place)
{
    uint32_t grow = gone / SPAN_SLOTS, m = (grow + 4u) / 8u;
    int32_t f = (int32_t)*place - opens;
    if (m) f += 8 * ((int32_t)(((gone >> 1) * 2654435761u >> 16) % (2u * m + 1u)) - (int32_t)m);
    while (f < 0) { f += 625; *off = (*off + 1u) & CLK; }
    while (f >= 625) { f -= 625; *off = (*off - 1u) & CLK; }
    *place = (uint32_t)f;
    return span;
}
static uint32_t field(const uint8_t *p, unsigned at, unsigned n)
{
    uint32_t v = 0; unsigned i;
    for (i = 0; i < n; i++) v |= (uint32_t)(p[(at + i) >> 3] >> ((at + i) & 7u) & 1u) << i;
    return v;
}
/* The caller's FHS (Core spec, Vol 2 Part B 6.5.1.4). 0: its parity doesn't belong to its address, or no link address. */
int frost_btc_read_fhs(const uint8_t p[18], uint8_t addr[6], uint8_t *lt, uint32_t *clk)
{
    uint32_t lap = field(p, 34, 24);
    uint64_t parity = (uint64_t)field(p, 0, 32) | (uint64_t)field(p, 32, 2) << 32;
    if (parity != frost_btc_parity34(lap)) return 0;
    addr[0] = (uint8_t)lap; addr[1] = (uint8_t)(lap >> 8); addr[2] = (uint8_t)(lap >> 16);
    addr[3] = p[8]; addr[4] = p[9]; addr[5] = p[10];
    *lt = (uint8_t)field(p, 112, 3);
    *clk = field(p, 115, 26) * 2u & CLK;                       /* it counts two slots at a time */
    return *lt != 0;
}

static void set_address(const uint8_t a[6], unsigned max)
{
    uint64_t par = frost_btc_parity34((uint32_t)a[0] | (uint32_t)a[1] << 8 | (uint32_t)a[2] << 16);
    unsigned i;
    for (i = 0; i < 6u; i += 2u) SETMEM(LINK + L_ADDR + i, a[i] | a[i + 1u] << 8);
    SETMEM(LINK + L_PAR0, par); SETMEM(LINK + L_PAR1, par >> 16);
    SETMEM(LINK + L_PAR2_MAX, (unsigned)(par >> 32 & 3u) | max << 6);
}
static void set_clock(uint32_t off, uint32_t fine)
{
    SETMEM(LINK + L_FINE, fine); SETMEM(LINK + L_OFF0, off); SETMEM(LINK + L_OFF1, off >> 16);
}
/* The window's entry; the state goes last. 0 if its slot is too near: an entry written after its slot can hang the core. */
static int place(uint32_t slot, uint32_t length)
{
    uint32_t e;
    unsigned g = gp5_irq_global_state();
    int ok;
    if (!frost_bt_share_from(&slot, length, now(), s.state == FROST_BTC_SCAN)) return 0;   /* BLE's slots: later */
    e = 4u * (slot & 15u);
    gp5_irq_global(0);
    ok = apart(slot, now()) >= AHEAD;
    if (ok) { SETMEM(e + 2u, LINK); SETMEM(e, 1u); }
    if (g) gp5_irq_global(1);
    if (!ok) { frost_btc_count.late++; return 0; }
    s.slot = slot & CLK; s.until = (slot + length + STUCK) & CLK; s.armed = 1; frost_btc_count.windows++;
    return 1;
}
static void unplace(void) { unsigned i; if (s.armed) for (i = 0; i < 0x40u; i += 4u) if (frost_bt_share_ours(i)) SETMEM(i, 0); s.armed = 0; s.steady = 0; }
/* The caller hops over fewer channels, those without Wi-Fi: from the window at the slot it said. */
static void hop(uint32_t clk)                                  /* the caller's clock at the next window */
{
    unsigned i;
    if (!s.afh || apart(clk, s.afh_at) < 0) return;
    for (i = 0; i < 10u; i += 2u) SETMEM(LINK + L_MAP + i, s.map[i] | s.map[i + 1u] << 8);
    SETMEM(LINK + L_ID, (MEM(LINK + L_ID) & ~HOP_FEWER) | (s.afh == 1u ? HOP_FEWER : 0));
    s.afh = 0; frost_btc_data.hops++;
}
void frost_btc_channels(uint32_t at, int fewer, const uint8_t map[10])
{
    unsigned g = gp5_irq_global_state(), i;
    gp5_irq_global(0);
    for (i = 0; i < 10u; i++) s.map[i] = fewer ? map[i] : 0xFFu;
    s.map[9] &= 0x7Fu; s.afh_at = at & CLK; s.afh = fewer ? 1u : 2u;
    if (g) gp5_irq_global(1);
}
/* In a link: a window in every turn of the caller, all written long before. One at a time, as each ends, is too late for the
 * next turn when the caller's slots start in the second half of ours. The core skips those that fall in a long packet. */
static void keep_windows(void)
{
    uint32_t n, off = s.off, fine = s.fine;
    unsigned g = gp5_irq_global_state(), w, k;
    gp5_irq_global(0);
    n = now();
    w = frost_btc_widen((n + 1u - s.seen) & CLK, &off, &fine);
    if (s.steady && ((off - s.used_off) & CLK) == 1u && fine >= 615u) { off = s.used_off; fine = 0; }     /* not to and fro at the edge */
    if (!s.steady || off != s.used_off) {                      /* other slots of ours */
        for (k = 2; k < 16u; k++) if (frost_bt_share_ours(4u * ((n + k) & 15u))) SETMEM(4u * ((n + k) & 15u), 0);     /* not this slot's nor the next one's: the core may be reading them */
        s.used_off = off; s.steady = 1;
        s.slot = (n + 1u + ((n + 1u + off) & 1u)) & CLK;
    }
    if (MEM(LINK + L_FINE) != fine || MEM(LINK + L_OFF0) != (off & 0xFFFFu)) set_clock(off, fine);
    if (MEM(LINK + L_WINDOW) != w) SETMEM(LINK + L_WINDOW, w);
    for (k = 2; k < 15u; k++) {
        uint32_t at = n + k, e = 4u * (at & 15u);
        unsigned st = MEM(e);
        if ((at + off) & 1u || st == 1u) continue;
        /* The same place 16 slots before: with this interrupt late, the core can be in the middle of it, and writes over it end
         * in an error (0x200, seen on the pedal after minutes of music). 0x11: it is done with it; 0x21: it passed it by. */
        if (k > 8u && st && st != 0x11u && st != 0x21u) continue;
        if (!frost_bt_share_may(at)) continue;                 /* BLE's slots */
        SETMEM(e + 2u, LINK); SETMEM(e, 1u);
#ifdef FROST_BLE_BESIDE
        given[at & 15u] = at & CLK;
#endif
    }
    hop((n + off + ((n + off) & 1u)) & CLK);                   /* our clock reads the next slot from the middle of this one: n's window can still be to come */
    s.until = (n + STUCK) & CLK; s.armed = 1; frost_btc_count.windows++;
    if (g) gp5_irq_global(1);
}

#ifdef FROST_BLE_BESIDE
/* Each window's end places the next ones. With all of the next 14 slots BLE's there is none, and nothing would place one
 * again: so BLE's side asks after planning an event, and the main loop. 7: no window of ours is under way. */
void frost_btc_refill(void)                                    /* the interrupts off, or in one */
{
    uint32_t until = s.until;
    if (s.state != FROST_BTC_LINK || !s.steady || !s.armed || apart(now(), (until - STUCK) & CLK) < 7) return;
    keep_windows(); s.until = until;                           /* a core that ends none is still found out */
}
/* No window of the link has ended for STUCK slots. Beside BLE that can be BLE's doing: it had all the turns, and the core is
 * fine. 1: the core was given a turn, that turn is well past, and the core neither ran it to an end we heard of nor passed
 * it by. The table and BLE's claim are kept for a diagnosis (7E 5B 10). */
static int overdue(void)
{
    uint32_t n = now(), ended = (s.until - STUCK) & CLK;
    unsigned i, k = 0;
    for (i = 0; i < 16u; i++) {
        unsigned st = MEM(4u * i);
        frost_btc_quiet.table[i] = (uint8_t)st; frost_btc_quiet.age[i] = 0;
        if (!frost_bt_share_ours(4u * i) || !st || st == 0x21u) continue;
        frost_btc_quiet.age[i] = (int8_t)(apart(n, given[i]) > 127 ? 127 : apart(n, given[i]) < -127 ? -127 : apart(n, given[i]));
        if (apart(given[i], ended) > 0 && apart(n, given[i]) > 12) k++;
    }
    frost_btc_quiet.times++; frost_btc_quiet.stuck += k != 0; frost_btc_quiet.overdue = (uint8_t)k;
    return k != 0;
}
#endif
/* A window that waits for a search (everybody searches with one same address) and answers with our FHS and then our name. The
 * core sends both by itself. The numbers are those a phone and a PC found the pedal with on 2026-12-23. */
static void put(unsigned at, const uint8_t *p, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i += 2u) SETMEM(at + i, p[i] | (i + 1u < n ? p[i + 1u] : 0u) << 8);
}
static void wait_search(void)
{
    static const uint8_t all[6] = { FROST_BTC_GIAC_LAP & 255u, FROST_BTC_GIAC_LAP >> 8 & 255u, FROST_BTC_GIAC_LAP >> 16, 0, 0, 0 };
    uint8_t fhs[FROST_BTC_FHS_BYTES], eir[18];
    unsigned n;
    frost_btc_fhs(fhs, s.addr, FROST_BTC_COD, 0, 0, 1, 1); n = frost_btc_eir(eir, sizeof eir, "Frost Audio");
    put(TXCTL(0), fhs, FROST_BTC_FHS_BYTES); put(TXDATA(0), eir, n);
    SETMEM(TXD(0) + 2u, 7u << 7 | 2u << 3); SETMEM(TXD(0) + 4u, FROST_BTC_FHS_BYTES << 3 | 2u); SETMEM(TXD(0) + 6u, 0); SETMEM(TXD(0) + 8u, TXCTL(0));
    SETMEM(TXD(1) + 2u, 3u << 3); SETMEM(TXD(1) + 4u, n << 3 | 2u); SETMEM(TXD(1) + 6u, TXDATA(0)); SETMEM(TXD(1) + 8u, 0);
    SETMEM(TXD(0), TXD(1)); SETMEM(TXD(1), TXD(0));
    SETMEM(LINK + L_MODE, M_SHOWN);
    SETMEM(LINK + L_ID, 3u);
    set_address(all, 0);
    SETMEM(LINK + L_POWER_HOP, 0x8000u | POWER);
    SETMEM(LINK + L_OPTIONS, 1u << 3);                         /* our name after the FHS */
    SETMEM(LINK + L_TX, TXD(0));
    SETMEM(LINK + L_WINDOW, 0x8000u | SCAN_SLOTS);
    SETMEM(LINK + L_TRIES, 0x0101u);
    SETMEM(LINK + L_PRIO, 0x2505u);
}
void frost_btc_show(int on) { s.shown = (uint8_t)(on != 0); }  /* from the next window on */
static void scan(void)
{
    unsigned i, was = s.search;
    unplace();
    s.state = FROST_BTC_SCAN;
    if (frost_bt_share_often(now())) {                         /* frost_btc_poll comes back: once a slot until one is placed, then after the rest */
        if (s.scan_try == now() || (s.scanned && apart(now(), s.scan_at) < (int32_t)SCAN_REST)) return;
        s.scan_try = now();
    }
    for (i = 0; i < L_BYTES; i += 2u) SETMEM(LINK + i, 0);
    s.search = (uint8_t)(s.shown && !s.search);                /* by turns with the calls */
    s.state = FROST_BTC_SCAN;
    if (s.search) {
        wait_search();
        for (i = 0; i < 4u && !place(now() + SCAN_AHEAD, SCAN_SLOTS); i++) { }
        if (s.armed) { s.scan_at = now(); s.scanned = 1; }
        else s.search = (uint8_t)was;                          /* its turn again */
        return;
    }
    SETMEM(LINK + L_MODE, M_WAIT);
    SETMEM(LINK + L_ID, 3u);
    set_address(s.addr, FROST_BTC_FHS_BYTES);
    SETMEM(LINK + L_POWER_HOP, 0x8000u | POWER);
    for (i = 0; i < 8u; i += 2u) SETMEM(LINK + L_MAP + i, 0xFFFFu);
    SETMEM(LINK + L_MAP + 8u, 0x7FFFu);                        /* 79 channels */
    SETMEM(LINK + L_WINDOW, 0x8000u | SCAN_SLOTS);
    SETMEM(LINK + L_TRIES, 0x0104u);
    SETMEM(LINK + L_PRIO, 0x2808u);
    s.state = FROST_BTC_SCAN;
    for (i = 0; i < 4u && !place(now() + SCAN_AHEAD, SCAN_SLOTS); i++) { }
    if (s.armed) { s.scan_at = now(); s.scanned = 1; }
    else s.search = (uint8_t)was;
}
/* The next window where the caller talks: an even slot of its clock, at least `after` and not too near. */
static void next(uint32_t after, uint32_t length)
{
    unsigned i;
    for (i = 0; i < 4u; i++) {
        uint32_t at = (now() + (uint32_t)AHEAD) & CLK, off = s.off, fine = s.fine;
        unsigned w;
        if (apart(after, at) >= 0) at = after;
        w = frost_btc_widen((at - s.seen) & CLK, &off, &fine);
        if ((at + off) & 1u) at = (at + 1u) & CLK;
        set_clock(off, fine); SETMEM(LINK + L_WINDOW, w); s.used_off = off;
        if (place(at, length)) return;
    }
}
static void lost(void)
{
    uint32_t ms = gp5_ms() - s.began_ms;
    frost_btc_count.link_ms = ms; if (ms > frost_btc_count.link_ms_most) frost_btc_count.link_ms_most = ms;
    frost_btc_count.lost++;
    frost_btc_link_down(); ciphered = 0; undo_n = 0;
    scan();
}

/* When our acknowledgment is lost a packet comes again, with the same sequence bit; the core doesn't sort that out. `sum`: of
 * the packet's type, length and bytes. */
static int came_twice(unsigned h, uint32_t sum)
{
    unsigned seq = 0x80u | (h >> 9 & 1u);
    if (s.again == seq && s.sum == sum) return 1;
    s.again = (uint8_t)seq; s.sum = sum;
    return 0;
}
static uint32_t fetch(unsigned at, unsigned n, unsigned head, uint8_t *p)      /* from the exchange memory; its sum */
{
    uint32_t sum = 2166136261u ^ head;
    unsigned i;
    for (i = 0; i < n; i += 2u) {
        unsigned v = MEM(at + i);
        p[i] = (uint8_t)v; if (i + 1u < n) p[i + 1u] = (uint8_t)(v >> 8); else v &= 255u;
        sum = (sum ^ v) * 16777619u; }
    return sum;
}
/* The last pieces of L2CAP as they came, 7E 5B 0E 8: bits 0 to 9 the length (0: broken), 10 a start, 11 its number (SEQN),
 * 12 came twice (1023 long: a message of the link), 13 to 15 the slots since the one before, in eights, 7 at most. Which of a music packet's pieces is missing. */
static struct { uint16_t p[32]; uint32_t n, at; } trail;
static void note_piece(unsigned n, unsigned h, unsigned head, unsigned twice)
{
    uint32_t gap = (s.seen - trail.at) & CLK;
    if (n || head) trail.at = s.seen;
    trail.p[trail.n++ & 31u] = (uint16_t)(n | ((head & 3u) == 2u ? 1u << 10 : 0u) | (h >> 9 & 1u) << 11 | twice << 12 | (gap > 63u ? 7u : gap / 8u) << 13);
}
static void heard(unsigned h, unsigned head)                   /* an LMP message; h: the packet's header, head: its payload's */
{
    uint8_t p[18], op;
    unsigned k;
    uint32_t sum = fetch(RXCTL(s.rx), 18u, head, p);
    if (came_twice(h, sum)) { frost_btc_count.repeats++; return; }
    note_piece(1023u, h, 1u, 0);
    k = frost_btc_count.lmp++ & 15u; op = p[0] >> 1; if (op == 127u) op = 0x80u | p[1];
    frost_btc_count.last_lmp = op;
    frost_btc_count.ops[k / 4u] = (frost_btc_count.ops[k / 4u] & ~(255u << (k % 4u * 8u))) | (uint32_t)op << (k % 4u * 8u);
    frost_btc_link_heard(p, 17u);
}
static void heard_data(unsigned h, unsigned head)                    /* a piece of L2CAP */
{
    static uint8_t p[1022];
    unsigned n = head >> 3 & 1023u;
    if (!n) return;
    if (n > 1021u) { frost_btc_count.bad++; return; }
    if (came_twice(h, fetch(RXDATA(s.rx), n, head, p))) { frost_btc_data.twice++; note_piece(n, h, head, 1); return; }
    frost_btc_data.got++; note_piece(n, h, head, 0);
    if (!frost_btc_link_data((head & 3u) == 2u, p, n)) frost_btc_data.full++;
}
/* How the link hears each of the 79 channels: packets good and bad, and the power of the last good and bad ones in dBm (the word
 * at +8 of a descriptor: the channel, and the power as a signed byte). A diagnosis: 7E 5B 0E 10 to 15. */
static struct { uint16_t n[79][2]; int8_t power[79][2]; } heard_on;
/* The same for the caller, which can leave channels out (AFH): two channels are one place, as LMP tells it. A place is bad when
 * a third of its last 16 packets or more came broken. The caller then talks there no more, so after a rest it is
 * unknown again and gets another try: after 1 minute, and each time it is bad again after twice as long, up to 16. All of
 * them back every minute cost music. Never more than half of the places: the caller needs 20 channels. */
#define PLACES 40u
#define PLACE_ENOUGH 16u
#define PLACE_REST_MS 60000u
static struct { uint8_t n[PLACES][2], is[PLACES]; uint32_t since[PLACES]; uint8_t times[PLACES]; } chan;
uint8_t frost_btc_classified[2];                               /* how often the caller was given an answer; bad places in the last */
void frost_btc_classify(uint8_t map[10], uint32_t ms)          /* main loop */
{
    unsigned i, bad = 0, g = gp5_irq_global_state();
    for (i = 0; i < PLACES; i++) bad += chan.is[i] == 3u;
    for (i = 0; i < 10u; i++) map[i] = 0;
    for (i = 0; i < PLACES; i++) {
        unsigned good, broken, was = chan.is[i];
        gp5_irq_global(0);
        good = chan.n[i][0]; broken = chan.n[i][1];
        if (good + broken >= PLACE_ENOUGH) {
            chan.n[i][0] = chan.n[i][1] = 0;
            if (g) gp5_irq_global(1);
            if (3u * broken < good + broken) { chan.is[i] = 1u; if (chan.times[i]) chan.times[i]--; }
            else if (was == 3u || bad < PLACES / 2u) {
                chan.is[i] = 3u; chan.since[i] = ms;
                if (was != 3u && chan.times[i] < 5u) chan.times[i]++;
            }
        } else {
            if (g) gp5_irq_global(1);
            if (was == 3u && ms - chan.since[i] >= PLACE_REST_MS << (chan.times[i] - 1u)) chan.is[i] = 0;
        }
        bad += (chan.is[i] == 3u) - (was == 3u);
        map[i / 4u] |= (uint8_t)(chan.is[i] << (i % 4u * 2u));
    }
    frost_btc_classified[0]++; frost_btc_classified[1] = (uint8_t)bad;
}
static void count_channel(unsigned w, int bad)
{
    unsigned c = w >> 8;
    if (c < 79u) { heard_on.n[c][bad]++; heard_on.power[c][bad] = (int8_t)(w & 255u); if (chan.n[c / 2u][bad] < 255u) chan.n[c / 2u][bad]++; }
}
/* The packets received; each descriptor goes back at once. Returns a bit for each type; an FHS is copied to `fhs`. */
static uint32_t received(uint8_t *fhs)                         /* in a link: of the last window, its place already used */
{
    uint32_t types = 0;
    unsigned n, i;
    for (n = 0; n < RXN && (MEM(RXD(s.rx)) & 0x8000u); n++) {
        unsigned d = RXD(s.rx), st = MEM(d + 2u), h = MEM(d + 4u), type = h >> 3 & 15u;
        frost_btc_count.last_status = st | h << 16;
        if (frost_btc_afters < 12u && type && s.hit && type != 1u) frost_btc_after[frost_btc_afters++] = st | h << 16;
        if (s.state == FROST_BTC_LINK && s.hit) count_channel(MEM(d + 8u), (st & 0x47u) != 0u);
        if (st & 0x47u) { if (s.state == FROST_BTC_LINK ? s.hit : MEM(LINK + L_AT_FINE) & 0x8000u) { frost_btc_count.bad++; if (s.state == FROST_BTC_LINK) note_piece(0, h, 0, st >> 6 & 1u); } }   /* else a window nobody talked in */
        else {
            types |= 1u << type;
            if (type == 2u && fhs) for (i = 0; i < 18u; i += 2u) {
                unsigned v = MEM(RXCTL(s.rx) + i); fhs[i] = (uint8_t)v; fhs[i + 1u] = (uint8_t)(v >> 8); }
            if (type == 0u) frost_btc_count.null++;
            else if (type == 1u) frost_btc_count.poll++;
            else if (type == 3u && (MEM(d + 6u) & 3u) == 3u) heard(h, MEM(d + 6u));
            else if (s.state == FROST_BTC_LINK && (0xCC18u >> type & 1u) && (MEM(d + 6u) & 3u)) heard_data(h, MEM(d + 6u));   /* DM1 to DH5 */
            else if (type != 2u) frost_btc_count.other++;
        }
        if (type == 2u || type == 3u) for (i = 0; i < 18u; i += 2u) SETMEM(RXCTL(s.rx) + i, 0);   /* no rest of it behind a shorter one */
        s.rx = (uint8_t)((s.rx + 1u) % RXN);
        SETMEM(d, RXD(s.rx));                                  /* back to the core */
    }
    return types;
}
/* The caller's packet opened the window: its clock, from where in our slot it came. */
static uint32_t unheard;                                        /* windows without a packet since the last one */
static int in_step(void)
{
    unsigned f = MEM(LINK + L_AT_FINE);
    uint32_t at = ((uint32_t)MEM(LINK + L_AT0) | (uint32_t)MEM(LINK + L_AT1) << 16) & CLK;
    if (!(f & 0x8000u)) { frost_btc_count.missed++; unheard++; return 0; }
    /* The first window has 16 tries, two slots apart: count from the one that heard it. */
    frost_btc_sync((s.slot + s.used_off + ((at - s.slot) & CLK & ~1u)) & CLK, at, f, &s.off, &s.fine);
    if (apart(at, s.seen) > (int32_t)frost_btc_count.gap_most && s.state == FROST_BTC_LINK) frost_btc_count.gap_most = (uint32_t)apart(at, s.seen);
    if (s.state == FROST_BTC_LINK && apart(at, s.seen) >= 64) {
        uint32_t n = (uint32_t)apart(at, s.seen);
        frost_btc_count.quiet[n >= 512u ? 3 : n >= 256u ? 2 : n >= 128u ? 1 : 0]++;
        frost_btc_count.quiet_slots += n; frost_btc_count.quiet_heard += unheard;
    }
    unheard = 0;
    s.seen = at; frost_btc_count.synced++;
    return 1;
}
static void called(const uint8_t *fhs)                         /* to the caller's channel */
{
    uint8_t a[6];
    uint32_t clk, at = ((uint32_t)MEM(LINK + L_AT0) | (uint32_t)MEM(LINK + L_AT1) << 16) & CLK;
    if (!frost_btc_read_fhs(fhs, a, &s.lt, &clk)) { frost_btc_count.fhs_bad++; scan(); return; }
    frost_btc_count.fhs++;
    frost_btc_sync(clk, at, MEM(LINK + L_AT_FINE), &s.off, &s.fine);
    frost_btc_count.offset = s.off; frost_btc_count.fine_lt = s.fine | (uint32_t)s.lt << 16;
    s.seen = s.began = at;
    SETMEM(LINK + L_MODE, M_LINK);
    SETMEM(LINK + L_ID, 3u | (unsigned)s.lt << 8);
    memcpy(s.peer, a, 6);
    set_address(a, 0);                                         /* its first packet carries no data */
    SETMEM(LINK + L_TX, 0);
    SETMEM(LINK + L_TRIES, 0x0100u | FIRST_SLOTS / 2u);
    SETMEM(LINK + L_TXSTATE, 3u << 12);
    SETMEM(LINK + L_AT_FINE, 0);
    s.state = FROST_BTC_FIRST; frost_btc_count.first++;
    next(at, FIRST_SLOTS);
}
static void linked(void)
{
    unsigned i;
    for (i = 0; i < 2u; i++) {
        SETMEM(TXD(i), 0x8000u | TXD(i ^ 1u)); SETMEM(TXD(i) + 2u, s.lt); SETMEM(TXD(i) + 4u, 0);
        SETMEM(TXD(i) + 6u, 0); SETMEM(TXD(i) + 8u, TXCTL(i)); }
    SETMEM(LINK + L_PAR2_MAX, (MEM(LINK + L_PAR2_MAX) & 3u) | 1021u << 6);
    SETMEM(LINK + L_OPTIONS, 1u << 6);                         /* NULL packets stay in the core */
    edr_now = 0;
    SETMEM(LINK + L_TX, TXD(0)); s.tx = 0; s.pend = 0; s.data = 0; s.again = 0; s.afh = 0; ciphered = 0; undo_n = 0;
    frost_btc_link_up(s.peer, (s.seen + s.off) & CLK, s.seen);
    SETMEM(LINK + L_TRIES, 0x0101u);
    s.state = FROST_BTC_LINK; s.began_ms = gp5_ms(); frost_btc_count.links++;
}

static void ended(void)
{
    uint8_t fhs[18];
    uint32_t types;
    unsigned mode = MEM(LINK + L_MODE) & 31u;
    if (!s.armed) return;
    if (s.state == FROST_BTC_SCAN && s.search) {               /* the core marks what it sent */
        if ((MEM(TXD(0)) | MEM(TXD(1))) & 0x8000u) frost_btc_count.searched++;
        unplace(); received(0); scan(); return; }
    if (s.state == FROST_BTC_SCAN && mode == M_ANSWER && !(MEM(RXD(s.rx)) & 0x8000u)) {
        /* It answered, and the window ended without the FHS. On the pedal the FHS never came later (0 of 17): listen again. */
        frost_btc_count.half++; frost_btc_count.calls++; frost_btc_count.unfinished++; scan(); return; }
    if (s.state == FROST_BTC_LINK) {
        s.hit = (uint8_t)in_step();
        if ((uint32_t)apart(now(), s.seen) > LOST) { received(0); lost(); return; }
        SETMEM(LINK + L_AT_FINE, 0);
        keep_windows();
        received(0);
        return;
    }
    unplace();
    types = received(fhs);
    if (s.state == FROST_BTC_SCAN) {
        if (mode == M_ANSWER || types & 4u) frost_btc_count.calls++;
        if (types & 4u) called(fhs); else scan();
        return;
    }
    if (s.state == FROST_BTC_FIRST) {
        in_step();
        if (types & 2u) linked();                              /* the POLL: the caller hears us */
        else if (apart(now(), s.began) > (int32_t)(FIRST_SLOTS + 8u)) { frost_btc_count.first_none++; scan(); return; }
        SETMEM(LINK + L_AT_FINE, 0);
        if (s.state == FROST_BTC_LINK) keep_windows(); else next((s.slot + 2u) & CLK, FIRST_SLOTS);
        return;
    }
}

static void prepare(void)
{
    unsigned i;
    for (i = 0; i < 0x40u; i += 2u) if (frost_bt_share_ours(i)) SETMEM(i, 0);
    for (i = LINK; i < RXCTL(RXN); i += 2u) SETMEM(i, 0);
#ifndef FROST_BLE_BESIDE
    bits(CTRL, CTRL_ON, 0);
#endif
    SETREG(DIAG, 0);
    bits(RADIO, 0x3Fu << 24, 0x1Au << 24);
    SETREG(PREFETCH, 0x81D600E6u);
    SETREG(CIPHER_AT, CIPHER);
    SETREG(ARBITER, 0x8028u);
    bits(WAKE, 1u << 31, 0);
    for (i = 0; i < RXN; i++) { SETMEM(RXD(i), RXD((i + 1u) % RXN)); SETMEM(RXD(i) + 10u, RXDATA(i)); SETMEM(RXD(i) + 12u, RXCTL(i)); }
    s.rx = 0; s.armed = 0;
    SETREG(RX_FIRST, RXD(0));
    SETREG(IRQ_CLEAR, BTC_MINE);
    SETREG(IRQ_ON, (REG(IRQ_ON) & ~BTC_MINE) | I_ERROR | I_ENDED | I_SKIPPED);
    bits(CTRL, CTRL_ON, CTRL_ON);
    frost_bt_share_after_reset();
}
/* Beside BLE the core stays on without a window: switched off in the middle of one it would need a reset. */
static void off(void)
{
    bits(IRQ_ON, BTC_MINE, 0); unplace();
#ifndef FROST_BLE_BESIDE
    bits(CTRL, CTRL_ON, 0);
#endif
    SETREG(IRQ_CLEAR, BTC_MINE);
}
static void reset_core(void)
{
    unsigned i, n;
    for (i = 31; i >= 30u; i--) { bits(CTRL, 1u << i, 1u << i); for (n = 0; n < 20000u && (REG(CTRL) & 1u << i); n++) { } }
    for (i = 0; i < 6u; i++) SETREG(keep[i], s.saved[i]);
}
#ifdef FROST_BLE_BESIDE
/* A reset takes BLE's connection with it, and one in the middle of a BLE event left BLE deaf for good (seen on the pedal,
 * 2026-12-25). So BLE goes off before and starts afresh after: main loop only. */
static void reset_both(void)
{
    s.redo = 0;
    if (frost_bt_share_ble) frost_bt_share_ble(0);
    off(); bits(CTRL, CTRL_ON, 0); reset_core(); prepare();
    if (frost_bt_share_ble) frost_bt_share_ble(1);
    scan();
}
#endif
static void recover(uint32_t why)                              /* after an error, or a window that never ended */
{
    frost_btc_count.why = why; frost_btc_count.where = s.state | (uint32_t)s.slot << 4; frost_btc_count.resets++;
    if (s.state == FROST_BTC_LINK) { frost_btc_count.link_ms = gp5_ms() - s.began_ms; frost_btc_link_down(); }
    if (s.state == FROST_BTC_SCAN && s.search) s.shown = 0;    /* an error answering a search: calls go on without it */
    off();
    if (++s.resets > RESETS) { s.state = FROST_BTC_GAVE_UP; return; }
#ifdef FROST_BLE_BESIDE
    s.state = FROST_BTC_SCAN; s.redo = 1; return;              /* frost_btc_poll does it */
#endif
    reset_core();
    prepare();
    scan();
}

int frost_btc_start(const uint8_t addr[6])
{
    unsigned i;
    memset(&chan, 0, sizeof chan); frost_btc_classified[0] = frost_btc_classified[1] = 0;
    memset(&frost_btc_count, 0, sizeof frost_btc_count); memset(&frost_btc_data, 0, sizeof frost_btc_data);
    for (i = 0; i < 6u; i++) { s.addr[i] = addr[i]; s.saved[i] = REG(keep[i]); }
    s.resets = 0; ciphered = 0; undo_n = 0;
    frost_btc_link_start(addr);
#ifdef FROST_BLE_BESIDE
    s.redo = 0;
    if (s.ran) { reset_both(); return 0; }                     /* on before: what its receiver points at is not known */
    s.ran = 1; off(); prepare(); scan();                       /* the first time nothing is under way: BLE keeps its connection */
    return 0;
#endif
    off();
    reset_core();                                              /* switched off in the middle of a window, it skips every later one */
    prepare();
    scan();
    return 0;
}
void frost_btc_stop(void)
{
    unsigned g = gp5_irq_global_state();
    gp5_irq_global(0); if (s.state == FROST_BTC_LINK) frost_btc_link_down();
    off(); s.state = FROST_BTC_OFF; if (g) gp5_irq_global(1);
}
int frost_btc_on(void) { return s.state != FROST_BTC_OFF; }

void frost_btc_irq(void)
{
    uint32_t st = 0, v;
    unsigned n = 0;
    while ((v = REG(IRQ_NOW) & BTC_MINE) != 0u && ++n < 8u) { SETREG(IRQ_CLEAR, v); st |= v; }
    if (s.state == FROST_BTC_OFF || s.state == FROST_BTC_GAVE_UP) return;
    frost_btc_count.irqs++; frost_btc_stir(REG(CLOCK) ^ (uint32_t)MEM(LINK + L_AT_FINE) << 20);
    if (st & I_ERROR) { frost_btc_count.errors++; recover(REG(WHY)); return; }
    if (st & I_ENDED) ended();
    else if (st & I_SKIPPED) { frost_btc_count.skipped++; if (s.state != FROST_BTC_LINK) ended(); }     /* in a link: a long packet went over it */
}
static void taken(void)                                        /* the core marks a message empty again once it was acknowledged */
{
    unsigned i;
    for (i = 0; i < 2u; i++) if ((s.pend & 1u << i) && (MEM(TXD(i)) & 0x8000u)) {
        s.pend &= (uint8_t)~(1u << i);
        if (s.data & 1u << i) { s.data &= (uint8_t)~(1u << i); frost_btc_data.sent++; }
        else { frost_btc_count.sent++; frost_btc_link_sent(s.head[i]); } }
}
static void change(unsigned at, unsigned v) { undo[undo_n].at = (uint16_t)at; undo[undo_n++].was = MEM(at); SETMEM(at, v); }
/* The trial now set, on this link; first back to how it was before the last one. */
static void try_now(void)
{
    const struct frost_btc_try *t = &frost_btc_try;
    const uint8_t *key = cipher_key;
    unsigned g = gp5_irq_global_state(), i;
    gp5_irq_global(0);
    while (undo_n) { undo_n--; SETMEM(undo[undo_n].at, undo[undo_n].was); }
    for (i = CIPHER; i < 0x1000u; i += 2u) SETMEM(i, 0);
    if (s.state == FROST_BTC_LINK) {
        if (t->key_at) for (i = 0; i < 16u; i += 2u)
        {   /* bit 0: the last word first; bit 1: the high byte first */
            unsigned k = t->reversed & 1u ? 14u - i : i;
            change(t->key_at + i, t->reversed & 2u ? key[k + 1u] | key[k] << 8 : key[k] | key[k + 1u] << 8);
        }
        for (i = 0; i < 2u; i++) if (t->at[i]) change(t->at[i], MEM(t->at[i]) | t->set[i]);
        frost_btc_afters = 0; memset(frost_btc_after, 0, sizeof frost_btc_after);
    }
    if (g) gp5_irq_global(1);
}
int frost_btc_try_set(const uint8_t *p)
{
    struct frost_btc_try t;
    unsigned i;
    t.key_at = (uint16_t)(p[0] | p[1] << 8); t.reversed = p[2];
    for (i = 0; i < 2u; i++) { t.at[i] = (uint16_t)(p[3u + 4u * i] | p[4u + 4u * i] << 8); t.set[i] = (uint16_t)(p[5u + 4u * i] | p[6u + 4u * i] << 8); }
    /* only this link's own structure and the cipher's work area */
#define OURS(a, n) (!(a) || (!((a) & 1u) && (((a) >= LINK && (a) + (n) <= LINK + L_BYTES) || ((a) >= CIPHER && (a) + (n) <= 0x1000u))))
    if (!OURS(t.key_at, 16u) || !OURS(t.at[0], 2u) || !OURS(t.at[1], 2u) || t.reversed > 3u) return 0;
#undef OURS
    frost_btc_try = t;
    if (ciphered) try_now();
    return 1;
}
void frost_btc_cipher(const uint8_t *key)
{
    unsigned g = gp5_irq_global_state();
    if (!key) { ciphered = 0; memset(cipher_key, 0, sizeof cipher_key); return; }     /* the next link starts with a clean structure */
    memcpy(cipher_key, key, 16);
    gp5_irq_global(0);
    ciphered = s.state == FROST_BTC_LINK;
    if (g) gp5_irq_global(1);
    undo_n = 0;
    if (ciphered) try_now();
}
int frost_btc_send(const uint8_t *p, unsigned n)
{
    unsigned g = gp5_irq_global_state(), i, d = TXD(s.tx);
    int ok;
    if (!n || n > 17u) return 0;
    gp5_irq_global(0);
    taken();
    ok = s.state == FROST_BTC_LINK && !(s.pend & 1u << s.tx);
    if (ok) {
        for (i = 0; i < n; i += 2u) SETMEM(TXCTL(s.tx) + i, p[i] | (i + 1u < n ? p[i + 1u] : 0u) << 8);
        s.head[s.tx][0] = p[0]; s.head[s.tx][1] = n > 1u ? p[1] : 0;
        SETMEM(d + 2u, s.lt | 3u << 3);                        /* DM1 */
        SETMEM(d + 4u, 3u | 1u << 2 | n << 3);                 /* LMP */
        SETMEM(d + 8u, TXCTL(s.tx));
        SETMEM(d, TXD(s.tx ^ 1u));                             /* last: full */
        s.pend |= (uint8_t)(1u << s.tx); s.tx ^= 1u; frost_btc_count.put++;
    }
    if (g) gp5_irq_global(1);
    return ok;
}
/* One DM1 of L2CAP. Only with nothing else waiting: a place stays free for the link manager. */
int frost_btc_send_data(int start, const uint8_t *p, unsigned n)
{
    unsigned g = gp5_irq_global_state(), i, d;
    int ok;
    if (!n || n > 17u) return 0;
    gp5_irq_global(0);
    taken(); d = TXD(s.tx);
    ok = s.state == FROST_BTC_LINK && !s.pend;
    if (ok) {
        for (i = 0; i < n; i += 2u) SETMEM(TXDATA(s.tx) + i, p[i] | (i + 1u < n ? p[i + 1u] : 0u) << 8);
        SETMEM(d + 2u, s.lt | 3u << 3);                        /* DM1 */
        SETMEM(d + 4u, (start ? 2u : 1u) | 1u << 2 | n << 3);
        SETMEM(d + 6u, TXDATA(s.tx));
        SETMEM(d, TXD(s.tx ^ 1u));                             /* last: full */
        s.pend |= (uint8_t)(1u << s.tx); s.data |= (uint8_t)(1u << s.tx); s.tx ^= 1u; frost_btc_data.put++;
    }
    if (g) gp5_irq_global(1);
    return ok;
}
void frost_btc_drop(void)                                      /* main loop */
{
    unsigned g = gp5_irq_global_state();
    gp5_irq_global(0);
    if (s.state == FROST_BTC_LINK) { frost_btc_count.dropped++; lost(); }
    if (g) gp5_irq_global(1);
}
/* Main loop: the answers, and what no interrupt will say. */
void frost_btc_poll(void)
{
    unsigned g;
    if (s.state == FROST_BTC_OFF || s.state == FROST_BTC_GAVE_UP) return;
#ifdef FROST_BLE_BESIDE
    if (s.redo) { reset_both(); return; }
#endif
    g = gp5_irq_global_state(); gp5_irq_global(0);
#ifdef FROST_BLE_BESIDE
    /* Line 18 is also BLE's alarm. It calls when it rises: a window that ends while the alarm is being answered finds it up, and
     * it stays up. Nothing then calls again until someone clears it. */
    if (s.state == FROST_BTC_LINK && s.steady && apart(now(), (s.until - STUCK) & CLK) > 2 && (REG(IRQ_NOW) & BTC_MINE & REG(IRQ_ON))) { frost_btc_quiet.missed++; frost_btc_irq(); }
    if (s.redo) { if (g) gp5_irq_global(1); return; }
    frost_btc_refill();
#endif
    if (!s.armed) { if (s.state == FROST_BTC_LINK) lost(); else scan(); }   /* four tries came too late */
    else if (apart(now(), s.until) > 0) {
        if (s.state == FROST_BTC_SCAN && (MEM(LINK + L_MODE) & 31u) == M_ANSWER) { frost_btc_count.calls++; frost_btc_count.unfinished++; scan(); }
#ifdef FROST_BLE_BESIDE
        else if (s.state == FROST_BTC_LINK && s.steady && !overdue()) {
            if (apart(now(), s.seen) > (int32_t)LOST) lost(); else keep_windows();
        }
#endif
        else recover(0xFFFFFFFFu);
    }
    taken();
    if (g) gp5_irq_global(1);
    frost_btc_link_poll();
}
/* 7E 5B 0E page, the state, then 64 bytes. Pages 0 to 2: 16 words of the counters each, low byte first. Page 3: the start
 * of the link structure; 4: its end and the send descriptors, as the core left them. Page 5: the link manager's events;
 * 9: what L2CAP and the audio got; 8: the first kinds of packet after the cipher; 6: how many, the cipher asked for, pairing allowed, keys held (never a key). */
unsigned frost_btc_report(uint8_t *p, unsigned max, unsigned page)
{
    uint32_t v[48];
    unsigned i;
    if (max < 72u || page > 15u) return 0;
    memset(v, 0, sizeof v); memcpy(v, &frost_btc_count, sizeof frost_btc_count);
    memset(p, 0, 72);
    p[0] = 0x7E; p[1] = 0x5B; p[2] = 0x0E; p[3] = (uint8_t)page; p[4] = s.state;
    if (s.state == FROST_BTC_LINK && !page) { uint32_t ms = gp5_ms() - s.began_ms; p[5] = (uint8_t)(ms / 250u > 255u ? 255u : ms / 250u); }
    if (page == 5u) { for (i = 0; i < 64u; i++) p[8u + i] = (uint8_t)(frost_btc_events.log[i / 2u] >> (i & 1u) * 8u); return 72; }
    if (page == 6u) {
        for (i = 0; i < 4u; i++) { p[8u + i] = (uint8_t)(frost_btc_events.n >> 8u * i); p[12u + i] = (uint8_t)(frost_btc_events.cipher >> 8u * i); }
        p[16] = frost_btc_events.pairing; p[17] = frost_btc_events.keys; p[18] = frost_btc_afters;
        for (i = 0; i < 48u; i++) p[20u + i] = (uint8_t)(frost_btc_after[i / 4u] >> (i & 3u) * 8u);
        return 72;
    }
    if (page >= 10u && page < 15u) {                           /* good and bad packets of 16 channels */
        p[6] = frost_btc_classified[0]; p[7] = frost_btc_classified[1];
        for (i = 0; i < 64u; i++) { unsigned c = (page - 10u) * 16u + i / 4u; p[8u + i] = c < 79u ? (uint8_t)(heard_on.n[c][i >> 1 & 1u] >> (i & 1u) * 8u) : 0; }
        return 72;
    }
    if (page == 15u) { for (i = 0; i < 64u; i++) p[8u + i] = (uint8_t)heard_on.power[i / 2u * 79u / 32u][i & 1u]; return 72; }   /* the power, of 32 channels spread over all */
    if (page == 9u) { memcpy(v, &frost_btc_data, sizeof frost_btc_data); for (i = 0; i < 64u; i++) p[8u + i] = (uint8_t)(v[i / 4u] >> (i & 3u) * 8u); return 72; }
    if (page == 8u) {                                          /* the oldest first */
        unsigned g = gp5_irq_global_state();
        gp5_irq_global(0);
        p[6] = (uint8_t)trail.n; p[7] = (uint8_t)(trail.n >> 8);
        for (i = 0; i < 64u; i++) p[8u + i] = (uint8_t)(trail.p[(trail.n + i / 2u) & 31u] >> (i & 1u) * 8u);
        if (g) gp5_irq_global(1);
        return 72;
    }
    if (page == 7u) {                                          /* a bit for each word the core uses: the link's, the cipher's area. Not what is in them */
        for (i = 0; i < L_BYTES / 2u; i++) if (MEM(LINK + 2u * i)) p[8u + i / 8u] |= (uint8_t)(1u << (i & 7u));
        for (i = 0; i < (0x1000u - CIPHER) / 2u; i++) if (MEM(CIPHER + 2u * i)) p[16u + i / 8u] |= (uint8_t)(1u << (i & 7u));
        p[40] = ciphered; return 72;
    }
    if (page > 2u) {
        for (i = 0; i < 64u; i += 2u) {
            unsigned at = page == 3u ? LINK + i : i < 40u ? LINK + 64u + i : TXD(0) + i - 40u, w = !ciphered && (i < 60u || page == 3u) ? MEM(at) : 0;   /* never a key */
            p[8u + i] = (uint8_t)w; p[9u + i] = (uint8_t)(w >> 8); }
        return 72;
    }
    for (i = 0; i < 64u; i++) p[8u + i] = (uint8_t)(v[16u * page + i / 4u] >> (i % 4u * 8u));
    return 72;
}
#endif
