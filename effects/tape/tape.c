#include "tape.h"
#include <string.h>
#include "../common/filters.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

void frost_tape_reset(FrostTape *s)
{FrostDelay *r=s->ring;memset(s,0,sizeof(*s));s->ring=r;if(r){r->position=r->valid=0;frost_dr_reset(&r->rate);}}
/* Nine slots (2026-12-01): the echo path runs at 22,050 Hz (frost_dr_*, delay.h): distances
 * in half-rate samples (echoes 0.09 ms late from the resampling), glide, wow and flutter at the
 * same speed in seconds, the 7 kHz and 80 Hz filters mapped; dry and MIX at 44,100 Hz.
 * QUALITY STD (2026-12-10) runs the same echo once every two half-rate samples (11,025 Hz).
 * Flutter at 11.3 (was 12.6 = 9 x the wow's 1.4, which repeated the same wobble every cycle). */
#define TAPE_WOW 1.4f
#define TAPE_FLUTTER 11.3f
/* Knob-derived, once per block. desired: TIME in core samples; w: wow/flutter depth in core
 * samples; a: AGE pole (7 kHz .. 1.5 kHz) at the core rate; hpa: 80 Hz pole; fb: (0.95 F.BACK)
 * / 100; drive, idrive: tape compression and its inverse (no divide per sample). */
typedef struct { float desired,w,a,hpa,fb,drive,idrive,slew,slmax,maxd,wow,flut,ww,wf; unsigned poles; } TapeK;
/* One echo step at the core rate (HQ 22,050 Hz, STD 11,025 Hz): read, filter, record u. */
static inline __attribute__((always_inline)) float tape_echo(FrostTape *s,FrostDelay *m,float u,const TapeK *k)
{
    float diff,read,echo=0.0f;unsigned d,i,j;
    if(!s->distance)s->distance=k->desired;
    diff=k->desired-s->distance;s->distance+=frost_clampf(diff*k->slew,-k->slmax,k->slmax);
    s->phase=frost_phase_advance(s->phase,k->wow);s->flutter=frost_phase_advance(s->flutter,k->flut);
    read=s->distance+k->w*(k->ww*frost_sin01(s->phase)+k->wf*frost_sin01(s->flutter));
    read=frost_clampf(read,1.0f,k->maxd);d=(unsigned)read;
    if(d<=m->valid){float older;
        i=m->position>=d?m->position-d:m->position+FROST_DELAY_PCM-d;j=i?i-1u:FROST_DELAY_PCM-1u;
        echo=frost_unpcm16(m->line.pcm[i]);older=d+1u<=m->valid?frost_unpcm16(m->line.pcm[j]):0.0f;
        echo+=(read-(float)d)*(older-echo);}
    echo=frost_lp(&s->lp[0],echo,k->a);
    if(k->poles)echo=frost_lp(&s->lp[1],echo,k->a);
    echo=frost_hp(&s->hp,echo,k->hpa);
    /* Tape compression belongs to the recording path, including first repeat. */
    {float v=u+k->fb*echo;
        m->line.pcm[m->position]=frost_pcm16(frost_soft_clip(v*k->drive)*k->idrive);}
    if(++m->position==FROST_DELAY_PCM)m->position=0;if(m->valid<FROST_DELAY_PCM)++m->valid;
    return echo;
}
#define TAPE_QPOLE(a) FROST_DR_POLE(FROST_DR_POLE(a))   /* a full-rate pole at quarter rate */
/* 9-slot work: one call per block with the knob-derived values computed once. The per-sample
 * entry is a one-sample block (bit-identical). */
FROST_HOT FROST_NOINLINE FROST_OVL(tape) void frost_tape_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostTape *s=(FrostTape *)state;FrostDelay *m=s->ring;unsigned i;TapeK k;
    const unsigned std=p[7]>0.5f;          /* QUALITY: 0 HQ, 1 STD */
    const float mix=p[2]*0.01f,age=frost_onepole(7000.0f-55.0f*p[4]);
    (void)p_start;
    if(std!=s->q){frost_tape_reset(s);s->q=std;}   /* QUALITY changed: a fresh, empty tape */
    k.fb=0.95f*p[1]*0.01f;k.drive=1.0f+0.04f*p[5];k.idrive=1.0f/k.drive;
    if(!std){
        k.desired=p[0]*22.05f;k.w=0.005f*p[3];k.a=FROST_DR_POLE(age);k.hpa=FROST_DR_POLE(frost_onepole(80.0f));
        k.slew=1.0f/512.0f;k.slmax=2.0f;k.maxd=17640.0f;k.wow=TAPE_WOW;k.flut=TAPE_FLUTTER;k.ww=10.0f;k.wf=1.5f;k.poles=2u;
        for(i=0;i<n;++i){
            float u=0.0f,echo=0.0f,xi=x[i];unsigned odd=frost_dr_in(&m->rate,xi,&u);
            if(odd)echo=tape_echo(s,m,u,&k);
            echo=frost_dr_out(m->rate.a,echo,odd);
            y[i]=xi+(echo-xi)*mix;
        }
        return;
    }
    /* STD: distances, glide and wow in quarter-rate samples (the same milliseconds and Hz). */
    k.desired=p[0]*11.025f;k.w=0.005f*p[3];k.a=TAPE_QPOLE(age);k.hpa=TAPE_QPOLE(frost_onepole(80.0f));
    k.slew=1.0f/256.0f;k.slmax=2.0f;k.maxd=8820.0f;k.wow=2.0f*TAPE_WOW;k.flut=2.0f*TAPE_FLUTTER;k.ww=5.0f;k.wf=0.75f;k.poles=1u;
    {const float ain=FROST_DR_POLE(frost_onepole(3800.0f)),img=FROST_DR_POLE(frost_onepole(5000.0f));
     unsigned ph=s->ph;float za0=s->za[0],za1=s->za[1],uh=s->uh,ol=s->ol,zi=s->zi;
     for(i=0;i<n;++i){
        float u=0.0f,echo=0.0f,xi=x[i];unsigned odd=frost_dr_in(&m->rate,xi,&u);
        if(odd){
            za0+=ain*(u-za0);za1+=ain*(za0-za1);
            if(ph){float o=tape_echo(s,m,0.5f*(uh+za1),&k);echo=0.5f*(ol+o);ol=o;}
            else{echo=ol;uh=za1;}
            ph^=1u;
            zi+=img*(echo-zi);echo=zi;
        }
        echo=frost_dr_out(m->rate.a,echo,odd);
        y[i]=xi+(echo-xi)*mix;
     }
     s->ph=ph;s->za[0]=za0;s->za[1]=za1;s->uh=uh;s->ol=ol;s->zi=zi;}
}
FROST_NOINLINE FROST_OVL(tape) float frost_tape_sample(FrostTape *s,float x,const float *p)
{float y;frost_tape_block(s,&x,&y,1u,p,0);return y;}

#include "../../engine/overlay_far_off.h"
