#ifndef FROST_METADATA_H
#define FROST_METADATA_H
/* Shared compile-time data only: safe for either processor, no DSP linkage.
 * Float and scaled integer representations are paired in each declaration.
 * Explicit literals preserve MSVC /fp:strict constant initialization. Host
 * contract tests verify that both representations describe the same bounds.
 * Step is an editor gesture size, not quantization of continuous DSP values. */
/* Stable effect IDs. 0..8 are the original generic types and keep their exact
 * behavior/presets. Pedal-inspired models are APPENDED (never reassigned). */
enum { FROST_GAIN, FROST_GATE, FROST_EQ, FROST_IR, FROST_OVERDRIVE, FROST_DELAY, FROST_CHORUS, FROST_FLANGER, FROST_REVERB,
       FROST_TS, FROST_BD2, FROST_KLON, FROST_BLUESBREAKER, FROST_OCD,
       FROST_DS1, FROST_RAT, FROST_DISTPLUS,
       FROST_DD3, FROST_DM2,
       FROST_RV6, FROST_SPRING,
       FROST_PHASE90, FROST_CE2, FROST_MISTRESS, FROST_M117, FROST_UNIVIBE, FROST_VB2, FROST_TR2, FROST_POG,
       FROST_DYNACOMP, FROST_COMPPLUS, FROST_GE9, FROST_NS2,
       FROST_FCM,   /* EXPERIMENTAL AMP: Frost Capture Model (converted NAM) */
       FROST_DROP,  /* stage 5: drop tune (effects/drop_tune) */
       FROST_NS1X,FROST_MULTIBAND,FROST_HLPF,FROST_LOWPASS,FROST_AUTOWAH,FROST_TREBLE_BOOST,FROST_FOXX,FROST_TAPE,FROST_VINTAGE_FUZZ,FROST_ACOUSTIC,
       FROST_DELUXE,FROST_TWIN,FROST_AC30,FROST_JC120,FROST_JCM800,FROST_RECTIFIER,FROST_5150,
       FROST_ROTARY,FROST_RINGMOD,FROST_CRUSHER,FROST_HARMTREM,FROST_MUFF,FROST_BOOST,FROST_SWELL,   /* 32l: effects/extras */
       FROST_CALI_EQ,   /* beta.14: effects/cali_eq */
       FROST_PINGPONG,  /* beta.14: effects/pingpong (stereo) */
       FROST_SL100,     /* beta.14: effects/sl100 three-channel lead head */
       FROST_SD1,FROST_MT2,FROST_HM2,FROST_FZ2,   /* effects/drives2 */
       FROST_BASS,      /* effects/bass: one octave down for a bass line */
       FROST_WAH,       /* effects/wah: foot-controlled wah (expression pedal) */
       FROST_SHIMMER,   /* effects/shimmer: shimmer reverb, the tail climbs an octave (delay ring) */
       FROST_TAPESAT,   /* effects/tape_sat: tape saturation colour, its own state (no delay ring) */
       FROST_FREEZE,    /* effects/freeze: holds the guitar as a sustained pad (delay ring) */
       FROST_REVERSE,   /* effects/reverse: reverse reverb, each note swells up and stops (delay ring) */
       FROST_LOFI,      /* effects/lofi: lo-fi tape reverb, wow, flutter and saturation in the loop (delay ring) */
       FROST_VERBITY2,  /* effects/verbity2: Airwindows Verbity2 port, 5x5 Householder FDN (delay ring) */
       FROST_DUCKVERB,  /* effects/duckverb: ducking hall reverb, ducks while you play (delay ring) */
       FROST_CLEARCOAT, /* effects/clearcoat: Airwindows ClearCoat port, short studio room, 16-line Householder network (delay ring) */
       FROST_CLIPPER,   /* effects/clipper: TANH / CLIP / HEAVY clipper distortion, its own state */
       FROST_DOUBLER,   /* effects/doubler: a second guitar, randomly drifting copy (modulation ring) */
       FROST_LINESEL,   /* effects/linesel: OFF sends the signal straight to the output, past the blocks after it */
       FROST_RAINSEL,   /* effects/rainsel: the clean guitar (OFF), or a blend of it with the blocks before (ON) */
       FROST_DUALECHO,  /* effects/dualecho: two parallel echoes, A left and B right (delay ring) */
       FROST_OCTAVIA,   /* effects/octavia: octave-up fuzz */
       FROST_SLICER,    /* effects/slicer: tremolo in rhythmic patterns */
       FROST_OPTO,      /* effects/opto: optical studio compressor */
       FROST_SPLIT,     /* effects/split: path A so far, path B again from the clean guitar, summed later */
       FROST_BASSAMP,   /* effects/bassamp: bass DI preamp */
       FROST_SUBOCT,    /* effects/suboct: analog sub octave */
       FROST_BASSWAH,   /* effects/basswah: bass envelope filter */
       FROST_TIMMY,     /* effects/timmy: transparent overdrive */
       FROST_DEESS,     /* effects/voice: de-esser */
       FROST_EXCITER,   /* effects/voice: harmonic exciter (shares DEESS's overlay module) */
       FROST_STUTTER,   /* effects/stutter: momentary killswitch / chopper */
       FROST_TAPESTOP,  /* effects/tapestop: momentary tape brake (delay ring) */
       FROST_GLITCH,    /* effects/glitch: momentary micro-looper (modulation ring) */
       FROST_FRACTURE,  /* effects/fracture: sine wavefolder (Airwindows Fracture2) */
       FROST_AUTOPAN,   /* effects/autopan: drifting stereo autopanner (Airwindows AutoPan) */
       FROST_PITCHDLY,  /* effects/pitchdly: echo with pitch-shifted repeats (Airwindows PitchDelay, delay ring) */
       FROST_RICOCHET,  /* effects/ricochet: momentary pitch dive (modulation ring) */
       FROST_FILTRAMP,  /* effects/filtramp: momentary filter sweep */
       FROST_HAVOC,     /* effects/havoc: momentary runaway-feedback wash (delay ring) */
       FROST_BASSDRV,   /* effects/bassdrv: four-band bass overdrive (Airwindows BassDrive) */
       FROST_FREQOUT,   /* effects/freqout: controlled harmonic feedback with a swell (FreqOut-style) */
       FROST_POINT,     /* effects/point: transient shaper, attack up or down (Airwindows Point) */
       FROST_GATELOPE,  /* effects/gatelope: gate that closes by filtering (Airwindows Gatelope) */
       FROST_POWERSAG,  /* effects/powersag: power supply sag (Airwindows PowerSag2) */
       FROST_NASTY,     /* effects/nasty: sampler-style pitch shifter, +/-12 semitones (Airwindows PitchNasty, modulation ring) */
       FROST_ENSEMBLE,  /* effects/ensemble: four-voice chorus (Airwindows ChorusEnsemble, modulation ring) */
       FROST_FLUTTER,   /* effects/flutter: tape wow and flutter (Airwindows Flutter2, modulation ring) */
       FROST_FORMANT,   /* effects/formant: vowel formant filter, momentary glide (its own overlay module since 2026-12-16) */
       FROST_BASSCHO,   /* effects/basscho: bass chorus, chorus above a crossover only (CEB-3-style, modulation ring) */
       FROST_BASSEQ,    /* effects/basseq: seven-band bass graphic EQ (GEB-7-style bands, the 9-BAND EQ's sections) */
       FROST_EFFECTS,
       FROST_EMPTY = 255, FROST_PARAMETERS = 10 };
