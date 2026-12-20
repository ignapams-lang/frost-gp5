/* Host fixture for the pedal-inspired model library: two independent chains
 * with their own workspaces, guarded (stage-major) and reference processing,
 * native preset capture/recall and registry metadata. No production hooks. */
#define FROST_HOST_REFERENCE
#include "../engine/bundle.c"
#include "../firmware/protocol/slots.c"
#include "../firmware/protocol/route_large.c"
#include "../firmware/protocol/preset_transfer.c"
#include "../firmware/protocol/preset_read.c"
#include <string.h>
#include "block_reference.h"
#if defined(_WIN32)
#define API __declspec(dllexport)
#else
#define API __attribute__((visibility("default")))
#endif
typedef struct {
    FrostChain chain;FrostDelay delay;FrostModulation mod[FROST_MOD_WORKSPACES];FrostReverb reverb;
    FrostSlotProtocol protocol;FrostPresetTransfer transfer;uint8_t reply[48];
} Fixture;
static Fixture fx[2];
static FrostPreset snapshot;
API unsigned lib_effect_count(void){return FROST_EFFECTS;}
API unsigned lib_parameter_count(unsigned type){const FrostEffect *d=frost_effect_find(type);return d?d->parameter_count:0;}
API const char *lib_name(unsigned type){const FrostEffect *d=frost_effect_find(type);return d?d->name:0;}
API const char *lib_parameter_name(unsigned type,unsigned p){const FrostEffect *d=frost_effect_find(type);return d && p<d->parameter_count?d->parameters[p].name:0;}
API float lib_bound(unsigned type,unsigned p,unsigned field)
{const FrostEffect *d=frost_effect_find(type);const FrostParameter *v;if(!d || p>=d->parameter_count)return -1e9f;v=&d->parameters[p];
 return field==0?v->minimum:field==1?v->maximum:field==2?v->initial:(float)v->flags;}
API unsigned lib_workspace(unsigned type){return frost_type_workspace(type);}
API unsigned lib_category(unsigned type){return frost_type_category(type);}
API unsigned lib_instance_bytes(void){return sizeof(FrostInstance);}
API unsigned lib_state_bytes(void){return sizeof(FrostEffectState);}
API unsigned lib_chain_bytes(void){return sizeof(FrostChain);}
API unsigned lib_delay_bytes(void){return sizeof(FrostDelay);}
API unsigned lib_mod_bytes(void){return sizeof(FrostModulation);}
API unsigned lib_reverb_bytes(void){return sizeof(FrostReverb);}
API unsigned lib_rv6_samples(unsigned mode){return frost_rv6_mode_samples(mode);}
/* 27a: block vs per-sample RV-6, bitwise, through warmup, all modes, TIME/
 * TONE/LEVEL/mode changes between blocks and steady wraps. -1 = identical. */
