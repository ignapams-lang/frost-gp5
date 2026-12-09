#include "reverb.h"
#include "../../engine/hot_code.h"
#include "voicing.h"
FROST_HOT_TABLE const unsigned frost_reverb_lengths[FROST_REVERB_LINES]={1009u,1153u,1289u,1423u,149u,211u};
FROST_HOT static float reverb_limit(float x)
{return x>16.0f?16.0f:x< -16.0f?-16.0f:x;}
void frost_reverb_reset(FrostReverb *s)
{
    unsigned i;
    for(i=0;i<FROST_REVERB_LINES;++i)s->position[i]=s->valid[i]=0;
    for(i=0;i<FROST_REVERB_COMBS;++i)s->damped[i]=0.0f;
    if(FROST_REVERB_VOICING){for(i=0;i<6;++i)s->model.z[i]=0.0f;s->model.z[6]=-1.0f;s->model.z[11]=0.0f;s->model.z[12]=1.0f;}
}
FROST_HOT static void reverb_write(FrostReverb *s,unsigned line,unsigned offset,float value)
{
    unsigned length=frost_reverb_lengths[line];
    s->samples[offset+s->position[line]]=reverb_limit(value);
    if(++s->position[line]==length)s->position[line]=0;
    if(s->valid[line]<length)++s->valid[line];
}
/* Fractional-delay reads for the modulated FDN taps: delay is in samples
 * (1..length-1), position is the next-write slot, and validity is the count
 * of samples written since reset, so unwritten (poisoned) slots never read. */
FROST_VOICE_INLINE float reverb_read_delay(const float *line,unsigned length,unsigned position,unsigned valid,unsigned delay)
{if(!delay||valid<delay)return 0.0f;return line[position>=delay?position-delay:position+length-delay];}
FROST_VOICE_INLINE float reverb_read_frac(const float *line,unsigned length,unsigned position,unsigned valid,float delay)
{unsigned d=(unsigned)delay;float frac=delay-(float)d;
float a=reverb_read_delay(line,length,position,valid,d);
float b=reverb_read_delay(line,length,position,valid,d+1u);
return a+frac*(b-a);}
#if defined(__arm__) && defined(GP5_FIRMWARE)
/* 27b target: the block form is bitwise equal to this function for every
 * chunk size, including 1 (host test rv_block_matches_sample against the
 * original below); one copy of the network code bounds DSP flash. */
FROST_HOT float frost_reverb_sample(FrostReverb *s,float input,const float *p)
{float y;frost_reverb_block(s,&input,&y,1u,(const float (*)[3])p);return y;}
#else
/* Host form of the Hadamard FDN (see the block form below; this body only
 * compiles in voicing builds, as the ARM form above delegates to the
 * block): input diffusers first, then the coupled lines. The two former
 * output allpasses now smear the excitation with alternating gains, tabs 0
 * and 2 read through the gentle modulation, and the output taps alternate
 * in sign, each line's decay being its equal-rate gain g_i. */
FROST_HOT float frost_reverb_sample(FrostReverb *s,float input,const float *p)
{
    unsigned i,off[FROST_REVERB_LINES],offset=0;
    float dry=input,a=1.0f-0.95f*p[1],fb[4],f[4],wet;
    for(i=0;i<FROST_REVERB_LINES;++i){off[i]=offset;offset+=frost_reverb_lengths[i];}
    input=frost_reverb_send(s->model.z,input);
    frost_reverb_comb_gains(&s->model.z[6],p[0]);
    {const float ap_gain[2]={0.6f,-0.6f};unsigned j;
    for(j=0;j<2;++j){unsigned ap=4u+j,length=frost_reverb_lengths[ap];
        float d=reverb_read_delay(s->samples+off[ap],length,s->position[ap],s->valid[ap],length);
        float o=d-ap_gain[j]*input;
        reverb_write(s,ap,off[ap],input+ap_gain[j]*o);
        input=o;}}
    {float mod=frost_reverb_mod(&s->model.z[11])*10.0f;
    for(i=0;i<FROST_REVERB_COMBS;++i){
        unsigned length=frost_reverb_lengths[i];float d;
        if(i==0)d=reverb_read_frac(s->samples+off[0],length,s->position[0],s->valid[0],(float)length-12.0f+mod);
        else if(i==2)d=reverb_read_frac(s->samples+off[2],length,s->position[2],s->valid[2],(float)length-12.0f-mod);
        else d=reverb_read_delay(s->samples+off[i],length,s->position[i],s->valid[i],length);
        s->damped[i]+=a*(d-s->damped[i]);
        fb[i]=frost_reverb_bass(&s->model.z[2+i],s->damped[i],1.0f-s->model.z[7+i]);
        f[i]=s->model.z[7+i]*fb[i];
    }}
    frost_reverb_hadamard(f,0.25f*input);
    for(i=0;i<FROST_REVERB_COMBS;++i)reverb_write(s,i,off[i],f[i]);
    wet=0.25f*(fb[0]-fb[1]+fb[2]-fb[3]);
    wet=reverb_limit(wet);
    return dry+p[2]*(wet-dry);
}
#endif
#if FROST_REVERB_VOICING
/* FDN block form: one per-sample loop over the whole network, because the
 * Hadamard mix couples the four lines every sample (the Schroeder
 * line-major loops below no longer apply). Line pointers, positions,
 * validity counts and damping states stay in locals and are written back
 * at block end; per-sample arithmetic and order match frost_reverb_sample
 * exactly, so outputs and written-back state are bit-identical. */
