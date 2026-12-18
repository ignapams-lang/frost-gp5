#ifndef FROST_BASS_SPLIT_H
#define FROST_BASS_SPLIT_H
#include "frost_dsp.h"
/* INSTR (GTR / BASS): the trailing stepped parameter that voices a guitar model for 4- and 5-string bass.
 * GTR (0) gives the model's original output, bit for bit. BASS (1) splits the input with a
 * complementary one-pole pair: lp follows the input below the crossover, x - lp (the mids and highs) goes
 * through the model, and the low end is added back clean (less a subsonic high-pass), so the 31-41 Hz
 * fundamentals never reach a clipper, a modulated delay or a filter sweep. The drives use a 20 Hz subsonic
 * high-pass on the clean low part (a 30 Hz one-pole would already take 3 dB off a 31 Hz low B).
 *
 * Three floats of state (lp, sub, aux), zero when settled. Each model keeps them where its own reset clears
 * them: free slots of a shared z[] array, or a FrostBassSplit inside a struct whose reset zeroes it all. */
typedef struct { float lp,sub,aux; } FrostBassSplit;
static inline __attribute__((always_inline)) unsigned frost_bass_on(float v){return v>0.5f;}
/* BASS split of one sample: lp follows x through a one-pole of coefficient g; returns the highs
 * (x - lp). lp + highs = x exactly, so a model run on the highs alone, added back to lp, leaves
 * the lows clean and in phase with the dry signal. */
static inline __attribute__((always_inline)) float frost_bass_split(float *lp,float x,float g){*lp+=g*(x-*lp);return x-*lp;}
/* The model's block loop for both voicings: out = model(x) in GTR; in BASS (bass != 0)
 * out = trim * (low * low_gain + sign * model(high)). One loop with the model's STEP inlined once (pool space);
 * the BASS lines sit behind a branch on bass, constant over the block, so GTR runs the model's own arithmetic
 * bit for bit and leaves the three state floats untouched. LP, SUB, AUX: pointers to the state floats (SUB is
 * used only when subhz > 0, AUX only when lpf > 0). subhz: the subsonic high-pass on the low part in Hz (0:
 * none); lpf: a one-pole low-pass on the model's output in Hz (0: none). STEP is an expression of h_ (the
 * input in GTR, the high part in BASS). All frequencies are compile-time constants. */
#define FROST_BASS_LOOP(bass,LP,SUB,AUX,x,y,n,xover,subhz,lpf,low_gain,sign,trim,STEP) do{ \
    unsigned i_;const unsigned b_=(bass);float *lp_p=(LP),*sub_p=(SUB),*aux_p=(AUX),lp_=*lp_p,sub_=*sub_p,aux_=*aux_p; \
    const float gx_=frost_onepole(xover),gs_=frost_onepole((subhz)>0.0f?(subhz):1.0f),gl_=frost_onepole((lpf)>0.0f?(lpf):1.0f); \
    for(i_=0;i_<(n);++i_){float h_=(x)[i_],w_,l_; \
        if(b_){lp_+=gx_*(h_-lp_);h_-=lp_;} \
        w_=(STEP); \
        if(!b_){(y)[i_]=w_;continue;} \
        if((lpf)>0.0f){aux_+=gl_*(w_-aux_);w_=aux_;} \
        if((subhz)>0.0f){sub_+=gs_*(lp_-sub_);l_=lp_-sub_;}else l_=lp_; \
        (y)[i_]=(trim)*(l_*(low_gain)+(sign)*w_);} \
    if(b_){*lp_p=lp_;if((subhz)>0.0f)*sub_p=sub_;if((lpf)>0.0f)*aux_p=aux_;} \
}while(0)
#endif
