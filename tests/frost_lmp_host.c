/* Host driver for firmware/controller/frost_lmp.c, run by tests/test_frost_lmp.py.
 * A simulated phone (the Central) talks to the pedal's link manager PDU by PDU.
 * Usage: frost_lmp_host SCENARIO [SEED]; prints "ok ..." or "FAIL ...". */
#define FROST_LMP_HOST 1
#include "firmware/controller/frost_ssp.c"
#include "firmware/controller/frost_lmp.c"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", scenario, __LINE__, #c); exit(1); } } while (0)
static const char *scenario = "";

/* ---------------------------------------------------------------- deterministic randomness */
static uint64_t rng_state = 1;
static uint32_t rnd(void)
{
    rng_state ^= rng_state << 13; rng_state ^= rng_state >> 7; rng_state ^= rng_state << 17;
    return (uint32_t)(rng_state >> 11);
}
static void rnd_bytes(uint8_t *p, unsigned n) { while (n--) *p++ = (uint8_t)rnd(); }

/* ---------------------------------------------------------------- the pedal and its callbacks */
static frost_lmp L;
static uint32_t now_ms;
static const uint8_t PEDAL_ADDR[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};   /* made-up test addresses */
static const uint8_t PHONE_ADDR[6] = {0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6};
typedef struct { uint8_t len, b[FROST_LMP_MAX_PDU]; } pdu;
static pdu air[256];
static unsigned air_head, air_tail, not_now_percent, sent_total, refused_total;
static int events[64][2], event_count;
static frost_lmp_crypt last_crypt;
static int crypt_calls;
static uint32_t afh_instant; static uint8_t afh_mode, afh_map[10]; static int afh_calls;
static uint8_t class_now[10]; static int class_given = 1;
static void cb_classify(void *ctx, uint8_t map[10]) { (void)ctx; memcpy(map, class_now, 10); }
static uint8_t pedal_store_addr[6], pedal_store_key[16]; static int pedal_has_key, deletes;
static uint32_t worst_poll_mul32;

static int cb_send(void *ctx, const uint8_t *p, uint8_t len)
{
    (void)ctx;
    CHECK(len >= 1 && len <= FROST_LMP_MAX_PDU);
    if (not_now_percent && rnd() % 100 < not_now_percent) { refused_total++; return 0; }
    CHECK(air_head - air_tail < 256);
    air[air_head % 256].len = len;
    memcpy(air[air_head % 256].b, p, len);
    air_head++;
    sent_total++;
    return 1;
}
static void cb_crypt(void *ctx, const frost_lmp_crypt *c) { (void)ctx; last_crypt = *c; crypt_calls++; }
static void cb_afh(void *ctx, uint32_t instant, uint8_t mode, const uint8_t map[10])
{ (void)ctx; afh_instant = instant; afh_mode = mode; memcpy(afh_map, map, 10); afh_calls++; }
static int cb_find(void *ctx, const uint8_t addr[6], uint8_t key[16])
{
    (void)ctx;
    if (!pedal_has_key || memcmp(addr, pedal_store_addr, 6)) return 0;
    memcpy(key, pedal_store_key, 16);
    return 1;
}
static void cb_store(void *ctx, const uint8_t addr[6], const uint8_t key[16])
{ (void)ctx; memcpy(pedal_store_addr, addr, 6); memcpy(pedal_store_key, key, 16); pedal_has_key = 1; }
static void cb_delete(void *ctx, const uint8_t addr[6])
{ (void)ctx; if (!memcmp(addr, pedal_store_addr, 6)) pedal_has_key = 0; deletes++; }
static void cb_random(void *ctx, uint8_t *out, uint8_t n) { (void)ctx; rnd_bytes(out, n); }
static void cb_event(void *ctx, int ev, uint32_t v)
{ (void)ctx; if (event_count < 64) { events[event_count][0] = ev; events[event_count][1] = (int)v; event_count++; } }

static int saw(int ev) { int i; for (i = 0; i < event_count; i++) if (events[i][0] == ev) return 1; return 0; }
static int event_value(int ev) { int i; for (i = event_count - 1; i >= 0; i--) if (events[i][0] == ev) return events[i][1]; return -1; }

static void pedal_init(uint32_t ecc_limit, uint8_t min_key)
{
    frost_lmp_config cfg;
    frost_lmp_ops ops;
    memset(&cfg, 0, sizeof cfg); memset(&ops, 0, sizeof ops);
    ops.classify = class_given ? cb_classify : 0;
    memcpy(cfg.local_addr, PEDAL_ADDR, 6);
    cfg.ecc_limit = ecc_limit;
    cfg.min_key_size = min_key;
    ops.send = cb_send; ops.set_encryption = cb_crypt; ops.set_afh = cb_afh; ops.key_find = cb_find;
    ops.key_store = cb_store; ops.key_delete = cb_delete; ops.random = cb_random; ops.event = cb_event; ops.ctx = 0;
    frost_lmp_init(&L, &cfg, &ops);
    air_head = air_tail = 0; event_count = 0; crypt_calls = 0; afh_calls = 0;
    memset(&last_crypt, 0, sizeof last_crypt);
}

static void poll_once(void)
{
    uint32_t before = frost_ssp_mul32_count;
    frost_lmp_poll(&L, now_ms);
    if (frost_ssp_mul32_count - before > worst_poll_mul32) worst_poll_mul32 = frost_ssp_mul32_count - before;
    now_ms++;
}
static void run_ms(uint32_t ms) { while (ms--) poll_once(); }

/* ---------------------------------------------------------------- the phone */
static uint8_t phone_key[16]; static int phone_has_key;
static void tx(const uint8_t *b, uint8_t len) { CHECK(frost_lmp_rx(&L, b, len)); poll_once(); }
static void tx_op(uint8_t tid, uint8_t op, const uint8_t *par, unsigned n)
{ uint8_t b[17]; b[0] = (uint8_t)(op << 1 | tid); if (n) memcpy(b + 1, par, n); tx(b, (uint8_t)(1 + n)); }
static void tx_ext(uint8_t tid, uint8_t ext, const uint8_t *par, unsigned n)
{ uint8_t b[17]; b[0] = (uint8_t)(OP_ESCAPE << 1 | tid); b[1] = ext; if (n) memcpy(b + 2, par, n); tx(b, (uint8_t)(2 + n)); }

static int air_empty(void) { return air_head == air_tail; }
/* runs the pedal until it sends a PDU (up to limit ms) and returns it */
static pdu next_pdu(uint32_t limit)
{
    pdu p;
    while (air_empty() && limit--) poll_once();
    CHECK(!air_empty());
    p = air[air_tail % 256];
    air_tail++;
    return p;
}
static pdu expect(uint8_t op, uint8_t ext)
{
    pdu p = next_pdu(40000);
    if ((p.b[0] >> 1) != op || (op == OP_ESCAPE && p.b[1] != ext)) {
        printf("FAIL %s: expected %u/%u, got %u/%u len %u last %u\n", scenario, op, ext, p.b[0] >> 1, p.len > 1 ? p.b[1] : 0, p.len, p.b[p.len - 1]);
        exit(1);
    }
    return p;
}
static void expect_accepted(uint8_t op) { pdu p = expect(OP_ACCEPTED, 0); CHECK(p.len == 2 && p.b[1] == op); }
static void expect_rejected(uint8_t op, uint8_t err) { pdu p = expect(OP_NOT_ACCEPTED, 0); CHECK(p.len == 3 && p.b[1] == op); CHECK(p.b[2] == err); }
static void expect_rejected_ext(uint8_t esc, uint8_t ext, uint8_t err)
{ pdu p = expect(OP_ESCAPE, EX_NOT_ACCEPTED); CHECK(p.len == 5 && p.b[2] == esc && p.b[3] == ext && p.b[4] == err); }
static void expect_silence(uint32_t ms) { run_ms(ms); CHECK(air_empty()); }