FROST_HOT FROST_REVERB_FLOAT_AUDIO void frost_reverb_block(FrostReverb *s,const float *in,float *out,unsigned n,const float (*p)[3])
{
    float *line[FROST_REVERB_LINES],damped[FROST_REVERB_COMBS];
    unsigned position[FROST_REVERB_LINES],valid[FROST_REVERB_LINES],i,k,offset=0;
    for(i=0;i<FROST_REVERB_LINES;++i){line[i]=s->samples+offset;offset+=frost_reverb_lengths[i];position[i]=s->position[i];valid[i]=s->valid[i];}
    for(i=0;i<FROST_REVERB_COMBS;++i)damped[i]=s->damped[i];
    for(k=0;k<n;++k){
        float dry=in[k],input=dry,wet,fb[4],f[4];
        float a=1.0f-0.95f*p[k][1];
        input=frost_reverb_send(s->model.z,input);
        frost_reverb_comb_gains(&s->model.z[6],p[k][0]);
        {const float ap_gain[2]={0.6f,-0.6f};unsigned j;
        for(j=0;j<2;++j){unsigned ap=4u+j,length=frost_reverb_lengths[ap];
            float d=reverb_read_delay(line[ap],length,position[ap],valid[ap],length);
            float o=d-ap_gain[j]*input;
            line[ap][position[ap]]=reverb_limit(input+ap_gain[j]*o);
            if(++position[ap]==length)position[ap]=0;
            if(valid[ap]<length)++valid[ap];
            input=o;}}
        {float mod=frost_reverb_mod(&s->model.z[11])*10.0f;
        for(i=0;i<FROST_REVERB_COMBS;++i){
            unsigned length=frost_reverb_lengths[i];float d;
            if(i==0)d=reverb_read_frac(line[0],length,position[0],valid[0],(float)length-12.0f+mod);
            else if(i==2)d=reverb_read_frac(line[2],length,position[2],valid[2],(float)length-12.0f-mod);
            else d=reverb_read_delay(line[i],length,position[i],valid[i],length);
            damped[i]+=a*(d-damped[i]);
            fb[i]=frost_reverb_bass(&s->model.z[2+i],damped[i],1.0f-s->model.z[7+i]);
            f[i]=s->model.z[7+i]*fb[i];
        }}
        frost_reverb_hadamard(f,0.25f*input);
        for(i=0;i<FROST_REVERB_COMBS;++i){
            unsigned length=frost_reverb_lengths[i];
            line[i][position[i]]=reverb_limit(f[i]);
            if(++position[i]==length)position[i]=0;
            if(valid[i]<length)++valid[i];
        }
        wet=0.25f*(fb[0]-fb[1]+fb[2]-fb[3]);
        wet=reverb_limit(wet);
        out[k]=dry+p[k][2]*(wet-dry);
    }
    for(i=0;i<FROST_REVERB_LINES;++i){s->position[i]=position[i];s->valid[i]=valid[i];}
    for(i=0;i<FROST_REVERB_COMBS;++i)s->damped[i]=damped[i];
}
#else
/* 26a steady state: once every line has filled (valid==length, which then
 * never changes), the per-sample warm-up branches are dead and the ring wrap
 * happens at most once per chunk per line. Same per-sample arithmetic in the
 * same order as below, so outputs and state are bit-identical. */
FROST_HOT static int reverb_steady(const FrostReverb *s)
{
    unsigned i;
    for(i=0;i<FROST_REVERB_LINES;++i)if(s->valid[i]<frost_reverb_lengths[i])return 0;
    return 1;
}
/* 30b: executes from VARS RAM (FROST_DSP_RAM). Its delay lines are in LARGE, like
 * RV-6's, whose loop measured ~30% faster from RAM on the pedal (30a). */
