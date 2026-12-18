#include "wah.h"
#include "../common/frost_dsp.h"
#include "../common/frost_bass.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"
/* Zeroed at start-up (no expression yet). In LARGE on the pedal, like the overlay tables. */
#if defined(GP5_LARGE) && defined(__arm__) && defined(GP5_FIRMWARE)
uint32_t frost_expression_q GP5_LARGE;
#else
uint32_t frost_expression_q;
#endif
/* State: 0/1 filter integrators, 2 position (0..1, smoothed), 3 position valid (0/1),
 * 4 ramp position, 5 ramp step per sample, 6 samples since the target last changed,
 * 7 last target, 8 INSTR BASS: the clean lows under 150 Hz. */
#define WAH_HEEL_HZ 350.0f
#define WAH_OCTAVES 2.65f          /* 350 Hz * 2^2.65 = 2.2 kHz */
#define WAH_SMOOTH 0.0045f         /* per sample: ~5 ms, rounds the ramp's corners */
#define WAH_RAMP_MIN 220.0f        /* samples: 5 ms */
#define WAH_RAMP_MAX 1764.0f       /* samples: 40 ms */
#define WAH_PEAK 2.0f              /* +6 dB at the resonance */
/* INSTR BASS: heel 90 Hz, 4.2 octaves to about 1.65 kHz (the bass wahs' range), and 25 % of the lows
 * under 150 Hz mixed back clean under the band-pass, so the note's fundamental stays at every position. */
#define WAH_BASS_HEEL_HZ 90.0f
#define WAH_BASS_OCTAVES 4.2f
#define WAH_BASS_LOWS 0.25f
void frost_wah_reset(FrostWah *s){unsigned i;for(i=0;i<FROST_WAH_STATE;++i)s->z[i]=0.0f;}
/* Position -> TPT state-variable filter coefficients: g = tan(pi fc / fs) (series: fc <= 2.2 kHz). */
static inline __attribute__((always_inline)) float wah_g(float pos,float heel,float octaves)
{
    float w=FROST_PI*heel*(1.0f/FROST_FS)*frost_exp2(octaves*pos),w2=w*w;
    return w*(1.0f+w2*(0.33333333f+w2*0.13333333f));
}
static inline __attribute__((always_inline)) float wah_target(const float *p)
{
    uint32_t q=frost_expression_q;
    if(p[3]>=0.5f && q)return (float)(q-1u)*(1.0f/127.0f);
    return p[0]*0.01f;
}
/* One block: the position follows its target in two stages. A 7-bit pedal arrives
 * as steps at irregular times (whenever the controller link is free), so each new
 * target starts a straight ramp from where the ramp is now, lasting as long as that
 * value took to arrive (5..40 ms): a moving foot becomes a continuous sweep instead
 * of a staircase. A ~5 ms one-pole then rounds the ramp's corners. The filter
 * coefficients are computed at the block's start and end and interpolated linearly
 * in between. */
FROST_HOT FROST_NOINLINE FROST_OVL(wah) void frost_wah_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostWah *s=(FrostWah *)state;float *z=s->z,t=wah_target(p),p0,p1,r,k,g0,g1,dg,lv,c1=z[0],c2=z[1];unsigned i;
    (void)p_start;
    if(!n)return;
    if(z[3]==0.0f){z[2]=z[4]=z[7]=t;z[5]=z[6]=0.0f;z[3]=1.0f;}
    if(t!=z[7]){z[5]=(t-z[4])/frost_clampf(z[6],WAH_RAMP_MIN,WAH_RAMP_MAX);z[6]=0.0f;z[7]=t;}
    z[6]+=(float)n;if(z[6]>WAH_RAMP_MAX)z[6]=WAH_RAMP_MAX;
    r=z[4]+z[5]*(float)n;
    if((z[5]>0.0f && r>=t) || (z[5]<0.0f && r<=t)){r=t;z[5]=0.0f;}
    z[4]=r;
    p0=z[2];
    {float d=1.0f;for(i=0;i<n;++i)d*=1.0f-WAH_SMOOTH;p1=r+(p0-r)*d;}
    z[2]=p1;
    k=1.0f/(2.5f+7.5f*p[1]*0.01f);   /* Q 2.5 .. 10 (50: 6.25) */
    if(frost_bass_on(p[4])){
        const float gx=frost_onepole(150.0f),lows=WAH_BASS_LOWS*frost_level(p[2]);float sub=z[8];
        g0=wah_g(p0,WAH_BASS_HEEL_HZ,WAH_BASS_OCTAVES);g1=wah_g(p1,WAH_BASS_HEEL_HZ,WAH_BASS_OCTAVES);dg=(g1-g0)/(float)n;lv=WAH_PEAK*k*frost_level(p[2]);
        for(i=0;i<n;++i){
            float g=g0+dg*(float)(i+1u),a1=1.0f/(1.0f+g*(g+k)),a2=g*a1,a3=g*a2,v3=x[i]-c2,v1=a1*c1+a2*v3,v2=c2+a2*c1+a3*v3;
            c1=2.0f*v1-c1;c2=2.0f*v2-c2;sub+=gx*(x[i]-sub);
            y[i]=frost_rail(lv*v1+lows*sub,8.0f);
        }
        z[8]=sub;
    }else{
    g0=wah_g(p0,WAH_HEEL_HZ,WAH_OCTAVES);g1=wah_g(p1,WAH_HEEL_HZ,WAH_OCTAVES);dg=(g1-g0)/(float)n;lv=WAH_PEAK*k*frost_level(p[2]);
    for(i=0;i<n;++i){
        float g=g0+dg*(float)(i+1u),a1=1.0f/(1.0f+g*(g+k)),a2=g*a1,a3=g*a2,v3=x[i]-c2,v1=a1*c1+a2*v3,v2=c2+a2*c1+a3*v3;
        c1=2.0f*v1-c1;c2=2.0f*v2-c2;
        y[i]=frost_rail(lv*v1,8.0f);
    }
    }
    if(!(c1>-16.0f && c1<16.0f && c2>-16.0f && c2<16.0f)){c1=c2=0.0f;}   /* never keep a runaway state */
    z[0]=c1;z[1]=c2;
}
FROST_HOT FROST_NOINLINE FROST_OVL(wah) float frost_wah_sample(FrostWah *s,float x,const float *p)
{float y;frost_wah_block(s,&x,&y,1u,p,0);return y;}
#include "../../engine/overlay_far_off.h"
