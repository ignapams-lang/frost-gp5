/* FORMANT: a vowel (formant) filter for the Frost GP-5, written for this firmware (see formant.h). */
#include "formant.h"
#include "../common/frost_dsp.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

#define FM_XFADE 0.004f      /* ENGAGE edge, seconds */
#define FM_ATTACK 0.0113f    /* TOUCH envelope attack, about 2 ms */
#define FM_TOUCH 4.0f        /* TOUCH: an envelope of 0.25 (-12 dBFS) reaches TARGET */
#define FM_MAKEUP 1.85f      /* the filter's level with LEVEL 50, MIX 100 (host-calibrated, tests/test_formant.py) */
#define FM_TOP 8000.0f       /* no formant above this, whatever SHIFT */

/* A, E, I, O, U: F1, F2, F3 in Hz, then their levels. Rounded from published averages of adult
 * speech; the levels are flattened (the upper formants lifted) so the vowels read on a guitar. */
static const float fm_vowels[5][6] FROST_XRODATA={   /* read every 16 samples */
    { 730.0f,1090.0f,2440.0f, 1.00f,1.00f,0.45f},   /* A */
    { 530.0f,1840.0f,2480.0f, 1.00f,0.65f,0.60f},   /* E */
    { 270.0f,2290.0f,3010.0f, 0.90f,0.55f,0.50f},   /* I */
    { 570.0f, 840.0f,2410.0f, 1.00f,0.85f,0.30f},   /* O */
    { 300.0f, 870.0f,2240.0f, 1.00f,0.60f,0.20f}    /* U */
};

/* Chamberlin coefficient at 88.2 kHz for the formant between two vowels (fr of the way), moved by
 * scale (SHIFT, in sin01 phase per Hz), kept below FM_TOP. */
static inline __attribute__((always_inline)) float fm_coef(float a,float b,float fr,float scale)
{float ph=(a+(b-a)*fr)*scale;if(ph>FM_TOP*(0.5f/(2.0f*FROST_FS)))ph=FM_TOP*(0.5f/(2.0f*FROST_FS));return 2.0f*frost_sin01_inl(ph);}
static inline __attribute__((always_inline)) float fm_flush(float v){return (v<1e-20f && v>-1e-20f)?0.0f:v;}

void frost_formant_reset(FrostFormant *s)
{
    unsigned k;
    for(k=0;k<3u;++k){s->low[k]=0.0f;s->band[k]=0.0f;s->f[k]=0.0f;s->g[k]=0.0f;}
    s->ramp=0.0f;s->blend=0.0f;s->env=0.0f;s->tick=0u;s->armed=0;
    s->k_res=s->k_shift=s->k_glide=s->k_e=s->k_scale=s->k_rstep=0.0f;s->k_valid=0u;
}
/* One block. Everything that depends only on the knobs is computed once a call; the formant
 * coefficients every 16 samples by the state's count. The per-sample entry is a one-sample
 * block: the same arithmetic in the same order, so block == sample. */
