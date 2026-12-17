#ifndef FROST_BASSCHO_H
#define FROST_BASSCHO_H
/* BASSCHO ("BASS CHORUS"): a bass chorus in the spirit of a CEB-3. Only the part of the
 * signal above LOW FILT goes through the chorus line, so the low end stays dry and solid;
 * the direct signal always passes untouched and the chorus voice is added on top.
 *
 *   wet  = HI FILT two-pole low-pass of the line, read at 6.5 ms +/- 4 ms * DEPTH (triangle LFO)
 *   line = LOW FILT two-pole high-pass of the input
 *   out  = in + E.LEVEL * wet
 *
 * p: RATE 0.10..8.00 Hz, DEPTH 0..100, E.LEVEL 0..100 (100: the voice as loud as the
 * filtered direct signal), LOW FILT 20..800 Hz (20: the whole signal is chorused),
 * HI FILT 1,000..10,000 Hz. Mono. Workspace: the modulation ring (first member). The
 * filter coefficients follow LOW FILT and HI FILT through a knob cache, so a settled block
 * computes them once. */
#include "../modulation/modulation.h"
#include "../common/frost_dsp.h"
typedef struct {
    FrostModulation *ring;    /* first member: bound like FrostModState.ring */
    float phase,distance;     /* LFO phase 0..1, current read distance in samples */
    float hp[2],lp[2];        /* the line's high-pass, the voice's low-pass */
    float a_lo,a_hi;          /* one-pole coefficients for LOW FILT and HI FILT */
    FrostKnobCache kc;        /* LOW FILT, HI FILT */
} FrostBassCho;
void frost_basscho_reset(FrostBassCho *s);
float frost_basscho_sample(FrostBassCho *s,float x,const float *p);
void frost_basscho_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
#endif
