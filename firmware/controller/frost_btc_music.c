/* The music of Frost's own Bluetooth (frost_btc_link.c), from SBC frames to the USB playback's way into the DSP. A --bt-own
 * test image only. */
#if defined(FROST_BT_OWN) || defined(FROST_BTC_HOST)
#include <stdint.h>
#include <string.h>
#include "frost_btc.h"
#ifndef FROST_BTC_HOST
#include <nds32_intrinsic.h>
#include "gp5_firmware.h"
#endif
#include "sbc.h"
/* ---- the music: SBC packets wait as they came (bts_q) -> the main loop decodes a little ahead into bts_ring, at the
 * phone's rate -> the USB playback path's own ring, fed once an audio block by the link's handler (usb_audio.c:
 * frost_bts_pull). That path makes the pedal's rate, matches clocks and mixes in the DSP; here the feed follows the
 * phone's clock by how much music waits in both. USB playback goes first. Kept packed, 8 KB last some 200 ms. */
extern int frost_bts_play(int);                                /* usb_audio.c: 1 when the playback is Bluetooth's */
extern void frost_bts_rate(uint32_t);
#define PRING 2048u                                            /* decoded frames: some 43 ms for a busy main loop */
#define QBYTES 8192u
#define BTS_LOW __attribute__((section(".lowram")))            /* 0x20000000..0x20003000: free here, not cleared at start-up */
static BTS_LOW uint32_t bts_q[QBYTES / 4u];
static BTS_LOW struct sbc bts_sbc;
#ifdef FROST_BTC_HOST
static uint32_t bts_ring[PRING];
#else
#define bts_ring ((uint32_t *)0x80004000u)                     /* 8 KB past what the radio uses of its exchange memory */
#endif
static volatile uint32_t bts_head, bts_tail, bts_queued;       /* bts_queued: frames still packed */
static volatile uint8_t bts_flow;                              /* the link's handler takes frames */
static uint32_t q_in, q_out, q_used;                           /* words; main loop only */
static uint32_t q_at, q_left;                                  /* the packet being decoded: bytes done, frames left */
static volatile uint32_t bts_rate, bts_step, bts_aim;          /* frames a second; a block (Q16); in frost_bts_aim_cs */
/* The music kept waiting before it plays, and again after the ring ran dry, in hundredths of a second: 8, 80 ms, by default.
 * More bridges longer gaps in what comes over the air and adds as much delay; it doesn't help when the air carries less
 * than the music needs. On the simulated air (tools/bt_air.py, 2026-12-25) 16 cut the pauses from bursts of broken packets
 * to about half. 5 to 18 over USB (frost_btc_tune 9), from the next start of playback; up to 18 the packed queue
 * (QBYTES, some 190 ms at bitpool 53) and the ring hold it with room for a burst. */
uint8_t frost_bts_aim_cs = 8;
static void set_rate(uint32_t rate)                            /* worked out here: the handler runs from RAM, far from the division */
{
    bts_step = (uint32_t)((uint64_t)rate * (64u * 65536u) / GP5_SAMPLE_RATE); bts_aim = rate * frost_bts_aim_cs / 100u;
    bts_rate = rate; frost_bts_rate(rate);
}
static struct { uint32_t frames, errors, dropped, dry, cycles_max, cycles_min, cycles, ring_min; } au;

