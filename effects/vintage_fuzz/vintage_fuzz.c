#include "vintage_fuzz.h"
#include <string.h>
#include "../common/filters.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

void frost_vintage_fuzz_reset(FrostVintageFuzz *s){memset(s,0,sizeof(*s));}
/* One call a block (2026-12-12): bias and knob values once, states in locals, and the two substeps'
 * germanium curves share one divide. The per-sample entry is a one-sample block (bit-identical). */
FROST_HOT FROST_NOINLINE FROST_OVL(vintage_fuzz) void frost_vintage_fuzz_block(void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start)
{
    FrostVintageFuzz *s=(FrostVintageFuzz *)state;unsigned i;
    const float drive=1.0f+0.9f*p[0],bias=0.05f+0.003f*p[2],rest=frost_germanium_clip(bias),level=frost_level(p[1]),shift=3.0f*rest+bias;
    float previous=s->previous,lp=s->lp,hp=s->hp,aa=s->aa[0];
    (void)p_start;
    /* Two substeps through cascaded asymmetric germanium curves. Input-level
     * dependent saturation gives guitar-volume cleanup; no fake digital gate. */
    for(i=0;i<n;++i){
        const float xi=x[i],u=0.5f*(xi+previous)*drive+bias,v=xi*drive+bias,du=1.0f+frost_absf(u),dv=1.0f+frost_absf(v),r=1.0f/(du*dv);
        float y;
        y=frost_germanium_clip_aa(&aa,u*dv*r*3.0f-shift)+rest;   /* 32d: ADAA1, output curve */
        lp+=0.38f*(y-lp);
        y=frost_germanium_clip_aa(&aa,v*du*r*3.0f-shift)+rest;
        lp+=0.38f*(y-lp);
        previous=xi;out[i]=frost_hp(&hp,lp,frost_onepole(30.0f))*level;
    }
    s->previous=previous;s->lp=lp;s->hp=hp;s->aa[0]=aa;
}
FROST_NOINLINE FROST_OVL(vintage_fuzz) float frost_vintage_fuzz_sample(FrostVintageFuzz *s,float x,const float *p)
{float y;frost_vintage_fuzz_block(s,&x,&y,1u,p,0);return y;}

#include "../../engine/overlay_far_off.h"
