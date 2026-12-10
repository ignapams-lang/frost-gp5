/* Compact alternate backend. Original legacy helpers/callers remain intact. */
#include "reverbs16.h"
#include <stddef.h>
#include <stdint.h>
#include "../common/frost_dsp.h"
#include "../../engine/hot_code.h"
#include "../reverb/voicing.h"
/* ---------------- RV-6-style family --------------------------------------
 * Four-line feedback delay network with a Householder (orthogonal) mixing
 * matrix, per-line damping and per-line gains set from a target RT60
 * (g = 10^(-3 L / (fs RT))), preceded by Schroeder allpass diffusers.
 * ROOM: short lines, 0.3..2 s. HALL: longest lines, 1..8 s. PLATE: four
 * dense diffusers, brighter damping, 0.7..5 s. MOD: hall lines with two
 * slowly modulated read taps (chorused tail). SHIMMER (2026-12-09, voiced like
 * the SHIMMER effect, effects/shimmer): the hall network at half rate with an
 * octave inside it. The network's output goes into a 93 ms pitch line read by
 * two grains at twice the write rate (an exact octave) with equal-power
 * windows; the octave is low-cut at 300 Hz, smeared by two allpass diffusers,
 * fed back into the network under 1.1 kHz (so the tail climbs octave by
 * octave from inside the reverb, and stops around the second octave) and heard
 * directly only as a quiet halo (TONE sets its top, 3..9 kHz); the plain tail
 * stays the body. TIME sets the decay and how much octave climbs. The float
 * legacy copy is unchanged.
 * E.LEVEL is the effect level (direct sound stays at unity); TONE damping
 * 1.5..12 kHz, higher = brighter; TIME sets RT60 within the mode range. */
/* SHIMMER octave: the pitch line (words at 11,025 Hz, power of two: every index is one mask),
 * then two allpass diffusers (half-rate samples, primes). */
#define R16_SHIM_GRAIN 2048u
#define R16_SHIM_D1 211u
#define R16_SHIM_D2 331u
/* Voicing, tuned 2026-12-09 against the SHIMMER effect on the same guitar chord (host
 * renders, local-build/space-shimmer-20261209): shr = the shimmer amount, MIN at TIME 0 up to 1
 * at TIME 100; the octave fed back FB*shr under FEED_HZ (two poles), heard directly AIR*shr,
 * the plain tail turned down by BODY*shr; TONE_F scales the network's damping (TONE). Octave
 * share of the tail (energy above 400 Hz) at 1/2/4 s, TIME 60: 39/66/67 % (old mode 84/95/90 %,
 * the SHIMMER effect at SHIMMER 100 8/34/83 %); centroid about 0.8 kHz (old 1.1..1.4 kHz).
 * The 4-line network is too sparse to let the octave build as slowly as the SHIMMER effect's
 * plate does. Loudness while playing within 1 dB of the old mode at TONE 50; TIME 100 TONE 100
 * is about 4 dB louder and still decays about 7 dB/s. Darker damping (TONE_F 0.5..0.6) stops the
 * climb altogether; a higher FEED_HZ or FB climbs on past 2 kHz (glassy, thin). */
#ifndef R16_SHIM_TONE
#define R16_SHIM_TONE 1.0f
#endif
#ifndef R16_SHIM_FEED_HZ
#define R16_SHIM_FEED_HZ 1100.0f
#endif
#ifndef R16_SHIM_MIN
#define R16_SHIM_MIN 0.6f
#endif
#ifndef R16_SHIM_FB
#define R16_SHIM_FB 0.7f
#endif
#ifndef R16_SHIM_AIR
#define R16_SHIM_AIR 0.05f
#endif
#ifndef R16_SHIM_BODY
#define R16_SHIM_BODY 0.25f
#endif
#define R16_HPOLE(a) (1.0f-(1.0f-(a))*(1.0f-(a)))   /* a full-rate pole over two samples */
typedef struct { unsigned short fdn[4],ap[4],pitch; float rt_min,rt_log2,ap_gain,tone,mod; } Rv6Mode16;
const Rv6Mode16 rv6_modes16[FROST_RV6_MODES]={
    {{293,401,499,587},{113,157,0,0},0,0.3f,2.737f,0.6f,0.8f,0.0f},
    {{1009,1151,1291,1373},{149,211,0,0},0,1.0f,3.0f,0.6f,1.0f,0.0f},
    {{659,773,887,1013},{89,127,163,211},0,0.7f,2.837f,0.7f,1.5f,0.0f},
    {{1009,1151,1291,1373},{149,211,0,0},0,1.0f,3.0f,0.6f,1.0f,6.0f},
    {{503,577,647,683},{73,107,0,0},R16_SHIM_GRAIN,2.0f,2.322f,0.6f,R16_SHIM_TONE,0.0f}};   /* SHIMMER: the half-rate lines are its partition, then the pitch line and two diffusers */
