/* The window table shared by Frost's own classic link and BLE beside it (frost_bt_share.h says the rule). */
typedef int frost_bt_share_translation_unit;   /* keeps the file a valid C unit when the option is off */
#if defined(FROST_BLE_BESIDE)
#include <stdint.h>
#include "frost_bt_share.h"

#ifdef FROST_BTC_HOST                                          /* tests/frost_bt_share_host.c: the simulated radio's memory */
extern uint16_t btc_host_mem(uint32_t at);
extern void btc_host_mem_set(uint32_t at, uint16_t v);
#define TABLE(a) btc_host_mem(a)
#define SET_TABLE(a, v) btc_host_mem_set(a, (uint16_t)(v))
#else
#define TABLE(a) (*(volatile uint16_t *)(0x80000000u + (a)))
#define SET_TABLE(a, v) (*(volatile uint16_t *)(0x80000000u + (a)) = (uint16_t)(v))
#endif
extern void frost_btc_refill(void);                            /* frost_btc.c: the link's turns again, if it has none left */
extern uint8_t frost_btc_slots;                                /* frost_btc_link.c: the longest packets the link takes */

#define SLOTS 0x07FFFFFFu
#define NEAR 2u                                                /* an entry this near its slot stays as it is */
#define A_TURN 1u                                              /* the classic link's entry, ready */

struct frost_bt_share_count frost_bt_share_count;
void (*frost_bt_share_rearm)(void);
void (*frost_bt_share_ble)(int on);
uint8_t frost_bt_share_rest[2] = { 3, 1 };
uint8_t frost_bt_share_reach;
uint8_t frost_bt_share_interval = 45;
static struct {
    uint32_t from, to; uint8_t on;                             /* BLE's claim: slots from .. to - 1 */
    int8_t held;                                               /* the entry BLE wrote, until its event's end; -1: none */
    uint32_t long_from, long_to; uint8_t long_on;              /* the classic link's last long window */
    uint32_t every;                                            /* slots between BLE's last two events */
    uint32_t withheld, refused;                                /* the last slots counted, not to count one twice */
    uint8_t unheard, far;                                      /* BLE's events in a row that heard nothing; events left with the full reach */
} sh = { 0, 0, 0, -1, 0, 0, 0, SLOTS, SLOTS, SLOTS, 0, 0 };
uint8_t frost_bt_share_event[2] = { FROST_BLE_EVENT_SLOTS, FROST_BLE_EVENT_MUSIC };

static int32_t apart(uint32_t a, uint32_t b) { return (int32_t)((a - b) << 5) >> 5; }
static int meets(uint32_t a, uint32_t an, uint32_t b, uint32_t bn)   /* a .. a + an - 1 and b .. b + bn - 1 have a slot in common */
{
    return apart(a + an, b) > 0 && apart(b + bn, a) > 0;
}
static uint32_t turn(void)                                     /* the caller's packet and our answer (frost_bt_share.h) */
{
    uint32_t full = (frost_btc_slots ? frost_btc_slots : 1u) + 1u;
    if (frost_bt_share_reach == 1u) return sh.far ? full : 2u;  /* by itself */
    return frost_bt_share_reach ? frost_bt_share_reach : full;
}
static uint32_t claimed(void) { return (sh.to - sh.from) & SLOTS; }

/* The classic turns already written into slots from .. from + n - 1 come out of the table. 0 if one is too near for that,
 * or a long window of the link holds those slots. */
static int take_back(uint32_t from, uint32_t n, uint32_t now)
{
    unsigned d;
    int ok = 1;
    if (sh.long_on && apart(sh.long_to, now) > 0 && meets(from, n, sh.long_from, (sh.long_to - sh.long_from) & SLOTS)) return 0;
    for (d = 0; d < 16u; d++) {
        uint32_t k = (now + d) & SLOTS;
        unsigned e = 4u * (k & 15u);
        if ((int)(k & 15u) == sh.held || TABLE(e) != A_TURN || !meets(k, turn(), from, n)) continue;
        if (d < NEAR) ok = 0;
        else { SET_TABLE(e, 0); frost_bt_share_count.withdrawn++; }
    }
    return ok;
}