static void ecc_mul(const uint8_t k[24], const uint8_t px[24], const uint8_t py[24], uint8_t x[24], uint8_t y[24])
{
    frost_ecc_job j;
    frost_ecc_start(&j, k, px, py);
    while (frost_ecc_run(&j, 100000) == FROST_ECC_BUSY) {}
    CHECK(j.state == FROST_ECC_DONE);
    frost_ecc_take(&j, x, y);
}
static void rev(uint8_t *d, const uint8_t *s, unsigned n) { unsigned i; for (i = 0; i < n; i++) d[i] = s[n - 1 - i]; }

static void connect(void)
{
    pdu p;
    CHECK(frost_lmp_link_up(&L, PHONE_ADDR, 0x123456u, 0x1abc));
    run_ms(2);
    CHECK(saw(FROST_LMP_EV_LINK_UP));
    tx_op(0, OP_HOST_CONNECTION_REQ, 0, 0);
    expect_accepted(OP_HOST_CONNECTION_REQ);
    p = expect(OP_SETUP_COMPLETE, 0);
    CHECK(p.b[0] & 1);                                  /* a stand-alone Peripheral transaction */
    tx_op(0, OP_SETUP_COMPLETE, 0, 0);
    run_ms(2);
    CHECK(saw(FROST_LMP_EV_CONNECTED));
}

/* Secure Simple Pairing as the initiating Central. stop_at: 0 = complete, or the step after
 * which the phone does something else (returns the step number reached). */
enum { PH_FULL = 0, PH_BAD_KEY = 1, PH_BAD_EA = 2, PH_REJECT_EB = 3, PH_REJECT_CB = 4, PH_SILENT_AFTER_HDR = 5 };
static int pair(int mode, int stop_after)
{
    uint8_t a[24], pa[48], pb[48], na[16], nb[16], cb[16], dh[24], w[16], io_a[3], io_b[3], A[6], B[6], z[16], e[16], lk[16];
    uint8_t q[17], wire[48];
    pdu p;
    int step = 0, i;
#define STEP() do { if (stop_after && ++step == stop_after) return step; } while (0)
    memset(z, 0, 16);
    do rnd_bytes(a, 24); while (!frost_p192_private_ok(a));
    ecc_mul(a, frost_p192_gx, frost_p192_gy, pa, pa + 24);
    if (mode == PH_BAD_KEY) pa[47] ^= 1;               /* y no longer on the curve */
    q[0] = 1; q[1] = 0; q[2] = 0x05;                   /* DisplayYesNo, no OOB, MITM + general bonding */
    tx_ext(0, EX_IO_CAP_REQ, q, 3);
    p = expect(OP_ESCAPE, EX_IO_CAP_RES);
    CHECK(p.len == 5 && p.b[2] == 3 && p.b[3] == 0 && p.b[4] == 0x04);
    CHECK(saw(FROST_LMP_EV_PAIRING_STARTED));
    STEP();
    q[0] = 1; q[1] = 1; q[2] = 48;
    tx_op(0, OP_ENCAP_HEADER, q, 3);
    expect_accepted(OP_ENCAP_HEADER);
    STEP();
    for (i = 0; i < 3; i++) {
        rev(wire, pa, 24); rev(wire + 24, pa + 24, 24);
        tx_op(0, OP_ENCAP_PAYLOAD, wire + 16 * i, 16);
        if (i == 2 && mode == PH_BAD_KEY) { expect_rejected(OP_ENCAP_PAYLOAD, FROST_ERR_AUTH_FAILURE); return -1; }
        expect_accepted(OP_ENCAP_PAYLOAD);
        STEP();
    }
    p = expect(OP_ENCAP_HEADER, 0);
    CHECK(p.len == 4 && p.b[1] == 1 && p.b[2] == 1 && p.b[3] == 48 && !(p.b[0] & 1));   /* the Central's transaction */
    if (mode == PH_SILENT_AFTER_HDR) return 99;
    STEP();
    tx_op(0, OP_ACCEPTED, (const uint8_t[]){OP_ENCAP_HEADER}, 1);
    for (i = 0; i < 3; i++) {
        p = expect(OP_ENCAP_PAYLOAD, 0);
        CHECK(p.len == 17);
        memcpy(wire + 16 * i, p.b + 1, 16);
        if (i == 2) { rev(pb, wire, 24); rev(pb + 24, wire + 24, 24); }
        tx_op(0, OP_ACCEPTED, (const uint8_t[]){OP_ENCAP_PAYLOAD}, 1);
        STEP();
    }
    CHECK(frost_p192_on_curve(pb, pb + 24));
    p = expect(OP_SP_CONFIRM, 0);
    rev(cb, p.b + 1, 16);
    STEP();
    rnd_bytes(na, 16);
    rev(w, na, 16);
    tx_op(0, OP_SP_NUMBER, w, 16);
    expect_accepted(OP_SP_NUMBER);
    STEP();
    p = expect(OP_SP_NUMBER, 0);
    rev(nb, p.b + 1, 16);
    frost_ssp_f1(pb, pa, nb, 0, e);
    CHECK(memcmp(e, cb, 16) == 0 || mode == PH_REJECT_CB);
    if (mode == PH_REJECT_CB) { tx_op(0, OP_NOT_ACCEPTED, (const uint8_t[]){OP_SP_NUMBER, FROST_ERR_AUTH_FAILURE}, 2); return -1; }
    tx_op(0, OP_ACCEPTED, (const uint8_t[]){OP_SP_NUMBER}, 1);
    STEP();
    ecc_mul(a, pb, pb + 24, dh, 0);
    rev(A, PHONE_ADDR, 6); rev(B, PEDAL_ADDR, 6);
    io_a[0] = 0x05; io_a[1] = 0; io_a[2] = 1;
    io_b[0] = 0x04; io_b[1] = 0; io_b[2] = 3;
    frost_ssp_f3(dh, na, nb, z, io_a, A, B, e);
    if (mode == PH_BAD_EA) e[3] ^= 0x40;
    rev(w, e, 16);
    tx_op(0, OP_DHKEY_CHECK, w, 16);
    if (mode == PH_BAD_EA) { expect_rejected(OP_DHKEY_CHECK, FROST_ERR_AUTH_FAILURE); return -1; }
    expect_accepted(OP_DHKEY_CHECK);
    STEP();
    p = expect(OP_DHKEY_CHECK, 0);
    frost_ssp_f3(dh, nb, na, z, io_b, B, A, e);
    rev(w, e, 16);
    CHECK(memcmp(w, p.b + 1, 16) == 0);
    if (mode == PH_REJECT_EB) { tx_op(0, OP_NOT_ACCEPTED, (const uint8_t[]){OP_DHKEY_CHECK, FROST_ERR_AUTH_FAILURE}, 2); return -1; }
    tx_op(0, OP_ACCEPTED, (const uint8_t[]){OP_DHKEY_CHECK}, 1);
    run_ms(2);
    frost_ssp_f2(dh, na, nb, key_id_btlk, A, B, lk);
    rev(phone_key, lk, 16);
    phone_has_key = 1;
    CHECK(saw(FROST_LMP_EV_PAIRED));
    return 0;
#undef STEP
}