/* Room reserved in the DSP's RAM tables (2026-12-14): an effect or an overlay module more moves no address there.
 * A type goes in one wire byte with seven bits in places: never above 127. */
#define FROST_EFFECT_CAPACITY 120
#define FROST_MODULE_CAPACITY 108   /* 2026-12-16: was 80; the 28 more rows come out of FrostOvlPlanCache.unused (firmware.h), so no LARGE address moves. Under 128: placed/copy_mask are 128 bits */
typedef char FrostEffectCapacity[(FROST_EFFECTS<=FROST_EFFECT_CAPACITY && FROST_EFFECT_CAPACITY<=127)?1:-1];
/* Original layout: nine types with at most three parameters. Version-1 preset
 * words and version-1 slot replies describe exactly this subset. */
#define FROST_LEGACY_EFFECTS 9u
#define FROST_LEGACY_PARAMETERS 3u
/* Parameter flags. STEPPED values (modes/switches) bypass smoothing so the
 * kernel never sees an intermediate mode. */
#define FROST_PARAM_STEPPED 1u
#ifndef FROST_SLOT_COUNT   /* a test harness may build another count, e.g. -DFROST_SLOT_COUNT=9u */
#define FROST_SLOT_COUNT 9u
#endif
#define FROST_DELAY_WORKSPACES 1u
#ifndef FROST_MOD_WORKSPACES
#ifdef FROST_IR_LINK
/* Stage 5 (31y16): the DSP RAM freed by moving the IR to the controller holds
 * a third modulation workspace, so AMP + CE-2 + DROP (or POG) fit together. */
