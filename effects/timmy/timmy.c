#include "timmy.h"
#include "../common/frost_dsp.h"
#include "../common/frost_bass.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

/* tiny filter states to exact zero, so silence stays silence */
static inline __attribute__((always_inline)) float tm_flush(float v){return (v<1e-20f && v>-1e-20f)?0.0f:v;}
static inline __attribute__((always_inline)) float tm_out(float v){return frost_rail(v,8.0f);}   /* drive_out's limiter */

void frost_timmy_reset(FrostTimmy *s){frost_drive_reset(s);}
/* One block: the knob-derived values are computed once (five parameters do
 * not fit FrostKnobCache's four keys). The per-sample entry is a one-sample
 * block, so both paths use the same arithmetic. Hot state lives in locals
 * and is written back at the end; z[6..7] are the clipper's ADAA1 history. */
static inline __attribute__((always_inline)) float tm_step(float xi,float a_bass,float bass_mix,float a_pre,float clip,float g_in,float inv_clip,
    float bias_in,float bias_out,float a_treb,float a20,float out,float *lp_b,float *pre,float *treb,float *hp,float *aa)
{
    float u,v;
    *lp_b+=a_bass*(xi-*lp_b);
    u=(xi-*lp_b)+bass_mix**lp_b;
    *pre+=a_pre*(u-*pre);u=*pre;
    v=u+clip*(frost_soft_clip_aa(aa,u*g_in*inv_clip+bias_in)-bias_out);
    *treb+=a_treb*(v-*treb);v=*treb;
    *hp+=a20*(v-*hp);v-=*hp;
    return tm_out(v*out);
}
/* INSTR = BASS (effects/common/frost_bass.h): crossover, sign and loudness trim (no extra low-pass: TREBLE already is one). */
#define TM_XOVER 160.0f
#define TM_SIGN (-1.0f)
#define TM_TRIM 1.0f
FROST_HOT FROST_NOINLINE FROST_OVL(timmy) void frost_timmy_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostDrive *s=(FrostDrive *)state;
    const unsigned mode=p[4]>1.5f?2u:p[4]>0.5f?1u:0u;   /* 0 CLEAR, 1 ASYM, 2 RAY */
    const float t=p[0]*0.01f,
        g_in=(1.5f+45.0f*t*t)*(mode==2u?1.25f:1.0f),
        bass_mix=(0.15f+0.85f*p[1]*0.01f)*(mode==2u?1.19f:1.0f),
        a_bass=frost_onepole(180.0f),a_pre=frost_onepole(7500.0f),a20=frost_onepole(20.0f),
        fc=1200.0f*frost_exp2((mode==2u?3.0589f:3.5443f)*p[2]*0.01f),   /* top 14 kHz (RAY 10 kHz) */
        a_treb=frost_onepole(fc),
        clip=mode==0u?0.85f:mode==1u?0.75f:0.80f,
        inv_clip=mode==0u?(1.0f/0.85f):mode==1u?(1.0f/0.75f):(1.0f/0.80f),
        comp=mode==0u?0.6617f:mode==1u?0.7223f:0.6675f,   /* per-mode loudness makeup: each mode matches BREAK (defaults) within 0.1 dB on a 220.5 Hz sine at 0.3, defaults elsewhere */
        bias_in=mode==1u?0.25f:0.0f,
        bias_out=mode==1u?frost_soft_clip(0.25f):0.0f,   /* the clipper's static output at the bias */
        out=comp*frost_level(p[3]);
    float lp_b=s->z[0],pre=s->z[1],treb=s->z[2],hp=s->z[3],aa[2]={s->z[6],s->z[7]};
    (void)p_start;
    FROST_BASS_LOOP(frost_bass_on(p[5]),&s->z[4],&s->z[5],&s->z[8],x,y,n,TM_XOVER,20.0f,0.0f,frost_level(p[3]),TM_SIGN,TM_TRIM,
        tm_step(h_,a_bass,bass_mix,a_pre,clip,g_in,inv_clip,bias_in,bias_out,a_treb,a20,out,&lp_b,&pre,&treb,&hp,aa));
    s->z[0]=tm_flush(lp_b);s->z[1]=tm_flush(pre);s->z[2]=tm_flush(treb);s->z[3]=tm_flush(hp);
    s->z[6]=aa[0];s->z[7]=aa[1];
}
FROST_HOT FROST_NOINLINE FROST_OVL(timmy) float frost_timmy_sample(FrostTimmy *s,float x,const float *p)
{float y;frost_timmy_block(s,&x,&y,1u,p,0);return y;}
#include "../../engine/overlay_far_off.h"
