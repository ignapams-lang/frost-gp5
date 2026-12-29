#include "library_host.c"
#include "sl100_reference.h"
static FrostInstance ne_instance;
static FrostDelay ne_delay;
static FrostModulation ne_mod;   /* DOUBLER: the modulation ring */
API void ne_reset(unsigned type)
{frost_instance_init_workspace(&ne_instance,type,frost_type_is_delay(type)?(void *)&ne_delay:frost_type_is_modulation(type)?(void *)&ne_mod:0);}
/* beta.14 stereo: output mode / fold rule, and a render that returns left and
 * right (mid +/- side) in 64-sample blocks like the pedal. */
/* beta.14: SL-100 settled block kernel in 64-sample blocks (compare with ne_render). */
API void ne_render_sl100_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_sl100_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
API void ne_render_sl100_chunked(const float *x,float *y,unsigned n,unsigned chunk)
{unsigned i;if(!chunk)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_sl100_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
API void ne_render_sl100_reference(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;++i)y[i]=sl100_reference_sample(&ne_instance.state.sl100,x[i],ne_instance.current);}
API void ne_head_clip_pair(float *x,float bias)
{frost_head_clip2b(x,x+1,bias,216.0f*bias/(27.0f+9.0f*bias*bias),frost_soft_clip(bias));}
/* The mean one lead clip plays between inputs p and u (bias included), and its curve's ends and curvatures. */
API float ne_lead_mean(unsigned voice,unsigned clip,float u,float p,float *ends)
{const FrostLeadClip *c=&frost_lead_voice[voice].clip[clip];float f=frost_lead_curve(c,p);
 ends[0]=c->top;ends[1]=c->curve;ends[2]=c->low;ends[3]=c->low_curve;return frost_lead_clip(c,u,&p,&f,1u)/6.0f;}
API void ne_render_amphead_chunked(const float *x,float *y,unsigned n,unsigned chunk)
{unsigned i;if(!chunk)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_amphead_block(&ne_instance.state.amphead,x+i,y+i,m,ne_instance.current,0);}}
API void ne_stereo(unsigned output,unsigned route_ok){frost_stereo_output=output;frost_side_route_ok=route_ok;}
API void ne_render_stereo(const float *x,float *l,float *r,unsigned n)
{
    const FrostEffect *d=frost_effect_find(ne_instance.type);unsigned i,k;
    for(i=0;i<n;i+=FROST_SIDE_BLOCK){
        unsigned m=n-i<FROST_SIDE_BLOCK?n-i:FROST_SIDE_BLOCK;
        frost_side_begin();
        for(k=0;k<m;++k){float y=d->sample(&ne_instance.state,x[i+k],ne_instance.current);l[i+k]=r[i+k]=y;}
        if(frost_side_used)for(k=0;k<m;++k){l[i+k]+=frost_side[k];r[i+k]-=frost_side[k];}
    }
}
API int ne_set(unsigned p,float v)
{const FrostEffect *d=frost_effect_find(ne_instance.type);if(!d || p>=d->parameter_count || v<d->parameters[p].minimum || v>d->parameters[p].maximum)return 0;
 ne_instance.current[p]=v;return 1;}
API void ne_render(const float *x,float *y,unsigned n)
{const FrostEffect *d=frost_effect_find(ne_instance.type);unsigned i;for(i=0;i<n;++i)y[i]=d->sample(&ne_instance.state,x[i],ne_instance.current);}
/* effects/wah: the expression pedal position (0 = none, else 1 + MIDI value) and the
 * settled block entry in 64-sample blocks, as on the pedal. */
API void ne_expression(unsigned q){frost_expression_q=q;}
API void ne_render_wah_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_wah_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
/* effects/tape_sat: the settled block entry in 64-sample blocks, as on the pedal. */
API void ne_render_tapesat_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_tapesat_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
/* effects/freeze: the settled block entry in 64-sample blocks, as on the pedal. */
API void ne_render_freeze_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_freeze_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
/* effects/reverse: the settled block entry in 64-sample blocks, as on the pedal. */
API void ne_render_reverse_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_reverse_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
/* effects/dualecho: the settled block entry in 64-sample blocks, as on the pedal. */
API void ne_render_dualecho_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_dualecho_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
/* the same with the side: left and right = mid +/- side. */
API void ne_render_dualecho_block_stereo(const float *x,float *l,float *r,unsigned n)
{unsigned i,k;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_side_begin();frost_dualecho_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
/* and in any chunk size up to 64 (block against sample, bit for bit). */
API void ne_render_dualecho_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_dualecho_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
/* effects/lofi: the settled block entry in 64-sample blocks, as on the pedal. */
API void ne_render_lofi_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_lofi_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
/* effects/verbity2: the settled block entry in 64-sample blocks, as on the pedal. */
API void ne_render_verbity2_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_verbity2_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
/* effects/duckverb: the settled block entry in 64-sample blocks, as on the pedal. */
API void ne_render_duckverb_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_duckverb_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
/* effects/doubler: the settled block entry in 64-sample blocks, as on the pedal. */
API void ne_render_doubler_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_doubler_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
/* effects/octavia, slicer, opto, bassamp, suboct, basswah, timmy, voice (deess, exciter): the settled block entry in any chunk size up to 64, left and right = mid +/- side. */
API void ne_render_octavia_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_octavia_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_slicer_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_slicer_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_opto_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_opto_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_bassamp_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_bassamp_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_suboct_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_suboct_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_basswah_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_basswah_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_timmy_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_timmy_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_deess_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_deess_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_exciter_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_exciter_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_stutter_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_stutter_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_tapestop_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_tapestop_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_glitch_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_glitch_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_ricochet_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_ricochet_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_filtramp_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_filtramp_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_havoc_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_havoc_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_formant_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_formant_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_steps_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_steps_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_synth_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_synth_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_whammy_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_whammy_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_grain_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_grain_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_pad_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_pad_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_harmny_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_harmny_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
API void ne_render_basseq_chunked(const float *x,float *l,float *r,unsigned n,unsigned chunk)
{unsigned i,k;if(!chunk || chunk>FROST_SIDE_BLOCK)return;for(i=0;i<n;i+=chunk){unsigned m=n-i<chunk?n-i:chunk;frost_side_begin();frost_basseq_block(&ne_instance.state,x+i,l+i,m,ne_instance.current,0);
 for(k=0;k<m;++k){float v=frost_side_used?frost_side[k]:0.0f;r[i+k]=l[i+k]-v;l[i+k]+=v;}}}
/* The expression pedal as the DSP's command handler stores it: 0 = none, else 1 + the MIDI value. */
API void ne_set_expression(unsigned q){frost_expression_q=q;}
/* effects/hlpf + gain (merged GAIN/BOOST): the settled block entries in 64-sample blocks, as on the pedal. */
API void ne_render_hlpf_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_hlpf_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
API void ne_render_gainboost_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_gainboost_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
/* effects/clipper: the settled block entry in 64-sample blocks, as on the pedal. */
API void ne_render_clipper_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_clipper_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
/* effects/clearcoat: the settled block entry in 64-sample blocks, as on the pedal. */
API void ne_render_clearcoat_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_clearcoat_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
/* effects/shimmer: the settled block entry in 64-sample blocks, as on the pedal. */
API void ne_render_shimmer_block(const float *x,float *y,unsigned n)
{unsigned i;for(i=0;i<n;i+=64u){unsigned m=n-i<64u?n-i:64u;frost_shimmer_block(&ne_instance.state,x+i,y+i,m,ne_instance.current,0);}}
