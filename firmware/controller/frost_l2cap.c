/* L2CAP, Basic mode over one ACL-U link: see frost_l2cap.h.
 * Section numbers refer to the Bluetooth Core Specification v5.4, Vol 3 Part A. */
#include "frost_l2cap.h"
typedef int frost_l2cap_translation_unit;   /* keeps the file a valid C unit when the option is off */
#if defined(FROST_BT_OWN) || defined(FROST_LMP_HOST)
#include <string.h>

/* Signaling codes (4, Table 4.2) */
enum {
    SIG_REJECT = 0x01, SIG_CONN_REQ = 0x02, SIG_CONN_RSP = 0x03, SIG_CONF_REQ = 0x04, SIG_CONF_RSP = 0x05,
    SIG_DISC_REQ = 0x06, SIG_DISC_RSP = 0x07, SIG_ECHO_REQ = 0x08, SIG_ECHO_RSP = 0x09, SIG_INFO_REQ = 0x0A,
    SIG_INFO_RSP = 0x0B, SIG_LE_PARAM_RSP = 0x13, SIG_LE_CREDIT_RSP = 0x15, SIG_CREDIT_RSP = 0x18,
    SIG_RECONF_RSP = 0x1A
};
/* Command reject reasons (Table 4.3) */
enum { REJ_NOT_UNDERSTOOD = 0, REJ_MTU_EXCEEDED = 1, REJ_INVALID_CID = 2 };
/* Connection results (Table 4.6) */
enum { CONN_OK = 0, CONN_BAD_PSM = 2, CONN_SECURITY = 3, CONN_NO_RESOURCES = 4, CONN_BAD_SCID = 6, CONN_SCID_TAKEN = 7 };
/* Configuration results (Table 4.8) */
enum { CONF_OK = 0, CONF_UNACCEPTABLE = 1, CONF_REJECTED = 2, CONF_UNKNOWN = 3, CONF_PENDING = 4 };
/* Configuration options (5) */
enum { OPT_MTU = 1, OPT_FLUSH = 2, OPT_QOS = 3, OPT_MODE = 4, OPT_FCS = 5 };

enum { CH_FREE = 0, CH_CONFIG, CH_OPEN, CH_WAIT_DISC };
enum {
    F_IN_DONE = 1, F_OUT_DONE = 2, F_WAS_OPEN = 4, F_IN_FAIL = 8, F_NEED_CFG = 16, F_NEED_DISC = 32,
    F_RETRIED = 64, F_CFG_EMPTY = 128
};
/* RX ring record header: kind in bits 15-14, loss-before flag in bit 13, length in bits 12-0. */
enum { K_CONT = 0, K_START = 1, K_UP = 2, K_DOWN = 3 };
#define WRAP_MARK 0xFFFFu
#define OUT_MTU_CAP 672u        /* largest SDU the pedal sends; its replies are small */
#define ERTX_MS 60000u

#if defined(__GNUC__) || defined(__clang__)
#define FROST_BARRIER() __asm__ __volatile__("" ::: "memory")
#else
#define FROST_BARRIER() ((void)0)
#endif

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static int time_reached(uint32_t now, uint32_t t) { return t && (int32_t)(now - t) >= 0; }
static uint32_t deadline(uint32_t now, uint32_t ms) { uint32_t t = now + ms; return t ? t : 1u; }
static void notify(frost_l2cap *l, int ev, uint32_t v) { if (l->ops.event) l->ops.event(l->ops.ctx, ev, v); }

/* ------------------------------------------------------------ contiguous record rings
 * A record never wraps: when it does not fit before the end, a wrap mark (or fewer than two
 * free bytes) sends the reader back to 0. One byte always stays free so head == tail means
 * empty. Returns 1 and the write position, or 0 when there is no room. */
static int ring_reserve(uint16_t head, uint16_t tail, uint16_t size, uint16_t need, uint16_t *at)
{
    if (head >= tail) {
        uint16_t end = (uint16_t)(size - head);
        if (need < end || (need == end && tail != 0)) { *at = head; return 1; }
        if (need < tail) { *at = 0; return 1; }
        return 0;
    }
    if (need < (uint16_t)(tail - head)) { *at = head; return 1; }
    return 0;
}
static uint16_t ring_largest(uint16_t head, uint16_t tail, uint16_t size)
{
    uint16_t a, b;
    if (head < tail) return (uint16_t)(tail - head - 1);
    a = (uint16_t)(size - head - (tail == 0 ? 1 : 0));
    b = tail ? (uint16_t)(tail - 1) : 0;
    return a > b ? a : b;
}
/* Where the reader finds the next record; head when empty. */
static uint16_t ring_next(const uint8_t *buf, uint16_t tail, uint16_t head, uint16_t size)
{
    if (tail == head) return tail;
    if ((uint16_t)(size - tail) < 2 || get16(buf + tail) == WRAP_MARK) return 0;
    return tail;
}

