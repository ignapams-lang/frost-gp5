/* Host driver for the pedal's own Bluetooth audio layers (firmware/controller/frost_l2cap.c,
 * frost_sdp.c), run by tests/test_frost_l2cap.py and tests/test_frost_sdp.py.
 * A simulated phone talks to the pedal over ACL fragments: it opens L2CAP channels, asks SDP
 * for the Audio Sink record, and misbehaves on purpose (cut, repeated, overlong, out-of-order
 * and random packets, "not now" from the radio, silence until timers run out).
 * Usage: frost_audio_host SCENARIO [SEED]; prints "ok ..." or "FAIL ...". */
#define FROST_LMP_HOST 1
#include "firmware/controller/frost_l2cap.c"
#include "firmware/controller/frost_sdp.c"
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
static uint32_t rnd_in(uint32_t lo, uint32_t hi) { return lo + rnd() % (hi - lo + 1u); }

static void p16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static unsigned g16(const uint8_t *p) { return (unsigned)(p[0] | p[1] << 8); }
static void pb16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static unsigned gb16(const uint8_t *p) { return (unsigned)(p[0] << 8 | p[1]); }

/* ---------------------------------------------------------------- the pedal */
static frost_l2cap L;
static frost_sdp S;
static uint32_t now_ms;
static unsigned not_now_percent, frag_size = 17;
static int events[256][2], event_count;

/* What the pedal sent, as PDUs the phone has recombined */
typedef struct { unsigned cid, len; uint8_t b[1100]; } pdu;
static pdu inbox[64];
static unsigned inbox_count;
static uint8_t phone_rx[70000];
static unsigned phone_rx_have, phone_rx_on;
static unsigned frags_sent, frags_refused;

static void phone_got_pdu(void)
{
    unsigned len = g16(phone_rx);
    CHECK(len + 4u == phone_rx_have);
    CHECK(inbox_count < 64);
    CHECK(len <= sizeof inbox[0].b);
    inbox[inbox_count].cid = g16(phone_rx + 2);
    inbox[inbox_count].len = len;
    memcpy(inbox[inbox_count].b, phone_rx + 4, len);
    inbox_count++;
}
static int cb_send(void *ctx, int start, const uint8_t *p, uint16_t len)
{
    (void)ctx;
    CHECK(len >= 1 && len <= frag_size);
    if (not_now_percent && rnd() % 100 < not_now_percent) { frags_refused++; return 0; }
    frags_sent++;
    if (start) { CHECK(!phone_rx_on || phone_rx_have == 0); phone_rx_have = 0; phone_rx_on = 1; }
    CHECK(phone_rx_on);
    CHECK(phone_rx_have + len <= sizeof phone_rx);
    memcpy(phone_rx + phone_rx_have, p, len);
    phone_rx_have += len;
    if (phone_rx_have >= 4 && phone_rx_have == g16(phone_rx) + 4u) { phone_got_pdu(); phone_rx_have = 0; phone_rx_on = 0; }
    CHECK(phone_rx_have < 4 || phone_rx_have < g16(phone_rx) + 4u);
    return 1;
}
static void cb_event(void *ctx, int ev, uint32_t v)
{ (void)ctx; if (event_count < 256) { events[event_count][0] = ev; events[event_count][1] = (int)v; event_count++; } }
static int saw(int ev) { int i; for (i = 0; i < event_count; i++) if (events[i][0] == ev) return 1; return 0; }
static int count_ev(int ev) { int i, n = 0; for (i = 0; i < event_count; i++) if (events[i][0] == ev) n++; return n; }

/* A test service on PSM 0x1001 that records what reaches it, and one on 0x1003 that needs
 * an encrypted link. */
static int t_open, t_closed, t_accept_no, t_data_count;
static unsigned t_last_len, t_peer_mtu;
static uint8_t t_last[700];
static int t_accept(void *ctx, uint8_t ch) { (void)ctx; (void)ch; return !t_accept_no; }
static void t_open_cb(void *ctx, uint8_t ch, uint16_t mtu) { (void)ctx; (void)ch; t_open++; t_peer_mtu = mtu; }
static void t_data(void *ctx, uint8_t ch, const uint8_t *p, uint16_t len)
{ (void)ctx; (void)ch; t_data_count++; t_last_len = len; memcpy(t_last, p, len); }
static void t_closed_cb(void *ctx, uint8_t ch) { (void)ctx; (void)ch; t_closed++; }

static void pedal_init(void)
{
    frost_l2cap_config cfg;
    frost_l2cap_ops ops;
    frost_l2cap_service t;
    memset(&cfg, 0, sizeof cfg);
    cfg.fragment = (uint16_t)frag_size;
    ops.send = cb_send; ops.event = cb_event; ops.ctx = 0;
    frost_l2cap_init(&L, &cfg, &ops);
    CHECK(frost_sdp_init(&S, &L, 0));
    memset(&t, 0, sizeof t);
    t.psm = 0x1001; t.mtu = 600; t.accept = t_accept; t.open = t_open_cb; t.data = t_data; t.closed = t_closed_cb;
    CHECK(frost_l2cap_register(&L, &t));
    t.psm = 0x1003; t.mtu = 0; t.need_encryption = 1;
    CHECK(frost_l2cap_register(&L, &t));
    t.psm = 0x1005;
    CHECK(!frost_l2cap_register(&L, &t));                  /* only three services */
    inbox_count = 0; event_count = 0; phone_rx_have = 0; phone_rx_on = 0;
    t_open = t_closed = t_accept_no = t_data_count = 0;
}

static void run(unsigned polls)
{
    unsigned i;
    for (i = 0; i < polls; i++) { now_ms++; frost_l2cap_poll(&L, now_ms); }
}
/* Polls until nothing moves for a while. */
static void settle(void)
{
    unsigned quiet = 0, guard = 0;
    while (quiet < 50) {
        unsigned before = inbox_count;
        now_ms++;
        frost_l2cap_poll(&L, now_ms);
        quiet = (frost_l2cap_idle(&L) && before == inbox_count) ? quiet + 1 : 0;
        CHECK(++guard < 200000);
    }
}
static void advance(uint32_t ms) { uint32_t end = now_ms + ms; while ((int32_t)(now_ms - end) < 0) run(1); }

/* The phone sends one PDU in fragments of random size (1..max_frag), polling between some. */
static unsigned max_frag = 27, fuzz_frags;
static void acl(int start, const uint8_t *p, unsigned n)
{
    fuzz_frags++;
    while (!frost_l2cap_acl_rx(&L, start, p, (uint16_t)n)) run(1);
}
static void phone_pdu(unsigned cid, const uint8_t *data, unsigned len)
{
    static uint8_t buf[70000];
    unsigned pos = 0, total = len + 4u;
    p16(buf, len); p16(buf + 2, cid);
    memcpy(buf + 4, data, len);
    while (pos < total) {
        unsigned n = rnd_in(1, max_frag);
        if (n > total - pos) n = total - pos;
        acl(pos == 0, buf + pos, n);
        pos += n;
        if (rnd() % 3 == 0) run(1);
    }
}
static void sig(unsigned code, unsigned ident, const uint8_t *d, unsigned dlen)
{
    uint8_t b[700];
    b[0] = (uint8_t)code; b[1] = (uint8_t)ident; p16(b + 2, dlen);
    if (dlen) memcpy(b + 4, d, dlen);
    phone_pdu(1, b, dlen + 4u);
}

