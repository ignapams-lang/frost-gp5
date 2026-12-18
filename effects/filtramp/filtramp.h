#ifndef FROST_FILTRAMP_H
#define FROST_FILTRAMP_H
/* FILTRAMP: a momentary filter sweep (a wah you hold instead of rock).
 *
 * A Chamberlin state-variable filter runs twice per sample (2x oversampling at
 * 88.2 kHz), so its coefficient f = 2*sin(pi*fc/88200) stays well inside the
 * stable range even at the top of the sweep. The frequency is interpolated
 * linearly, by the ramp position, between a fixed start (420 Hz, or 3,800 Hz
 * for LOWPASS, where the point is a sweep down) and the SWEEP target; RES sets
 * the damping (1.5 = broad at 0, 0.24 = resonant at 100), which keeps the
 * filter stable at every SWEEP and mode.
 *
 * HOLD (p[4], stepped) starts the ramp up over SPEED; release ramps back down
 * and the wet signal crossfades to dry in 3.5 ms at both edges. Released and
 * settled the output is the input, bit for bit.
 *
 * SWEEP 0..100 = 180 Hz .. 4.2 kHz (exponential, default 85), RES 0..100
 * (default 65), SPEED 25..1200 ms (default 35), MODE stepped 0 WAH bandpass
 * (x1.35), 1 LOWPASS, 2 HIGHPASS, FOOT, INSTR GTR / BASS (the sweep an octave
 * lower, and WAH keeps a quarter of the clean lows). No buffer, no workspace. */
typedef struct {
    float low,band;   /* Chamberlin state-variable filter */
    float ramp;       /* 0 = start frequency, 1 = SWEEP */
    float blend;      /* 0 dry .. 1 wet, the 3.5 ms edge crossfade */
    unsigned tick;    /* samples, for the 64-sample flush */
    int armed;        /* HOLD has been seen off since the reset */
    float sub;        /* INSTR BASS: the clean lows under 150 Hz */
} FrostFiltramp;

void frost_filtramp_reset(FrostFiltramp *s);
float frost_filtramp_sample(FrostFiltramp *s,float x,const float *p);
void frost_filtramp_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