#define FROST_MOD_WORKSPACES 3u
#else
#define FROST_MOD_WORKSPACES 2u
#endif
#endif
#define FROST_REVERB_WORKSPACES 1u
/* Exclusive large-workspace classes. A model in a class needs one free object
 * of that class; models without a class keep all state in the slot. */
enum { FROST_WORKSPACE_NONE, FROST_WORKSPACE_IR, FROST_WORKSPACE_DELAY, FROST_WORKSPACE_MODULATION, FROST_WORKSPACE_REVERB };
/* 31b, DSP target only: always inlined, so size-optimized (FROST_COLD) callers
 * never emit out-of-line copies into the boot-adjacent flash region. Other
 * builds (host, controller) are unchanged. */
#if defined(__arm__) && defined(GP5_FIRMWARE) && defined(__GNUC__)
#define FROST_META_INLINE static inline __attribute__((always_inline))
#else
#define FROST_META_INLINE static inline
#endif
FROST_META_INLINE unsigned frost_type_workspace(unsigned type)
{
    switch(type){
    case FROST_IR:return FROST_WORKSPACE_IR;
    case FROST_DELAY:case FROST_DD3:case FROST_DM2:case FROST_TAPE:case FROST_PINGPONG:case FROST_SHIMMER:case FROST_FREEZE:case FROST_REVERSE:case FROST_LOFI:case FROST_VERBITY2:case FROST_DUCKVERB:case FROST_CLEARCOAT:case FROST_DUALECHO:case FROST_TAPESTOP:case FROST_PITCHDLY:case FROST_HAVOC:return FROST_WORKSPACE_DELAY;
    case FROST_CHORUS:case FROST_FLANGER:case FROST_CE2:case FROST_MISTRESS:case FROST_M117:case FROST_VB2:case FROST_POG:case FROST_FCM:case FROST_DROP:case FROST_DOUBLER:case FROST_GLITCH:case FROST_RICOCHET:
    case FROST_NASTY:case FROST_ENSEMBLE:case FROST_FLUTTER:case FROST_BASSCHO:
        return FROST_WORKSPACE_MODULATION;
    case FROST_REVERB:case FROST_RV6:case FROST_SPRING:return FROST_WORKSPACE_REVERB;
    default:return FROST_WORKSPACE_NONE;
    }
}
FROST_META_INLINE unsigned frost_type_is_modulation(unsigned type)
{return frost_type_workspace(type)==FROST_WORKSPACE_MODULATION;}
FROST_META_INLINE unsigned frost_type_is_delay(unsigned type)
{return frost_type_workspace(type)==FROST_WORKSPACE_DELAY;}
FROST_META_INLINE unsigned frost_type_is_reverb(unsigned type)
{return frost_type_workspace(type)==FROST_WORKSPACE_REVERB;}
/* Defaults are a preset contract, not the number of registered effect types. */
static inline unsigned frost_default_type(unsigned slot)
{
    /* Slots 4.. are EMPTY (a zero-filled tail would be GAIN). */
    static const unsigned types[4]={FROST_GAIN,FROST_GATE,FROST_EQ,FROST_IR};
    return slot<4u?types[slot]:FROST_EMPTY;
}
typedef struct {
    const char *name;
    float minimum, maximum, initial;
    unsigned flags;
} FrostParameter;
typedef struct {
    const char *name, *unit;
    int minimum, maximum, step, initial, scale;
    const char *const *labels; /* optional names for STEPPED integer values */
} FrostControlParameter;