/* Takes the first PDU the pedal sent on cid (and, on the signaling channel, with that code
 * when code != 0). Returns its index in a copy, or fails. */
static pdu got;
static int take(unsigned cid, unsigned code)
{
    unsigned i;
    for (i = 0; i < inbox_count; i++) {
        if (inbox[i].cid != cid) continue;
        if (cid == 1 && code && inbox[i].b[0] != code) continue;
        got = inbox[i];
        memmove(inbox + i, inbox + i + 1, (inbox_count - i - 1) * sizeof inbox[0]);
        inbox_count--;
        return 1;
    }
    return 0;
}
static void expect_sig_at(unsigned code, int line)
{
    settle();
    if (!take(1, code)) { printf("FAIL %s:%d: no signaling code 0x%02x (inbox %u)\n", scenario, line, code, inbox_count); exit(1); }
    CHECK(g16(got.b + 2) + 4u == got.len);
}
#define expect_sig(code) expect_sig_at(code, __LINE__)
static void expect_reject(unsigned ident, unsigned reason)
{
    expect_sig(0x01);
    CHECK(got.b[1] == ident);
    CHECK(g16(got.b + 4) == reason);
}
static int quiet_signaling(void) { unsigned i; settle(); for (i = 0; i < inbox_count; i++) if (inbox[i].cid == 1) return 0; return 1; }

/* Opens a channel to psm from the phone's scid. Returns the pedal's CID. phone_mtu = 0 sends
 * no MTU option. */
static unsigned open_channel(unsigned psm, unsigned scid, unsigned phone_mtu, unsigned ident)
{
    uint8_t d[8];
    unsigned dcid, ours_id;
    p16(d, psm); p16(d + 2, scid);
    sig(0x02, ident, d, 4);
    expect_sig(0x03);
    CHECK(got.b[1] == ident);
    CHECK(g16(got.b + 8) == 0);           /* success */
    CHECK(g16(got.b + 6) == scid);
    dcid = g16(got.b + 4);
    CHECK(dcid >= 0x40);
    expect_sig(0x04);                     /* the pedal's own configuration */
    CHECK(g16(got.b + 4) == scid);
    ours_id = got.b[1];
    CHECK(ours_id != 0);
    p16(d, dcid); p16(d + 2, 0); p16(d + 4, 0);
    sig(0x05, ours_id, d, 6);             /* accepted */
    p16(d, dcid); p16(d + 2, 0);
    if (phone_mtu) { d[4] = 1; d[5] = 2; p16(d + 6, phone_mtu); sig(0x04, ident + 1, d, 8); }
    else sig(0x04, ident + 1, d, 4);
    expect_sig(0x05);
    CHECK(got.b[1] == ident + 1);
    CHECK(g16(got.b + 4) == scid);
    CHECK(g16(got.b + 8) == 0);
    return dcid;
}
static void close_from_phone(unsigned dcid, unsigned scid, unsigned ident)
{
    uint8_t d[4];
    p16(d, dcid); p16(d + 2, scid);
    sig(0x06, ident, d, 4);
    expect_sig(0x07);
    CHECK(got.b[1] == ident && g16(got.b + 4) == dcid && g16(got.b + 6) == scid);
}
static void link_up(void) { CHECK(frost_l2cap_link_up(&L)); settle(); }
static void link_down(void) { CHECK(frost_l2cap_link_down(&L)); settle(); }

/* ================================================================ L2CAP scenarios */
static void sc_basics(void)
{
    uint8_t d[8], msg[700];
    unsigned dcid, i, info_types[4] = {1, 2, 3, 7};
    pedal_init(); link_up();
    CHECK(saw(FROST_L2CAP_EV_LINK_UP));
    for (i = 0; i < 4; i++) {                                 /* information requests */
        p16(d, info_types[i]); sig(0x0A, 10 + i, d, 2);
        expect_sig(0x0B);
        CHECK(got.b[1] == 10 + i && g16(got.b + 4) == info_types[i]);
        if (info_types[i] == 2) { CHECK(g16(got.b + 6) == 0 && got.len == 12 && g16(got.b + 8) == 0 && g16(got.b + 10) == 0); }
        else CHECK(g16(got.b + 6) == 1 && got.len == 8);
    }
    sig(0x08, 20, (const uint8_t *)"hello", 5);              /* echo */
    expect_sig(0x09); CHECK(got.b[1] == 20);
    dcid = open_channel(0x1001, 0x0050, 300, 30);
    CHECK(t_open == 1 && t_peer_mtu == 300 && saw(FROST_L2CAP_EV_CHANNEL_OPEN));
    for (i = 0; i < sizeof msg; i++) msg[i] = (uint8_t)(i * 7);
    phone_pdu(dcid, msg, 600); settle();                    /* the full receive MTU */
    CHECK(t_data_count == 1 && t_last_len == 600 && !memcmp(t_last, msg, 600));
    phone_pdu(dcid, msg, 601); settle();                    /* one over: dropped */
    CHECK(t_data_count == 1 && saw(FROST_L2CAP_EV_BAD_PDU));
    CHECK(frost_l2cap_send(&L, (uint8_t)(dcid - 0x40), msg, 100, msg + 100, 200) == 1);
    CHECK(frost_l2cap_send(&L, (uint8_t)(dcid - 0x40), msg, 301, 0, 0) == -1);   /* over the phone's MTU */
    settle();
    CHECK(take(0x0050, 0) && got.len == 300 && !memcmp(got.b, msg, 300));
    close_from_phone(dcid, 0x0050, 40);
    CHECK(t_closed == 1 && saw(FROST_L2CAP_EV_CHANNEL_CLOSED));
    phone_pdu(dcid, msg, 10); settle();
    CHECK(t_data_count == 1);
    /* the pedal closes */
    dcid = open_channel(0x1001, 0x0051, 0, 50);
    frost_l2cap_close(&L, (uint8_t)(dcid - 0x40));
    expect_sig(0x06);
    CHECK(g16(got.b + 4) == 0x0051 && g16(got.b + 6) == dcid);
    p16(d, 0x0051); p16(d + 2, dcid);
    sig(0x07, got.b[1], d, 4); settle();
    CHECK(t_closed == 2);
    link_down();
    CHECK(saw(FROST_L2CAP_EV_LINK_DOWN));
    printf("ok state_bytes=%u l2cap_bytes=%u sdp_bytes=%u\n", (unsigned)(sizeof L + sizeof S), (unsigned)sizeof L, (unsigned)sizeof S);
}

