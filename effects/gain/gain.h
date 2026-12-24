#ifndef FROST_GAIN_H
#define FROST_GAIN_H
#include "../common/frost_dsp.h"
/* GAIN (type 0, "GAIN BOOST"): the merged input gain + clean boost. GAIN is
 * -24..+24 dB (0 = unity, the old INPUT GAIN multiplier and the old BOOST
 * 0..+20 dB both map here on preset load); BRIGHT adds the old BOOST's
 * gentle treble lift (+4 dB shelf above ~2.5 kHz, scaled by BRIGHT).
 * The linear gain is computed once per block and ramped across it. */
typedef struct { float bright; } FrostGainBoost;
static inline float frost_gainboost_brightness(float bright)
{return bright>0.0f?(bright<1.0f?bright:1.0f):0.0f;}
static inline float frost_gainboost_lift(float *history,float x,float amount)
{return x+amount*frost_hp(history,x,0.26264000f);}   /* frost_onepole(2500) */
void frost_gainboost_reset(FrostGainBoost *s);
float frost_gainboost_sample(FrostGainBoost *s,float x,const float *p);
void frost_gainboost_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
