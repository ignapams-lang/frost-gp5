#ifndef FROST_AVDTP_H
#define FROST_AVDTP_H
/*
 * AVDTP of the pedal's own Bluetooth stack, Acceptor side with one SBC Sink stream end
 * point (SEID 1). Written from the public AVDTP specification v1.3 (6, 8 and 9), GAVDP v1.3
 * (3.3) and A2DP v1.4 (4.3, 5.1.3). Runs on L2CAP PSM 0x0019 (frost_l2cap.h): the first
 * channel the phone opens is signaling, the next one, after AVDTP_OPEN, carries the media
 * (AVDTP 5.4.6). The phone (Source) is the Initiator of every procedure; the pedal never
 * sends a command.
 *
 * Commands handled: DISCOVER, GET_CAPABILITIES, GET_ALL_CAPABILITIES (Media Transport and
 * SBC Media Codec), SET_CONFIGURATION, GET_CONFIGURATION, RECONFIGURE, OPEN, START,
 * SUSPEND, CLOSE and ABORT, with the state machine of 9 (IDLE, CONFIGURED, OPEN, STREAMING,
 * CLOSING, ABORTING) and the error codes of 8.20.6, GAVDP 3.3 and A2DP 5.1.3.
 * SECURITY_CONTROL and DELAYREPORT get NOT_SUPPORTED_COMMAND (no content protection and no
 * delay reporting are offered); unknown signal identifiers get a General Reject (8.18);
 * the reserved identifier 0, responses and broken fragment sequences are discarded (8.4.6).
 * Fragmented commands (start / continue / end packets, 8.3-8.4) are reassembled up to
 * FROST_AVDTP_SIG_MAX octets; the pedal's own answers always fit one packet.
 *
 * Timers: after CLOSE (or ABORT with a media channel open) the phone has 3 s to release the
 * media channel (6.13); after that the pedal disconnects it itself.
 * Implementation choices: START needs the media channel open (else BAD_STATE); a media
 * channel lost outside CLOSE or ABORT returns the stream to IDLE; a media channel opened in
 * any other state than OPEN is refused.
 *
 * Media packets go through frost_a2dp_media() while STREAMING (they are counted and dropped
 * otherwise); every SBC frame reaches ops.frame.
 *
 * No heap, no floating point, no recursion. Called from frost_l2cap_poll() in the main loop.
 */
#include <stdint.h>
#include "frost_l2cap.h"
#include "frost_a2dp.h"

#define FROST_AVDTP_SIG_MAX 64u
#define FROST_AVDTP_SEID 1u
#define FROST_AVDTP_RELEASE_MS 3000u

enum {
    FROST_AVDTP_IDLE = 0, FROST_AVDTP_CONFIGURED, FROST_AVDTP_OPEN, FROST_AVDTP_STREAMING,
    FROST_AVDTP_CLOSING, FROST_AVDTP_ABORTING
};

/* AVDTP error codes (8.20.6.2) and GAVDP's (3.3) */
enum {
    FROST_AVDTP_BAD_HEADER_FORMAT = 0x01, FROST_AVDTP_BAD_LENGTH = 0x11, FROST_AVDTP_BAD_ACP_SEID = 0x12,
    FROST_AVDTP_SEP_IN_USE = 0x13, FROST_AVDTP_SEP_NOT_IN_USE = 0x14, FROST_AVDTP_BAD_SERV_CATEGORY = 0x17,
    FROST_AVDTP_BAD_PAYLOAD_FORMAT = 0x18, FROST_AVDTP_NOT_SUPPORTED_COMMAND = 0x19,
    FROST_AVDTP_INVALID_CAPABILITIES = 0x1A, FROST_AVDTP_BAD_RECOVERY_TYPE = 0x22,
    FROST_AVDTP_BAD_MEDIA_TRANSPORT_FORMAT = 0x23, FROST_AVDTP_BAD_RECOVERY_FORMAT = 0x25,
    FROST_AVDTP_BAD_ROHC_FORMAT = 0x26, FROST_AVDTP_BAD_CP_FORMAT = 0x27, FROST_AVDTP_BAD_MULTIPLEXING_FORMAT = 0x28,
    FROST_AVDTP_UNSUPPORTED_CONFIGURATION = 0x29, FROST_AVDTP_BAD_STATE = 0x31,
    FROST_AVDTP_BAD_SERVICE = 0x80, FROST_AVDTP_INSUFFICIENT_RESOURCE = 0x81
};

/* What frost_avdtp_ops.event reports; value in brackets. */
enum {
    FROST_AVDTP_EV_SIGNALING_UP = 1,
    FROST_AVDTP_EV_SIGNALING_DOWN,
    FROST_AVDTP_EV_STATE,             /* [new state] */
    FROST_AVDTP_EV_CONFIGURED,        /* the SBC configuration is in s->sbc */
    FROST_AVDTP_EV_MEDIA_UP,
    FROST_AVDTP_EV_MEDIA_DOWN,
    FROST_AVDTP_EV_REJECTED           /* [signal identifier << 8 | error code] a command refused */
};

typedef struct {
    void (*event)(void *ctx, int event, uint32_t value);
    frost_a2dp_output frame;          /* every SBC frame received while streaming */
    void *ctx;
} frost_avdtp_ops;

typedef struct {
    uint8_t max_bitpool;              /* 0 = 53 */
} frost_avdtp_config;

typedef struct {
    frost_l2cap *l2;
    frost_avdtp_config cfg;
    frost_avdtp_ops ops;
    uint8_t sig_ch, media_ch, media_up;      /* channel index, 0xFF = none */
    uint8_t state, int_seid;
    frost_a2dp_sbc sbc;
    frost_a2dp_rx rx;
    uint32_t now, release_at;
    uint32_t dropped_media;
    /* reassembly of a fragmented command */
    uint8_t frag_on, frag_label, frag_sig, frag_nosp, frag_got;
    uint16_t frag_size, frag_len;
    uint8_t frag[FROST_AVDTP_SIG_MAX];
} frost_avdtp;

/* Registers PSM 0x0019 on l2. Returns 0 when L2CAP has no room for the service. */
int frost_avdtp_init(frost_avdtp *s, frost_l2cap *l2, const frost_avdtp_config *cfg, const frost_avdtp_ops *ops);
void frost_avdtp_poll(frost_avdtp *s, uint32_t now_ms);
#endif