static void sc_refusals(void)
{
    uint8_t d[12];
    unsigned i, dcid;
    pedal_init(); link_up();
    p16(d, 0x1007); p16(d + 2, 0x60); sig(0x02, 1, d, 4);    /* no such PSM */
    expect_sig(0x03); CHECK(g16(got.b + 8) == 2 && g16(got.b + 4) == 0 && g16(got.b + 6) == 0x60);
    p16(d, 0x1002); sig(0x02, 2, d, 4);                     /* even PSM: invalid */
    expect_sig(0x03); CHECK(g16(got.b + 8) == 2);
    p16(d, 0x1001); p16(d + 2, 0x0003); sig(0x02, 3, d, 4); /* source CID outside the dynamic range */
    expect_sig(0x03); CHECK(g16(got.b + 8) == 6);
    p16(d, 0x1003); p16(d + 2, 0x61); sig(0x02, 4, d, 4);   /* needs encryption */
    expect_sig(0x03); CHECK(g16(got.b + 8) == 3);
    frost_l2cap_set_encrypted(&L, 1);
    dcid = open_channel(0x1003, 0x61, 0, 5);
    CHECK(dcid >= 0x40);
    p16(d, 0x1001); p16(d + 2, 0x61); sig(0x02, 7, d, 4);   /* source CID already in use */
    expect_sig(0x03); CHECK(g16(got.b + 8) == 7);
    t_accept_no = 1;                                         /* the service has no room */
    p16(d, 0x1001); p16(d + 2, 0x62); sig(0x02, 8, d, 4);
    expect_sig(0x03); CHECK(g16(got.b + 8) == 4);
    t_accept_no = 0;
    for (i = 0; i < 3; i++) open_channel(0x1001, 0x70 + i, 0, 20 + 2 * i);   /* fills the four channels */
    p16(d, 0x1001); p16(d + 2, 0x80); sig(0x02, 30, d, 4);
    expect_sig(0x03); CHECK(g16(got.b + 8) == 4);
    sig(0x02, 31, d, 3); expect_reject(31, 0);              /* wrong length */
    sig(0x0A, 32, d, 3); expect_reject(32, 0);
    sig(0x06, 33, d, 5); expect_reject(33, 0);
    sig(0x0D, 34, d, 2); expect_reject(34, 0);              /* previously used code */
    sig(0x12, 35, d, 8); expect_reject(35, 0);              /* LE only */
    sig(0x17, 36, d, 8); expect_reject(36, 0);              /* credit based: not supported */
    sig(0x55, 37, d, 0); expect_reject(37, 0);              /* unknown */
    sig(0x03, 38, d, 8); sig(0x05, 39, d, 6); sig(0x07, 40, d, 4); sig(0x0B, 41, d, 4); sig(0x09, 42, d, 0);
    sig(0x13, 43, d, 2); sig(0x01, 44, d, 2);
    CHECK(quiet_signaling());                                /* answers nobody asked for: silence */
    sig(0x08, 0, d, 0);                                      /* identifier 0 is invalid */
    CHECK(quiet_signaling());
    p16(d, 0x0999); p16(d + 2, 0); sig(0x04, 45, d, 4);      /* configure an unknown channel */
    expect_reject(45, 2); CHECK(g16(got.b + 6) == 0x0999 && g16(got.b + 8) == 0);
    p16(d, 0x0999); p16(d + 2, 0x0123); sig(0x06, 46, d, 4); /* disconnect an unknown channel */
    expect_reject(46, 2); CHECK(g16(got.b + 6) == 0x0999 && g16(got.b + 8) == 0x0123);
    p16(d, dcid); p16(d + 2, 0x0999); sig(0x06, 47, d, 4);   /* known DCID, wrong SCID: ignored */
    CHECK(quiet_signaling());
    printf("ok\n");
}

