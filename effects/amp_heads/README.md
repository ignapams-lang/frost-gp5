# Algorithmic amp heads

Seven original Frost behavioral models with local preamp, tone, power-stage
and supply histories. No NAM/capture files or cabinet processing in the firmware. Add the
separate IR block after the head. See [controls, intended voices, evidence
and limits](../../docs/User%20Guide.md).

Deluxe, Twin, AC30 Top Boost, JC-120 clean, JCM800 2203 crunch,
Dual Rectifier lead and 5150 lead are the starting voices.
These are compact approximations inspired by the named amps, not measured
matches, circuit solvers, manufacturer implementations or endorsements.

Controls: GAIN, BASS, MID, TREBLE, BRIGHT/CUT/PRESENCE, MASTER, LEVEL.
Each instance uses 152 bytes of the state union.
All seven types share one relocatable module and need no external workspace.

CHIME CUT uses a bounded high-band blend: CUT 0 leaves the presence path
unchanged, CUT 100 selects its low-pass output. The midpoint retains the
previous default blend. Host transfer sweeps check that further CUT does not
bring treble back through an inverted high-band contribution.

The biased preamp clip is factored around its input, retaining weak signals
without subtracting almost equal float values. The curve and biased clipping
rails are unchanged; each voice caches the bias coefficient at reset.

UK-800, CALI and BROWN run their own circuit, `../common/lead_circuit.h`, which
SL-100's LEAD shares: four clip stages at 2x with coupling filters between them,
a coupling capacitor that charges when the grid conducts, supply sag and six
fixed equalizer bands, then the tone controls. `../common/lead_voices.h` holds
each amp's values. They were fitted so that the circuit plays like four amp
captures (AmalgamAudio on TONE3000, licence t3k) through a separate cabinet IR;
the repository holds no capture and no cabinet. With every knob at 50 (SL-100:
at its defaults) an amp plays the setting that was captured. Elsewhere it acts
like an amp of the kind, not like the captured one.

Each clip plays the mean of its curve over the step (Simpson's rule), which
lowers fold-back without a divide. The pedal load in `engine/load_costs.h` is an
estimate from the emulator until it is measured.
