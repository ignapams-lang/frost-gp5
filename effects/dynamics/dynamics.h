#ifndef FROST_DYNAMICS_H
#define FROST_DYNAMICS_H
/* Dyna Comp-, Compressor Plus-, nine-band EQ- and NS-2-inspired models. Per-instance
 * state only (no workspace). Parameters in library human units. */
#define FROST_GE9_BANDS 9u
typedef struct { float env,lp,sc,sm; } FrostDynaComp;   /* sc, sm: INSTR BASS detector high-pass and smoothing */
typedef struct { float env,tone,gain,shelf;unsigned n;float sc; } FrostCompPlus;   /* sc: PICKUP BASS detector high-pass */
#include "../common/frost_dsp.h"
typedef struct { float s[FROST_GE9_BANDS][2],k[FROST_GE9_BANDS],db[FROST_GE9_BANDS]; } FrostGE9;
typedef struct { float hp,env,gain;unsigned open; FrostKnobCache kc; float thr,close,rel; } FrostNS2;   /* kc..rel: 9-slot knob cache */
void frost_dynacomp_reset(FrostDynaComp *s);
void frost_compplus_reset(FrostCompPlus *s);
void frost_ge9_reset(FrostGE9 *s);
void frost_ns2_reset(FrostNS2 *s);
float frost_dynacomp_sample(FrostDynaComp *s,float x,const float *p);
float frost_compplus_sample(FrostCompPlus *s,float x,const float *p);
float frost_ge9_sample(FrostGE9 *s,float x,const float *p);
void frost_ge9_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
float frost_ns2_sample(FrostNS2 *s,float x,const float *p);
/* Band centres for tests/docs (Hz). */
extern const float frost_ge9_centres[FROST_GE9_BANDS];
#endif
