/* Compact alternate backend derived from the float network; the original
 * implementation stays intact for GP-5 boot layout and reference checks. */
#include "reverb16.h"
#include "../../engine/hot_code.h"
#include "voicing.h"
#include "../reverbs/reverbs16.h"
/* PREDELAY of SPACE (../reverbs/reverbs16.c) on n half-rate samples of its network's input. The words are always
 * written, so a turn of the knob finds the playing before it; a new delay fades in over 256 samples (11 ms): no click
 * and no pitch bend. At 0 the input is left as it is, bit for bit.
 * It takes the LARGE room of the three linear-storage helpers below, which the pedal never calls, so the code after it
 * keeps its addresses. */
#if defined(__arm__) && defined(GP5_FIRMWARE) && defined(__GNUC__)
#define R16_PRE_PLACE FROST_LARGE_ONLY __attribute__((optimize("Os","no-tree-loop-distribute-patterns","fp-contract=off")))
#else
#define R16_PRE_PLACE
#endif
/* The word d before the one written last (w: that one + 1). */
static inline __attribute__((always_inline)) float rv6_back(const int16_t *b,unsigned w,unsigned d)
{return frost_rv16f_get(b[(w>d?w:w+RV6_PRE_WORDS)-d-1u]);}
R16_PRE_PLACE FROST_NOINLINE void r16_rv6_predelay(FrostReverb16 *s,float *u,unsigned n)
{
    Rv6Pre *c=(Rv6Pre *)(void *)(s->error+RV6_PRE);int16_t *b=s->samples;
    unsigned w=c->pos,now=c->now,fade=c->fade,want=(unsigned)(24.0f*s->error[RV6_KNOB]+0.5f),dry;
    if(want>RV6_PRE_MAX)want=RV6_PRE_MAX;
    if(!w){w=1u;now=want;}   /* after a reset: the stored PREDELAY from the first note on */
    dry=now|want|fade;
    for(;n;--n,++u){
        b[w-1u]=frost_rv16f_put(*u,0);
        if(dry){
            float x=rv6_back(b,w,now);
            if(!fade && want!=now){c->next=want;fade=1u;}
            if(fade){
                x+=(float)fade*(1.0f/256.0f)*(rv6_back(b,w,c->next)-x);
                if(++fade==256u){fade=0;now=c->next;}
            }
            *u=x;
        }
        if(++w>RV6_PRE_WORDS)w=1u;
    }
    c->pos=w;c->now=now;c->fade=fade;
#if defined(__arm__) && defined(GP5_FIRMWARE)
    __asm__ volatile("nop.w");   /* the helpers' 304 bytes: the code after it must not move */
#endif
}
#if !(defined(__arm__) && defined(GP5_FIRMWARE))
/* Saturate before the C float-to-int conversion; NaN is never converted.
 * The truncating quantizer prevents rounded fixed-point DC limit cycles. */
FROST_LARGE_ONLY float frost_reverb16_load(int16_t v,float inverse_scale)
{return (float)v*inverse_scale;}
FROST_LARGE_ONLY int16_t frost_reverb16_store(float v,float scale)
{float q=v*scale;if(q!=q)return 0;if(q>32767.0f)q=32767.0f;if(q< -32768.0f)q= -32768.0f;return (int16_t)q;}
FROST_LARGE_ONLY int16_t frost_reverb16_quantize(float v,float scale,float *error)
{
    float q=v*scale;int16_t n;
    /* Below one storage LSB, discard residual rather than circulating a
     * quantized tail forever. This is an explicit low-level tail cutoff. */
    if(q> -1.0f && q<1.0f){*error=0.0f;return 0;}
    q+=*error;
    if(q!=q || q>32767.0f || q< -32768.0f){*error=0.0f;return frost_reverb16_store(q,1.0f);}
    n=frost_reverb16_store(q+(q>=0.0f?0.5f:-0.5f),1.0f);
    *error=q-(float)n;return n;
}
#endif