static FrostReverb rv6_wa,rv6_wb;
API int lib_rv6_block_matches(unsigned total,unsigned seed)
{
    FrostReverbModel a={&rv6_wa},b={&rv6_wb};unsigned i=0,k,n;uint32_t r=seed*2654435761u+1u;
    float in[64],ya[64],yb[64],p[4]={50.0f,50.0f,50.0f,1.0f};
    memset(&rv6_wa,0,sizeof rv6_wa);memset(&rv6_wb,0,sizeof rv6_wb);
    /* Stale workspace contents (e.g. a previous reverb-class model) must never
     * be heard: the reference masks them by validity, 27b by zero-filling. */
    for(k=0;k<FROST_REVERB_SAMPLES;++k)rv6_wa.samples[k]=rv6_wb.samples[k]=0.25f+(float)(k%7u);
    frost_rv6_reset(&a);frost_rv6_reset(&b);
    while(i<total){
        r=r*1664525u+1013904223u;n=1u+(r>>26)%64u;if(n>total-i)n=total-i;
        if(((r>>8)&63u)==0)p[3]=(float)((r>>16)%5u);
        if(((r>>9)&15u)==0)p[2]=(float)((r>>12)%101u);
        if(((r>>10)&15u)==0)p[1]=(float)((r>>14)%101u)+0.25f;
        if(((r>>11)&15u)==0)p[0]=(float)((r>>18)%101u);
        for(k=0;k<n;++k)in[k]=(i+k)%4000u<3?0.9f:0.3f*(float)((int)((i+k)*7919u%2001u)-1000)/1000.0f;
        for(k=0;k<n;++k)ya[k]=frost_rv6_sample_reference(&a,in[k],p);
        if(n&1u)for(k=0;k<n;++k)yb[k]=frost_rv6_sample(&b,in[k],p);
        else frost_rv6_block(&b,in,yb,n,p);
        for(k=0;k<n;++k)if(memcmp(&ya[k],&yb[k],sizeof(float)))return (int)(i+k);
        i+=n;
    }
    /* 27b: buffers may differ only in never-readable slots (zero-filled vs
     * stale); positions and filter/phase state must match exactly. */
    if(memcmp(rv6_wa.model.position,rv6_wb.model.position,sizeof rv6_wa.model.position) ||
       memcmp(rv6_wa.model.z,rv6_wb.model.z,sizeof rv6_wa.model.z))return 2000000000;
    return -1;
}
/* 9-slot work: the TS, DIGI and CHORUS block entries against their per-sample
 * kernels (random chunk lengths, knob changes between chunks, HOLD for DIGI).
 * Returns -1 when every output sample and the final state match bit for bit. */
static FrostDelay blk_da,blk_db;static FrostModulation blk_ma,blk_mb;
API int lib_block_matches(unsigned type,unsigned total,unsigned seed)
{
    FrostEffectState a,b;unsigned i=0,k,n;uint32_t r=seed*2654435761u+1u;float in[64],ya[64],yb[64],p[8]={50,50,50,0,0,0,0,0};
    memset(&a,0,sizeof a);memset(&b,0,sizeof b);
    if(type==FROST_DD3){memset(&blk_da,0,sizeof blk_da);memset(&blk_db,0,sizeof blk_db);a.dd3.ring=&blk_da;b.dd3.ring=&blk_db;frost_dd3_reset(&a.dd3);frost_dd3_reset(&b.dd3);p[2]=120.0f;}
    else if(type==FROST_CHORUS){memset(&blk_ma,0,sizeof blk_ma);memset(&blk_mb,0,sizeof blk_mb);a.modulation=&blk_ma;b.modulation=&blk_mb;p[0]=1.3f;p[1]=0.6f;p[2]=0.5f;}
    else if(type!=FROST_TS)return -2;
    while(i<total){
        r=r*1664525u+1013904223u;n=1u+(r>>26)%64u;if(n>total-i)n=total-i;
        if(((r>>9)&15u)==0){
            if(type==FROST_CHORUS){p[0]=0.05f+(float)((r>>12)%496u)*0.01f;p[1]=(float)((r>>14)%101u)*0.01f;p[2]=(float)((r>>18)%101u)*0.01f;}
            else{p[0]=(float)((r>>12)%101u);p[1]=(float)((r>>14)%101u)+0.25f;p[2]=type==FROST_DD3?13.0f+(float)((r>>16)%788u):(float)((r>>18)%101u);}
        }
        if(((r>>10)&31u)==0)p[3]=p[3]>0.5f?0.0f:1.0f;   /* TS MODEL / DIGI HOLD */
        for(k=0;k<n;++k)in[k]=(i+k)%4000u<3?0.9f:0.3f*(float)((int)((i+k)*7919u%2001u)-1000)/1000.0f;
        if(type==FROST_TS){for(k=0;k<n;++k)ya[k]=frost_ts_sample(&a.drive,in[k],p);frost_ts_block(&b,in,yb,n,p,0);}
        else if(type==FROST_DD3){for(k=0;k<n;++k)ya[k]=frost_dd3_sample(&a.dd3,in[k],p);frost_dd3_block(&b,in,yb,n,p,0);}
        else{for(k=0;k<n;++k)ya[k]=frost_chorus_slot_sample(&a,in[k],p);frost_chorus_block(&b,in,yb,n,p,0);}   /* p[3] toggles INSTR */
        for(k=0;k<n;++k)if(memcmp(&ya[k],&yb[k],sizeof(float)))return (int)(i+k);
        i+=n;
    }
    if(type==FROST_TS && memcmp(&a.drive,&b.drive,sizeof a.drive))return 2000000000;
    if(type==FROST_DD3 && (memcmp(&blk_da,&blk_db,sizeof blk_da) || memcmp(&a.dd3.distance,&b.dd3.distance,sizeof a.dd3-sizeof a.dd3.ring)))return 2000000001;
    if(type==FROST_CHORUS && (memcmp(&blk_ma,&blk_mb,sizeof blk_ma) || memcmp(&a.chorus.blp,&b.chorus.blp,sizeof a.chorus.blp)))return 2000000002;
    return -1;
}
/* 9-slot round 2: the block entries of overlay types against the type's per-sample
 * entry through the effect table (random chunks, random in-range knobs from the
 * descriptor, changed between chunks). -1 = every sample and the state match. */
