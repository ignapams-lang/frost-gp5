/* Joins Frost's own classic radio (frost_btc.c) with its link manager and pairing (frost_lmp.c); a --bt-own test image only.
 * Link keys stay in RAM: switching the pedal off forgets them. Nothing here reports a key. */
#if defined(FROST_BT_OWN) || defined(FROST_BTC_HOST)
#include <string.h>
#include "frost_btc.h"
#include "frost_lmp.h"
#include "frost_l2cap.h"
#include "frost_sdp.h"
#include "frost_avdtp.h"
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
#ifdef FROST_BTC_HOST
static frost_l2cap l2;
#else
#define l2 (*(frost_l2cap *)0x80006000u)                       /* past what the radio uses of its exchange memory */
typedef char l2_fits[sizeof(frost_l2cap) <= 0x2000u ? 1 : -1];
#endif
static frost_sdp sdp;
static frost_avdtp av;
static struct { uint8_t used, addr[6], key[16]; } keys[KEYS];
static uint32_t pool[8], drawn, pair_until;
static uint8_t pool_at, pairing;
struct frost_btc_events frost_btc_events;
uint8_t frost_btc_slots = 1, frost_btc_edr, frost_btc_rate = 7;   /* no FEC, 5 slots */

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
static void set_encryption(void *ctx, const frost_lmp_crypt *c)
{
    (void)ctx; frost_btc_events.cipher = c->on ? 0x100u | c->key_size : 0;
    frost_btc_cipher(c->on && c->key_size == 16u ? c->key : 0);
}
static void note(unsigned ev, uint32_t v) { frost_btc_events.log[frost_btc_events.n++ & 31u] = (uint16_t)(ev | (v > 255u ? 255u : v) << 8); }
static int l2_send(void *ctx, int start, const uint8_t *p, uint16_t n) { (void)ctx; return frost_btc_send_data(start, p, n); }
static void l2_event(void *ctx, int ev, uint32_t v) { (void)ctx; note(0x40u | (unsigned)ev, v); }
static void av_event(void *ctx, int ev, uint32_t v) { (void)ctx; note(0x60u | (unsigned)ev, ev == FROST_AVDTP_EV_REJECTED ? v >> 8 : v); if (ev == FROST_AVDTP_EV_STATE) frost_btc_music_reset(); }
static void av_frame(void *ctx, const frost_a2dp_frame *f) { (void)ctx; if (!(f->flags & FROST_A2DP_FRAGMENT)) frost_btc_music_frame(f->data, f->len); }
static void event(void *ctx, int ev, uint32_t v)
{
    (void)ctx;
    note((unsigned)ev, v);
    if (ev == FROST_LMP_EV_CONNECTED) { unsigned g = gp5_irq_global_state(); gp5_irq_global(0); frost_l2cap_link_up(&l2); if (g) gp5_irq_global(1); }
    if (ev == FROST_LMP_EV_ENCRYPTION_ON) frost_l2cap_set_encrypted(&l2, 1);
    if (ev == FROST_LMP_EV_ENCRYPTION_OFF) frost_l2cap_set_encrypted(&l2, 0);
    if (ev == FROST_LMP_EV_PAIRED) pairing = 0;
    if (ev == FROST_LMP_EV_DROP_LINK) frost_btc_drop();
}

static void set_afh(void *ctx, uint32_t instant, uint8_t mode, const uint8_t map[10]) { (void)ctx; frost_btc_channels(instant, mode, map); }   /* it counts slots, like the clock */
static void classify(void *ctx, uint8_t map[10]) { (void)ctx; frost_btc_classify(map, gp5_ms()); }
static void set_packet_table(void *ctx, uint8_t table) { (void)ctx; frost_btc_packets(table); }