FROST_HOT FROST_LARGE_ONLY FROST_NOFMA FROST_NOINLINE float reverb16_limit(float x)
{
    union {float f;uint32_t u;} v;uint32_t magnitude;v.f=x;
    magnitude=v.u&0x7fffffffu;
    if(magnitude>0x41800000u && magnitude<=0x7f800000u)
        v.u=(v.u&0x80000000u)|0x41800000u;
    return v.f;
}
FROST_VOICE_INLINE FROST_NOFMA float reverb16_limit_inline(float x)
{
    union {float f;uint32_t u;} v;v.f=x;
    /* Only the rare out-of-range value needs the original rail handling. */
    return (v.u&0x7fffffffu)>0x41800000u?reverb16_limit(x):x;
}
void frost_reverb16_reset(FrostReverb16 *s)
{
    unsigned i;
    for(i=0;i<FROST_REVERB_LINES;++i)s->position[i]=s->valid[i]=0;
    for(i=0;i<FROST_REVERB_COMBS;++i)s->damped[i]=0.0f;
    for(i=0;i<12;++i)s->error[i]=0.0f;
    s->model.z[6]=-1.0f;s->model.z[11]=0.0f;s->model.z[12]=1.0f;
    s->model.z[13]=-1.0f;s->model.z[24]=0.0f;s->model.z[25]=0.0f;s->model.z[26]=0.0f;s->model.z[27]=0.0f;s->model.z[28]=0.0f;s->model.z[29]=0.0f;s->model.z[30]=0.0f;
}
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA float reverb16_read(const FrostReverb16 *s,unsigned line,unsigned offset)
{return s->valid[line]<frost_reverb_lengths[line]?0.0f:frost_rv16f_get(s->samples[offset+s->position[line]]);}
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA void reverb16_write(FrostReverb16 *s,unsigned line,unsigned offset,float value)
{
    unsigned length=frost_reverb_lengths[line];
    s->samples[offset+s->position[line]]=frost_rv16f_put(reverb16_limit(value),&s->error[line]);
    if(++s->position[line]==length)s->position[line]=0;
    if(s->valid[line]<length)++s->valid[line];
}
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA FROST_COLD FROST_NOINLINE static void reverb16_block_half(FrostReverb16 *s,const float *in,float *out,unsigned n,const float (*p)[4]);
/* Fractional-delay reads for the modulated FDN taps: delay is in samples
 * (1..length-1), position is the next-write slot, and validity is the count
 * of samples written since reset, so unwritten slots never read. */
FROST_VOICE_INLINE float reverb16_read_delay(const int16_t *line,unsigned length,unsigned position,unsigned valid,unsigned delay)
{if(!delay||valid<delay)return 0.0f;return frost_rv16f_get(line[position>=delay?position-delay:position+length-delay]);}
FROST_VOICE_INLINE float reverb16_read_frac(const int16_t *line,unsigned length,unsigned position,unsigned valid,float delay)
{
    unsigned d=(unsigned)delay,index=position>=d?position-d:position+length-d;
    float frac=delay-(float)d;
    /* The older sample is one slot behind index, even across the wrap. */
    float a=d && valid>=d?frost_rv16f_get(line[index]):0.0f;
    float b=valid>d?frost_rv16f_get(line[index?index-1u:length-1u]):0.0f;
    return a+frac*(b-a);
}
#if defined(__arm__) && defined(GP5_FIRMWARE)
/* 27b target: the block form is bitwise equal to this function for every
 * chunk size, including 1 (host test rv_block_matches_sample against the
 * original below); one copy of the network code bounds DSP flash. */
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA float frost_reverb16_sample(FrostReverb16 *s,float input,const float *p)
{float y;frost_reverb16_block(s,&input,&y,1u,(const float (*)[4])p);return y;}
#else
/* Host QUALITY HQ form of the Hadamard FDN: the former output allpasses now diffuse
 * the excitation first (alternating gains), tabs 0 and 2 read through the
 * gentle modulation, the four lines cross-couple through the orthogonal
 * Hadamard mix, and the output taps alternate in sign. */
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA static float reverb16_sample_hq(FrostReverb16 *s,float input,const float *p)
{
    unsigned i,off[FROST_REVERB_LINES],offset=0;
    float dry=input,a=frost_reverb_damp(p[1]),fb[4],f[4],wet;
    /* Reset spare voicing state on first use; keep boot reset code frozen. */
    if(!s->valid[0]){for(i=0;i<6;++i)s->model.z[i]=0.0f;s->model.z[6]=-1.0f;s->model.z[11]=0.0f;s->model.z[12]=1.0f;s->model.z[13]=-1.0f;s->model.z[24]=0.0f;s->model.z[25]=0.0f;s->model.z[26]=0.0f;s->model.z[27]=0.0f;s->model.z[28]=0.0f;s->model.z[29]=0.0f;s->model.z[30]=0.0f;}
    for(i=0;i<FROST_REVERB_LINES;++i){off[i]=offset;offset+=frost_reverb_lengths[i];}
            input=frost_reverb_send(s->model.z,input);
    frost_reverb_comb_gains(&s->model.z[6],p[0]);
    {const float ap_gain[2]={0.6f,-0.6f};unsigned j;
    for(j=0;j<2;++j){unsigned ap=4u+j,length=frost_reverb_lengths[ap];
        float d=reverb16_read_delay(s->samples+off[ap],length,s->position[ap],s->valid[ap],length);
        float o=d-ap_gain[j]*input;
        reverb16_write(s,ap,off[ap],input+ap_gain[j]*o);
        input=o;}}
    {float mod=frost_reverb_mod(&s->model.z[11])*10.0f;
    for(i=0;i<FROST_REVERB_COMBS;++i){
        unsigned length=frost_reverb_lengths[i];float d;
        if(i==0)d=reverb16_read_frac(s->samples+off[0],length,s->position[0],s->valid[0],(float)length-12.0f+mod);
        else if(i==2)d=reverb16_read_frac(s->samples+off[2],length,s->position[2],s->valid[2],(float)length-12.0f-mod);
        else d=reverb16_read_delay(s->samples+off[i],length,s->position[i],s->valid[i],length);
        s->damped[i]+=a*(d-s->damped[i]);
        fb[i]=frost_reverb_bass(&s->model.z[2+i],s->damped[i],1.0f-s->model.z[7+i]);
        f[i]=s->model.z[7+i]*fb[i];
    }}
    frost_reverb_hadamard(f,0.25f*input);
    for(i=0;i<FROST_REVERB_COMBS;++i)reverb16_write(s,i,off[i],f[i]);
    wet=0.25f*(fb[0]-fb[1]+fb[2]-fb[3]);
    wet=reverb16_limit(wet);
    return dry+p[2]*(wet-dry);
}
#endif
/* QUALITY dispatch (host reference form mirrors the ARM delegation):
 * p[3] selects, 0 = STD (nonzero = HQ). */