/* ------------------------------------------------------------ interrupt side */
static int rx_put(frost_l2cap *l, unsigned kind, const uint8_t *p, uint16_t len)
{
    uint16_t head = l->rx_head, tail = l->rx_tail, at, need = (uint16_t)(len + 2u);
    FROST_BARRIER();
    /* fragments leave 8 octets so that link up/down always fit */
    if (len > FROST_L2CAP_FRAGMENT_MAX
        || !ring_reserve(head, tail, FROST_L2CAP_RX_RING, (uint16_t)(kind >= K_UP ? need : need + 8u), &at)) {
        l->rx_lost = 1;
        return 0;
    }
    if (at != head && (uint16_t)(FROST_L2CAP_RX_RING - head) >= 2) put16(l->rx_ring + head, WRAP_MARK);
    if (len) memcpy(l->rx_ring + at + 2, p, len);
    put16(l->rx_ring + at, (uint16_t)(kind << 14 | (l->rx_lost ? 1u << 13 : 0u) | len));
    l->rx_lost = 0;
    at = (uint16_t)(at + need);
    if (at == FROST_L2CAP_RX_RING) at = 0;
    FROST_BARRIER();
    l->rx_head = at;
    return 1;
}
int frost_l2cap_link_up(frost_l2cap *l) { return rx_put(l, K_UP, 0, 0); }
int frost_l2cap_link_down(frost_l2cap *l)
{
    l->down_req = (uint8_t)(l->down_req + 1u);   /* lets the main loop drop a PDU stuck waiting */
    return rx_put(l, K_DOWN, 0, 0);
}
int frost_l2cap_acl_rx(frost_l2cap *l, int start, const uint8_t *p, uint16_t len)
{
    return rx_put(l, start ? K_START : K_CONT, p, len);
}
uint16_t frost_l2cap_rx_free(const frost_l2cap *l)
{
    uint16_t n = ring_largest(l->rx_head, l->rx_tail, FROST_L2CAP_RX_RING);
    n = n > 10u ? (uint16_t)(n - 10u) : 0;          /* record header and the room kept for link up/down */
    return n > FROST_L2CAP_FRAGMENT_MAX ? (uint16_t)FROST_L2CAP_FRAGMENT_MAX : n;
}

/* ------------------------------------------------------------ sending */
/* Reserve room for one PDU of up to max payload octets; fill the payload at the returned
 * pointer, then tx_commit() with the real length (never more than max). */
static uint8_t *tx_alloc(frost_l2cap *l, uint16_t max, uint16_t *at)
{
    uint32_t need = 2u + 4u + max;
    if (need >= FROST_L2CAP_TX_RING) return 0;
    if (l->tx_head == l->tx_tail) l->tx_head = l->tx_tail = 0;   /* empty: the whole ring is free */
    if (!ring_reserve(l->tx_head, l->tx_tail, FROST_L2CAP_TX_RING, (uint16_t)need, at)) return 0;
    if (*at != l->tx_head && (uint16_t)(FROST_L2CAP_TX_RING - l->tx_head) >= 2) put16(l->tx_ring + l->tx_head, WRAP_MARK);
    return l->tx_ring + *at + 6;
}
static void tx_commit(frost_l2cap *l, uint16_t at, uint16_t cid, uint16_t len)
{
    put16(l->tx_ring + at, (uint16_t)(len + 4u));
    put16(l->tx_ring + at + 2, len);
    put16(l->tx_ring + at + 4, cid);
    at = (uint16_t)(at + 6u + len);
    if (at == FROST_L2CAP_TX_RING) at = 0;
    l->tx_head = at;
}
static int tx_put(frost_l2cap *l, uint16_t cid, const uint8_t *h, uint16_t hl, const uint8_t *b, uint16_t bl)
{
    uint16_t at;
    uint8_t *p;
    if ((uint32_t)hl + bl > 0xFFF0u || !(p = tx_alloc(l, (uint16_t)(hl + bl), &at))) return 0;
    if (hl) memcpy(p, h, hl);
    if (bl) memcpy(p + hl, b, bl);
    tx_commit(l, at, cid, (uint16_t)(hl + bl));
    return 1;
}

uint16_t frost_l2cap_tx_free(const frost_l2cap *l)
{
    uint16_t n = l->tx_head == l->tx_tail ? (uint16_t)(FROST_L2CAP_TX_RING - 1u) : ring_largest(l->tx_head, l->tx_tail, FROST_L2CAP_TX_RING);
    return n > 6 ? (uint16_t)(n - 6) : 0;
}

