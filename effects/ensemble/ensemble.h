#ifndef FROST_ENSEMBLE_H
#define FROST_ENSEMBLE_H
#include <stdint.h>
/* ENSEMBLE ("CHORUS ENSEMBLE"): a port of Airwindows ChorusEnsemble (Chris Johnson,
 * MIT license; see THIRD_PARTY_NOTICES.md and the header of ensemble.c) to the
 * GP-5: four chorus voices at one, two, three and four times the base delay, each
 * swept by the same slow sine a radian apart, for a thick string-machine chorus.
 *
 * The original, kept: the four taps, their 3-point read with its "/50" curvature
 * term, the 0.125 sum, the "air" stage that adds back the highs the reads lose
 * (scaled by MIX), the sweep depth that follows MIX, and the dry/wet mix.
 *
 * Changed for the pedal:
 *  - the voices read the first 2,048 words of the modulation ring as 16-bit
 *    samples (+/-4.0); DEPTH 100 is a base delay of 400 samples, the original's
 *    DEPTH knob at about 0.74 (its own top, 980, needs a 5,000 sample ring), and
 *    the shortest tap reads at least the newest sample.
 *  - the four sines come from one rotating (cos, sin) pair and fixed rotations by
 *    one, two and three radians; the pair is pulled back to unit length every
 *    64 samples. No sine per sample.
 *  - mono; without the original's floating-point dither.
 *
 * p: SPEED 0..100 (50: 0.9 Hz; 100: 7 Hz), DEPTH 0..100 (67: base delay 120
 * samples, 2.7 ms), MIX 0..100 (0 dry, 100 voices only), INSTR GTR / BASS (the voices
 * take only the highs above 150 Hz). Workspace: the modulation
 * ring, through buf; a null buf passes the input through. */
typedef struct {
    int16_t *buf;                     /* first member: the workspace's 16-bit ring */
    unsigned wr;                      /* write position, 0..2047 */
    float c,s;                        /* cos and sin of the sweep */
    float air_prev,air_even,air_odd;  /* the original's air stage */
    unsigned count;                   /* samples processed: the air stage's flip, renorm, flush */
    float blp;                        /* INSTR BASS: the lows of the 150 Hz split */
} FrostEnsemble;
void frost_ensemble_reset(FrostEnsemble *s);
float frost_ensemble_sample(FrostEnsemble *s,float x,const float *p);
void frost_ensemble_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
#endif
