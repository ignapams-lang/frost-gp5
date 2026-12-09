/* Compact alternate backend derived from the float network; the original
 * implementation stays intact for GP-5 boot layout and reference checks. */
#include "reverb16.h"
#include "../../engine/hot_code.h"
#include "voicing.h"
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


FROST_HOT FROST_LARGE_ONLY FROST_NOFMA float reverb16_limit(float x)
{
    union {float f;uint32_t u;} v;uint32_t magnitude;v.f=x;
    magnitude=v.u&0x7fffffffu;
    if(magnitude>0x41800000u && magnitude<=0x7f800000u)
        v.u=(v.u&0x80000000u)|0x41800000u;
    return v.f;
}
void frost_reverb16_reset(FrostReverb16 *s)
{
    unsigned i;
    for(i=0;i<FROST_REVERB_LINES;++i)s->position[i]=s->valid[i]=0;
    for(i=0;i<FROST_REVERB_COMBS;++i)s->damped[i]=0.0f;
    for(i=0;i<12;++i)s->error[i]=0.0f;
    s->model.z[6]=-1.0f;s->model.z[11]=0.0f;s->model.z[12]=1.0f;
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
/* Fractional-delay reads for the modulated FDN taps: delay is in samples
 * (1..length-1), position is the next-write slot, and validity is the count
 * of samples written since reset, so unwritten slots never read. */
FROST_VOICE_INLINE float reverb16_read_delay(const int16_t *line,unsigned length,unsigned position,unsigned valid,unsigned delay)
{if(!delay||valid<delay)return 0.0f;return frost_rv16f_get(line[position>=delay?position-delay:position+length-delay]);}
FROST_VOICE_INLINE float reverb16_read_frac(const int16_t *line,unsigned length,unsigned position,unsigned valid,float delay)
{unsigned d=(unsigned)delay;float frac=delay-(float)d;
float a=reverb16_read_delay(line,length,position,valid,d);
float b=reverb16_read_delay(line,length,position,valid,d+1u);
return a+frac*(b-a);}
#if defined(__arm__) && defined(GP5_FIRMWARE)
/* 27b target: the block form is bitwise equal to this function for every
 * chunk size, including 1 (host test rv_block_matches_sample against the
 * original below); one copy of the network code bounds DSP flash. */
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA float frost_reverb16_sample(FrostReverb16 *s,float input,const float *p)
{float y;frost_reverb16_block(s,&input,&y,1u,(const float (*)[3])p);return y;}
#else
/* Host form of the Hadamard FDN: the former output allpasses now diffuse
 * the excitation first (alternating gains), tabs 0 and 2 read through the
 * gentle modulation, the four lines cross-couple through the orthogonal
 * Hadamard mix, and the output taps alternate in sign. */
FROST_HOT FROST_LARGE_ONLY FROST_NOFMA float frost_reverb16_sample(FrostReverb16 *s,float input,const float *p)
{
    unsigned i,off[FROST_REVERB_LINES],offset=0;
    float dry=input,a=1.0f-0.95f*p[1],fb[4],f[4],wet;
    /* Reset spare voicing state on first use; keep boot reset code frozen. */
    if(!s->valid[0]){for(i=0;i<6;++i)s->model.z[i]=0.0f;s->model.z[6]=-1.0f;s->model.z[11]=0.0f;s->model.z[12]=1.0f;}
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
/* FDN block form: one per-sample loop over the whole network, because the
 * Hadamard mix couples the four lines every sample (the Schroeder
 * line-major loops no longer apply). Line pointers, positions, validity
 * counts and damping states stay in locals and are written back at block
 * end; per-sample arithmetic and order match frost_reverb16_sample
 * exactly, so outputs and written-back state are bit-identical. */
FROST_HOT FROST_AUDIO_RAM_NOFMA FROST_COLD void frost_reverb16_block(FrostReverb16 *s,const float *in,float *out,unsigned n,const float (*p)[3])
{
    int16_t *line[FROST_REVERB_LINES];float damped[FROST_REVERB_COMBS];
    unsigned position[FROST_REVERB_LINES],valid[FROST_REVERB_LINES],i,k,offset=0;
    /* Reset spare voicing state on first use; keep boot reset code frozen. */
    if(!s->valid[0]){for(i=0;i<6;++i)s->model.z[i]=0.0f;s->model.z[6]=-1.0f;s->model.z[11]=0.0f;s->model.z[12]=1.0f;}
    for(i=0;i<FROST_REVERB_LINES;++i){line[i]=s->samples+offset;offset+=frost_reverb_lengths[i];position[i]=s->position[i];valid[i]=s->valid[i];}
    for(i=0;i<FROST_REVERB_COMBS;++i)damped[i]=s->damped[i];
    for(k=0;k<n;++k){
        float dry=in[k],input=dry,wet,fb[4],f[4];
        float a=1.0f-0.95f*p[k][1];
        input=frost_reverb_send(s->model.z,input);
        frost_reverb_comb_gains(&s->model.z[6],p[k][0]);
        {const float ap_gain[2]={0.6f,-0.6f};unsigned j;
        for(j=0;j<2;++j){unsigned ap=4u+j,length=frost_reverb_lengths[ap];
            float d=reverb16_read_delay(line[ap],length,position[ap],valid[ap],length);
            float o=d-ap_gain[j]*input;
            line[ap][position[ap]]=frost_rv16f_put(reverb16_limit(input+ap_gain[j]*o),&s->error[ap]);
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
            line[i][position[i]]=frost_rv16f_put(reverb16_limit(f[i]),&s->error[i]);
            if(++position[i]==length)position[i]=0;
            if(valid[i]<length)++valid[i];
        }
        wet=0.25f*(fb[0]-fb[1]+fb[2]-fb[3]);
        wet=reverb16_limit(wet);
        out[k]=dry+p[k][2]*(wet-dry);
    }
    for(i=0;i<FROST_REVERB_LINES;++i){s->position[i]=position[i];s->valid[i]=valid[i];}
    for(i=0;i<FROST_REVERB_COMBS;++i)s->damped[i]=damped[i];
}
