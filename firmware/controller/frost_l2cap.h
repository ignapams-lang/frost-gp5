#ifndef FROST_L2CAP_H
#define FROST_L2CAP_H
/*
 * L2CAP of the pedal's own BR/EDR Bluetooth stack: Basic L2CAP mode over the one ACL-U
 * logical link that the phone starts. Written from the public Bluetooth Core
 * Specification v5.4, Vol 3 Part A (L2CAP). The link manager (frost_lmp.h, its own task)
 * and the radio are below this layer; SDP (frost_sdp.h) and AVDTP (frost_avdtp.h) are
 * above it.
 *
 * What it does
 *  - Recombines the radio's ACL fragments (start / continuation) into L2CAP PDUs and
 *    fragments its own PDUs for the radio (Part A 7.2, Vol 2 Part B 6.6.2).
 *  - Signaling channel 0x0001 (Part A 4): connection request (the pedal accepts, it never
 *    starts a channel), configuration in both directions with MTU, flush timeout, QoS
 *    (best effort only), retransmission and flow control (Basic mode only), FCS and
 *    continuation flag; disconnection both ways, echo, information (connectionless MTU,
 *    extended features, fixed channels) and command reject with the reason the
 *    specification gives. Several commands in one C-frame are handled one at a time.
 *  - Dynamic channels 0x0040 + index on PSMs that upper layers register. Each service sets
 *    its receive MTU (48..FROST_L2CAP_MTU_MAX) and may ask for an encrypted link
 *    ("security block" otherwise). Several channels may share one PSM (AVDTP signaling and
 *    media); the service accepts or refuses each one.
 *  - Timers: RTX on every request the pedal sends (FROST_L2CAP_RTX_MS, inside the 1-60 s
 *    the specification allows). The ACL link has an infinite flush timeout, so on expiry
 *    the channel goes straight to CLOSED without a duplicate request (Part A 6.2.1). A
 *    channel that is still configuring after FROST_L2CAP_CONFIG_MS is disconnected
 *    (implementation choice; the specification leaves it open).
 *  - Duplicate requests (same identifier) get the same response again.
 *  - Not implemented: Enhanced Retransmission, Streaming, Flow Control and Retransmission
 *    modes, extended flow specification, the connectionless channel, fixed channels other
 *    than signaling, credit-based modes and LE. They are refused as Part A says.
 *
 * Rules
 *  - No registers, no heap, no floating point, no recursion. Everything lives in
 *    frost_l2cap (see FROST_L2CAP_* sizes below).
 *  - frost_l2cap_acl_rx(), frost_l2cap_link_up() and frost_l2cap_link_down() may be called
 *    from one interrupt: they only copy into a single-producer byte ring. Everything else
 *    runs from frost_l2cap_poll() in the main loop, which handles at most one queued
 *    fragment, one signaling command or one delivered PDU, and up to FROST_L2CAP_TX_BURST
 *    outgoing fragments per call.
 *  - Upper layers are called from frost_l2cap_poll(). A delivered PDU points into the
 *    recombination buffer and is valid only during the call. Before delivering, L2CAP
 *    waits until FROST_L2CAP_TX_RESERVE bytes of the send ring are free, so an upper layer
 *    can always answer.
 *
 * How it hooks to the link manager (frost_lmp.h): call frost_l2cap_link_up() when the LMP
 * reports FROST_LMP_EV_CONNECTED, frost_l2cap_set_encrypted() on FROST_LMP_EV_ENCRYPTION_ON
 * / _OFF, and frost_l2cap_link_down() on FROST_LMP_EV_LINK_DOWN. The radio passes ACL-U
 * payloads (LLID 10 = start, 01 = continuation) to frost_l2cap_acl_rx().
 *
 * Byte order: L2CAP fields are little-endian (Part A 1.4 / 3).
 */
#include <stdint.h>

#ifndef FROST_L2CAP_MTU_MAX
#define FROST_L2CAP_MTU_MAX 672u          /* largest receive MTU of any channel, and MTUsig */
#endif
#ifdef FROST_BT_OWN
#define FROST_L2CAP_RX_RING 5120u         /* some 50 ms of music while the main loop is busy */
#endif
#ifndef FROST_L2CAP_RX_RING
#define FROST_L2CAP_RX_RING 2048u         /* interrupt-to-main-loop fragment ring, bytes */
#endif
#ifndef FROST_L2CAP_TX_RING
#define FROST_L2CAP_TX_RING 1024u         /* outgoing PDU ring, bytes */
#endif
#define FROST_L2CAP_CHANNELS 4
#ifndef FROST_L2CAP_SERVICES
#define FROST_L2CAP_SERVICES 3
#endif
#define FROST_L2CAP_FRAGMENT_MAX 1021u    /* largest ACL payload (3-DH5); the radio says what it uses */
#define FROST_L2CAP_TX_RESERVE 200u
#define FROST_L2CAP_TX_BURST 4
#define FROST_L2CAP_RTX_MS 10000u
#define FROST_L2CAP_CONFIG_MS 30000u
#define FROST_L2CAP_MIN_MTU 48u
#define FROST_L2CAP_DEFAULT_MTU 672u

/* Fixed and SIG-assigned numbers (Part A 2.1, Assigned Numbers 2.2) */
#define FROST_L2CAP_CID_SIGNALING 0x0001u
#define FROST_L2CAP_CID_DYNAMIC 0x0040u
#define FROST_L2CAP_PSM_SDP 0x0001u
#define FROST_L2CAP_PSM_AVDTP 0x0019u