static int blk_mod_type(unsigned type){return type==FROST_MISTRESS||type==FROST_M117||type==FROST_VB2;}
static FrostBlockFn blk_entry(unsigned type)
{
    switch(type){
    case FROST_BD2:return frost_bd2_block;case FROST_KLON:return frost_klon_block;
    case FROST_BLUESBREAKER:return frost_bluesbreaker_block;case FROST_RAT:return frost_rat_block;
    case FROST_DISTPLUS:return frost_distplus_block;
    case FROST_TS:return frost_ts_block;case FROST_DD3:return frost_dd3_block;case FROST_GE9:return frost_ge9_block;case FROST_BASSEQ:return frost_basseq_block;
    case FROST_OCD:return frost_ocd_block;case FROST_MT2:return frost_mt2_block;case FROST_HM2:return frost_hm2_block;
    case FROST_FZ2:return frost_fz2_block;case FROST_TAPE:return frost_tape_block;case FROST_DM2:return frost_dm2_block;
    case FROST_ACOUSTIC:return frost_acoustic_block;case FROST_VINTAGE_FUZZ:return frost_vintage_fuzz_block;
    case FROST_UNIVIBE:return frost_univibe_block;case FROST_MUFF:return frost_muff_block;
    case FROST_PHASE90:return frost_phase90_block;case FROST_TR2:return frost_tr2_block;
    case FROST_MISTRESS:return frost_mistress_block;case FROST_M117:return frost_m117_block;case FROST_VB2:return frost_vb2_block;
    case FROST_NS1X:return frost_ns1x_block;case FROST_MULTIBAND:return frost_multiband_block;
    case FROST_AUTOWAH:return frost_autowah_block;case FROST_FOXX:return frost_foxx_block;
    case FROST_ROTARY:return frost_rotary_block;case FROST_RINGMOD:return frost_ringmod_block;
    case FROST_HARMTREM:return frost_harmtrem_block;case FROST_SWELL:return frost_swell_block;
    case FROST_SD1:return frost_sd1_block;case FROST_CALI_EQ:return frost_cali_eq_block;
    default:return 0;
    }
}
API int lib_block_entry_matches(unsigned type,unsigned total,unsigned seed)
{
    const FrostEffect *d=frost_effect_find(type);FrostBlockFn blk=blk_entry(type);FrostEffectState a,b;
    unsigned i=0,k,n,j;uint32_t r=seed*2654435761u+1u;float in[64],ya[64],yb[64],p[FROST_PARAMETERS+1]={0};
    if(!d || !blk)return -2;
    memset(&a,0,sizeof a);memset(&b,0,sizeof b);memset(&blk_da,0,sizeof blk_da);memset(&blk_db,0,sizeof blk_db);
    memset(&blk_ma,0,sizeof blk_ma);memset(&blk_mb,0,sizeof blk_mb);
    if(frost_type_is_delay(type)){a.delay=&blk_da;b.delay=&blk_db;}
    if(blk_mod_type(type)){a.mod.ring=&blk_ma;b.mod.ring=&blk_mb;}
    d->reset(&a);d->reset(&b);
    for(j=0;j<d->parameter_count;++j)p[j]=d->parameters[j].initial;
    while(i<total){
        r=r*1664525u+1013904223u;n=1u+(r>>26)%64u;if(n>total-i)n=total-i;
        if(((r>>9)&7u)==0)for(j=0;j<d->parameter_count;++j){
            const FrostParameter *q=&d->parameters[j];r=r*1664525u+1013904223u;
            p[j]=q->minimum+(q->maximum-q->minimum)*(float)(r>>8)*(1.0f/16777216.0f);
            if(q->flags&FROST_PARAM_STEPPED)p[j]=(float)(int)(p[j]+0.5f);
            if(p[j]>q->maximum)p[j]=q->maximum;
        }
        for(k=0;k<n;++k)in[k]=(i+k)%4000u<3?0.9f:0.3f*(float)((int)((i+k)*7919u%2001u)-1000)/1000.0f;
        for(k=0;k<n;++k)ya[k]=d->sample(&a,in[k],p);
        blk(&b,in,yb,n,p,0);
        for(k=0;k<n;++k)if(memcmp(&ya[k],&yb[k],sizeof(float)))return (int)(i+k);
        i+=n;
    }
    if(blk_mod_type(type)){if(memcmp(&blk_ma,&blk_mb,sizeof blk_ma))return 2000000002;b.mod.ring=a.mod.ring;}
    if(memcmp(&a,&b,sizeof a) && !frost_type_is_delay(type))return 2000000000;
    if(frost_type_is_delay(type) && memcmp(&blk_da,&blk_db,sizeof blk_da))return 2000000001;
    return -1;
}
/* fx/dsp-efficiency: the new block entries against verbatim copies of the
 * per-sample kernels they replaced (tests/block_reference.h, taken from
 * 858ec28). Random chunks, random in-range knobs and a toggling ENGAGE input;
 * -1 = every output sample and the final state (rings included) match. */
