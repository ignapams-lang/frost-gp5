#ifndef FROST_SUBOCT_H
#define FROST_SUBOCT_H
/* SUBOCT ("ANALOG SUB OCTAVE"): an OC-2 style octave divider for bass.
 *
 * A detector keeps the fundamental (25 Hz high-pass, then a 4-pole 200 Hz
 * Butterworth low-pass); a comparator with hysteresis (+/-0.002) squares it,
 * and two flip-flops divide it: ff1 flips on every rising crossing (one octave
 * down), ff2 on every second one (two octaves down). The two square waves take
 * the clean bass's envelope (3 ms attack, 40 ms release), pass a DC blocker and
 * a 2-pole low-pass set by TONE (0 = about 80 Hz, a round sine-like sub; 100 =
 * about 5 kHz, the raw square), and are mixed with the clean bass.
 *
 * DIRECT, OCT 1, OCT 2 0..100 are levels (100 = unity), TONE 0..100.
 * Like the original it wants single notes; chords confuse the divider.
 * No workspace, no libm in the audio path. */
typedef struct {
    float hp;             /* detector high-pass */
    float z[4];           /* detector low-pass biquads */
    float sq,ff1,ff2;     /* comparator and the two flip-flops (+1 / -1) */
    float env;            /* envelope of the clean bass */
    float dcx,dcy;        /* DC blocker on the octaves */
    float t1,t2;          /* TONE low-pass */
} FrostSubOct;
void frost_suboct_reset(FrostSubOct *s);
float frost_suboct_sample(FrostSubOct *s,float x,const float *p);
void frost_suboct_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