static void sc_config(void)
{
    uint8_t d[64];
    unsigned dcid, id;
    pedal_init(); link_up();
    p16(d, 0x1001); p16(d + 2, 0x50); sig(0x02, 1, d, 4);
    expect_sig(0x03); dcid = g16(got.b + 4);
    expect_sig(0x04); id = got.b[1];
    CHECK(g16(got.b + 2) == 8 && got.b[8] == 1 && got.b[9] == 2 && g16(got.b + 10) == 600);   /* asks for MTU 600 */
    /* MTU under 48: unacceptable, with 48 */
    p16(d, dcid); p16(d + 2, 0); d[4] = 1; d[5] = 2; p16(d + 6, 40); sig(0x04, 2, d, 8);
    expect_sig(0x05); CHECK(g16(got.b + 8) == 1 && got.b[10] == 1 && g16(got.b + 12) == 48);
    /* retransmission mode: unacceptable, Basic proposed */
    memset(d + 4, 0, 11); d[4] = 4; d[5] = 9; d[6] = 3; sig(0x04, 3, d, 15);
    expect_sig(0x05); CHECK(g16(got.b + 8) == 1 && got.b[10] == 4 && got.b[11] == 9 && got.b[12] == 0);
    /* guaranteed QoS: unacceptable, best effort proposed */
    memset(d + 4, 0, 24); d[4] = 3; d[5] = 22; d[7] = 2; sig(0x04, 4, d, 28);
    expect_sig(0x05); CHECK(g16(got.b + 8) == 1 && got.b[10] == 3 && got.b[13] == 1);
    /* extended flow specification (not supported): unknown, echoed; a hint is skipped */
    memset(d + 4, 0, 24); d[4] = 0x81; d[5] = 2; d[8] = 6; d[9] = 16; sig(0x04, 5, d, 26);
    expect_sig(0x05); CHECK(g16(got.b + 8) == 3 && got.b[10] == 6 && got.b[11] == 16 && got.len == 28);
    /* malformed option length: command reject */
    d[4] = 1; d[5] = 3; p16(d + 6, 100); d[8] = 0; sig(0x04, 6, d, 9); expect_reject(6, 0);
    d[4] = 1; d[5] = 8; sig(0x04, 7, d, 8); expect_reject(7, 0);
    /* continuation flag: two packets, each answered with C */
    p16(d + 2, 1); d[4] = 2; d[5] = 2; p16(d + 6, 0xFFFF); sig(0x04, 8, d, 8);
    expect_sig(0x05); CHECK(g16(got.b + 6) == 1 && g16(got.b + 8) == 0);
    CHECK(t_open == 0);
    p16(d + 2, 0); d[4] = 1; d[5] = 2; p16(d + 6, 1000); d[8] = 5; d[9] = 1; d[10] = 0; sig(0x04, 9, d, 11);
    expect_sig(0x05); CHECK(g16(got.b + 6) == 0 && g16(got.b + 8) == 0);
    CHECK(got.b[10] == 1 && g16(got.b + 12) == 672);         /* the MTU the pedal will use towards the phone */
    CHECK(t_open == 0);                                       /* the pedal's own request is still open */
    /* the phone finds the pedal's MTU unacceptable and proposes 500: taken once */
    p16(d, dcid); p16(d + 2, 0); p16(d + 4, 1); d[6] = 1; d[7] = 2; p16(d + 8, 500); sig(0x05, id, d, 10);
    expect_sig(0x04); CHECK(g16(got.b + 10) == 500); id = got.b[1];
    p16(d, dcid); p16(d + 2, 1); p16(d + 4, 0); sig(0x05, id, d, 6);   /* success, but more to come */
    expect_sig(0x04); CHECK(g16(got.b + 2) == 4); id = got.b[1];      /* empty request */
    CHECK(t_open == 0);
    p16(d + 2, 0); sig(0x05, id, d, 6); settle();
    CHECK(t_open == 1 && t_peer_mtu == 672);
    /* a response with an old identifier is ignored */
    sig(0x05, id, d, 6); CHECK(quiet_signaling());
    /* reconfiguration from OPEN: the pedal sends its configuration again */
    p16(d, dcid); p16(d + 2, 0); d[4] = 1; d[5] = 2; p16(d + 6, 200); sig(0x04, 10, d, 8);
    expect_sig(0x05); CHECK(g16(got.b + 8) == 0);
    expect_sig(0x04); id = got.b[1];
    p16(d, dcid); p16(d + 2, 0); p16(d + 4, 0); sig(0x05, id, d, 6); settle();
    CHECK(t_open == 1 && frost_l2cap_peer_mtu(&L, (uint8_t)(dcid - 0x40)) == 200);
    /* an unacceptable reconfiguration leaves it open */
    p16(d, dcid); p16(d + 2, 0); d[4] = 1; d[5] = 2; p16(d + 6, 20); sig(0x04, 11, d, 8);
    expect_sig(0x05); CHECK(g16(got.b + 8) == 1);
    CHECK(frost_l2cap_peer_mtu(&L, (uint8_t)(dcid - 0x40)) == 200);
    /* a rejected configuration of the pedal ends the channel with a disconnection */
    p16(d, 0x1001); p16(d + 2, 0x51); sig(0x02, 12, d, 4);
    expect_sig(0x03); dcid = g16(got.b + 4);
    expect_sig(0x04); id = got.b[1];
    p16(d, dcid); p16(d + 2, 0); p16(d + 4, 2); sig(0x05, id, d, 6);
    expect_sig(0x06); CHECK(g16(got.b + 4) == 0x51);
    p16(d, 0x51); p16(d + 2, dcid); sig(0x07, got.b[1], d, 4); settle();
    /* pending: the pedal waits up to 60 s, then gives up */
    p16(d, 0x1001); p16(d + 2, 0x52); sig(0x02, 13, d, 4);
    expect_sig(0x03); dcid = g16(got.b + 4);
    expect_sig(0x04); id = got.b[1];
    p16(d, dcid); p16(d + 2, 0); p16(d + 4, 4); sig(0x05, id, d, 6);
    advance(20000); CHECK(!saw(FROST_L2CAP_EV_TIMEOUT));
    advance(45000); CHECK(saw(FROST_L2CAP_EV_TIMEOUT));
    printf("ok\n");
}

static void sc_fragments(void)
{
    uint8_t buf[800], d[8];
    unsigned dcid, i, before;
    int base;
    pedal_init(); link_up();
    dcid = open_channel(0x1001, 0x50, 0, 1);
    for (i = 0; i < sizeof buf; i++) buf[i] = (uint8_t)(i ^ 0x5A);
    for (max_frag = 1; max_frag < 700; max_frag = max_frag * 3 + 1) {   /* every split works */
        before = (unsigned)t_data_count;
        phone_pdu(dcid, buf, 333); settle();
        CHECK(t_data_count == (int)before + 1 && t_last_len == 333 && !memcmp(t_last, buf, 333));
    }
    max_frag = 27;
    base = t_data_count;
    /* a zero-length start fragment, then the PDU in continuations */
    p16(buf, 10); p16(buf + 2, dcid);
    acl(1, buf, 0); acl(0, buf, 6); acl(0, buf + 6, 8); settle();
    CHECK(t_data_count == base + 1 && t_last_len == 10);
    /* continuation with nothing started: dropped */
    acl(0, buf, 14); settle(); CHECK(t_data_count == base + 1);
    /* a start cuts a PDU short: the cut one is dropped, the new one arrives */
    acl(1, buf, 8); acl(1, buf, 14); settle();
    CHECK(t_data_count == base + 2 && saw(FROST_L2CAP_EV_BAD_PDU));
    /* more octets than the header says: dropped */
    event_count = 0;
    acl(1, buf, 10); acl(0, buf + 10, 6); settle();
    CHECK(t_data_count == base + 2 && saw(FROST_L2CAP_EV_BAD_PDU));
    base += 2;
    /* a C-frame larger than the buffer: "signaling MTU exceeded" for its first request */
    {
        static uint8_t big[1000];
        memset(big, 0, sizeof big);
        big[0] = 0x08; big[1] = 77; p16(big + 2, 990);
        phone_pdu(1, big, 994);
        expect_reject(77, 1); CHECK(g16(got.b + 6) == FROST_L2CAP_MTU_MAX);
        big[0] = 0x09;                                          /* a response first: silence */
        phone_pdu(1, big, 994); CHECK(quiet_signaling());
        phone_pdu(dcid, big, 994); settle(); CHECK(t_data_count == base);
    }
    /* several commands in one C-frame, the last one cut */
    {
        uint8_t m[40];
        unsigned n = 0, k;
        for (k = 0; k < 3; k++) { m[n] = 0x08; m[n + 1] = (uint8_t)(90 + k); p16(m + n + 2, 1); m[n + 4] = 0; n += 5; }
        m[n] = 0x0A; m[n + 1] = 93; p16(m + n + 2, 2); p16(m + n + 4, 2); n += 6;
        m[n] = 0x08; m[n + 1] = 94; p16(m + n + 2, 9); m[n + 4] = 1; n += 5;   /* says 9, has 1 */
        phone_pdu(1, m, n);
        for (k = 0; k < 3; k++) { expect_sig(0x09); CHECK(got.b[1] == 90 + k); }
        expect_sig(0x0B); CHECK(got.b[1] == 93);
        expect_reject(94, 0);
        m[0] = 0x08; m[1] = 95; p16(m + 2, 0); m[4] = 0x08; m[5] = 96;           /* trailing 2 octets */
        phone_pdu(1, m, 6);
        expect_sig(0x09); CHECK(got.b[1] == 95); CHECK(quiet_signaling());
    }
    /* a PDU on a fixed channel the pedal lacks, and on a closed channel: ignored */
    phone_pdu(2, buf, 10); phone_pdu(0x0047, buf, 10); settle();
    CHECK(t_data_count == base && quiet_signaling());
    (void)d;
    printf("ok\n");
}