static void tx_pump(frost_l2cap *l)
{
    int burst;
    uint16_t frag = l->cfg.fragment;
    for (burst = 0; burst < FROST_L2CAP_TX_BURST; burst++) {
        uint16_t at = ring_next(l->tx_ring, l->tx_tail, l->tx_head, FROST_L2CAP_TX_RING), len, n;
        if (at == l->tx_head) { l->tx_tail = at; return; }
        l->tx_tail = at;
        len = get16(l->tx_ring + at);
        n = (uint16_t)(len - l->tx_sent);
        if (n > frag) n = frag;
        if (!l->ops.send(l->ops.ctx, l->tx_sent == 0, l->tx_ring + at + 2 + l->tx_sent, n)) return;
        l->tx_sent = (uint16_t)(l->tx_sent + n);
        if (l->tx_sent >= len) {
            at = (uint16_t)(at + 2 + len);
            if (at == FROST_L2CAP_TX_RING) at = 0;
            l->tx_tail = at;
            l->tx_sent = 0;
        }
    }
}

static int sig_send(frost_l2cap *l, uint8_t code, uint8_t ident, const uint8_t *data, uint16_t len)
{
    uint8_t h[4];
    h[0] = code; h[1] = ident; put16(h + 2, len);
    return tx_put(l, FROST_L2CAP_CID_SIGNALING, h, 4, data, len);
}
static void sig_reject(frost_l2cap *l, uint8_t ident, uint16_t reason, uint16_t a, uint16_t b)
{
    uint8_t d[6];
    put16(d, reason);
    if (reason == REJ_INVALID_CID) { put16(d + 2, a); put16(d + 4, b); sig_send(l, SIG_REJECT, ident, d, 6); }
    else if (reason == REJ_MTU_EXCEEDED) { put16(d + 2, a); sig_send(l, SIG_REJECT, ident, d, 4); }
    else sig_send(l, SIG_REJECT, ident, d, 2);
}
static uint8_t new_ident(frost_l2cap *l)
{
    if (++l->next_ident == 0) l->next_ident = 1;
    return l->next_ident;
}

/* ------------------------------------------------------------ channels */
static frost_l2cap_service *svc_of(frost_l2cap *l, const frost_l2cap_channel *c) { return &l->svc[c->svc]; }
static uint16_t svc_mtu(const frost_l2cap_service *s) { return s->mtu ? s->mtu : FROST_L2CAP_DEFAULT_MTU; }

static void channel_free(frost_l2cap *l, unsigned i)
{
    frost_l2cap_channel *c = &l->ch[i];
    frost_l2cap_service *s;
    if (c->state == CH_FREE) return;
    s = svc_of(l, c);
    memset(c, 0, sizeof *c);
    if (s->closed) s->closed(s->ctx, (uint8_t)i);
    notify(l, FROST_L2CAP_EV_CHANNEL_CLOSED, i);
}

static int find_local(const frost_l2cap *l, uint16_t cid)
{
    int i;
    for (i = 0; i < FROST_L2CAP_CHANNELS; i++)
        if (l->ch[i].state != CH_FREE && l->ch[i].local_cid == cid) return i;
    return -1;
}

static void maybe_open(frost_l2cap *l, unsigned i)
{
    frost_l2cap_channel *c = &l->ch[i];
    if (c->state != CH_CONFIG || (c->flags & (F_IN_DONE | F_OUT_DONE)) != (F_IN_DONE | F_OUT_DONE)) return;
    c->state = CH_OPEN;
    c->cfg_deadline = 0;
    if (!(c->flags & F_WAS_OPEN)) {
        frost_l2cap_service *s = svc_of(l, c);
        c->flags |= F_WAS_OPEN;
        notify(l, FROST_L2CAP_EV_CHANNEL_OPEN, i);
        if (s->open) s->open(s->ctx, (uint8_t)i, c->peer_mtu);
    }
}

/* Requests the pedal sends: its configuration and its disconnection. Sent from the poll
 * loop when there is room. */
static void send_pending(frost_l2cap *l)
{
    unsigned i;
    for (i = 0; i < FROST_L2CAP_CHANNELS; i++) {
        frost_l2cap_channel *c = &l->ch[i];
        if (c->flags & F_NEED_DISC) {
            uint8_t d[4], id = new_ident(l);
            put16(d, c->remote_cid); put16(d + 2, c->local_cid);
            if (!sig_send(l, SIG_DISC_REQ, id, d, 4)) { l->next_ident--; return; }
            c->flags &= (uint8_t)~(F_NEED_DISC | F_NEED_CFG);
            c->req_code = SIG_DISC_REQ; c->req_ident = id; c->req_deadline = deadline(l->now, FROST_L2CAP_RTX_MS);
        } else if (c->flags & F_NEED_CFG && c->state == CH_CONFIG && !c->req_code) {
            uint8_t d[8], id = new_ident(l);
            uint16_t n = 4, mtu = c->rx_mtu;
            put16(d, c->remote_cid); put16(d + 2, 0);
            if (!(c->flags & F_CFG_EMPTY) && mtu != FROST_L2CAP_DEFAULT_MTU) {
                d[4] = OPT_MTU; d[5] = 2; put16(d + 6, mtu); n = 8;
            }
            if (!sig_send(l, SIG_CONF_REQ, id, d, n)) { l->next_ident--; return; }
            c->flags &= (uint8_t)~(F_NEED_CFG | F_CFG_EMPTY);
            c->req_code = SIG_CONF_REQ; c->req_ident = id; c->req_deadline = deadline(l->now, FROST_L2CAP_RTX_MS);
        }
    }
}