#if !(defined(__arm__) && defined(GP5_FIRMWARE))
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA float frost_reverb16_sample(FrostReverb16 *s,float input,const float *p)
{
    if(p[3]>0.5f)return reverb16_sample_hq(s,input,p);
    {float y;float pp[4]={p[0],p[1],p[2],0.0f};reverb16_block_half(s,&input,&y,1u,(const float (*)[4])pp);return y;}
}
#endif
/* 2026-12-24 (third efficiency round): the network once it has filled (every line's valid count at its length, so no
 * read is skipped) and the chunk's DECAY, DAMP and MIX rows hold the same bits (a settled knob), for both qualities.
 * Each sample is the same arithmetic in the same order as the loops of reverb16_block_hq and reverb16_block_half
 * (where the two differ, the difference is a value in R16Net: lengths, tap offsets, modulation step and depth, send
 * and shelf coefficients, gains, mix), the knob values are worked out once (the gain caches change nothing when
 * called again with the same DECAY), the filter and modulation states stay in locals and the lines run in stretches
 * without a wrap. Same samples and state bit for bit (tests/test_effect_library.py, block against sample). The
 * lengths (r16_net_lengths) are frost_reverb_lengths (effects/reverb/reverb.c) and the half-rate ones of
 * effects/reverb/voicing.h. */
