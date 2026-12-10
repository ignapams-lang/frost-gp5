#include "reverse.h"
#include <string.h>
#include "../common/filters.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

void frost_reverse_reset(FrostReverse *s)
{FrostDelay *r=s->ring;memset(s,0,sizeof(*s));s->ring=r;if(r){r->position=r->valid=0;frost_dr_reset(&r->rate);}}

/* Lengths in half-rate samples (22,050 Hz), primes. */
#define RV_P1 67u                  /* diffusers before the line: 3, 7, 11 ms */
#define RV_P2 149u
#define RV_P3 241u
#define RV_Q1 71u                  /* after the taps: 3, 7 ms */
#define RV_Q2 149u
#define RV_GP 0.5f
#define RV_GQ 0.5f
/* One ring, one pointer (as SHIMMER): a word written at step t sits at (base-t); d steps
 * later it is read at (base+d-t). Each line reserves its longest read plus two words. */
#define RB_P1 0u
#define RB_P2 (RB_P1+RV_P1+2u)
#define RB_P3 (RB_P2+RV_P2+2u)
#define RB_Q1 (RB_P3+RV_P3+2u)
#define RB_Q2 (RB_Q1+RV_Q1+2u)
#define RB_L (RB_Q2+RV_Q2+2u)
#define RV_M (FROST_REVERSE_WORDS-1u)
#define RV_DMAX (FROST_REVERSE_WORDS-RB_L-2u)    /* longest TIME: 700 ms */
#define RV_DMIN 2205u                           /* 100 ms */
#define RV_GLIDE 16.0f                          /* TIME moves at most this many samples a block */
#define RV_CLEAR 1024u
#define RV_CLEAR_STEP 8u                        /* 32-bit words a sample: 8 x 1,024 x 2 = the ring */
#define RV_GAIN 1.41f                           /* +3 dB: the half-rate path and TONE take some top off */
typedef char RvClearCovers[(RV_CLEAR*RV_CLEAR_STEP*2u>=FROST_REVERSE_WORDS)?1:-1];
typedef char RvLineFits[(RV_DMAX>=15435u)?1:-1];   /* 700 ms */
/* Tap positions in 1/1024ths of TIME: unevenly spaced (no flutter at one rate), the last at
 * TIME itself, where the wash stops. */
static const uint16_t rv_frac[FROST_REVERSE_TAPS] FROST_XDATA={82,164,251,338,420,512,599,681,768,850,937,1024};

static inline __attribute__((always_inline)) float rv_rd(const int16_t *b,unsigned at)
{return frost_unpcm16(b[at&RV_M]);}
/* Store: truncated toward zero and saturated (+/- 4.0 full scale, as SHIMMER). */
static inline __attribute__((always_inline)) void rv_wr(int16_t *b,unsigned at,float v)
{int32_t q=(int32_t)(v*8192.0f);
#if defined(GP5_FIRMWARE) && defined(__ARM_ARCH)
 __asm__("ssat %0, #16, %1":"=r"(q):"r"(q));
#else
 if(q>32767)q=32767;if(q< -32768)q=-32768;
#endif
 b[at&RV_M]=(int16_t)q;}
static inline __attribute__((always_inline)) float rv_ap(int16_t *b,unsigned base,unsigned t,unsigned len,float x,float g)
{float d=rv_rd(b,base+len-t),w=x+g*d;rv_wr(b,base-t,w);return d-g*w;}
/* 1/sqrt(x), x > 0: the bit trick and three Newton steps (once a block). */
static inline float rv_rsqrt(float x)
{union{float f;uint32_t u;}v;float y;v.f=x;v.u=0x5f3759dfu-(v.u>>1);y=v.f;
 y*=1.5f-0.5f*x*y*y;y*=1.5f-0.5f*x*y*y;y*=1.5f-0.5f*x*y*y;return y;}

FROST_HOT FROST_NOINLINE FROST_OVL(reverse) void frost_reverse_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostReverse *s=(FrostReverse *)state;FrostDelay *m=s->ring;unsigned i,k;
    const float mix=p[2]*0.01f,shape=p[1]*0.01f;
    const float tone=FROST_DR_POLE(frost_onepole(1000.0f+80.0f*p[3]));
    float want=p[0]*22.05f,g[FROST_REVERSE_TAPS],e=0.0f,norm;unsigned tp[FROST_REVERSE_TAPS],ti;
    (void)p_start;
    if(want<(float)RV_DMIN)want=(float)RV_DMIN;
    if(want>(float)RV_DMAX)want=(float)RV_DMAX;
    if(s->time<=0.0f)s->time=want;
    else{float d=want-s->time;if(d>RV_GLIDE)d=RV_GLIDE;else if(d< -RV_GLIDE)d=-RV_GLIDE;s->time+=d;}
    ti=(unsigned)s->time;
    /* SHAPE: from equal gains (a gated reverb) to a cubic rise (the reverse swell) */
    for(k=0;k<FROST_REVERSE_TAPS;++k){
        float f=(float)rv_frac[k]*(1.0f/1024.0f);
        g[k]=1.0f-shape+shape*f*f*f;e+=g[k]*g[k];
        tp[k]=RB_L+((ti*rv_frac[k])>>10);
    }
    norm=RV_GAIN*rv_rsqrt(e);
    for(k=0;k<FROST_REVERSE_TAPS;++k)g[k]*=norm;
    /* After a reset the ring holds another effect's words: clear it in pieces over the first
     * 1,024 samples (16 blocks, 23 ms), dry meanwhile. */
    if(s->clear<RV_CLEAR){
        uint32_t *w=(uint32_t *)(void *)m->line.pcm;unsigned c=s->clear+n,b,end;
        if(c>RV_CLEAR)c=RV_CLEAR;
        b=s->clear*RV_CLEAR_STEP;end=c*RV_CLEAR_STEP;
        for(i=b;i<end;++i)w[i]=0u;
        s->clear=c;
        for(i=0;i<n;++i)y[i]=x[i]-mix*x[i];
        return;
    }
    {int16_t *b=m->line.pcm;unsigned t=s->n;float lp=s->lp;FrostDelayRate rt=m->rate;
    for(i=0;i<n;++i){
        float u=0.0f,wet=0.0f,xi=x[i];unsigned odd=frost_dr_in(&rt,xi,&u);
        if(odd){
            float v=rv_ap(b,RB_P1,t,RV_P1,u,RV_GP),w;
            v=rv_ap(b,RB_P2,t,RV_P2,v,RV_GP);
            v=rv_ap(b,RB_P3,t,RV_P3,v,RV_GP);
            rv_wr(b,RB_L-t,v);
            w=g[0]*rv_rd(b,tp[0]-t);
            for(k=1;k<FROST_REVERSE_TAPS;++k)w+=g[k]*rv_rd(b,tp[k]-t);
            w=rv_ap(b,RB_Q1,t,RV_Q1,w,RV_GQ);
            w=rv_ap(b,RB_Q2,t,RV_Q2,w,RV_GQ);
            lp+=tone*(w-lp);wet=lp;
            ++t;
        }
        wet=frost_dr_out(rt.a,wet,odd);
        y[i]=xi+mix*(wet-xi);
    }
    m->rate=rt;s->n=t;s->lp=lp;}
}
FROST_NOINLINE FROST_OVL(reverse) float frost_reverse_sample(FrostReverse *s,float x,const float *p)
{float y;frost_reverse_block(s,&x,&y,1u,p,0);return y;}

#include "../../engine/overlay_far_off.h"
