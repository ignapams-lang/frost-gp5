#ifndef FROST_BASSEQ_H
#define FROST_BASSEQ_H
/* BASSEQ ("BASS EQ 7"): a seven-band graphic EQ on the bands of a bass EQ pedal (GEB-7-style):
 * 50, 120, 400, 500, 800 Hz, 4.5 and 10 kHz, +/-15 dB each, plus a +/-15 dB output LEVEL.
 * The same Regalia-Mitra sections as the 9-BAND EQ (effects/dynamics): H = (1+K)/2 + (1-K)/2 A(z)
 * with fixed one-octave lattice allpasses, so an isolated band gives exactly its setting at its
 * centre and 0 dB everywhere is the input. No workspace. */
#include "../common/frost_dsp.h"
#define FROST_BASSEQ_BANDS 7u
typedef struct { float s[FROST_BASSEQ_BANDS][2],k[FROST_BASSEQ_BANDS],db[FROST_BASSEQ_BANDS]; } FrostBassEq;
void frost_basseq_reset(FrostBassEq *s);
float frost_basseq_sample(FrostBassEq *s,float x,const float *p);
void frost_basseq_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
extern const float frost_basseq_centres[FROST_BASSEQ_BANDS];   /* Hz, for tests and docs */
#endif