#define FROST_PARAM_GAIN(X) X("GAIN","GAIN","DB",-240,240,5,0,10,-24.0f,24.0f,0.0f),X("BRIGHT","BRIGHT","",0,1,1,0,1,0.0f,1.0f,0.0f)
#define FROST_PARAM_GATE(X) X("THRESHOLD","THRESH","",10,100000,100,1000,1000000,0.00001f,0.1f,0.001f)
#define FROST_PARAM_EQ_LOW(X) X("LOW","LOW","X",0,2000,25,1000,1000,0.0f,2.0f,1.0f)
#define FROST_PARAM_EQ_MID(X) X("MID","MID","X",0,2000,25,1000,1000,0.0f,2.0f,1.0f)
#define FROST_PARAM_EQ_HIGH(X) X("HIGH","HIGH","X",0,2000,25,1000,1000,0.0f,2.0f,1.0f)
#define FROST_PARAM_IR_LEVEL(X) X("LEVEL","LEVEL","X",0,2000,25,1600,1000,0.0f,2.0f,1.6f)
/* 32c: cabinet LOW CUT / HIGH CUT in Hz. 0 (and LOW CUT below 20, HIGH CUT
 * below 1000 or at 20000) is off, so older presets, which store 0 or omit
 * these parameters, sound exactly as before. */
#define FROST_PARAM_IR_LOW_CUT(X) X("LOW CUT","LOW CUT","HZ",0,400,10,0,1,0.0f,400.0f,0.0f)
#define FROST_PARAM_IR_HIGH_CUT(X) X("HIGH CUT","HIGH CUT","HZ",1000,20000,250,20000,1,0.0f,20000.0f,20000.0f)
#define FROST_PARAM_OD_DRIVE(X) X("DRIVE","DRIVE","X",1000,20000,250,4000,1000,1.0f,20.0f,4.0f)
#define FROST_PARAM_OD_TONE(X) X("TONE","TONE","",0,1000,25,500,1000,0.0f,1.0f,0.5f)
#define FROST_PARAM_OD_LEVEL(X) X("LEVEL","LEVEL","X",0,2000,25,500,1000,0.0f,2.0f,0.5f)
#define FROST_PARAM_DELAY_TIME(X) X("TIME","TIME","MS",1,500,5,250,1,1.0f,500.0f,250.0f)
#define FROST_PARAM_DELAY_FEEDBACK(X) X("FEEDBACK","FEEDBACK","",0,950,25,350,1000,0.0f,0.95f,0.35f)
#define FROST_PARAM_DELAY_MIX(X) X("MIX","MIX","",0,1000,25,300,1000,0.0f,1.0f,0.3f)
#define FROST_PARAM_CHORUS_RATE(X) X("RATE","RATE","HZ",50,5000,50,800,1000,0.05f,5.0f,0.8f)
#define FROST_PARAM_FLANGER_RATE(X) X("RATE","RATE","HZ",50,5000,50,300,1000,0.05f,5.0f,0.3f)
#define FROST_PARAM_MOD_DEPTH(X) X("DEPTH","DEPTH","",0,1000,25,500,1000,0.0f,1.0f,0.5f)
#define FROST_PARAM_CHORUS_MIX(X) X("MIX","MIX","",0,1000,25,300,1000,0.0f,1.0f,0.3f)
#define FROST_PARAM_FLANGER_REGEN(X) X("FEEDBACK","FEEDBACK","",-900,900,25,500,1000,-0.9f,0.9f,0.5f)
#define FROST_PARAM_REVERB_DECAY(X) X("DECAY","DECAY","",0,950,25,750,1000,0.0f,0.95f,0.75f)
#define FROST_PARAM_REVERB_DAMP(X) X("DAMP","DAMP","",0,1000,25,500,1000,0.0f,1.0f,0.5f)
#define FROST_PARAM_REVERB_MIX(X) X("MIX","MIX","",0,1000,25,250,1000,0.0f,1.0f,0.25f)
/* QUALITY: 0 = STD (half-rate FDN, about half the DSP), 1 = HQ (full-rate
 * FDN). Stepped, stored in the slot's fourth parameter float; presets
 * written before this parameter existed store 0 there, so they load STD
 * with DECAY/DAMP/MIX untouched. The named-macro plumbing below gives it
 * the STEPPED DSP flag and the STD/HQ control labels like library
 * switches (FROST_SWITCH in engine/library.h). */