/* Nine slots (2026-12-01): ROOM, HALL, PLATE and MOD run the wet network at 22,050 Hz
 * (frost_16_rv6_block -> r16_rv6_half): the input is low-passed (0.25/0.5/0.25) and
 * halved, every line is about half as long (primes near fdn/2, ap/2: same delay in
 * seconds), every coefficient is set for the half rate, and the wet output is linearly
 * interpolated back to 44,100 Hz and mixed with the untouched dry signal. About half the
 * cost; the tail loses the octave above ~10 kHz. SHIMMER (2026-12-09) runs at half rate too:
 * its table entry already holds the half-rate lines, so the partition has room for the octave. */
#ifndef FROST_RV6_PLATE_HALF_TONE
#define FROST_RV6_PLATE_HALF_TONE 1.0f   /* 0.7 and 0.5 tried: the whole tail decayed faster (2026-12-01) */
#endif
typedef struct { unsigned short fdn[4],ap[4]; float tone,rt; } Rv6Half16;   /* tone: TONE cutoff factor, rt: decay-time factor at the half rate */
const Rv6Half16 rv6_half16[FROST_RV6_MODES]={
    {{149,199,251,293},{59,79,0,0},1.0f,1.0f},
    {{503,577,647,683},{73,107,0,0},1.0f,1.0f},
    {{331,389,443,509},{43,61,83,107},FROST_RV6_PLATE_HALF_TONE,1.04f},   /* rt: half rate decays lows ~8% faster, mids right; 1.04 splits it */
    {{503,577,647,683},{73,107,0,0},1.0f,1.0f},
    {{503,577,647,683},{73,107,0,0},1.0f,1.0f}};
typedef char R16ShimFits[(503u+577u+647u+683u+73u+107u+R16_SHIM_GRAIN+R16_SHIM_D1+R16_SHIM_D2<=FROST_REVERB_SAMPLES)?1:-1];
typedef char R16ShimGrainPow2[(R16_SHIM_GRAIN&(R16_SHIM_GRAIN-1u))?-1:1];
unsigned frost_16_rv6_mode_samples(unsigned mode)
{
    unsigned i,n=0;if(mode>=FROST_RV6_MODES)return 0;
    for(i=0;i<4;++i)n+=rv6_modes16[mode].fdn[i]+rv6_modes16[mode].ap[i];
    return n+(rv6_modes16[mode].pitch?rv6_modes16[mode].pitch+R16_SHIM_D1+R16_SHIM_D2:0u);
}
void r16_model_clear(FrostReverbModelState *m)
{/* Reverse traversal also prevents GCC from merging this helper with the
   * frozen boot-region model_clear (its original callers must stay intact). */
 unsigned i;for(i=FROST_REVERB_MODEL_LINES;i;){--i;m->position[i]=m->valid[i]=0;}
 for(i=32;i;)m->z[--i]=0.0f;m->index=0;}
void frost_16_rv6_reset(FrostReverbModel16 *s){if(s->ws){r16_model_clear(&s->ws->model);s->ws->model.mode=255u;for(unsigned i=0;i<12;++i)s->ws->error[i]=0.0f;}}
#if !(defined(__arm__) && defined(GP5_FIRMWARE))   /* 32e: only the host references use these */
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA FROST_NOINLINE float r16_line_read(const FrostReverb16 *w,unsigned line,unsigned offset,unsigned length,unsigned delay)
{
    const FrostReverbModelState *m=&w->model;unsigned pos=m->position[line];
    if(delay>m->valid[line] || !delay)return 0.0f;
    return frost_rv16f_get(w->samples[offset+(pos>=delay?pos-delay:pos+length-delay)]);
}
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA FROST_NOINLINE void r16_line_write(FrostReverb16 *w,unsigned line,unsigned offset,unsigned length,float v)
{
    FrostReverbModelState *m=&w->model;
    w->samples[offset+m->position[line]]=line==8u?frost_reverb16_quantize_fast(frost_rail(v,8.0f),4096.0f,&w->error[line])   /* SHIMMER pitch: linear */
                                                 :frost_rv16f_put(frost_rail(v,8.0f),&w->error[line]);
    if(++m->position[line]==length)m->position[line]=0;
    if(m->valid[line]<length)++m->valid[line];
}
#endif
/* Always inlined (never emitted out of line: no new boot-region code). */
#define R16_FINLINE static inline __attribute__((always_inline))
/* SHIMMER's octave. The pitch line is written at a quarter of the rate (one pair mean every
 * second network sample, index k>>1) and read at the network rate, one word per sample: played
 * back twice as fast, an exact octave with no interpolation, and band-limited by the line
 * (under 5.5 kHz in, so the octave stays under 11 kHz). k = 0..2 GRAIN-1 counts network
 * samples. Grain A reads word k and grain B word k + GRAIN/2 (masked): each lasts 2 GRAIN
 * network samples (186 ms, the SHIMMER effect's grain) and jumps back a whole line exactly
 * where its window is zero. Equal-power parabolic windows (wa^2 + wb^2 ~ 1: the two grains
 * are mostly uncorrelated), as the SHIMMER effect's. The octave lands on 2 f0 to within
 * +/- 2.7 Hz (the restarts' phase steps; the SHIMMER effect's STD grains the same). The
 * line holds linear Q12. */