/* the Central challenges the pedal; returns 1 when the answer is right */
static int phone_authenticates(void)
{
    uint8_t r[16], sres[4], aco[12];
    pdu p;
    rnd_bytes(r, 16);
    tx_op(0, OP_AU_RAND, r, 16);
    p = next_pdu(1000);
    if ((p.b[0] >> 1) != OP_SRES) return 0;
    frost_e1(phone_key, r, PEDAL_ADDR, sres, aco);
    return memcmp(sres, p.b + 1, 4) == 0;
}

/* the pedal challenges the Central; the phone answers */
static uint8_t phone_aco[12];
static void phone_answers_pedal(uint8_t expect_tid)
{
    uint8_t sres[4];
    pdu p = expect(OP_AU_RAND, 0);
    CHECK((p.b[0] & 1) == expect_tid);
    frost_e1(phone_key, p.b + 1, PHONE_ADDR, sres, phone_aco);
    tx_op(p.b[0] & 1, OP_SRES, sres, 4);
    run_ms(2);
}

static void phone_encrypts(uint8_t size)
{
    uint8_t r[16], kc[16];
    tx_op(0, OP_ENC_MODE_REQ, (const uint8_t[]){1}, 1);
    expect_accepted(OP_ENC_MODE_REQ);
    tx_op(0, OP_ENC_KEY_SIZE_REQ, &size, 1);
    expect_accepted(OP_ENC_KEY_SIZE_REQ);
    rnd_bytes(r, 16);
    tx_op(0, OP_START_ENC_REQ, r, 16);
    expect_accepted(OP_START_ENC_REQ);
    CHECK(crypt_calls >= 1 && last_crypt.on == 1 && last_crypt.key_size == size);
    frost_e3(phone_key, r, phone_aco, kc);
    CHECK(memcmp(kc, last_crypt.key, 16) == 0);
    CHECK(memcmp(last_crypt.central_addr, PHONE_ADDR, 6) == 0);
    CHECK(saw(FROST_LMP_EV_ENCRYPTION_ON));
}

static void pedal_secrets_clear(void)
{
    static const uint8_t zero[48];
    CHECK(!memcmp(L.priv, zero, 24) && !memcmp(L.dhkey, zero, 24) && !memcmp(L.na, zero, 16) && !memcmp(L.nb, zero, 16));
    CHECK(L.ssp == SSP_IDLE && L.ecc.state != FROST_ECC_BUSY);
}

static void full_first_pairing(void)
{
    connect();
    frost_lmp_allow_pairing(&L, 1);
    CHECK(pair(PH_FULL, 0) == 0);
    CHECK(pedal_has_key && memcmp(pedal_store_key, phone_key, 16) == 0);
    CHECK(event_value(FROST_LMP_EV_PAIRED) == 1);
    CHECK(phone_authenticates());
    phone_answers_pedal(0);                             /* mutual authentication inside the pairing transaction */
    CHECK(saw(FROST_LMP_EV_CENTRAL_VERIFIED));
    phone_encrypts(16);
    pedal_secrets_clear();
}

/* ---------------------------------------------------------------- scenarios */
static void s_link_basics(void)
{
    pdu p;
    uint8_t q[16];
    pedal_init(0, 0);
    connect();
    q[0] = 0xff; memset(q + 1, 0xff, 7);
    tx_op(0, OP_FEATURES_REQ, q, 8);
    p = expect(OP_FEATURES_RES, 0);
    CHECK(p.len == 9);
    CHECK(p.b[1] == 0x17);                              /* 3/5-slot, encryption, timing accuracy; no role switch, hold, sniff */
    CHECK(p.b[2] == 0 && p.b[3] == 0 && p.b[4] == 0);   /* no SCO, no EDR */
    CHECK(p.b[5] == (class_given ? 0x18 : 0x08) && p.b[6] == 0);   /* AFH capable Peripheral, which tells how it hears the channels */
    CHECK(p.b[7] == 0x18 && p.b[8] == 0x80);            /* SSP controller, encapsulated PDU, extended features */
    q[0] = 1; q[1] = 2; memset(q + 2, 0, 8); q[2] = 1;
    tx_ext(0, EX_FEATURES_REQ, q, 10);
    p = expect(OP_ESCAPE, EX_FEATURES_RES);
    CHECK(p.len == 12 && p.b[2] == 1 && p.b[3] == 1 && p.b[4] == 1 && p.b[5] == 0);
    q[0] = 2;
    tx_ext(0, EX_FEATURES_REQ, q, 10);
    p = expect(OP_ESCAPE, EX_FEATURES_RES);
    CHECK(p.b[2] == 2 && p.b[4] == 0 && p.b[5] == 0);   /* no Secure Connections, no ping */
    tx_op(0, OP_VERSION_REQ, (const uint8_t[]){9, 0x0f, 0, 1, 0}, 5);
    p = expect(OP_VERSION_RES, 0);
    CHECK(p.len == 6 && p.b[1] == 0x04 && p.b[2] == 0xff && p.b[3] == 0xff && p.b[4] == 0xff && p.b[5] == 0xff);
    tx_op(0, OP_NAME_REQ, (const uint8_t[]){0}, 1);
    p = expect(OP_NAME_RES, 0);
    CHECK(p.len == 17 && p.b[1] == 0 && p.b[2] == 11 && !memcmp(p.b + 3, "Frost Audio", 11) && !p.b[14] && !p.b[16]);
    tx_op(0, OP_NAME_REQ, (const uint8_t[]){14}, 1);
    p = expect(OP_NAME_RES, 0);
    CHECK(p.b[1] == 14 && p.b[2] == 11 && !p.b[3]);
    tx_op(0, OP_CLKOFFSET_REQ, 0, 0);
    p = expect(OP_CLKOFFSET_RES, 0);
    CHECK(p.len == 3 && p.b[1] == 0xbc && p.b[2] == 0x1a);
    tx_op(0, OP_TIMING_ACCURACY_REQ, 0, 0);
    p = expect(OP_TIMING_ACCURACY_RES, 0);
    CHECK(p.b[1] == 250 && p.b[2] == 10);
    tx_op(0, OP_SUPERVISION_TIMEOUT, (const uint8_t[]){0x80, 0x0c}, 2);
    expect_silence(5);
    CHECK(event_value(FROST_LMP_EV_SUPERVISION_TIMEOUT) == 0x0c80);
    tx_op(0, OP_MAX_SLOT, (const uint8_t[]){5}, 1);
    expect_silence(5);
    CHECK(event_value(FROST_LMP_EV_MAX_SLOTS_TX) == 5);
    tx_op(0, OP_MAX_SLOT_REQ, (const uint8_t[]){3}, 1);
    expect_accepted(OP_MAX_SLOT_REQ);
    tx_op(0, OP_MAX_SLOT_REQ, (const uint8_t[]){2}, 1);
    expect_rejected(OP_MAX_SLOT_REQ, FROST_ERR_INVALID_PARAMETERS);
    tx_op(0, OP_QOS_REQ, (const uint8_t[]){20, 0, 1}, 3);
    expect_accepted(OP_QOS_REQ);
    CHECK(event_value(FROST_LMP_EV_POLL_INTERVAL) == 20);
    tx_op(0, OP_INCR_POWER_REQ, (const uint8_t[]){0}, 1);
    expect(OP_MAX_POWER, 0);
    tx_op(0, OP_DECR_POWER_REQ, (const uint8_t[]){0}, 1);
    expect(OP_MIN_POWER, 0);
    {
        uint8_t afh[15] = {0x40, 0x10, 0, 0, 1};
        memset(afh + 5, 0xff, 9); afh[14] = 0x7f;       /* all 79 channels */
        tx_op(0, OP_SET_AFH, afh, 15);
        expect_silence(5);
        CHECK(afh_calls == 1 && afh_instant == 0x1040 && afh_mode == 1 && afh_map[9] == 0x7f);
        afh[0] = 0x41;                                  /* odd instant */
        tx_op(0, OP_SET_AFH, afh, 15);
        expect_rejected(OP_SET_AFH, FROST_ERR_INVALID_PARAMETERS);
        afh[0] = 0x42; memset(afh + 5, 0, 10); afh[5] = 0xff;   /* 8 channels: too few */
        tx_op(0, OP_SET_AFH, afh, 15);
        expect_rejected(OP_SET_AFH, FROST_ERR_INVALID_PARAMETERS);
        CHECK(afh_calls == 1);
    }
    {
        uint8_t ask[5] = {1, 0x40, 0x06, 0x80, 0xbb};   /* 1 s to 30 s */
        pdu c;
        class_now[2] = 0xc0;                            /* channels 22 and 23 are bad */
        tx_ext(0, EX_CHANNEL_CLASSIFICATION_REQ, ask, 5);
        if (!class_given) expect_rejected_ext(OP_ESCAPE, EX_CHANNEL_CLASSIFICATION_REQ, FROST_ERR_UNSUPPORTED_FEATURE);
        else {
            c = expect(OP_ESCAPE, EX_ACCEPTED); CHECK(c.len == 4 && c.b[2] == OP_ESCAPE && c.b[3] == EX_CHANNEL_CLASSIFICATION_REQ);
            expect_silence(990);                        /* not before the least interval */
            c = next_pdu(20); CHECK(c.len == 12 && c.b[0] == (OP_ESCAPE << 1 | 1) && c.b[1] == EX_CHANNEL_CLASSIFICATION && !memcmp(c.b + 2, class_now, 10));
            expect_silence(3000);                       /* nothing new, nothing sent */
            class_now[2] = 0;
            c = next_pdu(1010); CHECK(c.b[1] == EX_CHANNEL_CLASSIFICATION && c.b[4] == 0);
            ask[0] = 0; tx_ext(0, EX_CHANNEL_CLASSIFICATION_REQ, ask, 5); expect(OP_ESCAPE, EX_ACCEPTED);
            class_now[2] = 0xc0; expect_silence(3000);  /* off */
            ask[0] = 1; ask[2] = 0x05;                  /* too short an interval */
            tx_ext(0, EX_CHANNEL_CLASSIFICATION_REQ, ask, 5);
            expect_rejected_ext(OP_ESCAPE, EX_CHANNEL_CLASSIFICATION_REQ, FROST_ERR_INVALID_PARAMETERS);
        }
    }
    printf("ok state_bytes=%u ssp_job_bytes=%u\n", (unsigned)sizeof(frost_lmp), (unsigned)sizeof(frost_ecc_job));
}

