/* CLEARCOAT: port of Airwindows ClearCoat (Chris Johnson) to the GP-5.
 * Original code: Copyright (c) 2011 Airwindows, MIT license (see clearcoat.h
 * and THIRD_PARTY_NOTICES.md). Adapted to float32, one mono network at
 * 44,100 Hz on the shared int16 delay ring, orthogonal (normalized)
 * Householder mixes, and Frost's parameter/TAIL/stereo plumbing. The fpd
 * denormal noise and 32-bit dither are dropped. No sine, no divide in the
 * core loop, no out-of-line calls per sample. */
#include "clearcoat.h"
#include <string.h>
#include "../../engine/hot_code.h"
#include "../../engine/stereo.h"
#include "../../engine/overlay_far_on.h"

/* The original's room tables (ClearCoatProc.cpp, shortA..shortP per SELECT):
 * each line's delay in samples at 44,100 Hz. Lines A..D are the first group,
 * E..H the second, I..L the third, M..P the last (the left channel's roles). */
static const unsigned short cc_len[FROST_CLEARCOAT_SELECTS][FROST_CLEARCOAT_LINES] FROST_XDATA={
    {  65, 124,  83, 180, 200, 291, 108, 189,  73, 410, 479, 310,  11, 928,  23, 654},  /*  0: 5 to 51 ms, 96 seat room */
    { 114, 205, 498, 195, 205, 318, 143, 254,  64, 721, 512, 324,  11, 782,  26, 394},  /*  1: 7 to 52 ms, 107 seat club */
    { 118, 272, 292, 145, 200, 241, 204, 504,  50, 678, 424, 412,  11,1124,  47, 766},  /*  2: 8 to 58 ms, 135 seat club */
    {  19, 474, 301, 275, 260, 321, 371, 571,  50, 410, 697, 414,  11, 986,  47, 522},  /*  3: 7 to 61 ms, 143 seat club */
    { 112, 387, 452, 289, 173, 476, 321, 593,  73, 343, 829,  91,  11,1055,  43, 862},  /*  4: 8 to 66 ms, 166 seat club */
    {  60, 368, 295, 272, 210, 284, 326, 830, 125, 236, 737, 486,  11,1178,  75, 902},  /*  5: 9 to 70 ms, 189 seat club */
    {  73, 311, 472, 251, 134, 509, 393, 591, 124,1070, 340, 525,  11,1367,  75, 816},  /*  6: 7 to 79 ms, 225 seat club */
    { 159, 518, 514, 165, 275, 494, 296, 667,  75,1101, 116, 414,  11,1261,  79, 998},  /*  7: 11 to 80 ms, 252 seat club */
    {  41, 741, 274,  59, 306, 332, 291, 767,  42, 881, 959, 422,  11,1237,  45, 958},  /*  8: 8 to 83 ms, 255 seat club */
    { 251, 437, 783, 189, 130, 272, 244, 761, 128,1190, 320, 491,  11,1409,  58, 455},  /*  9: 10 to 93 ms, 323 seat club */
    { 316, 510,1087, 349, 359,  74,  79,1269,  34, 693, 749, 511,  11,1751,  93, 403},  /* 10: 9 to 110 ms, 427 seat theater */
    { 254, 651, 845, 316, 373, 267, 182, 857, 215,1535,1127, 315,  11,1649,  97, 829},  /* 11: 15 to 110 ms, 470 seat theater */
    { 113, 101, 673, 357, 340, 229, 278,1008, 265,1890, 155, 267,  11,2233, 116, 600},  /* 12: 11 to 131 ms, 606 seat theater */
    { 218,1058, 862, 505, 297, 580, 532,1387, 120, 576,1409, 473,  11,1991,  76, 685},  /* 13: 14 to 132 ms, 643 seat theater */
    {  78, 760, 982, 528, 445,1128, 130, 708,  22,2144, 354,1169,  11,2782,  58,1515},  /* 14: 5 to 159 ms, 809 seat hall */
    { 330, 107,1110, 371, 620, 143,1014,1763, 184,2068,1406, 595,  11,2639,  33,1594},  /* 15: 10 to 171 ms, 984 seat hall */
    { 336,1660, 386, 623, 693,1079, 891,1574,  24,2641,1239, 775,  11,3104,  55,2366}}; /* 16: 24 to 203 ms, 1541 seat hall */