typedef struct { unsigned short len[FROST_REVERB_LINES]; float tap0,tap2,mod_step,mod_depth,send,shelf,a,mix; const float *g; } R16Net;
FROST_VOICE_INLINE uint32_t r16_bits(float v){union {float f;uint32_t u;} b;b.f=v;return b.u;}
/* Whether every line has filled (lengths len) and rows 0..n-1 of p hold the same DECAY, DAMP and MIX bits. */
/* The lengths, one assignment each (no table: placement). */
FROST_VOICE_INLINE void r16_net_lengths(R16Net *c,unsigned half)
{
    if(half){c->len[0]=547u;c->len[1]=631u;c->len[2]=701u;c->len[3]=743u;c->len[4]=79u;c->len[5]=113u;}
    else{c->len[0]=1009u;c->len[1]=1153u;c->len[2]=1289u;c->len[3]=1423u;c->len[4]=149u;c->len[5]=211u;}
}
FROST_VOICE_INLINE int r16_steady(const unsigned *valid,const unsigned short *len,const float (*p)[4],unsigned n)
{
    unsigned k;const uint32_t d=r16_bits(p[0][0]),a=r16_bits(p[0][1]),m=r16_bits(p[0][2]);
    for(k=0;k<FROST_REVERB_LINES;++k)if(valid[k]!=len[k])return 0;
    for(k=1;k<n;++k)if(r16_bits(p[k][0])!=d || r16_bits(p[k][1])!=a || r16_bits(p[k][2])!=m)return 0;
    return 1;
}
/* reverb16_read_frac with valid == length and 1 <= delay < length - 1, so both reads happen. */
FROST_VOICE_INLINE float r16_frac_steady(const int16_t *line,unsigned length,unsigned position,float delay)
{
    unsigned d=(unsigned)delay,index=position>=d?position-d:position+length-d;
    float frac=delay-(float)d;
    float a=frost_rv16f_get(line[index]);
    float b=frost_rv16f_get(line[index?index-1u:length-1u]);
    return a+frac*(b-a);
}
/* frost_reverb_mod (step 5e-5) and frost_reverb_mod_half (1e-4) with the step as a value. */
FROST_VOICE_INLINE float r16_mod(float *z,float step)
{float l=z[0],dir=z[1];
if(!(dir==1.0f||dir==-1.0f))dir=1.0f;
if(l>1.0f)l=1.0f;else if(l<-1.0f)l=-1.0f;
{float shaped=l*(1.5f-0.5f*l*l);
l+=dir*step;
if(l>1.0f){l=2.0f-l;dir=-1.0f;}else if(l<-1.0f){l=-2.0f-l;dir=1.0f;}
z[0]=l;z[1]=dir;return shaped;}}
#if defined(__arm__) && defined(GP5_FIRMWARE) && defined(__GNUC__)
/* One optimize attribute (a second would replace the first): no fused multiply-adds and no library calls. The network
 * is speed-optimized; FROST_R16_NET_OS makes it size-optimized (about 240 bytes less with GCC 13.2, and slower) if it
 * does not fit the room below. */
#ifdef FROST_R16_NET_OS
#define R16_NET_OPT __attribute__((optimize("Os","fp-contract=off","no-tree-loop-distribute-patterns")))
#else
#define R16_NET_OPT __attribute__((optimize("O2","fp-contract=off","no-tree-loop-distribute-patterns")))
#endif
#define R16_NET_SETUP __attribute__((optimize("Os","fp-contract=off","no-tree-loop-distribute-patterns")))
#else
#define R16_NET_OPT
#define R16_NET_SETUP
#endif
/* The network in the free LARGE room after the release profile's cold code (.frost_gap_code, copied there at reset);
 * the two entries that check and set it up in LARGE, in the room frost_reverb16_block's padding kept,
 * so no other LARGE function moves. Other builds: LARGE. */
#ifdef FROST_GAP_CODE_ON
#define R16_NET_PLACE __attribute__((section(".frost_gap_code.r16_net"),noinline))   /* after the cold code there, which keeps its addresses */
#else
#define R16_NET_PLACE FROST_LARGE_ONLY
#endif
#define R16_TRY_PLACE FROST_LARGE_ONLY
FROST_HOT R16_NET_PLACE R16_NET_OPT FROST_NOINLINE void r16_net_steady(FrostReverb16 *s,int16_t *const *line,unsigned *position,
        float *damped,const float *x,float *y,unsigned m,const R16Net *c);
