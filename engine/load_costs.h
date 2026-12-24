/* DSP load of the experimental 48 kHz native NAM build, in cycles a block of 255,808. Included by engine/load_budget.h. */
#define FROST_LOAD_BASE_CYCLES 45400u
#define FROST_LOAD_BUDGET_DEFAULT 211000u   /* 48 kHz: 230,000 x 255,808 / 278,494; the admission takes FROST_LOAD_MARGIN_PERCENT off it */
/* 2026-12-24 (round 4): the one safety margin of the admission, on the whole estimate (engine/load_budget.h
 * FROST_LOAD_BUDGET_MARGINED: 211,000 -> 200,400). The costs below are the measurements themselves, with no margin of their
 * own: before, every cost carried +2 % (nine slots, nine margins) and the budget had none. */
#define FROST_LOAD_MARGIN_PERCENT 5u
static const uint32_t frost_load_cost[FROST_EFFECTS] FROST_XDATA={
     /* Measured on the pedal in this build on 2026-12-23: each effect fed amplified input hiss, its cost the
      * block total over the same chain without it, at the dearest value of its switches. IR and NAM (types 3 and 33):
      * alone in an otherwise empty chain; types 1, 2, 5, 6, 9, 19, 29 and 39 keep that figure where it was higher.
      * 39 (ENVWAH) stands at its default MODE; the dearest adds 3,300, which the budget leaves room for. 38 and 57
      * never reach the DSP (old presets load them as HLPF and GAIN).
      * The same chain settles at one of two totals about 6,200 apart, depending on what was loaded before; the budget
      * leaves room for that.
      * 2026-12-24 (round 4): the 2026-12-23 table carried +2 % a cost; these are those figures / 1.02, rounded up to 100
      * (NAM's 13,500 is a reserve, not a margin, and stays), until the pedal is measured again (record each cost as
      * measured, rounded up to 100, with no margin: FROST_LOAD_MARGIN_PERCENT is the margin). The quality and mode tables,
      * WHAMMY and HARMNY below come from the same pass and are converted the same way. */
     3400, 7200, 5000, 9000, 9700, 21000, 18200, 19800,
     57700, 25000, 30200, 34000, 27500, 39000, 37900, 28300,
     33600, 18100, 19700, 42400, 38800, 17700, 27400, 17100,
     15700, 17300, 24200, 6200, 95400, 13600, 23100, 31000,
     14200, 13500, 43400, 26800, 21500, 9600, 7100, 16000,
     14200, 28800, 25100, 31300, 26200, 33500, 31300, 33600,
     35300, 67500, 70900, 70900, 23200, 10000, 13600, 12300,
     34500, 5000, 5900, 21100, 26900, 67100, 25300, 36500,
     35300, 39400, 25600, 10700, 33000, 23700, 46600, 16100,
     21600, 46300, 22300, 35400, 19900, 11800, 6100, 6400,
     28000, 18800, 6100, 12000, 45300, 22600, 11800, 5900,
     22400, 11800, 19400, 9000, 16600, 13200, 35000, 12000,
     23500, 20900, 13800, 26200, 58900, 15200, 9400, 9800,
     7100, 15900, 39000, 17200, 16800, 19500, 13600, 42900,
     87800, 28000, 33300, 94000, 23700
};
/* NAM with its tone or cuts in use (type 33 in the table: all flat). Pedal 2026-12-23, NAM alone over the empty chain, median:
 * 11,012 flat, 15,394 tone, 15,622 both cuts, 20,015 everything. An earlier image measured 13,272 flat, so the table keeps
 * that reserve: 13,500 and 22,300. */
#define FROST_LOAD_NAM_SHAPED 22300u
typedef char FrostLoadCostTable[(sizeof frost_load_cost/sizeof frost_load_cost[0]==FROST_EFFECTS)?1:-1];
static const uint32_t frost_load_rv6_mode[4] FROST_XDATA={42400,42000,47400,56800};
static const uint32_t frost_load_shimmer_quality[2] FROST_XDATA={33000,33200};
static const uint32_t frost_load_reverb_quality[2] FROST_XDATA={57700,96300};
static const uint32_t frost_load_reverse_quality[2] FROST_XDATA={16100,27800};
static const uint32_t frost_load_tape_quality[2] FROST_XDATA={25100,17900};
static const uint32_t frost_load_dualecho_quality[2] FROST_XDATA={20900,28000};
static const uint32_t frost_load_verbity2_quality[2] FROST_XDATA={46300,21600};
static const uint32_t frost_load_lofi_quality[2] FROST_XDATA={21600,23400};
static const uint32_t frost_load_clearcoat_quality[2] FROST_XDATA={35400,56500};
static const uint16_t frost_load_whammy_interval[7] FROST_GAP_DATA_OR(FROST_XDATA)={572,571,651,681,895,1169,668};
static const uint16_t frost_load_harmny_voice[6] FROST_GAP_DATA_OR(FROST_XDATA)={940,1056,1150,1181,839,865};
