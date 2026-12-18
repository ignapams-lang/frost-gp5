#include "opto.h"
#include "../common/frost_dsp.h"
#include "../common/frost_bass.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

static inline __attribute__((always_inline)) float op_flush(float v){return (v<1e-20f && v>-1e-20f)?0.0f:v;}
#define OP_STEP 8u                    /* samples between gain updates (one division each) */
#define OP_DRIVE 1.5f                 /* WARMTH: the output stage flattens at 1/OP_DRIVE */
#define OP_BIAS 0.15f                 /* and is slightly uneven: second harmonic */

void frost_opto_reset(FrostOpto *s){s->fast=s->slow=0.0f;s->g=s->gt=1.0f;s->cnt=0;s->dcx=s->dcy=s->sc=0.0f;}

/* INSTR BASS: the cell hears the compressed signal above 100 Hz only and both parts attack in 20 ms,
 * so a low note's cycles do not ripple the gain. */
FROST_HOT FROST_NOINLINE FROST_OVL(opto) void frost_opto_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostOpto *s=(FrostOpto *)state;unsigned i;const unsigned bass=frost_bass_on(p[4]);
    const float sens=0.5f*0.6f*(frost_exp2(p[0]*0.08f)-1.0f),   /* 0.5: the mean of the two parts */
        makeup=frost_db_to_gain(p[1]),mix=p[2]*0.01f,warm=p[3]*0.01f,
        a_att=bass?1.0f/(0.020f*FROST_FS):1.0f/(0.010f*FROST_FS),gx=bass?frost_onepole(100.0f):0.0f,a_fast=1.0f/(0.060f*FROST_FS),a_slow=1.0f/(1.2f*FROST_FS),
        c0=frost_hard_clip(OP_BIAS),cs=1.0f/(OP_DRIVE*(1.0f-OP_BIAS*OP_BIAS));   /* unity for small signals */
    float fast=s->fast,slow=s->slow,g=s->g,gt=s->gt,dg=(gt-g)*(1.0f/OP_STEP),dcx=s->dcx,dcy=s->dcy,sc=s->sc;
    unsigned cnt=s->cnt;
    (void)p_start;
    for(i=0;i<n;++i){
        float xi=x[i],v,ax,w;
        if(!cnt){
            float over=sens*(fast+slow);
            cnt=OP_STEP;g=gt;gt=1.0f/(1.0f+over*(1.0f+0.3f*over));dg=(gt-g)*(1.0f/OP_STEP);
        }
        v=xi*(gt-dg*(float)(int)cnt);--cnt;
        ax=__builtin_fabsf(bass?frost_bass_split(&sc,v,gx):v);
        fast+=(ax>fast?a_att:a_fast)*(ax-fast);
        slow+=(ax>slow?a_att:a_slow)*(ax-slow);
        w=v*makeup;
        if(warm>0.0f){
            float d=cs*(frost_hard_clip(w*(OP_DRIVE*0.66666667f)+OP_BIAS)-c0)-w;
            dcy=d-dcx+0.998f*dcy;dcx=d;w+=warm*dcy;
        }
        y[i]=xi+mix*(w-xi);
    }
    if(!(warm>0.0f))dcx=dcy=0.0f;
    s->fast=op_flush(fast);s->slow=op_flush(slow);s->g=g;s->gt=gt;s->cnt=cnt;s->dcx=op_flush(dcx);s->dcy=op_flush(dcy);
    if(bass)s->sc=op_flush(sc);
}
FROST_HOT FROST_NOINLINE FROST_OVL(opto) float frost_opto_sample(FrostOpto *s,float x,const float *p)
{float y;frost_opto_block(s,&x,&y,1u,p,0);return y;}
#include "../../engine/overlay_far_off.h"
