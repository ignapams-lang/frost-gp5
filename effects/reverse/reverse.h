#ifndef FROST_REVERSE_H
#define FROST_REVERSE_H
/* REVERSE: a reverse reverb, the late-80s rack sound behind dream-pop and shoegaze. Each note
 * comes back as a wash that swells up over TIME and stops dead, instead of decaying.
 * Frost's own code: no feedback anywhere, so it can never run away or ring on.
 *  - Half rate: rides the delay-class ring's 22,050 Hz path (frost_dr_*, delay.h), so it
 *    takes the chain's one delay memory (int16, as TAPE and SHIMMER).
 *  - Diffusion: three allpasses (3, 7, 11 ms, g 0.5) turn each note into a short cloud
 *    before it goes into the line, so every tap is a smear rather than an echo.
 *  - Swell: twelve taps spread unevenly over TIME (100 .. 700 ms), the last one at TIME
 *    itself; their gains rise towards the last, the shape set by SHAPE (0 = all equal, a gated
 *    reverb; 100 = a steep cubic rise, the classic reverse). The gains are normalised so the
 *    wash is about as loud as the guitar whatever SHAPE.
 *  - After the taps: two short allpasses (3, 7 ms, g 0.5) blur the steps between taps, then
 *    TONE, a one-pole low-pass (1 .. 9 kHz).
 *  - TIME glides (at most 16 half-rate samples a block), so turning it bends the wash instead
 *    of clicking.
 *  - Ring words: one 16,384-word ring with one pointer for the diffusers and the line (each
 *    index is one mask); after a reset it is cleared in pieces over the first 1,024 samples
 *    (23 ms, dry only meanwhile).
 * MIX is a full crossfade: 0 dry, 100 all wash.
 * Parameters (library human units): TIME 100..700 ms, SHAPE, MIX, TONE 0..100.
 * No libm, no divide in the sample loop. */
#include "../delay/delay.h"
#define FROST_REVERSE_WORDS 16384u               /* ring words used (power of two) */
#define FROST_REVERSE_TAPS 12u
typedef char FrostReverseRingFits[(FROST_REVERSE_WORDS<=FROST_DELAY_WORDS)?1:-1];
typedef struct {
    FrostDelay *ring;      /* the delay workspace (first member: engine/effect.c sets it like TAPE's) */
    unsigned n;            /* the ring's pointer (half-rate steps) */
    unsigned clear;        /* samples of the reset clear done (1,024 = ready) */
    float time;            /* TIME in half-rate samples, gliding (0 = not set yet) */
    float lp;              /* TONE's state */
} FrostReverse;
void frost_reverse_reset(FrostReverse *s);
float frost_reverse_sample(FrostReverse *s,float x,const float *p);
void frost_reverse_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