static uint8_t table_now;
static void took_table(void *ctx, uint8_t table) { (void)ctx; table_now = table; }
static void s_preferred_rate(void)
{
    pdu p;
    uint8_t q[8];
    pedal_init(0, 0); L.cfg.rate = 7;
    connect();
    expect_silence(2500);                                /* the Central hasn't said it can */
    memset(q, 0, 8); q[1] = 0x04;
    tx_op(0, OP_FEATURES_REQ, q, 8);
    p = expect(OP_FEATURES_RES, 0); CHECK(p.b[2] == 0x04);
    p = expect(OP_PREFERRED_RATE, 0); CHECK(p.len == 2 && p.b[0] == (OP_PREFERRED_RATE << 1 | 1) && p.b[1] == 7);
    expect_silence(3000);                                /* once */
    tx_op(0, OP_AUTO_RATE, 0, 0);
    p = expect(OP_PREFERRED_RATE, 0); CHECK(p.b[1] == 7);
    frost_lmp_prefer(&L, 5);
    p = expect(OP_PREFERRED_RATE, 0); CHECK(p.b[1] == 5);
    printf("ok\n");
}
static void s_refusals(void)
{
    pedal_init(0, 0);
    connect();
    tx_op(0, OP_SWITCH_REQ, (const uint8_t[]){0, 0, 1, 0}, 4);
    expect_rejected(OP_SWITCH_REQ, FROST_ERR_UNSUPPORTED_FEATURE);           /* role switch */
    tx_op(0, OP_SNIFF_REQ, (const uint8_t[]){0, 0, 0, 0x20, 0, 1, 0, 1, 0}, 9);
    expect_rejected(OP_SNIFF_REQ, FROST_ERR_UNSUPPORTED_FEATURE);            /* power saving */
    tx_op(0, OP_HOLD_REQ, (const uint8_t[]){0, 1, 0, 0, 0, 0}, 6);
    expect_rejected(OP_HOLD_REQ, FROST_ERR_UNSUPPORTED_FEATURE);
    tx_op(0, OP_SCO_LINK_REQ, (const uint8_t[]){1, 0, 0, 6, 0, 2}, 6);
    expect_rejected(OP_SCO_LINK_REQ, FROST_ERR_UNSUPPORTED_FEATURE);         /* SCO */
    {
        uint8_t e[14]; memset(e, 0, 14);
        tx_ext(0, EX_ESCO_LINK_REQ, e, 14);
        expect_rejected_ext(127, EX_ESCO_LINK_REQ, FROST_ERR_UNSUPPORTED_FEATURE);   /* eSCO */
    }
    tx_ext(0, EX_PACKET_TYPE_TABLE_REQ, (const uint8_t[]){1}, 1);
    expect_rejected_ext(127, EX_PACKET_TYPE_TABLE_REQ, FROST_ERR_UNSUPPORTED_FEATURE);   /* no EDR */
    {                                                                        /* EDR, when it is asked for */
        pdu c;
        L.cfg.edr = 1; L.ops.set_packet_table = took_table;
        tx_ext(0, EX_PACKET_TYPE_TABLE_REQ, (const uint8_t[]){1}, 1);
        c = expect(OP_ESCAPE, EX_ACCEPTED); CHECK(c.len == 4 && c.b[3] == EX_PACKET_TYPE_TABLE_REQ && table_now == 1);
        tx_ext(0, EX_PACKET_TYPE_TABLE_REQ, (const uint8_t[]){2}, 1);
        expect_rejected_ext(127, EX_PACKET_TYPE_TABLE_REQ, FROST_ERR_INVALID_PARAMETERS);
        tx_ext(0, EX_PACKET_TYPE_TABLE_REQ, (const uint8_t[]){0}, 1);
        expect(OP_ESCAPE, EX_ACCEPTED); CHECK(table_now == 0);
        tx_op(0, OP_FEATURES_REQ, (const uint8_t[]){0, 0, 0, 0, 0, 0, 0, 0}, 8);
        c = expect(OP_FEATURES_RES, 0); CHECK(c.b[4] & 2 && c.b[5] & 0x80 && c.b[6] & 1);
        L.cfg.edr = 0;
    }
    tx_ext(0, EX_PING_REQ, 0, 0);
    expect_rejected_ext(127, EX_PING_REQ, FROST_ERR_UNSUPPORTED_FEATURE);
    tx_op(0, 70, (const uint8_t[]){1, 2, 3}, 3);
    expect_rejected(70, FROST_ERR_UNKNOWN_LMP_PDU);                          /* unknown opcode */
    tx_op(0, 22, 0, 0);
    expect_rejected(22, FROST_ERR_UNKNOWN_LMP_PDU);                          /* previously used opcode */
    tx_ext(0, 99, 0, 0);
    expect_rejected_ext(127, 99, FROST_ERR_UNKNOWN_LMP_PDU);
    { uint8_t b[2] = {124 << 1, 5}; tx(b, 2); expect_rejected_ext(124, 5, FROST_ERR_UNKNOWN_LMP_PDU); }
    tx_op(0, OP_IN_RAND, (const uint8_t[16]){0}, 16);
    expect_rejected(OP_IN_RAND, FROST_ERR_PAIRING_NOT_ALLOWED);              /* no PIN pairing */
    tx_op(0, OP_UNIT_KEY, (const uint8_t[16]){0}, 16);
    expect_rejected(OP_UNIT_KEY, FROST_ERR_UNIT_KEY);
    tx_op(0, OP_COMB_KEY, (const uint8_t[16]){0}, 16);
    expect_rejected(OP_COMB_KEY, FROST_ERR_LINK_KEY_CANNOT_CHANGE);
    tx_op(0, OP_TEST_ACTIVATE, 0, 0);
    expect_rejected(OP_TEST_ACTIVATE, FROST_ERR_PDU_NOT_ALLOWED);
    tx_op(0, OP_SLOT_OFFSET, (const uint8_t[8]){0}, 8);                     /* no answer expected: ignored */
    tx_op(0, OP_PREFERRED_RATE, (const uint8_t[]){0}, 1);
    tx_op(0, OP_CLKOFFSET_RES, (const uint8_t[]){0, 0}, 2);                 /* Peripheral-only PDU */
    expect_silence(20);
    tx_ext(0, EX_IO_CAP_REQ, (const uint8_t[]){1, 0, 4}, 3);
    expect_rejected_ext(127, EX_IO_CAP_REQ, FROST_ERR_PAIRING_NOT_ALLOWED); /* the firmware has not allowed pairing */
    tx_op(0, OP_START_ENC_REQ, (const uint8_t[16]){0}, 16);
    expect_rejected(OP_START_ENC_REQ, FROST_ERR_PDU_NOT_ALLOWED);
    tx_op(0, OP_ENC_KEY_SIZE_REQ, (const uint8_t[]){16}, 1);
    expect_rejected(OP_ENC_KEY_SIZE_REQ, FROST_ERR_PDU_NOT_ALLOWED);
    tx_op(0, OP_ENC_MODE_REQ, (const uint8_t[]){1}, 1);
    expect_rejected(OP_ENC_MODE_REQ, FROST_ERR_ENCRYPTION_MODE);             /* nobody authenticated yet */
    tx_op(0, OP_SP_NUMBER, (const uint8_t[16]){0}, 16);
    expect_rejected(OP_SP_NUMBER, FROST_ERR_PDU_NOT_ALLOWED);
    tx_op(0, OP_DHKEY_CHECK, (const uint8_t[16]){0}, 16);
    expect_rejected(OP_DHKEY_CHECK, FROST_ERR_PDU_NOT_ALLOWED);
    tx_op(0, OP_ENCAP_PAYLOAD, (const uint8_t[16]){0}, 16);
    expect_rejected(OP_ENCAP_PAYLOAD, FROST_ERR_PDU_NOT_ALLOWED);
    tx_op(0, OP_ENCAP_HEADER, (const uint8_t[]){1, 1, 48}, 3);
    expect_rejected(OP_ENCAP_HEADER, FROST_ERR_PDU_NOT_ALLOWED);
    tx_op(0, OP_DETACH, (const uint8_t[]){FROST_ERR_REMOTE_USER_TERMINATED}, 1);
    run_ms(2);
    CHECK(event_value(FROST_LMP_EV_DETACHED) == FROST_ERR_REMOTE_USER_TERMINATED);
    run_ms(100);                                         /* 3 * Tpoll (40 slots = 25 ms) */
    CHECK(event_value(FROST_LMP_EV_DROP_LINK) == FROST_ERR_REMOTE_USER_TERMINATED);
    tx_op(0, OP_VERSION_REQ, (const uint8_t[]){9, 0, 0, 0, 0}, 5);           /* the link is closing: no answer */
    expect_silence(10);
    frost_lmp_link_down(&L, 0x13);
    run_ms(2);
    CHECK(saw(FROST_LMP_EV_LINK_DOWN));
    printf("ok\n");
}

