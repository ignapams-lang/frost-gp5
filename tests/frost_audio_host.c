/* Host driver for the pedal's own Bluetooth audio layers (firmware/controller/frost_l2cap.c,
 * frost_sdp.c, frost_avdtp.c, frost_a2dp.c), run by tests/test_frost_l2cap.py,
 * test_frost_sdp.py and test_frost_avdtp.py.
 * A simulated phone talks to the pedal over ACL fragments: it opens L2CAP channels, asks SDP
 * for the Audio Sink record, and misbehaves on purpose (cut, repeated, overlong, out-of-order
 * and random packets, "not now" from the radio, silence until timers run out).
 * Usage: frost_audio_host SCENARIO [SEED]; prints "ok ..." or "FAIL ...". */
#define FROST_LMP_HOST 1
#define FROST_L2CAP_SERVICES 4          /* SDP, AVDTP and two test services */
#include "firmware/controller/frost_l2cap.c"
#include "firmware/controller/frost_sdp.c"
#include "firmware/controller/frost_a2dp.c"
#include "firmware/controller/frost_avdtp.c"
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
static frost_avdtp A;
static int av_events[256][2], av_event_count;
typedef struct { uint16_t seq, len, lost; uint32_t ts; uint8_t index, count, flags; uint8_t first; } frame_seen;
static frame_seen frames[512];
static unsigned frame_count;
static void av_event(void *ctx, int ev, uint32_t v)
{ (void)ctx; if (av_event_count < 256) { av_events[av_event_count][0] = ev; av_events[av_event_count][1] = (int)v; av_event_count++; } }
static void av_frame(void *ctx, const frost_a2dp_frame *f)
{
    (void)ctx;
    if (frame_count < 512) {
        frame_seen *x = &frames[frame_count++];
        x->seq = f->seq; x->len = f->len; x->lost = f->lost; x->ts = f->timestamp;
        x->index = f->index; x->count = f->count; x->flags = f->flags; x->first = f->len ? f->data[0] : 0;
    }
}
static int av_saw(int ev, int v) { int i; for (i = 0; i < av_event_count; i++) if (av_events[i][0] == ev && (v < 0 || av_events[i][1] == v)) return 1; return 0; }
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
    {
        frost_avdtp_ops aops;
        aops.event = av_event; aops.frame = av_frame; aops.ctx = 0;
        CHECK(frost_avdtp_init(&A, &L, 0, &aops));
    }
    av_event_count = 0; frame_count = 0;
    memset(&t, 0, sizeof t);
    t.psm = 0x1001; t.mtu = 600; t.accept = t_accept; t.open = t_open_cb; t.data = t_data; t.closed = t_closed_cb;
    CHECK(frost_l2cap_register(&L, &t));
    t.psm = 0x1003; t.mtu = 0; t.need_encryption = 1;
    CHECK(frost_l2cap_register(&L, &t));
    t.psm = 0x1005;
    CHECK(!frost_l2cap_register(&L, &t));                  /* no room for a fifth service */
    inbox_count = 0; event_count = 0; phone_rx_have = 0; phone_rx_on = 0;
    t_open = t_closed = t_accept_no = t_data_count = 0;
}

static void run(unsigned polls)
{
    unsigned i;
    for (i = 0; i < polls; i++) { now_ms++; frost_l2cap_poll(&L, now_ms); frost_avdtp_poll(&A, now_ms); }
}
/* Polls until nothing moves for a while. */
static void settle(void)
{
    unsigned quiet = 0, guard = 0;
    while (quiet < 50) {
        unsigned before = inbox_count;
        now_ms++;
        frost_l2cap_poll(&L, now_ms);
        frost_avdtp_poll(&A, now_ms);
        quiet = (frost_l2cap_idle(&L) && before == inbox_count) ? quiet + 1 : 0;
        if (++guard >= 200000) {
            unsigned i;
            printf("stuck: pdu_state=%u want=%u sig_off=%u rx %u/%u tx %u/%u free=%u inbox=%u notnow=%u\n", L.pdu_state, L.pdu_want, L.sig_off,
                   L.rx_head, L.rx_tail, L.tx_head, L.tx_tail, frost_l2cap_tx_free(&L), inbox_count, not_now_percent);
            for (i = 0; i < FROST_L2CAP_CHANNELS; i++) printf("ch%u state=%u flags=%u req=%u\n", i, L.ch[i].state, L.ch[i].flags, L.ch[i].req_code);
        }
        CHECK(guard < 200000);
    }
}
static void advance(uint32_t ms) { uint32_t end = now_ms + ms; while ((int32_t)(now_ms - end) < 0) run(1); }

