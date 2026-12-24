/* SBC, the music format every Bluetooth sender knows: a decoder of our own, written from the public format description
 * (Bluetooth A2DP, appendix B) for this controller. In the chip's simulator it takes 0.4 of the time of the one it
 * replaced, and 1.2 KB of memory against 3 KB. Whole frames in, stereo frames out (left in the low half). tests/test_bt_music.py.
 *
 * A slot of M subband samples gives M values c[k] = sum S[i] cos(k (2i+1) pi / 2M). Every value the format's window
 * reads is one of them, with a sign: output j wants a[j] of the slots 0, 2, 4, 6, 8 back and b[j] of 1, 3, 5, 7, 9
 * back, and output M - j the same ones with a's sign turned. So a word keeps a[j] now | b[j] of the slot before, for
 * j = 0 .. M/2, and an output is five dual products. */
#ifndef FROST_SBC_H
#define FROST_SBC_H
#include <stdint.h>
#include <string.h>
#ifdef __nds32__
#include <nds32_intrinsic.h>
#define SBC_MACH(r, a, b) __nds32__kmmac(r, a, b)              /* r + (a b >> 32) */
#define SBC_MAC2(r, a, b) __nds32__kmada(r, a, b)              /* r + both 16-bit products */
#define SBC_CLIP(x)       __nds32__sclip32(x, 15)
#else
#define SBC_MACH(r, a, b) ((r) + (int32_t)((int64_t)(a) * (b) >> 32))
#define SBC_MAC2(r, a, b) ((r) + (int16_t)(a) * (int16_t)(b) + (int16_t)((a) >> 16) * (int16_t)((b) >> 16))
#define SBC_CLIP(x)       ((x) > 32767 ? 32767 : (x) < -32768 ? -32768 : (x))
#endif
#define SBC_WORDS 5u
#define SBC_PAST 8u                                            /* slots back a window reaches, and one half-filled ahead */
struct sbc {
    uint32_t w[2][SBC_PAST + 16u + 1u][SBC_WORDS];
    int32_t S[2][8];                                           /* work space, here to spare the stack */
    struct { uint32_t inv; uint8_t bits, down; } q[16];        /* in the order of the bits: channel 0's, channel 1's */
    uint8_t form;
};
enum { SBC_MORE = -1, SBC_BAD = -2 };                          /* the frame isn't whole; not a frame */

/* the window (format description's table x -M), Q14: rows by output, pairs a, b */
static const int16_t sbc_window8[8][10] __attribute__((aligned(4))) = {
    {0, -264, -742, -1696, -8913, -19262, 8913, -1696, 742, -264},
    {-21, -276, -1052, -1161, -10877, -19057, 6971, -2008, 458, -234},
    {-45, -261, -1371, -383, -12789, -18449, 5122, -2126, 216, -194},
    {-73, -212, -1671, 644, -14575, -17467, 3422, -2085, 23, -149},
    {-108, -118, -1921, 1919, -16157, -16157, 1919, -1921, -118, -108},
    {149, 23, 2085, 3422, 17467, -14575, -644, -1671, 212, -73},
    {194, 216, 2126, 5122, 18449, -12789, 383, -1371, 261, -45},
    {234, 458, 2008, 6971, 19057, -10877, 1161, -1052, 276, -21}
};
static const int16_t sbc_window4[4][10] __attribute__((aligned(4))) = {
    {0, -251, -715, -1696, -8886, -19288, 8886, -1696, 715, -251},
    {-35, -255, -1339, -402, -12779, -18470, 5089, -2110, 201, -179},
    {-98, -122, -1892, 1889, -16164, -16164, 1889, -1892, -122, -98},
    {179, 201, 2110, 5089, 18470, -12779, 402, -1339, 255, -35}
};

