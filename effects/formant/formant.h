#ifndef FROST_FORMANT_H
#define FROST_FORMANT_H
/* FORMANT ("VOWEL FORMANT FILTER"): the guitar through a mouth. Three band-pass filters in
 * parallel sit on the first three formants of a vowel; VOWEL moves continuously through
 * A - E - I - O - U (0, 25, 50, 75, 100), morphing frequencies and levels between neighbours.
 * The vowel table is rounded from published averages of adult speech (F1..F3); its levels are
 * flattened for guitar. Written for the Frost GP-5; it copies no code from any product.
 *
 * Each band-pass is a Chamberlin state-variable filter run twice per sample (88.2 kHz, as
 * FILTRAMP), read as q*band so its peak gain is 1. The coefficients are refreshed every 16
 * samples, counted in the state (block == sample). RES sets Q 3..17; the sum is made up by
 * 1/sqrt(q), so the level stays about the same across RES.
 *
 * Parameters (HOLD fifth and FOOT sixth, as the controller expects; slot_editor.h):
 *  0 VOWEL  0..100   the vowel at rest (A 0, E 25, I 50, O 75, U 100)
 *  1 TARGET 0..100   the vowel it glides to while HOLD is on
 *  2 GLIDE  10..2000 ms, the time of that glide (both ways); in TOUCH also how fast it falls back
 *  3 RES    0..100   how narrow the formants are
 *  4 HOLD   OFF/ON   (stepped)
 *  5 FOOT   BYPASS/LATCH/MOMENT (controller only)
 *  6 SHIFT  -12..12  semitones, moves every formant (a smaller or bigger mouth)
 *  7 MODE   MORPH: always on, HOLD glides VOWEL to TARGET
 *           ENGAGE: dry until HOLD; HOLD fades it in (4 ms) and glides; release fades it out
 *           TOUCH: always on, the picking pushes the vowel toward TARGET (HOLD goes all the way)
 *  8 MIX    0..100   (100 filter only)
 *  9 LEVEL  0..100   50 = unity
 * As FREEZE and the momentary effects, a preset loaded with HOLD already ON does nothing until
 * HOLD goes OFF and ON again. With the filter faded out (ENGAGE released) the output is the input,
 * bit for bit. No buffer, no workspace. */
typedef struct {
    float low[3],band[3];   /* the three state-variable filters */
    float f[3],g[3];        /* their coefficients and levels, refreshed every 16 samples */
    float ramp;             /* 0 = VOWEL, 1 = TARGET */
    float blend;            /* 0 dry .. 1 filter, the 4 ms edge (ENGAGE) */
    float env;              /* picking envelope (TOUCH) */
    unsigned tick;          /* samples, for the refresh and the 64-sample flush */
    int armed;              /* HOLD has been seen off since the reset */
    /* 2026-12-17: the knob-derived values of the last call, keyed by the knobs. While a knob moves
     * the engine calls the sample entry, a one-sample block, 64 times a block with the same
     * parameters (engine/effect.c frost_instance_edit); recomputing two exp2 and a divide on each
     * call took FORMANT from ~20k to ~80k cycles a block for ~1.5 s after every edit (pedal). */
    float k_res,k_shift,k_glide;   /* p[3], p[6], p[2] the values below were made from */
    float k_e,k_scale,k_rstep;
    unsigned k_valid;              /* bit 0 RES, 1 SHIFT, 2 GLIDE: 0 after a reset */
} FrostFormant;
void frost_formant_reset(FrostFormant *s);
float frost_formant_sample(FrostFormant *s,float x,const float *p);
void frost_formant_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
