/* Joins Frost's own classic radio (frost_btc.c) with its link manager and pairing (frost_lmp.c); a --bt-own test image only.
 * Link keys stay in RAM: switching the pedal off forgets them. Nothing here reports a key. */
#if defined(FROST_BT_OWN) || defined(FROST_BTC_HOST)
#include <string.h>
#include "frost_btc.h"
#include "frost_lmp.h"
extern uint32_t gp5_ms(void);
extern unsigned gp5_irq_global_state(void);
extern void gp5_irq_global(int on);
#ifdef FROST_BTC_HOST
static uint32_t cycles(void) { static uint32_t n; return n += 7919u; }
#else
#include <nds32_intrinsic.h>
static uint32_t cycles(void) { return __nds32__mfsr(NDS32_SR_PFMC0); }
#endif
#define KEYS 2u
#define PAIRING_MS 120000u
static frost_lmp lm;
static struct { uint8_t used, addr[6], key[16]; } keys[KEYS];
static uint32_t pool[8], drawn, pair_until;
static uint8_t pool_at, pairing;
struct frost_btc_events frost_btc_events;

/* Randomness: the CPU's cycle count at every radio interrupt and where in the slot each packet came; the two clocks are
 * independent. Enough to try pairing; before a release it needs a measured source. */
void frost_btc_stir(uint32_t v)                                /* the radio's interrupt */
{
    unsigned i = pool_at++ & 7u;
    pool[i] = ((pool[i] << 7 | pool[i] >> 25) ^ v) + cycles();
}
static void random_bytes(void *ctx, uint8_t *out, uint8_t n)
{
    (void)ctx;
    while (n) {
        uint32_t in[11];
        uint8_t h[32], k = n < 32u ? n : 32u;
        unsigned g = gp5_irq_global_state();
        gp5_irq_global(0); memcpy(in, pool, 32); if (g) gp5_irq_global(1);
        in[8] = ++drawn; in[9] = cycles(); in[10] = gp5_ms();
        frost_sha256((const uint8_t *)in, sizeof in, h);
        memcpy(out, h, k); out += k; n = (uint8_t)(n - k);
        frost_btc_stir((uint32_t)h[28] | (uint32_t)h[29] << 8 | (uint32_t)h[30] << 16 | (uint32_t)h[31] << 24);
        frost_ssp_wipe(in, sizeof in); frost_ssp_wipe(h, sizeof h);
    }
}
static int key_find(void *ctx, const uint8_t a[6], uint8_t key[16])
{
    unsigned i;
    (void)ctx;
    for (i = 0; i < KEYS; i++) if (keys[i].used && !memcmp(keys[i].addr, a, 6)) { memcpy(key, keys[i].key, 16); return 1; }
    return 0;
}
static void key_delete(void *ctx, const uint8_t a[6])
{
    unsigned i;
    (void)ctx;
    for (i = 0; i < KEYS; i++) if (keys[i].used && !memcmp(keys[i].addr, a, 6)) frost_ssp_wipe(&keys[i], sizeof keys[i]);
}
static void key_store(void *ctx, const uint8_t a[6], const uint8_t key[16])
{
    static uint8_t oldest;
    unsigned i;
    key_delete(ctx, a);
    for (i = 0; i < KEYS && keys[i].used; i++) { }
    if (i == KEYS) i = oldest++ % KEYS;
    keys[i].used = 1; memcpy(keys[i].addr, a, 6); memcpy(keys[i].key, key, 16);
}
static int send(void *ctx, const uint8_t *p, uint8_t n) { (void)ctx; return frost_btc_send(p, n); }
/* The radio's cipher isn't known yet: only that the PC got this far is kept. */
static void set_encryption(void *ctx, const frost_lmp_crypt *c) { (void)ctx; frost_btc_events.cipher = c->on ? 0x100u | c->key_size : 0; }
static void event(void *ctx, int ev, uint32_t v)
{
    unsigned k = frost_btc_events.n++ & 31u;
    (void)ctx;
    frost_btc_events.log[k] = (uint16_t)(ev | (v > 255u ? 255u : v) << 8);
    if (ev == FROST_LMP_EV_PAIRED) pairing = 0;
    if (ev == FROST_LMP_EV_DROP_LINK) frost_btc_drop();
}

void frost_btc_link_start(const uint8_t addr[6])               /* before the radio starts */
{
    frost_lmp_config c;
    frost_lmp_ops o;
    memset(&c, 0, sizeof c); memset(&o, 0, sizeof o);
    memcpy(c.local_addr, addr, 6);
    c.max_slots = 1;                                           /* the receive buffers and windows are for one slot yet */
    c.drift_ppm = 50; c.ecc_limit = 4u * FROST_ECC_MUL32_PER_FIELD;
    o.send = send; o.set_encryption = set_encryption; o.key_find = key_find; o.key_store = key_store; o.key_delete = key_delete;
    o.random = random_bytes; o.event = event;                  /* no set_afh: not declared then */
    memset(&frost_btc_events, 0, sizeof frost_btc_events);
    pairing = 0;
    frost_lmp_init(&lm, &c, &o);
}
void frost_btc_pair(int on) { pairing = (uint8_t)on; pair_until = gp5_ms() + PAIRING_MS; }
/* From the radio, in its interrupt or with interrupts off */
void frost_btc_link_up(const uint8_t peer[6], uint32_t clk, uint32_t ours)
{
    frost_lmp_link_up(&lm, peer, clk * 2u, (uint16_t)(((ours - clk) >> 1) & 0x7FFFu));
}
void frost_btc_link_down(void) { frost_lmp_link_down(&lm, 0x08); }
void frost_btc_link_heard(const uint8_t *p, unsigned n) { frost_lmp_rx(&lm, p, (uint8_t)n); }
void frost_btc_link_sent(const uint8_t *p) { frost_lmp_acked(&lm, p, 2); }

void frost_btc_link_poll(void)                                 /* main loop */
{
    if (pairing && (int32_t)(gp5_ms() - pair_until) >= 0) pairing = 0;
    frost_lmp_allow_pairing(&lm, pairing);
    frost_btc_events.pairing = pairing;
    frost_btc_events.keys = (uint8_t)(keys[0].used + keys[1].used);
    frost_lmp_poll(&lm, gp5_ms());
}
#endif
