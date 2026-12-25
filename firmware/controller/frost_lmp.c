/* Link manager, Peripheral side, with Secure Simple Pairing: see frost_lmp.h.
 * Section numbers refer to the Bluetooth Core Specification v5.4. */
#include "frost_lmp.h"
typedef int frost_lmp_translation_unit;   /* keeps the file a valid C unit when the option is off */
#if defined(FROST_BT_OWN) || defined(FROST_LMP_HOST)
#include <stddef.h>
#include <string.h>

/* ---------------------------------------------------------------- opcodes (Part C 5.1) */
enum {
    OP_NAME_REQ = 1, OP_NAME_RES = 2, OP_ACCEPTED = 3, OP_NOT_ACCEPTED = 4, OP_CLKOFFSET_REQ = 5,
    OP_CLKOFFSET_RES = 6, OP_DETACH = 7, OP_IN_RAND = 8, OP_COMB_KEY = 9, OP_UNIT_KEY = 10, OP_AU_RAND = 11,
    OP_SRES = 12, OP_TEMP_RAND = 13, OP_TEMP_KEY = 14, OP_ENC_MODE_REQ = 15, OP_ENC_KEY_SIZE_REQ = 16,
    OP_START_ENC_REQ = 17, OP_STOP_ENC_REQ = 18, OP_SWITCH_REQ = 19, OP_HOLD = 20, OP_HOLD_REQ = 21,
    OP_SNIFF_REQ = 23, OP_UNSNIFF_REQ = 24, OP_INCR_POWER_REQ = 31, OP_DECR_POWER_REQ = 32, OP_MAX_POWER = 33,
    OP_MIN_POWER = 34, OP_AUTO_RATE = 35, OP_PREFERRED_RATE = 36, OP_VERSION_REQ = 37, OP_VERSION_RES = 38,
    OP_FEATURES_REQ = 39, OP_FEATURES_RES = 40, OP_QOS = 41, OP_QOS_REQ = 42, OP_SCO_LINK_REQ = 43,
    OP_REMOVE_SCO_LINK_REQ = 44, OP_MAX_SLOT = 45, OP_MAX_SLOT_REQ = 46, OP_TIMING_ACCURACY_REQ = 47,
    OP_TIMING_ACCURACY_RES = 48, OP_SETUP_COMPLETE = 49, OP_USE_SEMI_PERMANENT_KEY = 50, OP_HOST_CONNECTION_REQ = 51,
    OP_SLOT_OFFSET = 52, OP_PAGE_MODE_REQ = 53, OP_PAGE_SCAN_MODE_REQ = 54, OP_SUPERVISION_TIMEOUT = 55,
    OP_TEST_ACTIVATE = 56, OP_TEST_CONTROL = 57, OP_KEY_SIZE_MASK_REQ = 58, OP_KEY_SIZE_MASK_RES = 59,
    OP_SET_AFH = 60, OP_ENCAP_HEADER = 61, OP_ENCAP_PAYLOAD = 62, OP_SP_CONFIRM = 63, OP_SP_NUMBER = 64,
    OP_DHKEY_CHECK = 65, OP_PAUSE_ENC_AES_REQ = 66, OP_ESCAPE = 127
};
enum {
    EX_ACCEPTED = 1, EX_NOT_ACCEPTED = 2, EX_FEATURES_REQ = 3, EX_FEATURES_RES = 4, EX_CLK_ADJ = 5,
    EX_CLK_ADJ_ACK = 6, EX_CLK_ADJ_REQ = 7, EX_PACKET_TYPE_TABLE_REQ = 11, EX_ESCO_LINK_REQ = 12,
    EX_REMOVE_ESCO_LINK_REQ = 13, EX_CHANNEL_CLASSIFICATION_REQ = 16, EX_CHANNEL_CLASSIFICATION = 17,
    EX_SNIFF_SUBRATING_REQ = 21, EX_SNIFF_SUBRATING_RES = 22, EX_PAUSE_ENC_REQ = 23, EX_RESUME_ENC_REQ = 24,
    EX_IO_CAP_REQ = 25, EX_IO_CAP_RES = 26, EX_NUMERIC_COMPARISON_FAILED = 27, EX_PASSKEY_FAILED = 28,
    EX_OOB_FAILED = 29, EX_KEYPRESS_NOTIFICATION = 30, EX_POWER_CONTROL_REQ = 31, EX_POWER_CONTROL_RES = 32,
    EX_PING_REQ = 33, EX_PING_RES = 34, EX_SAM_SET_TYPE0 = 35, EX_SAM_DEFINE_MAP = 36, EX_SAM_SWITCH = 37
};

/* Every PDU of Table 5.1 with its length (opcode bytes included).
 * R: a request that gets a reply, so refusing it means LMP_NOT_ACCEPTED(_EXT).
 * P: only the Peripheral sends it (Table 5.1 "C <- P"): a Central sending it is not allowed.
 * U, N, C, K, T: always refused, when it wants an answer, with the code in refusal[]:
 * U a procedure the pedal does not declare (Part C 2.5), N PIN pairing, C a combination
 * key change, K a unit key, T test mode (off). */
