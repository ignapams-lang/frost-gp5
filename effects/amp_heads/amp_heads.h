#ifndef FROST_AMP_HEADS_H
#define FROST_AMP_HEADS_H
#include <stdint.h>
#include "../common/block.h"
/* Seven original algorithmic voices, no captures, speaker filter or workspace.
 * The voice coefficients are copied on reset; all signal histories are local. */
typedef struct {
    float hp[3],low,mid,presence,bass,previous,aa[2],dc,envelope;
    float input_hp,inter_hp,drive,stage_drive,power_drive,bias,sag,mid_voice;
    float low_hz,high_hz,brightness,trim;
    float power_last;  /* 2026-12-08: lead voices, last power-clip input (ADAA); was clip_skew, now per block */
    float tight;       /* second pre-clip high-pass, lead voices, base rate; was the stage count */
    uint32_t voice;
    float miller[3];   /* beta.10+: pre-clip low-pass per cascaded stage (lead voices) */
} FrostAmpHead;
void frost_amphead_reset(FrostAmpHead *s,unsigned voice);
float frost_amphead_sample(FrostAmpHead *s,float x,const float *p);
void frost_amphead_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
#ifdef FROST_OVERLAYS
/* Overlay builds: the lead voices (4-6) in their own module, ampleads (amp_heads.c). */
float frost_amplead_sample(FrostAmpHead *s,float x,const float *p);
void frost_amplead_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
#endif
extern FrostBlockFn frost_amphead_block_kernel;
#endif
