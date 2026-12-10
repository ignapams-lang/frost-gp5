/* VERBITY2: port of Airwindows Verbity2 (Chris Johnson) to the GP-5.
 * Original code: Copyright (c) 2023 Airwindows, MIT license (see verbity2.h
 * and THIRD_PARTY_NOTICES.md). Adapted to float32, a 22,050 Hz core on the
 * shared int16 delay ring, and Frost's parameter/TAIL/stereo plumbing.
 * No sine, no divide in the core loop, no out-of-line calls per sample. */
#include "verbity2.h"
#include <string.h>
#include "../common/frost_dsp.h"
#include "../../engine/hot_code.h"
#include "../../engine/stereo.h"
#include "../../engine/overlay_far_on.h"

/* Line maxima (SIZE=100) at 22,050 Hz, in original order by group:
 * A F K P U / B G L Q V / C H M R W / D I N S X / E J O T Y (as written per
 * group below: group g lines are indices g, g+5, g+10, g+15, g+20 of the
 * original arrays). The original 44.1 kHz primes halved and scaled by 0.61
 * to primes (sum 20,495 words). */
static const unsigned short vb_len[25]={
    1523,1511,1499,1459,1447,
    1321,1259,1193,1069,1013,
    1013, 853, 839, 727, 719,
     653, 547, 523, 359, 239,
     211, 197, 131, 107,  83};
/* Partition bases: cumulative (length + 1) in vb_len order; the guard word
 * per line keeps a SIZE=100 read (delay = length) inside its partition. */
static const unsigned short vb_base[25]={0,1524,2846,3860,4514,4726,6238,7498,8352,8900,9098,10598,11792,12632,13156,13288,14748,15818,16546,16906,17014,18462,19476,20196,20436};
typedef char VbPartFits[((unsigned)20436u+84u<=FROST_VERBITY2_WORDS)?1:-1];

#define VB_CLEAR 1024u
#define VB_CLEAR_STEP 11u   /* 32-bit words a sample: 11 x 1,024 covers 20,496 / 2 */
typedef char VbClearCovers[(VB_CLEAR*VB_CLEAR_STEP*2u>=FROST_VERBITY2_WORDS)?1:-1];
#define VB_SAFE 8u          /* minimum effective length (half-rate samples) */

void frost_verbity2_reset(FrostVerbity2 *s)
{FrostDelay *r=s->ring;memset(s,0,sizeof(*s));s->ring=r;if(r){r->position=r->valid=0;frost_dr_reset(&r->rate);}}

/* Store: truncated toward zero and saturated (as SHIMMER/FREEZE: +/- 4.0). */
static inline __attribute__((always_inline)) void vb_wr(int16_t *b,unsigned at,float v)
{int32_t q=(int32_t)(v*8192.0f);
#if defined(GP5_FIRMWARE) && defined(__ARM_ARCH)
 __asm__("ssat %0, #16, %1":"=r"(q):"r"(q));
#else
 if(q>32767)q=32767;if(q< -32768)q=-32768;
#endif
 b[at]=(int16_t)q;}

/* One original-style delay-line step: write at the position, advance, and
 * read back at the new position, so the effective delay is exactly len
 * half-rate steps (the read returns what was written len steps ago). */
static inline __attribute__((always_inline)) float vb_line(int16_t *b,unsigned base,unsigned short *pos,unsigned len,float in)
{unsigned p=*pos;vb_wr(b,base+p,in);p=p+1u>=len?0u:p+1u;*pos=(unsigned short)p;return frost_unpcm16(b[base+p]);}

/* 5x5 Householder (unscaled, as the original): y_i = 3*x_i - 2*(sum - x_i). */
static inline __attribute__((always_inline)) void vb_h5(const float *x,float *y)
{float s=x[0]+x[1]+x[2]+x[3]+x[4];
 y[0]=3.0f*x[0]-2.0f*(s-x[0]);
 y[1]=3.0f*x[1]-2.0f*(s-x[1]);
 y[2]=3.0f*x[2]-2.0f*(s-x[2]);
 y[3]=3.0f*x[3]-2.0f*(s-x[3]);
 y[4]=3.0f*x[4]-2.0f*(s-x[4]);}

