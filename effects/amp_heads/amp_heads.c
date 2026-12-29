#include "amp_heads.h"
#include <string.h>
#include "../common/filters.h"
#include "../../engine/hot_code.h"

/* Original behavioral parameters, not extracted weights or component values.
 * Deluxe/Twin blackface, AC30 Top Boost, JC clean, 2203 crunch,
 * Rectifier Modern lead, 5150III 6L6 lead are the intended starting voices.
 * The lead voices (UK-800, CALI, BROWN) have their own circuit and values:
 * effects/common/lead_circuit.h and lead_voices.h. */
FROST_XCODE FROST_COLD void frost_amphead_reset(FrostAmpHead *s,unsigned voice)
{
    static const float cfg[4][12] FROST_XRODATA={
        /* HP, inter HP, gain, stage gain, power, bias, sag, mids, low/high, bright, trim */
        {38,  55,  7,1.5f,2.2f,.12f,.40f,.48f,180,1100,.45f,.75f},
        {30,  45,  4,1.2f,1.0f,.05f,.06f,.55f,160,1000,.65f,.85f},
        {65, 100, 10,1.8f,1.8f,.16f,.22f,.75f,250,1500,.85f,.65f},
        {20,  30,  2,1.0f,1.0f,   0,   0,1.0f,160,1800,.30f,1.15f}
    };
    const float *c;
    if(voice>6u)voice=0;
    memset(s,0,sizeof(*s));s->voice=voice;if(voice>3u)return;   /* lead: all rest at zero */
    c=cfg[voice];
    s->input_hp=frost_onepole(c[0]*.5f);s->inter_hp=frost_onepole(c[1]*.5f);
    s->drive=c[2];s->stage_drive=c[3];s->power_drive=c[4];s->bias=c[5];
    s->sag=c[6];s->mid_voice=c[7];s->low_hz=frost_onepole(c[8]*.5f);
    s->high_hz=frost_onepole(c[9]*.5f);s->brightness=c[10];s->trim=c[11];
}

#include "../../engine/overlay_far_on.h"
/* Clean voices: input high-pass and drive, one asymmetric triode-like clip stage at 2x (two nonlinear substeps with
 * linear interpolation and two-pole reduction), the loaded tone network (a compact approximation, not an exact passive
 * RC solver), the power stage with sag, presence/AC30 CUT and the low shelf. */
#include "../common/amp_clip.h"
#include "../common/lead_voices.h"
/* Factored clip(x+b)-clip(b): unlike subtracting nearly equal numerators,
 * the explicit input factor preserves weak signals and exact zero. The
 * saturation branches retain the same biased rails. Denominators are bounded
 * by 108 (or 1 at a rail), so the shared reciprocal cannot overflow. */
FROST_FINLINE FROST_AMP_CLIP_OPT void frost_head_clip2b(float *u,float *v,float bias,float skew,float zero)
{
    float in=*u,x=in+bias,nx,dx,ny,dy,r;
    if(x>3.0f){nx=1.0f-zero;dx=1.0f;}else if(x< -3.0f){nx=-1.0f-zero;dx=1.0f;}
    else{float x2=x*x;nx=in*(27.0f+x2-skew*(x+bias));dx=27.0f+9.0f*x2;}
    in=*v;x=in+bias;
    if(x>3.0f){ny=1.0f-zero;dy=1.0f;}else if(x< -3.0f){ny=-1.0f-zero;dy=1.0f;}
    else{float x2=x*x;ny=in*(27.0f+x2-skew*(x+bias));dy=27.0f+9.0f*x2;}
    r=1.0f/(dx*dy);*u=nx*dy*r;*v=ny*dx*r;
}
/* The block path runs both 2x substeps of a sample side by side, stage by stage. State lives in locals for the whole
 * block. The sample entry uses this same kernel for ramps. */
