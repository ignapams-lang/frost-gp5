# SL-100

SUPER LEAD 100: an original three-channel 100 W lead head model inspired by
the Soldano SLO-100. MODE selects CLEAN, CLEAN BRT, CRUNCH, CRUNCH BRT or LEAD
(BRT = the bright cap, Clean and Crunch only); GAIN, BASS, MID, TREBLE,
PRESENCE, MASTER and LEVEL as on the other Frost amp heads. The power amp's
low resonance (DEPTH) is voiced per channel (CLEAN, CRUNCH). Own overlay module; no
cabinet or workspace: add an IR block after it. Host tested
(tests/test_sl100.py); physical sound/CPU qualification pending.
Not a measured match, manufacturer implementation or endorsement.

LEAD runs the circuit of the other high-gain heads (`../common/lead_circuit.h`,
see [their notes](../amp_heads/README.md)), fitted to a capture; CLEAN and CRUNCH
keep the original model below.

The two oversampled steps share clipping reciprocals, as in the seven-head
module. Knob-derived values are computed once per block, with signal histories
held in locals. Sample/ramp calls use the same kernel with one sample. The
original scalar arithmetic is retained as an independent test reference;
differences are bounded at float-rounding level. State size, filter stages,
oversampling and parameter IDs are unchanged. Pedal load costs remain at their
previous values until the optimized image is measured on hardware.

Biased clipping factors out the original input to preserve quiet note tails;
the tone network combines its fixed gains once per block. These changes retain
the original clipping curve, channel voices, filter topology and state size.
Independent double-precision curve checks cover very small inputs as well as
the saturation rails (`tests/test_dsp_precision.py`).
