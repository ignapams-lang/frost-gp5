/* DSP load of the experimental 48 kHz native NAM build, in cycles a block of 255,808. Included by engine/load_budget.h. */
#define FROST_LOAD_BASE_CYCLES 45400u
#define FROST_LOAD_BUDGET_DEFAULT 211000u   /* 48 kHz: 230,000 x 255,808 / 278,494 */
static const uint32_t frost_load_cost[FROST_EFFECTS] FROST_XDATA={
     /* Measured on the pedal on 2026-12-24 (image 3f384c8c, efficiency rounds 1 to 3), plus 2 %: each effect between
      * GAIN +24 dB and GAIN -24 dB fed with the input's hiss, its cost the block mean over the same chain without it, at
      * the dearest value of each switch tried on its own (types with a table below: at their default). Kept from before:
      * IR and NAM (3 and 33: alone in an otherwise empty chain), SPLIT (84: nothing fed its second path here), 38 and 57
      * (never reach the DSP: old presets load them as HLPF and GAIN). SPRING (20): measured again on 2026-12-28 with
      * its ways back (image 44b6239a, 36,180), plus 2 %.
      * UK-800, CALI, BROWN and SL-100 (49, 50, 51, 61) are ESTIMATES until measured: their new circuit (lead_circuit.h)
      * takes 1.23 (SL-100 1.51) times the old one in tools/chain_arm_bench.py, times what the old one measured, plus 2 %.
      * The same chain settles at one of two totals about 6,200 apart, depending on what was loaded before; the budget
      * leaves room for that. */
     2900, 6300, 4900, 9100, 11700, 21900, 17200, 20200,
     37700, 26100, 31100, 34200, 28200, 39900, 39000, 31800,
     34100, 15600, 17000, 26300, 36900, 11900, 25800, 19300,
     17100, 18300, 24800, 6800, 72700, 9500, 18500, 25300,
     7400, 13500, 39700, 26300, 21300, 12700, 7200, 20500,
     7300, 23100, 23500, 32300, 26600, 30900, 32200, 30900,
     30900, 81800, 81900, 81900, 19200, 7500, 7200, 11600,
     33600, 5100, 6500, 14000, 19600, 81000, 26100, 39300,
     36400, 37600, 14800, 9700, 33700, 23100, 45000, 18000,
     20800, 48300, 25500, 33800, 20100, 12100, 5000, 3200,
     14300, 19800, 6000, 12100, 46200, 23100, 13200, 6700,
     23300, 6700, 20400, 9600, 16900, 14500, 38100, 14400,
     24700, 21700, 10300, 22600, 53300, 28000, 9700, 12600,
     7400, 15900, 39800, 17200, 16200, 13100, 12100, 43900,
     58400, 29500, 33000, 71400, 21100
};
/* NAM with its tone or cuts in use (type 33 in the table: all flat). Pedal 2026-12-23, NAM alone over the empty chain, median:
 * 11,012 flat, 15,394 tone, 15,622 both cuts, 20,015 everything. An earlier image measured 13,272 flat, so the table keeps
 * that reserve: 13,500 and 22,300. */
#define FROST_LOAD_NAM_SHAPED 22300u
typedef char FrostLoadCostTable[(sizeof frost_load_cost/sizeof frost_load_cost[0]==FROST_EFFECTS)?1:-1];
/* Measured before SPACE had PREDELAY and STEREO. Pedal 2026-12-28 (image d5b54e03), NOT counted here: 1,100 more in MONO,
 * 950 for PREDELAY, 10,800 for STEREO (21,000 with the output's stereo work, which every stereo effect needs: PING 16,600).
 * Counted, NAM and eight effects would no longer fit. */
static const uint32_t frost_load_rv6_mode[4] FROST_XDATA={24500,26300,28200,38800};
static const uint32_t frost_load_shimmer_quality[2] FROST_XDATA={33700,33900};
static const uint32_t frost_load_reverb_quality[2] FROST_XDATA={37700,55900};
static const uint32_t frost_load_reverse_quality[2] FROST_XDATA={18000,31600};
static const uint32_t frost_load_tape_quality[2] FROST_XDATA={23500,16700};
static const uint32_t frost_load_dualecho_quality[2] FROST_XDATA={23000,29500};
static const uint32_t frost_load_verbity2_quality[2] FROST_XDATA={48300,22900};
static const uint32_t frost_load_lofi_quality[2] FROST_XDATA={20800,22300};
static const uint32_t frost_load_clearcoat_quality[2] FROST_XDATA={33800,50300};
static const uint16_t frost_load_whammy_interval[7] FROST_GAP_DATA_OR(FROST_XDATA)={531,538,480,499,584,787,590};
static const uint16_t frost_load_harmny_voice[6] FROST_GAP_DATA_OR(FROST_XDATA)={714,740,784,832,748,782};
