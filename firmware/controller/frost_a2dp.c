/* A2DP Sink: SBC information element and media packets. See frost_a2dp.h.
 * Section numbers refer to A2DP v1.4 unless AVDTP is named. */
#include "frost_a2dp.h"
typedef int frost_a2dp_translation_unit;   /* keeps the file a valid C unit when the option is off */
#if defined(FROST_BT_OWN) || defined(FROST_LMP_HOST)
#include <string.h>

static uint16_t a2_be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t a2_be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static int a2_one_bit(unsigned v) { return v && !(v & (v - 1u)); }
/* index of the single set bit, counted from the most significant of an n-bit field */
static uint8_t a2_msb_index(unsigned v, unsigned n) { uint8_t i = 0; while (!(v & (1u << (n - 1u - i)))) i++; return i; }

void frost_a2dp_sbc_caps(uint8_t out[4], uint8_t max_bitpool)
{
    out[0] = 0x30 | 0x0F;   /* 44.1 and 48 kHz (b5, b4); mono, dual, stereo, joint stereo (b3-b0) */
    out[1] = 0xF0 | 0x0C | 0x03;   /* blocks 4/8/12/16, subbands 4/8, SNR and loudness */
    out[2] = 2;
    out[3] = max_bitpool ? max_bitpool : 53;
}

uint8_t frost_a2dp_sbc_check(const uint8_t info[4], uint8_t max_bitpool, frost_a2dp_sbc *sbc)
{
    unsigned freq = info[0] >> 4, mode = info[0] & 0x0Fu, blocks = info[1] >> 4, sb = (info[1] >> 2) & 3u, alloc = info[1] & 3u;
    unsigned mn = info[2], mx = info[3], ours = max_bitpool ? max_bitpool : 53u;
    static const uint32_t rates[4] = {16000u, 32000u, 44100u, 48000u};
    if (!a2_one_bit(freq)) return FROST_A2DP_ERR_INVALID_SAMPLING_FREQUENCY;
    if (freq & 0x0Cu) return FROST_A2DP_ERR_NOT_SUPPORTED_SAMPLING_FREQUENCY;   /* 16 and 32 kHz not offered */
    if (!a2_one_bit(mode)) return FROST_A2DP_ERR_INVALID_CHANNEL_MODE;
    if (!a2_one_bit(blocks)) return FROST_A2DP_ERR_INVALID_BLOCK_LENGTH;
    if (!a2_one_bit(sb)) return FROST_A2DP_ERR_INVALID_SUBBANDS;
    if (!a2_one_bit(alloc)) return FROST_A2DP_ERR_INVALID_ALLOCATION_METHOD;
    if (mn < 2 || mn > 250) return FROST_A2DP_ERR_INVALID_MINIMUM_BITPOOL;
    if (mx < 2 || mx > 250 || mx < mn) return FROST_A2DP_ERR_INVALID_MAXIMUM_BITPOOL;
    if (mn > ours) return FROST_A2DP_ERR_NOT_SUPPORTED_MINIMUM_BITPOOL;
    if (mx > ours) return FROST_A2DP_ERR_NOT_SUPPORTED_MAXIMUM_BITPOOL;
    if (sbc) {
        memcpy(sbc->info, info, 4);
        sbc->freq_code = a2_msb_index(freq, 4);
        sbc->mode = a2_msb_index(mode, 4);
        sbc->channels = sbc->mode == 0 ? 1 : 2;
        sbc->blocks = (uint8_t)(4u * (a2_msb_index(blocks, 4) + 1u));
        sbc->subbands = sb & 2u ? 4 : 8;
        sbc->alloc = alloc & 2u ? 1 : 0;           /* frame header: 1 = SNR, 0 = loudness */
        sbc->min_bitpool = (uint8_t)mn;
        sbc->max_bitpool = (uint8_t)mx;
        sbc->rate_hz = rates[sbc->freq_code];
    }
    return 0;
}

/* CRC-8 of B.6.1.1: G(X) = X^8 + X^4 + X^3 + X^2 + 1, shift register starting at 0x0F, over the
 * header bits after the sync word (crc_check excluded), the join bits and the scale factors. */
static uint8_t a2_crc_bits(uint8_t crc, const uint8_t *p, unsigned bits)
{
    unsigned i;
    for (i = 0; i < bits; i++) {
        unsigned b = (p[i >> 3] >> (7u - (i & 7u))) & 1u, fb = ((crc >> 7) & 1u) ^ b;
        crc = (uint8_t)(crc << 1);
        if (fb) crc ^= 0x1D;
    }
    return crc;
}