#define R 1u
#define P 2u
#define U (1u << 2)
#define N (2u << 2)
#define C (3u << 2)
#define K (4u << 2)
#define T (5u << 2)
typedef struct { uint8_t op, ext, len, flags; } pdu_info;
static const pdu_info pdu_table[] = {
    {OP_NAME_REQ,0,2,R},{OP_NAME_RES,0,17,0},{OP_ACCEPTED,0,2,0},{OP_NOT_ACCEPTED,0,3,0},{OP_CLKOFFSET_REQ,0,1,R},
    {OP_CLKOFFSET_RES,0,3,P},{OP_DETACH,0,2,0},{OP_IN_RAND,0,17,R|N},{OP_COMB_KEY,0,17,R|C},{OP_UNIT_KEY,0,17,R|K},
    {OP_AU_RAND,0,17,R},{OP_SRES,0,5,0},{OP_TEMP_RAND,0,17,U},{OP_TEMP_KEY,0,17,U},{OP_ENC_MODE_REQ,0,2,R},
    {OP_ENC_KEY_SIZE_REQ,0,2,R},{OP_START_ENC_REQ,0,17,R},{OP_STOP_ENC_REQ,0,1,R},{OP_SWITCH_REQ,0,5,R|U},
    {OP_HOLD,0,7,U},{OP_HOLD_REQ,0,7,R|U},{OP_SNIFF_REQ,0,10,R|U},{OP_UNSNIFF_REQ,0,1,R|U},{OP_INCR_POWER_REQ,0,2,R},
    {OP_DECR_POWER_REQ,0,2,R},{OP_MAX_POWER,0,1,0},{OP_MIN_POWER,0,1,0},{OP_AUTO_RATE,0,1,0},{OP_PREFERRED_RATE,0,2,U},
    {OP_VERSION_REQ,0,6,R},{OP_VERSION_RES,0,6,0},{OP_FEATURES_REQ,0,9,R},{OP_FEATURES_RES,0,9,0},{OP_QOS,0,4,0},
    {OP_QOS_REQ,0,4,R},{OP_SCO_LINK_REQ,0,7,R|U},{OP_REMOVE_SCO_LINK_REQ,0,3,R|U},{OP_MAX_SLOT,0,2,0},
    {OP_MAX_SLOT_REQ,0,2,R},{OP_TIMING_ACCURACY_REQ,0,1,R},{OP_TIMING_ACCURACY_RES,0,3,0},{OP_SETUP_COMPLETE,0,1,0},
    {OP_USE_SEMI_PERMANENT_KEY,0,1,R|U},{OP_HOST_CONNECTION_REQ,0,1,R},{OP_SLOT_OFFSET,0,9,U},{OP_PAGE_MODE_REQ,0,3,R|U},
    {OP_PAGE_SCAN_MODE_REQ,0,3,R|U},{OP_SUPERVISION_TIMEOUT,0,3,0},{OP_TEST_ACTIVATE,0,1,R|T},{OP_TEST_CONTROL,0,10,R|T},
    {OP_KEY_SIZE_MASK_REQ,0,1,R|U},{OP_KEY_SIZE_MASK_RES,0,3,P},{OP_SET_AFH,0,16,0},{OP_ENCAP_HEADER,0,4,R},
    {OP_ENCAP_PAYLOAD,0,17,R},{OP_SP_CONFIRM,0,17,R},{OP_SP_NUMBER,0,17,R},{OP_DHKEY_CHECK,0,17,R},
    {OP_PAUSE_ENC_AES_REQ,0,17,R|U},
    {OP_ESCAPE,EX_ACCEPTED,4,0},{OP_ESCAPE,EX_NOT_ACCEPTED,5,0},{OP_ESCAPE,EX_FEATURES_REQ,12,R},
    {OP_ESCAPE,EX_FEATURES_RES,12,0},{OP_ESCAPE,EX_CLK_ADJ,15,U},{OP_ESCAPE,EX_CLK_ADJ_ACK,3,P},
    {OP_ESCAPE,EX_CLK_ADJ_REQ,6,P},{OP_ESCAPE,EX_PACKET_TYPE_TABLE_REQ,3,R},{OP_ESCAPE,EX_ESCO_LINK_REQ,16,R|U},
    {OP_ESCAPE,EX_REMOVE_ESCO_LINK_REQ,4,R|U},{OP_ESCAPE,EX_CHANNEL_CLASSIFICATION_REQ,7,R},
    {OP_ESCAPE,EX_CHANNEL_CLASSIFICATION,12,P},{OP_ESCAPE,EX_SNIFF_SUBRATING_REQ,9,R|U},
    {OP_ESCAPE,EX_SNIFF_SUBRATING_RES,9,0},{OP_ESCAPE,EX_PAUSE_ENC_REQ,2,R|U},{OP_ESCAPE,EX_RESUME_ENC_REQ,2,P},
    {OP_ESCAPE,EX_IO_CAP_REQ,5,R},{OP_ESCAPE,EX_IO_CAP_RES,5,0},{OP_ESCAPE,EX_NUMERIC_COMPARISON_FAILED,2,0},
    {OP_ESCAPE,EX_PASSKEY_FAILED,2,0},{OP_ESCAPE,EX_OOB_FAILED,2,0},{OP_ESCAPE,EX_KEYPRESS_NOTIFICATION,3,U},
    {OP_ESCAPE,EX_POWER_CONTROL_REQ,3,R|U},{OP_ESCAPE,EX_POWER_CONTROL_RES,3,0},{OP_ESCAPE,EX_PING_REQ,2,R|U},
    {OP_ESCAPE,EX_PING_RES,2,0},{OP_ESCAPE,EX_SAM_SET_TYPE0,17,R|U},{OP_ESCAPE,EX_SAM_DEFINE_MAP,17,R|U},
    {OP_ESCAPE,EX_SAM_SWITCH,9,R|U}};
#undef R
#undef P
#undef U
#undef N
#undef C
#undef K
#undef T
static const uint8_t refusal[6] = {0, FROST_ERR_UNSUPPORTED_FEATURE, FROST_ERR_PAIRING_NOT_ALLOWED,
                                    FROST_ERR_LINK_KEY_CANNOT_CHANGE, FROST_ERR_UNIT_KEY, FROST_ERR_PDU_NOT_ALLOWED};

static const pdu_info *pdu_lookup(uint8_t op, uint8_t ext)
{
    unsigned i;
    for (i = 0; i < sizeof pdu_table / sizeof pdu_table[0]; i++)
        if (pdu_table[i].op == op && (op != OP_ESCAPE || pdu_table[i].ext == ext)) return &pdu_table[i];
    return 0;
}

/* ---------------------------------------------------------------- state */
enum { K_RX = 1, K_ACK, K_UP, K_DOWN };
enum { F_HOSTCONN = 1, F_SETUP_SENT = 2, F_SETUP_RCVD = 4, F_CONNECTED = 8, F_ACO = 16, F_DETACHING = 32, F_DETACH_RCVD = 64 };
enum { KEY_UNKNOWN = 0, KEY_HAVE, KEY_NONE };
enum { OWN_NONE = 0, OWN_WANT, OWN_SENT, OWN_DONE };
enum { ENC_OFF = 0, ENC_MODE_OK, ENC_SIZE_PROPOSED, ENC_SIZE_OK, ENC_ON, ENC_STOP_OK };
enum { SSP_IDLE = 0, SSP_PEER_HEADER, SSP_PEER_PAYLOAD, SSP_PEER_CHECK, SSP_OWN_HEADER, SSP_OWN_HEADER_ACK, SSP_OWN_PAYLOAD_ACK,
       SSP_WAIT_NA, SSP_WAIT_NB_ACK, SSP_WAIT_EA, SSP_WAIT_EB_ACK };
enum { ECC_NONE = 0, ECC_KEYGEN, ECC_DH };
#define IO_NO_INPUT_NO_OUTPUT 3u
static const char default_name[] = "Frost Audio";
static const uint8_t key_id_btlk[4] = {0x62, 0x74, 0x6c, 0x6b};

/* The interrupt side fills a slot, then moves head; a compiler barrier keeps that order
 * (one core, no cache coherency to manage). */
#if defined(__GNUC__) || defined(__clang__)
#define FROST_BARRIER() __asm__ __volatile__("" ::: "memory")
#else
#define FROST_BARRIER() ((void)0)
#endif
/* small helpers called from many places: one copy is smaller than an inlined copy each */
#if defined(__GNUC__) || defined(__clang__)
#define LMP_ONE_COPY __attribute__((noinline))
#else
#define LMP_ONE_COPY
#endif

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void reverse(uint8_t *dst, const uint8_t *src, unsigned n) { unsigned i; for (i = 0; i < n; i++) dst[i] = src[n - 1 - i]; }
static int time_reached(uint32_t now, uint32_t t) { return t && (int32_t)(now - t) >= 0; }
static LMP_ONE_COPY uint32_t deadline(uint32_t now, uint32_t ms) { uint32_t t = now + ms; return t ? t : 1u; }

/* constant-time compare */
static int same(const uint8_t *a, const uint8_t *b, unsigned n)
{
    uint8_t d = 0;
    unsigned i;
    for (i = 0; i < n; i++) d |= (uint8_t)(a[i] ^ b[i]);
    return d == 0;
}

static LMP_ONE_COPY void notify(frost_lmp *l, int ev, uint32_t v) { if (l->ops.event) l->ops.event(l->ops.ctx, ev, v); }

static LMP_ONE_COPY uint32_t tpoll_ms(const frost_lmp *l)
{
    uint32_t ms = (uint32_t)l->poll_slots * 5u / 8u;    /* 625 us slots */
    return ms ? ms : 1u;
}

/* ---------------------------------------------------------------- features (Part C 3.3) */
static int takes_edr(const frost_lmp *l) { return l->cfg.edr && l->ops.set_packet_table; }
static void features_page(const frost_lmp *l, unsigned page, uint8_t f[8])
{
    memset(f, 0, 8);
    if (page == 0) {
        if (l->cfg.max_slots >= 3) f[0] |= 0x01;      /* 3-slot packets */
        if (l->cfg.max_slots >= 5) f[0] |= 0x02;      /* 5-slot packets */
        if (takes_edr(l)) {
            f[3] |= 0x02;                             /* EDR ACL 2 Mb/s (bit 25) */
            if (l->cfg.max_slots >= 3) f[4] |= 0x80;  /* 3-slot EDR packets (39) */
            if (l->cfg.max_slots >= 5) f[5] |= 0x01;  /* 5-slot EDR packets (40) */
        }
        if (l->cfg.rate) f[1] |= 0x04;                /* channel quality driven data rate (bit 10) */
        f[0] |= 0x04 | 0x10;                          /* encryption, timing accuracy */
        if (l->ops.set_afh) f[4] |= 0x08;             /* AFH capable Peripheral (bit 35) */
        if (l->ops.set_afh && l->ops.classify) f[4] |= 0x10;   /* AFH classification Peripheral (bit 36) */
        f[6] |= 0x08 | 0x10;                          /* SSP controller (51), encapsulated PDU (52) */
        f[7] |= 0x80;                                 /* extended features (63) */
    } else if (page == 1) {
        f[0] |= 0x01;                                 /* SSP host support (64) */
    }                                                 /* page 2: no Secure Connections, no ping */
}
#define MAX_FEATURE_PAGE 1u
#define RATE_AFTER_MS 2000u                           /* after the pairing and the cipher */

