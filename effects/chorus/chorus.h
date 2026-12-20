#ifndef FROST_CHORUS_H
#define FROST_CHORUS_H
#include "../modulation/modulation.h"
float frost_chorus_sample(FrostModulation *s,float input,const float *parameters);
/* The slot's per-sample entry (state: the slot's FrostChorusState): a one-sample block. */
float frost_chorus_slot_sample(void *state,float input,const float *parameters);
/* Settled block entry (engine/effect.c): state is the slot's FrostEffectState. p[3] is INSTR (GTR / BASS). */
void frost_chorus_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
#endif