R16_FINLINE float r16_shim_grains(const int16_t *b,unsigned k)
{
    const unsigned G=R16_SHIM_GRAIN;unsigned ra=k&(G-1u),rb=(k+G/2u)&(G-1u);
    float x=(float)(k<G?k:2u*G-k)*(1.0f/(float)G);
    return x*(1.8284f-0.8284f*x)*frost_reverb16_load(b[ra],1.0f/4096.0f)+(1.0f-x)*(1.0f+0.8284f*x)*frost_reverb16_load(b[rb],1.0f/4096.0f);
}
/* 27b: no fused multiply-add contraction in the target RV-6 code, so the
 * target evaluates exactly the IEEE single-precision operations written here
 * (as the host does). The host test proves the block/steady paths bitwise
 * equal to the per-sample reference under these rules. Versus 26b (whose
 * compiler fused some products) RV-6 output differs only by rounding. */
#if defined(__arm__) && defined(GP5_FIRMWARE) && defined(__GNUC__)
#pragma GCC push_options
#pragma GCC optimize("fp-contract=off")
#endif
/* 27b: one RV-6 body for both forms. frost_16_rv6_block(s,x,out,n,p) produces,
 * bit for bit, what n successive per-sample calls with the same p produce (the
 * original per-sample implementation is kept as a host-only reference and
 * compared bitwise by the tests). Mode/TIME caches can only change on a block's
 * first sample because p is constant, so they are handled once; tone and HP
 * coefficients are pure functions of constants and are hoisted.
 * Validity counters are replaced by zero-filling the mode's memory whenever the
 * model is cleared (reset or mode change): a read of a never-written slot then
 * returns the same +0.0f the counter check returned (no RV-6 read uses delay 0
 * or a delay beyond its line), so outputs are identical. */
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA float r16_rv6_get(const int16_t *b,unsigned pos,unsigned length,unsigned delay)
{if(!delay)return 0.0f;return frost_rv16f_get(b[pos>=delay?pos-delay:pos+length-delay]);}
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA FROST_NOINLINE FROST_COLD float r16_rv6_get_frac(const int16_t *b,unsigned pos,unsigned length,float delay)
{
    unsigned d=(unsigned)delay;float f=delay-(float)d,a=r16_rv6_get(b,pos,length,d);
    return a+f*(r16_rv6_get(b,pos,length,d+1u)-a);
}
/* MOD chorused read tap (out of line). */
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA FROST_NOINLINE FROST_COLD float r16_rv6_mod_read(const int16_t *b,unsigned pos,unsigned length,float mod,float phase)
{return r16_rv6_get_frac(b,pos,length,(float)length-1.0f-mod*(1.0f+frost_sin01(phase)));}
/* Steady body for every mode (32b SHIMMER grains, 32f MOD chorused taps).
 * ROOM/HALL/PLATE (no modulated or pitch taps): every line is read exactly at
 * its length, i.e. at the slot about to be written, so each sample reads and
 * then writes the same slot of each line, as the per-sample reference does.
 * 28a: the block is cut into stretches in which no line wraps; inside a
 * stretch every line is a plain array indexed by k (no wrap tests, no copies).
 * Same arithmetic, same order, same railed stores: bit-identical. */
/* Bit-exact frost_rail(v,8.0f) on the IEEE bits: |v|>8 (finite or infinite)
 * becomes +/-8 with v's sign; NaN, +/-0 and |v|<=8 pass unchanged. Integer
 * compares avoid the FPU compare/status transfers of the float form. */