/* Partition: line j owns ring offsets base[j] .. base[j] + its largest delay over
 * all SELECTs (336,1660,1110,623,693,1128,1014,1763,265,2641,1409,1169,11,3104,116,2366);
 * base[16] is the ring size. tests/test_clearcoat.py checks base[j] + len < base[j+1]
 * for every SELECT. */
static const unsigned short cc_base[FROST_CLEARCOAT_LINES+1u] FROST_XDATA={
    0,337,1998,3109,3733,4427,5556,6571,8335,8601,11243,12653,13823,13835,16940,17057,19424};
typedef char CcPartFits[(19424u==FROST_CLEARCOAT_WORDS)?1:-1];
#define CC_N FROST_CLEARCOAT_WORDS

#define CC_CLEAR 1024u
#define CC_CLEAR_STEP 10u   /* 32-bit words a sample: 10 x 1,024 covers 19,424 / 2 */
typedef char CcClearCovers[(CC_CLEAR*CC_CLEAR_STEP*2u>=FROST_CLEARCOAT_WORDS)?1:-1];
#define CC_FADE 64u         /* SELECT change: wet fade-out (samples) before the clear */
#define CC_SCALE 8192.0f    /* int16 at +/- 4.0 full scale: the tank runs in these units (+/- 8192 = +/- 1.0) */
#define CC_UNSCALE (1.0f/8192.0f)
#define CC_FB (2.0f/3.0f)   /* original 1/24 feedback x 16 (four unnormalized mixes, gain 2 each) */
#define CC_SUB 0.001f       /* SubTight input (original subRate at 44.1 kHz; its 0.0625 x 16 fold to 1) */
#define CC_QUIET 1.0e-20f
/* QUALITY STD: the same network at 22,050 Hz (frost_dr_in / frost_dr_out, as REVERB STD): every delay
 * halves, D = (delay + 1) >> 1 with a minimum of 2 core steps, and one pointer t over a 16,384-word window
 * (as VERBITY2 STD): written at (base - t), read D steps later at (base + D - t). Bases are cumulative
 * (largest D over all SELECTs + 1): 168,830,555,312,347,564,507,882,133,1321,705,585,6,1552,58,1183. */
#define CC_SM 0x3FFFu
static const unsigned short cc_bstd[FROST_CLEARCOAT_LINES+1u] FROST_XDATA={
    0,169,1000,1556,1869,2217,2782,3290,4173,4307,5629,6335,6921,6928,8481,8540,9724};
typedef char CcStdFits[(9724u<=CC_SM+1u && CC_SM+1u<=FROST_CLEARCOAT_WORDS)?1:-1];   /* cc_bstd[16]: every D + 1 inside the window and the ring */

void frost_clearcoat_reset(FrostClearcoat *s)
{FrostDelay *r=s->ring;memset(s,0,sizeof(*s));s->ring=r;s->sel=0xFFu;if(r){r->position=r->valid=0;frost_dr_reset(&r->rate);}}

/* Store: truncated toward zero (the tail ends in exact zero) and saturated; v is already in ring units. */
static inline __attribute__((always_inline)) void cc_wr(int16_t *b,unsigned at,float v)
{int32_t q=(int32_t)v;
#if defined(GP5_FIRMWARE) && defined(__ARM_ARCH)
 __asm__("ssat %0, #16, %1":"=r"(q):"r"(q));
#else
 if(q>32767)q=32767;if(q< -32768)q=-32768;
#endif
 b[at]=(int16_t)q;}
/* HQ line step: write at the position, advance (cycle of delay + 1 words), read back at the new position:
 * the effective delay is exactly the table's sample count. A line here is three ring indices: where it
 * writes next, its end and its start (two loads and one compare a step). */