static void s_short_and_long(void)
{
    pdu p;
    pedal_init(0, 0);
    connect();
    tx_op(0, OP_AU_RAND, (const uint8_t[10]){0}, 10);
    expect_rejected(OP_AU_RAND, FROST_ERR_INVALID_PARAMETERS);                /* cut short */
    tx_ext(0, EX_IO_CAP_REQ, (const uint8_t[]){1}, 1);
    expect_rejected_ext(127, EX_IO_CAP_REQ, FROST_ERR_INVALID_PARAMETERS);
    tx_op(0, OP_VERSION_REQ, (const uint8_t[]){9}, 1);
    expect_rejected(OP_VERSION_REQ, FROST_ERR_INVALID_PARAMETERS);
    tx_op(0, OP_SRES, (const uint8_t[]){1}, 1);                               /* short, no answer expected */
    { uint8_t b[1] = {OP_ESCAPE << 1}; tx(b, 1); }                           /* escape with no extended opcode */
    tx(0, 0);                                                                 /* empty */
    expect_silence(20);
    {
        uint8_t b[17] = {OP_NAME_REQ << 1, 0, 0xee, 0xee};                    /* longer than the PDU: extra ignored */
        tx(b, 17);
        p = expect(OP_NAME_RES, 0);
        CHECK(p.b[2] == 11);
    }
    tx_op(0, OP_ENC_MODE_REQ, (const uint8_t[]){7}, 1);
    expect_rejected(OP_ENC_MODE_REQ, FROST_ERR_INVALID_PARAMETERS);
    frost_lmp_allow_pairing(&L, 1);
    tx_ext(0, EX_IO_CAP_REQ, (const uint8_t[]){9, 0, 4}, 3);
    expect_rejected_ext(127, EX_IO_CAP_REQ, FROST_ERR_INVALID_PARAMETERS);
    printf("ok\n");
}

