/* The music's way from SBC packets to the DSP: firmware/controller/frost_btc_music.c and the staged usb_audio.c's playback
 * (play.inc), cut out by test_frost_btc_music.py, with a made-up decoder (a tone) and a phone whose clock is 200 ppm off. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define GP5_SAMPLE_RATE 48000u
#define GP5_CTL_MHZ 320u
#define GP5_BLOCK 64u
#define NDS32_SR_PFMC0 0
static uint32_t cycles;
#define __nds32__mfsr(x) cycles
static uint32_t __nds32__pkbb16(uint32_t a, uint32_t b) { return a << 16 | (b & 0xFFFFu); }
static uint32_t __nds32__sub16(uint32_t a, uint32_t b) { return ((a >> 16) - (b >> 16)) << 16 | ((a - b) & 0xFFFFu); }
static uint32_t __nds32__add16(uint32_t a, uint32_t b) { return ((a >> 16) + (b >> 16)) << 16 | ((a + b) & 0xFFFFu); }
static int32_t __nds32__smmwt(int32_t a, uint32_t b) { return (int32_t)(((int64_t)a * (int16_t)(b >> 16)) >> 16); }
static int32_t __nds32__smmwb(int32_t a, uint32_t b) { return (int32_t)(((int64_t)a * (int16_t)b) >> 16); }
static int32_t __nds32__kmada(int32_t x, uint32_t a, uint32_t b) { return x + (int16_t)a * (int16_t)b + (int16_t)(a >> 16) * (int16_t)(b >> 16); }
static int32_t __nds32__sclip32(int32_t x, int n) { int32_t m = (1 << n) - 1; return x > m ? m : x < -m - 1 ? -m - 1 : x; }
static unsigned gp5_irq_global_state(void) { return 1; }
static void gp5_irq_global(int on) { (void)on; }
#include "play.inc"
#include "sbc.h"
static int fake_decode(struct sbc *s, const uint8_t *b, unsigned n, unsigned *used, uint32_t *out);
#define sbc_decode fake_decode
#define FROST_BTC_HOST 1
#include "frost_btc_music.c"
struct frost_btc_data frost_btc_data;
#define LAST 12000
static double hz, phase_step; static uint64_t made; static unsigned rate_code;
static int fake_decode(struct sbc *c, const uint8_t *b, unsigned n, unsigned *used, uint32_t *out)
{
    int16_t *s = (int16_t *)(void *)out; unsigned i; (void)c;
    if (n < 119u || b[0] != 0x9Cu) { *used = n; return SBC_BAD; }
    for (i = 0; i < 128u; i++, made++) { s[2 * i] = (int16_t)lrint(10000 * sin(phase_step * (double)made)); s[2 * i + 1] = (int16_t)-s[2 * i]; }
    *used = 119; return 128;
}
int main(int argc, char **argv)
{
    static const unsigned rates[4] = { 16000, 32000, 44100, 48000 };
    unsigned stall = argc > 3 ? (unsigned)atoi(argv[3]) : 0, block, blocks = 750u * 40u, i, n = 0, hold = 0, silent = 0;
    double due = 0, fs, *y = malloc(sizeof *y * blocks * 64u), w, best = 1e9, amp = 0, step;
    uint8_t pk[5 * 119]; int32_t out[64];
    rate_code = (unsigned)atoi(argv[1]); hz = atof(argv[2]); fs = rates[rate_code]; phase_step = 2 * M_PI * hz / fs;
    memset(pk, 0, sizeof pk);
    for (i = 0; i < 5; i++) { pk[i * 119] = 0x9C; pk[i * 119 + 1] = (uint8_t)(rate_code << 6 | 0x3D); pk[i * 119 + 2] = 53; }
    if (sbc_frames(pk, sizeof pk) != 640u) { puts("bad packet size"); return 1; }
    audio_reset();
    for (block = 0; block < blocks; block++) {
        cycles += 426667u;
        due += 64.0 / 48000.0 * fs * 1.0002;                       /* the phone's clock runs fast */
        if (due >= 640.0 * (1 + block / 97 % 3) ) while (due >= 640.0) { audio_packet(pk, sizeof pk); due -= 640.0; }   /* in bursts */
        if (hold) { hold--; if (argc > 4) frost_bts_wait(); } else { audio_service(); if (stall && block % 500u == 499u) hold = stall; }      /* a slow screen */
        bts_feed(); play_block(out, cycles);
        for (i = 0; i < 64; i++) y[n++] = (int16_t)out[i];
        if (block > 750u * 20u) { for (i = 0; i < 64 && !out[i]; i++) { } silent += i == 64; }
    }
    /* the last quarter second: the tone's level and all the rest. Its exact pitch follows the phone's clock while the
     * steering settles: read from how the phase moves between the two halves. */
    w = 2 * M_PI * hz / 48000;
    for (step = 0; step < 8; step++) {
        const double *z = y + n - LAST; double e = 0, A[2], B[2], turn; int k, half;
        for (half = 0; half < 3; half++) {                         /* 2: the whole, for the result */
            int from = half == 1 ? LAST / 2 : 0, to = half ? LAST : LAST / 2;
            double a = 0, b = 0, c = 0, p = 0, q = 0, D, s1, c1;
            for (k = from; k < to; k++) { double C = cos(w * k), S = sin(w * k); a += C * C; b += S * S; c += C * S; p += z[k] * C; q += z[k] * S; }
            D = a * b - c * c; c1 = (p * b - q * c) / D; s1 = (q * a - p * c) / D;
            if (half < 2) { A[half] = c1; B[half] = s1; continue; }
            for (k = 0; k < LAST; k++) { double r = z[k] - c1 * cos(w * k) - s1 * sin(w * k); e += r * r; }
            amp = sqrt(c1 * c1 + s1 * s1); best = e;
        }
        turn = atan2(B[0], A[0]) - atan2(B[1], A[1]); turn -= 2 * M_PI * floor(turn / (2 * M_PI) + 0.5);
        w += turn / (LAST / 2);
    }
    printf("silent %u dropped %u dry %u errors %u under %u level %.2f noise %.1f\n", silent, au.dropped, au.dry, au.errors, usb_audio_p_under,
           20 * log10(amp / 10000), 20 * log10(sqrt(best / LAST) / (amp / sqrt(2))));
    free(y);
    return 0;
}
