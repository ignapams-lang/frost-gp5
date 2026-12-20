#ifndef FROST_BASSEQ_H
#define FROST_BASSEQ_H
/* BASSEQ ("BASS GRAPHIC EQ"): a seven-band graphic EQ for bass, with the band centres of the Boss
 * GEB-7: 50, 120, 400, 500, 800 Hz, 4.5 and 10 kHz, each +/-15 dB (the GEB-7's range), plus LEVEL
 * +/-15 dB. Written for the Frost GP-5; it copies no code from any product.
 *
 * Each band is EQ-9's Regalia-Mitra section, H = (1+K)/2 + (1-K)/2 * A(z), with a fixed lattice
 * allpass, so an isolated band gives exactly its dB setting at its centre and 0 dB is transparent.
 * Boss does not publish the band widths: 50, 120 Hz, 4.5 and 10 kHz are one octave wide (as EQ-9),
 * the three close mids 400, 500 and 800 Hz two thirds of an octave, so they stay distinct.
 *
 * Parameters (dB, 0.5 dB steps, 0 = flat):
 *  0 50  1 120  2 400  3 500  4 800  5 4.5K  6 10K  7 LEVEL
 * No buffer, no workspace. Mono. */
#define FROST_BASSEQ_BANDS 7u
typedef struct { float s[FROST_BASSEQ_BANDS][2],k[FROST_BASSEQ_BANDS],db[FROST_BASSEQ_BANDS]; } FrostBassEq;
void frost_basseq_reset(FrostBassEq *s);
float frost_basseq_sample(FrostBassEq *s,float x,const float *p);
void frost_basseq_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
extern const float frost_basseq_centres[FROST_BASSEQ_BANDS];
#endif