static int blk_has_ref(unsigned type)
{
    switch(type){
    case FROST_PHASE90:case FROST_TR2:case FROST_MISTRESS:case FROST_M117:case FROST_VB2:case FROST_NS1X:case FROST_MULTIBAND:
    case FROST_AUTOWAH:case FROST_FOXX:case FROST_ROTARY:case FROST_RINGMOD:case FROST_HARMTREM:case FROST_SWELL:case FROST_SD1:case FROST_CALI_EQ:return 1;
    default:return 0;
    }
}
static float blk_ref(unsigned type,FrostEffectState *s,float x,const float *p)
{
    switch(type){
    case FROST_PHASE90:return ref_phase90_sample((FrostPhase90 *)s,x,p);case FROST_TR2:return ref_tr2_sample((FrostTR2 *)s,x,p);
    case FROST_MISTRESS:return ref_mistress_sample((FrostModState *)s,x,p);case FROST_M117:return ref_m117_sample((FrostModState *)s,x,p);
    case FROST_VB2:return ref_vb2_sample((FrostModState *)s,x,p);
    case FROST_NS1X:return ref_ns1x_sample((FrostNS1X *)s,x,p);case FROST_MULTIBAND:return ref_multiband_sample((FrostMultiband *)s,x,p);
    case FROST_AUTOWAH:return ref_autowah_sample((FrostAutowah *)s,x,p);case FROST_FOXX:return ref_foxx_sample((FrostFoxx *)s,x,p);
    case FROST_ROTARY:return ref_rotary_sample((FrostRotary *)s,x,p);case FROST_RINGMOD:return ref_ringmod_sample((FrostRingMod *)s,x,p);
    case FROST_HARMTREM:return ref_harmtrem_sample((FrostHarmTrem *)s,x,p);
    case FROST_SD1:return ref_sd1_sample((FrostDrive2 *)s,x,p);case FROST_CALI_EQ:return ref_cali_eq_sample((FrostCaliEq *)s,x,p);default:return ref_swell_sample((FrostSwell *)s,x,p);
    }
}
API int lib_block_reference_matches(unsigned type,unsigned total,unsigned seed)
{
    const FrostEffect *d=frost_effect_find(type);FrostBlockFn blk=blk_entry(type);FrostEffectState a,b;
    unsigned i=0,k,n,j;uint32_t r=seed*2654435761u+1u;float in[64],ya[64],yb[64],p[FROST_PARAMETERS+1]={0};
    if(!d || !blk || !blk_has_ref(type))return -2;
    memset(&a,0,sizeof a);memset(&b,0,sizeof b);memset(&blk_ma,0,sizeof blk_ma);memset(&blk_mb,0,sizeof blk_mb);
    if(blk_mod_type(type)){a.mod.ring=&blk_ma;b.mod.ring=&blk_mb;}
    d->reset(&a);d->reset(&b);
    for(j=0;j<d->parameter_count;++j)p[j]=d->parameters[j].initial;
    p[FROST_PARAMETERS]=1.0f;
    while(i<total){
        r=r*1664525u+1013904223u;n=1u+(r>>26)%64u;if(n>total-i)n=total-i;
        if(((r>>9)&7u)==0)for(j=0;j<d->parameter_count;++j){
            const FrostParameter *q=&d->parameters[j];r=r*1664525u+1013904223u;
            p[j]=q->minimum+(q->maximum-q->minimum)*(float)(r>>8)*(1.0f/16777216.0f);
            if(q->flags&FROST_PARAM_STEPPED)p[j]=(float)(int)(p[j]+0.5f);
            if(p[j]>q->maximum)p[j]=q->maximum;
            if(!strcmp(q->name,"INSTR") && type!=FROST_SD1 && type!=FROST_CALI_EQ)p[j]=0.0f;   /* the older references are the GTR kernels from before INSTR (SD1's and CALI EQ's have it) */
        }
        if(((r>>11)&15u)==0)p[FROST_PARAMETERS]=p[FROST_PARAMETERS]>0.5f?0.0f:1.0f;
        for(k=0;k<n;++k)in[k]=(i+k)%4000u<3?0.9f:0.3f*(float)((int)((i+k)*7919u%2001u)-1000)/1000.0f;
        for(k=0;k<n;++k)ya[k]=blk_ref(type,&a,in[k],p);
        blk(&b,in,yb,n,p,0);
        for(k=0;k<n;++k)if(memcmp(&ya[k],&yb[k],sizeof(float)))return (int)(i+k);
        i+=n;
    }
    if(blk_mod_type(type)){if(memcmp(&blk_ma,&blk_mb,sizeof blk_ma))return 2000000002;b.mod.ring=a.mod.ring;}
    if(memcmp(&a,&b,sizeof a))return 2000000000;
    return -1;
}
/* A slot's union survives model replacement. Matching knob values must not
 * make the next drive reuse the previous drive's cached coefficients. */