FROST_HOT R16_NET_PLACE R16_NET_OPT FROST_NOINLINE void r16_net_steady(FrostReverb16 *s,int16_t *const *line,unsigned *position,
        float *damped,const float *x,float *y,unsigned m,const R16Net *c)
{
    float *z=s->model.z;const unsigned short *len=c->len;   /* the network's lengths */unsigned i,k=0;
    const float a=c->a,mix=c->mix,snd=c->send,shelf=c->shelf,step=c->mod_step,depth=c->mod_depth,t0=c->tap0,t2=c->tap2;
    const float g0=c->g[0],g1=c->g[1],g2=c->g[2],g3=c->g[3];
    float hp0=z[0],hp1=z[1],b0=z[2],b1=z[3],b2=z[4],b3=z[5],lfo[2];
    float d0=damped[0],d1=damped[1],d2=damped[2],d3=damped[3];
    lfo[0]=z[11];lfo[1]=z[12];
    while(k<m){
        unsigned n=m-k,j;
        for(i=0;i<FROST_REVERB_LINES;++i)if(len[i]-position[i]<n)n=len[i]-position[i];   /* >= 1 */
        {int16_t *w0=line[0]+position[0],*w1=line[1]+position[1],*w2=line[2]+position[2],*w3=line[3]+position[3];
         int16_t *w4=line[4]+position[4],*w5=line[5]+position[5];const int16_t *l0=line[0],*l2=line[2];
         const unsigned q0=position[0],q2=position[2],n0=len[0],n2=len[2];
         for(j=0;j<n;++j,++k){
            float dry=x[k],input=dry,wet,fb[4],f[4],d,o,mod;
            input=frost_hp(&hp1,frost_hp(&hp0,input,snd),snd);   /* frost_reverb_send(_a) */
            d=frost_rv16f_get(w4[j]);o=d-0.6f*input;
            w4[j]=frost_rv16f_put(reverb16_limit_inline(input+0.6f*o),&s->error[4]);input=o;
            d=frost_rv16f_get(w5[j]);o=d-(-0.6f)*input;
            w5[j]=frost_rv16f_put(reverb16_limit_inline(input+(-0.6f)*o),&s->error[5]);input=o;
            mod=r16_mod(lfo,step)*depth;
            d=r16_frac_steady(l0,n0,q0+j,t0+mod);
            d0+=a*(d-d0);fb[0]=frost_reverb_bass_a(&b0,d0,1.0f-g0,shelf);f[0]=g0*fb[0];
            d=frost_rv16f_get(w1[j]);
            d1+=a*(d-d1);fb[1]=frost_reverb_bass_a(&b1,d1,1.0f-g1,shelf);f[1]=g1*fb[1];
            d=r16_frac_steady(l2,n2,q2+j,t2-mod);
            d2+=a*(d-d2);fb[2]=frost_reverb_bass_a(&b2,d2,1.0f-g2,shelf);f[2]=g2*fb[2];
            d=frost_rv16f_get(w3[j]);
            d3+=a*(d-d3);fb[3]=frost_reverb_bass_a(&b3,d3,1.0f-g3,shelf);f[3]=g3*fb[3];
            frost_reverb_hadamard(f,0.25f*input);
            w0[j]=frost_rv16f_put(reverb16_limit_inline(f[0]),&s->error[0]);
            w1[j]=frost_rv16f_put(reverb16_limit_inline(f[1]),&s->error[1]);
            w2[j]=frost_rv16f_put(reverb16_limit_inline(f[2]),&s->error[2]);
            w3[j]=frost_rv16f_put(reverb16_limit_inline(f[3]),&s->error[3]);
            wet=0.25f*(fb[0]-fb[1]+fb[2]-fb[3]);
            wet=reverb16_limit_inline(wet);
            y[k]=dry+mix*(wet-dry);
         }}
        for(i=0;i<FROST_REVERB_LINES;++i){position[i]+=n;if(position[i]==len[i])position[i]=0;}
    }
    z[0]=hp0;z[1]=hp1;z[2]=b0;z[3]=b1;z[4]=b2;z[5]=b3;z[11]=lfo[0];z[12]=lfo[1];
    damped[0]=d0;damped[1]=d1;damped[2]=d2;damped[3]=d3;
}
/* Whether DECAY's gain cache (frost_reverb_comb_gains' z[0] anchor) needs no update for decay: then calling it, as the
 * per-sample loops do, changes nothing. Else the per-sample loop runs this chunk and updates it. */
FROST_VOICE_INLINE int r16_gains_settled(const float *z,float decay)
{float step=decay-z[0];if(step<0.0f)step=-step;return step<=0.001f;}
/* STD, from reverb16_block_half: m decimated samples xd -> od with the network's locals, if steady (else 0). */
FROST_HOT R16_TRY_PLACE R16_NET_SETUP FROST_NOINLINE int r16_std_try(FrostReverb16 *s,int16_t *const *line,unsigned *position,
        const unsigned *valid,float *damped,const float *xd,float *od,unsigned m,const float (*p)[4],unsigned n,float shelf);
