/* VERBITY2: port of Airwindows Verbity2 (Chris Johnson) to the GP-5.
 * Original code: Copyright (c) 2023 Airwindows, MIT license (see verbity2.h
 * and THIRD_PARTY_NOTICES.md). Adapted to float32, 22,050 Hz (HQ) / 11,025 Hz
 * (STD) core on the shared int16 delay ring, and Frost's parameter/TAIL/
 * stereo plumbing. No sine, no divide in the core loop, no out-of-line
 * calls per sample. */
#include "verbity2.h"
#include <string.h>
#include "../common/frost_dsp.h"
#include "../../engine/hot_code.h"
#include "../../engine/stereo.h"
#include "../../engine/overlay_far_on.h"

/* Line maxima (SIZE=100, HQ rate), descending: the original 44.1 kHz primes
 * halved and scaled by 0.61 to primes (sum 20,495). Partition order follows
 * this table (the layout shipped since the frost-rig port; HQ unchanged). */
static const unsigned short vb_len[25]={
    1523,1511,1499,1459,1447,
    1321,1259,1193,1069,1013,
    1013, 853, 839, 727, 719,
     653, 547, 523, 359, 239,
     211, 197, 131, 107,  83};
/* Partition bases: cumulative (length + 1) in the order above; the guard
 * word per line keeps a SIZE=100 read inside its partition. */
static const unsigned short vb_base[25]={0,1524,2846,3860,4514,4726,6238,7498,8352,8900,9098,10598,11792,12632,13156,13288,14748,15818,16546,16906,17014,18462,19476,20196,20436};
typedef char VbPartFits[((unsigned)20436u+84u<=FROST_VERBITY2_WORDS)?1:-1];

#define VB_CLEAR 1024u
#define VB_CLEAR_STEP 11u   /* 32-bit words a sample: 11 x 1,024 covers 20,520 / 2 */
typedef char VbClearCovers[(VB_CLEAR*VB_CLEAR_STEP*2u>=FROST_VERBITY2_WORDS)?1:-1];
#define VB_SAFE 8u          /* minimum effective length (core samples) */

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
 * core steps (the read returns what was written len steps ago). */
static inline __attribute__((always_inline)) float vb_line(int16_t *b,unsigned base,unsigned short *pos,unsigned len,float in)
{unsigned p=*pos;vb_wr(b,base+p,in);p=p+1u>=len?0u:p+1u;*pos=(unsigned short)p;return frost_unpcm16(b[base+p]);}

/* 5x5 Householder (unscaled, as the original), in the folded form
 * 5*x_i - 2*sum(x): algebraically 3*x_i - 2*(sum - x_i), with 5 fewer
 * multiplies and 5 fewer subtracts per call. */
static inline __attribute__((always_inline)) void vb_h5(const float *x,float *y)
{float s2=2.0f*(x[0]+x[1]+x[2]+x[3]+x[4]);
 y[0]=5.0f*x[0]-s2;
 y[1]=5.0f*x[1]-s2;
 y[2]=5.0f*x[2]-s2;
 y[3]=5.0f*x[3]-s2;
 y[4]=5.0f*x[4]-s2;}