API int lib_drive_reset_reuse(unsigned from,unsigned to)
{
    const FrostEffect *a=frost_effect_find(from),*b=frost_effect_find(to);
    FrostEffectState reused,fresh;float p[FROST_PARAMETERS+1]={50,50,50,0};unsigned i;
    memset(&reused,0,sizeof reused);memset(&fresh,0,sizeof fresh);
    a->reset(&reused);
    for(i=0;i<1024u;++i)(void)a->sample(&reused,0.2f*(float)((int)(i%31u)-15)/15.0f,p);
    b->reset(&reused);b->reset(&fresh);
    for(i=0;i<4096u;++i){
        float x=0.2f*(float)((int)(i%47u)-23)/23.0f;
        float y=b->sample(&reused,x,p),z=b->sample(&fresh,x,p);
        if(!(y>=-3.402823466e38f && y<=3.402823466e38f)||memcmp(&y,&z,sizeof y))return (int)i;
    }
    return -1;
}
API unsigned lib_spring_samples(void){return frost_spring_samples();}
API unsigned lib_reverb_capacity(void){return FROST_REVERB_SAMPLES;}
API float lib_ge9_centre(unsigned i){return i<FROST_GE9_BANDS?frost_ge9_centres[i]:0.0f;}
API float lib_basseq_centre(unsigned i){return i<FROST_BASSEQ_BANDS?frost_basseq_centres[i]:0.0f;}
API void lib_init(unsigned c)
{
    Fixture *f=&fx[c];memset(f,0,sizeof(*f));frost_chain_init(&f->chain);
    (void)frost_chain_bind_delay(&f->chain,&f->delay);(void)frost_chain_bind_modulation(&f->chain,f->mod);
    (void)frost_chain_bind_reverb(&f->chain,&f->reverb);frost_slots_init(&f->protocol);frost_preset_transfer_init(&f->transfer);
}
API int lib_configure(unsigned c,const unsigned *types,unsigned n){return frost_chain_configure(&fx[c].chain,types,n);}
API int lib_route(unsigned c,const unsigned *types,const unsigned *order,unsigned pre){return frost_chain_request_route(&fx[c].chain,types,order,pre);}
API int lib_set(unsigned c,unsigned slot,unsigned p,float v){return frost_chain_set(&fx[c].chain,slot,p,v);}
API int lib_enable(unsigned c,unsigned slot,unsigned on){return frost_chain_enable(&fx[c].chain,slot,on);}
API int lib_policy(unsigned c,unsigned slot,unsigned policy){return frost_chain_set_bypass_policy(&fx[c].chain,slot,policy);}
API unsigned lib_type(unsigned c,unsigned slot){return fx[c].chain.slots[slot].type;}
API float lib_target(unsigned c,unsigned slot,unsigned p){return fx[c].chain.slots[slot].target[p];}
API unsigned lib_faults(unsigned c){return fx[c].chain.faults;}
API unsigned lib_transition(unsigned c){return fx[c].chain.transition;}
API const void *lib_workspace_ptr(unsigned c,unsigned slot){return frost_instance_workspace(&fx[c].chain.slots[slot]);}
API const void *lib_mod_pool(unsigned c,unsigned i){return &fx[c].mod[i];}
/* Guarded production path in chunks; returns number of failed blocks. */
API unsigned lib_process(unsigned c,const float *x,float *y,unsigned n,unsigned chunk)
{
    unsigned i,bad=0;
    for(i=0;i<n;i+=chunk){unsigned k=n-i<chunk?n-i:chunk;if(!frost_chain_process_guarded(&fx[c].chain,x+i,y+i,k,0))++bad;}
    return bad;
}
/* beta.14 stereo: OUTPUT MODE, fold state (slot | ok<<8) and the guarded path
 * returning left/right (mid +/- side) per 64-sample block like the pedal. */