FROST_FINLINE FROST_AMP_CLIP_OPT void frost_amphead_clean(FrostAmpHead *s,const float *x,float *out,unsigned n,const float *p)
{
    float gain=p[0]*.01f,master=p[5]*.02f,detail=p[4]*.01f;
    float b=p[1]*.01f,m=p[2]*.01f,t=p[3]*.01f;
    float drive=.2f+s->drive*gain*gain,power=(.2f+master*master)*s->power_drive;
    float low=.2f+2.4f*b*b,mid=(.12f+2.0f*m*m)*s->mid_voice,high=.2f+2.4f*t*t;
    float inv_den=1.0f/(.7f+.25f*b+.2f*t),inv_power=1.0f/(.2f+s->power_drive);
    float lt=(low-high)*inv_den,mt=(mid-high)*inv_den,ht=high*inv_den;
    /* CUT blends toward the low-pass without crossing into treble inversion.
     * detail*(2-detail) matches the old default (CUT 50 -> .75). */
    float presence=s->voice==2u?-detail*(2.0f-detail):s->brightness*2.0f*detail;
    float aa=frost_onepole(8000.0f),pc=frost_onepole(1500.0f),bc=frost_onepole(60.0f),dcc=frost_onepole(15.0f);
    float attack=frost_time_ms(20.0f),release=frost_time_ms(180.0f),out_gain=s->trim*master*frost_level(p[6]);
    float ihp=s->input_hp,bias=s->bias;
    float skew=216.0f*bias/(27.0f+9.0f*bias*bias),zero=skew*(27.0f+bias*bias)*(1.0f/216.0f);
    float lo_hz=s->low_hz,hi_hz=s->high_hz,sag=s->sag,h0=s->hp[0];
    float zl=s->low,zm=s->mid,zp=s->presence,zb=s->bass,a0=s->aa[0],a1=s->aa[1],zd=s->dc,env=s->envelope,prev=s->previous;
    float vb[64];unsigned i;
    /* Two passes (2026-12-24): everything before the power stage depends only on the input, so it runs first over the
     * block (u in out[], v in vb[]), then the power stage, whose sag follows the output envelope. At most 64 samples. */
    for(i=0;i<n;++i){
        float in=x[i],u,v,lu,lv,ru,rv,mu,mv;
        u=.5f*(prev+in);v=in;
        h0+=ihp*(u-h0);u-=h0;u*=drive;
        h0+=ihp*(v-h0);v-=h0;v*=drive;
        frost_head_clip2b(&u,&v,bias,skew,zero);
        zl+=lo_hz*(u-zl);lu=zl;ru=u-lu;zm+=hi_hz*(ru-zm);mu=zm;
        zl+=lo_hz*(v-zl);lv=zl;rv=v-lv;zm+=hi_hz*(rv-zm);mv=zm;
        out[i]=u*ht+lu*lt+mu*mt;
        vb[i]=v*ht+lv*lt+mv*mt;
        prev=in;
    }
    for(i=0;i<n;++i){
        float u=out[i],v=vb[i],c,w,den=1.0f+sag*env;
        /* Presence, bass and reduction are linear: normalize once after reduction. */
        frost_amp_clip2_sag(&u,&v,power,den);
        zp+=pc*(u-zp);u+=(u-zp)*presence;zb+=bc*(u-zb);u+=.05f*zb;a0+=aa*(u-a0);a1+=aa*(a0-a1);w=a1;
        zp+=pc*(v-zp);v+=(v-zp)*presence;zb+=bc*(v-zb);v+=.05f*zb;a0+=aa*(v-a0);a1+=aa*(a0-a1);w+=a1;
        w*=.5f*inv_power;
        c=frost_absf(w);env+=(c-env)*(c>env?attack:release);
        zd+=dcc*(w-zd);out[i]=(w-zd)*out_gain;
    }
    s->hp[0]=h0;s->low=zl;s->mid=zm;s->presence=zp;s->bass=zb;s->aa[0]=a0;s->aa[1]=a1;s->dc=zd;s->envelope=env;s->previous=prev;
}
static const FrostLeadVoice frost_lead_voice[3]={FROST_LEAD_UK800,FROST_LEAD_CALI,FROST_LEAD_BROWN};
#ifdef FROST_OVERLAYS
/* Clean and lead in their own modules (2026-12-17): ampheads (US-DLX, US-DBL, CHIME, JAZZ) and ampleads
 * (UK-800, CALI, BROWN), so a chain with a clean amp copies
 * about 1.5 KB instead of 4.4 KB. The engine has one amp block pointer (frost_amphead_block_kernel, VARS
 * code): the planner points it at the clean block when ampheads is loaded, else at the lead block; each
 * block hands a voice of the other kind to the other module's loaded copy (frost_ovl_block), so a chain
 * with both kinds runs each through its own module. Same arithmetic, same output. */
extern FrostBlockFn frost_ovl_block[];
static inline __attribute__((always_inline)) void frost_amphead_other(unsigned type,void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start)
{FrostBlockFn f=frost_ovl_block[type];volatile float *o=out;unsigned i;if(f)f(state,x,out,n,p,p_start);else for(i=0;i<n;++i)o[i]=0.0f;}   /* volatile: no memset call (a relative branch out of the pool copy) */
/* One hand-over per module (a call out of a module must not leave its pool copy). */
FROST_NOINLINE FROST_OVL(ampheads) static void frost_amphead_to_lead(void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start)
{frost_amphead_other(49u,state,x,out,n,p,p_start);}   /* FROST_JCM800: ampleads */
FROST_NOINLINE FROST_OVL(ampleads) static void frost_amphead_to_clean(void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start)
{frost_amphead_other(45u,state,x,out,n,p,p_start);}   /* FROST_DELUXE: ampheads */
/* The hand-over is a call of its own and the clean block is built without tree-PRE: alone in its function the clean loop otherwise
 * kept more on the stack than in the old shared block (ARM, 64 samples: 12,207 instructions shared, 12,317
 * split, 12,126 now; lead 28,284 -> 28,068; same arithmetic, output bit for bit as before). */