typedef struct {unsigned short at,end,start;} CcLine;
static inline __attribute__((always_inline)) float cc_line(int16_t *b,CcLine *l,float in)
{unsigned q=l->at;const unsigned end=l->end;cc_wr(b,q,in);if(++q>=end)q=l->start;l->at=(unsigned short)q;return (float)b[q];}
#define CC_LN(j,in) cc_line(b,ln+(j),(in))
/* STD line step: one pointer t, written at (base - t), read at (base + D - t). */
#define CC_LS(j,in) (cc_wr(b,(cc_bstd[j]-t)&CC_SM,(in)),(float)b[(rs[j]-t)&CC_SM])
/* Orthogonal 4x4 Householder: y_i = x_i - 0.5 * sum (the original's 2 x_i - sum, halved). */
#define CC_H4 do{float h_=0.5f*(a0+a1+a2+a3);c0=a0-h_;c1=a1-h_;c2=a2-h_;c3=a3-h_;}while(0)
/* One network step in ring units (input in, line access LN): leaves wet and side, updates fb0..3 and pm. */
#define CC_TANK(LN,in) do{float a0,a1,a2,a3,c0,c1,c2,c3;\
    a0=LN(0,(in)+fb0);a1=LN(1,(in)+fb1);a2=LN(2,(in)+fb2);a3=LN(3,(in)+fb3);CC_H4;\
    a0=LN(4,c0);a1=LN(5,c1);a2=LN(6,c2);a3=LN(7,c3);CC_H4;\
    a0=LN(8,c0);a1=LN(9,c1);a2=LN(10,c2);a3=LN(11,c3);CC_H4;\
    a0=LN(12,c0);a1=LN(13,c1);a2=LN(14,c2);a3=LN(15,c3);\
    {float mm=0.75f*a0+0.25f*pm;pm=a0;a0=mm;}   /* the original's mulch on M */\
    {float h=0.5f*(a0+a1+a2+a3);\
     fb0=CC_FB*(a0-h);fb1=CC_FB*(a1-h);fb2=CC_FB*(a2-h);fb3=CC_FB*(a3-h);wet=h+h;}\
    side=(a0-a1)+(a2-a3);}while(0)