/* What frost_l2cap_ops.event reports; value in brackets. */
enum {
    FROST_L2CAP_EV_LINK_UP = 1,
    FROST_L2CAP_EV_LINK_DOWN,
    FROST_L2CAP_EV_CHANNEL_OPEN,       /* [channel index] */
    FROST_L2CAP_EV_CHANNEL_CLOSED,     /* [channel index] */
    FROST_L2CAP_EV_CHANNEL_REFUSED,    /* [connection result sent] */
    FROST_L2CAP_EV_RX_OVERFLOW,        /* the fragment ring was full: input lost */
    FROST_L2CAP_EV_BAD_PDU,            /* [CID] a PDU was cut, too long or for no channel */
    FROST_L2CAP_EV_TIMEOUT             /* [channel index] RTX or configuration timer */
};

typedef struct {
    uint16_t psm;
    uint16_t mtu;                      /* receive MTU; 0 = 672 */
    uint8_t need_encryption;           /* refuse with "security block" on a clear link */
    /* Return 1 to take a new channel (index ch), 0 for "no resources". */
    int (*accept)(void *ctx, uint8_t ch);
    void (*open)(void *ctx, uint8_t ch, uint16_t peer_mtu);
    void (*data)(void *ctx, uint8_t ch, const uint8_t *p, uint16_t len);
    void (*closed)(void *ctx, uint8_t ch);
    void *ctx;
} frost_l2cap_service;

typedef struct {
    /* Hand one ACL fragment to the radio. start = 1 for the first fragment of a PDU
     * (LLID 10), 0 for a continuation (LLID 01). Return 1 when taken, 0 for "not now":
     * the same fragment is offered again on a later poll. */
    int (*send)(void *ctx, int start, const uint8_t *p, uint16_t len);
    void (*event)(void *ctx, int event, uint32_t value);
    void *ctx;
} frost_l2cap_ops;

typedef struct {
    uint16_t fragment;                 /* largest ACL payload the radio sends; 0 = 17 (DM1) */
} frost_l2cap_config;

typedef struct {
    uint8_t state, svc, flags, req_code, req_ident, conn_ident, cfg_ident, cfg_result;
    uint16_t local_cid, remote_cid, peer_mtu, rx_mtu;
    uint32_t req_deadline, cfg_deadline;
} frost_l2cap_channel;

typedef struct {
    frost_l2cap_config cfg;
    frost_l2cap_ops ops;
    frost_l2cap_service svc[FROST_L2CAP_SERVICES];
    uint8_t svc_count;
    /* interrupt -> main loop */
    volatile uint16_t rx_head, rx_tail;
    volatile uint8_t rx_lost, down_req;
    uint8_t down_seen;
    uint8_t rx_ring[FROST_L2CAP_RX_RING];
    /* recombination */
    uint8_t pdu[4 + FROST_L2CAP_MTU_MAX];
    uint16_t pdu_have, pdu_want, pdu_seen, sig_off;
    uint8_t pdu_state;                 /* 0 none, 1 collecting, 2 complete (waiting to dispatch) */
    /* sending */
    uint16_t tx_head, tx_tail, tx_sent;
    uint8_t tx_ring[FROST_L2CAP_TX_RING];
    /* link */
    uint8_t up, encrypted, next_ident;
    uint32_t now;
    struct { uint8_t ident; uint16_t dcid, scid; } last_disc;
    frost_l2cap_channel ch[FROST_L2CAP_CHANNELS];
} frost_l2cap;

void frost_l2cap_init(frost_l2cap *l, const frost_l2cap_config *cfg, const frost_l2cap_ops *ops);
/* Up to FROST_L2CAP_SERVICES; returns 0 when full or the PSM is invalid or taken. */
int frost_l2cap_register(frost_l2cap *l, const frost_l2cap_service *s);

/* Interrupt-safe inputs. Each returns 1, or 0 when the ring was full. */
int frost_l2cap_link_up(frost_l2cap *l);
int frost_l2cap_link_down(frost_l2cap *l);
int frost_l2cap_acl_rx(frost_l2cap *l, int start, const uint8_t *p, uint16_t len);
/* Largest fragment frost_l2cap_acl_rx() can take right now (interrupt-safe). A radio that can
 * hold a packet back (baseband flow control) asks before taking one from the air. */
uint16_t frost_l2cap_rx_free(const frost_l2cap *l);

/* Main loop */
void frost_l2cap_poll(frost_l2cap *l, uint32_t now_ms);
void frost_l2cap_set_encrypted(frost_l2cap *l, int on);
/* Send one SDU (head then body, either may be empty) on an open channel. Returns 1 when
 * queued, 0 when the send ring has no room now, -1 when the channel is not open or the
 * SDU is larger than the peer's MTU. */
int frost_l2cap_send(frost_l2cap *l, uint8_t ch, const uint8_t *head, uint16_t head_len,
                     const uint8_t *body, uint16_t body_len);
/* Start disconnecting a channel (L2CAP_DISCONNECTION_REQ). */
void frost_l2cap_close(frost_l2cap *l, uint8_t ch);
uint16_t frost_l2cap_tx_free(const frost_l2cap *l);
uint16_t frost_l2cap_peer_mtu(const frost_l2cap *l, uint8_t ch);
/* 1 when nothing is queued in either direction and no PDU waits */
int frost_l2cap_idle(const frost_l2cap *l);
#endif