void frost_l2cap_close(frost_l2cap *l, uint8_t ch)
{
    frost_l2cap_channel *c;
    if (ch >= FROST_L2CAP_CHANNELS) return;
    c = &l->ch[ch];
    if (c->state != CH_CONFIG && c->state != CH_OPEN) return;
    c->state = CH_WAIT_DISC;
    c->req_code = 0;
    c->cfg_deadline = 0;
    c->flags |= F_NEED_DISC;
    send_pending(l);
}

/* ------------------------------------------------------------ signaling commands */
static void on_conn_req(frost_l2cap *l, uint8_t ident, const uint8_t *d)
{
    uint16_t psm = get16(d), scid = get16(d + 2), result = CONN_OK;
    uint8_t rsp[8];
    int i, slot = -1, svc = -1;
    for (i = 0; i < FROST_L2CAP_CHANNELS; i++) {
        frost_l2cap_channel *c = &l->ch[i];
        if (c->state == CH_FREE) { if (slot < 0) slot = i; continue; }
        if (c->remote_cid != scid) continue;
        if (c->conn_ident == ident && c->state != CH_WAIT_DISC) {      /* duplicate request: same answer */
            put16(rsp, c->local_cid); put16(rsp + 2, scid); put16(rsp + 4, CONN_OK); put16(rsp + 6, 0);
            sig_send(l, SIG_CONN_RSP, ident, rsp, 8);
            return;
        }
        result = CONN_SCID_TAKEN;
    }
    for (i = 0; i < l->svc_count; i++) if (l->svc[i].psm == psm) svc = i;
    if (svc < 0) result = CONN_BAD_PSM;
    else if (scid < FROST_L2CAP_CID_DYNAMIC) result = CONN_BAD_SCID;
    else if (result == CONN_OK && l->svc[svc].need_encryption && !l->encrypted) result = CONN_SECURITY;
    else if (result == CONN_OK && slot < 0) result = CONN_NO_RESOURCES;
    else if (result == CONN_OK && l->svc[svc].accept && !l->svc[svc].accept(l->svc[svc].ctx, (uint8_t)slot))
        result = CONN_NO_RESOURCES;
    if (result != CONN_OK) {
        put16(rsp, 0); put16(rsp + 2, scid); put16(rsp + 4, result); put16(rsp + 6, 0);
        sig_send(l, SIG_CONN_RSP, ident, rsp, 8);
        notify(l, FROST_L2CAP_EV_CHANNEL_REFUSED, result);
        return;
    }
    {
        frost_l2cap_channel *c = &l->ch[slot];
        memset(c, 0, sizeof *c);
        c->state = CH_CONFIG;
        c->svc = (uint8_t)svc;
        c->local_cid = (uint16_t)(FROST_L2CAP_CID_DYNAMIC + slot);
        c->remote_cid = scid;
        c->peer_mtu = FROST_L2CAP_DEFAULT_MTU;
        c->rx_mtu = svc_mtu(&l->svc[svc]);
        c->conn_ident = ident;
        c->flags = F_NEED_CFG;
        c->cfg_deadline = deadline(l->now, FROST_L2CAP_CONFIG_MS);
        put16(rsp, c->local_cid); put16(rsp + 2, scid); put16(rsp + 4, CONN_OK); put16(rsp + 6, 0);
        sig_send(l, SIG_CONN_RSP, ident, rsp, 8);
    }
}

/* Configuration request from the phone (4.4, 5, 7.1). Returns 0 when the options are
 * malformed (answered with a command reject). */
