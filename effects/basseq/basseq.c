#include "basseq.h"
#include <stdint.h>
#include "../common/frost_dsp.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

const float frost_basseq_centres[FROST_BASSEQ_BANDS]={50.0f,120.0f,400.0f,500.0f,800.0f,4500.0f,10000.0f};
/* {-cos w0, (1-tan(B/2))/(1+tan(B/2))}, B one octave around the centre (B = w0 (sqrt 2 - 1/sqrt 2)), at
 * 44.1 kHz: the 9-BAND EQ's formula (its 500 Hz row is the same numbers). */
static const float bq_k[FROST_BASSEQ_BANDS][2]={
    {-0.999974625895f,0.994975362391f},
    {-0.999853848097f,0.987983015784f},
    {-0.998376489895f,0.960492438344f},
    {-0.997463651664f,0.950854581955f},
    {-0.993511231149f,0.922485229751f},
    {-0.801413621868f,0.625168482982f},
    {-0.145519215175f,0.289363218241f}};
void frost_basseq_reset(FrostBassEq *s)
{unsigned i;for(i=0;i<FROST_BASSEQ_BANDS;++i){s->s[i][0]=s->s[i][1]=0.0f;s->db[i]=0.0f;s->k[i]=1.0f;}}
/* One call a block, like the 9-BAND EQ: the band gains follow their knobs (recomputed only when a
 * knob's bits change), then each band runs over the whole block in registers. The per-sample
 * entry is a one-sample block (bit-identical). */
FROST_HOT FROST_NOINLINE FROST_OVL(basseq) void frost_basseq_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostBassEq *s=(FrostBassEq *)state;unsigned i,f;(void)p_start;
    for(i=0;i<FROST_BASSEQ_BANDS;++i){union {float f;uint32_t u;} a,b;a.f=p[i];b.f=s->db[i];
        if(a.u!=b.u){s->db[i]=p[i];s->k[i]=frost_db_to_gain(p[i]);}}
    for(f=0;f<n;++f)y[f]=x[f];
    for(i=0;i<FROST_BASSEQ_BANDS;++i){
        const float k1=bq_k[i][0],k2=bq_k[i][1],K=s->k[i],g0=0.5f*(1.0f+K),g1=0.5f*(1.0f-K);float s0=s->s[i][0],s1=s->s[i][1];
        if(K==1.0f){   /* a flat band passes the signal; its allpass keeps running so a later boost starts clean */
            for(f=0;f<n;++f){float v=y[f]-k2*s1,u=v-k1*s0;s1=k1*u+s0;s0=u;}
        }else for(f=0;f<n;++f){
            float xv=y[f],v,u,a;
            v=xv-k2*s1;u=v-k1*s0;
            a=k2*v+s1;
            s1=k1*u+s0;s0=u;
            y[f]=g0*xv+g1*a;
        }
        s->s[i][0]=s0;s->s[i][1]=s1;
    }
    {const float kl=frost_db_to_gain(p[FROST_BASSEQ_BANDS]);for(f=0;f<n;++f)y[f]=frost_rail(y[f]*kl,12.0f);}
}
FROST_HOT FROST_NOINLINE FROST_OVL(basseq) float frost_basseq_sample(FrostBassEq *s,float x,const float *p)
{float y;frost_basseq_block(s,&x,&y,1u,p,0);return y;}
#include "../../engine/overlay_far_off.h"
