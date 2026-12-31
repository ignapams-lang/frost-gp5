#ifndef FROST_REVERBS16_H
#define FROST_REVERBS16_H
#include "reverbs.h"
#include "../reverb/reverb16.h"
typedef struct { FrostReverb16 *ws; } FrostReverbModel16;
/* SPACE's PREDELAY: at most 60 ms at 24,000 Hz, and the word being written, in the first words of the workspace (even). */
#define RV6_PRE_MAX 1440u
#define RV6_PRE_WORDS (RV6_PRE_MAX+2u)
/* SPACE's own use of the workspace's error[] (the half-float lines do not use it; a reset clears it). KNOB and ON:
 * this block's PREDELAY and on/off. PRE: PREDELAY's state (Rv6Pre). Side: low-pass and bass shelf states, its last
 * three half-rate samples, its on/off level (ON, smoothed). */
enum { RV6_KNOB, RV6_ON, RV6_PRE, RV6_SIDE_LP=RV6_PRE+4, RV6_SIDE_BASS, RV6_SIDE_1, RV6_SIDE_2, RV6_SIDE_3, RV6_SIDE_GAIN };
/* Write position + 1 (0 after a reset), the delay it plays, the one it fades to, that fade (of 256). */
typedef struct
#if defined(__GNUC__)
__attribute__((may_alias))
#endif
{ uint32_t pos,now,next,fade; } Rv6Pre;
void r16_rv6_predelay(FrostReverb16 *s,float *u,unsigned n);
void frost_16_rv6_reset(FrostReverbModel16 *s);
float frost_16_rv6_sample(FrostReverbModel16 *s,float x,const float *p);
void frost_16_rv6_block(FrostReverbModel16 *s,const float *x,float *out,unsigned count,const float *p);
void frost_16_spring_reset(FrostReverbModel16 *s);
float frost_16_spring_sample(FrostReverbModel16 *s,float x,const float *p);
void frost_16_spring_block(FrostReverbModel16 *s,const float *x,float *out,unsigned count,const float *p);
#endif
