#ifndef FROST_LEAD_CIRCUIT_H
#define FROST_LEAD_CIRCUIT_H
/* High-gain amp circuit shared by UK-800, CALI, BROWN (effects/amp_heads) and SL-100's LEAD (effects/sl100).
 * 48 kHz, float, no tables, no workspace. The values of each amp are in lead_voices.h; at the centre of the knobs they
 * play one measured setting, elsewhere the knobs act like those of an amp of the kind.
 *
 *   high-pass, bright shelf, mid bell -> [2x: clip 1, GAIN, coupling filters, clip 2, mid bell, coupling filters with a
 *   capacitor that charges when the grid conducts, clip 3, coupling filters, MASTER, power clip with supply sag, low-pass], high-pass
 *   -> six fixed equalizer bands -> BASS, MID, TREBLE, PRESENCE -> LEVEL
 *
 * Clip: a parabola from zero to the rail on each side, with a bias. Each 2x step plays the mean of the curve between the
 * previous and the current input, which lowers aliasing. Simpson's rule gives it with no divide, exactly while the step
 * stays on one parabola. Clip 3 takes the steps over FROST_LEAD_STEP from the antiderivative instead: 6 to 24 dB less
 * fold-back; the other three measured the same either way. */
#include <stdint.h>
#include "filters.h"
#include "amp_clip.h"
#define FROST_LEAD_BANDS 6
#define FROST_LEAD_DOWN 0.170639f,0.34127799f,0.170639f,-0.54129581f,0.2238518f   /* 17 kHz low-pass at 96 kHz */
typedef struct {
    float hp1,bright[2],mid[2],prev,last[3],out_hp,hp2,lp2,mid2[2],hp3,lp3,load,hp4,lp4,env,down[2],band[4];
    uint32_t voice;                    /* word 26, where FrostAmpHead and FrostSl100 keep theirs */
    float band2[8],tone[3];
} FrostLead;
typedef char FrostLeadSize[(sizeof(FrostLead)==152u)?1:-1];
typedef struct {float bias,top,curve,low,low_curve;} FrostLeadClip;   /* the curve ends at top and at low (below zero); curve=1/(2 top) */
typedef struct {
    float hp1,bright[5],mid[5],gain1,hp2,lp2,gain2,mid2[5],hp3,lp3,gain3,load,load_drop,hp4,lp4,gain4,sag,env,trim;
    FrostLeadClip clip[3];
    float band[FROST_LEAD_BANDS][5];
    float centre[4];                   /* 1/knob where GAIN, BASS, MID, TREBLE play the measured setting */
    /* GAIN taper of a voice measured at two gains (gain_tab[10] > 0; else the law in frost_lead_run): clip 2's gain,
     * the output correction and the bright shelf of the low setting, against GAIN in steps of ten. */
    float gain_tab[11],level_tab[11],bright_lo[5];
} FrostLeadVoice;
FROST_FINLINE FROST_AMP_CLIP_OPT float frost_lead_curve(const FrostLeadClip *c,float x)
{
    if(x>=0.0f)return x>=c->top?.5f*c->top:x*(1.0f-x*c->curve);
    return x<=c->low?.5f*c->low:x*(1.0f-x*c->low_curve);
}
#define FROST_LEAD_STEP 2.0f
/* Six times the antiderivative of the curve. */
FROST_FINLINE FROST_AMP_CLIP_OPT float frost_lead_area(const FrostLeadClip *c,float x)
{
    float e=x>=0.0f?c->top:c->low,k=x>=0.0f?c->curve:c->low_curve;
    return __builtin_fabsf(x)>=__builtin_fabsf(e)?e*(3.0f*x-e):x*x*(3.0f-2.0f*x*k);
}
/* The power clip: the same curve with rails at +-1 and no bias. */
FROST_FINLINE FROST_AMP_CLIP_OPT float frost_lead_power(float x)
{float a=__builtin_fabsf(x);return a<2.0f?x*(1.0f-.25f*a):x>0.0f?1.0f:-1.0f;}
/* p: the previous input (bias included), fp: the curve there; exact: large steps from the antiderivative. */
FROST_FINLINE FROST_AMP_CLIP_OPT float frost_lead_clip(const FrostLeadClip *c,float u,float *p,float *fp,unsigned exact)
{
    float q=*p,d=u-q,f=frost_lead_curve(c,u),y;   /* returns six times the mean: the gains divide by it */
    if(!exact || __builtin_fabsf(d)<FROST_LEAD_STEP)y=*fp+f+4.0f*frost_lead_curve(c,.5f*(u+q));
    else if(f==*fp)y=6.0f*f;
    else y=(frost_lead_area(c,u)-frost_lead_area(c,q))/d;
    *p=u;*fp=f;return y;
}
FROST_FINLINE FROST_AMP_CLIP_OPT float frost_lead_power_clip(float u,float *p,float *fp)
{
    float f=frost_lead_power(u),y=*fp+f+4.0f*frost_lead_power(.5f*(u+*p));
    *p=u;*fp=f;return y;
}
FROST_FINLINE FROST_AMP_CLIP_OPT float frost_lead_biquad(const float *c,float *z,float x)
{float y=c[0]*x+z[0];z[0]=c[1]*x-c[3]*y+z[1];z[1]=c[2]*x-c[4]*y;return y;}
/* k: GAIN, BASS, MID, TREBLE, PRESENCE, MASTER, LEVEL, 0..100. At most 64 samples; x and out may be the same. */
FROST_FINLINE FROST_AMP_CLIP_OPT void frost_lead_run(FrostLead *s,const FrostLeadVoice *v,const float *x,float *out,unsigned n,const float *k)
{
    static const float down[5]={FROST_LEAD_DOWN};
    float vb[64],g=k[0]*v->centre[0],master=k[5]*.02f,pre=.25f+.75f*master;
    float gain2=v->gain2*(g<1.0f?.02f+.98f*g*g*g:2.0f*g-1.0f),gain4=v->gain4*pre,level=v->trim*master*frost_level(k[6])/pre;
    unsigned i,j;float br[5];
    for(j=0;j<5u;++j)br[j]=v->bright[j];
    if(v->gain_tab[10]>0.0f){
        float t=k[0]*.1f,w=(k[0]-20.0f)*(1.0f/60.0f);unsigned a;
        t=t<0.0f?0.0f:t>10.0f?10.0f:t;a=(unsigned)t;if(a>9u)a=9u;t-=(float)a;
        gain2=v->gain_tab[a]+t*(v->gain_tab[a+1u]-v->gain_tab[a]);level*=v->level_tab[a]+t*(v->level_tab[a+1u]-v->level_tab[a]);
        w=w<0.0f?0.0f:w>1.0f?1.0f:w;
        for(j=0;j<5u;++j)br[j]=v->bright_lo[j]+w*(v->bright[j]-v->bright_lo[j]);
    }
    {float h=s->hp1,b[2]={s->bright[0],s->bright[1]},m[2]={s->mid[0],s->mid[1]};
        for(i=0;i<n;++i){float y=x[i];h+=v->hp1*(y-h);y-=h;y=frost_lead_biquad(br,b,y);out[i]=v->gain1*frost_lead_biquad(v->mid,m,y);}
        s->hp1=h;s->bright[0]=b[0];s->bright[1]=b[1];s->mid[0]=m[0];s->mid[1]=m[1];}
    {   /* clip 1, GAIN and its coupling filters */
        const FrostLeadClip c=v->clip[0];
        float b=c.bias,prev=s->prev,p=prev+b,f=frost_lead_curve(&c,p),b0=b,f0=frost_lead_curve(&c,b),c0=frost_lead_clip(&c,b,&b0,&f0,0u),h=s->hp2,l=s->lp2;
        for(i=0;i<n;++i){
            float in=out[i],y;
            y=frost_lead_clip(&c,.5f*(prev+in)+b,&p,&f,0u)-c0;h+=v->hp2*(y-h);l+=v->lp2*(gain2*(y-h)-l);out[i]=l;
            y=frost_lead_clip(&c,in+b,&p,&f,0u)-c0;h+=v->hp2*(y-h);l+=v->lp2*(gain2*(y-h)-l);vb[i]=l;
            prev=in;
        }
        s->prev=prev;s->hp2=h;s->lp2=l;
    }
    {   /* clip 2, mid bell */
        const FrostLeadClip c=v->clip[1];
        float b=c.bias,p=s->last[0]+b,f=frost_lead_curve(&c,p),b0=b,f0=frost_lead_curve(&c,b),c0=frost_lead_clip(&c,b,&b0,&f0,0u),z[2]={s->mid2[0],s->mid2[1]};
        for(i=0;i<n;++i){
            out[i]=frost_lead_biquad(v->mid2,z,frost_lead_clip(&c,out[i]+b,&p,&f,0u)-c0);
            vb[i]=frost_lead_biquad(v->mid2,z,frost_lead_clip(&c,vb[i]+b,&p,&f,0u)-c0);
        }
        s->last[0]=p-b;s->mid2[0]=z[0];s->mid2[1]=z[1];
    }
    {   /* coupling filters with the charging capacitor, clip 3 */
        const FrostLeadClip c=v->clip[2];
        float b=c.bias,p=s->last[1]+b,f=frost_lead_curve(&c,p),b0=b,f0=frost_lead_curve(&c,b),c0=frost_lead_clip(&c,b,&b0,&f0,0u),h=s->hp3,l=s->lp3,q=s->load;
        for(i=0;i<n;++i)for(j=0;j<2u;++j){
            float *io=j?&vb[i]:&out[i],y=*io,t,over;
            h+=v->hp3*(y-h);l+=v->lp3*(v->gain3*(y-h)-l);t=l-q;over=t-1.0f;
            q-=v->load_drop*q;if(over>0.0f)q+=v->load*(over<20.0f?over:20.0f);
            *io=frost_lead_clip(&c,t+b,&p,&f,1u)-c0;
        }
        s->hp3=h;s->lp3=l;s->last[1]=p-b;s->load=q;
    }
    {   /* power stage and its sag, then down to 48 kHz */
        const float ko=frost_onepole(60.0f);
        float o=s->out_hp,h=s->hp4,l=s->lp4,p=s->last[2],f=frost_lead_power(p),env=s->env,z[2]={s->down[0],s->down[1]};
        for(i=0;i<n;++i){
            float den=1.0f+v->sag*env,id=(1.0f/6.0f)/den,u=out[i],w=vb[i],y;
            h+=v->hp4*(u-h);l+=v->lp4*(gain4*(u-h)-l);y=frost_lead_power_clip(l*den,&p,&f)*id;env+=v->env*(__builtin_fabsf(y)-env);
            (void)frost_lead_biquad(down,z,y);
            h+=v->hp4*(w-h);l+=v->lp4*(gain4*(w-h)-l);y=frost_lead_power_clip(l*den,&p,&f)*id;env+=v->env*(__builtin_fabsf(y)-env);
            y=frost_lead_biquad(down,z,y);o+=ko*(y-o);out[i]=y-o;   /* no DC or rumble for the bands to raise */
        }
        s->out_hp=o;s->hp4=h;s->lp4=l;s->last[2]=p;s->env=env;s->down[0]=z[0];s->down[1]=z[1];
    }
    for(j=0;j<FROST_LEAD_BANDS;++j){
        float *z=j<2u?&s->band[2u*j]:&s->band2[2u*j-4u],a[2]={z[0],z[1]};const float *c=v->band[j];
        for(i=0;i<n;++i)out[i]=frost_lead_biquad(c,a,out[i]);
        z[0]=a[0];z[1]=a[1];
    }
    {   /* tone: one-pole splits at 200 Hz and 2 kHz, PRESENCE above 3 kHz; flat at the centre. The chain stops at +-16, so the output
         * stays within +-8 with every knob up. */
        float qb=k[1]*v->centre[1],qm=k[2]*v->centre[2],qt=k[3]*v->centre[3],pr=k[4]*.02f-1.0f;
        float gb=.75f*(qb*qb-1.0f),gm=.75f*(qm*qm-1.0f),gt=.75f*(qt*qt-1.0f),a=s->tone[0],b=s->tone[1],h=s->tone[2];
        const float ka=frost_onepole(200.0f),kb=frost_onepole(2000.0f),kh=frost_onepole(3000.0f);
        pr*=pr<0.0f?.8f:1.4f;
        for(i=0;i<n;++i){float y=out[i];a+=ka*(y-a);b+=kb*(y-b);y+=gb*a+gm*(b-a)+gt*(y-b);h+=kh*(y-h);y=(y+pr*(y-h))*level;out[i]=y>8.0f?8.0f:y<-8.0f?-8.0f:y;}
        s->tone[0]=a;s->tone[1]=b;s->tone[2]=h;
    }
}
#endif
