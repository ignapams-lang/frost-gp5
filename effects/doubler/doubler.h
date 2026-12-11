#ifndef FROST_DOUBLER_H
#define FROST_DOUBLER_H
/* DOUBLER ("DOUBLER"): a second guitar from the one you play. One copy of the
 * input, read from the modulation ring 10 to 40 ms late; every half second a
 * new random delay and level are chosen and the copy glides towards them, so
 * its timing drifts like a second take, its pitch wanders a few cents while
 * the delay moves (DETUNE limits how fast it may move) and its level breathes
 * (+/- 1.5 dB, the "velocity"). In STEREO the dry guitar leans left and the
 * double right (WIDTH), and left plus right is still twice the mono output.
 *
 * TIGHT 0..100 (0 = a tight double, 10..16 ms; 100 = loose, 10..40 ms),
 * DETUNE 0..100 (the most the delay may change: about 1..8 cents),
 * MIX 0..100 (0 dry, 50 both alike, 100 the double alone; constant power),
 * WIDTH 0..100 (STEREO only: 100 = dry left, double right).
 * The ring is FrostModulation's int16 view (2,304 words, 52 ms). */
#include "../modulation/modulation.h"
#define FROST_DOUBLER_WORDS FROST_MOD_PCM
typedef struct {
    FrostModulation *ring;    /* first member: engine/effect.c sets it like the modulators' */
    unsigned w,cnt,rng;       /* write index, samples to the next random target, xorshift state */
    float dl,rate,tdl;        /* delay now (samples), its glide rate, its target */
    float g,tg;               /* the double's level now and its target */
    float lp;                 /* a gentle low-pass on the double (another pickup, another amp) */
} FrostDoubler;
void frost_doubler_reset(FrostDoubler *s);
float frost_doubler_sample(FrostDoubler *s,float x,const float *p);
void frost_doubler_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