FROST_HOT FROST_NOINLINE FROST_OVL(verbity2) void frost_verbity2_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostVerbity2 *s=(FrostVerbity2 *)state;FrostDelay *m=s->ring;int16_t *b=m->line.pcm;unsigned i;
    const unsigned st=frost_side_on();   /* stereo output: also write the side (engine/stereo.h) */
    const float size01=p[0]*0.01f,dec01=p[1]*0.01f,tone01=p[2]*0.01f,mix=p[3]*0.01f;
    const float size=0.1f+0.9f*size01*size01;              /* original: pow(p,2)*0.9+0.1 */
    const float regen=(1.0f-(1.0f-dec01)*(1.0f-dec01)*(1.0f-dec01))*0.00032f;
    const float mulch=1.0f-tone01;                          /* Frost TONE: 0 dark .. 100 bright */
    const float a_lp0=1.0f-mulch*0.75f;                     /* original lowpass at its 2x undersample */
    const float a_hp0=0.007f+mulch*0.022f;                  /* original highpass */
    const float interp=0.07f+mulch*0.4f;                    /* feedback softening (was random fpd) */
    /* The original undersamples by 2, so its coefficients are at our core
     * rate: use them directly, no extra two-step mapping. */
    const float a_hp=a_hp0,out_lp=a_lp0;
    (void)p_start;
    if(s->clear<VB_CLEAR){
        uint32_t *w=(uint32_t *)(void *)b;unsigned c=s->clear+n,from,to;
        if(c>VB_CLEAR)c=VB_CLEAR;
        from=s->clear*VB_CLEAR_STEP;to=c*VB_CLEAR_STEP;if(to>FROST_VERBITY2_WORDS/2u)to=FROST_VERBITY2_WORDS/2u;
        for(i=from;i<to;++i)w[i]=0u;
        s->clear=c;
        for(i=0;i<n;++i){y[i]=x[i]-mix*x[i];if(st)frost_side_write(0.0f);}
        return;
    }
    {float hp=s->hp,lp=s->lp,sl=s->sl,fb[5],pv[5];unsigned short pos[25];unsigned len[25];unsigned j,g;
     FrostDelayRate rt=m->rate;
     float *sd=frost_side;unsigned sq=frost_side_pos;
     for(j=0;j<5u;++j){fb[j]=s->fb[j];pv[j]=s->pv[j];}
     for(j=0;j<25u;++j){unsigned L=(unsigned)(size*(float)vb_len[j]);if(L<VB_SAFE)L=VB_SAFE;if(L>vb_len[j])L=vb_len[j];len[j]=L;pos[j]=s->pos[j];}
     for(i=0;i<n;++i){
        float u=0.0f,wet=0.0f,side=0.0f,xi=x[i];unsigned odd=frost_dr_in(&rt,xi,&u);
        if(odd){
            float rd[5],rc[5],cur[5];
            hp+=a_hp*(u-hp);u-=hp;              /* input high-pass (original iirA) */
            for(j=0;j<5u;++j){fb[j]+=interp*(pv[j]-fb[j]);pv[j]=fb[j];}
            /* group 1 (A F K P U): write input + softened regenerated feedback,
             * read back, Householder-mix the reads into the next group's inputs */
            for(j=0;j<5u;++j){float r=fb[j]*regen;cur[j]=u+r*(1.0f-(r<0.0f?-r:r));}
            for(j=0;j<5u;++j)rd[j]=vb_line(b,vb_base[j],pos+j,len[j],cur[j]);
            vb_h5(rd,cur);
            /* groups 2..5: write previous Householder outputs, read, mix */
            for(g=1;g<5u;++g){
                for(j=0;j<5u;++j)rc[j]=vb_line(b,vb_base[g*5u+j],pos+g*5u+j,len[g*5u+j],cur[j]);
                vb_h5(rc,cur);
            }
            /* rc holds the last group's reads: wet sum + orthogonal side, and the
             * fifth Householder (computed next step's feedback) */
            wet=0.0016f*(rc[0]+rc[1]+rc[2]+rc[3]+rc[4]);
            side=0.0016f*(rc[0]-rc[1]+rc[2]-rc[3]+rc[4]);
            vb_h5(rc,fb);
            if(st){float ss=side;sl+=out_lp*(ss-sl);side=sl;}
        }
        wet=frost_dr_out(rt.a,wet,odd);
        lp+=out_lp*(wet-lp);wet=lp;
        y[i]=xi+mix*(wet-xi);
        if(st){float v=odd?side:sl;sd[sq&(FROST_SIDE_BLOCK-1u)]=mix*v;++sq;}
    }
    if(st){frost_side_pos=sq;frost_side_used=1;}
    m->rate=rt;s->hp=hp;s->lp=lp;s->sl=sl;
    for(j=0;j<5u;++j){s->fb[j]=fb[j];s->pv[j]=pv[j];}
    for(j=0;j<25u;++j)s->pos[j]=pos[j];}
}
FROST_HOT FROST_NOINLINE FROST_OVL(verbity2) float frost_verbity2_sample(FrostVerbity2 *s,float x,const float *p)
{float y;frost_verbity2_block(s,&x,&y,1u,p,0);return y;}

#include "../../engine/overlay_far_off.h"