static void s_first_pairing(void)
{
    pedal_init(0, 0);
    worst_poll_mul32 = 0;
    phone_has_key = 0; pedal_has_key = 0;
    connect();
    tx_op(0, OP_AU_RAND, (const uint8_t[16]){1}, 16);
    expect_rejected(OP_AU_RAND, FROST_ERR_KEY_MISSING);
    CHECK(saw(FROST_LMP_EV_KEY_MISSING));
    frost_lmp_allow_pairing(&L, 1);
    CHECK(pair(PH_FULL, 0) == 0);
    CHECK(pedal_has_key && memcmp(pedal_store_key, phone_key, 16) == 0);
    CHECK(phone_authenticates());
    phone_answers_pedal(0);
    CHECK(saw(FROST_LMP_EV_CENTRAL_VERIFIED));
    phone_encrypts(16);
    pedal_secrets_clear();
    tx_op(0, OP_ENC_MODE_REQ, (const uint8_t[]){0}, 1);                       /* and off again */
    expect_accepted(OP_ENC_MODE_REQ);
    tx_op(0, OP_STOP_ENC_REQ, 0, 0);
    expect_accepted(OP_STOP_ENC_REQ);
    CHECK(last_crypt.on == 0 && saw(FROST_LMP_EV_ENCRYPTION_OFF));
    printf("ok worst_poll_mul32=%u\n", (unsigned)worst_poll_mul32);
}

static void s_ecc_limit(void)
{
    uint32_t limit = (uint32_t)strtoul(getenv("FROST_ECC_LIMIT") ? getenv("FROST_ECC_LIMIT") : "500", 0, 10);
    pedal_init(limit, 0);
    worst_poll_mul32 = 0;
    full_first_pairing();
    CHECK(worst_poll_mul32 <= (limit > 36 ? limit : 36));
    printf("ok worst_poll_mul32=%u\n", (unsigned)worst_poll_mul32);
}

static void s_reconnect(void)
{
    pedal_init(0, 0);
    full_first_pairing();
    frost_lmp_link_down(&L, 0x13);
    run_ms(3);
    CHECK(saw(FROST_LMP_EV_LINK_DOWN) && last_crypt.on == 0);
    pedal_init(0, 0);                                    /* as after a restart; the key store keeps the key */
    connect();
    CHECK(phone_authenticates());
    phone_answers_pedal(1);                              /* the pedal's own challenge: its own transaction */
    CHECK(saw(FROST_LMP_EV_CENTRAL_VERIFIED));
    phone_encrypts(16);
    printf("ok\n");
}

static void s_pedal_lost_key(void)
{
    pedal_init(0, 0);
    full_first_pairing();
    frost_lmp_link_down(&L, 0x13); run_ms(3);
    pedal_has_key = 0;                                   /* forgotten on the pedal */
    pedal_init(0, 0);
    connect();
    tx_op(0, OP_AU_RAND, (const uint8_t[16]){7}, 16);
    expect_rejected(OP_AU_RAND, FROST_ERR_KEY_MISSING);
    frost_lmp_allow_pairing(&L, 1);
    CHECK(pair(PH_FULL, 0) == 0);                        /* the phone pairs again */
    CHECK(pedal_has_key && !memcmp(pedal_store_key, phone_key, 16));
    CHECK(phone_authenticates());
    printf("ok\n");
}

static void s_phone_lost_key(void)
{
    uint8_t old[16];
    pdu p;
    pedal_init(0, 0);
    full_first_pairing();
    memcpy(old, pedal_store_key, 16);
    frost_lmp_link_down(&L, 0x13); run_ms(3);
    /* the phone forgot the key and pairs straight away */
    pedal_init(0, 0);
    connect();
    frost_lmp_allow_pairing(&L, 1);
    CHECK(pair(PH_FULL, 0) == 0);
    CHECK(memcmp(old, pedal_store_key, 16) != 0 && !memcmp(pedal_store_key, phone_key, 16));
    /* the phone forgot it but the link is up: the pedal's challenge gets "key missing" */
    frost_lmp_link_down(&L, 0x13); run_ms(3);
    pedal_init(0, 0);
    connect();
    CHECK(phone_authenticates());
    p = expect(OP_AU_RAND, 0);
    tx_op(p.b[0] & 1, OP_NOT_ACCEPTED, (const uint8_t[]){OP_AU_RAND, FROST_ERR_KEY_MISSING}, 2);
    run_ms(3);
    CHECK(saw(FROST_LMP_EV_CENTRAL_KEY_MISSING) && !pedal_has_key && deletes >= 1);
    printf("ok\n");
}

static void s_drop_at_every_step(void)
{
    int stop, how;
    for (how = 0; how < 2; how++)
        for (stop = 1; stop <= 13; stop++) {   /* 13 exchanges before the pairing ends */
            pedal_init(0, 0);
            pedal_has_key = 0;
            connect();
            frost_lmp_allow_pairing(&L, 1);
            { int got = pair(PH_FULL, stop); if (got != stop) { printf("FAIL drop stop %d how %d got %d\n", stop, how, got); exit(1); } }
            if (how == 0) frost_lmp_link_down(&L, 0x08);                       /* the radio lost the link */
            else tx_op(0, OP_DETACH, (const uint8_t[]){FROST_ERR_REMOTE_USER_TERMINATED}, 1);
            run_ms(200);
            pedal_secrets_clear();
            CHECK(!pedal_has_key);
            if (how == 1) { frost_lmp_link_down(&L, 0x13); run_ms(3); }
            air_tail = air_head;
            event_count = 0;
            full_first_pairing();                                               /* the next link pairs normally */
        }
    printf("ok\n");
}

static void s_repeats(void)
{
    pdu p, p2;
    uint8_t r[16];
    pedal_init(0, 0);
    connect();
    tx_op(0, OP_HOST_CONNECTION_REQ, 0, 0);
    expect_accepted(OP_HOST_CONNECTION_REQ);                                    /* repeated: accepted again */
    tx_op(0, OP_SETUP_COMPLETE, 0, 0);
    expect_silence(20);
    frost_lmp_allow_pairing(&L, 1);
    CHECK(pair(PH_FULL, 0) == 0);
    tx_op(0, OP_DHKEY_CHECK, (const uint8_t[16]){0}, 16);                      /* after the end */
    expect_rejected(OP_DHKEY_CHECK, FROST_ERR_PDU_NOT_ALLOWED);
    tx_op(0, OP_ENCAP_PAYLOAD, (const uint8_t[16]){0}, 16);
    expect_rejected(OP_ENCAP_PAYLOAD, FROST_ERR_PDU_NOT_ALLOWED);
    rnd_bytes(r, 16);
    tx_op(0, OP_AU_RAND, r, 16);
    p = expect(OP_SRES, 0);
    tx_op(0, OP_AU_RAND, r, 16);                                               /* the same challenge again */
    p2 = expect(OP_SRES, 0);
    CHECK(!memcmp(p.b, p2.b, 5));
    phone_answers_pedal(0);
    tx_op(0, OP_SRES, p.b + 1, 4);                                             /* an answer nobody asked for */
    expect_silence(200);
    CHECK(saw(FROST_LMP_EV_CENTRAL_VERIFIED) && !saw(FROST_LMP_EV_AUTH_FAILED));
    printf("ok\n");
}

static void s_not_now(void)
{
    pedal_init(0, 0);
    not_now_percent = 60;
    refused_total = 0;
    full_first_pairing();
    not_now_percent = 0;
    CHECK(refused_total > 10);
    printf("ok refused=%u\n", refused_total);
}

