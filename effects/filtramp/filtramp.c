#include "filtramp.h"
#include "../common/frost_dsp.h"
#include "../common/frost_bass.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

#define FL_OVERSAMPLE 2.0f                    /* the SVF runs twice per sample */
#define FL_XFADE 0.0035f                      /* hold edge crossfade, seconds */

static inline __attribute__((always_inline)) float fl_flush(float v){return (v<1e-20f && v>-1e-20f)?0.0f:v;}
/* Chamberlin coefficient for cutoff hz at the oversampled rate. */
static inline __attribute__((always_inline)) float fl_coef(float hz)
{return 2.0f*frost_sin01(hz*(0.5f/(FL_OVERSAMPLE*FROST_FS)));}

void frost_filtramp_reset(FrostFiltramp *s)
{s->low=0.0f;s->band=0.0f;s->ramp=0.0f;s->blend=0.0f;s->tick=0u;s->armed=0;s->sub=0.0f;}
/* One block: both end coefficients, the damping and the two per-sample steps are
 * computed once. The per-sample entry is a one-sample block: same arithmetic. */
/* INSTR BASS: the sweep starts an octave and more lower (WAH from 100 Hz, SWEEP 90 Hz .. 2.1 kHz) and
 * WAH keeps 25 % of the clean lows under 150 Hz (LOWPASS passes them already; under HIGHPASS, whose
 * lows come out inverted, they would cancel near 40 Hz, so it only sweeps lower). */
FROST_HOT FROST_NOINLINE FROST_OVL(filtramp) void frost_filtramp_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostFiltramp *s=(FrostFiltramp *)state;unsigned i;
    if(p[4]<=0.5f)s->armed=1;
    const int hold=p[4]>0.5f && s->armed;
    int mode=(int)(p[3]+0.5f);if(mode<0)mode=0;else if(mode>2)mode=2;
    const unsigned bass=frost_bass_on(p[6]);
    const float res=frost_clampf(p[1],0.0f,100.0f)*0.01f,
        q=1.5f-1.26f*res,                                   /* damping 1.5 .. 0.24 */
        f0=fl_coef(mode==1?3800.0f:bass?100.0f:420.0f),     /* start: LOWPASS sweeps down from 3.8 kHz */
        f1=fl_coef((bass?90.0f:180.0f)*frost_exp2(frost_clampf(p[0],0.0f,100.0f)*0.045443f)),   /* 180 Hz .. 4.2 kHz */
        lows=bass && mode==0?0.25f:0.0f,gx=bass?frost_onepole(150.0f):0.0f,
        rstep=1.0f/(frost_clampf(p[2],25.0f,1200.0f)*0.001f*FROST_FS),
        xstep=1.0f/(FL_XFADE*FROST_FS);
    float low=s->low,band=s->band,ramp=s->ramp,blend=s->blend,sub=s->sub;
    unsigned tick=s->tick;
    (void)p_start;
    for(i=0;i<n;++i){
        const float xi=x[i];
        float f=f0+(f1-f0)*ramp,hi,out;
        low+=f*band;hi=xi-low-q*band;band+=f*hi;            /* substep 1 */
        low+=f*band;hi=xi-low-q*band;band+=f*hi;            /* substep 2 (2x oversampled) */
        if(!(++tick&63u)){low=fl_flush(low);band=fl_flush(band);}   /* by the state's count, never by the block */
        out=mode==0?1.35f*band:(mode==1?low:hi);
        if(bass){sub+=gx*(xi-sub);out+=lows*sub;}
        {float want=hold?1.0f:0.0f;
         if(ramp<want){ramp+=rstep;if(ramp>want)ramp=want;}
         else if(ramp>want){ramp-=rstep;if(ramp<want)ramp=want;}
         if(blend<want){blend+=xstep;if(blend>want)blend=want;}
         else if(blend>want){blend-=xstep;if(blend<want)blend=want;}}
        y[i]=blend>0.0f?xi+blend*(out-xi):xi;
    }
    s->low=low;s->band=band;s->ramp=ramp;s->blend=blend;s->tick=tick;
    if(bass)s->sub=fl_flush(sub);
}
FROST_HOT FROST_NOINLINE FROST_OVL(filtramp) float frost_filtramp_sample(FrostFiltramp *s,float x,const float *p)
{float y;frost_filtramp_block(s,&x,&y,1u,p,0);return y;}
#include "../../engine/overlay_far_off.h"