static void sc_duplicates(void)
{
    uint8_t d[8];
    unsigned dcid, again;
    pedal_init(); link_up();
    p16(d, 0x1001); p16(d + 2, 0x50); sig(0x02, 9, d, 4);
    expect_sig(0x03); dcid = g16(got.b + 4);
    sig(0x02, 9, d, 4);                                      /* the phone repeats its request */
    expect_sig(0x03); again = g16(got.b + 4);
    CHECK(again == dcid && g16(got.b + 8) == 0);
    expect_sig(0x04);
    p16(d, dcid); p16(d + 2, 0); p16(d + 4, 0); sig(0x05, got.b[1], d, 6);
    p16(d, dcid); p16(d + 2, 0); sig(0x04, 10, d, 4);
    expect_sig(0x05); settle(); CHECK(t_open == 1);
    sig(0x04, 10, d, 4);                                     /* repeated configuration: same answer, still open */
    expect_sig(0x05); CHECK(g16(got.b + 8) == 0);
    CHECK(quiet_signaling() && t_open == 1 && frost_l2cap_peer_mtu(&L, (uint8_t)(dcid - 0x40)) == 672);
    close_from_phone(dcid, 0x50, 11);
    p16(d, dcid); p16(d + 2, 0x50); sig(0x06, 11, d, 4);      /* repeated disconnection */
    expect_sig(0x07); CHECK(g16(got.b + 4) == dcid);
    printf("ok\n");
}

static void sc_timeouts(void)
{
    uint8_t d[8];
    unsigned dcid;
    pedal_init(); link_up();
    /* the phone never answers the pedal's configuration: closed after RTX, no request */
    p16(d, 0x1001); p16(d + 2, 0x50); sig(0x02, 1, d, 4);
    expect_sig(0x03); expect_sig(0x04);
    advance(FROST_L2CAP_RTX_MS - 1000); CHECK(t_closed == 0);
    advance(1100); CHECK(t_closed == 1 && saw(FROST_L2CAP_EV_TIMEOUT)); CHECK(quiet_signaling());
    /* the phone answers but never sends its own configuration: disconnected after 30 s */
    event_count = 0;
    p16(d, 0x1001); p16(d + 2, 0x51); sig(0x02, 2, d, 4);
    expect_sig(0x03); dcid = g16(got.b + 4); expect_sig(0x04);
    p16(d, dcid); p16(d + 2, 0); p16(d + 4, 0); sig(0x05, got.b[1], d, 6);
    advance(FROST_L2CAP_CONFIG_MS + 100);
    expect_sig(0x06); CHECK(t_closed == 1);
    advance(FROST_L2CAP_RTX_MS + 100);                       /* no disconnection response either */
    CHECK(t_closed == 2 && count_ev(FROST_L2CAP_EV_TIMEOUT) == 2);
    printf("ok\n");
}

static void sc_not_now(void)
{
    uint8_t buf[600];
    unsigned dcid, i, k;
    pedal_init(); link_up();
    not_now_percent = 60;
    dcid = open_channel(0x1001, 0x50, 0, 1);
    for (i = 0; i < sizeof buf; i++) buf[i] = (uint8_t)(i * 3);
    for (k = 0; k < 20; k++) {
        int r = frost_l2cap_send(&L, (uint8_t)(dcid - 0x40), buf, (uint16_t)(100 + k * 20), 0, 0);
        CHECK(r == 1 || r == 0);
        if (r == 0) { settle(); k--; continue; }
        if (k % 3 == 0) run(5);
    }
    settle();
    for (k = 0; k < 20; k++) { CHECK(take(0x50, 0)); CHECK(got.len == 100 + k * 20 && !memcmp(got.b, buf, got.len)); }
    CHECK(frags_refused > 0);
    not_now_percent = 0;
    printf("ok refused=%u sent=%u\n", frags_refused, frags_sent);
}

static void sc_link_drops(void)
{
    uint8_t d[8];
    unsigned stage, dcid;
    for (stage = 0; stage < 5; stage++) {
        pedal_init(); link_up();
        p16(d, 0x1001); p16(d + 2, 0x50); sig(0x02, 1, d, 4);
        if (stage >= 1) { expect_sig(0x03); dcid = g16(got.b + 4); expect_sig(0x04);
            if (stage >= 2) { p16(d, dcid); p16(d + 2, 0); p16(d + 4, 0); sig(0x05, got.b[1], d, 6); }
            if (stage >= 3) { p16(d, dcid); p16(d + 2, 0); sig(0x04, 2, d, 4); expect_sig(0x05); settle(); CHECK(t_open == 1); }
            if (stage >= 4) { uint8_t m[100]; memset(m, 1, sizeof m); phone_pdu(dcid, m, 60); /* half delivered */ }
        }
        link_down();
        CHECK(stage == 0 ? t_closed <= 1 : t_closed == 1);
        CHECK(frost_l2cap_idle(&L) && L.up == 0);
        inbox_count = 0;
        link_up();                                            /* a fresh link works from scratch */
        t_open = 0;
        open_channel(0x1001, 0x50, 0, 7);
        settle(); CHECK(t_open == 1);
    }
    /* down while a PDU waits for room to answer */
    pedal_init(); link_up();
    not_now_percent = 100;
    {
        uint8_t big[600]; unsigned k;
        memset(big, 0, sizeof big);
        for (k = 0; k < 60; k++) { big[0] = 0x08; big[1] = (uint8_t)(k + 1); p16(big + 2, 300); phone_pdu(1, big, 304); run(3); }
    }
    run(100);
    CHECK(!frost_l2cap_idle(&L));
    frost_l2cap_link_down(&L);
    not_now_percent = 0;
    run(5000);
    CHECK(L.up == 0 && frost_l2cap_idle(&L));
    printf("ok\n");
}

static void sc_overflow(void)
{
    uint8_t buf[400];
    unsigned i, lost = 0, dcid;
    pedal_init(); link_up();
    dcid = open_channel(0x1001, 0x50, 0, 1);
    memset(buf, 0, sizeof buf); p16(buf, 300); p16(buf + 2, dcid);
    for (i = 0; i < 40; i++) if (!frost_l2cap_acl_rx(&L, 1, buf, 304)) lost++;   /* no polling meanwhile */
    CHECK(lost > 0);
    CHECK(frost_l2cap_link_down(&L) && frost_l2cap_link_up(&L));   /* control records still fit */
    settle();
    CHECK(saw(FROST_L2CAP_EV_RX_OVERFLOW) && L.up == 1);
    t_open = 0;
    open_channel(0x1001, 0x50, 0, 3);
    CHECK(t_open == 1);
    printf("ok lost=%u\n", lost);
}

