#include "drives.h"
#include <stddef.h>
#include "../common/frost_dsp.h"
#include "../common/frost_bass.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"
/* Component values quoted in comments follow public circuit analyses listed
 * in README.md. Values are normalized: 1.0 ~ a hot pickup peak. */
/* Clear history and the cache tag together; leave keys/coefficients lazy.
 * Separate stores enlarged eight reset wrappers and shifted later DSP-flash
 * code during an IR/reverb timing regression. The pinned ARM compiler emits
 * an 8-byte zero-fill wrapper; 8 bytes of padding retain the previous total
 * reset-code size and following hot-code addresses. Reset is outside steady
 * processing. Audit the linked boot prefix and IR/reverb addresses on changes. */
void frost_drive_reset(FrostDrive *s)
{
#if defined(__arm__) && defined(GP5_FIRMWARE)
    __asm__ volatile("nop\n\tnop\n\tnop\n\tnop");
#endif
    __builtin_memset(s,0,offsetof(FrostDrive,kc)+offsetof(FrostKnobCache,tag)+sizeof s->kc.tag);
}
static float drive_out(float y){return frost_rail(y,8.0f);}
/* INSTR = BASS voicing (effects/common/frost_bass.h): crossover Hz, the sign the model's output is added with
 * (measured: no notch at the crossover), an output low-pass on the model (0: none) and the trim that keeps
 * GTR and BASS at the same loudness on a bass note at the default knobs (tests/test_bass_mode.py). */
#define TS_XOVER 160.0f
#define TS_SIGN (-1.0f)
#define TS_TRIM 1.0f
#define BD2_XOVER 160.0f
#define BD2_SIGN (-1.0f)
#define BD2_TRIM 1.0f
#define KLON_XOVER 160.0f
#define KLON_SIGN (-1.0f)
#define KLON_TRIM 1.0f
#define BB_XOVER 160.0f
#define BB_SIGN (-1.0f)
#define BB_TRIM 1.0f
#define OCD_XOVER 170.0f
#define OCD_SIGN (-1.0f)
#define OCD_TRIM 1.0f
#define RAT_XOVER 180.0f
#define RAT_LPF 5000.0f
#define RAT_SIGN (-1.0f)
#define RAT_TRIM 1.0f
#define DISTPLUS_XOVER 180.0f
#define DISTPLUS_LPF 5000.0f
#define DISTPLUS_SIGN (-1.0f)
#define DISTPLUS_TRIM 1.0f

/* TS808/TS9: non-inverting clipping amp. Only content above the 720 Hz
 * (4.7k/47n) corner is amplified by (51k+Rdrive)/4.7k; the 51 pF feedback cap
 * lowers the amp bandwidth as DRIVE rises; antiparallel diodes in the loop
 * clip only the amplified part, so output = input + clipped(mid/treble).
 * Then the 723 Hz passive low-pass and the active treble/tone stage.
 * TS9 vs TS808 differs in the output network (470R/100k vs 100R/10k): a small
 * level/presence difference, modeled as such and not exaggerated. */
/* 9-slot work: the knob-derived coefficients (six divides) are computed once per
 * call; the block entry runs a whole settled block with them (bit-identical to
 * the per-sample entry, which keeps the same order of operations). */
typedef struct { float g,a720,afc,a723,a9k,a20,k,lv,f9;unsigned ts9; } FrostTsCoef;
static inline __attribute__((always_inline)) void ts_coef(FrostTsCoef *c,const float *p)
{
    float t=p[0]*0.01f,rd=500e3f*t*t,fc,tone=p[1]*0.01f;
    c->ts9=p[3]>0.5f;c->g=(51e3f+rd)*(1.0f/4.7e3f);c->a720=frost_onepole(720.0f);
    fc=1.0f/(2.0f*FROST_PI*(51e3f+rd)*51e-12f);if(fc>16000.0f)fc=16000.0f;c->afc=frost_onepole(fc);
    c->a723=frost_onepole(723.0f);c->a9k=frost_onepole(9000.0f);c->a20=frost_onepole(20.0f);
    c->k=0.12f+(c->ts9?1.2f:1.0f)*tone;c->lv=frost_level(p[2]);c->f9=c->ts9?1.12f:1.0f;
}
static inline __attribute__((always_inline)) float ts_step(FrostDrive *s,float x,const FrostTsCoef *c)
{
    float v,y,lp,out;
    v=frost_hp(&s->z[0],x,c->a720)*c->g;
    v=frost_lp(&s->z[1],v,c->afc);
    y=x+0.45f*frost_soft_clip_aa(&s->z[6],v*(1.0f/0.45f));   /* 32d: ADAA1 */
    lp=frost_lp(&s->z[2],y,c->a723);
    out=lp+c->k*(y-lp);
    if(c->ts9)s->z[3]=out;else out=frost_lp(&s->z[3],out,c->a9k);
    out=frost_hp(&s->z[4],out,c->a20);
    return drive_out(0.8f*out*c->lv*c->f9);
}
/* Unused since the block table (frost_ovl_block); kept so the DSP's VARS layout stays where
 * it was measured (removing these 8 bytes slowed the pedal, 2026-12-02). */