FROST_HOT FROST_NOINLINE FROST_OVL(clearcoat) void frost_clearcoat_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostClearcoat *s=(FrostClearcoat *)state;FrostDelay *m=s->ring;int16_t *b=m->line.pcm;unsigned i=0;
    const unsigned st=frost_side_on();   /* stereo output: also write the side (engine/stereo.h) */
    const float mix=p[1]*0.01f;
    const unsigned hq=p[3]>0.5f;         /* QUALITY: 0 STD (22,050 Hz core), 1 HQ (44,100 Hz) */
    unsigned want=(unsigned)(p[0]+0.5f);
    (void)p_start;
    if(want>FROST_CLEARCOAT_SELECTS-1u)want=FROST_CLEARCOAT_SELECTS-1u;
    while(i<n){
        if(s->clear<CC_CLEAR){
            /* Reset, SELECT or QUALITY change: clear the ring in pieces, dry only meanwhile. */
            uint32_t *w=(uint32_t *)(void *)b;unsigned k=n-i,from,to,j;
            if(!s->clear){s->pm=0.0f;s->fade=0;s->t=0;frost_dr_reset(&m->rate);for(j=0;j<3u;++j)s->sh[j]=0.0f;
                for(j=0;j<4u;++j){s->fb[j]=0.0f;s->st[j]=0.0f;}for(j=0;j<16u;++j)s->pos[j]=0;}
            s->sel=(unsigned char)want;s->hq=(unsigned char)hq;
            if(k>CC_CLEAR-s->clear)k=CC_CLEAR-s->clear;
            from=s->clear*CC_CLEAR_STEP;to=(s->clear+k)*CC_CLEAR_STEP;if(to>CC_N/2u)to=CC_N/2u;
            for(j=from;j<to;++j)w[j]=0u;
            s->clear+=k;
            for(j=0;j<k;++j,++i){y[i]=x[i]-mix*x[i];if(st)frost_side_write(0.0f);}
            continue;
        }
        if((want!=s->sel || hq!=s->hq) && !s->fade)s->fade=(unsigned char)CC_FADE;
        {const unsigned short *L=cc_len[s->sel];CcLine ln[16];unsigned rs[16],j,fade=s->fade,t=s->t;
         const unsigned run_hq=s->hq;
         float fb0=s->fb[0],fb1=s->fb[1],fb2=s->fb[2],fb3=s->fb[3],pm=s->pm;
         float s0=s->st[0],s1=s->st[1],s2=s->st[2],s3=s->st[3];
         FrostDelayRate rt=m->rate;float sh0=s->sh[0],sh1=s->sh[1],sh2=s->sh[2];
         float *sd=frost_side;unsigned sq=frost_side_pos;
         if(run_hq){for(j=0;j<16u;++j){unsigned at=s->pos[j];if(at>L[j])at=0;ln[j].start=cc_base[j];ln[j].at=(unsigned short)(cc_base[j]+at);ln[j].end=(unsigned short)(cc_base[j]+L[j]+1u);}}
         else{for(j=0;j<16u;++j){unsigned d=((unsigned)L[j]+1u)>>1;if(d<2u)d=2u;rs[j]=cc_bstd[j]+d;}}
         for(;i<n;){
            float xi=x[i],wet=0.0f,side=0.0f,g=1.0f;
            if(run_hq){
                CC_TANK(CC_LN,xi*CC_SCALE);
            }else{float u=0.0f;float hs[3];unsigned odd=frost_dr_in(&rt,xi,&u);
                if(odd){float in=u*CC_SCALE;CC_TANK(CC_LS,in);++t;}
                hs[0]=sh0;hs[1]=sh1;hs[2]=sh2;
                wet=frost_dr_out(rt.a,wet,odd);
                if(st){side=frost_dr_out(hs,side,odd);sh0=hs[0];sh1=hs[1];sh2=hs[2];}
            }
            wet*=CC_UNSCALE;
            if(wet>1.0f)wet=1.0f;if(wet< -1.0f)wet=-1.0f;
            /* SubTight: subtract the wet low-passed by four one-poles at 0.75 (0.256 at DC) */
            s0=0.75f*s0+CC_SUB*wet;s1=0.75f*s1+s0;s2=0.75f*s2+s1;s3=0.75f*s3+s2;
            wet-=s3;
            if(fade){g=(float)fade*(1.0f/(float)CC_FADE);--fade;}
            y[i]=xi+mix*(g*wet-xi);
            if(st){sd[sq&(FROST_SIDE_BLOCK-1u)]=mix*g*side*CC_UNSCALE;++sq;}
            ++i;
            if(g<1.0f && !fade){s->clear=0;break;}   /* faded out: clear for the new SELECT / QUALITY */
         }
         if(st){frost_side_pos=sq;frost_side_used=1;}
         if(s0<CC_QUIET && s0> -CC_QUIET)s0=0.0f;if(s1<CC_QUIET && s1> -CC_QUIET)s1=0.0f;
         if(s2<CC_QUIET && s2> -CC_QUIET)s2=0.0f;if(s3<CC_QUIET && s3> -CC_QUIET)s3=0.0f;
         s->fade=(unsigned char)fade;s->pm=pm;s->t=t;m->rate=rt;s->sh[0]=sh0;s->sh[1]=sh1;s->sh[2]=sh2;
         s->fb[0]=fb0;s->fb[1]=fb1;s->fb[2]=fb2;s->fb[3]=fb3;
         s->st[0]=s0;s->st[1]=s1;s->st[2]=s2;s->st[3]=s3;
         if(run_hq)for(j=0;j<16u;++j)s->pos[j]=(unsigned short)(ln[j].at-cc_base[j]);}
    }
}
FROST_HOT FROST_NOINLINE FROST_OVL(clearcoat) float frost_clearcoat_sample(FrostClearcoat *s,float x,const float *p)
{float y;frost_clearcoat_block(s,&x,&y,1u,p,0);return y;}

#include "../../engine/overlay_far_off.h"