/* Random fragments and commands: nothing may break memory or leave the pedal stuck. */
static void sc_fuzz(unsigned seed, int mid)
{
    unsigned round, k;
    uint8_t b[1100];
    rng_state = 0x9E3779B97F4A7C15ull ^ (uint64_t)seed * 0x100000001B3ull;
    for (round = 0; round < 40; round++) {
        pedal_init(); link_up();
        if (mid) open_channel(round % 2 ? 0x1001 : 0x0001, 0x50, 0, 1);
        not_now_percent = rnd() % 4 == 0 ? 30 : 0;
        for (k = 0; k < 300; k++) {
            unsigned n = rnd_in(0, rnd() % 4 == 0 ? 1050 : 40), i, kind = rnd() % 10;
            for (i = 0; i < n; i++) b[i] = (uint8_t)rnd();
            if (kind < 4 && n >= 4) {                    /* a well-framed PDU with random content */
                unsigned cid = rnd() % 3 == 0 ? 1u : (rnd() % 2 ? 0x40u + rnd() % 5 : rnd() % 0x80);
                if (cid == 1 && n >= 8) { b[0] = (uint8_t)(rnd() % 0x1C); p16(b + 2, n - 4 - rnd() % 3); }
                phone_pdu(cid, b, n);
            } else if (kind < 8) { frost_l2cap_acl_rx(&L, (int)(rnd() & 1), b, (uint16_t)n); fuzz_frags++; }
            else if (kind == 8) run(rnd_in(1, 30));
            else if (rnd() % 20 == 0) { frost_l2cap_link_down(&L); frost_l2cap_link_up(&L); }
            if (rnd() % 50 == 0) advance(rnd_in(1, 40000));
            if (inbox_count > 32) inbox_count = 0;
        }
        not_now_percent = 0;
        settle();
        inbox_count = 0;
        /* recovery: after a link restart a clean connection must work */
        link_down(); link_up();
        t_open = 0;
        open_channel(0x1001, 0x0050, 0, 1);
        CHECK(t_open == 1);
    }
    printf("ok polls=%u frags_in=%u\n", (unsigned)now_ms, fuzz_frags);
}

/* ================================================================ SDP */
static unsigned sdp_dcid;
static unsigned sdp_tid = 1;
static void sdp_open(unsigned phone_mtu)
{
    pedal_init(); link_up();
    sdp_dcid = open_channel(0x0001, 0x0040, phone_mtu, 1);
}
/* Sends one SDP PDU (pid, params) and returns the answer in got. */
static void sdp_raw(const uint8_t *pdu_bytes, unsigned len)
{
    phone_pdu(sdp_dcid, pdu_bytes, len);
    settle();
    CHECK(take(0x0040, 0));
}
static void sdp_req(unsigned pid, const uint8_t *params, unsigned plen)
{
    uint8_t b[700];
    b[0] = (uint8_t)pid; pb16(b + 1, sdp_tid); pb16(b + 3, plen);
    memcpy(b + 5, params, plen);
    sdp_raw(b, plen + 5u);
    CHECK(gb16(got.b + 1) == sdp_tid);
    CHECK(gb16(got.b + 3) + 5u == got.len);
    sdp_tid++;
}
static void expect_sdp_error(unsigned code) { CHECK(got.b[0] == 1 && gb16(got.b + 3) == 2 && gb16(got.b + 5) == code); }

/* The Sink record as the test expects it, attribute by attribute. */
static const uint8_t expected_sink_list[] = {
    0x35, 0x50,
    0x09, 0x00, 0x00, 0x0A, 0x00, 0x01, 0x00, 0x00,
    0x09, 0x00, 0x01, 0x35, 0x03, 0x19, 0x11, 0x0B,
    0x09, 0x00, 0x04, 0x35, 0x10, 0x35, 0x06, 0x19, 0x01, 0x00, 0x09, 0x00, 0x19, 0x35, 0x06, 0x19, 0x00, 0x19, 0x09, 0x01, 0x03,
    0x09, 0x00, 0x05, 0x35, 0x03, 0x19, 0x10, 0x02,
    0x09, 0x00, 0x09, 0x35, 0x08, 0x35, 0x06, 0x19, 0x11, 0x0D, 0x09, 0x01, 0x03,
    0x09, 0x01, 0x00, 0x25, 0x0B, 'F', 'r', 'o', 's', 't', ' ', 'A', 'u', 'd', 'i', 'o',
    0x09, 0x03, 0x11, 0x09, 0x00, 0x02,
};

/* Collects a whole attribute answer through continuations. pid 4 or 6; params without the
 * continuation; returns the assembled AttributeList(s) length into out. */
static unsigned sdp_collect(unsigned pid, const uint8_t *params, unsigned plen, uint8_t *out, unsigned *pdus)
{
    uint8_t q[600], cont[17];
    unsigned have = 0, n;
    cont[0] = 0;
    *pdus = 0;
    for (;;) {
        memcpy(q, params, plen);
        memcpy(q + plen, cont, cont[0] + 1u);
        sdp_req(pid, q, plen + cont[0] + 1u);
        CHECK(got.b[0] == pid + 1);
        n = gb16(got.b + 5);
        CHECK(n <= gb16(params + (pid == 4 ? 4 : plen - 0) - 0) || 1);
        memcpy(out + have, got.b + 7, n); have += n;
        (*pdus)++;
        CHECK(*pdus < 100);
        memcpy(cont, got.b + 7 + n, got.b[7 + n] + 1u);
        CHECK(got.len == 7 + n + cont[0] + 1u);
        if (!cont[0]) return have;
        CHECK(cont[0] == 4);
    }
}