R16_FINLINE uint32_t r16_rv6_rail_bits(uint32_t u)
{uint32_t a=u&0x7fffffffu;if(a>0x41000000u && a<=0x7f800000u)u=(u&0x80000000u)|0x41000000u;return u;}
typedef union { float f; uint32_t u; } Rv6Bits16;
R16_FINLINE float r16_rv6_rail(float v)
{Rv6Bits16 w;w.f=v;w.u=r16_rv6_rail_bits(w.u);return w.f;}
FROST_HOT FROST_CORE FROST_NOINLINE FROST_DSP_RAM_NOFMA FROST_COLD void r16_rv6_steady(int16_t *samples,const unsigned *offs,const unsigned *len,unsigned lines,
                                               unsigned *pos,float *z,float *error,float a,float ap_gain,float hp60,float lvl,
                                               const float *x,float *out,unsigned count,const float *sk,float mod,
                                               float send_a,float bass_a,float rate)
{
    float l0=z[0],l1=z[1],l2=z[2],l3=z[3],g0=z[4],g1=z[5],g2=z[6],g3=z[7],h=z[15],fb=z[12];
    int16_t *ap[4];unsigned base,n,i,k,nap=lines-4u;
    for(base=0;base<count;base+=n){
        int16_t *f0,*f1,*f2,*f3,*d1=samples+offs[9]+pos[9],*d2=samples+offs[10]+pos[10];const float *xs=x+base;float *os=out+base;
        n=count-base;
        for(i=0;i<lines;++i)if(len[i]-pos[i]<n)n=len[i]-pos[i];   /* >=1: pos<len */
        if(sk)for(i=8u;i<11u;++i)if(len[i]-pos[i]<n)n=len[i]-pos[i];   /* SHIMMER: pitch line, diffusers */
        f0=samples+offs[0]+pos[0];f1=samples+offs[1]+pos[1];
        f2=samples+offs[2]+pos[2];f3=samples+offs[3]+pos[3];
        for(i=0;i<nap;++i)ap[i]=samples+offs[4+i]+pos[4+i];
        for(k=0;k<n;++k){
            float in=0.35f*xs[k]+fb,r0,r1,r2,r3,sum,wet;
            in=frost_hp(&z[17],frost_hp(&z[16],in,send_a),send_a);   /* frost_reverb_send at this rate */
            for(i=0;i<nap;++i){float d=frost_rv16f_get(ap[i][k]),y=d-ap_gain*in;ap[i][k]=frost_rv16f_put(r16_rv6_rail(in+ap_gain*y),&error[4+i]);in=y;}
            /* 32f MOD: lines 0 and 2 read at their chorused fractional delay,
             * from the slot about to be written (same reads as the old
             * per-sample MOD loop); other lines and modes read at length. */
            r0=frost_lp(&l0,mod!=0.0f?r16_rv6_mod_read(samples+offs[0],pos[0]+k,len[0],mod,z[10]):frost_rv16f_get(f0[k]),a)*g0;
            r1=frost_lp(&l1,frost_rv16f_get(f1[k]),a)*g1;
            r2=frost_lp(&l2,mod!=0.0f?r16_rv6_mod_read(samples+offs[2],pos[2]+k,len[2],mod,z[11]):frost_rv16f_get(f2[k]),a)*g2;
            r3=frost_lp(&l3,frost_rv16f_get(f3[k]),a)*g3;
            {
                r0-=(1.0f-g0)*frost_lp(&z[18],r0,bass_a);r1-=(1.0f-g1)*frost_lp(&z[19],r1,bass_a);   /* frost_reverb_bass */
                r2-=(1.0f-g2)*frost_lp(&z[20],r2,bass_a);r3-=(1.0f-g3)*frost_lp(&z[21],r3,bass_a);
            }
            if(mod!=0.0f){z[10]=frost_phase_advance(z[10],0.7f*rate);z[11]=frost_phase_advance(z[11],0.93f*rate);}
            sum=0.5f*(r0+r1+r2+r3);
            f0[k]=frost_rv16f_put(r16_rv6_rail(r0-sum+in),&error[0]);f1[k]=frost_rv16f_put(r16_rv6_rail(r1-sum+in),&error[1]);
            f2[k]=frost_rv16f_put(r16_rv6_rail(r2-sum+in),&error[2]);f3[k]=frost_rv16f_put(r16_rv6_rail(r3-sum+in),&error[3]);
            wet=0.6f*(r0-r1+r2-r3);
            fb=0.0f;
            if(sk){   /* SHIMMER (half rate): sk = pre, low cut, feed, halo low-passes; feed, halo, body gains */
                int16_t *pb=samples+offs[8];unsigned w=pos[8]+k;float g,y,d,v=frost_lp(&z[23],frost_lp(&z[9],wet,sk[0]),sk[0]);
                if(w&1u)pb[w>>1]=frost_reverb16_quantize_fast(r16_rv6_rail(0.5f*(z[10]+v)),4096.0f,&error[8]);   /* pair mean, quarter rate */
                else z[10]=v;
                g=frost_hp(&z[14],r16_shim_grains(pb,w),sk[1]);
                d=frost_rv16f_get(d1[k]);y=d-0.6f*g;d1[k]=frost_rv16f_put(r16_rv6_rail(g+0.6f*y),&error[9]);g=y;
                d=frost_rv16f_get(d2[k]);y=d-0.55f*g;d2[k]=frost_rv16f_put(r16_rv6_rail(g+0.55f*y),&error[10]);g=y;
                g=frost_lp(&z[13],g,sk[3]);
                fb=sk[4]*frost_lp(&z[11],frost_lp(&z[22],g,sk[2]),sk[2]);   /* two poles: the climb stops around the second octave */
                wet=sk[6]*wet+sk[5]*g;
            }
            wet=frost_hp(&h,wet,hp60);
            os[k]=r16_rv6_rail(xs[k]+lvl*wet);   /* 31o: == frost_rail(v,8.0f) */
        }
        for(i=0;i<lines;++i){pos[i]+=n;if(pos[i]==len[i])pos[i]=0;}
        if(sk)for(i=8u;i<11u;++i){pos[i]+=n;if(pos[i]==len[i])pos[i]=0;}
    }
    z[0]=l0;z[1]=l1;z[2]=l2;z[3]=l3;z[15]=h;z[12]=fb;
}
/* Half-rate wrapper (see rv6_half16). Per full-rate sample: z[24] phase, z[25..26] the two
 * previous inputs, z[27..29] the last three half-rate wet samples h1, h2, h3. On odd phases a
 * decimated input u = 0.25 x[n-2] + 0.5 x[n-1] + 0.25 x[n] feeds the network (run with dry
 * = u and level 1, so wet = output - u) and the full-rate wet is the half-band midpoint
 * (9 (h2 + h1) - (h3 + h0)) / 16 of the newest four; on even phases it is h1. Any chunking
 * gives the same result. External linkage (boot layout rule). */
