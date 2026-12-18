#include "foxx.h"
#include <string.h>
#include "../common/filters.h"
#include "../common/frost_bass.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

void frost_foxx_reset(FrostFoxx *s){memset(s,0,sizeof(*s));}
/* INSTR BASS: the stages phase the highs above a 120 Hz split; the lows pass clean. */
/* One call a block (2026-12-15): knob values once, the allpass states in locals, the 8-sample control
 * rate on the counter kept in the state. The per-sample entry is a one-sample block (bit-identical). */
FROST_NOINLINE FROST_OVL(foxx) void frost_foxx_block(void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start)
{
    FrostFoxx *s=(FrostFoxx *)state;unsigned m,i,k=s->n;
    const float wet=p[6]*0.01f,regen=0.006f*p[2],rate=p[0],manual=p[4]*0.01f,depth=0.005f*p[1];
    const unsigned stages=p[3]>0.5f?10u:6u,hold=p[5]>0.5f,bass=frost_bass_on(p[7]);
    const float gx=bass?frost_onepole(120.0f):0.0f;
    float ap[10],phase=s->phase,feedback=s->feedback,coef=s->coef,blp=s->blp;
    (void)p_start;
    for(i=0;i<10u;++i)ap[i]=s->ap[i];
    for(m=0;m<n;++m){
        const float xm=x[m];float y,in=xm;
        phase=frost_phase_advance(phase,rate);
        if(!(k++&7u)){
            float sweep=hold?manual:0.5f+depth*frost_triangle01(phase);
            coef=frost_allpass_coef(140.0f+2700.0f*sweep*sweep);
        }
        if(bass)in=frost_bass_split(&blp,xm,gx);
        y=in+regen*feedback;
        for(i=0;i<6u;++i)y=frost_allpass1(ap+i,y,coef);
        if(stages==10u)for(;i<10u;++i)y=frost_allpass1(ap+i,y,coef);
        feedback=frost_rail(y,4.0f);
        out[m]=bass?blp+in+(0.5f*(in+y)-in)*wet:xm+(0.5f*(xm+y)-xm)*wet;
    }
    for(i=0;i<10u;++i)s->ap[i]=ap[i];
    s->phase=phase;s->feedback=feedback;s->coef=coef;s->n=k;
    if(bass)s->blp=blp;
}
FROST_NOINLINE FROST_OVL(foxx) float frost_foxx_sample(FrostFoxx *s,float x,const float *p)
{float y;frost_foxx_block(s,&x,&y,1u,p,0);return y;}

#include "../../engine/overlay_far_off.h"
