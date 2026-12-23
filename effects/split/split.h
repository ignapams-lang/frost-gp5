#ifndef FROST_SPLIT_H
#define FROST_SPLIT_H
/* SPLIT (ID 84): two chains in parallel, for example two amps. What the blocks before it made is path A;
 * the blocks after it start again from the clean guitar (where the chain begins, after INPUT gain:
 * frost_chain_dry) and are path B.
 *   ON : A x AMP A + B x AMP B.
 *   OFF: A x AMP A alone; path B gets silence, so its delays and reverbs ring out.
 * The two meet at the first RAINSEL after it (its DRY is then path A, its WET path B), or else at the
 * output (firmware/dsp/firmware.h frost_output_blend). A second SPLIT adds what came before it to path A.
 * WIDTH, only in STEREO: 100 = A on the left, B on the right; the mono sum stays the same. If a block after
 * the RAINSEL needs mono, or is a stereo effect itself, the two stay in the middle (engine/chain.c
 * frost_side_route). The switch is a 23 ms crossfade; AMP A and AMP B are 0..150, 100 = unity.
 * MODE TAP B (default SPLIT, so stored presets keep their sound): this block does not part the paths. It keeps
 * the signal at its place for path B and passes it on unchanged; the next SPLIT then starts path B from there
 * instead of from the clean guitar, so the blocks before the TAP B feed both paths without being doubled:
 *   EQ, MOD, TAP B, GATE, AMP, SPLIT, GATE, AMP  =  EQ, MOD -> [A: GATE, AMP] + [B: GATE, AMP].
 * A TAP B block ignores its footswitch and knobs, uses no RAM of its own (it keeps the signal in frost_split.a,
 * free until the SPLIT), and with no SPLIT after it changes nothing. */
#define FROST_SPLIT_STEP (1.0f/1024.0f)
#define FROST_SPLIT_PENDING 2u   /* frost_line_used bit: path A waits in frost_split.a (bit 0: frost_line_tap) */
#define FROST_SPLIT_TAPPED 4u    /* frost_line_used bit: frost_split.a holds where path B starts (MODE TAP B) */
typedef struct {
    float a[64];            /* path A in this block, at its level */
    float b0,b1,w0,w1;      /* path B's level and the width, at the start and end of the block */
    unsigned wide;          /* the route lets WIDTH work */
} FrostSplit;
#endif