FrostBlockFn frost_ts_block_kernel;
FROST_HOT FROST_NOINLINE FROST_OVL(ts) void frost_ts_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostDrive *s=(FrostDrive *)state;FrostTsCoef c;(void)p_start;ts_coef(&c,p);
    {float lg=c.lv;FROST_BASS_LOOP(frost_bass_on(p[4]),&s->z[5],&s->z[8],&s->z[9],x,y,n,TS_XOVER,20.0f,0.0f,lg,TS_SIGN,TS_TRIM,ts_step(s,h_,&c));}
}
/* One copy of the model in the overlay module (pool space): a one-sample block. */
FROST_HOT FROST_NOINLINE FROST_OVL(ts) float frost_ts_sample(FrostDrive *s,float x,const float *p)
{float y;frost_ts_block(s,&x,&y,1u,p,0);return y;}
/* BD-2-style: two cascaded discrete gain stages on a dual-gang GAIN control,
 * low-frequency content retained (no TS mid hump), asymmetric first-stage
 * clipping, harder second stage, ~72 Hz bass lift and ~5 kHz roll-off, then
 * a treble shelf TONE that cuts or boosts above ~1.5 kHz. */
static inline __attribute__((always_inline)) void bd2_knobs(FrostDrive *s,const float *p)
{
    if(frost_knobs_changed(&s->kc,p,3u)){   /* 9-slot work: knob-derived values */
        float t=p[0]*0.01f,tone=p[1]*0.01f;
        s->c[0]=1.5f+30.0f*t*t;s->c[1]=frost_soft_clip(0.15f);s->c[2]=1.2f+14.0f*t;
        s->c[3]=(2.0f*tone-1.0f)*0.9f;s->c[4]=frost_level(p[2]);
    }
}
static inline __attribute__((always_inline)) float bd2_step(FrostDrive *s,float x,const float *c)
{
    float v,low,hi;

    v=frost_hp(&s->z[0],x,frost_onepole(60.0f))*c[0];
    v=frost_soft_clip_aa(&s->z[6],v+0.15f)-c[1];   /* 32d: ADAA1 */
    v=frost_lp(&s->z[1],v,frost_onepole(6000.0f))*c[2];
    v=0.8f*frost_hard_clip_aa(&s->z[8],v*(1.0f/0.8f));
    low=frost_lp(&s->z[2],v,frost_onepole(72.0f));v+=0.6f*low;
    v=frost_lp(&s->z[3],v,frost_onepole(5000.0f));
    hi=v-frost_lp(&s->z[5],v,frost_onepole(1500.0f));
    v+=c[3]*hi;
    v=frost_hp(&s->z[4],v,frost_onepole(25.0f));
    return drive_out(0.75f*v*c[4]);
}
FROST_HOT FROST_NOINLINE FROST_OVL(bd2) void frost_bd2_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostDrive *s=(FrostDrive *)state;float c[5];(void)p_start;bd2_knobs(s,p);
    c[0]=s->c[0];c[1]=s->c[1];c[2]=s->c[2];c[3]=s->c[3];c[4]=s->c[4];
    {float lg=c[4];FROST_BASS_LOOP(frost_bass_on(p[3]),&s->z[10],&s->z[11],&s->z[11],x,y,n,BD2_XOVER,20.0f,0.0f,lg,BD2_SIGN,BD2_TRIM,bd2_step(s,h_,c));}
}
FROST_HOT FROST_NOINLINE FROST_OVL(bd2) float frost_bd2_sample(FrostDrive *s,float x,const float *p)
{float y;frost_bd2_block(s,&x,&y,1u,p,0);return y;}   /* INSTR: one copy of the step (bit-identical to the old entry) */
/* Klon-style: clean path summed with a gained, mid-emphasized path that is
 * hard clipped by germanium diodes to ground; the dual-gang GAIN raises the
 * dirty path while reducing clean blend. 18 V rails: generous headroom.
 * TREBLE is an active high shelf (cut..boost). */