static int on_conf_req(frost_l2cap *l, uint8_t ident, const uint8_t *d, uint16_t len)
{
    uint16_t dcid = get16(d), flags = get16(d + 2), pos = 4, n = 6, result = CONF_OK, new_mtu = 0;
    uint8_t *rsp, *out;
    uint16_t at;
    int i = find_local(l, dcid), dup;
    frost_l2cap_channel *c;
    if (i < 0 || l->ch[i].state == CH_WAIT_DISC) { sig_reject(l, ident, REJ_INVALID_CID, dcid, 0); return 1; }
    c = &l->ch[i];
    dup = c->cfg_ident == ident;
    /* the answer is never longer than the request plus an MTU option; built in the send ring */
    if (!(out = tx_alloc(l, (uint16_t)(4u + 2u + len + 4u), &at))) return 1;
    rsp = out + 4;
    while (pos < len) {
        uint8_t type, olen;
        const uint8_t *o = d + pos;
        if (len - pos < 2 || len - pos - 2 < o[1]) return 0;   /* nothing committed: the ring slot is reused */
        type = o[0]; olen = o[1];
        if ((type == OPT_MTU || type == OPT_FLUSH) && olen != 2) return 0;
        if ((type == OPT_QOS && olen != 22) || (type == OPT_MODE && olen != 9) || (type == OPT_FCS && olen != 1)) return 0;
        if (type == OPT_MTU) {
            uint16_t v = get16(o + 2);
            if (v < FROST_L2CAP_MIN_MTU) {
                if (result != CONF_UNKNOWN) {
                    if (result == CONF_OK) n = 6;
                    result = CONF_UNACCEPTABLE;
                    rsp[n] = OPT_MTU; rsp[n + 1] = 2; put16(rsp + n + 2, FROST_L2CAP_MIN_MTU); n = (uint16_t)(n + 4);
                }
            } else new_mtu = v;
        } else if (type == OPT_FLUSH || type == OPT_FCS) {
            /* informative here: the radio flushes, Basic mode has no FCS */
        } else if (type == OPT_QOS) {
            if (o[3] > 1 && result != CONF_UNKNOWN) {   /* only "no traffic" and "best effort" */
                if (result == CONF_OK) n = 6;
                result = CONF_UNACCEPTABLE;
                memcpy(rsp + n, o, 24); rsp[n + 3] = 1; n = (uint16_t)(n + 24);
            }
        } else if (type == OPT_MODE) {
            if (o[2] != 0 && result != CONF_UNKNOWN) {   /* Basic mode only */
                if (result == CONF_OK) n = 6;
                result = CONF_UNACCEPTABLE;
                memset(rsp + n, 0, 11); rsp[n] = OPT_MODE; rsp[n + 1] = 9; n = (uint16_t)(n + 11);
            }
        } else if (!(type & 0x80)) {
            if (result != CONF_UNKNOWN) { result = CONF_UNKNOWN; n = 6; }
            memcpy(rsp + n, o, (size_t)olen + 2); n = (uint16_t)(n + olen + 2);
        }
        pos = (uint16_t)(pos + 2 + olen);
    }
    if (result == CONF_OK && new_mtu) {
        uint16_t use = new_mtu > OUT_MTU_CAP ? OUT_MTU_CAP : new_mtu;
        rsp[n] = OPT_MTU; rsp[n + 1] = 2; put16(rsp + n + 2, use); n = (uint16_t)(n + 4);
        if (!dup) c->peer_mtu = use;
    }
    put16(rsp, c->remote_cid); put16(rsp + 2, (uint16_t)(flags & 1u)); put16(rsp + 4, result);
    out[0] = SIG_CONF_RSP; out[1] = ident; put16(out + 2, n);
    tx_commit(l, at, FROST_L2CAP_CID_SIGNALING, (uint16_t)(n + 4u));
    if (dup) return 1;
    c->cfg_ident = ident;
    if (c->state == CH_OPEN) {
        if (result != CONF_OK) return 1;            /* stays open (Table 6.7) */
        c->state = CH_CONFIG;                       /* reconfiguration: send ours again */
        c->flags = (uint8_t)((c->flags & F_WAS_OPEN) | F_NEED_CFG);
        c->cfg_deadline = deadline(l->now, FROST_L2CAP_CONFIG_MS);
    }
    c->flags &= (uint8_t)~F_IN_DONE;
    if (result != CONF_OK) c->flags |= F_IN_FAIL;
    if (!(flags & 1u)) {
        if (!(c->flags & F_IN_FAIL)) c->flags |= F_IN_DONE;
        c->flags &= (uint8_t)~F_IN_FAIL;
    }
    maybe_open(l, (unsigned)i);
    return 1;
}

static void on_conf_rsp(frost_l2cap *l, uint8_t ident, const uint8_t *d, uint16_t len)
{
    uint16_t scid = get16(d), flags = get16(d + 2), result = get16(d + 4), pos = 6;
    int i = find_local(l, scid), mtu_ok = 1;
    uint16_t mtu = 0;
    frost_l2cap_channel *c;
    if (i < 0) return;
    c = &l->ch[i];
    if (c->req_code != SIG_CONF_REQ || c->req_ident != ident || c->state != CH_CONFIG) return;
    if (result == CONF_PENDING) { c->req_deadline = deadline(l->now, ERTX_MS); return; }
    c->req_code = 0; c->req_deadline = 0;
    if (result == CONF_OK) {
        if (flags & 1u) c->flags |= F_NEED_CFG | F_CFG_EMPTY;   /* the phone has more: empty requests */
        else c->flags |= F_OUT_DONE;
        maybe_open(l, (unsigned)i);
        return;
    }
    /* Unacceptable: the only option the pedal sends is its MTU. Take the phone's value once
     * when it is one the pedal can receive; anything else ends the channel. */
    while (pos + 2 <= len && pos + 2 + d[pos + 1] <= len) {
        if (d[pos] == OPT_MTU && d[pos + 1] == 2) mtu = get16(d + pos + 2);
        else mtu_ok = 0;
        pos = (uint16_t)(pos + 2 + d[pos + 1]);
    }
    if (result == CONF_UNACCEPTABLE && mtu_ok && !(c->flags & F_RETRIED) && mtu >= FROST_L2CAP_MIN_MTU
        && mtu <= c->rx_mtu) {
        c->rx_mtu = mtu;
        c->flags |= F_RETRIED | F_NEED_CFG;
        return;
    }
    frost_l2cap_close(l, (uint8_t)i);
}

