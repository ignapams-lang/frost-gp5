#ifndef FROST_BASSWAH_H
#define FROST_BASSWAH_H
/* BASSWAH ("BASS ENVELOPE FILTER"): an envelope filter for funk and slap bass
 * (Mu-Tron / Q-Tron style low-pass mode).
 *
 * The envelope follows |x| (4 ms attack, DECAY 40..600 ms release) and opens a
 * Chamberlin state-variable low-pass from FREQ (80..600 Hz at rest) upwards; SENS
 * sets how far it goes. The frequency coefficient is linear in the envelope and
 * clamped to 0.45 (about 3.2 kHz), so no sin/tan per sample. RES 0..100 is Q
 * 0.7..5.6, bounded so the filter never self-oscillates; the input is scaled down
 * a little as Q rises. BLEND mixes the low-pass with the dry bass (0 dry, 100 filter).
 * No workspace, no libm in the audio path. */
typedef struct {
    float env;            /* envelope */
    float lp,bp;          /* state-variable filter */
} FrostBassWah;
void frost_basswah_reset(FrostBassWah *s);
float frost_basswah_sample(FrostBassWah *s,float x,const float *p);
void frost_basswah_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