FROST_HOT FROST_NOINLINE FROST_OVL(formant) void frost_formant_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostFormant *s=(FrostFormant *)state;unsigned i;
    if(p[4]<=0.5f)s->armed=1;
    const int hold=p[4]>0.5f && s->armed;
    int mode=(int)(p[7]+0.5f);if(mode<0)mode=0;else if(mode>2)mode=2;
    /* the same values as before, recomputed only when their knob changed (k_* in formant.h) */
    if(!s->k_valid || p[3]!=s->k_res || p[6]!=s->k_shift || p[2]!=s->k_glide){   /* one check: any of the three moved */
        s->k_res=p[3];s->k_shift=p[6];s->k_glide=p[2];s->k_valid=1u;
        s->k_e=frost_exp2(frost_clampf(p[3],0.0f,100.0f)*-0.0125f);
        s->k_scale=frost_exp2(frost_clampf(p[6],-12.0f,12.0f)*(1.0f/12.0f))*(0.5f/(2.0f*FROST_FS));
        s->k_rstep=1.0f/(frost_clampf(p[2],10.0f,2000.0f)*0.001f*FROST_FS);}
    const float vowel=frost_clampf(p[0],0.0f,100.0f)*0.04f,                 /* 0..4 */
        span=frost_clampf(p[1],0.0f,100.0f)*0.04f-vowel,
        e=s->k_e,                                                            /* 1 .. 0.42 */
        q=0.33f*e*e,                                                         /* damping 0.33 .. 0.058 (Q 3 .. 17) */
        mk=FM_MAKEUP*0.574456f*e,                                            /* q x 1/sqrt(q) x makeup */
        scale=s->k_scale,                                                    /* Hz -> sin01 phase at 88.2 kHz */
        rstep=s->k_rstep,
        rel=2.0f*rstep,
        xstep=1.0f/(FM_XFADE*FROST_FS),
        mix=frost_clampf(p[8],0.0f,100.0f)*0.01f,
        level=frost_clampf(p[9],0.0f,100.0f)*0.02f;
    const float want=hold?1.0f:0.0f,bwant=mode==1?want:1.0f;
    float l0=s->low[0],l1=s->low[1],l2=s->low[2],b0=s->band[0],b1=s->band[1],b2=s->band[2];
    float f0=s->f[0],f1=s->f[1],f2=s->f[2],g0=s->g[0],g1=s->g[1],g2=s->g[2];
    float ramp=s->ramp,blend=s->blend,env=s->env;
    unsigned tick=s->tick;
    (void)p_start;
    for(i=0;i<n;++i){
        const float xi=x[i];
        float h,wet;
        if(!(tick&15u)){   /* refresh the formants: where the vowel is now */
            float pos=ramp,v,fr;unsigned j;
            if(mode==2){float t=env*FM_TOUCH;if(t>1.0f)t=1.0f;if(t>pos)pos=t;}
            v=vowel+span*pos;if(v<0.0f)v=0.0f;else if(v>4.0f)v=4.0f;
            j=(unsigned)v;if(j>3u)j=3u;fr=v-(float)j;
            {const float *a=fm_vowels[j],*b=fm_vowels[j+1u];
             f0=fm_coef(a[0],b[0],fr,scale);f1=fm_coef(a[1],b[1],fr,scale);f2=fm_coef(a[2],b[2],fr,scale);
             g0=mk*(a[3]+(b[3]-a[3])*fr);g1=mk*(a[4]+(b[4]-a[4])*fr);g2=mk*(a[5]+(b[5]-a[5])*fr);}
        }
        /* three band-passes, each two substeps (2x oversampled, the input held) */
        l0+=f0*b0;h=xi-l0-q*b0;b0+=f0*h; l0+=f0*b0;h=xi-l0-q*b0;b0+=f0*h;
        l1+=f1*b1;h=xi-l1-q*b1;b1+=f1*h; l1+=f1*b1;h=xi-l1-q*b1;b1+=f1*h;
        l2+=f2*b2;h=xi-l2-q*b2;b2+=f2*h; l2+=f2*b2;h=xi-l2-q*b2;b2+=f2*h;
        wet=g0*b0+g1*b1+g2*b2;
        if(!(++tick&63u)){l0=fm_flush(l0);l1=fm_flush(l1);l2=fm_flush(l2);b0=fm_flush(b0);b1=fm_flush(b1);b2=fm_flush(b2);env=fm_flush(env);}
        y[i]=blend>0.0f?xi+blend*(level*(xi+mix*(wet-xi))-xi):xi;
        if(ramp<want){ramp+=rstep;if(ramp>want)ramp=want;}
        else if(ramp>want){ramp-=rstep;if(ramp<want)ramp=want;}
        if(blend<bwant){blend+=xstep;if(blend>bwant)blend=bwant;}
        else if(blend>bwant){blend-=xstep;if(blend<bwant)blend=bwant;}
        if(mode==2){const float a=xi<0.0f?-xi:xi;env+=(a-env)*(a>env?FM_ATTACK:rel);}
    }
    s->low[0]=l0;s->low[1]=l1;s->low[2]=l2;s->band[0]=b0;s->band[1]=b1;s->band[2]=b2;
    s->f[0]=f0;s->f[1]=f1;s->f[2]=f2;s->g[0]=g0;s->g[1]=g1;s->g[2]=g2;
    s->ramp=ramp;s->blend=blend;s->env=env;s->tick=tick;
}
FROST_HOT FROST_NOINLINE FROST_OVL(formant) float frost_formant_sample(FrostFormant *s,float x,const float *p)
{float y;frost_formant_block(s,&x,&y,1u,p,0);return y;}
#include "../../engine/overlay_far_off.h"