static void audio_reset(void)
{
    bts_flow = 0; frost_bts_play(0);
    bts_sbc.form = 0;                                          /* the decoder clears the rest at its first frame */
    bts_head = bts_tail = bts_queued = 0; q_in = q_out = q_used = q_at = q_left = 0; au.ring_min = PRING;
    if (!bts_rate) set_rate(44100u);                           /* until the first frame says */
}
/* The frames in a packet of whole SBC frames, from the first one's header; 0: no SBC header. */
static unsigned sbc_frames(const uint8_t *b, unsigned n)
{
    unsigned frames, len = sbc_size(b, n, &frames);
    return len ? n / len * frames : 0;
}
/* The queue: a word (bytes | frames << 16), then the packet; a word 0 sends the reader back to the start. */
static void audio_packet(const uint8_t *b, unsigned n)
{
    unsigned w = 1u + (n + 3u) / 4u, frames = sbc_frames(b, n), skip = 0;
    if (!n || w > QBYTES / 8u) { au.errors++; return; }
    if (!frames) frames = 640u;                                /* a guess, put right when it is decoded */
    if (q_in + w > QBYTES / 4u) skip = QBYTES / 4u - q_in;
    if (q_used + skip + w > QBYTES / 4u) { au.dropped++; return; }
    if (skip) { bts_q[q_in] = 0; q_in = 0; }
    bts_q[q_in] = n | (uint32_t)frames << 16;
    memcpy(&bts_q[q_in + 1u], b, n);
    q_in += w; if (q_in == QBYTES / 4u) q_in = 0;
    q_used += skip + w;
    bts_queued += frames;
}
static void audio_service(void)                                /* main loop */
{
    static const uint16_t rate[4] = { 16000u, 32000u, 44100u, 48000u };
    static uint32_t pcm[128];
    unsigned guard = PRING / 64u;
    /* The computer opened the USB playback meanwhile: it goes first, and takes the output away from here. Wait with an
     * empty ring, and take the output back by itself when the computer lets go (seen 2026-12-23: a Windows sound left
     * the ring full and the phone's music silent for good). */
    if (bts_flow && !frost_bts_play(1)) {
        bts_flow = 0; bts_tail = bts_head; bts_queued = 0; q_in = q_out = q_used = q_at = q_left = 0;
    }
    if (bts_flow && bts_head - bts_tail < au.ring_min) au.ring_min = bts_head - bts_tail;
    while (q_used && bts_head - bts_tail <= PRING - 128u && guard--) {
        uint32_t c = __nds32__mfsr(NDS32_SR_PFMC0), h = bts_head, n;
        const uint8_t *b;
        unsigned i, used, got;
        int r;
        if (!bts_q[q_out]) { q_used -= QBYTES / 4u - q_out; q_out = 0; continue; }
        n = bts_q[q_out] & 0xFFFFu;
        if (!q_at) q_left = bts_q[q_out] >> 16;
        b = (const uint8_t *)&bts_q[q_out + 1u] + q_at;
        r = sbc_decode(&bts_sbc, b, n - q_at, &used, pcm);
        if (r > 0) {
            got = (unsigned)r;                                 /* at most 128 */
            if (bts_rate != rate[b[1] >> 6]) set_rate(rate[b[1] >> 6]);
            for (i = 0; i < got; i++) bts_ring[h++ & (PRING - 1u)] = pcm[i];
            bts_head = h; au.frames++;
            if (got > q_left) got = q_left;
            q_left -= got; bts_queued -= got;
        } else au.errors++;                                    /* packets carry whole frames */
        q_at += used;
        if (q_at >= n) {                 /* the packet is done */
            unsigned w = 1u + (n + 3u) / 4u;
            q_out += w; if (q_out == QBYTES / 4u) q_out = 0;
            q_used -= w; q_at = 0;
            bts_queued -= q_left; q_left = 0;
        }
        c = __nds32__mfsr(NDS32_SR_PFMC0) - c;
        au.cycles += c;
        if (c > au.cycles_max) au.cycles_max = c;
        if (c < au.cycles_min || !au.cycles_min) au.cycles_min = c;
    }
    if (!bts_flow && bts_aim && bts_head != bts_tail && bts_head - bts_tail + bts_queued >= bts_aim) {   /* packets come in bursts */
        if (frost_bts_play(1)) { set_rate(bts_rate); bts_flow = 1; au.ring_min = PRING; }
        else { bts_tail = bts_head; bts_queued = 0; q_in = q_out = q_used = q_at = q_left = 0; }
    }
}
/* While the main loop waits for the DSP (dsp_link.c; a preset change holds it up to 64 ms, the ring lasts 46). */
void frost_bts_wait(void) { if (bts_flow) audio_service(); }
/* The link's handler, once a block: that block's time in the phone's frames, up to 0.4 % more or fewer as there is more
 * or less than the aim waiting. */
unsigned frost_bts_pull(uint32_t *out, unsigned max)
{
    static uint32_t acc;
    uint32_t have = bts_head - bts_tail, t = bts_tail, n, i;
    int32_t e = (int32_t)(have + bts_queued) - (int32_t)bts_aim;
    if (!bts_flow) return 0;
    if (e > 2048) e = 2048;
    if (e < -2048) e = -2048;
    acc += bts_step + (uint32_t)(e * 4);                       /* 1 ppm a frame */
    n = acc >> 16; acc &= 0xFFFFu;
    if (n > max) n = max;
    if (have < n) { au.dry++; bts_flow = 0; return 0; }        /* ran dry: wait for the target again */
    for (i = 0; i < n; i++) out[i] = bts_ring[(t + i) & (PRING - 1u)];
    bts_tail = t + n;
    return n;
}
void frost_btc_music_reset(void) { audio_reset(); }            /* main loop, all three */
void frost_btc_music_frame(const uint8_t *b, unsigned n) { audio_packet(b, n); }
void frost_btc_music_poll(void)
{
    audio_service();
    frost_btc_data.played = au.frames; frost_btc_data.unread = au.errors; frost_btc_data.dropped = au.dropped; frost_btc_data.dry = au.dry;
}
#endif
