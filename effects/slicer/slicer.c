#include "slicer.h"
#include "../common/frost_dsp.h"
#include "../../engine/hot_code.h"
#include "../../engine/stereo.h"
#include "../../engine/overlay_far_on.h"

/* Bit 0 is the first sixteenth. */
#define SL_PATTERNS 12u
#define SL_16THS 3u
static const uint16_t sl_pattern[SL_PATTERNS] FROST_XRODATA={   /* read once a block */
    0x00FF,   /* HALF      ########........ */
    0x3333,   /* QUARTER   ##..##..##..##.. */
    0x5555,   /* EIGHTH    #.#.#.#.#.#.#.#. */
    0x5555,   /* 16THS     the same, twice in the bar */
    0xDDDD,   /* GALLOP    #.###.###.###.## */
    0x7777,   /* REV GAL   ###.###.###.###. */
    0xCCCC,   /* OFFBEAT   ..##..##..##..## */
    0x4949,   /* TRESILLO  #..#..#.#..#..#. */
    0x1449,   /* CLAVE     #..#..#...#.#... */
    0x6D6D,   /* SYNCO     #.##.##.#.##.##. */
    0xB5AD,   /* TRANCE    #.##.#.##.#.##.# */
    0x55FF    /* STUTTER   #########.#.#.#. */
};
void frost_slicer_reset(FrostSlicer *s){s->phase=0;s->open=0;s->env=1.0f;s->pan=s->side=-1.0f;}

FROST_HOT FROST_NOINLINE FROST_OVL(slicer) void frost_slicer_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostSlicer *s=(FrostSlicer *)state;unsigned i;
    const unsigned st=frost_side_on(),k=p[0]>=(float)(SL_PATTERNS-1u)?SL_PATTERNS-1u:(unsigned)(p[0]+0.5f);
    const uint32_t pat=sl_pattern[k],
        inc=(uint32_t)(p[1]*(0.25f*4294967296.0f/FROST_FS)*(k==SL_16THS?2.0f:1.0f));   /* a bar is four beats */
    const float closed=1.0f-p[2]*0.01f,
        tau=0.001f*frost_exp2(p[3]*0.04f),                  /* 1..16 ms: 10..90 % in 2.2 time constants */
        a=1.0f/(1.0f+tau*FROST_FS),
        width=p[4]*0.01f;
    uint32_t phase=s->phase;unsigned open=s->open;float env=s->env,pan=s->pan,side=s->side;
    float *sd=frost_side;unsigned sq=frost_side_pos;
    (void)p_start;
    for(i=0;i<n;++i){
        unsigned on=(pat>>(phase>>28))&1u;float v;
        if(on && !open)side=-side;                          /* every pulse on the other side, the first one left */
        open=on;phase+=inc;
        env+=a*((on?1.0f:closed)-env);
        v=x[i]*env;y[i]=v;
        if(st){pan+=a*(side-pan);sd[sq&(FROST_SIDE_BLOCK-1u)]=width*pan*v;++sq;}
    }
    if(st){frost_side_pos=sq;frost_side_used=1;}else pan=side;
    s->phase=phase;s->open=open;s->env=env;s->pan=pan;s->side=side;
}
FROST_HOT FROST_NOINLINE FROST_OVL(slicer) float frost_slicer_sample(FrostSlicer *s,float x,const float *p)
{float y;frost_slicer_block(s,&x,&y,1u,p,0);return y;}
#include "../../engine/overlay_far_off.h"
