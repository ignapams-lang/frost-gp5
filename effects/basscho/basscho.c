#include "basscho.h"
#include "../common/frost_dsp.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

#define BC_CENTRE (6.5f*44.1f)    /* samples */
#define BC_SWING (4.0f*44.1f)     /* samples at DEPTH 100 */

void frost_basscho_reset(FrostBassCho *s)
{
    s->phase=s->distance=0.0f;s->hp[0]=s->hp[1]=s->lp[0]=s->lp[1]=0.0f;
    s->a_lo=s->a_hi=0.0f;s->kc.tag=0u;
    if(s->ring){s->ring->position=s->ring->valid=0;s->ring->phase=s->ring->distance=0.0f;}
}
static inline __attribute__((always_inline)) float bc_tap(const float *line,unsigned pos,unsigned valid,unsigned d)
{
    unsigned i;if(d>valid || d>=FROST_MOD_SAMPLES)return 0.0f;
    i=pos>=d?pos-d:pos+FROST_MOD_SAMPLES-d;return line[i];
}
static inline __attribute__((always_inline)) float bc_flush(float v){return (v<1e-20f && v>-1e-20f)?0.0f:v;}
/* One call a block: the LFO, the read distance (moving at most half a sample a sample, as
 * the other BBD models) and the four filter states run in locals. The per-sample entry is a
 * one-sample block (bit-identical). */
FROST_HOT FROST_NOINLINE FROST_OVL(basscho) void frost_basscho_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostBassCho *s=(FrostBassCho *)state;FrostModulation *m=s->ring;unsigned i,pos,valid;
    float *line,phase,distance,h0,h1,l0,l1,alo,ahi;
    const float rate=p[0],swing=BC_SWING*frost_clampf(p[1]*0.01f,0.0f,1.0f),level=frost_clampf(p[2]*0.01f,0.0f,1.0f);
    (void)p_start;
    if(!m){for(i=0;i<n;++i)y[i]=x[i];return;}
    if(frost_knobs_changed(&s->kc,p+3,2u)){
        s->a_lo=frost_onepole(frost_clampf(p[3],20.0f,800.0f));
        s->a_hi=frost_onepole(frost_clampf(p[4],1000.0f,10000.0f));
    }
    alo=s->a_lo;ahi=s->a_hi;line=m->line.samples;pos=m->position;valid=m->valid;
    phase=s->phase;distance=s->distance;h0=s->hp[0];h1=s->hp[1];l0=s->lp[0];l1=s->lp[1];
    for(i=0;i<n;++i){
        const float xi=x[i];float hp,desired,f,a,wet;unsigned d;
        /* the line: two one-pole high-passes at LOW FILT */
        h0+=alo*(xi-h0);hp=xi-h0;
        h1+=alo*(hp-h1);hp-=h1;
        /* read before write, as the CE-2 model */
        desired=BC_CENTRE+swing*frost_triangle01(phase);
        if(distance==0.0f)distance=desired;
        else if(desired>distance+0.5f)distance+=0.5f;
        else if(desired<distance-0.5f)distance-=0.5f;
        else distance=desired;
        d=(unsigned)distance;f=distance-(float)d;a=bc_tap(line,pos,valid,d);
        wet=a+f*(bc_tap(line,pos,valid,d+1u)-a);
        l0+=ahi*(wet-l0);l1+=ahi*(l0-l1);
        line[pos]=frost_rail(hp,4.0f);
        if(++pos==FROST_MOD_SAMPLES)pos=0;
        if(valid<FROST_MOD_SAMPLES)++valid;
        phase=frost_phase_advance(phase,rate);
        y[i]=xi+level*l1;
    }
    m->position=pos;m->valid=valid;s->phase=phase;s->distance=distance;
    s->hp[0]=bc_flush(h0);s->hp[1]=bc_flush(h1);s->lp[0]=bc_flush(l0);s->lp[1]=bc_flush(l1);
}
FROST_HOT FROST_NOINLINE FROST_OVL(basscho) float frost_basscho_sample(FrostBassCho *s,float x,const float *p)
{float y;frost_basscho_block(s,&x,&y,1u,p,0);return y;}
#include "../../engine/overlay_far_off.h"