API void lib_stereo(unsigned output){frost_stereo_output=output;}
API unsigned lib_side_state(void){return frost_side_slot|(frost_side_route_ok<<8);}
API unsigned lib_process_stereo(unsigned c,const float *x,float *l,float *r,unsigned n)
{
    unsigned i,k,bad=0;
    for(i=0;i<n;i+=FROST_SIDE_BLOCK){
        unsigned m=n-i<FROST_SIDE_BLOCK?n-i:FROST_SIDE_BLOCK;
        if(!frost_chain_process_guarded(&fx[c].chain,x+i,l+i,m,0))++bad;
        for(k=0;k<m;++k){float side=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-side;l[i+k]+=side;}
    }
    return bad;
}
API unsigned lib_process_reference(unsigned c,const float *x,float *y,unsigned n,unsigned chunk)
{
    unsigned i,bad=0;
    for(i=0;i<n;i+=chunk){unsigned k=n-i<chunk?n-i:chunk;if(!frost_chain_process_guarded_reference(&fx[c].chain,x+i,y+i,k,0))++bad;}
    return bad;
}
API void lib_reset(unsigned c){unsigned i;for(i=0;i<FROST_SLOTS;++i)frost_instance_reset_history(&fx[c].chain.slots[i]);}
/* Native snapshot helpers. */
API int lib_capture(unsigned c){return frost_chain_capture_preset(&fx[c].chain,&snapshot);}
API int lib_recall(unsigned c){return frost_chain_request_preset(&fx[c].chain,&snapshot);}
API unsigned lib_snapshot_version(void){return snapshot.version;}
API float lib_snapshot_parameter(unsigned slot,unsigned p){return snapshot.parameters[slot][p];}
API void lib_snapshot_set_parameter(unsigned slot,unsigned p,float v){snapshot.parameters[slot][p]=v;}
API void lib_snapshot_set_version(unsigned v){snapshot.version=v;}
API void lib_snapshot_set_type(unsigned slot,unsigned t){snapshot.types[slot]=(uint8_t)t;}
API unsigned lib_snapshot_bytes(void){return sizeof(FrostPreset);}
/* Wire endpoints on the same fixture (slot 0x7f40, preset 0x7f43/0x7f44). */
API const uint8_t *lib_slot(unsigned c,const uint8_t *request,unsigned n)
{frost_slots_command(&fx[c].protocol,&fx[c].chain,request,n,fx[c].reply);return fx[c].reply;}
API const uint8_t *lib_upload(unsigned c,const uint8_t *request,unsigned n)
{frost_preset_command(&fx[c].transfer,&fx[c].protocol,&fx[c].chain,request,n,fx[c].reply);return fx[c].reply;}
API const uint8_t *lib_download(unsigned c,const uint8_t *request,unsigned n)
{frost_preset_read_command(&fx[c].protocol,&fx[c].chain,request,n,fx[c].reply);return fx[c].reply;}
API unsigned lib_revision(unsigned c){return fx[c].protocol.revision;}
/* Route write 0x7f42 through the flash original (large=0) or the LARGE copy. */
API const uint8_t *lib_route_write(unsigned c,unsigned large,const uint8_t *request,unsigned n)
{(large?frost_route_command_large:frost_route_command)(&fx[c].protocol,&fx[c].chain,request,n,fx[c].reply);return fx[c].reply;}
/* Chain route state for comparisons: pending/current types and order, pre_count, transition, fade. */
API unsigned lib_route_state(unsigned c,unsigned which,unsigned i)
{const FrostChain *s=&fx[c].chain;const FrostSlotProtocol *p=&fx[c].protocol;
 return which==0?s->slots[i].type:which==1?s->order[i]:which==2?s->pending_types[i]:which==3?s->pending_order[i]:which==4?s->pre_count:which==5?s->pending_pre_count:
 which==6?s->transition:which==7?s->fade_position:which==8?s->pending_policy_value:which==9?s->pending_policy_slot:which==10?s->pending_preset_active:which==11?p->revision:which==12?p->cached:p->last_write[i];}
API int lib_pending_valid(unsigned c){return preset_valid(&fx[c].chain,&fx[c].chain.pending_preset);}
API float lib_pending_parameter(unsigned c,unsigned slot,unsigned p){return fx[c].chain.pending_preset.parameters[slot][p];}
API unsigned lib_pending_field(unsigned c,unsigned which,unsigned i)
{const FrostPreset *p=&fx[c].chain.pending_preset;return which==0?p->version:which==1?p->types[i]:which==2?p->enabled[i]:which==3?p->ir_taps[i]:p->pre_count;}
