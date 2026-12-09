#ifndef FROST_REVERB_VOICING_H
#define FROST_REVERB_VOICING_H
#include "../common/frost_dsp.h"
/* The compact target retains unreachable float kernels for boot layout.
 * Keep their generated instructions unchanged; host/float builds use the
 * same voicing as the active compact backend. No workspace layout changes. */
#if defined(__arm__) && defined(GP5_FIRMWARE) && defined(FROST_REVERB_INT16)
#define FROST_REVERB_VOICING 0
#else
#define FROST_REVERB_VOICING 1
#endif
#define FROST_RV6_STATE_COUNT (FROST_REVERB_VOICING ? 22u : 16u)
#if defined(__GNUC__)
#define FROST_VOICE_INLINE static inline __attribute__((always_inline))
#else
#define FROST_VOICE_INLINE static inline
#endif
/* Wet excitation only: two 180 Hz poles. Dry audio never enters this filter. */
FROST_VOICE_INLINE float frost_reverb_send(float *z,float x)
{return frost_hp(z+1,frost_hp(z,x,frost_onepole(180.0f)),frost_onepole(180.0f));}
/* Feedback low shelf below 300 Hz. amount=1-g gives DC loop gain g*g:
 * about half the main decay time, with unity shelf gain at high frequency. */
FROST_VOICE_INLINE float frost_reverb_bass(float *z,float x,float amount)
{return x-amount*frost_lp(z,x,frost_onepole(300.0f));}
/* Jot/Moorer: a comb length L_i with feedback g decays 20*log10(g)/L_i dB/sample,
 * so equal gains make short combs die first and the longest ring alone (metallic).
 * g_i=decay^(L_i/Lmean) (Lmean=1218.5) gives all combs the same decay rate. */
FROST_VOICE_INLINE void frost_reverb_comb_gains(float *z,float decay)
{float step=decay-z[0];if(step<0.0f)step=-step;
if(step<=0.001f)return; /* settled, or still gliding within one step: keep the last gains, so a knob turn does not pay log2+exp2 per sample (the cached decay is not updated, so the step stays anchored) */
z[0]=decay;
if(decay<=0.0f){z[1]=z[2]=z[3]=z[4]=0.0f;return;}
float lg=frost_log2(decay);
z[1]=frost_exp2(lg*0.8280673f);if(z[1]>0.999f)z[1]=0.999f;
z[2]=frost_exp2(lg*0.9462454f);if(z[2]>0.999f)z[2]=0.999f;
z[3]=frost_exp2(lg*1.057858f);if(z[3]>0.999f)z[3]=0.999f;
z[4]=frost_exp2(lg*1.167829f);if(z[4]>0.999f)z[4]=0.999f;}
/* 4x4 Walsh/Hadamard feedback matrix (0.5 scale: strictly orthogonal, so the
 * mix preserves the feedback energy the per-line gains then decay). f holds
 * the scaled feedbacks g_i*fb_i on entry and the line inputs on exit, with
 * the diffused excitation s_in added to every line. */
FROST_VOICE_INLINE void frost_reverb_hadamard(float *f,float s_in)
{float a=f[0]+f[1],b=f[0]-f[1],c=f[2]+f[3],d=f[2]-f[3];
f[0]=s_in+0.5f*(a+c);f[1]=s_in+0.5f*(b+d);f[2]=s_in+0.5f*(a-c);f[3]=s_in+0.5f*(b-d);}
/* Slow triangle LFO for the FDN modulated taps: z[0] phase in [-1,1], z[1] dir.
 * Returns the parabolic shaping l*(1.5-0.5*l*l) (smooth at the turnarounds,
 * no sin()) and advances one sample at 4*0.6/44100 per step (~0.6 Hz full
 * cycle). State is sanitized on entry so a stale or poisoned slot can never
 * push a read tap out of its line. */
FROST_VOICE_INLINE float frost_reverb_mod(float *z)
{float l=z[0],dir=z[1];
if(!(dir==1.0f||dir==-1.0f))dir=1.0f;
if(l>1.0f)l=1.0f;else if(l<-1.0f)l=-1.0f;
{float shaped=l*(1.5f-0.5f*l*l);
l+=dir*5.4421769e-05f;
if(l>1.0f){l=2.0f-l;dir=-1.0f;}else if(l<-1.0f){l=-2.0f-l;dir=1.0f;}
z[0]=l;z[1]=dir;return shaped;}}
#endif