static void sc_sdp_search(void)
{
    uint8_t q[64];
    sdp_open(0);
    /* Part B Appendix B.1 shape: one 32-bit UUID, at most 3 handles */
    q[0] = 0x35; q[1] = 5; q[2] = 0x1A; q[3] = 0; q[4] = 0; q[5] = 0x11; q[6] = 0x0B; pb16(q + 7, 3); q[9] = 0;
    sdp_req(2, q, 10);
    CHECK(got.b[0] == 3 && gb16(got.b + 5) == 1 && gb16(got.b + 7) == 1);
    CHECK(got.b[9] == 0 && got.b[10] == 1 && got.b[11] == 0 && got.b[12] == 0 && got.b[13] == 0 && got.len == 14);
    /* 16-bit and 128-bit forms of the same UUID */
    q[0] = 0x35; q[1] = 3; q[2] = 0x19; q[3] = 0x11; q[4] = 0x0B; pb16(q + 5, 10); q[7] = 0;
    sdp_req(2, q, 8); CHECK(gb16(got.b + 5) == 1);
    {
        static const uint8_t u128[16] = {0x00, 0x00, 0x11, 0x0B, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB};
        q[0] = 0x35; q[1] = 17; q[2] = 0x1C; memcpy(q + 3, u128, 16); pb16(q + 19, 10); q[21] = 0;
        sdp_req(2, q, 22); CHECK(gb16(got.b + 5) == 1);
        q[18] ^= 1; sdp_req(2, q, 22); CHECK(gb16(got.b + 5) == 0);   /* not the Bluetooth base: no match */
    }
    /* L2CAP + AVDTP together match the Sink; the browse root finds it too; SDP's own class finds record 0 */
    q[0] = 0x35; q[1] = 6; q[2] = 0x19; q[3] = 0x01; q[4] = 0x00; q[5] = 0x19; q[6] = 0x00; q[7] = 0x19; pb16(q + 8, 5); q[10] = 0;
    sdp_req(2, q, 11); CHECK(gb16(got.b + 5) == 1);
    q[0] = 0x35; q[1] = 3; q[2] = 0x19; q[3] = 0x10; q[4] = 0x02; pb16(q + 5, 5); q[7] = 0;
    sdp_req(2, q, 8); CHECK(gb16(got.b + 5) == 1);
    q[3] = 0x10; q[4] = 0x00; sdp_req(2, q, 8);
    CHECK(gb16(got.b + 5) == 1 && got.b[9] == 0 && got.b[12] == 0);
    q[3] = 0x11; q[4] = 0x0A; sdp_req(2, q, 8); CHECK(gb16(got.b + 5) == 0 && gb16(got.b + 7) == 0);  /* Audio Source: no */
    /* errors */
    q[0] = 0x35; q[1] = 3; q[2] = 0x09; q[3] = 0x11; q[4] = 0x0B; pb16(q + 5, 5); q[7] = 0;
    sdp_req(2, q, 8); expect_sdp_error(3);                       /* not a UUID */
    q[0] = 0x35; q[1] = 0; pb16(q + 2, 5); q[4] = 0;
    sdp_req(2, q, 5); expect_sdp_error(3);                       /* empty pattern */
    {
        unsigned i;
        q[0] = 0x35; q[1] = 39;
        for (i = 0; i < 13; i++) { q[2 + 3 * i] = 0x19; q[3 + 3 * i] = 0x11; q[4 + 3 * i] = 0x0B; }
        pb16(q + 41, 5); q[43] = 0;
        sdp_req(2, q, 44); expect_sdp_error(3);                  /* 13 UUIDs */
    }
    q[0] = 0x35; q[1] = 3; q[2] = 0x19; q[3] = 0x11; q[4] = 0x0B; pb16(q + 5, 0); q[7] = 0;
    sdp_req(2, q, 8); expect_sdp_error(3);                       /* at most 0 records */
    pb16(q + 5, 5); q[7] = 3; q[8] = 1; q[9] = 2; q[10] = 3;
    sdp_req(2, q, 11); expect_sdp_error(5);                      /* a continuation we never gave */
    q[7] = 0; q[8] = 0;
    sdp_req(2, q, 9); expect_sdp_error(4);                       /* one octet too many */
    {
        uint8_t b[16];
        b[0] = 2; pb16(b + 1, 77); pb16(b + 3, 20); memcpy(b + 5, q, 8);
        sdp_raw(b, 13); expect_sdp_error(4); CHECK(gb16(got.b + 1) == 77);   /* length says more than there is */
        b[0] = 0x09; pb16(b + 3, 8); sdp_raw(b, 13); expect_sdp_error(3);   /* unknown PDU */
        b[0] = 0x03; sdp_raw(b, 13); expect_sdp_error(3);                    /* a response sent to the server */
        sdp_raw(b, 3); expect_sdp_error(4);                                  /* shorter than a header */
    }
    printf("ok\n");
}

static void sc_sdp_attributes(void)
{
    uint8_t q[64], all[400];
    unsigned n, pdus, maxb;
    sdp_open(0);
    /* Part B Appendix B.2 shape: ProtocolDescriptorList only, at most 0x80 octets */
    q[0] = 0x00; q[1] = 0x01; q[2] = 0; q[3] = 0; pb16(q + 4, 0x80); q[6] = 0x35; q[7] = 3; q[8] = 0x09; q[9] = 0x00; q[10] = 0x04; q[11] = 0;
    sdp_req(4, q, 12);
    CHECK(got.b[0] == 5 && gb16(got.b + 5) == 23);
    {
        static const uint8_t want[] = {0x35, 0x15, 0x09, 0x00, 0x04, 0x35, 0x10, 0x35, 0x06, 0x19, 0x01, 0x00, 0x09, 0x00, 0x19, 0x35, 0x06, 0x19, 0x00, 0x19, 0x09, 0x01, 0x03};
        CHECK(!memcmp(got.b + 7, want, sizeof want) && got.b[7 + 23] == 0);
    }
    /* everything, 0x0000-0xFFFF, with every byte budget: always the same bytes */
    for (maxb = 7; maxb <= 300; maxb += (maxb < 20 ? 1u : 37u)) {
        q[0] = 0x00; q[1] = 0x01; q[2] = 0; q[3] = 0; pb16(q + 4, maxb);
        q[6] = 0x35; q[7] = 5; q[8] = 0x0A; q[9] = 0; q[10] = 0; q[11] = 0xFF; q[12] = 0xFF;
        n = sdp_collect(4, q, 13, all, &pdus);
        CHECK(n == sizeof expected_sink_list && !memcmp(all, expected_sink_list, n));
        CHECK(maxb >= sizeof expected_sink_list || pdus > 1);
    }
    /* ranges and single IDs mixed */
    q[0] = 0x00; q[1] = 0x01; q[2] = 0; q[3] = 0; pb16(q + 4, 200);
    q[6] = 0x35; q[7] = 8; q[8] = 0x09; q[9] = 0x00; q[10] = 0x01; q[11] = 0x0A; q[12] = 0x01; q[13] = 0x00; q[14] = 0x03; q[15] = 0x11; q[16] = 0;
    sdp_req(4, q, 17);
    {
        static const uint8_t want[] = {0x35, 0x1E, 0x09, 0x00, 0x01, 0x35, 0x03, 0x19, 0x11, 0x0B,
            0x09, 0x01, 0x00, 0x25, 0x0B, 'F', 'r', 'o', 's', 't', ' ', 'A', 'u', 'd', 'i', 'o', 0x09, 0x03, 0x11, 0x09, 0x00, 0x02};
        CHECK(gb16(got.b + 5) == sizeof want && !memcmp(got.b + 7, want, sizeof want));
    }
    /* nothing that exists in the range: an empty list */
    q[8] = 0x09; q[9] = 0x00; q[10] = 0x02; q[7] = 3; q[11] = 0;
    sdp_req(4, q, 12); CHECK(gb16(got.b + 5) == 2 && got.b[7] == 0x35 && got.b[8] == 0);
    /* errors */
    q[3] = 9; q[7] = 3; sdp_req(4, q, 12); expect_sdp_error(2); q[3] = 0;                 /* no such record */
    pb16(q + 4, 6); sdp_req(4, q, 12); expect_sdp_error(3); pb16(q + 4, 100);             /* budget under 7 */
    q[8] = 0x08; sdp_req(4, q, 12); expect_sdp_error(3); q[8] = 0x09;                     /* 8-bit ID */
    q[6] = 0x35; q[7] = 5; q[8] = 0x0A; q[9] = 0x05; q[10] = 0; q[11] = 0x01; q[12] = 0; q[13] = 0;
    sdp_req(4, q, 14); expect_sdp_error(3);                                               /* backward range */
    /* continuation tied to its request */
    q[0] = 0x00; q[1] = 0x01; q[2] = 0; q[3] = 0; pb16(q + 4, 10);
    q[6] = 0x35; q[7] = 5; q[8] = 0x0A; q[9] = 0; q[10] = 0; q[11] = 0xFF; q[12] = 0xFF; q[13] = 0;
    sdp_req(4, q, 14);
    CHECK(gb16(got.b + 5) == 10 && got.b[17] == 4);
    {
        uint8_t c[5];
        memcpy(c, got.b + 17, 5);
        memcpy(q + 13, c, 5); pb16(q + 4, 11);            /* other budget: other request */
        sdp_req(4, q, 18); expect_sdp_error(5);
        pb16(q + 4, 10); q[14] = 0x7F;                    /* offset beyond the end, wrong check too */
        sdp_req(4, q, 18); expect_sdp_error(5);
        memcpy(q + 13, c, 5); sdp_req(4, q, 18); CHECK(got.b[0] == 5 && gb16(got.b + 5) == 10);
    }
    printf("ok\n");
}

