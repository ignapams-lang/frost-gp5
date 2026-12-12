/* ARM Cortex-M4 bench of ACOUST, FACE, VIBE, BIG PI, BBD and SPRING against TAPE, on settled 64-sample
 * blocks (tools/block_arm_bench.py runs it in the Unicorn emulator). A tree whose kernel has only a
 * sample entry runs it through the loop of engine/effect.c ovl_settled; one with a block entry through
 * fcm_settled's. Emulator counts, NOT pedal cycles. */
#define FROST_CONTROL_SCHEDULER 1
#define FROST_LARGE_CODE 1
#define FROST_OVERLAYS 1
#include "effects/common/frost_dsp.c"
#include "effects/tape/tape.c"
#include "effects/acoustic/acoustic.c"
#include "effects/vintage_fuzz/vintage_fuzz.c"
#include "effects/modulators/modulators.c"
#include "effects/extras/extras.c"
#include "effects/delays/delays.c"
#include "effects/reverbs/reverbs16.c"
static FrostDelay bench_ring;
static FrostReverb16 bench_rev;
static union {FrostTape tape;FrostAcoustic acoustic;FrostVintageFuzz fuzz;FrostUniVibe vibe;FrostMuff muff;FrostDM2 dm2;FrostReverbModel16 spring;} st;
float bench_x[64],bench_y[64],bench_p[12];
uint32_t bench_rng=1u;unsigned bench_t;
float *frost_side,frost_side_buf[64];unsigned frost_side_pos,frost_side_used,frost_stereo_output,frost_side_route_ok;
void *memset(void *d,int c,unsigned n){unsigned char *p=d;while(n--)*p++=(unsigned char)c;return d;}
void *memcpy(void *d,const void *s,unsigned n){unsigned char *p=d;const unsigned char *q=s;while(n--)*p++=*q++;return d;}
void bench_reset(unsigned k)
{
    bench_t=0;bench_rng=1u;memset(&st,0,sizeof st);
    if(k==0){st.tape.ring=&bench_ring;frost_tape_reset(&st.tape);}
    else if(k==1)frost_acoustic_reset(&st.acoustic);
    else if(k==2)frost_vintage_fuzz_reset(&st.fuzz);
    else if(k==3)frost_univibe_reset(&st.vibe);
    else if(k==4)frost_muff_reset(&st.muff);
    else if(k==5){st.dm2.ring=&bench_ring;frost_dm2_reset(&st.dm2);}
    else{st.spring.ws=&bench_rev;frost_16_spring_reset(&st.spring);}
}
void bench_fill(unsigned kind)   /* 0: silence, 2: chord plus a pick-like burst every 0.4 s */
{
    unsigned i;
    for(i=0;i<64u;++i,++bench_t){
        float v=0.0f;
        if(kind){
            float t=(float)bench_t*(1.0f/44100.0f),a=82.41f*t,b=123.47f*t,c=164.81f*t;
            v=0.12f*(frost_sin01(a-(float)(int)a)+0.8f*frost_sin01(b-(float)(int)b)+0.6f*frost_sin01(c-(float)(int)c));
            if(bench_t%17640u<200u){bench_rng=bench_rng*1664525u+1013904223u;v+=0.2f*((float)(int32_t)bench_rng*(1.0f/2147483648.0f));}
        }
        bench_x[i]=v;
    }
}
typedef float (*BenchSample)(void *,float,const float *);
typedef void (*BenchBlock)(void *,const float *,float *,unsigned,const float *,const float *);
static inline int bench_valid(float v){return v<=16.0f && v>=-16.0f;}
static __attribute__((noinline)) unsigned by_sample(BenchSample volatile k,float wet)
{unsigned n;for(n=0;n<64u;++n){float in=bench_x[n],y=k(&st,in,bench_p);bench_y[n]=in+wet*(y-in);if(!bench_valid(bench_y[n]))return n;}return n;}
static __attribute__((noinline)) unsigned by_block(BenchBlock volatile k,float wet)
{unsigned n;k(&st,bench_x,bench_y,64u,bench_p,0);for(n=0;n<64u;++n){float in=bench_x[n];bench_y[n]=in+wet*(bench_y[n]-in);if(!bench_valid(bench_y[n]))return n;}return n;}
static void spring_entry(void *s,const float *x,float *y,unsigned n,const float *p,const float *q){(void)q;frost_16_spring_block(s,x,y,n,p);}
#ifdef BENCH_BLOCKS
#define RUN(name) by_block((BenchBlock)frost_##name##_block,1.0f)
#else
#define RUN(name) by_sample((BenchSample)frost_##name##_sample,1.0f)
#endif
void bench_block(unsigned k)
{
    if(k==0)by_block(frost_tape_block,1.0f);
    else if(k==1)RUN(acoustic);
    else if(k==2)RUN(vintage_fuzz);
    else if(k==3)RUN(univibe);
    else if(k==4)RUN(muff);
    else if(k==5)by_block((BenchBlock)frost_dm2_block,1.0f);
    else by_block(spring_entry,1.0f);
}
void _start(void){for(;;);}