/* ---------------------------------------------------------------- output queue */
static int tx_free(const frost_lmp *l) { return FROST_LMP_TX_SLOTS - l->tx_count; }

static void tx_flush(frost_lmp *l)
{
    while (l->tx_count) {
        uint8_t *p = l->tx[l->tx_head];
        if (!l->ops.send || !l->ops.send(l->ops.ctx, p, l->tx_len[l->tx_head])) return;
        frost_ssp_wipe(p, FROST_LMP_MAX_PDU);
        l->tx_head = (uint8_t)((l->tx_head + 1) % FROST_LMP_TX_SLOTS);
        l->tx_count--;
    }
}

/* what send_pdu takes: the first PDU octet (opcode, transaction ID) and the extended opcode */
#define PDU(tid, op) ((unsigned)(op) << 1 | ((tid) & 1u))
#define PDU_EXT(tid, ext) ((unsigned)(ext) << 8 | PDU(tid, OP_ESCAPE))
static void send_pdu(frost_lmp *l, unsigned pdu, const uint8_t *param, unsigned n)
{
    unsigned at, k;
    uint8_t *p;
    if (!l->up || l->tx_count == FROST_LMP_TX_SLOTS) return;   /* poll keeps two slots free per input */
    at = (l->tx_head + l->tx_count) % FROST_LMP_TX_SLOTS;
    p = l->tx[at];
    k = 0;
    p[k++] = (uint8_t)pdu;
    if ((pdu >> 1 & 0x7fu) == OP_ESCAPE) p[k++] = (uint8_t)(pdu >> 8);
    if (n) memcpy(p + k, param, n);
    l->tx_len[at] = (uint8_t)(k + n);
    l->tx_count++;
}

/* LMP_ACCEPTED(_EXT) when err is ACK, else LMP_NOT_ACCEPTED(_EXT) with err. Handlers return
 * 0 (answered already, or nothing to answer), ACK or an error code, and handle_pdu answers. */
#define ACK 1u
static void answer(frost_lmp *l, uint8_t tid, uint8_t op, uint8_t ext, uint8_t err)
{
    uint8_t q[3];
    int esc = op >= 124;
    unsigned n = esc ? 2u : 1u;
    q[0] = op; q[1] = ext;
    if (err != ACK) q[n++] = err;
    send_pdu(l, esc ? PDU_EXT(tid, err == ACK ? EX_ACCEPTED : EX_NOT_ACCEPTED) : PDU(tid, err == ACK ? OP_ACCEPTED : OP_NOT_ACCEPTED), q, n);
}
#define accept(l, tid, op, ext) answer(l, tid, op, ext, ACK)
#define reject(l, tid, op, ext, err) answer(l, tid, op, ext, err)

/* ---------------------------------------------------------------- link life */
/* the pairing work areas, the nonces, keys and the held PDU; ssp = SSP_IDLE, ecc_task = ECC_NONE */
static LMP_ONE_COPY void wipe_pairing(frost_lmp *l) { frost_ssp_wipe(&l->ssp, sizeof *l - offsetof(frost_lmp, ssp)); }

/* the output queue, link key, ACO, challenge, flags and every procedure back to idle (all 0) */
static void link_reset(frost_lmp *l)
{
    frost_ssp_wipe(&l->wait_deadline, sizeof *l - offsetof(frost_lmp, wait_deadline));
    l->own_auth_tid = 1;                       /* the pedal's own challenge is its own transaction */
    l->max_slots_tx = l->max_slots_rx = 1;     /* Part C 4.1.10: 1 slot after a new connection */
    l->poll_slots = 40;                        /* Part C 5.4 default */
}

static void encryption_off(frost_lmp *l)
{
    frost_lmp_crypt c;
    memset(&c, 0, sizeof c);
    memcpy(c.central_addr, l->peer, 6);
    if (l->ops.set_encryption) l->ops.set_encryption(l->ops.ctx, &c);
}

static void drop_link(frost_lmp *l, uint8_t reason)
{
    if (!l->up) return;
    notify(l, FROST_LMP_EV_DROP_LINK, reason);
    l->drop_at = 0;
    l->wait_deadline = 0;
}

static void detach(frost_lmp *l, uint8_t reason)
{
    uint8_t e = reason;
    if (!l->up || (l->flags & (F_DETACHING | F_DETACH_RCVD))) return;
    wipe_pairing(l);
    l->own_auth = OWN_DONE;
    send_pdu(l, PDU(1, OP_DETACH), &e, 1);
    l->flags |= F_DETACHING;
    l->wait_deadline = 0;
    l->drop_at = deadline(l->now, 6u * tpoll_ms(l));   /* Part C 4.1.2: drop if no acknowledgment */
    l->drop_reason = reason;
}

/* the waiting side of a transaction: Part C 2.4.1 */
static LMP_ONE_COPY void arm_wait(frost_lmp *l) { l->wait_deadline = deadline(l->now, FROST_LMP_RESPONSE_TIMEOUT_MS); }

static int busy_waiting(const frost_lmp *l)
{
    return l->ssp != SSP_IDLE || l->own_auth == OWN_SENT || l->enc == ENC_MODE_OK || l->enc == ENC_SIZE_PROPOSED
        || l->enc == ENC_SIZE_OK || l->enc == ENC_STOP_OK;
}

static LMP_ONE_COPY void settle_wait(frost_lmp *l) { if (!busy_waiting(l)) l->wait_deadline = 0; }

/* repeated attempts (Part H 5.1): a waiting interval that doubles with each failure */
static void note_failure(frost_lmp *l)
{
    uint32_t wait;
    if (!same(l->backoff_peer, l->peer, 6)) { memcpy(l->backoff_peer, l->peer, 6); l->backoff_fails = 0; }
    if (l->backoff_fails < 7) l->backoff_fails++;
    wait = 1000u << (l->backoff_fails - 1);          /* 1 s .. 64 s */
    l->backoff_until = deadline(l->now, wait);
    l->backoff_mark = l->now;
}

static int backing_off(frost_lmp *l)
{
    if (!l->backoff_fails || !same(l->backoff_peer, l->peer, 6)) return 0;
    if ((uint32_t)(l->now - l->backoff_mark) > 300000u) { l->backoff_fails = 0; return 0; }   /* forgotten after 5 min */
    return !time_reached(l->now, l->backoff_until);
}

/* ---------------------------------------------------------------- keys */
static int have_key(frost_lmp *l)
{
    if (l->key_state == KEY_UNKNOWN) {
        if (l->ops.key_find && l->ops.key_find(l->ops.ctx, l->peer, l->key)) l->key_state = KEY_HAVE;
        else { frost_ssp_wipe(l->key, sizeof l->key); l->key_state = KEY_NONE; }
    }
    return l->key_state == KEY_HAVE;
}

/* ---------------------------------------------------------------- Secure Simple Pairing (responder) */
static void ssp_fail(frost_lmp *l, uint8_t err, int counts)
{
    if (l->ssp == SSP_IDLE) return;
    wipe_pairing(l);
    if (counts) note_failure(l);
    notify(l, FROST_LMP_EV_PAIRING_FAILED, err);
    settle_wait(l);
}

static void random_bytes(frost_lmp *l, uint8_t *p, unsigned n)
{
    if (l->ops.random) l->ops.random(l->ops.ctx, p, (uint8_t)n);
    else memset(p, 0, n);
}