void r16_rv6_half(FrostReverbModelState *m,int16_t *samples,const unsigned *offs,const unsigned *len,unsigned lines,
                  unsigned *pos,float *z,float *error,float a,float ap_gain,float lvl,const float *x,float *out,unsigned count,float mod,const float *sk);
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA FROST_CORE FROST_NOINLINE FROST_COLD void r16_rv6_half(FrostReverbModelState *m,int16_t *samples,const unsigned *offs,const unsigned *len,unsigned lines,
                  unsigned *pos,float *z,float *error,float a,float ap_gain,float lvl,const float *x,float *out,unsigned count,float mod,const float *sk)
{
    float xd[33],od[33],x1=m->z[25],x2=m->z[26],h1=m->z[27],h2=m->z[28],h3=m->z[29];
    unsigned i,k=0,ph=m->z[24]!=0.0f,fast=!ph && !(count&1u);
    /* fast: the usual call (even phase, even count), the same operations pair by pair */
    if(fast){for(k=0;k<count>>1;++k){xd[k]=0.25f*x1+0.5f*x[2u*k]+0.25f*x[2u*k+1u];x1=x[2u*k+1u];}x2=x[count-2u];}
    else for(i=0;i<count;++i){if(ph)xd[k++]=0.25f*x2+0.5f*x1+0.25f*x[i];x2=x1;x1=x[i];ph^=1u;}
    /* One-pole coefficients as two full-rate steps (a' = 1 - (1-a)^2): the same decay per
     * second as the full-rate filters. a arrives already mapped (frost_16_rv6_block). */
    if(k){float h60=1.0f-frost_onepole(60.0f),snd=1.0f-frost_onepole(180.0f),bas=1.0f-frost_onepole(300.0f);
        r16_rv6_steady(samples,offs,len,lines,pos,z,error,a,ap_gain,1.0f-h60*h60,1.0f,xd,od,k,sk,mod,
                       1.0f-snd*snd,1.0f-bas*bas,2.0f);}
    if(fast){
        for(k=0;k<count>>1;++k){
            float h0=od[k]-xd[k],y=0.0625f*(9.0f*(h2+h1)-(h3+h0));
            out[2u*k]=r16_rv6_rail(x[2u*k]+lvl*h2);out[2u*k+1u]=r16_rv6_rail(x[2u*k+1u]+lvl*y);
            h3=h2;h2=h1;h1=h0;
        }
    }else{
        ph=m->z[24]!=0.0f;k=0;
        for(i=0;i<count;++i){
            float y;
            if(ph){float h0=od[k]-xd[k];++k;y=0.0625f*(9.0f*(h2+h1)-(h3+h0));h3=h2;h2=h1;h1=h0;}else y=h2;
            out[i]=r16_rv6_rail(x[i]+lvl*y);ph^=1u;
        }
    }
    m->z[24]=ph?1.0f:0.0f;m->z[25]=x1;m->z[26]=x2;m->z[27]=h1;m->z[28]=h2;m->z[29]=h3;
}
#if defined(__arm__) && defined(GP5_FIRMWARE) && defined(FROST_OVERLAYS) && defined(FROST_LARGE_CODE)
#define FROST_RV6_BATCH_CLEAR 1
/* The fresh-block setup stays inside this LARGE-resident body. Calls into
 * flash code (model clear, memcpy, memset, a clear helper) each cost about
 * 3.4k extra cycles on the pedal after TS/KLON/BD2 route changes. The empty
 * asm keeps GCC from turning these short loops back into library calls. */