typedef struct {float drive,clean,dirty,tone,level;} FrostKlonCoef;
static inline __attribute__((always_inline)) void klon_coef(FrostKlonCoef *c,const float *p)
{
    float t=p[0]*0.01f,tr=p[1]*0.01f;
    c->drive=1.0f+60.0f*t*t;c->clean=1.0f-0.8f*t;c->dirty=0.2f+0.8f*t;
    c->tone=(2.2f*tr-1.0f)*0.8f;c->level=frost_level(p[2]);
}
static inline __attribute__((always_inline)) float klon_step(FrostDrive *s,float x,const FrostKlonCoef *c)
{
    float d,sum,hi;
    d=(x+1.5f*frost_hp(&s->z[0],x,frost_onepole(400.0f)))*c->drive;
    d=6.0f*frost_soft_clip_aa(&s->z[6],d*(1.0f/6.0f));
    d=0.35f*frost_germanium_clip_aa(&s->z[8],d*(1.0f/0.35f))*2.2f;
    d=frost_lp(&s->z[1],d,frost_onepole(4500.0f));
    sum=x*c->clean+d*c->dirty;
    hi=sum-frost_lp(&s->z[2],sum,frost_onepole(1200.0f));sum+=c->tone*hi;
    sum=frost_hp(&s->z[3],sum,frost_onepole(20.0f));
    return drive_out(sum*c->level);
}
FROST_HOT FROST_NOINLINE FROST_OVL(klon) void frost_klon_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostDrive *s=(FrostDrive *)state;FrostKlonCoef c;(void)p_start;klon_coef(&c,p);
    {float lg=c.level;FROST_BASS_LOOP(frost_bass_on(p[3]),&s->z[4],&s->z[5],&s->z[10],x,y,n,KLON_XOVER,20.0f,0.0f,lg,KLON_SIGN,KLON_TRIM,klon_step(s,h_,&c));}
}
FROST_HOT FROST_NOINLINE FROST_OVL(klon) float frost_klon_sample(FrostDrive *s,float x,const float *p)
{float y;frost_klon_block(s,&x,&y,1u,p,0);return y;}   /* INSTR: one copy of the step (bit-identical to the old entry) */
/* Bluesbreaker-style: op-amp stage with two series diodes per direction in the
 * feedback loop (higher, softer threshold than TS), flat low end (no 720 Hz
 * pre-filter), then a passive tilt TONE and recovery stage. */
typedef struct {float drive,tone,level,clip,inv,out;unsigned dist;} FrostBbCoef;
/* MODE (p[3]): 0 OD is the original sound bit for bit, 1 BOOST clips later
 * (cleaner, lower output), 2 DIST adds a hard clip after the soft stage. Constants
 * only: no division at run time. */
