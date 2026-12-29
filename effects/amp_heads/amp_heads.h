#ifndef FROST_AMP_HEADS_H
#define FROST_AMP_HEADS_H
#include <stdint.h>
#include "../common/block.h"
/* Seven original algorithmic voices, no captures, speaker filter or workspace.
 * The clean voices (0-3) copy their coefficients on reset. The lead voices (4-6: UK-800, CALI, BROWN) run
 * effects/common/lead_circuit.h with constant values, over the same bytes (lead). */
#include "../common/lead_circuit.h"
typedef union {
    struct {
        float hp[3],low,mid,presence,bass,previous,aa[2],dc,envelope;
        float input_hp,inter_hp,drive,stage_drive,power_drive,bias,sag,mid_voice;
        float low_hz,high_hz,brightness,trim,spare[2];
        uint32_t voice;                /* word 26, as FrostLead */
    };
    FrostLead lead;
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