FROST_HOT R16_TRY_PLACE R16_NET_SETUP FROST_NOINLINE int r16_std_try(FrostReverb16 *s,int16_t *const *line,unsigned *position,
        const unsigned *valid,float *damped,const float *xd,float *od,unsigned m,const float (*p)[4],unsigned n,float shelf)
{
    R16Net c;const float *q=p[s->model.z[24]!=0.0f?0u:1u];
    r16_net_lengths(&c,1u);
    if(!r16_steady(valid,c.len,p,n) || !r16_gains_settled(&s->model.z[6],q[0]) || !r16_gains_settled(&s->model.z[13],q[0]))return 0;
    {const float a0=1.0f-0.95f*q[1];c.a=1.0f-(1.0f-a0)*(0.13f+0.87f*(1.0f-a0));}
    c.tap0=(float)547u-6.0f;c.tap2=(float)701u-6.0f;c.mod_step=0.0001f;c.mod_depth=5.44f;
    c.send=frost_reverb_half_coeff(180.0f);c.shelf=shelf;c.mix=1.0f;c.g=&s->model.z[14];
    r16_net_steady(s,line,position,damped,xd,od,m,&c);
    return 1;
}
/* HQ, from frost_reverb16_block: the whole chunk, if steady (else 0). */
FROST_HOT R16_TRY_PLACE R16_NET_SETUP FROST_NOINLINE int r16_hq_try(FrostReverb16 *s,const float *in,float *out,unsigned n,const float (*p)[4]);
FROST_HOT R16_TRY_PLACE R16_NET_SETUP FROST_NOINLINE int r16_hq_try(FrostReverb16 *s,const float *in,float *out,unsigned n,const float (*p)[4])
{
    R16Net c;int16_t *line[FROST_REVERB_LINES];unsigned i,offset=0;
    r16_net_lengths(&c,0u);
    if(!r16_steady(s->valid,c.len,p,n) || !r16_gains_settled(&s->model.z[6],p[0][0]))return 0;
    c.a=1.0f-0.95f*p[0][1];c.a-=0.09f*c.a*(1.0f-c.a); /* pole^(44.1/48) */
    c.tap0=(float)1009u-12.0f;c.tap2=(float)1289u-12.0f;c.mod_step=5.0e-05f;c.mod_depth=10.0f;
    c.send=frost_onepole(180.0f);c.shelf=frost_onepole(300.0f);c.mix=p[0][2];c.g=&s->model.z[7];
    for(i=0;i<FROST_REVERB_LINES;++i){line[i]=s->samples+offset;offset+=c.len[i];}
    r16_net_steady(s,line,s->position,s->damped,in,out,n,&c);
    return 1;
}
/* QUALITY STD block form (half rate, 24,000 Hz): the FDN runs in the first
 * half of each existing line partition; diffusers and send HP stay at full
 * rate. The decimated excitation feeds the network (run with dry =
 * decimated input and level 1, so wet = output - decimated input), and the
 * full-rate wet is the half-band midpoint (9 (h2+h1) - (h3+h0)) / 16 of the
 * newest four half-rate wet samples. State: z[24] phase, z[25..26] previous
 * full-rate inputs, z[27..29] wet history, z[30] the last half wet h0.
 * Per-sample parameters p[k] apply at the decimated samples they belong to,
 * with the comb and half-rate gains refreshed on each decimated sample. */
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA FROST_COLD FROST_NOINLINE static void reverb16_block_half(FrostReverb16 *s,const float *in,float *out,unsigned n,const float (*p)[4])
{
    int16_t *line[FROST_REVERB_LINES];float damped[FROST_REVERB_COMBS];
    unsigned position[FROST_REVERB_LINES],valid[FROST_REVERB_LINES],i,k,offset=0;
    float x1=s->model.z[25],x2=s->model.z[26],h1=s->model.z[27],h2=s->model.z[28],h3=s->model.z[29],h0=s->model.z[30];
    unsigned ph=s->model.z[24]!=0.0f,fast=!ph && !(n&1u),m=0;
    float xd[FROST_REVERB_CHUNK],od[FROST_REVERB_CHUNK];
    /* Reset spare voicing state on first use; keep boot reset code frozen. */
    if(!s->valid[0] && !s->model.z[24] && !s->model.z[25] && !s->model.z[26]){unsigned zz;for(zz=0;zz<6;++zz)s->model.z[zz]=0.0f;s->model.z[13]=-1.0f;}
    for(i=0;i<FROST_REVERB_LINES;++i){line[i]=s->samples+offset;offset+=frost_reverb_lengths[i];position[i]=s->position[i];valid[i]=s->valid[i];}
    for(i=0;i<FROST_REVERB_COMBS;++i)damped[i]=s->damped[i];
    /* decimate: u = 0.25 x[n-2] + 0.5 x[n-1] + 0.25 x[n] on odd phases */
    if(fast){for(k=0;k<n>>1;++k){xd[k]=0.25f*x1+0.5f*in[2u*k]+0.25f*in[2u*k+1u];x1=in[2u*k+1u];}x2=n>=2u?in[n-2u]:x2;m=n>>1;}
    else{for(i=0;i<n;++i){if(ph)xd[m++]=0.25f*x2+0.5f*x1+0.25f*in[i];x2=x1;x1=in[i];ph^=1u;}}
    const float bass_coeff=m?frost_reverb_bass_half_coeff():0.0f;
    if(m && !r16_std_try(s,line,position,valid,damped,xd,od,m,p,n,bass_coeff)){
        /* Gain caches are refreshed per decimated sample below (same call
         * sequence as the per-sample form), so block == sample even while
         * DECAY glides across the anchored 0.001 steps. */
        const float *gh=&s->model.z[14];
        unsigned pi=s->model.z[24]!=0.0f?0u:1u;
        for(k=0;k<m;++k){
            float dry=xd[k],input=dry,wet,fb[4],f[4];
            float a0=1.0f-0.95f*p[pi][1];
            float a=1.0f-(1.0f-a0)*(0.13f+0.87f*(1.0f-a0)); /* pole^(2 x 44.1/48), within 0.5% */
            frost_reverb_comb_gains(&s->model.z[6],p[pi][0]);
            frost_reverb_half_gains(&s->model.z[13],p[pi][0],&s->model.z[7]);
            float snd=frost_reverb_half_coeff(180.0f);
            input=frost_reverb_send_a(s->model.z,input,snd);
            {const float ap_gain[2]={0.6f,-0.6f};unsigned j;
            for(j=0;j<2;++j){unsigned ap=4u+j,length=frost_reverb_half_ap_lengths[j];
                float d=reverb16_read_delay(line[ap],length,position[ap],valid[ap],length);
                float o=d-ap_gain[j]*input;
                line[ap][position[ap]]=frost_rv16f_put(reverb16_limit_inline(input+ap_gain[j]*o),&s->error[ap]);
                if(++position[ap]==length)position[ap]=0;
                if(valid[ap]<length)++valid[ap];
                input=o;}}
            {float mod=frost_reverb_mod_half(&s->model.z[11])*5.44f;
            for(i=0;i<FROST_REVERB_COMBS;++i){
                unsigned length=frost_reverb_half_lengths[i];float d;
                if(i==0)d=reverb16_read_frac(line[0],length,position[0],valid[0],(float)length-6.0f+mod);
                else if(i==2)d=reverb16_read_frac(line[2],length,position[2],valid[2],(float)length-6.0f-mod);
                else d=reverb16_read_delay(line[i],length,position[i],valid[i],length);
                damped[i]+=a*(d-damped[i]);
                fb[i]=frost_reverb_bass_a(&s->model.z[2+i],damped[i],1.0f-gh[i],bass_coeff);
                f[i]=gh[i]*fb[i];
            }}
            frost_reverb_hadamard(f,0.25f*input);
            for(i=0;i<FROST_REVERB_COMBS;++i){
                unsigned length=frost_reverb_half_lengths[i];
                line[i][position[i]]=frost_rv16f_put(reverb16_limit_inline(f[i]),&s->error[i]);
                if(++position[i]==length)position[i]=0;
                if(valid[i]<length)++valid[i];
            }
            wet=0.25f*(fb[0]-fb[1]+fb[2]-fb[3]);
            wet=reverb16_limit_inline(wet);
            od[k]=dry+1.0f*(wet-dry);
            pi+=2u;
        }
    }
    if(fast){
        for(k=0;k<n>>1;++k){
            float h0n=od[k],y=0.0625f*(9.0f*(h2+h1)-(h3+h0n));
            out[2u*k]=in[2u*k]+p[2u*k][2]*(h2-in[2u*k]);
            out[2u*k+1u]=in[2u*k+1u]+p[2u*k+1u][2]*(y-in[2u*k+1u]);
            h3=h2;h2=h1;h1=h0n;h0=h0n;
        }
    }else{
        ph=s->model.z[24]!=0.0f;k=0;
        for(i=0;i<n;++i){
            float y;
            if(ph){float h0n=od[k];++k;y=0.0625f*(9.0f*(h2+h1)-(h3+h0n));h3=h2;h2=h1;h1=h0n;h0=h0n;}else y=h2;
            out[i]=in[i]+p[i][2]*(y-in[i]);ph^=1u;
        }
    }
    s->model.z[24]=ph?1.0f:0.0f;s->model.z[25]=x1;s->model.z[26]=x2;s->model.z[27]=h1;s->model.z[28]=h2;s->model.z[29]=h3;s->model.z[30]=h0;
    for(i=0;i<FROST_REVERB_LINES;++i){s->position[i]=position[i];s->valid[i]=valid[i];}
    for(i=0;i<FROST_REVERB_COMBS;++i)s->damped[i]=damped[i];
}