static void start_keygen(frost_lmp *l)
{
    unsigned tries;
    for (tries = 0; tries < 8; tries++) {              /* a uniform private key in [1, n-1] */
        random_bytes(l, l->priv, 24);
        if (frost_p192_private_ok(l->priv)) break;
    }
    if (!frost_p192_private_ok(l->priv)) { ssp_fail(l, FROST_ERR_AUTH_FAILURE, 0); return; }
    frost_ecc_start(&l->ecc, l->priv, frost_p192_gx, frost_p192_gy);
    l->ecc_task = ECC_KEYGEN;
}

/* A public key goes over the air as X then Y, each least significant octet first (Part C
 * 5.3); here it is X then Y, most significant first. Octet `at` on the air is this index. */
static unsigned pk_at(unsigned at) { return at < 24 ? 23 - at : 71 - at; }

/* the next 16 octets of our public key */
static void send_chunk(frost_lmp *l)
{
    uint8_t chunk[16];
    unsigned i;
    for (i = 0; i < 16; i++) chunk[i] = l->pk_own[pk_at(l->encap_count * 16u + i)];
    send_pdu(l, PDU(l->ssp_tid, OP_ENCAP_PAYLOAD), chunk, 16);
}

static void send_own_header(frost_lmp *l)
{
    static const uint8_t hdr[3] = {1, 1, 48};          /* P-192 public key */
    send_pdu(l, PDU(l->ssp_tid, OP_ENCAP_HEADER), hdr, 3);
    l->ssp = SSP_OWN_HEADER_ACK;
    arm_wait(l);
}

static void send_number(frost_lmp *l, uint8_t op, const uint8_t value_be[16])
{
    uint8_t w[16];
    reverse(w, value_be, 16);                          /* uint128, little-endian (Vol 1 Part E 2.9) */
    send_pdu(l, PDU(l->ssp_tid, op), w, 16);
}

/* the Central's and the pedal's BD_ADDR as f2 and f3 take them: most significant octet first */
static void addrs(const frost_lmp *l, uint8_t central[6], uint8_t pedal[6])
{
    reverse(central, l->peer, 6);
    reverse(pedal, l->cfg.local_addr, 6);
}

static void ssp_check_ea(frost_lmp *l, uint8_t tid, const uint8_t *value)
{
    static const uint8_t r0[16];                       /* r = 0 for Just Works */
    uint8_t e[16], io[3], a[6], b[6], d = 0;
    unsigned i;
    addrs(l, a, b);
    reverse(io, l->io_peer, 3);   /* IOcap = authentication requirements, OOB data present, IO capability (Part H 7.7.4) */
    frost_ssp_f3(l->dhkey, l->na, l->nb, r0, io, a, b, e);
    for (i = 0; i < 16; i++) d |= (uint8_t)(e[i] ^ value[15 - i]);   /* constant time; value is LSB first */
    if (d) {
        reject(l, tid, OP_DHKEY_CHECK, 0, FROST_ERR_AUTH_FAILURE);
        ssp_fail(l, FROST_ERR_AUTH_FAILURE, 1);
    } else {
        accept(l, tid, OP_DHKEY_CHECK, 0);
        reverse(io, l->io_own, 3);
        frost_ssp_f3(l->dhkey, l->nb, l->na, r0, io, b, a, e);
        send_number(l, OP_DHKEY_CHECK, e);
        l->ssp = SSP_WAIT_EB_ACK;
        arm_wait(l);
    }
    frost_ssp_wipe(e, sizeof e);
}

static void ssp_done(frost_lmp *l)
{
    uint8_t c[6], p[6], lk[16];
    int bond = l->ssp_bond;
    addrs(l, c, p);
    frost_ssp_f2(l->dhkey, l->na, l->nb, key_id_btlk, c, p, lk);   /* LK = f2(DHKey, Nc, Np, "btlk", C, P) */
    /* the link key is used by E1/E3 as an octet array: octet 0 is the least significant octet of f2's output */
    reverse(l->key, lk, 16);
    frost_ssp_wipe(lk, sizeof lk);
    l->key_state = KEY_HAVE;
    l->flags &= (uint8_t)~F_ACO;
    if (bond && l->ops.key_store) l->ops.key_store(l->ops.ctx, l->peer, l->key);
    l->own_auth_tid = l->ssp_tid;
    l->own_auth = OWN_NONE;                            /* mutual authentication follows the Central's challenge */
    l->own_auth_tries = 0;
    wipe_pairing(l);
    l->backoff_fails = 0;
    notify(l, FROST_LMP_EV_PAIRED, (uint32_t)bond);
    settle_wait(l);
}

/* ---------------------------------------------------------------- PDU handlers */
static void on_name_req(frost_lmp *l, uint8_t tid, const uint8_t *p)
{
    const char *name = l->cfg.name ? l->cfg.name : default_name;
    unsigned len = (unsigned)strlen(name), off = p[0], i;
    uint8_t q[16];
    if (len > 248) len = 248;
    q[0] = (uint8_t)off;
    q[1] = (uint8_t)len;
    for (i = 0; i < 14; i++) q[2 + i] = (uint8_t)(off + i < len ? name[off + i] : 0);
    send_pdu(l, PDU(tid, OP_NAME_RES), q, 16);
}

/* mode accepted, key size being agreed or agreed: no new authentication (Part C 4.2.5.1) */
static int enc_negotiating(const frost_lmp *l) { return l->enc >= ENC_MODE_OK && l->enc <= ENC_SIZE_OK; }

static uint8_t on_au_rand(frost_lmp *l, uint8_t tid, const uint8_t *rand)
{
    uint8_t sres[4];
    if (enc_negotiating(l) || l->ssp != SSP_IDLE) return FROST_ERR_PDU_NOT_ALLOWED;
    if (backing_off(l)) return FROST_ERR_REPEATED_ATTEMPTS;
    if (!have_key(l)) {                                                /* Part C 4.2.1.2 */
        notify(l, FROST_LMP_EV_KEY_MISSING, 0);
        return FROST_ERR_KEY_MISSING;
    }
    if (l->own_auth == OWN_SENT && !(tid & 1)) l->own_auth = OWN_WANT;   /* collision: the Central's goes first */
    frost_e1(l->key, rand, l->cfg.local_addr, sres, l->aco);           /* claimant: the pedal's BD_ADDR */
    l->flags |= F_ACO;
    send_pdu(l, PDU(tid, OP_SRES), sres, 4);
    frost_ssp_wipe(sres, sizeof sres);
    notify(l, FROST_LMP_EV_AUTH_ANSWERED, 0);
    if (l->own_auth == OWN_NONE) l->own_auth = OWN_WANT;               /* check the Central in turn */
    return 0;
}

static void send_own_au_rand(frost_lmp *l)
{
    random_bytes(l, l->au_rand, 16);
    l->own_auth_tries++;
    send_pdu(l, PDU(l->own_auth_tid, OP_AU_RAND), l->au_rand, 16);
    l->own_auth = OWN_SENT;
    arm_wait(l);
}

static void on_sres(frost_lmp *l, const uint8_t *sres)
{
    uint8_t want[4], aco[12];
    if (l->own_auth != OWN_SENT) return;                               /* not asked for: ignored (Part C 2.5) */
    frost_e1(l->key, l->au_rand, l->peer, want, aco);                  /* verifier: the Central's BD_ADDR */
    frost_ssp_wipe(l->au_rand, sizeof l->au_rand);
    l->own_auth = OWN_DONE;
    if (same(want, sres, 4)) {
        memcpy(l->aco, aco, 12);                                        /* the latest authentication's ACO */
        l->flags |= F_ACO;
        l->backoff_fails = 0;
        notify(l, FROST_LMP_EV_CENTRAL_VERIFIED, 0);
        settle_wait(l);
    } else {
        note_failure(l);
        notify(l, FROST_LMP_EV_AUTH_FAILED, 0);
        detach(l, FROST_ERR_AUTH_FAILURE);
    }
    frost_ssp_wipe(want, sizeof want);
    frost_ssp_wipe(aco, sizeof aco);
}