uint16_t frost_a2dp_sbc_frame_length(const frost_a2dp_sbc *sbc, const uint8_t *p, uint16_t n, int *crc_ok)
{
    unsigned h, freq, blocks, mode, alloc, sb, bp, ch, len, side;
    if (n < 4 || p[0] != 0x9C) return 0;
    h = p[1];
    freq = h >> 6; blocks = 4u * (((h >> 4) & 3u) + 1u); mode = (h >> 2) & 3u; alloc = (h >> 1) & 1u; sb = h & 1u ? 8u : 4u;
    bp = p[2];
    if (freq != sbc->freq_code || blocks != sbc->blocks || mode != sbc->mode || alloc != sbc->alloc || sb != sbc->subbands) return 0;
    if (bp < sbc->min_bitpool || bp > sbc->max_bitpool) return 0;
    ch = mode == 0 ? 1u : 2u;
    if (bp > (mode < 2 ? 16u : 32u) * sb) return 0;                     /* B.5.1 */
    if (mode < 2) len = 4u + (4u * sb * ch) / 8u + (blocks * ch * bp + 7u) / 8u;
    else len = 4u + (4u * sb * ch) / 8u + ((mode == 3 ? sb : 0u) + blocks * bp + 7u) / 8u;
    if (len > n) return 0;
    side = (mode == 3 ? sb : 0u) + 4u * sb * ch;                          /* join bits + scale factors */
    if (crc_ok) *crc_ok = a2_crc_bits(a2_crc_bits(0x0F, p + 1, 16), p + 4, side) == p[3];
    return (uint16_t)len;
}

void frost_a2dp_rx_reset(frost_a2dp_rx *rx) { memset(rx, 0, sizeof *rx); }

unsigned frost_a2dp_media(frost_a2dp_rx *rx, const frost_a2dp_sbc *sbc, const uint8_t *p, uint16_t len,
                          frost_a2dp_output out, void *ctx)
{
    frost_a2dp_frame f;
    unsigned hdr, end, count, i, pos;
    uint16_t seq;
    rx->packets++;
    if (len < 12) { rx->bad_packets++; return 0; }
    hdr = 12u + 4u * (p[0] & 0x0Fu);                      /* fixed header and CSRC list */
    end = len;
    if (p[0] & 0x10u) { rx->bad_packets++; return 0; }    /* header extension: not used by A2DP */
    if (p[0] & 0x20u) {                                     /* padding: the last octet counts it */
        if (end <= hdr || p[end - 1] == 0 || p[end - 1] > end - hdr) { rx->bad_packets++; return 0; }
        end -= p[end - 1];
    }
    if (end < hdr + 1u) { rx->bad_packets++; return 0; }   /* no SBC payload header */
    memset(&f, 0, sizeof f);
    seq = a2_be16(p + 2);
    if (rx->have_seq) {
        uint16_t d = (uint16_t)(seq - rx->next_seq);
        if (d >= 0x8000u) { rx->late++; return 0; }        /* repeated or older than the last one */
        f.lost = d;
        rx->lost += d;
    }
    rx->have_seq = 1;
    rx->next_seq = (uint16_t)(seq + 1u);
    f.seq = seq;
    f.timestamp = a2_be32(p + 4);
    f.payload_type = p[1] & 0x7Fu;
    count = p[hdr] & 0x0Fu;
    f.count = (uint8_t)count;
    pos = hdr + 1u;
    if (p[hdr] & 0x80u) {                                   /* one fragment of a frame (4.3.4 (b)) */
        f.flags = (uint8_t)(FROST_A2DP_FRAGMENT | (p[hdr] & 0x40u ? FROST_A2DP_FRAGMENT_START : 0)
                            | (p[hdr] & 0x20u ? FROST_A2DP_FRAGMENT_LAST : 0));
        f.data = p + pos; f.len = (uint16_t)(end - pos);
        rx->fragments++;
        out(ctx, &f);
        return 1;
    }
    for (i = 0; i < count; i++) {
        int crc_ok = 0;
        uint16_t flen = frost_a2dp_sbc_frame_length(sbc, p + pos, (uint16_t)(end - pos), &crc_ok);
        if (!flen) { rx->bad_frames++; rx->bad_packets++; return i; }
        if (!crc_ok) rx->crc_errors++;
        f.index = (uint8_t)i;
        f.flags = crc_ok ? FROST_A2DP_FRAME_CRC_OK : 0;
        f.data = p + pos; f.len = flen;
        rx->frames++;
        out(ctx, &f);
        f.lost = 0;
        pos += flen;
    }
    if (pos != end || !count) rx->bad_packets++;           /* left-over octets or no frame at all */
    return count;
}
#endif