/* FDN block form: one per-sample loop over the whole network, because the
 * Hadamard mix couples the four lines every sample (the Schroeder
 * line-major loops no longer apply). Line pointers, positions, validity
 * counts and damping states stay in locals and are written back at block
 * end; per-sample arithmetic and order match frost_reverb16_sample
 * exactly, so outputs and written-back state are bit-identical. */
FROST_HOT FROST_AUDIO_RAM_NOFMA FROST_COLD static void reverb16_block_hq(FrostReverb16 *s,const float *in,float *out,unsigned n,const float (*p)[4])
{
    int16_t *line[FROST_REVERB_LINES];float damped[FROST_REVERB_COMBS];
    unsigned position[FROST_REVERB_LINES],valid[FROST_REVERB_LINES],i,k,offset=0;
    /* Reset spare voicing state on first use; keep boot reset code frozen. */
    if(!s->valid[0]){for(i=0;i<6;++i)s->model.z[i]=0.0f;s->model.z[6]=-1.0f;s->model.z[11]=0.0f;s->model.z[12]=1.0f;}
    for(i=0;i<FROST_REVERB_LINES;++i){line[i]=s->samples+offset;offset+=frost_reverb_lengths[i];position[i]=s->position[i];valid[i]=s->valid[i];}
    for(i=0;i<FROST_REVERB_COMBS;++i)damped[i]=s->damped[i];
    for(k=0;k<n;++k){
        float dry=in[k],input=dry,wet,fb[4],f[4];
        float a=1.0f-0.95f*p[k][1];a-=0.09f*a*(1.0f-a); /* pole^(44.1/48) */
        input=frost_reverb_send(s->model.z,input);
        frost_reverb_comb_gains(&s->model.z[6],p[k][0]);
        {const float ap_gain[2]={0.6f,-0.6f};unsigned j;
        for(j=0;j<2;++j){unsigned ap=4u+j,length=frost_reverb_lengths[ap];
            float d=reverb16_read_delay(line[ap],length,position[ap],valid[ap],length);
            float o=d-ap_gain[j]*input;
            line[ap][position[ap]]=frost_rv16f_put(reverb16_limit_inline(input+ap_gain[j]*o),&s->error[ap]);
            if(++position[ap]==length)position[ap]=0;
            if(valid[ap]<length)++valid[ap];
            input=o;}}
        {float mod=frost_reverb_mod(&s->model.z[11])*10.0f;
        for(i=0;i<FROST_REVERB_COMBS;++i){
            unsigned length=frost_reverb_lengths[i];float d;
            if(i==0)d=reverb16_read_frac(line[0],length,position[0],valid[0],(float)length-12.0f+mod);
            else if(i==2)d=reverb16_read_frac(line[2],length,position[2],valid[2],(float)length-12.0f-mod);
            else d=reverb16_read_delay(line[i],length,position[i],valid[i],length);
            damped[i]+=a*(d-damped[i]);
            fb[i]=frost_reverb_bass(&s->model.z[2+i],damped[i],1.0f-s->model.z[7+i]);
            f[i]=s->model.z[7+i]*fb[i];
        }}
        frost_reverb_hadamard(f,0.25f*input);
        for(i=0;i<FROST_REVERB_COMBS;++i){
            unsigned length=frost_reverb_lengths[i];
            line[i][position[i]]=frost_rv16f_put(reverb16_limit_inline(f[i]),&s->error[i]);
            if(++position[i]==length)position[i]=0;
            if(valid[i]<length)++valid[i];
        }
        wet=0.25f*(fb[0]-fb[1]+fb[2]-fb[3]);
        wet=reverb16_limit_inline(wet);
        out[k]=dry+p[k][2]*(wet-dry);
    }
    for(i=0;i<FROST_REVERB_LINES;++i){s->position[i]=position[i];s->valid[i]=valid[i];}
    for(i=0;i<FROST_REVERB_COMBS;++i)s->damped[i]=damped[i];
}

/* QUALITY dispatch: stepped, one decision per block from p[0][3];
 * per-sample parameters pass through untouched. */
FROST_HOT FROST_AUDIO_RAM_NOFMA FROST_COLD void frost_reverb16_block(FrostReverb16 *s,const float *in,float *out,unsigned n,const float (*p)[4])
{
#if defined(__arm__) && defined(GP5_FIRMWARE) && defined(FROST_LARGE_CODE)
    /* Leave the following LARGE code at its established addresses. Keep
     * the padding here so it cannot separate the tank from its literals. */
    __asm__ volatile("b.w 1f\n\t.space 764\n1:");
#endif
    if(!n)return;
    if(p[0][3]>0.5f){if(!r16_hq_try(s,in,out,n,p))reverb16_block_hq(s,in,out,n,p);return;}
    reverb16_block_half(s,in,out,n,p);
}
