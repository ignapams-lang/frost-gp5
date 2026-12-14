#ifndef FROST_BASSAMP_H
#define FROST_BASSAMP_H
/* BASSAMP ("BASS PREAMP"): a bass DI preamp in the SansAmp / SVT spirit.
 *
 *   dry  the clean bass through a gentle 35 Hz subsonic high-pass
 *   wet  the lows below ~80 Hz are shelved down 10 dB before the clipper (the
 *        low end stays tight), an asymmetric soft clipper (ADAA1, a little
 *        bias: even harmonics), the lows restored, a DC blocker and a soft
 *        ~6 kHz low-pass (speaker / presence)
 *   out  dry + BLEND * (wet - dry), then BASS (low shelf 80 Hz), MID (peak
 *        500 Hz) and TREBLE (high shelf 3.2 kHz), each +/-15 dB, 50 flat, and
 *        LEVEL (50 = unity, 100 = +12 dB).
 *
 * DRIVE 0..100 is 0..36 dB of gain into the clipper; a loudness makeup keeps
 * the wet level near the dry one (it rises about 3 dB to DRIVE 100). BLEND 0
 * is the clean DI. The EQ coefficients are recomputed only when a tone knob
 * moves; a band at 50 is skipped. No workspace, no libm in the audio path. */
#include "../common/frost_dsp.h"
typedef struct {
    float hp;             /* dry subsonic high-pass */
    float pre;            /* pre-emphasis low-pass (the shelved lows) */
    float aa;             /* ADAA1 previous clipper input */
    float post;           /* low restore after the clipper */
    float dcx,dcy;        /* DC blocker */
    float lp1,lp2;        /* soft high cut */
    float z[6];           /* EQ biquads: BASS, MID, TREBLE */
    float c[15];          /* their coefficients b0 b1 b2 a1 a2 */
    FrostKnobCache eq;    /* BASS, MID, TREBLE that c[] was computed for */
} FrostBassAmp;
void frost_bassamp_reset(FrostBassAmp *s);
float frost_bassamp_sample(FrostBassAmp *s,float x,const float *p);
void frost_bassamp_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