static uint8_t on_io_cap_req(frost_lmp *l, uint8_t tid, const uint8_t *p)
{
    if (!l->allow_pairing) return FROST_ERR_PAIRING_NOT_ALLOWED;
    if (backing_off(l)) return FROST_ERR_REPEATED_ATTEMPTS;
    if (l->ssp != SSP_IDLE || l->enc != ENC_OFF) return FROST_ERR_PDU_NOT_ALLOWED;
    if (l->own_auth == OWN_SENT) l->own_auth = OWN_WANT;              /* collision: the Central's goes first */
    if (p[0] > 3 || p[1] > 1 || p[2] > 5) return FROST_ERR_INVALID_PARAMETERS;
    if (p[1]) return FROST_ERR_PAIRING_NOT_ALLOWED;                    /* no OOB here */
    wipe_pairing(l);
    memcpy(l->io_peer, p, 3);
    l->io_own[0] = IO_NO_INPUT_NO_OUTPUT;
    l->io_own[1] = 0;                                                  /* no OOB data received */
    l->io_own[2] = (uint8_t)(p[2] & 0x06);                             /* same bonding, MITM not required */
    l->ssp_bond = (uint8_t)((p[2] & 0x06) != 0);
    l->ssp_tid = tid;
    send_pdu(l, PDU_EXT(tid, EX_IO_CAP_RES), l->io_own, 3);
    l->ssp = SSP_PEER_HEADER;
    random_bytes(l, l->nb, 16);
    start_keygen(l);
    arm_wait(l);
    notify(l, FROST_LMP_EV_PAIRING_STARTED, p[2]);
    return 0;
}

static uint8_t on_encap_header(frost_lmp *l, const uint8_t *p)
{
    if (l->ssp != SSP_PEER_HEADER) return FROST_ERR_PDU_NOT_ALLOWED;
    if (p[0] != 1 || p[1] != 1 || p[2] != 48) {
        /* P-256 (minor type 2) would go here with Secure Connections */
        ssp_fail(l, FROST_ERR_UNSUPPORTED_PARAMETER, 0);
        return FROST_ERR_UNSUPPORTED_PARAMETER;
    }
    l->encap_count = 0;
    l->ssp = SSP_PEER_PAYLOAD;
    arm_wait(l);
    return ACK;
}

static uint8_t on_encap_payload(frost_lmp *l, uint8_t tid, const uint8_t *p)
{
    unsigned i;
    if (l->ssp != SSP_PEER_PAYLOAD) return FROST_ERR_PDU_NOT_ALLOWED;
    for (i = 0; i < 16; i++) l->pk_peer[pk_at(l->encap_count * 16u + i)] = p[i];
    arm_wait(l);
    if (++l->encap_count < 3) return ACK;
    /* Part H 7.6: the key must be on the curve. The check runs in slices in poll; the
     * last payload is answered after it (Part C 4.1.12.1 lets the responder reject it). */
    frost_p192_check_start(&l->check, l->pk_peer, l->pk_peer + 24);
    l->ssp_tid_payload = tid;
    l->ssp = SSP_PEER_CHECK;
    return 0;
}

static void finish_peer_check(frost_lmp *l, int valid)
{
    uint8_t tid = l->ssp_tid_payload;
    if (!valid) {
        reject(l, tid, OP_ENCAP_PAYLOAD, 0, FROST_ERR_AUTH_FAILURE);
        ssp_fail(l, FROST_ERR_AUTH_FAILURE, 1);
        return;
    }
    accept(l, tid, OP_ENCAP_PAYLOAD, 0);
    l->ssp = SSP_OWN_HEADER;                            /* sent once our key pair is ready */
    arm_wait(l);
}

/* a pairing PDU in the wrong step ends the pairing */
static uint8_t ssp_out_of_order(frost_lmp *l)
{
    if (l->ssp) ssp_fail(l, FROST_ERR_PDU_NOT_ALLOWED, 0);
    return FROST_ERR_PDU_NOT_ALLOWED;
}

static uint8_t on_sp_number(frost_lmp *l, uint8_t tid, const uint8_t *p)
{
    if (l->ssp != SSP_WAIT_NA) return ssp_out_of_order(l);
    reverse(l->na, p, 16);
    accept(l, tid, OP_SP_NUMBER, 0);
    send_number(l, OP_SP_NUMBER, l->nb);
    l->ssp = SSP_WAIT_NB_ACK;
    arm_wait(l);
    return 0;
}

static uint8_t on_dhkey_check(frost_lmp *l, uint8_t tid, const uint8_t *p, uint8_t len)
{
    if (l->ssp != SSP_WAIT_EA) return ssp_out_of_order(l);
    if (l->ecc_task != ECC_NONE) {                      /* DHKey still being computed: answer later */
        memcpy(l->held, p - 1, len);
        l->held_len = len;
    } else {
        ssp_check_ea(l, tid, p);
    }
    return 0;
}

static uint8_t on_encryption_mode(frost_lmp *l, uint8_t tid, uint8_t mode)
{
    if (mode == 2) mode = 1;                                           /* Part C 4.2.5.1 */
    if (mode > 1) return FROST_ERR_INVALID_PARAMETERS;
    if (l->ssp != SSP_IDLE) return FROST_ERR_PDU_NOT_ALLOWED;
    if (l->own_auth == OWN_SENT) l->own_auth = OWN_WANT;              /* collision: the Central's goes first */
    if (mode == 1) {
        if (l->enc != ENC_OFF) return FROST_ERR_PDU_NOT_ALLOWED;
        if (!(l->flags & F_ACO) || l->key_state != KEY_HAVE) return FROST_ERR_ENCRYPTION_MODE;
        l->enc = ENC_MODE_OK;
    } else {
        if (l->enc == ENC_OFF) return ACK;
        if (l->enc != ENC_ON) return FROST_ERR_PDU_NOT_ALLOWED;
        l->enc = ENC_STOP_OK;
    }
    l->enc_tid = tid;
    arm_wait(l);
    return ACK;
}

static uint8_t on_key_size(frost_lmp *l, uint8_t size)
{
    uint8_t q = 16;                                                    /* L_sug_p = L_max_p */
    if (l->enc != ENC_MODE_OK && l->enc != ENC_SIZE_PROPOSED) return FROST_ERR_PDU_NOT_ALLOWED;
    if (size < l->cfg.min_key_size || (l->enc == ENC_SIZE_PROPOSED && size >= l->pending_size)) {
        /* below the pedal's minimum, or a counter-proposal that does not go down: no agreement */
        l->enc = ENC_OFF;
        settle_wait(l);
        return FROST_ERR_UNSUPPORTED_PARAMETER;
    }
    arm_wait(l);
    if (size <= 16) {
        l->key_size = size;
        l->enc = ENC_SIZE_OK;
        return ACK;
    }
    send_pdu(l, PDU(l->enc_tid, OP_ENC_KEY_SIZE_REQ), &q, 1);
    l->pending_size = 16;
    l->enc = ENC_SIZE_PROPOSED;
    return 0;
}

static uint8_t on_start_encryption(frost_lmp *l, const uint8_t *rand)
{
    frost_lmp_crypt c;
    uint32_t ms = l->now - l->up_ms;
    if (l->enc != ENC_SIZE_OK) return FROST_ERR_PDU_NOT_ALLOWED;
    memset(&c, 0, sizeof c);
    c.on = 1;
    c.key_size = l->key_size;
    frost_e3(l->key, rand, l->aco, c.key);                             /* K_enc = E3(K, EN_RAND, ACO) */
    memcpy(c.central_addr, l->peer, 6);
    c.central_clock = l->central_clock + ms / 5u * 16u + ms % 5u * 16u / 5u;   /* 3.2 CLK ticks per ms */
    if (l->ops.set_encryption) l->ops.set_encryption(l->ops.ctx, &c);  /* before the answer, which goes encrypted */
    frost_ssp_wipe(&c, sizeof c);
    l->enc = ENC_ON;
    notify(l, FROST_LMP_EV_ENCRYPTION_ON, l->key_size);
    settle_wait(l);
    return ACK;
}

