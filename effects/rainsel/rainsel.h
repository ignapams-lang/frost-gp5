#ifndef FROST_RAINSEL_H
#define FROST_RAINSEL_H
/* RAIN SELECTOR (ID 79), after RainSel, the community's variation of the Zoom MS-50G LineSel (its
 * description only; no code or art): a switch and a blend for everything placed before it.
 *   ON : OUT = IN x DRY + (what the blocks before it made) x WET.
 *   OFF: OUT = IN, the clean guitar.
 * IN is the guitar where the chain begins, after INPUT gain (frost_chain_dry, set by fw_process).
 * The blocks after it work on OUT as usual. The switch is a 23 ms crossfade; DRY and WET are
 * 0..150, 100 = unity. A stereo effect before it keeps its spread: the side follows WET, and so
 * does what an OFF LINESEL before it sent past. */
#define FROST_RAINSEL_STEP (1.0f/1024.0f)
/* s->wet while fully ON: one step below 1, so that frost_instance_process always takes
 * frost_tail_process, the only way that sees a whole block (and so can line IN up with it). */
#define FROST_RAINSEL_ON 0.99999994f
/* Without fw_process (a lone block in a host test) there is no IN: a plain WET level. */
static inline float frost_rainsel_sample(float x,const float *p){return x*p[1]*0.01f;}
#endif