static void on_disc_req(frost_l2cap *l, uint8_t ident, const uint8_t *d)
{
    uint16_t dcid = get16(d), scid = get16(d + 2);
    int i = find_local(l, dcid);
    uint8_t rsp[4];
    put16(rsp, dcid); put16(rsp + 2, scid);
    if (i < 0) {
        if (l->last_disc.ident == ident && l->last_disc.dcid == dcid && l->last_disc.scid == scid && ident)
            sig_send(l, SIG_DISC_RSP, ident, rsp, 4);   /* duplicate of one already answered */
        else sig_reject(l, ident, REJ_INVALID_CID, dcid, scid);
        return;
    }
    if (l->ch[i].remote_cid != scid) return;          /* silently discarded (4.6) */
    sig_send(l, SIG_DISC_RSP, ident, rsp, 4);
    l->last_disc.ident = ident; l->last_disc.dcid = dcid; l->last_disc.scid = scid;
    channel_free(l, (unsigned)i);
}

static void on_disc_rsp(frost_l2cap *l, uint8_t ident, const uint8_t *d)
{
    uint16_t dcid = get16(d), scid = get16(d + 2);
    int i = find_local(l, scid);
    if (i < 0 || l->ch[i].req_code != SIG_DISC_REQ || l->ch[i].req_ident != ident || l->ch[i].remote_cid != dcid) return;
    channel_free(l, (unsigned)i);
}

static void on_reject(frost_l2cap *l, uint8_t ident)
{
    int i;
    for (i = 0; i < FROST_L2CAP_CHANNELS; i++)
        if (l->ch[i].req_code && l->ch[i].req_ident == ident) { channel_free(l, (unsigned)i); return; }
}

static void on_info_req(frost_l2cap *l, uint8_t ident, const uint8_t *d)
{
    uint8_t rsp[8];
    uint16_t type = get16(d);
    put16(rsp, type);
    if (type == 0x0002) {   /* extended features: none of the optional ones */
        put16(rsp + 2, 0); put16(rsp + 4, 0); put16(rsp + 6, 0);
        sig_send(l, SIG_INFO_RSP, ident, rsp, 8);
    } else {                /* connectionless MTU, fixed channels and the rest: not supported */
        put16(rsp + 2, 1);
        sig_send(l, SIG_INFO_RSP, ident, rsp, 4);
    }
}

static int is_response(uint8_t code)
{
    return code == SIG_REJECT || code == SIG_CONN_RSP || code == SIG_CONF_RSP || code == SIG_DISC_RSP
        || code == SIG_ECHO_RSP || code == SIG_INFO_RSP || code == SIG_LE_PARAM_RSP || code == SIG_LE_CREDIT_RSP
        || code == SIG_CREDIT_RSP || code == SIG_RECONF_RSP;
}

/* One command of the C-frame in l->pdu at sig_off. Returns 1 when the C-frame is done. */
static int signal_step(frost_l2cap *l)
{
    const uint8_t *p = l->pdu + 4 + l->sig_off;
    uint16_t left = (uint16_t)(l->pdu_want - 4 - l->sig_off), dlen;
    uint8_t code, ident;
    if (left < 4) return 1;                                  /* too short to be a command */
    code = p[0]; ident = p[1]; dlen = get16(p + 2);
    /* room to answer: a configuration answer can echo the options, the others are short */
    if (frost_l2cap_tx_free(l) < (code == SIG_CONF_REQ && dlen <= left - 4 ? dlen + 40u : 40u)) return 0;
    if (dlen > left - 4) {                                   /* lengths do not add up */
        if (!is_response(code) && ident) sig_reject(l, ident, REJ_NOT_UNDERSTOOD, 0, 0);
        return 1;
    }
    l->sig_off = (uint16_t)(l->sig_off + 4 + dlen);
    p += 4;
    if (!ident) return l->sig_off + 4u >= l->pdu_want;       /* identifier 0 is never valid */
    switch (code) {
    case SIG_REJECT: if (dlen >= 2) on_reject(l, ident); break;
    case SIG_CONN_REQ: if (dlen == 4) on_conn_req(l, ident, p); else sig_reject(l, ident, REJ_NOT_UNDERSTOOD, 0, 0); break;
    case SIG_CONF_REQ:
        if (dlen < 4 || !on_conf_req(l, ident, p, dlen)) sig_reject(l, ident, REJ_NOT_UNDERSTOOD, 0, 0);
        break;
    case SIG_CONF_RSP: if (dlen >= 6) on_conf_rsp(l, ident, p, dlen); break;
    case SIG_DISC_REQ: if (dlen == 4) on_disc_req(l, ident, p); else sig_reject(l, ident, REJ_NOT_UNDERSTOOD, 0, 0); break;
    case SIG_DISC_RSP: if (dlen == 4) on_disc_rsp(l, ident, p); break;
    case SIG_ECHO_REQ: sig_send(l, SIG_ECHO_RSP, ident, 0, 0); break;
    case SIG_INFO_REQ: if (dlen == 2) on_info_req(l, ident, p); else sig_reject(l, ident, REJ_NOT_UNDERSTOOD, 0, 0); break;
    default:
        if (!is_response(code)) sig_reject(l, ident, REJ_NOT_UNDERSTOOD, 0, 0);
        break;
    }
    return l->sig_off + 4u >= l->pdu_want;
}