static inline __attribute__((always_inline)) void bb_coef(FrostBbCoef *c,const float *p)
{
    float t=p[0]*0.01f,tone=p[1]*0.01f;
    c->drive=2.0f+60.0f*t*t;c->tone=0.25f+1.5f*tone;c->level=frost_level(p[2]);
    if(p[3]<0.5f){c->clip=0.9f;c->inv=1.0f/0.9f;c->out=0.60f;c->dist=0;}
    else if(p[3]<1.5f){c->clip=2.2f;c->inv=1.0f/2.2f;c->out=0.45f;c->dist=0;}
    else{c->clip=0.9f;c->inv=1.0f/0.9f;c->out=0.85f;c->dist=1;}
}
static inline __attribute__((always_inline)) float bb_step(FrostDrive *s,float x,const FrostBbCoef *c)
{
    float hp,v,y,lp;
    hp=frost_hp(&s->z[0],x,frost_onepole(50.0f));
    v=frost_lp(&s->z[1],hp*c->drive,frost_onepole(8000.0f));
    y=hp+c->clip*frost_soft_clip_aa(&s->z[6],v*c->inv);
    if(c->dist)y=0.55f*frost_hard_clip_aa(&s->z[8],y*(1.0f/0.55f));
    lp=frost_lp(&s->z[2],y,frost_onepole(1000.0f));y=lp+c->tone*(y-lp);
    y=frost_lp(&s->z[3],y,frost_onepole(7000.0f));y=frost_hp(&s->z[4],y,frost_onepole(20.0f));
    return drive_out(c->out*y*c->level);
}
FROST_HOT FROST_NOINLINE FROST_OVL(bb) void frost_bluesbreaker_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostDrive *s=(FrostDrive *)state;FrostBbCoef c;(void)p_start;bb_coef(&c,p);
    /* Outside DIST the hard clipper's ADAA pair goes stale: hold it at its
     * consistent zero (z[8] = previous input, z[9] = F(z[8]), F(0) = 0) so
     * entering DIST starts from 0 instead of a stale difference. MODE is read
     * here, so a change takes effect on the next block like the sample entry. */
    if(!c.dist){s->z[8]=0.0f;s->z[9]=0.0f;}
    {float lg=c.level;FROST_BASS_LOOP(frost_bass_on(p[4]),&s->z[5],&s->z[10],&s->z[11],x,y,n,BB_XOVER,20.0f,0.0f,lg,BB_SIGN,BB_TRIM,bb_step(s,h_,&c));}
}
FROST_HOT FROST_NOINLINE FROST_OVL(bb) float frost_bluesbreaker_sample(FrostDrive *s,float x,const float *p)
{float y;frost_bluesbreaker_block(s,&x,&y,1u,p,0);return y;}   /* one copy of the step: the module stays under its old size */
/* OCD-style: JFET input, overdriven op-amp (slightly asymmetric rail
 * saturation), then MOSFET clipping (higher, rounder knee than silicon
 * diodes) and a variable high-cut TONE. PEAK HP: more gain, output and a
 * 1-2 kHz lift with a higher shelf; LP: smoother, lower shelf. */
static inline __attribute__((always_inline)) void ocd_knobs(FrostDrive *s,const float *p,unsigned hp_mode)
{
    if(frost_knobs_changed(&s->kc,p,4u)){   /* 9-slot work: knob-derived values */
        float t=p[0]*0.01f,fc;
        s->c[0]=1.0f+(hp_mode?180.0f:120.0f)*t*t;s->c[1]=4.0f*frost_soft_clip(0.02f);
        fc=700.0f*frost_exp2(3.585f*p[1]*0.01f)*(hp_mode?1.0f:0.7f);s->c[2]=frost_onepole(fc);
        s->c[3]=frost_level(p[2]);s->c[4]=hp_mode?0.85f:0.7f;
    }
}
static inline __attribute__((always_inline)) float ocd_step(FrostDrive *s,float x,unsigned hp_mode,float c0,float c1,float c2,float c3,float c4)
{
    float v,m,band;
    v=frost_hp(&s->z[0],x,frost_onepole(90.0f))*c0;
    v=4.0f*frost_soft_clip_aa(&s->z[6],(v+0.08f)*0.25f)-c1;   /* 32d: ADAA1 */
    m=v*(1.0f/0.9f);v=0.9f*(0.6f*frost_hard_clip_aa(&s->z[8],m)+0.4f*frost_soft_clip_aa(&s->z[10],m));
    if(hp_mode){band=frost_hp(&s->z[1],frost_lp(&s->z[2],v,frost_onepole(2000.0f)),frost_onepole(1000.0f));v+=0.5f*band;}
    v=frost_lp(&s->z[3],v,c2);
    v=frost_hp(&s->z[4],v,frost_onepole(20.0f));
    return drive_out(v*c3*c4);
}
/* 9-slot work: one call per block, knob check once (bit-identical to per-sample calls). */
FROST_HOT FROST_NOINLINE FROST_OVL(ocd) void frost_ocd_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostDrive *s=(FrostDrive *)state;unsigned hp_mode=p[3]>0.5f;float c0,c1,c2,c3,c4;(void)p_start;
    ocd_knobs(s,p,hp_mode);c0=s->c[0];c1=s->c[1];c2=s->c[2];c3=s->c[3];c4=s->c[4];
    {float lg=c3;FROST_BASS_LOOP(frost_bass_on(p[4]),&s->z[5],&s->z[5],&s->z[5],x,y,n,OCD_XOVER,0.0f,0.0f,lg,OCD_SIGN,OCD_TRIM,ocd_step(s,h_,hp_mode,c0,c1,c2,c3,c4));}
}
FROST_HOT FROST_NOINLINE FROST_OVL(ocd) float frost_ocd_sample(FrostDrive *s,float x,const float *p)
{float y;frost_ocd_block(s,&x,&y,1u,p,0);return y;}
#include "../../engine/overlay_far_off.h"
/* DS-1-style: transistor booster, op-amp gain stage, silicon diodes HARD
 * clipping to ground, then the passive LP(234 Hz)/HP(3.2 kHz) blend TONE
 * whose middle settings scoop the mids, plus a recovery gain. */
