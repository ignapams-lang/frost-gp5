#ifndef FROST_FLUTTER_H
#define FROST_FLUTTER_H
#include <stdint.h>
/* FLUTTER ("TAPE FLUTTER"): a port of Airwindows Flutter2 (Chris Johnson, MIT
 * license; see THIRD_PARTY_NOTICES.md and the header of flutter.c) to the GP-5:
 * the wobble of a worn tape transport on its own, without the echo or the reverb
 * (LOFI has wow and flutter only inside its tape reverb, on the delay memory).
 *
 * The original, kept: a short delay swept by a sine, depth up to 180 samples;
 * every cycle the sweep picks a new speed between 24 % and 98 % of SPEED at
 * random, so the wobble never settles into a regular vibrato; linear read; dry/wet.
 *
 * Changed for the pedal:
 *  - the delay lives in the first 2,048 words of the modulation ring as 16-bit
 *    samples (+/-4.0).
 *  - the sine is the frost_sin01 polynomial, inline, on a phase in [0, 1); the
 *    random speed comes from the kernel's own xorshift (the original takes it from
 *    its dither generator).
 *  - mono; without the original's floating-point dither.
 *
 * p: FLUTTER 0..100 (depth: 50 = up to 11 samples, 100 = up to 180), SPEED 0..100
 * (50: a cycle of 4 to 17 Hz), MIX 0..100 (100 = only the wobbled signal), INSTR
 * GTR / BASS (the lows below 150 Hz keep their pitch).
 * Workspace: the modulation ring, through buf; a null buf passes the input through. */
typedef struct {
    int16_t *buf;       /* first member: the workspace's 16-bit ring */
    unsigned wr;        /* write position, 0..2047 */
    float phase;        /* sweep, 0..1 (the original's sweep / 2 pi) */
    float nextmax;      /* this cycle's share of SPEED, 0.24..0.98 */
    uint32_t rng;       /* xorshift32, a new share each cycle */
    float blp;          /* INSTR BASS: the lows of the 150 Hz split */
} FrostFlutter;
void frost_flutter_reset(FrostFlutter *s);
float frost_flutter_sample(FrostFlutter *s,float x,const float *p);
void frost_flutter_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
#endif
