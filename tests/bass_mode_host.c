/* INSTR (GTR / BASS) mode tests: one type at a time, through the registry's sample entry or the
 * type's settled block entry in chunks, with every parameter set by the caller (tests/test_bass_mode.py). */
#include "new_effects_host.c"
static FrostBlockFn bm_block(unsigned type)
{
    switch(type){
    case FROST_TS:return frost_ts_block;case FROST_BD2:return frost_bd2_block;case FROST_KLON:return frost_klon_block;
    case FROST_BLUESBREAKER:return frost_bluesbreaker_block;case FROST_OCD:return frost_ocd_block;case FROST_RAT:return frost_rat_block;
    case FROST_DISTPLUS:return frost_distplus_block;case FROST_SD1:return frost_sd1_block;case FROST_CALI_EQ:return frost_cali_eq_block;case FROST_MT2:return frost_mt2_block;case FROST_HM2:return frost_hm2_block;
    case FROST_FZ2:return frost_fz2_block;case FROST_VINTAGE_FUZZ:return frost_vintage_fuzz_block;case FROST_MUFF:return frost_muff_block;
    case FROST_CLIPPER:return frost_clipper_block;case FROST_OCTAVIA:return frost_octavia_block;case FROST_TIMMY:return frost_timmy_block;
    case FROST_PHASE90:return frost_phase90_block;case FROST_MISTRESS:return frost_mistress_block;case FROST_M117:return frost_m117_block;
    case FROST_UNIVIBE:return frost_univibe_block;case FROST_VB2:return frost_vb2_block;case FROST_FOXX:return frost_foxx_block;
    case FROST_ROTARY:return frost_rotary_block;case FROST_ENSEMBLE:return frost_ensemble_block;case FROST_FLUTTER:return frost_flutter_block;
    case FROST_OPTO:return frost_opto_block;case FROST_WAH:return frost_wah_block;case FROST_AUTOWAH:return frost_autowah_block;
    case FROST_FILTRAMP:return frost_filtramp_block;case FROST_CHORUS:return frost_chorus_block;
    default:return 0;
    }
}
API int bm_has_block(unsigned type){return bm_block(type)!=0;}
/* Reset the type (fresh workspace), set n parameters, render. chunk 0: the registry's per-sample entry. */
/* The engine's ENGAGE input (current[FROST_PARAMETERS]): 0 unless a test sets it (VB2 ramps its depth only while engaged). */
static float bm_engage;
API void bm_set_engage(float v){bm_engage=v;}
API int bm_render(unsigned type,const float *p,unsigned np,const float *x,float *y,unsigned n,unsigned chunk)
{
    const FrostEffect *d=frost_effect_find(type);FrostBlockFn blk=bm_block(type);unsigned i;
    if(!d || np>FROST_PARAMETERS || (chunk && !blk))return 0;
    memset(&ne_instance,0,sizeof ne_instance);memset(&ne_mod,0,sizeof ne_mod);memset(&ne_delay,0,sizeof ne_delay);
    ne_reset(type);
    for(i=0;i<FROST_PARAMETERS;++i)ne_instance.current[i]=i<np?p[i]:0.0f;
    ne_instance.current[FROST_PARAMETERS]=bm_engage;
    if(!chunk){for(i=0;i<n;++i)y[i]=d->sample(&ne_instance.state,x[i],ne_instance.current);return 1;}
    for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;blk(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}
    return 1;
}
/* Goes on from the last render's state (no reset) with new knobs: a switch that acts on its change (FILTRAMP's HOLD). */
API int bm_continue(unsigned type,const float *p,unsigned np,const float *x,float *y,unsigned n,unsigned chunk)
{
    const FrostEffect *d=frost_effect_find(type);FrostBlockFn blk=bm_block(type);unsigned i;
    if(!d || np>FROST_PARAMETERS || (chunk && !blk))return 0;
    for(i=0;i<FROST_PARAMETERS;++i)ne_instance.current[i]=i<np?p[i]:0.0f;
    ne_instance.current[FROST_PARAMETERS]=bm_engage;
    if(!chunk){for(i=0;i<n;++i)y[i]=d->sample(&ne_instance.state,x[i],ne_instance.current);return 1;}
    for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;blk(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}
    return 1;
}