FROST_HOT FROST_CORE FROST_NOINLINE FROST_AUDIO_RAM float frost_ds1_sample(FrostDrive *s,float x,const float *p)
{
    float b,v,lp,hp,tone=p[1]*0.01f;
    b=frost_hp(&s->z[0],x,frost_onepole(100.0f))*4.0f;b=4.5f*frost_soft_clip(b*(1.0f/4.5f));
    if(frost_knobs_changed(&s->kc,p,1u))s->c[0]=frost_taper_log(p[0],1.5f,6.06f);   /* 9-slot work: cached */
    v=b*s->c[0];
    v=4.5f*frost_soft_clip_aa_call(&s->z[8],v*(1.0f/4.5f));   /* 32d: ADAA1 (out of line: LARGE) */
    v=frost_lp(&s->z[1],v,frost_onepole(7200.0f));
    v=0.6f*frost_hard_clip_aa_call(&s->z[6],v*(1.0f/0.6f));
    lp=frost_lp(&s->z[2],v,frost_onepole(234.0f));
    hp=frost_hp(&s->z[3],v,frost_onepole(3200.0f));
    v=2.2f*((1.0f-tone)*lp+tone*hp);
    v=frost_hp(&s->z[4],v,frost_onepole(20.0f));
    return drive_out(v*frost_level(p[2]));
}
#include "../../engine/overlay_far_on.h"
/* RAT-style: LM308 stage whose gain (1+Rdist/560 above 60 Hz, +Rdist/47
 * above 1.5 kHz) is limited by gain-bandwidth (bandwidth ~1 MHz/gain falls as
 * DIST rises), silicon diodes hard clipping to ground, passive RC FILTER
 * (1.5k+100k, 3.3 nF). Frost reverses FILTER so higher = brighter. */
static inline __attribute__((always_inline)) void rat_knobs(FrostDrive *s,const float *p)
{
    if(frost_knobs_changed(&s->kc,p,3u)){   /* 9-slot work: knob-derived values */
        float t=p[0]*0.01f,rd=100e3f*t*t,g,fc,r;
        s->c[0]=rd*(1.0f/560.0f);s->c[1]=rd*(1.0f/47.0f);
        g=1.0f+rd*(1.0f/560.0f)+rd*(1.0f/47.0f);fc=frost_clampf(1e6f/g,300.0f,16000.0f);s->c[2]=frost_onepole(fc);
        r=1.5e3f+100e3f*(1.0f-p[1]*0.01f);fc=frost_clampf(1.0f/(2.0f*FROST_PI*r*3.3e-9f),400.0f,16000.0f);s->c[3]=frost_onepole(fc);
        s->c[4]=frost_level(p[2]);
    }
}
/* CLIP (p[3]) picks the diode stage: 0 STD keeps the original sound bit for
 * bit, 1 TURBO clips later (louder, less squashed) and 2 DIRTY clips much earlier
 * (more squashed, lower). Constants only: no division at run time. */