static inline __attribute__((always_inline)) void sbc_dct8(const int32_t *S, int32_t *c)      /* c / 2 */
{
    const int32_t s0 = S[0] + S[7], s1 = S[1] + S[6], s2 = S[2] + S[5], s3 = S[3] + S[4];
    const int32_t d0 = S[0] - S[7], d1 = S[1] - S[6], d2 = S[2] - S[5], d3 = S[3] - S[4];
    const int32_t e0 = s0 + s3, e1 = s1 + s2, f0 = s0 - s3, f1 = s1 - s2;
    const int32_t k1 = 0x7D8A5F40, k2 = 0x7641AF3D, k3 = 0x6A6D98A4, k4 = 0x5A82799A, k5 = 0x471CECE7, k6 = 0x30FBC54D, k7 = 0x18F8B83C;      /* cos(k pi / 16), Q31 */
    c[0] = (e0 + e1) >> 1;
    c[4] = SBC_MACH(0, e0 - e1, k4);
    c[2] = SBC_MACH(SBC_MACH(0, f0, k2), f1, k6);
    c[6] = SBC_MACH(SBC_MACH(0, f0, k6), -f1, k2);
    c[1] = SBC_MACH(SBC_MACH(SBC_MACH(SBC_MACH(0, d0, k1), d1, k3), d2, k5), d3, k7);
    c[3] = SBC_MACH(SBC_MACH(SBC_MACH(SBC_MACH(0, d0, k3), -d1, k7), -d2, k1), -d3, k5);
    c[5] = SBC_MACH(SBC_MACH(SBC_MACH(SBC_MACH(0, d0, k5), -d1, k1), d2, k7), d3, k3);
    c[7] = SBC_MACH(SBC_MACH(SBC_MACH(SBC_MACH(0, d0, k7), -d1, k5), d2, k3), -d3, k1);
}
static inline __attribute__((always_inline)) void sbc_dct4(const int32_t *S, int32_t *c)
{
    const int32_t s0 = S[0] + S[3], s1 = S[1] + S[2], d0 = S[0] - S[3], d1 = S[1] - S[2];
    c[0] = (s0 + s1) >> 1;
    c[2] = SBC_MACH(0, s0 - s1, 0x5A82799A);
    c[1] = SBC_MACH(SBC_MACH(0, d0, 0x7641AF3D), d1, 0x30FBC54D);
    c[3] = SBC_MACH(SBC_MACH(0, d0, 0x30FBC54D), -d1, 0x7641AF3D);
}
#define SBC_FRAC 10                                            /* fraction bits of a subband sample */
static inline __attribute__((always_inline)) uint32_t sbc_round(int32_t x) { x = (x + (1 << (SBC_FRAC - 1))) >> SBC_FRAC; return (uint32_t)SBC_CLIP(x) & 0xFFFFu; }
static inline __attribute__((always_inline)) int32_t sbc_sum(const uint32_t *w, const int16_t *t)
{
    const uint32_t *d = (const uint32_t *)(const void *)t;
    int32_t r = 1 << 12;
    r = SBC_MAC2(r, w[0], d[0]);
    r = SBC_MAC2(r, *(w - 2 * SBC_WORDS), d[1]);
    r = SBC_MAC2(r, *(w - 4 * SBC_WORDS), d[2]);
    r = SBC_MAC2(r, *(w - 6 * SBC_WORDS), d[3]);
    r = SBC_MAC2(r, *(w - 8 * SBC_WORDS), d[4]);
    r >>= 13;
    return SBC_CLIP(r);
}
/* One slot of one channel: M samples to out[0], out[2], ... */
static inline __attribute__((always_inline)) void sbc_slot(uint32_t *w, const int32_t *S, int16_t *out, const unsigned M)
{
    const int16_t (*t)[10] = M == 8u ? sbc_window8 : sbc_window4;
    int32_t c[8];
    unsigned j;
    if (M == 8u) sbc_dct8(S, c); else sbc_dct4(S, c);
    w[0] |= sbc_round(c[M / 2u]);
    w[SBC_WORDS] = sbc_round(-c[M / 2u]) << 16;
    out[0] = (int16_t)sbc_sum(w, t[0]);
    for (j = 1; j < M / 2u; j++) {
        w[j] |= sbc_round(c[M / 2u + j]);
        w[SBC_WORDS + j] = sbc_round(-c[M / 2u - j]) << 16;
        out[2u * j] = (int16_t)sbc_sum(w + j, t[j]);
        out[2u * (M - j)] = (int16_t)sbc_sum(w + j, t[M - j]);
    }
    w[SBC_WORDS + j] = sbc_round(-c[0]) << 16;                 /* a[M/2] is always 0 */
    out[2u * j] = (int16_t)sbc_sum(w + j, t[j]);
}

