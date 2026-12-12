#ifndef FROST_SLICER_H
#define FROST_SLICER_H
/* SLICER ("PATTERN SLICER"): a tremolo that opens and closes in a rhythm. One bar of
 * sixteen sixteenth notes; PATTERN picks which of them sound.
 *
 * PATTERN 0..11 (sl_pattern in slicer.c), RATE in beats (quarter notes) a second, so
 * tap tempo and MIDI clock set it like every modulation rate: 2.00 HZ = 120 BPM,
 * DEPTH 0..100 (100 = silence in the closed steps), SHAPE 0..100 (edges from about
 * 2 ms, a chopper, to about 35 ms, a tremolo), WIDTH 0..100 (STEREO output only:
 * each pulse on the other side; left plus right is still twice the mono output).
 * No workspace. */
#include <stdint.h>
typedef struct {
    uint32_t phase;   /* position in the bar, the top four bits are the step */
    unsigned open;    /* the last step sounded */
    float env,pan;    /* smoothed gate (0..1) and side (-1 right .. +1 left) */
    float side;       /* where the side is going */
} FrostSlicer;
void frost_slicer_reset(FrostSlicer *s);
float frost_slicer_sample(FrostSlicer *s,float x,const float *p);
void frost_slicer_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
