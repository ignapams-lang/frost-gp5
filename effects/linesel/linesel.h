#ifndef FROST_LINESEL_H
#define FROST_LINESEL_H
/* LINE SELECTOR (ID 78), after the LineSel of the Zoom MS-50G (its manual's description; no code
 * or art): a switch for everything placed after it.
 *   ON : the signal goes on to the next blocks, at FX LEVEL.
 *   OFF: it leaves the chain here and goes straight to the output, at OUT LEVEL. The blocks after
 *        it get silence, so delays and reverbs there ring out.
 * The switch is a 23 ms crossfade. What leaves the chain collects in frost_line_tap (engine/effect.c);
 * the output stage adds it after the last block (firmware/dsp/firmware.h frost_output_blend). Both
 * levels are 0..150, 100 = unity. */
#define FROST_LINESEL_STEP (1.0f/1024.0f)
static inline float frost_linesel_sample(float x,const float *p){return x*p[0]*0.01f;}
/* One sample of the crossfade: g is the part that stays in the chain (1 = ON). */
static inline float frost_linesel_split(float x,float g,const float *p,float *tap)
{*tap+=x*(1.0f-g)*p[1]*0.01f;return x*g*p[0]*0.01f;}
#endif
