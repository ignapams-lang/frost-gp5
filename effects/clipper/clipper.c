#include "clipper.h"
#include "../common/frost_dsp.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

/* tiny filter states to exact zero, so silence stays silence */
static inline __attribute__((always_inline)) float cl_flush(float v){return (v<1e-20f && v>-1e-20f)?0.0f:v;}

void frost_clipper_reset(FrostClipper *s)
{__builtin_memset(s,0,sizeof(*s));}   /* every field, the BASS split too */
/* One block: the knob-derived values are computed once. The per-sample entry
 * is a one-sample block, so both paths use the same arithmetic. */
/* INSTR = BASS (effects/common/frost_bass.h): crossover, output low-pass, sign and loudness trim. */
#define CL_XOVER 200.0f
#define CL_LPF 5000.0f
#define CL_SIGN (-1.0f)
#define CL_TRIM 1.0f
static inline __attribute__((always_inline)) float cl_step(float xin,unsigned type,float a_hp,float knee,float drive,float bias,float a_tone,float makeup,float level,
    float *hp,float *aa,float *aa2,float *tone,float *dcx,float *dcy)
{
    float u,c,d;
    *hp+=a_hp*(xin-*hp);u=knee*drive*(xin-*hp)+bias;
    if(type==0u){if(u<0.0f)u*=0.6f;c=frost_soft_clip_aa(aa,u);}   /* the negative half 4.4 dB softer: even harmonics at any drive */
    else if(type==1u)c=frost_hard_clip_aa(aa,u);
    else c=frost_hard_clip_aa(aa2,2.5f*frost_hard_clip_aa(aa,u));
    *tone+=a_tone*(c-*tone);
    d=*tone-*dcx+0.997f**dcy;*dcx=*tone;*dcy=d;                  /* DC blocker (TANH's offset) */
    return makeup*d*level;
}
FROST_HOT FROST_NOINLINE FROST_OVL(clipper) void frost_clipper_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostClipper *s=(FrostClipper *)state;
    const unsigned type=p[3]>1.5f?2u:p[3]>0.5f?1u:0u;        /* TYPE: 0 TANH, 1 CLIP, 2 HEAVY */
    const float drive=frost_exp2(p[0]*0.06f)*(type==2u?4.0f:1.0f),   /* 1..64 (HEAVY 4..256) */
        knee=type==0u?1.0f:0.66666667f,                       /* the cubic knee's small-signal slope is 1.5 */
#ifdef CL_RAW
        makeup=1.0f,
#else
        /* Loudness makeup, fitted per TYPE on a dry guitar (2026-12-11; build with -DCL_RAW to
         * refit): the output starts near the guitar's level at DRIVE 0 and rises about 12 dB to
         * DRIVE 100, the three TYPEs alike within ~3 dB (HEAVY came out 11 dB louder before). */
        makeup=frost_exp2(0.16609640f*(type==0u?0.454f-0.1517f*p[0]:type==1u?-0.128f-0.1626f*p[0]:-21.908f+0.0514f*p[0])),
#endif
        bias=type==0u?0.25f:0.0f,                             /* TANH: offset and a softer negative half: even harmonics */
        a_hp=frost_onepole(type==2u?180.0f:30.0f),            /* HEAVY: tight low end before the gain */
        a_tone=frost_onepole(frost_clampf(1500.0f*frost_exp2(p[1]*0.03f),1500.0f,12000.0f)),
        level=frost_level(p[2]);
    float hp=s->hp,aa[2]={s->aa[0],s->aa[1]},aa2[2]={s->aa2[0],s->aa2[1]},tone=s->tone,dcx=s->dcx,dcy=s->dcy;
    (void)p_start;
    if((float)type!=s->type){aa[0]=aa[1]=aa2[0]=aa2[1]=0.0f;s->type=(float)type;}   /* another curve: no stale ADAA history */
    FROST_BASS_LOOP(frost_bass_on(p[4]),&s->bass.lp,&s->bass.sub,&s->bass.aux,x,y,n,CL_XOVER,20.0f,CL_LPF,level,CL_SIGN,CL_TRIM,cl_step(h_,type,a_hp,knee,drive,bias,a_tone,makeup,level,&hp,aa,aa2,&tone,&dcx,&dcy));
    s->hp=cl_flush(hp);s->tone=cl_flush(tone);s->dcx=cl_flush(dcx);s->dcy=cl_flush(dcy);s->aa[0]=aa[0];s->aa[1]=aa[1];s->aa2[0]=aa2[0];s->aa2[1]=aa2[1];
}
FROST_HOT FROST_NOINLINE FROST_OVL(clipper) float frost_clipper_sample(FrostClipper *s,float x,const float *p)
{float y;frost_clipper_block(s,&x,&y,1u,p,0);return y;}
#include "../../engine/overlay_far_off.h"
