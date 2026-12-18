#include "autowah.h"
#include <string.h>
#include "../common/filters.h"
#include "../common/frost_bass.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

void frost_autowah_reset(FrostAutowah *s){memset(s,0,sizeof(*s));}
/* One call a block (2026-12-15): the DECAY coefficient (a divide) and MODE once a block instead of once
 * a sample, the state in locals, the 8-sample control rate on the counter kept in the state. The
 * per-sample entry is a one-sample block (bit-identical). */
/* INSTR BASS: the sweep starts at 80 Hz (plus MANUAL) and spans 1.6 kHz, the envelope attacks in 8 ms
 * so it does not follow a low note's cycles, and 25 % of the clean lows under 150 Hz stay under the
 * filter at full MIX. */
FROST_NOINLINE FROST_OVL(autowah) void frost_autowah_block(void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start)
{
    FrostAutowah *s=(FrostAutowah *)state;unsigned m,k=s->n;const int mode=(int)p[3];const unsigned bass=frost_bass_on(p[8]);
    const float decay=frost_time_ms(p[2]),sens=p[0],rate=p[6],mix=p[7],att=bass?frost_time_ms(8.0f):frost_time_ms(2.0f),gx=bass?frost_onepole(150.0f):0.0f;
    float env=s->env,phase=s->phase,g0=s->g[0],g1=s->g[1],damping=s->damping,sub=s->sub;
    (void)p_start;
    for(m=0;m<n;++m){
    const float xm=x[m];float a=frost_absf(xm),sweep,y;
    env+=(a-env)*(a>env?att:decay);
    phase=frost_phase_advance(phase,rate);
    sweep=frost_clampf(env*sens*0.15f,0.0f,1.0f);
    if(mode==1)sweep=1.0f-sweep;
    if(mode==4)sweep=0.5f+0.5f*frost_triangle01(phase);
    if(!(k++&7u)){
        float f;
        if(mode==3){ /* Public vowel formant targets, A E I O U; no tables in relocated code. */
            int v1=(int)p[4],v2=(int)p[5];
            float lo1=v1==0?800.0f:v1==1?500.0f:v1==2?300.0f:v1==3?500.0f:350.0f;
            float lo2=v2==0?800.0f:v2==1?500.0f:v2==2?300.0f:v2==3?500.0f:350.0f;
            float hi1=v1==0?1150.0f:v1==1?1900.0f:v1==2?2300.0f:v1==3?900.0f:700.0f;
            float hi2=v2==0?1150.0f:v2==1?1900.0f:v2==2?2300.0f:v2==3?900.0f:700.0f;
            g0=frost_svf_g(lo1+sweep*(lo2-lo1));g1=frost_svf_g(hi1+sweep*(hi2-hi1));damping=0.18f;
        }else {f=bass?80.0f+9.0f*p[1]+sweep*1600.0f:180.0f+18.0f*p[1]+sweep*2200.0f;g0=frost_svf_g(f);damping=mode==2?0.18f:0.4f;}
    }
    y=frost_svf(s->z,xm,g0,damping)*damping;
    if(mode==3)y=0.65f*y+0.35f*damping*frost_svf(s->z+2,xm,g1,damping);
    if(bass){sub+=gx*(xm-sub);out[m]=xm+(2.0f*y+0.25f*sub-xm)*mix*0.01f;}
    else out[m]=xm+(2.0f*y-xm)*mix*0.01f;
    }
    s->env=env;s->phase=phase;s->g[0]=g0;s->g[1]=g1;s->damping=damping;s->n=k;
    if(bass)s->sub=sub;
}
FROST_NOINLINE FROST_OVL(autowah) float frost_autowah_sample(FrostAutowah *s,float x,const float *p)
{float y;frost_autowah_block(s,&x,&y,1u,p,0);return y;}

#include "../../engine/overlay_far_off.h"