#define FROST_PARAM_REVERB_QUALITY(X) X("QUALITY","QUALITY","",0,1,1,0,1,0.0f,1.0f,0.0f)
/* Diagnostic asset control: not an IR DSP parameter or a cabinet selector. */
#define FROST_DIAGNOSTIC_TAPS(X) X("TAPS","TAPS","",16,512,16,128,1,16.0f,512.0f,128.0f)
#define FROST_PARAM_ENABLE(X) X("ENABLE","ENABLE","",0,1,1,1,1,0.0f,1.0f,1.0f)

#define FROST_GAIN_PARAMETERS(X) FROST_PARAM_GAIN(X)
#define FROST_GATE_PARAMETERS(X) FROST_PARAM_GATE(X)
#define FROST_EQ_PARAMETERS(X) FROST_PARAM_EQ_LOW(X),FROST_PARAM_EQ_MID(X),FROST_PARAM_EQ_HIGH(X)
#define FROST_IR_PARAMETERS(X) FROST_PARAM_IR_LEVEL(X),FROST_PARAM_IR_LOW_CUT(X),FROST_PARAM_IR_HIGH_CUT(X)
#define FROST_OVERDRIVE_PARAMETERS(X) FROST_PARAM_OD_DRIVE(X),FROST_PARAM_OD_TONE(X),FROST_PARAM_OD_LEVEL(X)
#define FROST_DELAY_PARAMETERS(X) FROST_PARAM_DELAY_TIME(X),FROST_PARAM_DELAY_FEEDBACK(X),FROST_PARAM_DELAY_MIX(X)
#define FROST_CHORUS_PARAMETERS(X) FROST_PARAM_CHORUS_RATE(X),FROST_PARAM_MOD_DEPTH(X),FROST_PARAM_CHORUS_MIX(X)
#define FROST_FLANGER_PARAMETERS(X) FROST_PARAM_FLANGER_RATE(X),FROST_PARAM_MOD_DEPTH(X),FROST_PARAM_FLANGER_REGEN(X)
#define FROST_REVERB_PARAMETERS(X) FROST_PARAM_REVERB_DECAY(X),FROST_PARAM_REVERB_DAMP(X),FROST_PARAM_REVERB_MIX(X),FROST_PARAM_REVERB_QUALITY(X)
#define FROST_PARAMETER_DSP(name,label,unit,lo,hi,step,initial,scale,dlo,dhi,dinitial) \
    {name,dlo,dhi,dinitial,0u}
#define FROST_PARAMETER_CONTROL(name,label,unit,lo,hi,step,initial,scale,dlo,dhi,dinitial) \
    {label,unit,lo,hi,step,initial,scale,0}
#define FROST_GAIN_NAME "GAIN"
#define FROST_GATE_NAME "GATE"
#define FROST_EQ_NAME "EQ"
#define FROST_IR_NAME "IR"
#define FROST_OVERDRIVE_NAME "DRIVE"
#define FROST_DELAY_NAME "DELAY"
#define FROST_CHORUS_NAME "CHORUS"
#define FROST_FLANGER_NAME "FLANGE"
#define FROST_REVERB_NAME "REVERB"
#define FROST_GAIN_TITLE "GAIN BOOST"
#define FROST_GATE_TITLE "NOISE GATE"
#define FROST_EQ_TITLE "THREE BAND EQ"
#define FROST_IR_TITLE "CABINET IR"
#define FROST_OVERDRIVE_TITLE "OVERDRIVE"
#define FROST_DELAY_TITLE "MONO DELAY"
#define FROST_CHORUS_TITLE "MONO CHORUS"
#define FROST_FLANGER_TITLE "MONO FLANGER"
#define FROST_REVERB_TITLE "MONO REVERB"
static const char *const frost_labels_reverb_quality[]={"STD","HQ"};
#define FROST_GAIN_PARAMETER_COUNT 2u
#define FROST_GATE_PARAMETER_COUNT 1u
#define FROST_EQ_PARAMETER_COUNT 3u
#define FROST_IR_PARAMETER_COUNT 3u
#define FROST_OVERDRIVE_PARAMETER_COUNT 3u
#define FROST_DELAY_PARAMETER_COUNT 3u
#define FROST_CHORUS_PARAMETER_COUNT 3u
#define FROST_FLANGER_PARAMETER_COUNT 3u
#define FROST_REVERB_PARAMETER_COUNT 4u
#endif