static uint8_t on_stop_encryption(frost_lmp *l)
{
    if (l->enc != ENC_STOP_OK) return FROST_ERR_PDU_NOT_ALLOWED;
    encryption_off(l);
    l->enc = ENC_OFF;
    l->key_size = 0;
    notify(l, FROST_LMP_EV_ENCRYPTION_OFF, 0);
    settle_wait(l);
    return ACK;
}

static uint8_t on_set_afh(frost_lmp *l, const uint8_t *p)
{
    uint32_t instant = get32(p);
    uint8_t mode = p[4];
    unsigned used = 0, i;
    if ((instant & 1u) || mode > 1) return FROST_ERR_INVALID_PARAMETERS;
    if (mode == 1) {
        for (i = 0; i < 79; i++) used += (unsigned)(p[5 + i / 8] >> (i % 8) & 1u);
        if (used < 20) return FROST_ERR_INVALID_PARAMETERS;           /* N_min = 20 */
    }
    if (l->ops.set_afh) l->ops.set_afh(l->ops.ctx, instant, mode, p + 5);
    return 0;
}

/* The Central wants to be told how the pedal hears the channels: on or off, and the least and most slots between reports. */
static uint8_t on_classification_req(frost_lmp *l, const uint8_t *p)
{
    uint32_t least = get16(p + 1), most = get16(p + 3);
    if (!l->ops.classify) return FROST_ERR_UNSUPPORTED_FEATURE;
    if (p[0] > 1 || (p[0] && (least < 0x0640u || most > 0xBB80u || least > most))) return FROST_ERR_INVALID_PARAMETERS;
    l->class_on = p[0];
    l->class_every = least * 5u / 8u + 1u;             /* 625 us slots */
    l->class_ms = l->now;
    memset(l->class_sent, 0, sizeof l->class_sent);    /* all unknown until the first report */
    return ACK;
}

static void on_accepted(frost_lmp *l, uint8_t op)
{
    if (op == OP_ENCAP_HEADER && l->ssp == SSP_OWN_HEADER_ACK) {
        l->encap_count = 0;
        l->ssp = SSP_OWN_PAYLOAD_ACK;
        send_chunk(l);
        arm_wait(l);
    } else if (op == OP_ENCAP_PAYLOAD && l->ssp == SSP_OWN_PAYLOAD_ACK) {
        if (++l->encap_count < 3) {
            send_chunk(l);
        } else {
            uint8_t cb[16];
            frost_ssp_f1(l->pk_own, l->pk_peer, l->nb, 0, cb);         /* Cb = f1(PKbx, PKax, Nb, 0) */
            send_number(l, OP_SP_CONFIRM, cb);
            l->ssp = SSP_WAIT_NA;
        }
        arm_wait(l);
    } else if (op == OP_SP_NUMBER && l->ssp == SSP_WAIT_NB_ACK) {
        l->ssp = SSP_WAIT_EA;                          /* the Central checked our commitment */
        arm_wait(l);
    } else if (op == OP_DHKEY_CHECK && l->ssp == SSP_WAIT_EB_ACK) {
        ssp_done(l);
    } else if (op == OP_ENC_KEY_SIZE_REQ && l->enc == ENC_SIZE_PROPOSED) {
        l->key_size = l->pending_size;
        l->enc = ENC_SIZE_OK;
        arm_wait(l);
    }
}

static void on_not_accepted(frost_lmp *l, uint8_t op, uint8_t err)
{
    if (op == OP_AU_RAND && l->own_auth == OWN_SENT) {
        frost_ssp_wipe(l->au_rand, sizeof l->au_rand);
        l->own_auth = OWN_DONE;
        if (err == FROST_ERR_TRANSACTION_COLLISION || err == FROST_ERR_DIFFERENT_COLLISION) {
            if (l->own_auth_tries < 3) l->own_auth = OWN_WANT;         /* the Central's procedure goes first */
        } else if (err == FROST_ERR_KEY_MISSING) {                     /* the Central has no key for the pedal */
            if (l->ops.key_delete) l->ops.key_delete(l->ops.ctx, l->peer);
            notify(l, FROST_LMP_EV_CENTRAL_KEY_MISSING, 0);
        }
        settle_wait(l);
        return;
    }
    if (op == OP_ENC_KEY_SIZE_REQ && l->enc == ENC_SIZE_PROPOSED) { l->enc = ENC_OFF; settle_wait(l); return; }
    if (op == OP_ENCAP_HEADER || op == OP_ENCAP_PAYLOAD || op == OP_SP_CONFIRM || op == OP_SP_NUMBER || op == OP_DHKEY_CHECK)
        ssp_fail(l, err, err == FROST_ERR_AUTH_FAILURE);   /* ssp_fail does nothing outside a pairing */
}

static int slots_ok(uint8_t n) { return (n & 1u) && n <= 5; }   /* 1, 3 or 5 */

