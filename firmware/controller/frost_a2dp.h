#ifndef FROST_A2DP_H
#define FROST_A2DP_H
/*
 * A2DP Sink media handling of the pedal's own Bluetooth stack: the SBC codec information
 * element and the media packets. Written from the public A2DP specification v1.4 (4.3,
 * 5.1.3 and Appendix B) and AVDTP v1.3 (7.2.1, the media packet header that AVDTP takes
 * from RFC 3550).
 *
 *  - SBC capabilities and configuration (A2DP 4.3.2): the pedal offers 44.1 and 48 kHz
 *    (the two a Sink must decode), every channel mode, block length, subband count and
 *    allocation method, bitpool 2..max_bitpool (53 = A2DP's High Quality value by default).
 *    A configuration is checked field by field and refused with the A2DP error code
 *    (Table 5.5).
 *  - Media packets (AVDTP 7.2.1, A2DP 4.3.3-4.3.4): header with CSRC list and padding,
 *    sequence numbers for loss, late and repeated packets, the SBC payload header, then
 *    every SBC frame checked against the configuration (sync word, frame length from
 *    A2DP B.9, bitpool limit of B.5.1, CRC-8 of B.6.1.1) and handed to the output one by
 *    one with its packet's timestamp. Frames are not decoded here.
 *  - A packet with the RTP header extension (X = 1) is dropped: A2DP 4.3.3.4 says X is not
 *    used, and the extension's layout is in RFC 3550, which this task could not fetch. The
 *    version field is passed on unchecked for the same reason.
 *  - Fragmented SBC frames (F = 1) are passed on fragment by fragment with their flags: with
 *    the pedal's 672-octet media MTU a source must not fragment (A2DP 4.3.4), so no
 *    reassembly buffer is kept.
 *
 * No heap, no floating point, no recursion. Multi-byte fields are big-endian.
 */
#include <stdint.h>

#define FROST_A2DP_SBC_MAX_FRAME 513u     /* 4 + 8 + ceil((8 + 16*250) / 8) */

/* A2DP error codes used here (A2DP 5.1.3, Table 5.5) */
enum {
    FROST_A2DP_ERR_INVALID_CODEC_TYPE = 0xC1, FROST_A2DP_ERR_NOT_SUPPORTED_CODEC_TYPE = 0xC2,
    FROST_A2DP_ERR_INVALID_SAMPLING_FREQUENCY = 0xC3, FROST_A2DP_ERR_NOT_SUPPORTED_SAMPLING_FREQUENCY = 0xC4,
    FROST_A2DP_ERR_INVALID_CHANNEL_MODE = 0xC5, FROST_A2DP_ERR_INVALID_SUBBANDS = 0xC7,
    FROST_A2DP_ERR_INVALID_ALLOCATION_METHOD = 0xC9, FROST_A2DP_ERR_INVALID_MINIMUM_BITPOOL = 0xCB,
    FROST_A2DP_ERR_NOT_SUPPORTED_MINIMUM_BITPOOL = 0xCC, FROST_A2DP_ERR_INVALID_MAXIMUM_BITPOOL = 0xCD,
    FROST_A2DP_ERR_NOT_SUPPORTED_MAXIMUM_BITPOOL = 0xCE, FROST_A2DP_ERR_INVALID_BLOCK_LENGTH = 0xDD,
    FROST_A2DP_ERR_INVALID_CP_TYPE = 0xE0, FROST_A2DP_ERR_INVALID_CODEC_PARAMETER = 0xE2
};

/* Frame flags */
enum {
    FROST_A2DP_FRAME_CRC_OK = 1,      /* the frame header and scale factors pass CRC-8 */
    FROST_A2DP_FRAGMENT = 2,          /* part of a fragmented SBC frame (F bit) */
    FROST_A2DP_FRAGMENT_START = 4,    /* S bit */
    FROST_A2DP_FRAGMENT_LAST = 8      /* L bit */
};

typedef struct {
    const uint8_t *data;              /* one SBC frame (or one fragment), valid during the call */
    uint16_t len;
    uint16_t seq;                     /* media packet sequence number */
    uint32_t timestamp;               /* media packet timestamp, in samples */
    uint16_t lost;                    /* packets missing just before this one (first frame only) */
    uint8_t index, count;             /* frame index in its packet and the count the header gives */
    uint8_t flags;
    uint8_t payload_type;             /* RTP payload type (A2DP: dynamic range) */
} frost_a2dp_frame;

typedef void (*frost_a2dp_output)(void *ctx, const frost_a2dp_frame *f);

/* The configured SBC stream, decoded from the 4-octet information element. */
typedef struct {
    uint8_t info[4];
    uint8_t freq_code;                /* frame header code: 0 16k, 1 32k, 2 44.1k, 3 48k */
    uint8_t blocks, subbands, channels, mode, alloc;   /* mode: 0 mono, 1 dual, 2 stereo, 3 joint */
    uint8_t min_bitpool, max_bitpool;
    uint32_t rate_hz;
} frost_a2dp_sbc;

typedef struct {
    uint8_t have_seq;
    uint16_t next_seq;
    uint32_t packets, lost, late, bad_packets, frames, bad_frames, crc_errors, fragments;
} frost_a2dp_rx;

/* Capabilities the pedal offers (A2DP 4.3.2): 4 octets. max_bitpool 0 = 53. */
void frost_a2dp_sbc_caps(uint8_t out[4], uint8_t max_bitpool);
/* Checks a configuration (one bit per field, bitpools in range). Returns 0 and fills sbc
 * (when not NULL), or the A2DP error code. */
uint8_t frost_a2dp_sbc_check(const uint8_t info[4], uint8_t max_bitpool, frost_a2dp_sbc *sbc);
/* Length of the SBC frame at p for this configuration (A2DP B.9), 0 when its header does not
 * match the configuration or does not fit in n octets. crc_ok tells whether CRC-8 passed. */
uint16_t frost_a2dp_sbc_frame_length(const frost_a2dp_sbc *sbc, const uint8_t *p, uint16_t n, int *crc_ok);

void frost_a2dp_rx_reset(frost_a2dp_rx *rx);
/* One media packet. Returns the number of frames handed to out. */
unsigned frost_a2dp_media(frost_a2dp_rx *rx, const frost_a2dp_sbc *sbc, const uint8_t *p, uint16_t len,
                          frost_a2dp_output out, void *ctx);
#endif
