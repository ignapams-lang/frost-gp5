#include "octavia.h"
#include "../common/frost_dsp.h"
#include "../common/frost_bass.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

/* tiny filter states to exact zero, so silence stays silence */
static inline __attribute__((always_inline)) float oc_flush(float v){return (v<1e-20f && v>-1e-20f)?0.0f:v;}
#define OC_BIAS 0.2f                                   /* uneven halves: even harmonics in the plain fuzz too */

void frost_octavia_reset(FrostOctavia *s){__builtin_memset(s,0,sizeof(*s));}   /* every field, the BASS split too */
/* One 88.2 kHz step: rectify, remove the offset, mix with the plain guitar, clip. */
static inline __attribute__((always_inline)) float oc_step(float u,float *rdc,float a_r,float dry,float wet)
{
    float r=__builtin_fabsf(u);
    *rdc+=a_r*(r-*rdc);
    return frost_hard_clip(dry*u+wet*(r-*rdc)+OC_BIAS)-OC_BIAS*(1.5f-0.5f*OC_BIAS*OC_BIAS);   /* 0 in, 0 out: no thump when it starts */
}
/* One input sample: band-limit, two half-rate rectifier steps (1 2 1 decimation), tone, DC blocker. */
static inline __attribute__((always_inline)) float oc_body(float xi,float a_hp,float a_lp,float a_r,float dry,float wet,float a_tone,float out,
    float *hp,float *lp,float *x1,float *rdc,float *c1,float *tone,float *dcx,float *dcy)
{
    float c,m;
    *hp+=a_hp*(xi-*hp);*lp+=a_lp*(xi-*hp-*lp);
    m=oc_step(0.5f*(*x1+*lp),rdc,a_r,dry,wet);*x1=*lp;
    c=*c1+m+m;*c1=oc_step(*lp,rdc,a_r,dry,wet);c+=*c1;      /* 1 2 1: half as much folding as the plain mean */
    *tone+=a_tone*(c-*tone);
    *dcy=*tone-*dcx+0.997f**dcy;*dcx=*tone;                   /* DC blocker, 21 Hz */
    return out**dcy;
}
/* INSTR = BASS (effects/common/frost_bass.h): crossover, output low-pass, sign and loudness trim. */
#define OC_XOVER 200.0f
#define OC_LPF 5000.0f
#define OC_SIGN (-1.0f)
#define OC_TRIM 1.0f
FROST_HOT FROST_NOINLINE FROST_OVL(octavia) void frost_octavia_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostOctavia *s=(FrostOctavia *)state;
    const float g=2.0f*frost_exp2(p[0]*0.065f),             /* 6..45 dB */
        oct=p[1]*0.01f,
        dry=0.66666667f*g*(1.0f-oct),wet=0.66666667f*g*2.0f*oct,   /* the octave of a rectified sine is 7 dB below it */
        a_hp=frost_onepole(120.0f),a_lp=frost_onepole(1500.0f),
        a_r=frost_onepole(50.0f),                           /* 100 Hz at the doubled rate */
        a_tone=frost_onepole(800.0f*frost_exp2(p[2]*0.035f)),
        /* Loudness makeup in dB, fitted on guitar notes (2026-12-12): near the guitar's level at DRIVE 0, about
         * 8 dB over it at DRIVE 100, whatever OCTAVE is. 0.25: the decimation filter's gain. */
        out=0.25f*frost_db_to_gain(-1.0f+p[0]*(0.0017f*p[0]-0.32f))*frost_level(p[3]);
    float hp=s->hp,lp=s->lp,x1=s->x1,rdc=s->rdc,c1=s->c1,tone=s->tone,dcx=s->dcx,dcy=s->dcy;
    (void)p_start;
    FROST_BASS_LOOP(frost_bass_on(p[4]),&s->bass.lp,&s->bass.sub,&s->bass.aux,x,y,n,OC_XOVER,20.0f,OC_LPF,frost_level(p[3]),OC_SIGN,OC_TRIM,
        oc_body(h_,a_hp,a_lp,a_r,dry,wet,a_tone,out,&hp,&lp,&x1,&rdc,&c1,&tone,&dcx,&dcy));
    s->hp=oc_flush(hp);s->lp=oc_flush(lp);s->x1=oc_flush(x1);s->rdc=oc_flush(rdc);s->c1=c1;s->tone=oc_flush(tone);s->dcx=oc_flush(dcx);s->dcy=oc_flush(dcy);
}
FROST_HOT FROST_NOINLINE FROST_OVL(octavia) float frost_octavia_sample(FrostOctavia *s,float x,const float *p)
{float y;frost_octavia_block(s,&x,&y,1u,p,0);return y;}
#include "../../engine/overlay_far_off.h"