void frost_btc_link_start(const uint8_t addr[6])               /* before the radio starts */
{
    frost_lmp_config c;
    frost_lmp_ops o;
    memset(&c, 0, sizeof c); memset(&o, 0, sizeof o);
    memcpy(c.local_addr, addr, 6);
    c.max_slots = frost_btc_slots;                             /* longer packets aren't measured yet */
    c.rate = frost_btc_slots == 5u ? frost_btc_rate : 0;
    c.edr = frost_btc_edr; o.set_packet_table = set_packet_table;
    c.drift_ppm = 50; c.ecc_limit = 4u * FROST_ECC_MUL32_PER_FIELD;
    o.send = send; o.set_encryption = set_encryption; o.key_find = key_find; o.key_store = key_store; o.key_delete = key_delete;
    o.random = random_bytes; o.event = event; o.set_afh = set_afh; o.classify = classify;
    memset(&frost_btc_events, 0, sizeof frost_btc_events);
    pairing = 0;
    frost_lmp_init(&lm, &c, &o);
    {
        frost_l2cap_config lc; frost_l2cap_ops lo; frost_sdp_config sc; frost_avdtp_config ac; frost_avdtp_ops ao;
        memset(&lc, 0, sizeof lc); memset(&lo, 0, sizeof lo); memset(&sc, 0, sizeof sc); memset(&ac, 0, sizeof ac); memset(&ao, 0, sizeof ao);
        lc.fragment = 17; lo.send = l2_send; lo.event = l2_event;      /* DM1 */
        frost_l2cap_init(&l2, &lc, &lo);
        frost_sdp_init(&sdp, &l2, &sc);
        ac.max_bitpool = frost_btc_bitpool;
        ao.event = av_event; ao.frame = av_frame;
        frost_avdtp_init(&av, &l2, &ac, &ao);
    }
}
void frost_btc_pair(int on) { pairing = (uint8_t)on; pair_until = gp5_ms() + PAIRING_MS; }
/* From the radio, in its interrupt or with interrupts off */
void frost_btc_link_up(const uint8_t peer[6], uint32_t clk, uint32_t ours)
{
    frost_lmp_link_up(&lm, peer, clk * 2u, (uint16_t)(((ours - clk) >> 1) & 0x7FFFu));
}
void frost_btc_link_down(void) { frost_lmp_link_down(&lm, 0x08); frost_l2cap_link_down(&l2); }
int frost_btc_link_data(int start, const uint8_t *p, unsigned n) { return frost_l2cap_acl_rx(&l2, start, p, (uint16_t)n); }
void frost_btc_link_heard(const uint8_t *p, unsigned n) { frost_lmp_rx(&lm, p, (uint8_t)n); }
void frost_btc_link_sent(const uint8_t *p) { frost_lmp_acked(&lm, p, 2); }

void frost_btc_prefer(uint8_t rate) { frost_btc_rate = rate; frost_lmp_prefer(&lm, rate); }
void frost_btc_link_poll(void)                                 /* main loop */
{
    unsigned i;
    if (pairing && (int32_t)(gp5_ms() - pair_until) >= 0) pairing = 0;
    frost_lmp_allow_pairing(&lm, pairing);
    frost_btc_events.pairing = pairing; frost_btc_show(pairing);
    frost_btc_events.keys = (uint8_t)(keys[0].used + keys[1].used);
    frost_lmp_poll(&lm, gp5_ms());
    for (i = 0; i < 12u; i++) { frost_l2cap_poll(&l2, gp5_ms()); if (frost_l2cap_idle(&l2)) break; }     /* a piece a call */
    frost_avdtp_poll(&av, gp5_ms());
    frost_btc_music_poll();
    frost_btc_data.media = av.rx.packets; frost_btc_data.frames = av.rx.frames; frost_btc_data.lost_media = av.rx.lost;
    frost_btc_data.bad_frames = av.rx.bad_frames + av.rx.crc_errors + av.rx.bad_packets; frost_btc_data.state = av.state; frost_btc_data.rate = av.sbc.rate_hz;
}
#endif