#define R16_RV6_KEEP_LOOP() __asm__("")
#else
#define R16_RV6_KEEP_LOOP() ((void)0)
#endif
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA FROST_CORE FROST_NOINLINE FROST_COLD void frost_16_rv6_block(FrostReverbModel16 *s,const float *x,float *out,unsigned count,const float *p)
{
    FrostReverb16 *w=s->ws;FrostReverbModelState *m=&w->model;
    unsigned mode=(unsigned)(p[3]+0.5f),i,off=0,nap,fresh=0,offs[11],len[11],pos[11],total;const Rv6Mode16 *c;const Rv6Half16 *hv;
    const unsigned short *fdn,*apl;
    float a,z[24u],sk[7],ap_gain,lvl,mod,tone;   /* SHIMMER: z[9], z[23] pre, z[10] pair, z[13] halo, z[14] low cut, z[22], z[11] feed */
    if(!count)return;
    if(mode>=FROST_RV6_MODES)mode=FROST_RV6_HALL;
    if(mode!=m->mode){
#ifdef FROST_RV6_BATCH_CLEAR
        /* r16_model_clear plus the fresh error[] clear in one word loop: the
         * model (mode is rewritten below) is directly followed by error[]. */
        _Static_assert(offsetof(FrostReverbModelState,position)==0 && offsetof(FrostReverb16,error)==offsetof(FrostReverb16,model)+sizeof(FrostReverbModelState),"RV6 model/error layout");
        {typedef uint32_t __attribute__((may_alias)) w32;w32 *q=(w32 *)(void *)m,*e=(w32 *)(void *)(w->error+12);
         do{*q++=0;R16_RV6_KEEP_LOOP();}while(q!=e);}
#else
        r16_model_clear(m);
#endif
        m->mode=mode;m->z[8]=-1.0f;fresh=1;}
    /* Every mode runs its wet network at half rate (2026-12-09: SHIMMER too). */
    c=&rv6_modes16[mode];hv=&rv6_half16[mode];fdn=hv->fdn;apl=hv->ap;
    if(p[2]!=m->z[8]){float rt=c->rt_min*frost_exp2(c->rt_log2*p[2]*0.01f)*hv->rt;m->z[8]=p[2];
        for(i=0;i<4;++i)m->z[4+i]=frost_exp2(-9.9657843f*(float)fdn[i]/(22050.0f*rt));}
    tone=p[1]*0.01f;a=frost_onepole(frost_clampf(1500.0f*frost_exp2(3.0f*tone)*c->tone*hv->tone,500.0f,15000.0f));
    a=1.0f-(1.0f-a)*(1.0f-a);   /* two full-rate steps per half-rate sample */
    for(i=0;i<4;++i){offs[i]=off;len[i]=fdn[i];off+=c->fdn[i];}
    for(nap=0;nap<4 && apl[nap];++nap){offs[4+nap]=off;len[4+nap]=apl[nap];off+=c->ap[nap];}
    for(i=nap;i<4;++i){offs[4+i]=off;len[4+i]=1u;off+=c->ap[i];}
    /* SHIMMER: the pitch line and the two diffusers follow; total == frost_16_rv6_mode_samples(mode),
     * the whole mode partition (the other modes' half-rate lines use the start of each
     * full-length line's area). */
    offs[8]=off;len[8]=c->pitch?2u*c->pitch:1u;offs[9]=off+c->pitch;len[9]=R16_SHIM_D1;offs[10]=offs[9]+R16_SHIM_D1;len[10]=R16_SHIM_D2;
    total=c->pitch?offs[10]+R16_SHIM_D2:off;
    /* Clear exactly the active partition, two int16 samples per word. The
     * target clears four words per iteration inline; the host retains the original loop. */
    if(fresh){typedef uint32_t __attribute__((may_alias)) w32;w32 *q=(w32 *)(void *)w->samples;unsigned nw=total>>1;
#ifdef FROST_RV6_BATCH_CLEAR
        register uint32_t *clear_p __asm__("r0")=q;
        register unsigned clear_n __asm__("r1")=nw;
        /* Self-contained: saves and restores r0-r5 itself and uses no FPU
         * registers, so only r12, flags and memory are clobbered. */
        __asm__ volatile("push {r0-r5}\n\t"
                         "movs r2,#0\n\tmovs r3,#0\n\tmovs r4,#0\n\tmovs r5,#0\n\t"
                         "lsrs r12,r1,#2\n\tbeq 2f\n\t"
                         "1: stmia r0!,{r2-r5}\n\tsubs r12,r12,#1\n\tbne 1b\n\t"
                         "2: ands r1,r1,#3\n\tbeq 4f\n\t"
                         "3: str r2,[r0],#4\n\tsubs r1,r1,#1\n\tbne 3b\n\t"
                         "4: pop {r0-r5}"
                         : : "r"(clear_p),"r"(clear_n) : "r12","cc","memory");
#else
        for(i=0;i<nw;++i)q[i]=0;
#endif
        if(total&1u)w->samples[total-1u]=0;
#ifndef FROST_RV6_BATCH_CLEAR
        for(i=0;i<12;++i)w->error[i]=0.0f;
#endif
    }
    for(i=0;i<11u;++i){pos[i]=m->position[i];R16_RV6_KEEP_LOOP();}
    for(i=0;i<24u;++i){z[i]=m->z[i];R16_RV6_KEEP_LOOP();}
    ap_gain=c->ap_gain;lvl=1.4f*p[0]*0.01f;mod=c->mod;
    if(c->pitch){   /* SHIMMER voicing (the SHIMMER effect's balance): TIME also sets the amount */
        float t=p[2]*0.01f,shr=R16_SHIM_MIN+(1.0f-R16_SHIM_MIN)*t;
        sk[0]=R16_HPOLE(frost_onepole(4500.0f));                 /* two poles before the pitch line's pair mean */
        sk[1]=R16_HPOLE(frost_onepole(300.0f));                  /* octave low cut */
        sk[2]=R16_HPOLE(frost_onepole(R16_SHIM_FEED_HZ));        /* octave fed back under FEED_HZ (two poles) */
        sk[3]=R16_HPOLE(frost_onepole(3000.0f+60.0f*p[1]));      /* octave heard under TONE (3..9 kHz) */
        sk[4]=R16_SHIM_FB*shr;sk[5]=R16_SHIM_AIR*shr;sk[6]=1.0f-R16_SHIM_BODY*shr;
    }
    for(i=0;i<count;i+=64u)r16_rv6_half(m,w->samples,offs,len,4u+nap,pos,z,w->error,a,ap_gain,lvl,x+i,out+i,count-i<64u?count-i:64u,0.5f*mod,c->pitch?sk:0);
    for(i=0;i<11u;++i){m->position[i]=pos[i];R16_RV6_KEEP_LOOP();}
    for(i=0;i<24u;++i){m->z[i]=z[i];R16_RV6_KEEP_LOOP();}
}
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA FROST_CORE float frost_16_rv6_sample(FrostReverbModel16 *s,float x,const float *p)
{float y;frost_16_rv6_block(s,&x,&y,1u,p);return y;}
#if defined(__arm__) && defined(GP5_FIRMWARE) && defined(__GNUC__)
#pragma GCC pop_options
#endif
/* ---------------- 6G15-style spring ---------------------------------------
 * DWELL drives a saturating, bright (pre-emphasized) tube driver into a
 * two-spring tank. Each spring is a ~35/41 ms delay loop containing a cascade
 * of 12 stretched first-order allpass sections A(z^5), the parametric
 * dispersion approach of Valimaki, Parker and Abel (JAES 2010) used to make
 * the chirped echoes ("drip") of real springs, plus a ~4.5 kHz loss filter,
 * 100 Hz high-pass and a fixed ~1.8 s nominal tank decay (legacy boot copy: ~2.7 s). Recovery: 150 Hz HP; TONE
 * is the passive high cut after recovery (2..10 kHz, higher = brighter); MIX
 * (the 6G15 MIXER) adds the wet spring to the unity dry signal. */