/* How many bits each subband has: the format's rule, over n subbands (both channels' in one go, alternating, when they
 * share the pool). need[] and bits[] in the order the rule walks them. */
static void sbc_bits(const int8_t *need, uint8_t *bits, unsigned n, int pool)
{
    int max = -99, count = 0, slice = 0, level;
    unsigned i;
    for (i = 0; i < n; i++) if (need[i] > max) max = need[i];
    level = max + 1;
    do {
        level--; count += slice; slice = 0;
        for (i = 0; i < n; i++) {
            const int d = need[i] - level;
            if (d > 1 && d < 16) slice++; else if (d == 1) slice += 2;
        }
    } while (count + slice < pool && level > -40);
    if (count + slice == pool) { count += slice; level--; }
    for (i = 0; i < n; i++) { const int d = need[i] - level; bits[i] = (uint8_t)(d < 2 ? 0 : d > 16 ? 16 : d); }
    for (i = 0; i < n && count < pool; i++) {
        if (bits[i] >= 2 && bits[i] < 16) { bits[i]++; count++; }
        else if (need[i] == level + 1 && pool > count + 1) { bits[i] = 2; count += 2; }
    }
    for (i = 0; i < n && count < pool; i++) if (bits[i] < 16) { bits[i]++; count++; }
}
static uint8_t sbc_crc(uint8_t c, unsigned v, unsigned n)      /* the top n bits of v's low byte */
{
    for (v <<= 24; n--; v <<= 1) c = (uint8_t)(c << 1 ^ (((c >> 7) ^ (v >> 31)) & 1u ? 0x1Du : 0u));
    return c;
}
/* A frame's size in bytes and its stereo frames, from its header; 0: not a header. */
static unsigned sbc_size(const uint8_t *b, unsigned n, unsigned *frames)
{
    unsigned M, B, mode, ch;
    if (n < 4u || b[0] != 0x9Cu) return 0;
    M = b[1] & 1u ? 8u : 4u; B = 4u * (((b[1] >> 4) & 3u) + 1u); mode = (b[1] >> 2) & 3u; ch = mode ? 2u : 1u;
    if (b[2] < 2u || b[2] > (mode < 2u ? 16u : 32u) * M) return 0;
    *frames = M * B;
    return 4u + M * ch / 2u + ((mode < 2u ? B * ch * b[2] : (mode == 3u ? M : 0u) + B * b[2]) + 7u) / 8u;
}
#define SBC_INV(b) (uint32_t)(((1ull << 30) + ((1u << (b)) - 1u) / 2u) / ((1u << (b)) - 1u))
/* One frame: at most 128 stereo frames to out. Gives how many, or SBC_MORE / SBC_BAD; *used: the bytes to step over. */
static int sbc_decode(struct sbc *s, const uint8_t *b, unsigned n, unsigned *used, uint32_t *out)
{
    static const uint32_t inv[17] = { 0, SBC_INV(1), SBC_INV(2), SBC_INV(3), SBC_INV(4), SBC_INV(5), SBC_INV(6), SBC_INV(7), SBC_INV(8),
        SBC_INV(9), SBC_INV(10), SBC_INV(11), SBC_INV(12), SBC_INV(13), SBC_INV(14), SBC_INV(15), SBC_INV(16) };
    static const int8_t loud8[4][8] = { {-2,0,0,0,0,0,0,1}, {-3,0,0,0,0,0,1,2}, {-4,0,0,0,0,0,1,2}, {-4,0,0,0,0,0,1,2} };
    static const int8_t loud4[4][4] = { {-1,0,0,0}, {-2,0,0,1}, {-2,0,0,1}, {-2,0,0,1} };
    unsigned frames, size = sbc_size(b, n, &frames), M, B, mode, ch, join = 0, i, c, blk, left = 0, rate;
    uint32_t acc = 0;
    uint8_t sf[16], bits[16], crc;
    int8_t need[16];
    const uint8_t *p = b + 4;
    int32_t (*const S)[8] = s->S;
    *used = size;
    if (!size) { *used = n; return n < 4u && (!n || b[0] == 0x9Cu) ? SBC_MORE : SBC_BAD; }
    if (size > n) { *used = n; return SBC_MORE; }
    M = b[1] & 1u ? 8u : 4u; B = frames / M; mode = (b[1] >> 2) & 3u; ch = mode ? 2u : 1u; rate = b[1] >> 6;
    crc = sbc_crc(sbc_crc(0x0Fu, b[1], 8), b[2], 8);
    if (mode == 3u) {
        if (M == 8u) { join = *p++; crc = sbc_crc(crc, join, 8); }
        else { join = *p & 0xF0u; crc = sbc_crc(crc, join, 4); acc = *p++; left = 4; }
    }
    for (i = 0; i < M * ch; i++) {                             /* scale factors, 4 bits each */
        if (left < 4u) { acc = acc << 8 | *p++; left += 8u; }
        left -= 4u; sf[i] = (acc >> left) & 15u;
        crc = sbc_crc(crc, (unsigned)sf[i] << 4, 4);
    }
    if (crc != b[3]) return SBC_BAD;
    /* the rule walks the subbands of a shared pool channel by channel to count, but hands out the last bits
     * alternating: this order does for both */
    for (i = 0; i < M; i++) for (c = 0; c < ch; c++) {
        const int f = sf[c * M + i], o = M == 8u ? loud8[rate][i] : loud4[rate][i];
        const int v = b[1] & 2u ? f : f ? (f - o > 0 ? (f - o) / 2 : f - o) : -5;
        need[mode < 2u ? c * M + i : i * ch + c] = (int8_t)v;
    }
    if (mode < 2u) for (c = 0; c < ch; c++) sbc_bits(need + c * M, bits + c * M, M, b[2]);
    else sbc_bits(need, bits, 2u * M, b[2]);
    for (i = 0; i < M; i++) for (c = 0; c < ch; c++) {
        const unsigned k = c * M + i, v = bits[mode < 2u ? k : i * ch + c];
        s->q[k].bits = (uint8_t)v; s->q[k].inv = inv[v]; s->q[k].down = (uint8_t)(29u - SBC_FRAC - sf[k]);
    }
    if (s->form != (uint8_t)(1u | M | ch << 1)) { memset(s->w, 0, sizeof s->w); s->form = (uint8_t)(1u | M | ch << 1); }
    for (blk = 0; blk < B; blk++, out += M) {
        for (c = 0; c < ch; c++) for (i = 0; i < M; i++) {
            const unsigned k = c * M + i, w = s->q[k].bits;
            if (!w) { S[c][i] = 0; continue; }
            while (left < w) { acc = acc << 8 | *p++; left += 8u; }
            left -= w;
            /* scale (2 v + 1) / (2^w - 1) - 1, times 2^(sf + 1) */
            S[c][i] = (int32_t)((2u * ((acc >> left) & ((1u << w) - 1u)) + 1u) * s->q[k].inv - (1u << 30)) >> s->q[k].down;
        }
        if (join) for (i = 0; i < M; i++) if (join & 0x80u >> i) { const int32_t m = S[0][i], d = S[1][i]; S[0][i] = m + d; S[1][i] = m - d; }
        for (c = 0; c < ch; c++) {
            if (M == 8u) sbc_slot(s->w[c][SBC_PAST + blk], S[c], (int16_t *)(void *)out + c, 8u);
            else sbc_slot(s->w[c][SBC_PAST + blk], S[c], (int16_t *)(void *)out + c, 4u);
        }
        if (ch == 1u) for (i = 0; i < M; i++) out[i] = (out[i] & 0xFFFFu) * 0x10001u;
    }
    for (c = 0; c < ch; c++) memmove(s->w[c][0], s->w[c][B], (SBC_PAST + 1u) * sizeof s->w[c][0]);
    return (int)frames;
}
#endif