static void s_timeouts(void)
{
    pdu p;
    pedal_init(0, 0);
    connect();
    frost_lmp_allow_pairing(&L, 1);
    CHECK(pair(PH_SILENT_AFTER_HDR, 0) == 99);           /* the phone stops answering */
    run_ms(29000);
    CHECK(!saw(FROST_LMP_EV_PAIRING_FAILED));
    run_ms(1500);
    CHECK(event_value(FROST_LMP_EV_PAIRING_FAILED) == FROST_ERR_RESPONSE_TIMEOUT);
    p = expect(OP_DETACH, 0);
    CHECK(p.b[1] == FROST_ERR_RESPONSE_TIMEOUT && (p.b[0] & 1));
    run_ms(200);                                         /* no baseband acknowledgment: drop after 6 * Tpoll */
    CHECK(event_value(FROST_LMP_EV_DROP_LINK) == FROST_ERR_RESPONSE_TIMEOUT);
    pedal_secrets_clear();
    /* the pedal's own challenge goes unanswered */
    frost_lmp_link_down(&L, 0x22); run_ms(3);
    rnd_bytes(phone_key, 16); phone_has_key = 1;
    memcpy(pedal_store_addr, PHONE_ADDR, 6); memcpy(pedal_store_key, phone_key, 16); pedal_has_key = 1;
    pedal_init(0, 0);
    connect();
    CHECK(phone_authenticates());
    p = expect(OP_AU_RAND, 0);
    run_ms(30100);
    p = expect(OP_DETACH, 0);
    CHECK(p.b[1] == FROST_ERR_RESPONSE_TIMEOUT);
    frost_lmp_acked(&L, p.b, p.len);                     /* acknowledged: drop after 3 * Tpoll */
    run_ms(90);
    CHECK(event_value(FROST_LMP_EV_DROP_LINK) == FROST_ERR_RESPONSE_TIMEOUT);
    printf("ok\n");
}

static void s_bad_peer_key(void)
{
    pdu p;
    pedal_init(0, 0);
    connect();
    frost_lmp_allow_pairing(&L, 1);
    CHECK(pair(PH_BAD_KEY, 0) == -1);
    CHECK(event_value(FROST_LMP_EV_PAIRING_FAILED) == FROST_ERR_AUTH_FAILURE);
    pedal_secrets_clear();
    tx_ext(0, EX_IO_CAP_REQ, (const uint8_t[]){1, 0, 5}, 3);                    /* straight away: repeated attempts */
    expect_rejected_ext(127, EX_IO_CAP_REQ, FROST_ERR_REPEATED_ATTEMPTS);
    run_ms(1100);
    CHECK(pair(PH_FULL, 0) == 0);                                              /* after the wait */
    (void)p;
    printf("ok\n");
}

static void s_bad_checks(void)
{
    pedal_init(0, 0);
    connect();
    frost_lmp_allow_pairing(&L, 1);
    CHECK(pair(PH_BAD_EA, 0) == -1);                     /* the phone's check value is wrong */
    CHECK(event_value(FROST_LMP_EV_PAIRING_FAILED) == FROST_ERR_AUTH_FAILURE && !pedal_has_key);
    pedal_secrets_clear();
    run_ms(1100);
    event_count = 0;
    CHECK(pair(PH_REJECT_EB, 0) == -1);                  /* the phone refuses the pedal's check value */
    run_ms(2);
    CHECK(saw(FROST_LMP_EV_PAIRING_FAILED) && !pedal_has_key);
    pedal_secrets_clear();
    event_count = 0;
    run_ms(2100);                                        /* the second failure doubles the wait */
    CHECK(pair(PH_REJECT_CB, 0) == -1);                  /* the phone says the commitment is wrong */
    run_ms(2);
    CHECK(saw(FROST_LMP_EV_PAIRING_FAILED) && !pedal_has_key);
    pedal_secrets_clear();
    tx_ext(0, EX_NUMERIC_COMPARISON_FAILED, 0, 0);       /* not pairing: ignored */
    expect_silence(10);
    printf("ok\n");
}

static void s_key_size(void)
{
    pdu p;
    uint8_t s;
    pedal_init(0, 0);
    full_first_pairing();
    tx_op(0, OP_ENC_MODE_REQ, (const uint8_t[]){0}, 1); expect_accepted(OP_ENC_MODE_REQ);
    tx_op(0, OP_STOP_ENC_REQ, 0, 0); expect_accepted(OP_STOP_ENC_REQ);
    tx_op(0, OP_ENC_MODE_REQ, (const uint8_t[]){1}, 1); expect_accepted(OP_ENC_MODE_REQ);
    s = 6;
    tx_op(0, OP_ENC_KEY_SIZE_REQ, &s, 1);
    expect_rejected(OP_ENC_KEY_SIZE_REQ, FROST_ERR_UNSUPPORTED_PARAMETER);     /* 6 octets: too short */
    tx_op(0, OP_START_ENC_REQ, (const uint8_t[16]){0}, 16);
    expect_rejected(OP_START_ENC_REQ, FROST_ERR_PDU_NOT_ALLOWED);
    tx_op(0, OP_ENC_MODE_REQ, (const uint8_t[]){2}, 1); expect_accepted(OP_ENC_MODE_REQ);   /* 2 reads as 1 */
    s = 20;
    tx_op(0, OP_ENC_KEY_SIZE_REQ, &s, 1);
    p = expect(OP_ENC_KEY_SIZE_REQ, 0);                                        /* the pedal proposes its maximum */
    CHECK(p.b[1] == 16);
    tx_op(0, OP_ACCEPTED, (const uint8_t[]){OP_ENC_KEY_SIZE_REQ}, 1);
    tx_op(0, OP_START_ENC_REQ, (const uint8_t[16]){3}, 16);
    expect_accepted(OP_START_ENC_REQ);
    CHECK(last_crypt.on && last_crypt.key_size == 16);
    /* a pedal configured for at least 10 octets */
    frost_lmp_link_down(&L, 0x13); run_ms(3);
    pedal_init(0, 10);
    connect();
    CHECK(phone_authenticates());
    phone_answers_pedal(1);
    tx_op(0, OP_ENC_MODE_REQ, (const uint8_t[]){1}, 1); expect_accepted(OP_ENC_MODE_REQ);
    s = 8;
    tx_op(0, OP_ENC_KEY_SIZE_REQ, &s, 1);
    expect_rejected(OP_ENC_KEY_SIZE_REQ, FROST_ERR_UNSUPPORTED_PARAMETER);
    tx_op(0, OP_ENC_MODE_REQ, (const uint8_t[]){1}, 1); expect_accepted(OP_ENC_MODE_REQ);
    s = 7;                                                                     /* the minimum anywhere */
    pedal_init(0, 3);
    CHECK(L.cfg.min_key_size == 7);
    printf("ok\n");
}

