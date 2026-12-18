#ifndef FROST_CLIPPER_H
#define FROST_CLIPPER_H
#include "../common/frost_bass.h"
/* CLIPPER ("CLIPPER DIST"): three plain clippers in one block, picked by TYPE.
 *
 *   TANH   rational tanh, offset and a softer negative half: soft, odd and even harmonics
 *   CLIP   cubic-knee hard clip, symmetric: odd harmonics, a flat top
 *   HEAVY  low end tightened before two hard-clip stages: compressed, aggressive
 *
 * Every clipper runs with first-order antiderivative anti-aliasing (ADAA1,
 * effects/common/frost_dsp.h), so high DRIVE does not fold back into the audio.
 * DRIVE 0..100 is 0..36 dB of gain (HEAVY adds 12 dB), TONE 0..100 a low-pass
 * from 1.5 to 12 kHz, LEVEL follows the drives' convention (50 = unity, 100 =
 * +12 dB). A DC blocker removes TANH's offset. About 8 floats of state, no
 * workspace, no libm in the audio path. */
typedef struct {
    float hp;             /* input high-pass (HEAVY tightens the low end) */
    float aa[2],aa2[2];   /* ADAA1 state, first and second stage (hard clip: previous input and its F) */
    float tone;           /* TONE low-pass state */
    float dcx,dcy;        /* DC blocker */
    float type;           /* the last TYPE, to reset the clipper memories on a change */
    FrostBassSplit bass;   /* INSTR = BASS: effects/common/frost_bass.h */
} FrostClipper;
void frost_clipper_reset(FrostClipper *s);
float frost_clipper_sample(FrostClipper *s,float x,const float *p);
void frost_clipper_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