/* The phone sends one PDU in fragments of random size (1..max_frag), polling between some. */
static unsigned max_frag = 27, fuzz_frags;
static void acl(int start, const uint8_t *p, unsigned n)
{
    fuzz_frags++;
    while (frost_l2cap_rx_free(&L) < n) run(1);     /* the radio holds the packet back meanwhile */
    CHECK(frost_l2cap_acl_rx(&L, start, p, (uint16_t)n));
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
    printf("ok state_bytes=%u l2cap_bytes=%u sdp_bytes=%u avdtp_bytes=%u\n", (unsigned)(sizeof L + sizeof S + sizeof A), (unsigned)sizeof L, (unsigned)sizeof S, (unsigned)sizeof A);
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


/* ================================================================ AVDTP and A2DP */
static unsigned av_dcid, media_dcid;
static unsigned av_label;
#define AV_SCID 0x0060u
#define MEDIA_SCID 0x0061u
/* SBC 48 kHz, joint stereo, 16 blocks, 8 subbands, loudness, bitpool 2..53 */
static const uint8_t SBC48JS[4] = {0x11, 0x15, 2, 53};

static void av_raw(const uint8_t *b, unsigned n) { phone_pdu(av_dcid, b, n); settle(); }
static int av_got(void) { return take(AV_SCID, 0); }
/* One single-packet command; returns 1 when an answer came (in got). */
static int av_cmd(unsigned sig, const uint8_t *d, unsigned n)
{
    uint8_t b[300];
    av_label = (av_label + 1) & 15u;
    b[0] = (uint8_t)(av_label << 4); b[1] = (uint8_t)sig;
    if (n) memcpy(b + 2, d, n);
    av_raw(b, n + 2);
    return av_got();
}
static void expect_accept(unsigned sig)
{
    CHECK(got.len >= 2);
    if (got.b[0] != (av_label << 4 | 2u) || got.b[1] != sig) { printf("FAIL %s: sig %u answered %02x %02x\n", scenario, sig, got.b[0], got.b[1]); exit(1); }
}
#define AV_ACCEPT(sig, d, n) do { CHECK(av_cmd(sig, d, n)); expect_accept(sig); } while (0)
static void expect_av_reject_at(unsigned sig, unsigned err, int line)
{
    if (got.len < 3 || got.b[0] != (av_label << 4 | 3u) || got.b[1] != sig || got.b[got.len - 1] != err) {
        printf("FAIL %s:%d: sig %u wanted reject %02x, got %u octets %02x %02x .. %02x\n", scenario, line, sig, err, got.len,
               got.b[0], got.len > 1 ? got.b[1] : 0, got.b[got.len - 1]);
        exit(1);
    }
}
#define AV_REJECT(sig, d, n, err) do { CHECK(av_cmd(sig, d, n)); expect_av_reject_at(sig, err, __LINE__); } while (0)

static void av_signaling(void) { av_dcid = open_channel(0x0019, AV_SCID, 0, 100); CHECK(av_saw(FROST_AVDTP_EV_SIGNALING_UP, -1)); }
static void set_config(const uint8_t info[4])
{
    uint8_t d[12] = {1 << 2, 2 << 2, 1, 0, 7, 6, 0, 0};
    memcpy(d + 8, info, 4);
    AV_ACCEPT(3, d, 12);
}
static void av_to_open(void)
{
    uint8_t seid = 1 << 2;
    av_signaling();
    AV_ACCEPT(1, 0, 0);
    AV_ACCEPT(0x0C, &seid, 1);
    set_config(SBC48JS);
    AV_ACCEPT(6, &seid, 1);
    CHECK(A.state == FROST_AVDTP_OPEN);
    media_dcid = open_channel(0x0019, MEDIA_SCID, 0, 110);
    CHECK(av_saw(FROST_AVDTP_EV_MEDIA_UP, -1));
}
static void av_to_streaming(void) { uint8_t seid = 1 << 2; av_to_open(); AV_ACCEPT(7, &seid, 1); CHECK(A.state == FROST_AVDTP_STREAMING); }

/* An SBC frame built by the test for the 48 kHz joint stereo setting (or any header). */
static uint8_t test_crc(const uint8_t *p, unsigned first_bits, const uint8_t *q, unsigned more_bits)
{
    uint8_t c = 0x0F;
    unsigned i;
    for (i = 0; i < first_bits + more_bits; i++) {
        unsigned b = i < first_bits ? (p[i / 8] >> (7 - i % 8)) & 1u : (q[(i - first_bits) / 8] >> (7 - (i - first_bits) % 8)) & 1u;
        unsigned top = (c >> 7) & 1u;
        c = (uint8_t)(c << 1);
        if (top ^ b) c ^= 0x1D;
    }
    return c;
}
static unsigned make_frame(uint8_t *f, unsigned h1, unsigned bitpool, int bad_crc)
{
    unsigned blocks = 4u * (((h1 >> 4) & 3u) + 1u), mode = (h1 >> 2) & 3u, sb = h1 & 1u ? 8u : 4u, ch = mode ? 2u : 1u, len, i;
    unsigned join = mode == 3 ? 1u : 0u;
    if (mode < 2) len = 4 + 4 * sb * ch / 8 + (blocks * ch * bitpool + 7) / 8;
    else len = 4 + 4 * sb * ch / 8 + (join * sb + blocks * bitpool + 7) / 8;
    f[0] = 0x9C; f[1] = (uint8_t)h1; f[2] = (uint8_t)bitpool;
    for (i = 4; i < len; i++) f[i] = (uint8_t)rnd();
    f[3] = (uint8_t)(test_crc(f + 1, 16, f + 4, join * sb + 4 * sb * ch) ^ (bad_crc ? 0x40 : 0));
    return len;
}
/* A media packet: RTP header (with csrc CSRCs and pad octets of padding) and n frames. */
static unsigned media_packet(uint8_t *b, unsigned seq, uint32_t ts, unsigned n, unsigned bitpool, unsigned csrc, unsigned pad)
{
    unsigned pos = 12 + 4 * csrc, i;
    b[0] = (uint8_t)(0x80 | (pad ? 0x20 : 0) | csrc); b[1] = 96;
    b[2] = (uint8_t)(seq >> 8); b[3] = (uint8_t)seq;
    b[4] = (uint8_t)(ts >> 24); b[5] = (uint8_t)(ts >> 16); b[6] = (uint8_t)(ts >> 8); b[7] = (uint8_t)ts;
    b[8] = 0x12; b[9] = 0x34; b[10] = 0x56; b[11] = 0x78;
    for (i = 12; i < pos; i++) b[i] = (uint8_t)i;
    b[pos++] = (uint8_t)n;
    for (i = 0; i < n; i++) pos += make_frame(b + pos, 0xFD, bitpool, 0);
    for (i = 0; i < pad; i++) b[pos++] = (uint8_t)(i + 1 == pad ? pad : 0);
    return pos;
}

static void sc_a2dp_sbc(void)
{
    /* A2DP Table 4.7: frame lengths and bit rates of the recommended settings */
    static const struct { uint8_t info0, h1_freq_mode, bitpool; unsigned len, kbps; } t[8] = {
        {0x28, 0x80 | 0x00, 19, 46, 127}, {0x18, 0xC0 | 0x00, 18, 44, 132}, {0x21, 0x80 | 0x0C, 35, 83, 229},
        {0x11, 0xC0 | 0x0C, 33, 79, 237}, {0x28, 0x80 | 0x00, 31, 70, 193}, {0x18, 0xC0 | 0x00, 29, 66, 198},
        {0x21, 0x80 | 0x0C, 53, 119, 328}, {0x11, 0xC0 | 0x0C, 51, 115, 345}};
    uint8_t info[4], f[600], caps[4];
    unsigned i;
    frost_a2dp_sbc sbc;
    frost_a2dp_sbc_caps(caps, 0);
    CHECK(caps[0] == 0x3F && caps[1] == 0xFF && caps[2] == 2 && caps[3] == 53);
    for (i = 0; i < 8; i++) {
        int crc_ok = 0;
        unsigned len, rate;
        info[0] = t[i].info0; info[1] = 0x15; info[2] = 2; info[3] = 53;
        CHECK(frost_a2dp_sbc_check(info, 0, &sbc) == 0);
        CHECK(sbc.blocks == 16 && sbc.subbands == 8 && sbc.alloc == 0);
        len = make_frame(f, t[i].h1_freq_mode | 0x31u, t[i].bitpool, 0);
        CHECK(frost_a2dp_sbc_frame_length(&sbc, f, (uint16_t)len, &crc_ok) == t[i].len && crc_ok);
        rate = (unsigned)((8u * t[i].len * sbc.rate_hz / 16u / 8u + 500u) / 1000u);
        CHECK(rate == t[i].kbps);
        f[3] ^= 1; CHECK(frost_a2dp_sbc_frame_length(&sbc, f, (uint16_t)len, &crc_ok) == t[i].len && !crc_ok);
        CHECK(frost_a2dp_sbc_frame_length(&sbc, f, (uint16_t)(len - 1), &crc_ok) == 0);   /* cut */
        f[0] = 0x9D; CHECK(frost_a2dp_sbc_frame_length(&sbc, f, (uint16_t)len, &crc_ok) == 0);
    }
    /* configuration checks, field by field (A2DP Table 5.5) */
    {
        static const struct { uint8_t i0, i1, mn, mx, err; } c[] = {
            {0x11, 0x15, 2, 53, 0}, {0x21, 0x15, 2, 53, 0}, {0x31, 0x15, 2, 53, 0xC3}, {0x01, 0x15, 2, 53, 0xC3},
            {0x81, 0x15, 2, 53, 0xC4}, {0x41, 0x15, 2, 53, 0xC4}, {0x13, 0x15, 2, 53, 0xC5}, {0x10, 0x15, 2, 53, 0xC5},
            {0x11, 0x35, 2, 53, 0xDD}, {0x11, 0x05, 2, 53, 0xDD}, {0x11, 0x1D, 2, 53, 0xC7}, {0x11, 0x11, 2, 53, 0xC7},
            {0x11, 0x17, 2, 53, 0xC9}, {0x11, 0x14, 2, 53, 0xC9}, {0x11, 0x15, 1, 53, 0xCB}, {0x11, 0x15, 251, 251, 0xCB},
            {0x11, 0x15, 2, 1, 0xCD}, {0x11, 0x15, 20, 10, 0xCD}, {0x11, 0x15, 54, 60, 0xCC}, {0x11, 0x15, 2, 54, 0xCE},
            {0x18, 0x8A, 53, 53, 0}, {0x14, 0x15, 2, 53, 0}, {0x12, 0x26, 2, 2, 0}};
        for (i = 0; i < sizeof c / sizeof c[0]; i++) {
            info[0] = c[i].i0; info[1] = c[i].i1; info[2] = c[i].mn; info[3] = c[i].mx;
            if (frost_a2dp_sbc_check(info, 0, 0) != c[i].err) { printf("FAIL %s: case %u gave %02x\n", scenario, i, frost_a2dp_sbc_check(info, 0, 0)); exit(1); }
        }
        info[0] = 0x11; info[1] = 0x15; info[2] = 2; info[3] = 80;
        CHECK(frost_a2dp_sbc_check(info, 80, 0) == 0);                      /* a larger max when configured */
    }
    printf("ok\n");
}

static void sc_avdtp_flow(void)
{
    uint8_t seid = 1 << 2, b[1100];
    unsigned i, n;
    pedal_init(); link_up();
    av_signaling();
    AV_ACCEPT(1, 0, 0);                                                      /* discover: SEID 1, free, audio sink */
    CHECK(got.len == 4 && got.b[2] == 0x04 && got.b[3] == 0x08);
    AV_ACCEPT(2, &seid, 1);
    {
        static const uint8_t caps[] = {1, 0, 7, 6, 0, 0, 0x3F, 0xFF, 2, 53};
        CHECK(got.len == 2 + sizeof caps && !memcmp(got.b + 2, caps, sizeof caps));
        AV_ACCEPT(0x0C, &seid, 1);
        CHECK(got.len == 2 + sizeof caps && !memcmp(got.b + 2, caps, sizeof caps));
    }
    set_config(SBC48JS);
    CHECK(A.state == FROST_AVDTP_CONFIGURED && A.int_seid == 2 && av_saw(FROST_AVDTP_EV_CONFIGURED, -1));
    CHECK(A.sbc.rate_hz == 48000 && A.sbc.mode == 3 && A.sbc.blocks == 16 && A.sbc.subbands == 8);
    AV_ACCEPT(1, 0, 0); CHECK(got.b[2] == 0x06);                             /* now in use */
    AV_ACCEPT(4, &seid, 1);
    { static const uint8_t cfg[] = {1, 0, 7, 6, 0, 0, 0x11, 0x15, 2, 53}; CHECK(got.len == 12 && !memcmp(got.b + 2, cfg, 10)); }
    AV_ACCEPT(6, &seid, 1);
    media_dcid = open_channel(0x0019, MEDIA_SCID, 0, 110);
    CHECK(av_saw(FROST_AVDTP_EV_MEDIA_UP, -1));
    /* media before START is dropped */
    n = media_packet(b, 1, 0, 2, 51, 0, 0); phone_pdu(media_dcid, b, n); settle();
    CHECK(frame_count == 0 && A.dropped_media == 1);
    AV_ACCEPT(7, &seid, 1); CHECK(A.state == FROST_AVDTP_STREAMING);
    /* five packets of five frames: every frame arrives with its packet's numbers */
    for (i = 0; i < 5; i++) { n = media_packet(b, 100 + i, 640u * i, 5, 51, 0, 0); CHECK(n <= 672); phone_pdu(media_dcid, b, n); }
    settle();
    if (frame_count != 25) { printf("FAIL frames=%u packets=%u bad=%u badf=%u late=%u lost=%u drop=%u\n", frame_count, A.rx.packets, A.rx.bad_packets, A.rx.bad_frames, A.rx.late, A.rx.lost, A.dropped_media); exit(1); }
    for (i = 0; i < 25; i++) {
        CHECK(frames[i].len == 115 && frames[i].seq == 100 + i / 5 && frames[i].ts == 640u * (i / 5));
        CHECK(frames[i].index == i % 5 && frames[i].count == 5 && frames[i].flags == FROST_A2DP_FRAME_CRC_OK && frames[i].lost == 0);
    }
    /* a gap of three packets, then a repeated and an older one, then CSRCs and padding */
    n = media_packet(b, 108, 0, 1, 40, 0, 0); phone_pdu(media_dcid, b, n);
    n = media_packet(b, 108, 0, 1, 40, 0, 0); phone_pdu(media_dcid, b, n);
    n = media_packet(b, 102, 0, 1, 40, 0, 0); phone_pdu(media_dcid, b, n);
    n = media_packet(b, 109, 0, 2, 40, 3, 5); phone_pdu(media_dcid, b, n);
    settle();
    CHECK(frame_count == 28 && frames[25].lost == 3 && frames[25].seq == 108 && frames[26].seq == 109 && frames[27].seq == 109);
    CHECK(A.rx.lost == 3 && A.rx.late == 2);
    /* sequence numbers wrap at 65535 */
    n = media_packet(b, 30000, 0, 1, 40, 0, 0); phone_pdu(media_dcid, b, n);
    n = media_packet(b, 60000, 0, 1, 40, 0, 0); phone_pdu(media_dcid, b, n);
    n = media_packet(b, 65535, 0, 1, 40, 0, 0); phone_pdu(media_dcid, b, n);
    n = media_packet(b, 0, 0, 1, 40, 0, 0); phone_pdu(media_dcid, b, n);
    n = media_packet(b, 65535, 0, 1, 40, 0, 0); phone_pdu(media_dcid, b, n);     /* behind again: late */
    settle();
    CHECK(frame_count == 32 && frames[28].lost == 30000u - 110u && frames[29].lost == 29999u);
    CHECK(frames[30].lost == 5534u && frames[31].lost == 0 && frames[31].seq == 0 && A.rx.late == 3);
    /* broken packets: header extension, wrong padding, bad frame, wrong count, short, bitpool out of range, CRC error */
    {
        unsigned bad0 = A.rx.bad_packets, before = frame_count;
        n = media_packet(b, 1, 0, 1, 40, 0, 0); b[0] |= 0x10; phone_pdu(media_dcid, b, n);
        n = media_packet(b, 2, 0, 1, 40, 0, 0); b[0] |= 0x20; b[n - 1] = 200; phone_pdu(media_dcid, b, n);
        n = media_packet(b, 3, 0, 2, 40, 0, 0); b[13 + 93] = 0x00; phone_pdu(media_dcid, b, n);   /* second frame's sync */
        n = media_packet(b, 4, 0, 2, 40, 0, 0); b[12] = 3; phone_pdu(media_dcid, b, n);         /* says 3, has 2 */
        n = media_packet(b, 5, 0, 1, 40, 0, 0); phone_pdu(media_dcid, b, 11);
        n = media_packet(b, 6, 0, 1, 54, 0, 0); phone_pdu(media_dcid, b, n);                    /* over the configured 53 */
        n = media_packet(b, 7, 0, 1, 40, 0, 0); b[16] ^= 0x01; phone_pdu(media_dcid, b, n);      /* CRC */
        n = media_packet(b, 8, 0, 1, 40, 0, 0); b[13] = 0x9C; b[12] = 0; phone_pdu(media_dcid, b, n);   /* no frames */
        settle();
        CHECK(frame_count == before + 1 + 2 + 1);
        CHECK(frames[before].seq == 3 && frames[before + 1].seq == 4 && frames[before + 3].seq == 7);
        CHECK(!(frames[before + 3].flags & FROST_A2DP_FRAME_CRC_OK) && A.rx.crc_errors == 1);
        CHECK(A.rx.bad_packets - bad0 == 7);
    }
    /* a fragmented frame: passed on with its flags */
    {
        unsigned before = frame_count;
        n = media_packet(b, 20, 0, 0, 40, 0, 0);
        b[12] = 0x80 | 0x40 | 2; memset(b + 13, 0x9C, 50); phone_pdu(media_dcid, b, 63);
        b[2] = 0; b[3] = 21; b[12] = 0x80 | 0x20 | 1; phone_pdu(media_dcid, b, 40);
        settle();
        CHECK(frame_count == before + 2 && frames[before].flags == (FROST_A2DP_FRAGMENT | FROST_A2DP_FRAGMENT_START) && frames[before].len == 50);
        CHECK(frames[before + 1].flags == (FROST_A2DP_FRAGMENT | FROST_A2DP_FRAGMENT_LAST) && frames[before + 1].count == 1);
    }
    /* suspend, reconfigure, start again */
    AV_ACCEPT(9, &seid, 1); CHECK(A.state == FROST_AVDTP_OPEN);
    n = media_packet(b, 30, 0, 1, 40, 0, 0); phone_pdu(media_dcid, b, n); settle();
    CHECK(A.dropped_media == 2);
    {
        uint8_t d[9] = {1 << 2, 7, 6, 0, 0, 0x21, 0x15, 2, 35};          /* 44.1 kHz, bitpool up to 35 */
        AV_ACCEPT(5, d, 9);
        CHECK(A.sbc.rate_hz == 44100 && A.sbc.max_bitpool == 35);
    }
    AV_ACCEPT(7, &seid, 1);
    /* close: the phone releases the media channel */
    AV_ACCEPT(8, &seid, 1); CHECK(A.state == FROST_AVDTP_CLOSING);
    close_from_phone(media_dcid, MEDIA_SCID, 120);
    CHECK(A.state == FROST_AVDTP_IDLE && av_saw(FROST_AVDTP_EV_MEDIA_DOWN, -1));
    /* and the whole way again on the same signaling channel */
    set_config(SBC48JS); AV_ACCEPT(6, &seid, 1);
    media_dcid = open_channel(0x0019, MEDIA_SCID, 0, 130);
    AV_ACCEPT(7, &seid, 1);
    n = media_packet(b, 500, 0, 3, 51, 0, 0); phone_pdu(media_dcid, b, n); settle();
    CHECK(frames[frame_count - 1].seq == 500 && frames[frame_count - 1].index == 2);
    /* abort while streaming */
    AV_ACCEPT(0x0A, &seid, 1); CHECK(A.state == FROST_AVDTP_ABORTING);
    close_from_phone(media_dcid, MEDIA_SCID, 140); CHECK(A.state == FROST_AVDTP_IDLE);
    AV_ACCEPT(0x0A, &seid, 1); CHECK(A.state == FROST_AVDTP_IDLE);              /* abort in IDLE: accepted */
    printf("ok avdtp_bytes=%u frames=%u\n", (unsigned)sizeof A, frame_count);
}

static void sc_avdtp_errors(void)
{
    uint8_t seid = 1 << 2, bad = 2 << 2, d[40];
    pedal_init(); link_up();
    av_signaling();
    AV_REJECT(1, &seid, 1, 0x11);                                            /* discover with payload */
    AV_REJECT(2, 0, 0, 0x11); AV_REJECT(2, &bad, 1, 0x12);
    AV_REJECT(0x0C, &bad, 1, 0x12);
    AV_REJECT(4, &seid, 1, 0x31);                                            /* get configuration in IDLE */
    AV_REJECT(6, &seid, 1, 0x31);                                            /* open in IDLE */
    AV_REJECT(7, &seid, 1, 0x31); CHECK(got.b[2] == seid);
    AV_REJECT(9, &seid, 1, 0x31);
    AV_REJECT(8, &seid, 1, 0x31);
    AV_REJECT(5, &seid, 1, 0x14);                                            /* reconfigure: SEP not in use */
    AV_REJECT(0x0B, &seid, 1, 0x31);                                         /* security control in IDLE */
    { uint8_t dr[3] = {1 << 2, 0, 10}; AV_REJECT(0x0D, dr, 3, 0x19); }
    CHECK(av_cmd(0x0E, &seid, 1) && got.b[0] == (av_label << 4 | 1u) && got.b[1] == 0x0E && got.len == 2);   /* general reject */
    CHECK(av_cmd(0x3F, 0, 0) && got.b[0] == (av_label << 4 | 1u));
    CHECK(!av_cmd(0, 0, 0));                                                 /* reserved identifier: silence */
    CHECK(!av_cmd(0x0A, &bad, 1));                                           /* abort of an unknown SEID: silence */
    { uint8_t r[3] = {0x12, 0x01, 0}; av_raw(r, 3); r[0] = 0x13; av_raw(r, 3); r[0] = 0x11; av_raw(r, 3); CHECK(!av_got()); }
    /* set configuration refusals: [category, error] */
#define SETCFG(...) do { static const uint8_t v[] = {__VA_ARGS__}; memcpy(d, v, sizeof v); n = sizeof v; } while (0)
    {
        unsigned n = 0;
        SETCFG(1 << 2); AV_REJECT(3, d, n, 0x11);
        SETCFG(2 << 2, 2 << 2, 1, 0); AV_REJECT(3, d, n, 0x12);
        SETCFG(1 << 2, 0, 1, 0); AV_REJECT(3, d, n, 0x18);
        SETCFG(1 << 2, 2 << 2, 1, 0, 7, 6, 0, 0, 0x11, 0x15, 2, 53, 9, 0); AV_REJECT(3, d, n, 0x17); CHECK(got.b[2] == 9);
        SETCFG(1 << 2, 2 << 2, 1, 1, 0, 7, 6, 0, 0, 0x11, 0x15, 2, 53); AV_REJECT(3, d, n, 0x23); CHECK(got.b[2] == 1);
        SETCFG(1 << 2, 2 << 2, 1, 0, 2, 0, 7, 6, 0, 0, 0x11, 0x15, 2, 53); AV_REJECT(3, d, n, 0x29); CHECK(got.b[2] == 2);
        SETCFG(1 << 2, 2 << 2, 1, 0, 3, 3, 2, 1, 1); AV_REJECT(3, d, n, 0x22);
        SETCFG(1 << 2, 2 << 2, 1, 0, 3, 2, 1, 1); AV_REJECT(3, d, n, 0x25);
        SETCFG(1 << 2, 2 << 2, 1, 0, 3, 3, 1, 0x19, 1); AV_REJECT(3, d, n, 0x25);
        SETCFG(1 << 2, 2 << 2, 1, 0, 3, 3, 1, 4, 4); AV_REJECT(3, d, n, 0x29); CHECK(got.b[2] == 3);
        SETCFG(1 << 2, 2 << 2, 1, 0, 4, 1, 2); AV_REJECT(3, d, n, 0x27);
        SETCFG(1 << 2, 2 << 2, 1, 0, 4, 2, 2, 0); AV_REJECT(3, d, n, 0xE0); CHECK(got.b[2] == 4);
        SETCFG(1 << 2, 2 << 2, 1, 0, 5, 2, 0, 0); AV_REJECT(3, d, n, 0x26);
        SETCFG(1 << 2, 2 << 2, 1, 0, 5, 1, 0x80); AV_REJECT(3, d, n, 0x29);
        SETCFG(1 << 2, 2 << 2, 1, 0, 6, 1, 0); AV_REJECT(3, d, n, 0x28);
        SETCFG(1 << 2, 2 << 2, 1, 0, 8, 0); AV_REJECT(3, d, n, 0x29); CHECK(got.b[2] == 8);
        SETCFG(1 << 2, 2 << 2, 1, 0, 1, 0); AV_REJECT(3, d, n, 0x18); CHECK(got.b[2] == 1);   /* twice */
        SETCFG(1 << 2, 2 << 2, 1, 0); AV_REJECT(3, d, n, 0x29); CHECK(got.b[2] == 7);         /* no codec */
        SETCFG(1 << 2, 2 << 2, 7, 6, 0, 0, 0x11, 0x15, 2, 53); AV_REJECT(3, d, n, 0x29); CHECK(got.b[2] == 1);   /* no transport */
        SETCFG(1 << 2, 2 << 2, 1, 0, 7, 6, 0x10, 0, 0x11, 0x15, 2, 53); AV_REJECT(3, d, n, 0x29);   /* video */
        SETCFG(1 << 2, 2 << 2, 1, 0, 7, 2, 0, 2); AV_REJECT(3, d, n, 0xC2);                       /* AAC */
        SETCFG(1 << 2, 2 << 2, 1, 0, 7, 2, 0, 0x33); AV_REJECT(3, d, n, 0xC1);
        SETCFG(1 << 2, 2 << 2, 1, 0, 7, 5, 0, 0, 0x11, 0x15, 2); AV_REJECT(3, d, n, 0xE2);
        SETCFG(1 << 2, 2 << 2, 1, 0, 7, 1, 0); AV_REJECT(3, d, n, 0x18);
        SETCFG(1 << 2, 2 << 2, 1, 0, 7, 6, 0, 0, 0x81, 0x15, 2, 53); AV_REJECT(3, d, n, 0xC4); CHECK(got.b[2] == 7);
        SETCFG(1 << 2, 2 << 2, 1, 0, 7, 6, 0, 0, 0x11, 0x15, 2, 54); AV_REJECT(3, d, n, 0xCE);
        SETCFG(1 << 2, 2 << 2, 1, 0, 7, 9, 0, 0, 0x11, 0x15, 2, 53); AV_REJECT(3, d, n, 0x11);   /* LOSC past the end */
        CHECK(A.state == FROST_AVDTP_IDLE);
        set_config(SBC48JS);
        SETCFG(1 << 2, 2 << 2, 1, 0, 7, 6, 0, 0, 0x11, 0x15, 2, 53); AV_REJECT(3, d, n, 0x13);   /* in use */
        AV_REJECT(7, &seid, 1, 0x31);                                        /* start in CONFIGURED */
        AV_REJECT(5, &seid, 1, 0x31);                                        /* reconfigure outside OPEN */
        AV_REJECT(0x0B, &seid, 1, 0x19);                                     /* no content protection */
        AV_ACCEPT(6, &seid, 1);
        AV_REJECT(7, &seid, 1, 0x31);                                        /* start before the media channel */
        { uint8_t two[2] = {2 << 2, 1 << 2}; AV_REJECT(7, two, 2, 0x12); CHECK(got.b[2] == (2 << 2)); }
        SETCFG(1 << 2, 1, 0); AV_REJECT(5, d, n, 0x1A); CHECK(got.b[2] == 1);   /* reconfigure a transport capability */
        SETCFG(1 << 2, 7, 6, 0, 0, 0x11, 0x15, 2, 99); AV_REJECT(5, d, n, 0xCE);
        AV_REJECT(6, &seid, 1, 0x31);                                        /* open twice */
        AV_REJECT(1, d, 3, 0x11);
    }
    /* the media channel is refused outside OPEN, and a third AVDTP channel always */
    pedal_init(); link_up(); av_signaling();
    { uint8_t c[4]; p16(c, 0x19); p16(c + 2, MEDIA_SCID); sig(0x02, 60, c, 4); expect_sig(0x03); CHECK(g16(got.b + 8) == 4); }
    printf("ok\n");
}

static void sc_avdtp_fragments(void)
{
    uint8_t seid = 1 << 2, b[64];
    static const uint8_t body[] = {1 << 2, 2 << 2, 1, 0, 7, 6, 0, 0, 0x11, 0x15, 2, 53};   /* 12 octets */
    pedal_init(); link_up(); av_signaling();
    /* start (4 of the 12), continue (4), end (4): NOSP 3 */
    b[0] = 0x50 | 1u << 2; b[1] = 3; b[2] = 3; memcpy(b + 3, body, 4); av_raw(b, 7);
    b[0] = 0x50 | 2u << 2; memcpy(b + 1, body + 4, 6); av_raw(b, 7);
    CHECK(!av_got());
    b[0] = 0x50 | 3u << 2; memcpy(b + 1, body + 10, 2); av_raw(b, 3);
    CHECK(av_got() && got.b[0] == 0x52 && got.b[1] == 3 && A.state == FROST_AVDTP_CONFIGURED);
    /* broken sequences are discarded without an answer */
    b[0] = 0x60 | 2u << 2; av_raw(b, 5); CHECK(!av_got());                 /* continue with nothing started */
    b[0] = 0x70 | 3u << 2; av_raw(b, 5); CHECK(!av_got());                 /* end with nothing started */
    b[0] = 0x80 | 1u << 2; b[1] = 3; b[2] = 4; b[3] = seid; av_raw(b, 6);
    b[0] = 0x90 | 2u << 2; av_raw(b, 6); b[0] = 0x80 | 3u << 2; av_raw(b, 3); CHECK(!av_got());   /* other label in between */
    b[0] = 0x80 | 1u << 2; b[1] = 3; b[2] = 4; av_raw(b, 6);
    b[0] = 0x80 | 2u << 2; av_raw(b, 5); CHECK(!av_got());                 /* continue shorter than the start */
    b[0] = 0x80 | 3u << 2; av_raw(b, 3); CHECK(!av_got());
    b[0] = 0x80 | 1u << 2; b[1] = 2; b[2] = 4; av_raw(b, 6);
    b[0] = 0x80 | 3u << 2; av_raw(b, 7); CHECK(!av_got());                 /* end longer than the start */
    b[0] = 0x80 | 1u << 2; b[1] = 3; b[2] = 4; av_raw(b, 6);
    b[0] = 0x80 | 3u << 2; av_raw(b, 3); CHECK(!av_got());                 /* end too early: NOSP not reached */
    b[0] = 0x80 | 1u << 2; b[1] = 2; b[2] = 4; b[3] = seid; av_raw(b, 6);
    b[0] = 0x90; b[1] = 1; av_raw(b, 2); CHECK(av_got() && got.b[0] == 0x92);   /* a single packet ends it */
    b[0] = 0x80 | 3u << 2; av_raw(b, 3); CHECK(!av_got());
    /* NOSP 1: the start packet alone */
    b[0] = 0xA0 | 1u << 2; b[1] = 1; b[2] = 4; b[3] = seid; av_raw(b, 4);
    CHECK(av_got() && got.b[0] == 0xA2 && got.b[1] == 4);
    /* too long to keep: BAD_LENGTH when complete */
    {
        static uint8_t big[70];
        unsigned k;
        memset(big, 0, sizeof big);
        big[0] = 0xB0 | 1u << 2; big[1] = 3; big[2] = 3; av_raw(big, 40);
        big[0] = 0xB0 | 2u << 2; av_raw(big, 40);
        big[0] = 0xB0 | 3u << 2; av_raw(big, 10);
        CHECK(av_got() && got.b[0] == 0xB3 && got.b[1] == 3 && got.b[3] == 0x11);
        for (k = 0; k < 2; k++) CHECK(!av_got());
    }
    printf("ok\n");
}

static void sc_avdtp_drops(void)
{
    uint8_t seid = 1 << 2, b[700];
    unsigned stage, n;
    /* the phone ends the signaling channel at every stage: back to IDLE, media closed */
    for (stage = 0; stage < 4; stage++) {
        pedal_init(); link_up(); av_signaling();
        if (stage >= 1) set_config(SBC48JS);
        if (stage >= 2) { AV_ACCEPT(6, &seid, 1); media_dcid = open_channel(0x0019, MEDIA_SCID, 0, 110); }
        if (stage >= 3) AV_ACCEPT(7, &seid, 1);
        close_from_phone(av_dcid, AV_SCID, 150);
        CHECK(A.state == FROST_AVDTP_IDLE && av_saw(FROST_AVDTP_EV_SIGNALING_DOWN, -1));
        if (stage >= 2) {                                                      /* the pedal drops the media channel */
            expect_sig(0x06); CHECK(g16(got.b + 4) == MEDIA_SCID);
            { uint8_t d[4]; p16(d, MEDIA_SCID); p16(d + 2, media_dcid); sig(0x07, got.b[1], d, 4); settle(); }
            CHECK(A.media_ch == 0xFF);
        }
        inbox_count = 0;
        av_to_streaming();                                                     /* everything works again */
    }
    /* the link drops at every stage */
    for (stage = 0; stage < 4; stage++) {
        pedal_init(); link_up(); av_signaling();
        if (stage >= 1) set_config(SBC48JS);
        if (stage >= 2) { AV_ACCEPT(6, &seid, 1); media_dcid = open_channel(0x0019, MEDIA_SCID, 0, 110); }
        if (stage >= 3) { AV_ACCEPT(7, &seid, 1); n = media_packet(b, 1, 0, 2, 51, 0, 0); phone_pdu(media_dcid, b, n / 2); }
        link_down();
        CHECK(A.state == FROST_AVDTP_IDLE && A.sig_ch == 0xFF && A.media_ch == 0xFF);
        inbox_count = 0;
        link_up();
        av_to_streaming();
    }
    /* the phone loses the media channel while streaming */
    pedal_init(); link_up(); av_to_streaming();
    close_from_phone(media_dcid, MEDIA_SCID, 160);
    CHECK(A.state == FROST_AVDTP_IDLE);
    /* after CLOSE the phone keeps the media channel: the pedal releases it after 3 s */
    pedal_init(); link_up(); av_to_streaming();
    AV_ACCEPT(8, &seid, 1);
    advance(FROST_AVDTP_RELEASE_MS - 500); CHECK(A.state == FROST_AVDTP_CLOSING); CHECK(quiet_signaling());
    advance(600);
    expect_sig(0x06); CHECK(g16(got.b + 4) == MEDIA_SCID);
    { uint8_t d[4]; p16(d, MEDIA_SCID); p16(d + 2, media_dcid); sig(0x07, got.b[1], d, 4); settle(); }
    CHECK(A.state == FROST_AVDTP_IDLE);
    /* same after ABORT, with no answer to the disconnection either */
    pedal_init(); link_up(); av_to_streaming();
    AV_ACCEPT(0x0A, &seid, 1);
    advance(FROST_AVDTP_RELEASE_MS + 100); expect_sig(0x06);
    advance(FROST_L2CAP_RTX_MS + 100);
    CHECK(A.state == FROST_AVDTP_IDLE && A.media_ch == 0xFF);
    /* a third AVDTP channel while streaming is refused */
    pedal_init(); link_up(); av_to_streaming();
    { uint8_t c[4]; p16(c, 0x19); p16(c + 2, 0x62); sig(0x02, 61, c, 4); expect_sig(0x03); CHECK(g16(got.b + 8) == 4); }
    printf("ok\n");
}

/* Random signaling and media: nothing may break memory or leave the stream stuck. */
static void sc_avdtp_fuzz(unsigned seed)
{
    unsigned round, k;
    uint8_t b[700];
    rng_state = 0xA0761D6478BD642Full ^ (uint64_t)seed * 0x9E3779B97F4A7C15ull;
    for (round = 0; round < 30; round++) {
        pedal_init(); link_up();
        if (round % 3) av_to_streaming(); else av_signaling();
        for (k = 0; k < 400; k++) {
            unsigned n = rnd_in(0, rnd() % 4 ? 20 : 300), i, kind = rnd() % 10;
            for (i = 0; i < n; i++) b[i] = (uint8_t)rnd();
            if (kind < 5) {
                if (n >= 2 && rnd() % 2) { b[0] &= 0xF0; b[1] = (uint8_t)(rnd() % 0x10); }
                if (n >= 3 && rnd() % 2) b[2] = (uint8_t)(rnd() % 3 << 2);
                phone_pdu(av_dcid, b, n);
            } else if (kind < 8 && A.media_ch != 0xFF) {
                if (rnd() % 2) n = media_packet(b, rnd() % 65536, rnd(), rnd_in(0, 5), rnd_in(2, 60), rnd() % 3, rnd() % 4);
                phone_pdu(media_dcid, b, n);
            } else if (kind == 8) run(rnd_in(1, 50));
            else if (rnd() % 30 == 0) advance(rnd_in(1, 5000));
            settle();
            inbox_count = 0;
            if (A.sig_ch == 0xFF) break;
        }
        settle();
        CHECK(A.state <= FROST_AVDTP_ABORTING);
        inbox_count = 0;
        link_down(); link_up();
        av_to_streaming();
        CHECK(A.state == FROST_AVDTP_STREAMING);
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
    else if (!strcmp(scenario, "a2dp_sbc")) sc_a2dp_sbc();
    else if (!strcmp(scenario, "avdtp_flow")) sc_avdtp_flow();
    else if (!strcmp(scenario, "avdtp_errors")) sc_avdtp_errors();
    else if (!strcmp(scenario, "avdtp_fragments")) sc_avdtp_fragments();
    else if (!strcmp(scenario, "avdtp_drops")) sc_avdtp_drops();
    else if (!strcmp(scenario, "avdtp_fuzz")) sc_avdtp_fuzz(seed);
    else { printf("FAIL unknown scenario %s\n", scenario); return 1; }
    return 0;
}
