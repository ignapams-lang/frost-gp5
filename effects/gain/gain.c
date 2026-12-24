#include "gain.h"
#include "../common/frost_dsp.h"
#include "../../engine/hot_code.h"

void frost_gainboost_reset(FrostGainBoost *s){s->bright=0.0f;}
FROST_HOT void frost_gainboost_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostGainBoost *s=(FrostGainBoost *)state;unsigned i;
    const float g0=frost_db_to_gain(p_start?p_start[0]:p[0]),g1=frost_db_to_gain(p[0]),
                step=n?(g1-g0)/(float)n:0.0f,
                bright=frost_gainboost_brightness(p[1]);
    float g=g0,bp=s->bright;
    for(i=0;i<n;++i){
        float v=x[i];g+=step;
        if(bright>0.001f)v=frost_gainboost_lift(&bp,v,0.6f*bright);
        y[i]=v*g;
    }
    s->bright=bp;
}
FROST_HOT float frost_gainboost_sample(FrostGainBoost *s,float x,const float *p)
{float y;frost_gainboost_block(s,&x,&y,1u,p,p);return y;}