/* ------------------------------------------------------------ receiving */
static void link_reset(frost_l2cap *l)
{
    unsigned i;
    for (i = 0; i < FROST_L2CAP_CHANNELS; i++) channel_free(l, i);
    l->pdu_state = 0; l->pdu_have = l->pdu_want = l->pdu_seen = l->sig_off = 0;
    l->tx_head = l->tx_tail = l->tx_sent = 0;
    l->encrypted = 0;
    memset(&l->last_disc, 0, sizeof l->last_disc);
}

/* A complete PDU waits in l->pdu. Returns 1 when it has been dealt with. */
static int dispatch(frost_l2cap *l)
{
    uint16_t cid = get16(l->pdu + 2), len = (uint16_t)(l->pdu_want - 4);
    int i;
    if (cid == FROST_L2CAP_CID_SIGNALING) {
        int done = signal_step(l);
        if (done) l->sig_off = 0;
        return done;
    }
    i = find_local(l, cid);
    if (i < 0 || !(l->ch[i].state == CH_OPEN || (l->ch[i].state == CH_CONFIG && l->ch[i].flags & F_WAS_OPEN))) {
        notify(l, FROST_L2CAP_EV_BAD_PDU, cid);          /* no such channel (or a fixed one we lack): ignored */
        return 1;
    }
    if (len > l->ch[i].rx_mtu) { notify(l, FROST_L2CAP_EV_BAD_PDU, cid); return 1; }
    if (frost_l2cap_tx_free(l) < FROST_L2CAP_TX_RESERVE) return 0;
    {
        frost_l2cap_service *s = svc_of(l, &l->ch[i]);
        if (s->data) s->data(s->ctx, (uint8_t)i, l->pdu + 4, len);
    }
    return 1;
}

/* A PDU larger than the buffer: only its start was kept. */
static void too_long(frost_l2cap *l)
{
    uint16_t cid = get16(l->pdu + 2);
    notify(l, FROST_L2CAP_EV_BAD_PDU, cid);
    if (cid == FROST_L2CAP_CID_SIGNALING && !is_response(l->pdu[4]) && l->pdu[5])
        sig_reject(l, l->pdu[5], REJ_MTU_EXCEEDED, FROST_L2CAP_MTU_MAX, 0);
}

static void append(frost_l2cap *l, const uint8_t *p, uint16_t n)
{
    uint16_t room = (uint16_t)(sizeof l->pdu - l->pdu_have), take = n < room ? n : room;
    if (take) { memcpy(l->pdu + l->pdu_have, p, take); l->pdu_have = (uint16_t)(l->pdu_have + take); }
    if ((uint32_t)l->pdu_seen + n > 0xFFFFu + 4u) { l->pdu_state = 0; return; }
    l->pdu_seen = (uint16_t)(l->pdu_seen + n);
    if (l->pdu_seen >= 4 && !l->pdu_want) {
        uint32_t want = 4u + get16(l->pdu);
        l->pdu_want = (uint16_t)(want > 0xFFFFu ? 0xFFFFu : want);
    }
    if (!l->pdu_want || l->pdu_seen < l->pdu_want) return;
    if (l->pdu_seen > l->pdu_want) { notify(l, FROST_L2CAP_EV_BAD_PDU, get16(l->pdu + 2)); l->pdu_state = 0; return; }
    if (l->pdu_want > sizeof l->pdu) { too_long(l); l->pdu_state = 0; return; }
    l->pdu_state = 2;
    l->sig_off = 0;
}

static void rx_record(frost_l2cap *l, unsigned kind, int lost, const uint8_t *p, uint16_t n)
{
    if (lost) notify(l, FROST_L2CAP_EV_RX_OVERFLOW, 0);
    if (kind == K_UP) {
        if (l->up) { link_reset(l); notify(l, FROST_L2CAP_EV_LINK_DOWN, 0); }
        link_reset(l);
        l->up = 1;
        notify(l, FROST_L2CAP_EV_LINK_UP, 0);
        return;
    }
    if (kind == K_DOWN) {
        if (l->down_seen != l->down_req) l->down_seen = (uint8_t)(l->down_seen + 1u);
        if (!l->up) return;
        link_reset(l);
        l->up = 0;
        notify(l, FROST_L2CAP_EV_LINK_DOWN, 0);
        return;
    }
    if (!l->up) return;
    if (kind == K_START) {
        if (l->pdu_state == 1) notify(l, FROST_L2CAP_EV_BAD_PDU, l->pdu_seen >= 4 ? get16(l->pdu + 2) : 0);
        l->pdu_state = 1; l->pdu_have = l->pdu_seen = l->pdu_want = 0;
    } else if (lost || l->pdu_state != 1) {
        if (l->pdu_state == 1) notify(l, FROST_L2CAP_EV_BAD_PDU, 0);
        l->pdu_state = 0;                                   /* continuation of nothing we have */
        return;
    }
    append(l, p, n);
}

