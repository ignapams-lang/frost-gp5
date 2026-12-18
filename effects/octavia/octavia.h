#ifndef FROST_OCTAVIA_H
#define FROST_OCTAVIA_H
#include "../common/frost_bass.h"
/* OCTAVIA ("OCTAVE UP FUZZ"): a fuzz with the octave above, in the manner of the
 * full-wave-rectifier fuzzes of the late sixties. The guitar is narrowed to
 * about 120 Hz .. 1.5 kHz first (lows and upper harmonics blur the octave), folded by a
 * full-wave rectifier, which doubles its pitch, and pushed into an uneven
 * soft-knee clipper. It is clearest with single notes above the 12th fret on the
 * neck pickup; chords growl.
 *
 * DRIVE 0..100 (gain into the clipper, 6..45 dB), OCTAVE 0..100 (0 = plain fuzz,
 * 100 = the rectified guitar alone), TONE 0..100 (low-pass, 800 Hz .. 9 kHz),
 * LEVEL 50 = unity, 100 = +12 dB. The rectifier and the clipper run at 88.2 kHz
 * (linear interpolation in, a 1 2 1 filter out). No workspace. */
typedef struct {
    float hp,lp,x1;    /* focus filter before the rectifier, its previous output (interpolation) */
    float rdc;         /* high-pass after the rectifier (its offset) */
    float c1;          /* the last clipper output (decimation) */
    float tone;        /* TONE low-pass */
    float dcx,dcy;     /* output DC blocker (the uneven clipper) */
    FrostBassSplit bass;   /* INSTR = BASS: effects/common/frost_bass.h */
} FrostOctavia;
void frost_octavia_reset(FrostOctavia *s);
float frost_octavia_sample(FrostOctavia *s,float x,const float *p);
void frost_octavia_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