static void s_collisions(void)
{
    pdu p;
    uint8_t r[16];
    pedal_init(0, 0);
    full_first_pairing();
    frost_lmp_link_down(&L, 0x13); run_ms(3);
    pedal_init(0, 0);
    connect();
    CHECK(phone_authenticates());
    /* the pedal sends its challenge while the Central starts encryption: the Central rejects the pedal's */
    p = expect(OP_AU_RAND, 0);
    CHECK(p.b[0] & 1);
    tx_op(0, OP_ENC_MODE_REQ, (const uint8_t[]){1}, 1);
    expect_accepted(OP_ENC_MODE_REQ);
    tx_op(1, OP_NOT_ACCEPTED, (const uint8_t[]){OP_AU_RAND, FROST_ERR_DIFFERENT_COLLISION}, 2);
    tx_op(0, OP_ENC_KEY_SIZE_REQ, (const uint8_t[]){16}, 1);
    expect_accepted(OP_ENC_KEY_SIZE_REQ);
    rnd_bytes(r, 16);
    tx_op(0, OP_START_ENC_REQ, r, 16);
    expect_accepted(OP_START_ENC_REQ);
    CHECK(last_crypt.on);
    phone_answers_pedal(1);                              /* the pedal tries again once encryption runs */
    CHECK(saw(FROST_LMP_EV_CENTRAL_VERIFIED));
    /* both challenge at once: the Central rejects the pedal's and the pedal answers the Central first */
    frost_lmp_link_down(&L, 0x13); run_ms(3);
    pedal_init(0, 0);
    connect();
    CHECK(phone_authenticates());
    p = expect(OP_AU_RAND, 0);
    rnd_bytes(r, 16);
    tx_op(0, OP_AU_RAND, r, 16);
    expect(OP_SRES, 0);
    tx_op(1, OP_NOT_ACCEPTED, (const uint8_t[]){OP_AU_RAND, FROST_ERR_TRANSACTION_COLLISION}, 2);
    phone_answers_pedal(1);
    CHECK(saw(FROST_LMP_EV_CENTRAL_VERIFIED));
    /* the Central's wrong answer ends the link */
    frost_lmp_link_down(&L, 0x13); run_ms(3);
    pedal_init(0, 0);
    connect();
    CHECK(phone_authenticates());
    p = expect(OP_AU_RAND, 0);
    tx_op(1, OP_SRES, (const uint8_t[]){1, 2, 3, 4}, 4);
    p = expect(OP_DETACH, 0);
    CHECK(p.b[1] == FROST_ERR_AUTH_FAILURE && saw(FROST_LMP_EV_AUTH_FAILED));
    printf("ok\n");
}

/* random PDUs: nothing may break memory, and the link may not stay stuck */
static void s_fuzz(void)
{
    unsigned n, i;
    pedal_init(0, 0);
    connect();
    frost_lmp_allow_pairing(&L, 1);
    for (n = 0; n < 30000; n++) {
        uint8_t b[17];
        unsigned len = rnd() % 18, pick = rnd() % 10;
        for (i = 0; i < len; i++) b[i] = (uint8_t)rnd();
        if (len && pick < 7) {                           /* mostly real opcodes, with any length */
            const pdu_info *pi = &pdu_table[rnd() % (sizeof pdu_table / sizeof pdu_table[0])];
            b[0] = (uint8_t)(pi->op << 1 | (rnd() & 1));
            if (pi->op == OP_ESCAPE && len > 1) b[1] = pi->ext;
            if (rnd() % 3 == 0 && len < pi->len) len = pi->len;
        }
        frost_lmp_rx(&L, b, (uint8_t)len);
        if (rnd() % 50 == 0) frost_lmp_acked(&L, b, (uint8_t)len);
        if (rnd() % 3000 == 0) { frost_lmp_link_down(&L, 8); frost_lmp_link_up(&L, PHONE_ADDR, rnd(), (uint16_t)rnd()); }
        run_ms(rnd() % 4);
        if (rnd() % 500 == 0) run_ms(rnd() % 35000);
        air_tail = air_head;                             /* the phone ignores answers */
    }
    run_ms(31000);
    CHECK(L.wait_deadline == 0 || !time_reached(now_ms, L.wait_deadline));
    CHECK(L.ssp == SSP_IDLE || (L.flags & (F_DETACHING | F_DETACH_RCVD)) || !L.up);
    frost_lmp_link_down(&L, 8); run_ms(3);
    pedal_secrets_clear();
    air_tail = air_head; event_count = 0;
    pedal_has_key = 0;
    full_first_pairing();                                /* and it still pairs */
    printf("ok\n");
}

/* random PDUs in the middle of a pairing or an encryption setup */
static void random_pdu(void)
{
    uint8_t b[17];
    const pdu_info *pi = &pdu_table[rnd() % (sizeof pdu_table / sizeof pdu_table[0])];
    unsigned len = rnd() % 4 ? pi->len : rnd() % 18, i;
    for (i = 0; i < len; i++) b[i] = (uint8_t)rnd();
    if (len) b[0] = (uint8_t)(pi->op << 1 | (rnd() & 1));
    if (len > 1 && pi->op == OP_ESCAPE) b[1] = pi->ext;
    frost_lmp_rx(&L, b, (uint8_t)len);
    run_ms(1 + rnd() % 3);
}

static void s_fuzz_mid(void)
{
    unsigned round, k;
    for (round = 0; round < 40; round++) {
        pedal_init(rnd() % 2 ? 0 : 400, 0);
        pedal_has_key = 0;
        connect();
        frost_lmp_allow_pairing(&L, 1);
        if (round % 4 == 3) {
            CHECK(pair(PH_FULL, 0) == 0);
            CHECK(phone_authenticates());
            tx_op(0, OP_ENC_MODE_REQ, (const uint8_t[]){1}, 1);
        } else {
            CHECK(pair(PH_FULL, 1 + (int)(rnd() % 13)) > 0);
        }
        for (k = 0; k < 60; k++) random_pdu();
        air_tail = air_head;
        run_ms(31000);
        CHECK(L.ssp == SSP_IDLE || (L.flags & (F_DETACHING | F_DETACH_RCVD)));
        CHECK(!busy_waiting(&L) || (L.flags & (F_DETACHING | F_DETACH_RCVD)));
        frost_lmp_link_down(&L, 8); run_ms(3);
        pedal_secrets_clear();
        air_tail = air_head; event_count = 0;
        run_ms(70000);                                   /* past any repeated-attempts wait */
        full_first_pairing();
    }
    printf("ok\n");
}

static void s_no_classification(void) { class_given = 0; s_link_basics(); }

int main(int argc, char **argv)
{
    static const struct { const char *name; void (*run)(void); } list[] = {
        {"link_basics", s_link_basics}, {"no_classification", s_no_classification}, {"refusals", s_refusals}, {"preferred_rate", s_preferred_rate}, {"short_and_long", s_short_and_long},
        {"first_pairing", s_first_pairing}, {"ecc_limit", s_ecc_limit}, {"reconnect", s_reconnect},
        {"pedal_lost_key", s_pedal_lost_key}, {"phone_lost_key", s_phone_lost_key},
        {"drop_at_every_step", s_drop_at_every_step}, {"repeats", s_repeats}, {"not_now", s_not_now},
        {"timeouts", s_timeouts}, {"bad_peer_key", s_bad_peer_key}, {"bad_checks", s_bad_checks},
        {"key_size", s_key_size}, {"collisions", s_collisions}, {"fuzz", s_fuzz},
        {"fuzz_mid", s_fuzz_mid}};
    unsigned i;
    if (argc < 2) return 2;
    rng_state = argc > 2 ? strtoull(argv[2], 0, 10) * 2654435761u + 1 : 88172645463325252ull;
    now_ms = 1000;
    for (i = 0; i < sizeof list / sizeof list[0]; i++)
        if (!strcmp(argv[1], list[i].name)) { scenario = list[i].name; list[i].run(); return 0; }
    printf("FAIL unknown scenario %s\n", argv[1]);
    return 1;
}