/* Returns 0, ACK or the error to refuse the PDU with */
static uint8_t dispatch(frost_lmp *l, uint8_t tid, uint8_t op, uint8_t ext, const uint8_t *p, uint8_t len)
{
    uint8_t q[12];
    uint16_t v;
    switch (op) {
    case OP_NAME_REQ: on_name_req(l, tid, p); break;
    case OP_ACCEPTED: on_accepted(l, p[0]); break;
    case OP_NOT_ACCEPTED: on_not_accepted(l, p[0], p[1]); break;
    case OP_CLKOFFSET_REQ:
        q[0] = l->clock_offset_lo; q[1] = (uint8_t)(l->clock_offset_hi & 0x7f);
        send_pdu(l, PDU(tid, OP_CLKOFFSET_RES), q, 2);
        break;
    case OP_DETACH:
        wipe_pairing(l);
        l->flags |= F_DETACH_RCVD;
        l->wait_deadline = 0;
        notify(l, FROST_LMP_EV_DETACHED, p[0]);
        l->drop_reason = p[0];
        l->drop_at = deadline(l->now, 3u * tpoll_ms(l));   /* Part C 4.1.2: Peripheral waits 3*Tpoll */
        break;
    case OP_AU_RAND: return on_au_rand(l, tid, p);
    case OP_SRES: on_sres(l, p); break;
    case OP_ENC_MODE_REQ: return on_encryption_mode(l, tid, p[0]);
    case OP_ENC_KEY_SIZE_REQ: return on_key_size(l, p[0]);
    case OP_START_ENC_REQ: return on_start_encryption(l, p);
    case OP_STOP_ENC_REQ: return on_stop_encryption(l);
    case OP_INCR_POWER_REQ: case OP_DECR_POWER_REQ:          /* fixed power: Part C 4.1.3 */
        send_pdu(l, PDU(tid, op == OP_INCR_POWER_REQ ? OP_MAX_POWER : OP_MIN_POWER), 0, 0);
        break;
    case OP_VERSION_REQ:
        q[0] = l->cfg.version; put16(q + 1, l->cfg.company); put16(q + 3, l->cfg.subversion);
        send_pdu(l, PDU(tid, OP_VERSION_RES), q, 5);
        break;
    case OP_FEATURES_REQ:
        memcpy(l->peer_features, p, 8);
        features_page(l, 0, q);
        send_pdu(l, PDU(tid, OP_FEATURES_RES), q, 8);
        break;
    case OP_QOS: case OP_QOS_REQ:
        v = get16(p);
        if ((v & 1u) || v < 6 || v > 0x1000) return op == OP_QOS_REQ ? FROST_ERR_INVALID_PARAMETERS : 0;
        l->poll_slots = v;
        notify(l, FROST_LMP_EV_POLL_INTERVAL, v);
        return op == OP_QOS_REQ ? ACK : 0;
    case OP_MAX_SLOT:
        if (slots_ok(p[0])) { l->max_slots_tx = p[0]; notify(l, FROST_LMP_EV_MAX_SLOTS_TX, p[0]); }
        break;
    case OP_MAX_SLOT_REQ:
        if (!slots_ok(p[0])) return FROST_ERR_INVALID_PARAMETERS;
        if (p[0] > l->cfg.max_slots) return FROST_ERR_UNSUPPORTED_PARAMETER;
        l->max_slots_rx = p[0];
        notify(l, FROST_LMP_EV_MAX_SLOTS_RX, p[0]);
        return ACK;
    case OP_TIMING_ACCURACY_REQ:
        q[0] = l->cfg.drift_ppm; q[1] = l->cfg.jitter_us;
        send_pdu(l, PDU(tid, OP_TIMING_ACCURACY_RES), q, 2);
        break;
    case OP_AUTO_RATE: l->rate_due = l->cfg.rate != 0; l->rate_ms = l->now; break;   /* the Central lets us choose */
    case OP_SETUP_COMPLETE: l->flags |= F_SETUP_RCVD; break;
    case OP_HOST_CONNECTION_REQ: l->flags |= F_HOSTCONN; return ACK;
    case OP_SUPERVISION_TIMEOUT:
        v = get16(p);
        if (v == 0 || v >= 0x0190) notify(l, FROST_LMP_EV_SUPERVISION_TIMEOUT, v);
        break;
    case OP_SET_AFH: return on_set_afh(l, p);
    case OP_ENCAP_HEADER: return on_encap_header(l, p);
    case OP_ENCAP_PAYLOAD: return on_encap_payload(l, tid, p);
    case OP_SP_CONFIRM:                                /* only the Passkey Entry initiator sends this */
        ssp_fail(l, FROST_ERR_AUTH_FAILURE, 0);
        return FROST_ERR_AUTH_FAILURE;
    case OP_SP_NUMBER: return on_sp_number(l, tid, p);
    case OP_DHKEY_CHECK: return on_dhkey_check(l, tid, p, len);
    case OP_ESCAPE:
        switch (ext) {
        case EX_ACCEPTED: on_accepted(l, p[0]); break;
        case EX_NOT_ACCEPTED: on_not_accepted(l, p[0], p[2]); break;
        case EX_FEATURES_REQ:
            q[0] = p[0]; q[1] = MAX_FEATURE_PAGE;
            if (p[0] == 0) memcpy(l->peer_features, p + 2, 8);
            features_page(l, p[0], q + 2);
            send_pdu(l, PDU_EXT(tid, EX_FEATURES_RES), q, 10);
            break;
        case EX_CHANNEL_CLASSIFICATION_REQ: return on_classification_req(l, p);
        case EX_PACKET_TYPE_TABLE_REQ:                 /* the Central has stopped its data until the answer */
            if (!takes_edr(l)) return FROST_ERR_UNSUPPORTED_FEATURE;
            if (p[0] > 1) return FROST_ERR_INVALID_PARAMETERS;
            l->ops.set_packet_table(l->ops.ctx, p[0]);
            notify(l, FROST_LMP_EV_PACKET_TABLE, p[0]);
            return ACK;
        case EX_IO_CAP_REQ: return on_io_cap_req(l, tid, p);
        case EX_NUMERIC_COMPARISON_FAILED: case EX_PASSKEY_FAILED: case EX_OOB_FAILED:
            ssp_fail(l, FROST_ERR_AUTH_FAILURE, 0);    /* the Central's user said no: no disconnect */
            break;
        default: break;                                /* responses the pedal did not ask for */
        }
        break;
    default: break;                                    /* other responses: ignored */
    }
    return 0;
}

static void handle_pdu(frost_lmp *l, const uint8_t *pdu, uint8_t len)
{
    uint8_t tid, op, ext = 0, err;
    const pdu_info *info;
    if (!len) return;
    tid = pdu[0] & 1u;
    op = pdu[0] >> 1;
    if (op >= 124) {
        if (len < 2) return;                           /* no extended opcode to answer with */
        ext = pdu[1];
    }
    info = op == OP_ESCAPE ? pdu_lookup(op, ext) : (op >= 124 ? 0 : pdu_lookup(op, 0));
    if (!info) err = FROST_ERR_UNKNOWN_LMP_PDU;        /* Part C 2.5 */
    else if (len < info->len)                          /* too short: Part C 2.5 */
        err = (info->flags & 1u) ? FROST_ERR_INVALID_PARAMETERS : 0;
    else if (l->flags & (F_DETACHING | F_DETACH_RCVD)) return;   /* the link is closing */
    else if (info->flags & 2u) return;                 /* Peripheral-only PDU from the Central: ignored */
    else if (info->flags >> 2)                         /* refused when it wants an answer, else ignored */
        err = (info->flags & 1u) ? refusal[info->flags >> 2] : 0;
    else err = dispatch(l, tid, op, ext, pdu + (op >= 124 ? 2 : 1), len);
    if (err) answer(l, tid, op, ext, err);
}

/* ---------------------------------------------------------------- queue from the interrupt side */
static int rxq_put(frost_lmp *l, uint8_t kind, const uint8_t *data, uint8_t len)
{
    frost_lmp_rxq *q = &l->rxq;
    uint8_t head = q->head;
    unsigned at;
    if ((uint8_t)(head - q->tail) >= FROST_LMP_RX_SLOTS) { l->overflow = 1; return 0; }
    at = head & (FROST_LMP_RX_SLOTS - 1u);
    if (len > FROST_LMP_MAX_PDU) len = FROST_LMP_MAX_PDU;
    q->slot[at].kind = kind;
    q->slot[at].len = len;
    if (len) memcpy(q->slot[at].data, data, len);
    FROST_BARRIER();
    q->head = (uint8_t)(head + 1);
    return 1;
}

int frost_lmp_rx(frost_lmp *l, const uint8_t *pdu, uint8_t len) { return rxq_put(l, K_RX, pdu, len); }

int frost_lmp_acked(frost_lmp *l, const uint8_t *pdu, uint8_t len)
{
    return rxq_put(l, K_ACK, pdu, (uint8_t)(len > 2 ? 2 : len));
}

int frost_lmp_link_up(frost_lmp *l, const uint8_t peer[6], uint32_t central_clock, uint16_t clock_offset)
{
    uint8_t d[12];
    memcpy(d, peer, 6);
    d[6] = (uint8_t)central_clock; d[7] = (uint8_t)(central_clock >> 8);
    d[8] = (uint8_t)(central_clock >> 16); d[9] = (uint8_t)(central_clock >> 24);
    put16(d + 10, clock_offset);
    return rxq_put(l, K_UP, d, 12);
}

int frost_lmp_link_down(frost_lmp *l, uint8_t reason) { return rxq_put(l, K_DOWN, &reason, 1); }

/* ---------------------------------------------------------------- main loop */
void frost_lmp_init(frost_lmp *l, const frost_lmp_config *cfg, const frost_lmp_ops *ops)
{
    memset(l, 0, sizeof *l);
    l->cfg = *cfg;
    l->ops = *ops;
    if (!l->cfg.version) l->cfg.version = 0x04;
    if (!l->cfg.company) l->cfg.company = 0xFFFF;
    if (!l->cfg.subversion) l->cfg.subversion = 0xFFFF;
    if (!l->cfg.drift_ppm) l->cfg.drift_ppm = 250;
    if (!l->cfg.jitter_us) l->cfg.jitter_us = 10;
    if (l->cfg.max_slots != 1 && l->cfg.max_slots != 3) l->cfg.max_slots = 5;
    if (l->cfg.min_key_size < 7) l->cfg.min_key_size = 7;          /* Part C 4.2.5.2 and the task: never below 7 */
    if (l->cfg.min_key_size > 16) l->cfg.min_key_size = 16;
    if (!l->cfg.ecc_limit) l->cfg.ecc_limit = FROST_ECC_MUL32_PER_FIELD;
    link_reset(l);
}