/* ------------------------------------------------------------ main loop */
void frost_l2cap_poll(frost_l2cap *l, uint32_t now_ms)
{
    unsigned i;
    l->now = now_ms;
    if (l->pdu_state == 2 && l->down_req != l->down_seen) l->pdu_state = 0;   /* link went down meanwhile */
    if (l->pdu_state == 2) {
        if (dispatch(l)) l->pdu_state = 0;
    } else {
        uint16_t head = l->rx_head, at;
        FROST_BARRIER();
        at = ring_next(l->rx_ring, l->rx_tail, head, FROST_L2CAP_RX_RING);
        if (at != head) {
            uint16_t h = get16(l->rx_ring + at), n = h & 0x1FFFu;
            rx_record(l, h >> 14, (h >> 13) & 1u, l->rx_ring + at + 2, n);
            at = (uint16_t)(at + 2 + n);
            if (at == FROST_L2CAP_RX_RING) at = 0;
            FROST_BARRIER();
            l->rx_tail = at;
        } else if (at != l->rx_tail) {
            l->rx_tail = at;
        }
        if (l->pdu_state == 2 && dispatch(l)) l->pdu_state = 0;
    }
    for (i = 0; i < FROST_L2CAP_CHANNELS; i++) {
        frost_l2cap_channel *c = &l->ch[i];
        if (c->state == CH_FREE) continue;
        if (c->req_code && time_reached(now_ms, c->req_deadline)) {
            notify(l, FROST_L2CAP_EV_TIMEOUT, i);
            channel_free(l, i);                       /* no reply: closed without a request (6.2.1) */
        } else if (c->state == CH_CONFIG && time_reached(now_ms, c->cfg_deadline)) {
            notify(l, FROST_L2CAP_EV_TIMEOUT, i);
            frost_l2cap_close(l, (uint8_t)i);
        }
    }
    if (l->up) { send_pending(l); tx_pump(l); }
}

/* ------------------------------------------------------------ setup and queries */
void frost_l2cap_init(frost_l2cap *l, const frost_l2cap_config *cfg, const frost_l2cap_ops *ops)
{
    memset(l, 0, sizeof *l);
    if (cfg) l->cfg = *cfg;
    if (!l->cfg.fragment) l->cfg.fragment = 17;
    if (l->cfg.fragment > FROST_L2CAP_FRAGMENT_MAX) l->cfg.fragment = FROST_L2CAP_FRAGMENT_MAX;
    l->ops = *ops;
}

int frost_l2cap_register(frost_l2cap *l, const frost_l2cap_service *s)
{
    int i;
    uint16_t mtu = s->mtu ? s->mtu : FROST_L2CAP_DEFAULT_MTU;
    if (l->svc_count >= FROST_L2CAP_SERVICES || !(s->psm & 1u) || (s->psm & 0x0100u)) return 0;
    if (mtu < FROST_L2CAP_MIN_MTU || mtu > FROST_L2CAP_MTU_MAX) return 0;
    for (i = 0; i < l->svc_count; i++) if (l->svc[i].psm == s->psm) return 0;
    l->svc[l->svc_count++] = *s;
    return 1;
}

void frost_l2cap_set_encrypted(frost_l2cap *l, int on) { l->encrypted = (uint8_t)(on != 0); }

int frost_l2cap_send(frost_l2cap *l, uint8_t ch, const uint8_t *head, uint16_t head_len,
                     const uint8_t *body, uint16_t body_len)
{
    frost_l2cap_channel *c;
    if (ch >= FROST_L2CAP_CHANNELS || !l->up) return -1;
    c = &l->ch[ch];
    if (c->state != CH_OPEN || (uint32_t)head_len + body_len > c->peer_mtu) return -1;
    return tx_put(l, c->remote_cid, head, head_len, body, body_len);
}

uint16_t frost_l2cap_peer_mtu(const frost_l2cap *l, uint8_t ch)
{
    return ch < FROST_L2CAP_CHANNELS && l->ch[ch].state == CH_OPEN ? l->ch[ch].peer_mtu : 0;
}

int frost_l2cap_idle(const frost_l2cap *l)
{
    unsigned i;
    if (l->rx_head != l->rx_tail || l->pdu_state == 2 || l->tx_head != l->tx_tail) return 0;
    for (i = 0; i < FROST_L2CAP_CHANNELS; i++) if (l->ch[i].flags & (F_NEED_CFG | F_NEED_DISC)) return 0;
    return 1;
}
#endif