int frost_bt_share_from(uint32_t *slot, unsigned length, uint32_t now, int wait)
{
    uint32_t at = *slot & SLOTS, n = length + 2u;              /* the window, and an answer after it */
    if (sh.on && apart(sh.to, now) > 0 && meets(at, n, sh.from, claimed()) && (wait || sh.held >= 0)) {
        uint32_t to = sh.to;
        if ((to - at) & 1u) to++;                              /* whole turns: the caller talks in every other slot */
        if (apart(to, now) > 14) return 0;                     /* past what the table holds: once the claim is nearer */
        at = to & SLOTS; frost_bt_share_count.moved++;
    }
    if (sh.held >= 0 && (at & 15u) == (unsigned)sh.held) return 0;   /* BLE clears that entry at its event's end */
    sh.long_from = at; sh.long_to = (at + n) & SLOTS; sh.long_on = 1;
    *slot = at;
    return 1;
}
int frost_bt_share_may(uint32_t slot)
{
    slot &= SLOTS;
    if (sh.held >= 0 && (slot & 15u) == (unsigned)sh.held) return 0;   /* BLE clears that entry at its event's end */
    if (!sh.on || !meets(slot, turn(), sh.from, claimed())) return 1;
    if (slot != sh.withheld) { sh.withheld = slot; frost_bt_share_count.withheld++; }
    return 0;
}
int frost_bt_share_ours(unsigned at) { return sh.held < 0 || (at & ~3u) != 4u * (unsigned)sh.held; }
void frost_bt_share_after_reset(void)
{
    frost_bt_share_count.resets++;
    if (frost_bt_share_rearm) frost_bt_share_rearm();
}

int frost_bt_share_often(uint32_t now) { return sh.every < 100u && apart(now, sh.from) < 200; }

void frost_bt_share_claim(uint32_t slot, unsigned length, uint32_t now)
{
    if (apart(slot, sh.from) >= 6 || apart(slot, sh.from) < 0) sh.every = (slot - sh.from) & SLOTS;   /* the same event planned again tells nothing */
    sh.from = slot & SLOTS; sh.to = (slot + (length ? length : 1u)) & SLOTS; sh.on = 1;
    frost_bt_share_count.claims++;
    (void)take_back(sh.from, claimed(), now);
    frost_btc_refill();
}
int frost_bt_share_arm(uint32_t slot, unsigned length, uint32_t now)
{
    sh.from = slot & SLOTS; sh.to = (slot + (length ? length : 1u)) & SLOTS; sh.on = 1;
    if (!take_back(sh.from, claimed(), now)) {
        if (sh.from != sh.refused) { sh.refused = sh.from; frost_bt_share_count.refused++; }
        return 0;
    }
    sh.held = (int8_t)(slot & 15u); frost_bt_share_count.armed++;
    return 1;
}
unsigned frost_bt_share_skip(int music, int traffic)
{
    static uint8_t left;                                       /* events since the last traffic, counted down */
    if (traffic) left = 40;
    else if (left) left--;
    return music ? frost_bt_share_rest[left != 0] : 0;
}
unsigned frost_bt_share_ask(int linked, int music, unsigned interval, uint32_t ms)
{
    static struct { uint32_t linked, changed, asked; uint8_t on, music, tries, slower; } a;
    unsigned want = frost_bt_share_interval;
    if (!linked) { a.on = 0; return 0; }
    if (!a.on) { a.on = 1; a.linked = a.changed = ms; a.music = music != 0; a.tries = a.slower = 0; }
    if (a.music != (music != 0)) { a.music = music != 0; a.changed = ms; a.tries = 0; }
    if (ms - a.linked < 4000u || ms - a.changed < (music ? 1000u : 3000u) || !want) return 0;    /* the first seconds are the central's; a short pause changes nothing */
    if (music ? interval * 5u / 8u + 15u >= want : !a.slower || interval <= 24u) return 0;
    if (a.tries >= 2u || (a.tries && ms - a.asked < 8000u)) return 0;
    a.tries++; a.asked = ms; if (music) a.slower = 1;
    return music ? want : 15u;
}
void frost_bt_share_release(void) { sh.on = 0; sh.held = -1; }
void frost_bt_share_heard(int heard)
{
    if (heard) { sh.unheard = 0; if (sh.far) sh.far--; frost_bt_share_count.heard++; return; }
    frost_bt_share_count.unheard++;
    if (++sh.unheard >= 3u) { sh.unheard = 0; if (!sh.far) frost_bt_share_count.far++; sh.far = 32; }
}
unsigned frost_bt_share_event_slots(int music) { return frost_bt_share_event[music != 0]; }
#endif
