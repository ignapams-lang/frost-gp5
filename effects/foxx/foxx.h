#ifndef FROST_FOXX_H
#define FROST_FOXX_H
typedef struct { float ap[10],phase,feedback,coef; unsigned n; float blp; } FrostFoxx;   /* blp: INSTR BASS split */
void frost_foxx_reset(FrostFoxx *s);
float frost_foxx_sample(FrostFoxx *s,float x,const float *p);
void frost_foxx_block(void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