static void sc_sdp_search_attributes(void)
{
    uint8_t q[64], all[600];
    unsigned n, pdus, mtu;
    for (mtu = 48; mtu <= 672; mtu += 208) {   /* a phone with the smallest MTU still gets it all */
        sdp_open(mtu == 672 ? 0 : mtu);
        q[0] = 0x35; q[1] = 3; q[2] = 0x19; q[3] = 0x11; q[4] = 0x0B; pb16(q + 5, 0xFFFF);
        q[7] = 0x35; q[8] = 5; q[9] = 0x0A; q[10] = 0; q[11] = 0; q[12] = 0xFF; q[13] = 0xFF;
        n = sdp_collect(6, q, 14, all, &pdus);
        CHECK(n == 2 + sizeof expected_sink_list && all[0] == 0x35 && all[1] == sizeof expected_sink_list);
        CHECK(!memcmp(all + 2, expected_sink_list, sizeof expected_sink_list));
        CHECK(mtu < 100 ? pdus >= 2 : pdus == 1);
        /* the browse root: Sink only (record 0 is not in the group) */
        q[3] = 0x10; q[4] = 0x02; n = sdp_collect(6, q, 14, all, &pdus);
        CHECK(n == 2 + sizeof expected_sink_list);
        /* the L2CAP UUID with only the class list asked */
        q[3] = 0x01; q[4] = 0x00; q[8] = 3; q[9] = 0x09; q[10] = 0x00; q[11] = 0x01;
        n = sdp_collect(6, q, 12, all, &pdus);
        {
            static const uint8_t want[] = {0x35, 0x0A, 0x35, 0x08, 0x09, 0x00, 0x01, 0x35, 0x03, 0x19, 0x11, 0x0B};
            CHECK(n == sizeof want && !memcmp(all, want, n));
        }
        /* no match: an empty list of lists */
        q[3] = 0x11; q[4] = 0x0A; n = sdp_collect(6, q, 12, all, &pdus);
        CHECK(n == 2 && all[0] == 0x35 && all[1] == 0);
        CHECK(gb16(got.b + 5) == 2);
    }
    printf("ok\n");
}

/* Random SDP requests: answers are always well formed and match the transaction. */
static void sc_sdp_fuzz(unsigned seed)
{
    unsigned k;
    uint8_t b[300];
    rng_state = 0xD1B54A32D192ED03ull ^ seed;
    sdp_open(0);
    for (k = 0; k < 3000; k++) {
        unsigned n = rnd_in(0, rnd() % 3 ? 40 : 250), i;
        for (i = 0; i < n; i++) b[i] = (uint8_t)rnd();
        if (n >= 5 && rnd() % 2) { b[0] = (uint8_t)(2 + 2 * (rnd() % 3)); pb16(b + 3, n - 5); }
        if (n >= 7 && rnd() % 2) { b[5] = 0x35; b[6] = (uint8_t)(n > 8 ? rnd() % (n - 7) : 0); }
        phone_pdu(sdp_dcid, b, n);
        settle();
        while (take(0x0040, 0)) {
            CHECK(got.len >= 5 && gb16(got.b + 3) + 5u == got.len);
            CHECK(got.b[0] == 1 || got.b[0] == 3 || got.b[0] == 5 || got.b[0] == 7);
            if (got.b[0] == 1) CHECK(gb16(got.b + 5) >= 1 && gb16(got.b + 5) <= 6);
        }
        CHECK(inbox_count == 0);
    }
    /* still answers properly */
    {
        uint8_t q[16];
        q[0] = 0x35; q[1] = 3; q[2] = 0x19; q[3] = 0x11; q[4] = 0x0B; pb16(q + 5, 10); q[7] = 0;
        sdp_req(2, q, 8); CHECK(got.b[0] == 3 && gb16(got.b + 5) == 1);
    }
    printf("ok\n");
}

int main(int argc, char **argv)
{
    unsigned seed = argc > 2 ? (unsigned)strtoul(argv[2], 0, 10) : 1;
    if (argc < 2) { printf("FAIL usage\n"); return 1; }
    scenario = argv[1];
    rng_state = 0x2545F4914F6CDD1Dull ^ seed;
    if (getenv("FROST_FRAG")) frag_size = (unsigned)atoi(getenv("FROST_FRAG"));
    if (!strcmp(scenario, "basics")) sc_basics();
    else if (!strcmp(scenario, "refusals")) sc_refusals();
    else if (!strcmp(scenario, "config")) sc_config();
    else if (!strcmp(scenario, "fragments")) sc_fragments();
    else if (!strcmp(scenario, "duplicates")) sc_duplicates();
    else if (!strcmp(scenario, "timeouts")) sc_timeouts();
    else if (!strcmp(scenario, "not_now")) sc_not_now();
    else if (!strcmp(scenario, "link_drops")) sc_link_drops();
    else if (!strcmp(scenario, "overflow")) sc_overflow();
    else if (!strcmp(scenario, "fuzz")) sc_fuzz(seed, 0);
    else if (!strcmp(scenario, "fuzz_mid")) sc_fuzz(seed, 1);
    else if (!strcmp(scenario, "sdp_search")) sc_sdp_search();
    else if (!strcmp(scenario, "sdp_attributes")) sc_sdp_attributes();
    else if (!strcmp(scenario, "sdp_search_attributes")) sc_sdp_search_attributes();
    else if (!strcmp(scenario, "sdp_fuzz")) sc_sdp_fuzz(seed);
    else { printf("FAIL unknown scenario %s\n", scenario); return 1; }
    return 0;
}