#define SPRING_A 1543u
#define SPRING_B 1811u
#define SPRING_AP_BASE (SPRING_A+SPRING_B)
#define SPRING_AP_SAMPLES (2u*FROST_SPRING_STAGES*FROST_SPRING_STRETCH)
unsigned frost_16_spring_samples(void){return SPRING_AP_BASE+SPRING_AP_SAMPLES;}
void frost_16_spring_reset(FrostReverbModel16 *s){if(s->ws){r16_model_clear(&s->ws->model);s->ws->model.mode=255u;for(unsigned i=0;i<12;++i)s->ws->error[i]=0.0f;}}
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA float r16_spring_chain(FrostReverb16 *w,unsigned spring,float x,float coef)
{
    /* Canonical stretched allpass: v[n]=x[n]-a v[n-K], y[n]=a v[n]+v[n-K]. */
    float *v=w->spring_allpass+spring*FROST_SPRING_STAGES*FROST_SPRING_STRETCH;
    unsigned k,i=w->model.index;
    FROST_UNROLL(2)
    for(k=0;k<FROST_SPRING_STAGES;++k,v+=FROST_SPRING_STRETCH){
        float old=v[i],nv=x-coef*old;v[i]=nv;x=coef*nv+old;
    }
    return x;
}
/* 32e: SPRING block body. Per sample exactly the operations of the
 * per-sample reference below (host-only, compared bitwise by the tests), with
 * the filter states, line positions/validity and constants kept in locals
 * and the two delay lines read/written directly (a delay equal to the line
 * length reads the slot about to be written; validity counts as before). */
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA FROST_NOINLINE void frost_16_spring_block(FrostReverbModel16 *s,const float *x,float *out,unsigned count,const float *p)
{
    FrostReverb16 *w=s->ws;FrostReverbModelState *m=&w->model;
    float d=p[0]*0.01f,drive,den,lvl,a=frost_onepole(4500.0f),tone;
    float z0,z1,z2,z3,z4,z5,z6,z7,z10;unsigned k,pa,pb,va,vb;int16_t *la=w->samples,*lb=w->samples+SPRING_A;
    if(!count)return;
    if(m->mode!=254u){
        unsigned i;r16_model_clear(m);m->mode=254u;
        for(i=0;i<SPRING_AP_SAMPLES;++i)w->spring_allpass[i]=0.0f;for(i=0;i<12;++i)w->error[i]=0.0f;
        m->z[8]=-1.0f;
    }
    if(p[2]!=m->z[8]){m->z[8]=p[2];m->z[9]=frost_onepole(2000.0f*frost_exp2(2.32f*p[2]*0.01f));}
    drive=0.4f+6.0f*d*d;den=1.0f/(0.4f+0.6f*d);lvl=1.4f*p[1]*0.01f;tone=m->z[9];   /* den: reciprocal, 9-slot work */
    z0=m->z[0];z1=m->z[1];z2=m->z[2];z3=m->z[3];z4=m->z[4];z5=m->z[5];z6=m->z[6];z7=m->z[7];z10=m->z[10];
    pa=m->position[0];pb=m->position[1];va=m->valid[0];vb=m->valid[1];
    for(k=0;k<count;++k){
        float xk=x[k],in,ra,rb,ca,cb,wet;
        in=xk+0.8f*frost_hp(&z0,xk,frost_onepole(1000.0f));
        in=0.5f*frost_soft_clip(in*drive)*den;
        in=frost_hp(&z7,in,frost_onepole(180.0f));in=frost_hp(&z10,in,frost_onepole(180.0f));
        ra=va<SPRING_A?0.0f:frost_rv16f_get(la[pa]);
        rb=vb<SPRING_B?0.0f:frost_rv16f_get(lb[pb]);
        ca=frost_hp(&z3,frost_lp(&z1,r16_spring_chain(w,0,ra,0.62f),a),frost_onepole(100.0f));
        cb=frost_hp(&z4,frost_lp(&z2,r16_spring_chain(w,1,rb,0.66f),a),frost_onepole(100.0f));
        if(++m->index==FROST_SPRING_STRETCH)m->index=0;
        la[pa]=frost_rv16f_put(frost_rail(in+0.8905f*ca,8.0f),&w->error[0]);
        if(++pa==SPRING_A)pa=0;if(va<SPRING_A)++va;
        lb[pb]=frost_rv16f_put(frost_rail(in+0.8725f*cb,8.0f),&w->error[1]);
        if(++pb==SPRING_B)pb=0;if(vb<SPRING_B)++vb;
        wet=frost_hp(&z5,ca+cb,frost_onepole(150.0f));
        wet=frost_lp(&z6,wet,tone);
        out[k]=frost_rail(xk+lvl*wet,8.0f);
    }
    m->z[0]=z0;m->z[1]=z1;m->z[2]=z2;m->z[3]=z3;m->z[4]=z4;m->z[5]=z5;m->z[6]=z6;m->z[7]=z7;m->z[10]=z10;
    m->position[0]=pa;m->position[1]=pb;m->valid[0]=va;m->valid[1]=vb;
}
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA FROST_NOINLINE float frost_16_spring_sample(FrostReverbModel16 *s,float x,const float *p)
{float y;frost_16_spring_block(s,&x,&y,1u,p);return y;}
#if !(defined(__arm__) && defined(GP5_FIRMWARE))
/* Host-only: the original per-sample SPRING, the bitwise reference for 32e. */
float frost_16_spring_sample_reference(FrostReverbModel16 *s,float x,const float *p)
{
    FrostReverb16 *w=s->ws;FrostReverbModelState *m=&w->model;
    float d=p[0]*0.01f,drive,in,ra,rb,ca,cb,wet,a=frost_onepole(4500.0f);
    if(m->mode!=254u){
        /* Allpass memory has no validity counters: clear it once (120 floats). */
        unsigned i;r16_model_clear(m);m->mode=254u;
        for(i=0;i<SPRING_AP_SAMPLES;++i)w->spring_allpass[i]=0.0f;for(i=0;i<12;++i)w->error[i]=0.0f;
        m->z[8]=-1.0f;   /* 31o: TONE cache key; TONE is never negative */
    }
    /* 31o: the TONE low-pass coefficient is recomputed only when TONE changes
     * (same expression, so the cached value is bit-identical). */
    if(p[2]!=m->z[8]){m->z[8]=p[2];m->z[9]=frost_onepole(2000.0f*frost_exp2(2.32f*p[2]*0.01f));}
    drive=0.4f+6.0f*d*d;
    in=x+0.8f*frost_hp(&m->z[0],x,frost_onepole(1000.0f));
    in=0.5f*frost_soft_clip(in*drive)*(1.0f/(0.4f+0.6f*d));
    {in=frost_hp(&m->z[7],in,frost_onepole(180.0f));in=frost_hp(&m->z[10],in,frost_onepole(180.0f));}
    ra=r16_line_read(w,0,0,SPRING_A,SPRING_A);rb=r16_line_read(w,1,SPRING_A,SPRING_B,SPRING_B);
    ca=frost_hp(&m->z[3],frost_lp(&m->z[1],r16_spring_chain(w,0,ra,0.62f),a),frost_onepole(100.0f));
    cb=frost_hp(&m->z[4],frost_lp(&m->z[2],r16_spring_chain(w,1,rb,0.66f),a),frost_onepole(100.0f));
    if(++m->index==FROST_SPRING_STRETCH)m->index=0;
    r16_line_write(w,0,0,SPRING_A,in+0.8905f*ca);
    r16_line_write(w,1,SPRING_A,SPRING_B,in+0.8725f*cb);
    wet=frost_hp(&m->z[5],ca+cb,frost_onepole(150.0f));
    wet=frost_lp(&m->z[6],wet,m->z[9]);
    return frost_rail(x+1.4f*p[1]*0.01f*wet,8.0f);
}
#endif