static inline __attribute__((always_inline)) void rat_clip(const float *p,float *clip,float *inv,float *comp)
{
    if(p[3]<0.5f){*clip=0.55f;*inv=1.0f/0.55f;*comp=1.2f;}
    else if(p[3]<1.5f){*clip=1.45f;*inv=1.0f/1.45f;*comp=0.72f;}
    else{*clip=0.30f;*inv=1.0f/0.30f;*comp=1.65f;}
}
static inline __attribute__((always_inline)) float rat_step(FrostDrive *s,float x,const float *c,float clip,float inv,float comp)
{
    float v;

    v=x+c[0]*frost_hp(&s->z[0],x,frost_onepole(60.0f))+c[1]*frost_hp(&s->z[1],x,frost_onepole(1540.0f));
    v=frost_lp(&s->z[2],v,c[2]);
    v=4.0f*frost_soft_clip_aa(&s->z[6],v*0.25f);          /* 32d: ADAA1 */
    v=clip*frost_hard_clip_aa(&s->z[8],v*inv);
    v=frost_lp(&s->z[3],v,c[3]);
    v=frost_hp(&s->z[4],v,frost_onepole(20.0f));
    return drive_out(comp*v*c[4]);
}
FROST_HOT FROST_NOINLINE FROST_OVL(rat) void frost_rat_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostDrive *s=(FrostDrive *)state;float c[5],clip,inv,comp;(void)p_start;rat_knobs(s,p);
    c[0]=s->c[0];c[1]=s->c[1];c[2]=s->c[2];c[3]=s->c[3];c[4]=s->c[4];
    /* CLIP is not cached (rat_knobs keys on the three knobs): read it here so a
     * mode change takes effect on the next block like the per-sample entry. */
    rat_clip(p,&clip,&inv,&comp);
    {float lg=c[4];FROST_BASS_LOOP(frost_bass_on(p[4]),&s->z[5],&s->z[10],&s->z[11],x,y,n,RAT_XOVER,20.0f,RAT_LPF,lg,RAT_SIGN,RAT_TRIM,rat_step(s,h_,c,clip,inv,comp));}
}
FROST_HOT FROST_NOINLINE FROST_OVL(rat) float frost_rat_sample(FrostDrive *s,float x,const float *p)
{float y;frost_rat_block(s,&x,&y,1u,p,0);return y;}   /* one copy of the step: the module stays under its old size */
/* Distortion+-style: 741 stage whose DIST pot sets both gain (1+1M/(4.7k+R))
 * and the high-pass corner (47 nF), GBW roll-off, germanium diodes clipping to
 * ground, fixed 1 nF high-cut. No tone control by design. */
static inline __attribute__((always_inline)) void distplus_knobs(FrostDrive *s,const float *p)
{
    if(frost_knobs_changed(&s->kc,p,2u)){   /* 9-slot work: knob-derived values */
        float t=p[0]*0.01f,rp=1e6f*(1.0f-t)*(1.0f-t),rt=4.7e3f+rp,g=1.0f+1e6f/rt,fc;
        fc=1.0f/(2.0f*FROST_PI*rt*47e-9f);
        s->c[0]=g-1.0f;s->c[1]=frost_onepole(fc);s->c[2]=frost_onepole(frost_clampf(1e6f/g,2000.0f,16000.0f));s->c[3]=frost_level(p[1]);
    }
}
static inline __attribute__((always_inline)) float distplus_step(FrostDrive *s,float x,const float *c)
{
    float v;

    v=x+c[0]*frost_hp(&s->z[0],x,c[1]);
    v=frost_lp(&s->z[1],v,c[2]);
    v=3.5f*frost_soft_clip_aa(&s->z[6],v*(1.0f/3.5f));      /* 32d: ADAA1 */
    v=0.3f*frost_germanium_clip_aa(&s->z[8],v*(1.0f/0.3f));
    v=frost_lp(&s->z[2],v,frost_onepole(6000.0f));
    v=frost_hp(&s->z[3],v,frost_onepole(20.0f));
    return drive_out(2.5f*v*c[3]);
}
FROST_HOT FROST_NOINLINE FROST_OVL(distplus) void frost_distplus_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostDrive *s=(FrostDrive *)state;float c[4];(void)p_start;distplus_knobs(s,p);
    c[0]=s->c[0];c[1]=s->c[1];c[2]=s->c[2];c[3]=s->c[3];
    {float lg=c[3];FROST_BASS_LOOP(frost_bass_on(p[2]),&s->z[4],&s->z[5],&s->z[10],x,y,n,DISTPLUS_XOVER,20.0f,DISTPLUS_LPF,lg,DISTPLUS_SIGN,DISTPLUS_TRIM,distplus_step(s,h_,c));}
}
FROST_HOT FROST_NOINLINE FROST_OVL(distplus) float frost_distplus_sample(FrostDrive *s,float x,const float *p)
{float y;frost_distplus_block(s,&x,&y,1u,p,0);return y;}   /* INSTR: one copy of the step (bit-identical to the old entry) */
#include "../../engine/overlay_far_off.h"