void frost_lmp_allow_pairing(frost_lmp *l, int allow) { l->allow_pairing = (uint8_t)(allow != 0); }

void frost_lmp_prefer(frost_lmp *l, uint8_t rate) { l->cfg.rate = rate; l->rate_due = rate != 0; l->rate_ms = l->now; }
void frost_lmp_disconnect(frost_lmp *l, uint8_t reason) { detach(l, reason); }

int frost_lmp_idle(const frost_lmp *l)
{
    return l->rxq.head == l->rxq.tail && !l->tx_count && l->ssp == SSP_IDLE && l->ecc.state != FROST_ECC_BUSY;
}

static void take_input(frost_lmp *l)
{
    frost_lmp_rxq *q = &l->rxq;
    uint8_t data[FROST_LMP_MAX_PDU], kind, len;
    unsigned at;
    if (q->head == q->tail) return;
    FROST_BARRIER();
    at = q->tail & (FROST_LMP_RX_SLOTS - 1u);
    kind = q->slot[at].kind;
    len = q->slot[at].len;
    memcpy(data, q->slot[at].data, len);
    frost_ssp_wipe(q->slot[at].data, FROST_LMP_MAX_PDU);
    FROST_BARRIER();
    q->tail = (uint8_t)(q->tail + 1);
    switch (kind) {
    case K_UP:
        if (l->up) { link_reset(l); notify(l, FROST_LMP_EV_LINK_DOWN, 0); }
        link_reset(l);
        memcpy(l->peer, data, 6);
        l->central_clock = get32(data + 6);
        l->clock_offset_lo = data[10];
        l->clock_offset_hi = data[11];
        l->up = 1;
        l->up_ms = l->last_rx = l->now;
        notify(l, FROST_LMP_EV_LINK_UP, 0);
        break;
    case K_DOWN:
        if (!l->up) break;
        if (l->enc == ENC_ON) encryption_off(l);
        link_reset(l);
        notify(l, FROST_LMP_EV_LINK_DOWN, len ? data[0] : 0);
        break;
    case K_ACK:
        if (l->up && (l->flags & F_DETACHING) && len && (data[0] >> 1) == OP_DETACH)
            l->drop_at = deadline(l->now, 3u * tpoll_ms(l));     /* Part C 4.1.2 */
        break;
    default:
        if (!l->up) break;
        l->last_rx = l->now;
        handle_pdu(l, data, len);
        break;
    }
    frost_ssp_wipe(data, sizeof data);
}

static void advance_ecc(frost_lmp *l)
{
    int st;
    if (l->ssp == SSP_PEER_CHECK) {                    /* one bounded slice per poll: the check first */
        st = frost_p192_check_run(&l->check, l->cfg.ecc_limit);
        if (st != FROST_ECC_BUSY && tx_free(l) >= 1) finish_peer_check(l, st == FROST_ECC_DONE);
        return;
    }
    if (l->ecc_task == ECC_NONE) return;
    st = frost_ecc_run(&l->ecc, l->cfg.ecc_limit);
    if (st == FROST_ECC_BUSY) return;
    if (st != FROST_ECC_DONE) { ssp_fail(l, FROST_ERR_AUTH_FAILURE, 0); return; }
    if (l->ecc_task == ECC_KEYGEN) {
        frost_ecc_take(&l->ecc, l->pk_own, l->pk_own + 24);
        l->ecc_task = ECC_NONE;
    } else {
        frost_ecc_take(&l->ecc, l->dhkey, 0);
        frost_ssp_wipe(l->priv, sizeof l->priv);
        l->ecc_task = ECC_NONE;
    }
}

static void advance_ssp(frost_lmp *l)
{
    /* the DHKey needs our key pair and the Central's key */
    if (l->ecc_task == ECC_NONE && l->ssp >= SSP_OWN_HEADER && frost_p192_private_ok(l->priv)) {
        frost_ecc_start(&l->ecc, l->priv, l->pk_peer, l->pk_peer + 24);
        l->ecc_task = ECC_DH;
    }
    if (l->ssp == SSP_OWN_HEADER && l->ecc_task != ECC_KEYGEN && tx_free(l) >= 2) send_own_header(l);
    if (l->held_len && l->ecc_task == ECC_NONE && l->ssp == SSP_WAIT_EA && tx_free(l) >= 2) {
        uint8_t held[FROST_LMP_MAX_PDU];
        memcpy(held, l->held, sizeof held);
        l->held_len = 0;
        frost_ssp_wipe(l->held, sizeof l->held);
        ssp_check_ea(l, held[0] & 1u, held + 1);
        frost_ssp_wipe(held, sizeof held);
    }
}

void frost_lmp_poll(frost_lmp *l, uint32_t now_ms)
{
    l->now = now_ms;
    if (l->overflow) { l->overflow = 0; notify(l, FROST_LMP_EV_QUEUE_OVERFLOW, 0); }
    tx_flush(l);
    if (tx_free(l) >= 2) take_input(l);                /* every input answers with at most two PDUs */
    if (l->up) {
        if (!(l->flags & (F_DETACHING | F_DETACH_RCVD))) {
            advance_ecc(l);
            advance_ssp(l);
            if ((l->flags & F_HOSTCONN) && !(l->flags & F_SETUP_SENT) && tx_free(l) >= 1) {
                send_pdu(l, PDU(1, OP_SETUP_COMPLETE), 0, 0);   /* the pedal starts no security procedure itself */
                l->flags |= F_SETUP_SENT;
            }
            if ((l->flags & (F_SETUP_SENT | F_SETUP_RCVD | F_CONNECTED)) == (F_SETUP_SENT | F_SETUP_RCVD)) {
                l->flags |= F_CONNECTED;
                l->rate_due = l->cfg.rate != 0; l->rate_ms = now_ms + RATE_AFTER_MS;
                notify(l, FROST_LMP_EV_CONNECTED, 0);
            }
            /* A Central that hears few answers takes short packets with FEC (seen with a PC, 2026-12-25: DM5, a third less in
             * the same time), and then a stream doesn't fit any more. */
            if (l->rate_due && (l->flags & F_CONNECTED) && l->peer_features[1] & 0x04 && (int32_t)(now_ms - l->rate_ms) >= 0 && tx_free(l) >= 3) {
                l->rate_due = 0;
                send_pdu(l, PDU(1, OP_PREFERRED_RATE), &l->cfg.rate, 1);
                notify(l, FROST_LMP_EV_RATE_ASKED, l->cfg.rate);
            }
            if (l->class_on && (uint32_t)(now_ms - l->class_ms) >= l->class_every && tx_free(l) >= 3) {   /* only news is sent */
                uint8_t map[10];
                l->class_ms = now_ms;
                l->ops.classify(l->ops.ctx, map);
                if (memcmp(map, l->class_sent, sizeof map)) {
                    memcpy(l->class_sent, map, sizeof map);
                    send_pdu(l, PDU_EXT(1, EX_CHANNEL_CLASSIFICATION), map, sizeof map);
                }
            }
            /* check the Central once it has been quiet for a moment (fewer collisions) */
            if (l->own_auth == OWN_WANT && l->ssp == SSP_IDLE && (l->enc == ENC_OFF || l->enc == ENC_ON)
                && (uint32_t)(now_ms - l->last_rx) >= 100u && tx_free(l) >= 1 && l->rxq.head == l->rxq.tail)
                send_own_au_rand(l);
            if (time_reached(now_ms, l->wait_deadline)) {
                l->wait_deadline = 0;
                if (l->ssp) ssp_fail(l, FROST_ERR_RESPONSE_TIMEOUT, 0);
                if (l->own_auth == OWN_SENT) l->own_auth = OWN_DONE;
                detach(l, FROST_ERR_RESPONSE_TIMEOUT);
            }
        }
        if (time_reached(now_ms, l->drop_at)) drop_link(l, l->drop_reason);
    }
    tx_flush(l);
}

#endif