FROST_HOT FROST_NOINLINE FROST_OVL(verbity2) void frost_verbity2_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostVerbity2 *s=(FrostVerbity2 *)state;FrostDelay *m=s->ring;int16_t *b=m->line.pcm;unsigned i;
    const unsigned st=frost_side_on();   /* stereo output: also write the side (engine/stereo.h) */
    const unsigned hq=!(p[5]>0.5f);      /* QUALITY: 0 HQ (pre-QUALITY presets), 1 STD */
    const float size01=p[0]*0.01f,dec01=p[1]*0.01f,tone01=p[2]*0.01f,mix=p[3]*0.01f;
    const float size=0.1f+0.9f*size01*size01;              /* original: pow(p,2)*0.9+0.1 */
    const float regen=(1.0f-(1.0f-dec01)*(1.0f-dec01)*(1.0f-dec01))*0.00032f;
    const float mulch=1.0f-tone01;                          /* Frost TONE: 0 dark .. 100 bright */
    const float a_lp0=1.0f-mulch*0.75f;                     /* original lowpass at its 2x undersample (HQ core rate) */
    const float a_hp0=0.007f+mulch*0.022f;                  /* original highpass */
    const float interp=0.07f+mulch*0.4f;                    /* feedback softening (was random fpd) */
    const float rate_scale=hq?1.0f:0.5f;                    /* STD lengths halve (same times) */
    const float a_hp=hq?a_hp0:1.0f-(1.0f-a_hp0)*(1.0f-a_hp0);   /* input HP: once per core step */
    const float out_lp=a_lp0;                          /* output LP: every full-rate sample in both modes */
    const float side_lp_q=FROST_DR_POLE(a_lp0);        /* side LP at the STD core rate (HQ uses out_lp there) */
    const float interp_q=hq?interp:1.0f-(1.0f-interp)*(1.0f-interp);   /* feedback softening: once per core step */
    (void)p_start;
    if(hq!=s->hq){s->hq=hq;s->clear=0;}   /* QUALITY changed: clear again (23 ms without wet) */
    if(s->clear<VB_CLEAR){
        uint32_t *w=(uint32_t *)(void *)b;unsigned c=s->clear+n,from,to;
        if(!s->clear){ /* first clear block (reset or QUALITY change): fresh filter/feedback state */
            frost_dr_reset(&m->rate);
            s->hp=s->lp=s->sl=0.0f;s->uh=s->ol=s->zi=0.0f;s->ph=0;
            memset(s->fb,0,sizeof(s->fb));memset(s->pv,0,sizeof(s->pv));
            memset(s->za,0,sizeof(s->za));memset(s->pos,0,sizeof(s->pos));
        }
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
     for(j=0;j<25u;++j){unsigned L=(unsigned)(size*rate_scale*(float)vb_len[j]);if(L<VB_SAFE)L=VB_SAFE;if(L>(hq?vb_len[j]:(vb_len[j]/2u)))L=hq?vb_len[j]:(vb_len[j]/2u);len[j]=L;pos[j]=s->pos[j];if(pos[j]>=len[j])pos[j]=0;}
     if(hq){
        for(i=0;i<n;++i){
            float u=0.0f,wet=0.0f,side=0.0f,xi=x[i];unsigned odd=frost_dr_in(&rt,xi,&u);
            if(odd){
                float rd[5],cur[5];
                hp+=a_hp*(u-hp);u-=hp;              /* input high-pass (original iirA) */
                for(j=0;j<5u;++j){fb[j]+=interp*(pv[j]-fb[j]);pv[j]=fb[j];}
                /* group 1: write input + softened regenerated feedback, read, mix */
                for(j=0;j<5u;++j){float r=fb[j]*regen;cur[j]=u+r*(1.0f-(r<0.0f?-r:r));}
                for(j=0;j<5u;++j)rd[j]=vb_line(b,vb_base[j],pos+j,len[j],cur[j]);
                vb_h5(rd,cur);
                /* groups 2..5: write previous mix, read, mix. The last group's
                 * mix (cur) is also the next step's feedback: one vb_h5 there. */
                for(g=1;g<5u;++g){
                    for(j=0;j<5u;++j)rd[j]=vb_line(b,vb_base[g*5u+j],pos+g*5u+j,len[g*5u+j],cur[j]);
                    vb_h5(rd,cur);
                }
                /* rd holds the last group's reads; cur holds their Householder mix */
                wet=0.0016f*(rd[0]+rd[1]+rd[2]+rd[3]+rd[4]);
                side=0.0016f*(rd[0]-rd[1]+rd[2]-rd[3]+rd[4]);
                for(j=0;j<5u;++j)fb[j]=cur[j];
                if(st){sl+=out_lp*(side-sl);side=sl;}
            }
            wet=frost_dr_out(rt.a,wet,odd);
            lp+=out_lp*(wet-lp);wet=lp;
            y[i]=xi+mix*(wet-xi);
            if(st){float v=odd?side:sl;sd[sq&(FROST_SIDE_BLOCK-1u)]=mix*v;++sq;}
        }
     }else{
        /* STD: core at 11,025 Hz (every second half-rate step, each pair's mean
         * in, linear interpolation out), same partition at half the lengths. */
        const float ain=FROST_DR_POLE(frost_onepole(3800.0f)),img=FROST_DR_POLE(frost_onepole(5000.0f));
        unsigned ph=s->ph;float za0=s->za[0],za1=s->za[1],uh=s->uh,ol=s->ol,zi=s->zi;
        const float a_hp_q=a_hp;
        for(i=0;i<n;++i){
            float u=0.0f,wet=0.0f,side=0.0f,xi=x[i];unsigned odd=frost_dr_in(&rt,xi,&u);
            if(odd){
                float rd[5],cur[5];
                za0+=ain*(u-za0);za1+=ain*(za0-za1);
                if(ph){
                    float in0=0.5f*(uh+za1);
                    hp+=a_hp_q*(in0-hp);in0-=hp;
                    for(j=0;j<5u;++j){fb[j]+=interp_q*(pv[j]-fb[j]);pv[j]=fb[j];}
                    for(j=0;j<5u;++j){float r=fb[j]*regen;cur[j]=in0+r*(1.0f-(r<0.0f?-r:r));}
                    for(j=0;j<5u;++j)rd[j]=vb_line(b,vb_base[j],pos+j,len[j],cur[j]);
                    vb_h5(rd,cur);
                    for(g=1;g<5u;++g){
                        for(j=0;j<5u;++j)rd[j]=vb_line(b,vb_base[g*5u+j],pos+g*5u+j,len[g*5u+j],cur[j]);
                        vb_h5(rd,cur);
                    }
                    {float w2=0.0016f*(rd[0]+rd[1]+rd[2]+rd[3]+rd[4]);
                     float s2=0.0016f*(rd[0]-rd[1]+rd[2]-rd[3]+rd[4]);
                     for(j=0;j<5u;++j)fb[j]=cur[j];
                     wet=0.5f*(ol+w2);ol=w2;
                     if(st){float ps=sl;sl+=side_lp_q*(s2-sl);side=0.5f*(ps+sl);}}
                }
                else{wet=ol;uh=za1;side=sl;}
                ph^=1u;
                zi+=img*(wet-zi);wet=zi;
            }
            wet=frost_dr_out(rt.a,wet,odd);
            lp+=out_lp*(wet-lp);wet=lp;
            y[i]=xi+mix*(wet-xi);
            if(st){float v=odd?side:sl;sd[sq&(FROST_SIDE_BLOCK-1u)]=mix*v;++sq;}
        }
        s->ph=ph;s->za[0]=za0;s->za[1]=za1;s->uh=uh;s->ol=ol;s->zi=zi;
     }
    if(st){frost_side_pos=sq;frost_side_used=1;}
    m->rate=rt;s->hp=hp;s->lp=lp;s->sl=sl;
    for(j=0;j<5u;++j){s->fb[j]=fb[j];s->pv[j]=pv[j];}
    for(j=0;j<25u;++j)s->pos[j]=pos[j];}
}
FROST_HOT FROST_NOINLINE FROST_OVL(verbity2) float frost_verbity2_sample(FrostVerbity2 *s,float x,const float *p)
{float y;frost_verbity2_block(s,&x,&y,1u,p,0);return y;}

#include "../../engine/overlay_far_off.h"