FROST_NOINLINE FROST_OVL_SECTION(ampheads) __attribute__((optimize("fp-contract=off","no-tree-pre"))) void frost_amphead_block(void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start)
{
    FrostAmpHead *s=(FrostAmpHead *)state;
    if(n>64u){frost_amphead_block(state,x,out,64u,p,p_start);frost_amphead_block(state,x+64,out+64,n-64u,p,p_start);return;}   /* two-pass run: 64 at a time */
    if(s->voice<4u){frost_amphead_clean(s,x,out,n,p);return;}
    frost_amphead_to_lead(state,x,out,n,p,p_start);
}
FROST_NOINLINE FROST_OVL_SECTION(ampleads) FROST_AMP_CLIP_OPT void frost_amplead_block(void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start)
{
    FrostAmpHead *s=(FrostAmpHead *)state;
    if(n>64u){frost_amplead_block(state,x,out,64u,p,p_start);frost_amplead_block(state,x+64,out+64,n-64u,p,p_start);return;}   /* two-pass run: 64 at a time */
    if(s->voice<4u){frost_amphead_to_clean(state,x,out,n,p,p_start);return;}
    frost_lead_run(&s->lead,&frost_lead_voice[s->voice-4u],x,out,n,p);
}
/* The per-sample entries (knob ramps, CUT policy) are the block kernels with one
 * sample, so both paths produce identical output by construction. */
FROST_NOINLINE FROST_OVL(ampheads) float frost_amphead_sample(FrostAmpHead *s,float x,const float *p)
{float y;frost_amphead_block(s,&x,&y,1u,p,0);return y;}
FROST_NOINLINE FROST_OVL(ampleads) float frost_amplead_sample(FrostAmpHead *s,float x,const float *p)
{float y;frost_amplead_block(s,&x,&y,1u,p,0);return y;}
#else
FROST_NOINLINE FROST_OVL_SECTION(ampheads) FROST_AMP_CLIP_OPT void frost_amphead_block(void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start)
{
    FrostAmpHead *s=(FrostAmpHead *)state;
    if(n>64u){frost_amphead_block(state,x,out,64u,p,p_start);frost_amphead_block(state,x+64,out+64,n-64u,p,p_start);return;}   /* two-pass run: 64 at a time */
    if(s->voice>=4u)frost_lead_run(&s->lead,&frost_lead_voice[s->voice-4u],x,out,n,p);else frost_amphead_clean(s,x,out,n,p);
}
/* The per-sample entry (knob ramps, CUT policy) is the block kernel with one
 * sample, so both paths produce identical output by construction. */
FROST_NOINLINE FROST_OVL(ampheads) float frost_amphead_sample(FrostAmpHead *s,float x,const float *p)
{float y;frost_amphead_block(s,&x,&y,1u,p,0);return y;}
#endif
#if defined(FROST_OVERLAYS) && defined(__arm__) && defined(GP5_FIRMWARE)
/* Layout gap (2026-12-08): lead ADAA made this module 1,800 bytes larger; the
 * gap after its end (.ovl_gap.ampheads: not part of the module, not copied into
 * the pool) makes the shift of every later dsp-data module 2,048 bytes, a
 * multiple of 512, so their alignment is the same as before.
 * 2026-12-17: the lead voices moved to ampleads (module 4,436 -> 1,596 bytes); the gap
 * grows by the 2,840 bytes, so every later module keeps its address (ampleads is last).
 * 2026-12-29: 84 more, the bytes this module lost with the old lead code. */
__attribute__((section(".ovl_gap.ampheads"),used,noinline,naked)) void frost_amphead_layout_gap(void){ __asm__ volatile(".space 3172"); }   /* never called */
/* 2026-12-29: with lead_circuit.h this module is 912 bytes larger. The gap makes the shift of the modules after it
 * 1,024 bytes, a multiple of 512, so their alignment is the same as before. Never copied into LARGE. */
__attribute__((section(".ovl_gap.ampleads"),used,noinline,naked))
void frost_amplead_layout_gap(void){__asm__ volatile(".space 296");}
#endif
#include "../../engine/overlay_far_off.h"

#ifdef FROST_OVERLAYS
FrostBlockFn frost_amphead_block_kernel=0;
#else
FrostBlockFn frost_amphead_block_kernel=frost_amphead_block;
#endif