FROST_HOT FROST_REVERB_FLOAT_DSP static void reverb_block_steady(FrostReverb *s,const float *in,float *out,unsigned n,const float (*p)[3])
{
    float wet[FROST_REVERB_CHUNK],send[FROST_REVERB_CHUNK],g[FROST_REVERB_CHUNK][4];unsigned i,k,offset=0;
    for(k=0;k<n;++k){wet[k]=0.0f;send[k]=FROST_REVERB_VOICING?frost_reverb_send(s->model.z,in[k]):in[k];
        if(FROST_REVERB_VOICING){frost_reverb_comb_gains(&s->model.z[6],p[k][0]);g[k][0]=s->model.z[7];g[k][1]=s->model.z[8];g[k][2]=s->model.z[9];g[k][3]=s->model.z[10];}}
    for(i=0;i<FROST_REVERB_COMBS;++i){
        const unsigned length=frost_reverb_lengths[i];
        float *line=s->samples+offset,damped=s->damped[i];
        unsigned position=s->position[i];
        for(k=0;k<n;){
            unsigned end=k+(length-position);float *q=line+position;
            if(end>n)end=n;
            position+=end-k;
            for(;k<end;++k,++q){
                float a=1.0f-0.95f*p[k][1],delayed=*q;
                damped+=a*(delayed-damped);
                float feedback=damped;
                float gain=FROST_REVERB_VOICING?g[k][i]:p[k][0];
                if(FROST_REVERB_VOICING)feedback=frost_reverb_bass(&s->model.z[2+i],feedback,1.0f-gain);
                *q=reverb_limit(0.25f*send[k]+gain*feedback);
                wet[k]+=delayed;
            }
            if(position==length)position=0;
        }
        s->damped[i]=damped;s->position[i]=position;offset+=length;
    }
    for(k=0;k<n;++k)wet[k]*=0.25f;
    for(;i<FROST_REVERB_LINES;++i){
        const unsigned length=frost_reverb_lengths[i];
        float *line=s->samples+offset;unsigned position=s->position[i];
        for(k=0;k<n;){
            unsigned end=k+(length-position);float *q=line+position;
            if(end>n)end=n;
            position+=end-k;
            for(;k<end;++k,++q){
                float delayed=*q,output=delayed-0.5f*wet[k];
                *q=reverb_limit(wet[k]+0.5f*output);
                wet[k]=output;
            }
            if(position==length)position=0;
        }
        s->position[i]=position;offset+=length;
    }
    for(k=0;k<n;++k){float w=reverb_limit(wet[k]);out[k]=in[k]+p[k][2]*(w-in[k]);}
}
FROST_HOT FROST_REVERB_FLOAT_AUDIO void frost_reverb_block(FrostReverb *s,const float *in,float *out,unsigned n,const float (*p)[3])
{
    float wet[FROST_REVERB_CHUNK],send[FROST_REVERB_CHUNK],g[FROST_REVERB_CHUNK][4];unsigned i,k,offset=0;
    if(reverb_steady(s)){reverb_block_steady(s,in,out,n,p);return;}
    for(k=0;k<n;++k){wet[k]=0.0f;send[k]=FROST_REVERB_VOICING?frost_reverb_send(s->model.z,in[k]):in[k];
        if(FROST_REVERB_VOICING){frost_reverb_comb_gains(&s->model.z[6],p[k][0]);g[k][0]=s->model.z[7];g[k][1]=s->model.z[8];g[k][2]=s->model.z[9];g[k][3]=s->model.z[10];}}
    for(i=0;i<FROST_REVERB_COMBS;++i){
        const unsigned length=frost_reverb_lengths[i];
        float *line=s->samples+offset,damped=s->damped[i];
        unsigned position=s->position[i],valid=s->valid[i];
        for(k=0;k<n;++k){
            float a=1.0f-0.95f*p[k][1],delayed=valid<length?0.0f:line[position];
            damped+=a*(delayed-damped);
            float feedback=damped;
            float gain=FROST_REVERB_VOICING?g[k][i]:p[k][0];
            if(FROST_REVERB_VOICING)feedback=frost_reverb_bass(&s->model.z[2+i],feedback,1.0f-gain);
            line[position]=reverb_limit(0.25f*send[k]+gain*feedback);
            if(++position==length)position=0;
            if(valid<length)++valid;
            wet[k]+=delayed;
        }
        s->damped[i]=damped;s->position[i]=position;s->valid[i]=valid;offset+=length;
    }
    for(k=0;k<n;++k)wet[k]*=0.25f;
    for(;i<FROST_REVERB_LINES;++i){
        const unsigned length=frost_reverb_lengths[i];
        float *line=s->samples+offset;unsigned position=s->position[i],valid=s->valid[i];
        for(k=0;k<n;++k){
            float delayed=valid<length?0.0f:line[position],output=delayed-0.5f*wet[k];
            line[position]=reverb_limit(wet[k]+0.5f*output);
            if(++position==length)position=0;
            if(valid<length)++valid;
            wet[k]=output;
        }
        s->position[i]=position;s->valid[i]=valid;offset+=length;
    }
    for(k=0;k<n;++k){float w=reverb_limit(wet[k]);out[k]=in[k]+p[k][2]*(w-in[k]);}
}
#endif
