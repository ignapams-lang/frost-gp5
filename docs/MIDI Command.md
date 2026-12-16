<p align="center"><img src="../assets/branding/frost_logo.webp" alt="GP-5 Frost" width="340"></p>

# MIDI commands — setup and examples

Set your controller to **MIDI channel 1**.

The release firmware also accepts these same
messages from a BLE MIDI client. It advertises as **Frost**. BLE MIDI is
wireless control, not Bluetooth audio; firmware installation remains USB-only.
See [Build Firmware](Build%20Firmware.md) for the profile and qualification status.
You can use these instructions in a controller editor without typing raw MIDI bytes.

Start here: [Global bypass](#global-bypass) ·
[Switch effects on/off](#switch-an-effect-on-or-off) ·
[Setting a block parameter](#setting-a-block-parameter) ·
[Choose the MIDI value](#choose-the-midi-value) ·
[All effect controls](#effect-control-lookup) ·
[Connect your controller](#connect-a-controller).

## Global bypass

Use **CC 0**, channel **1**, to bypass the whole effect chain:

| Action | CC number | MIDI value |
|---|---|---|
| Global bypass ON (dry sound) | **0** | **127** |
| Global bypass OFF (processed sound) | **0** | **0** |

Global bypass crossfades the processed output to the dry input. It keeps
each block's on/off state and IR transport running; turning it off restores
the processed sound. It remains active across preset changes until turned
off or the pedal restarts, and is not stored in presets.

Input gain, global output EQ, master output controls and safety mutes still
apply. Software bypass consumes the chain's normal DSP budget and does not
recover a DSP overload or numeric fault. See the
[User Guide troubleshooting table](User%20Guide.md#troubleshooting) for fault recovery.

## Switch an effect on or off

Use **CC**, channel **1**. These commands switch the whole block; they do not
change LEVEL, MIX or any other control.

| Block position | CC number | MIDI value to turn OFF | MIDI value to turn ON |
|---|---|---|---|
| 1 | **1** | **0** | **127** |
| 2 | **2** | **0** | **127** |
| 3 | **3** | **0** | **127** |
| 4 | **4** | **0** | **127** |
| 5 | **5** | **0** | **127** |
| 6 | **6** | **0** | **127** |
| 7 | **7** | **0** | **127** |
| 8 | **8** | **0** | **127** |
| 9 | **9** | **0** | **127** |

Example: DELAY in block 1 → **CC 1, value 127** turns it on.
**CC 1, value 0** turns it off.

For one button that alternates on/off, select your controller's **toggle**
mode and configure alternating values **127 and 0**. Sending 127 repeatedly
keeps the effect on; Frost does not invert the state with each message.
Values 0–63 mean off and 64–127 mean on, but using 0/127 is simplest.
Empty blocks cannot be enabled.

## Setting a block parameter

Send **CC / Control Change** on **channel 1**. The CC number selects a
parameter by the block's position in the chain and the control's 0-based index.

The **block number** determines the CC range: block 1 uses the **10s**,
block 2 uses the **20s**, and so on through block 9 in the **90s**.
Add the control's **0-based index**, counting from left to right:
first control = **0**, second = **1**, third = **2**, up to tenth = **9**.

**CC = block number × 10 + control index**

For example:

- **DELAY is block 2**, so its parameter CCs are in the **20s**.
- **MIX is the third control from the left**, so its 0-based index is **2**.
- The final CC is **20 + 2 = 22**.

Send **CC 22, value 25** to set MIX to **25**. Save the preset on the pedal
to keep the change. Moving a block changes its CC numbers.

The [effect control lookup](#effect-control-lookup) lists controls in order;
subtract 1 from a listed control number to get its index. In the table below,
use the parameter's row (Param 1 is the first control) and the block's column:

| Parameter | Block 1 | Block 2 | Block 3 | Block 4 | Block 5 | Block 6 | Block 7 | Block 8 | Block 9 |
|---|---|---|---|---|---|---|---|---|---|
| Param 1 | 10 | 20 | 30 | 40 | 50 | 60 | 70 | 80 | 90 |
| Param 2 | 11 | 21 | 31 | 41 | 51 | 61 | 71 | 81 | 91 |
| Param 3 | 12 | 22 | 32 | 42 | 52 | 62 | 72 | 82 | 92 |
| Param 4 | 13 | 23 | 33 | 43 | 53 | 63 | 73 | 83 | 93 |
| Param 5 | 14 | 24 | 34 | 44 | 54 | 64 | 74 | 84 | 94 |
| Param 6 | 15 | 25 | 35 | 45 | 55 | 65 | 75 | 85 | 95 |
| Param 7 | 16 | 26 | 36 | 46 | 56 | 66 | 76 | 86 | 96 |
| Param 8 | 17 | 27 | 37 | 47 | 57 | 67 | 77 | 87 | 97 |
| Param 9 | 18 | 28 | 38 | 48 | 58 | 68 | 78 | 88 | 98 |
| Param 10 | 19 | 29 | 39 | 49 | 59 | 69 | 79 | 89 | 99 |

For control ranges within 0–127, send the desired value directly. Signed
and larger ranges use scaling; [Choose the MIDI value](#choose-the-midi-value)
explains how.

The IR **CAB file selector**, TYPE, POSITION, REMOVE, PRESETS and other
menu actions are not effect parameters.

## Choose the MIDI value

### Direct values for ranges within 0–127

For a parameter whose entire **control-integer range** is within 0–127, the
MIDI value is that control integer. LEVEL 50 is value **50**; MIX 25 is **25**.
Values below the minimum clamp to the minimum, and values above the maximum
clamp to the maximum. LEVEL 127 therefore sets LEVEL **100**, and BITS 0 sets
BITS **2**. Values are rounded to the control's supported steps.

Fractional controls use the pedal's scaled control integers: a RATIO stored
with scale 10 uses **15** for 1.5. Eligibility is based on those integers,
not just the displayed maximum. A RATE whose integers run from 5 to 500 uses
scaling even though the display shows 0.05–5.00 Hz.

### Named choices, such as MODE or PICKUP

Send the zero-based choice index: **0** for the first choice, **1** for the
second, **2** for the third, and so on. Values above the last choice select
that last choice.

Example: SPACE MODE choices are ROOM, HALL, PLATE, MOD.
PLATE is the third choice → **MIDI value 2**.
With SPACE in block 6, MODE is control 4 → **CC 63, value 2**.

### Signed and larger ranges

Parameters with a negative minimum or a control-integer maximum above 127
scale MIDI **0–127** across their whole range: 0 sets the minimum,
127 sets the maximum. Intermediate values round to supported steps.
This includes signed EQ gains and most time/frequency controls.

There are only 128 MIDI positions, so some exact values cannot be reached.
For an exact value that MIDI cannot select, use the website or the pedal.
For delay timing, [tap tempo](#tap-tempo-and-midi-clock) is often easier.

### Ready-to-enter examples

Every row uses **CC / Control Change, channel 1**. These examples depend on
the named effect being in the stated block. Param position counts from 1, left to right.

CC = block position × 10 + param position − 1.

| What you want | Block position | Param position | CC number | MIDI value | Result on pedal |
|---|---|---|---|---|---|
| DELAY MIX 25 | 1 | 3 | **12** | **25** | MIX **25** |
| DELAY MIX 50 | 1 | 3 | **12** | **50** | MIX **50** |
| DELAY REPEAT 70 | 1 | 2 | **11** | **70** | REPEAT **70** |
| DELAY MIX 25 | 5 | 3 | **52** | **25** | MIX **25** |
| DIGI feedback 30 | 5 | 2 | **51** | **30** | F.BACK **30** |
| DIGI time about 400 ms | 5 | 3 | **52** | **62** | TIME **398 ms** (nearest selectable value) |
| IR VOL 80 | 4 | 1 | **40** | **80** | VOL **80** |
| CHORUS rate 1.00 Hz | 6 | 1 | **60** | **24** | RATE **1.00 Hz** |
| SPACE mode Plate | 6 | 4 | **63** | **2** | MODE **PLATE** |

## Load a preset

Choose **PC / Program Change**, channel **1**. PC loads a whole saved preset;
it is different from CC, which changes a control or triggers an action.

| Saved preset shown on Frost | Program number sent over MIDI |
|---|---|
| 01 | **0** |
| 02 | **1** |
| 03 | **2** |
| 10 | **9** |
| 20 | **19** |
| 60 | **59** |

Some controller editors show program numbers as 1–128 while others show 0–127.
The table gives the actual number sent over MIDI. If your editor starts at 1,
its displayed program 1 normally sends MIDI program 0. Empty preset positions
and programs 60–127 are ignored; they do not select the next stored sound.

While a custom IR is loading, a new Program Change queues the latest selected
preset and cancels obsolete upload work at a safe boundary. Changed IRs still
take time to load, and preset changes include a silent gap with no tail spillover.

For navigation buttons, use **CC 106, value 127** for the next stored preset,
or **CC 107, value 127** for the previous one. Navigation skips empty positions
and wraps at the end. A value of 0 on button release does nothing.

## Other performance buttons

Choose **CC**, channel **1**:

| Button / action | CC number | MIDI value to enter |
|---|---|---|
| Overall volume | **100** | **0–127** |
| Expression | **101** | **0–127**, scaled across the target range |
| Expression block | **102** | **0–8**, zero-based chain position |
| Expression parameter | **103** | **0–9**, zero-based parameter index |
| Tap tempo | **104** | **127** once per tap |
| Tuner | **105** | **0** OFF / **127** ON |
| Next stored preset | **106** | **127** |
| Previous stored preset | **107** | **127** |
| Scene: blocks 1–6 | **108** | [See the scene table below](#scenes) |
| Scene: blocks 7–9 | **109** | [See the scene table below](#scenes) |
| Follow incoming MIDI Clock | **110** | **0** OFF / **127** ON |
| Footswitch tap tempo | **111** | **0** OFF / **127** ON |
| Tap note 1/4 / dotted 1/8 / 1/8 | **112** | **0** / **1** / **2** |
| Footswitch tap target | **113** | **0** SELECTED / **127** GLOBAL |
| Utility CC range | **100–127** | Assigned actions as listed above |
| Unassigned utilities | **114–127** | Ignored |

Set tuner toggle buttons to alternate **127 / 0**.
Set tap tempo and preset-navigation buttons to send **127 on press** and
nothing, or **0**, on release.

## Assign an expression pedal

For full pedal travel, select a target with **CC 102** (zero-based block index)
and **CC 103** (zero-based parameter index), then send **CC 101** from the pedal.
CC 101 always scales 0–127 across the target's full range, including controls
that use raw values through their direct CCs. The target remains until
reassigned or restarted and follows chain position across patch changes.
Until a target is assigned, expression controls input volume while no WAH
with EXP ON is switched on. See [Expression pedal as input volume](#expression-pedal-as-input-volume).

Example: sweep **DELAY MIX in block 1**: send **CC 102 = 0**, **CC 103 = 2**,
then configure the expression pedal for **CC 101**, heel **0**, toe **127**.
MIX sweeps 0–100 across the full travel. For a smaller MIX 10–80 sweep,
set the controller's MIDI limits to **13–102**.

Alternatively send the parameter's own CC. For DELAY MIX in block 1, **CC 12** accepts
0–100 directly, so configure heel **0**, toe **100**; values 101–127 remain
at MIX 100. A smaller MIX 10–80 sweep uses MIDI **10–80** on this direct CC.
For DELAY MIX in block 5, use **CC 52** with the same direct 0–100 range.
Moving a block changes its direct parameter CC.

**CC 100** sets overall volume from **0–127**: 0 mutes, and 127 gives the
full level set by the physical volume control and global output level.
Expression routing and volume are volatile and are not stored in presets.

### Expression pedal as input volume

By default, **CC 101** is an input volume pedal: heel (0) is silent and toe
(127) is full volume, with an audio-style taper (half travel is about −12 dB).
It acts at the input, ahead of the whole chain, so it cleans up drives and
amps like a guitar's volume knob, and delay and reverb tails keep ringing
when you swell down. Like the WAH, each new pedal value is reached in a
straight glide lasting about as long as the gap since the previous one (6 to
40 ms), so a 128-step pedal swells smoothly instead of stepping. Until the pedal first moves after start-up the volume is full.

While a **WAH** block with **EXP ON** is switched on, the pedal drives the
WAH instead and the input volume returns to full. Switch the WAH off and the
volume follows the pedal again from where it rests, so rock the pedal toward
the toe before switching the WAH off if you want full volume straight away.
Sending CC 102 or CC 103 (above) replaces the input volume with that target
until restart. CC 100 is a separate overall output volume.

### Expression pedal and WAH

A **WAH** block with **EXP ON** (the default) takes **CC 101** directly: heel
(value 0) is about 350 Hz, toe (127) about 2.2 kHz, whichever block the WAH
is in, while that WAH is switched on. Each new pedal value is reached in a straight glide lasting about as
long as the gap since the previous one (5 to 40 ms), so a pedal that sends
128 steps sweeps smoothly instead of stepping. A pedal flickering between two
neighbouring values at rest is ignored. While a WAH with EXP ON is switched
on, CC 101 goes only to it, not to the input volume or the CC 102/81 target. A
switched-off WAH keeps tracking the pedal, so it starts where your foot is
when you switch it on. Until the pedal first moves after start-up,
and with **EXP OFF**, the WAH stays where its **PEDAL** control is set (a fixed
"cocked" wah). The pedal's position is not stored in presets, and moving the
pedal does not change the PEDAL control.

The pedal position (and the input volume) travels on its own light command to the audio processor,
not as a parameter write, so sweeping it costs almost nothing even on a full
chain.

**M-VAVE Chocolate Plus:** plug the expression pedal into the Chocolate Plus
EXP jack and set the expression output to **CC 101** on **channel 1**, heel
0 and toe 127, in the maker's CubeSuite app. If the WAH does not move at all,
reverse the expression **polarity** in CubeSuite: pedals are wired either way, and
a pedal wired the other way sends nothing until the polarity matches. The Frost website's Controller
page does not set up the expression input yet. Connect the Chocolate's USB
HOST port to the GP-5 as described below.

## Tap tempo and MIDI Clock

MIDI tap tempo is the **global tap tempo**: it always sets every tempo effect
in the chain, whatever the pedal's TAP TARGET is, and it works with the
footswitch TAP TEMPO setting ON or OFF.

Tap at least twice, 200–2,000 ms apart (30–300 BPM). Each high CC 104 message
is one tap; configure one message per press, with no extra high message on
release. A gap longer than two seconds starts a new tap pair.

The tapped beat sets every delay TIME/RATE in milliseconds to one note of
GLOBAL SETTINGS → TAP TEMPO → **TAP NOTE** (a quarter note by default, or a
dotted eighth or an eighth). Modulation RATE/SPEED controls in Hz (for example
TREM, H-TREM, VIBE, WARM, PHASE) run one cycle per that note. Each control is
clamped to its supported range; a BBD delay cannot exceed its 300 ms maximum.
Reverb decay, vibrato rise, envelope release and the ring modulator frequency
are not tempo targets.

The tap tempo settings can also be changed from a controller:

| Setting | CC | MIDI value |
|---|---|---|
| Footswitch TAP TEMPO | **111** | **0–63** OFF, **64–127** ON |
| TAP NOTE | **112** | **0** = 1/4, **1** = dotted 1/8, **2** = 1/8; other values are ignored |
| Footswitch TAP TARGET | **113** | **0–63** SELECTED, **64–127** GLOBAL |

These overrides are not saved: they replace the pedal's
GLOBAL SETTINGS → TAP TEMPO values until restart. The menu shows the value
in use; editing a setting there replaces its MIDI override and saves it with
the other settings. While following MIDI Clock, a new TAP NOTE applies at once.

For a clock source, send CC 110 = 127, then MIDI Clock. Frost accepts clock
with or without an initial Start message. It measures 24 intervals per beat
and updates effect rates when the measured beat changes by more than 2 ms.
A gap over 500 ms resets the measurement. Clock follows **tempo**, not waveform
phase; it does not restart LFO phase or synchronize delay tails sample by sample.
Busy edits are deferred. A recalled patch follows the latest clock tempo
after its load settles. Disable synchronization with CC 110 = 0.

## Scenes

A scene lets one button switch several effects together. Set its message to
**CC**, channel **1**, **CC number 108**. The MIDI value describes which blocks
should be on. You do not need to enter binary numbers. Add the values
for the blocks you want on: block 1 = 1, block 2 = 2, block 3 = 4,
block 4 = 8, block 5 = 16, block 6 = 32. The other blocks of 1–6 turn off;
blocks 7–9 keep their state.

For example, to turn on only blocks **1, 3 and 6**, add **1 + 4 + 32 = 37**.
Configure the button for **CC 108, value 37**. Blocks 2, 4 and 5 will turn off.

| CC 108 value | Scene |
|---|---|
| 0 | Blocks 1–6 off |
| 15 | Blocks 1–4 on, 5–6 off |
| 47 | Blocks 1–4 and 6 on, block 5 off |
| 63 | Every occupied block in positions 1–6 on |

Blocks 7–9 have their own scene: **CC 109**, with block 7 = 1, block 8 = 2,
block 9 = 4 (values 0–7). It leaves blocks 1–6 as they are. To set all nine
blocks, send CC 108 and CC 109 from the same button.

| CC 109 value | Scene |
|---|---|
| 0 | Blocks 7–9 off |
| 5 | Blocks 7 and 9 on, block 8 off |
| 7 | Blocks 7–9 on |

Empty blocks stay off. All enable targets of a scene change in one transaction,
with the normal effect bypass smoothing. Scenes preserve parameter values and
are not separately named/stored scene snapshots. Program these masks into your
controller's switches; save the resulting state as a normal preset if needed.

## Preset recall, busy operations and saving

Program Change ignores empty preset positions. Preset up/down skips them and
wraps around stored positions. Recall uses one latest-request mailbox: if several recalls arrive
while busy, the newest replaces the queued request. A queued recall waits for
the tuner to close and current storage/asset/editor work to finish. A manual
MIDI/website recall leaves the song card (LIST: SETLIST) for the chain to avoid automatic song-part recall.

Parameter, scene and individual switch messages received during startup,
preset loading or file transfers are ignored; resend after completion.
Tempo is retained for application when editing becomes available. Master
volume and global bypass requests are retained. No MIDI command saves a preset
or writes the MIDI configuration to flash. Live edits are lost on patch change
or power-off unless saved using the pedal's normal PRESETS → SAVE workflow.

For website patch changes, open **Presets → Load** beside the saved sound.
The page confirms replacement of edits made on that page and waits for the
pedal to finish loading. See the
[Website Guide](Website%20Guide.md).

## Connect a controller

1. Save your presets on the GP-5 first and start at low listening volume.
2. For **M-VAVE Chocolate Plus**, connect its **USB HOST** port to the GP-5
   USB port with a data cable and select its host operating mode. Power both
   devices as their manufacturers require. The Plus has a host interface;
   see the [manufacturer's product page](https://www.sincoaudio.com/product?id=chocolate-plus)
   for its manual. Its ordinary computer/data port is a different connection.
3. For a controller without USB host capability, connect both devices to a
   computer and route the controller's MIDI output to the GP-5 MIDI input in
   MIDI routing software. Alternatively use a compatible standalone USB MIDI
   host that routes the two devices. A passive USB hub alone does not route MIDI.
4. Configure the controller for standard **PC/CC messages on channel 1**.
   Use custom MIDI mode rather than a mode intended for another manufacturer's pedal.
5. Send PC 0 to recall saved preset 01. Some controller editors display that
   program as 1: check whether their numbering starts at 0 or 1.

Frost is a USB MIDI **device**, not a USB host. DIN/TRS MIDI controllers need
a host/bridge that routes USB MIDI to it. Frost receives BLE MIDI from a
connected client when SYSTEM → BLUETOOTH is ON. Direct Bluetooth pairing with the Chocolate Plus has not been verified;
stock Valeton pairing/SysEx instructions do not establish Frost compatibility.
USB MIDI receives cable 0, channel 1; BLE MIDI uses channel 1 too. Channel 16
carries [footswitch gestures](#footswitch-gestures-press-double-press-and-hold).
Other channels are ignored.
There is no MIDI learn, channel menu, outgoing MIDI clock or parameter feedback. Do not route the GP-5's own outgoing control messages back
to its input; that can create feedback.

## Footswitch gestures: press, double press and hold

A controller can give each footswitch three actions: a **press**, a **double press**
(a second press within 0.4 s) and a **hold** (2 s). The website's **Controller** page
sets this up on an M-VAVE Chocolate Plus; any controller that can send several
messages per press can do the same. Frost recognises the gestures, so they work
on stage with the controller plugged straight into the GP-5.

The controller sends on **MIDI channel 16**: when a footswitch goes down, the twelve
bytes that describe its actions as CC 16 to 27, then **CC 28 = n** (footswitch
number 0 to 15); when it comes up, **CC 29 = n**. Nothing is stored in the pedal.
The twelve bytes are three actions (press, double press, hold) of four bytes each:

| Kind (first byte) | Then | Runs |
|---|---|---|
| 0 | — | nothing |
| 1 | CC, value | that CC on channel 1 |
| 2 | program | that program change (preset) |
| 3 | CC | a switch the pedal toggles from its own state: 105 tuner, 0 bypass all, 1 to 9 the effect at that chain position |
| 4 | CC, value A, value B | that CC with A and B in turn |
| 5 | — | the current preset's CTL effects, each switched the other way (as the GP-5's own footswitch in FOOTSWITCH CTL) |

A press runs at once when the footswitch has no double press and no hold. With a
hold it runs on release; with a double press, 0.4 s after release. A **tap tempo**
press (kind 1, CC 104) always runs on the press, so the tempo is exact; such a
footswitch has no double press. Other channels than 1 and 16 are still ignored.

A press that edits the chain or the view (the effect switches, tuner, CTL and
effect controls) waits while the pedal is busy, for example during a preset load,
and runs once it is idle. A switch (kinds 3 to 5) keeps its parity: pressed twice
while busy it leaves the effect as it was, three times it switches it once. A fixed
value (kind 1) runs once however often it was pressed.

### Two footswitches together

Two neighbouring footswitches pressed together (n and n+1, the second within
0.1 s of the first) run a fourth action instead of their own: A+B, B+C and C+D on a
four-switch controller. Footswitch n carries that pair's action, after its twelve
bytes and before its press: **CC 30 = value**, **CC 31 = value B** (each left out
when 0), then **CC 32+kind = CC or program** (kind 1 to 5, as in the table above).
A footswitch that belongs to a pair, its own or its left neighbour's, reports its
press as **CC 38 = n** instead of CC 28. Frost then waits 0.1 s for the neighbour
before running that footswitch's own press; a tap tempo still runs exactly 0.1 s
after every press, so its spacing is kept. A footswitch then sends at most 16
messages per press.

On the M-VAVE Chocolate Plus the Controller page offers **B+C** only: the
controller keeps A+B and C+D for itself (they change its group) and sends
nothing for them.

### Footswitch light colours

Also on channel 16, **CC 40 = LED ON colour** (0 to 10) and **CC 41 = LED OFF
colour** (0 to 4), in the order of GLOBAL SETTINGS → DISPLAY → LED ON / LED OFF
(0 is MINT and DIM RED; the defaults are EFFECT, 10, and DARK, 1). The footswitch shows the colour at once;
Frost saves it with the global settings 1.5 s after the last change. The website's
Controller page uses them for its colour picker.

### The website's looper on the pedal

While the website's looper is in Loop or drum mode it sends, on channel 16,
**CC 42 = state** (0 off, 1 loop mode, 2 recording, 3 overdubbing, 4 playing,
5 counting in or waiting for the bar, 6 drum mode), **CC 43 = loop position**
(0 to 127) and **CC 44 = track + 4 × section**. The footswitch light shows the state
(blue, red, orange, green, flashing white, purple) and the screen shows a looper
view over the usual one: the state in large letters, the loop's progress, the
track and the section. Without a CC 42 for 2.5 s the pedal goes back to normal.

## Commands and limits

Only documented commands have a performance function. Notes, pitch bend and
active sensing are ignored. All CC numbers use Frost's custom mapping;
CC 114–127 are ignored. Rapid parameter changes are combined
into the latest desired value; the DSP may not apply every intermediate message.
A parameter that the addressed block does not have is ignored.

## Effect control lookup

Find the effect's label below; the [Effects list](Effects%20list.md) describes
each effect. **1, 2, 3… are control positions, not CC
numbers or MIDI values.** Use those positions with the block table above.
Ranges are pedal values; named choices appear in selection order.
For example, DELAY **3 MIX** is the third control, so use the **Param 3** row.

### Overdrive

| Effect label | Controls in order (pedal range or choices) |
|---|---|
| SCREAM | **1 DRIVE** (0–100); **2 TONE** (0–100); **3 LEVEL** (0–100); **4 MODEL** (CLASSIC / BRIGHT) |
| BLUESY | **1 GAIN** (0–100); **2 TONE** (0–100); **3 LEVEL** (0–100) |
| HORSE | **1 GAIN** (0–100); **2 TREBLE** (0–100); **3 OUTPUT** (0–100) |
| BREAK | **1 GAIN** (0–100); **2 TONE** (0–100); **3 VOLUME** (0–100); **4 MODE** (OD / BOOST / DIST) |
| OBSESS | **1 DRIVE** (0–100); **2 TONE** (0–100); **3 VOLUME** (0–100); **4 PEAK** (LP / HP) |
| YELLOW | **1 DRIVE** (0–100); **2 TONE** (0–100); **3 LEVEL** (0–100) |
| DRIVE | **1 GAIN** (0–100); **2 TONE** (0–100); **3 VOL** (0–100) |
| RANGER | **1 BOOST** (0–100); **2 RANGE** (0–100); **3 LEVEL** (0–100) |
| BOOST | **1 GAIN** (0–20 dB); **2 BRIGHT** (OFF / ON) |
| TAPESAT | **1 DRIVE** (0–100); **2 BIAS** (0–100); **3 TONE** (0–100); **4 MIX** (0–100); **5 LEVEL** (0–100) |
| CLEARDRV | **1 GAIN** (0–100); **2 BASS** (0–100); **3 TREBLE** (0–100); **4 LEVEL** (0–100); **5 MODE** (CLEAR / ASYM / RAY) |
| BASSDRV | **1 PRESENCE** (0–100); **2 HIGH** (0–100); **3 MID** (0–100); **4 LOW** (0–100); **5 DRIVE** (0–100); **6 LEVEL** (0–100) |

### Distortion

| Effect label | Controls in order (pedal range or choices) |
|---|---|
| ORANGE | **1 DIST** (0–100); **2 TONE** (0–100); **3 LEVEL** (0–100) |
| MOUSE | **1 DIST** (0–100); **2 FILTER** (0–100); **3 VOLUME** (0–100); **4 CLIP** (STD / TURBO / DIRTY) |
| PLUS | **1 DIST** (0–100); **2 OUTPUT** (0–100) |
| MEGA | **1 DIST** (0–100); **2 LOW** (-15–15 dB); **3 MIDDLE** (-15–15 dB); **4 MID FREQ** (200–5000 hz); **5 HIGH** (-15–15 dB); **6 LEVEL** (0–100) |
| SAW | **1 DIST** (0–100); **2 LOW** (0–100); **3 HIGH** (0–100); **4 LEVEL** (0–100) |
| FACE | **1 FUZZ** (0–100); **2 VOL** (0–100); **3 BIAS** (0–100) |
| BIG PI | **1 SUSTAIN** (0–100); **2 TONE** (0–100); **3 VOLUME** (0–100) |
| BLAST | **1 GAIN** (0–100); **2 BASS** (0–100); **3 TREBLE** (0–100); **4 LEVEL** (0–100); **5 MODE** (BOOST / I / II) |
| CLIPPER | **1 DRIVE** (0–100); **2 TONE** (0–100); **3 LEVEL** (0–100); **4 TYPE** (TANH / CLIP / HEAVY) |
| OCTAVIA | **1 DRIVE** (0–100); **2 OCTAVE** (0–100); **3 TONE** (0–100); **4 LEVEL** (0–100) |
| CRUSH | **1 BITS** (2–16); **2 RATE** (1–44.1 khz); **3 MIX** (0–100) |
| FRACTURE | **1 DRIVE** (0–100); **2 FRACTURE** (OFF / 1 / 2 / 3 / 4); **3 THRESH** (0–100); **4 TONE** (0–100); **5 MIX** (0–100); **6 LEVEL** (0–100) |

### Delay

| Effect label | Controls in order (pedal range or choices) |
|---|---|
| DIGI | **1 E.LEVEL** (0–100); **2 F.BACK** (0–100); **3 TIME** (13–800 ms); **4 HOLD** (OFF / ON); **5 FOOT** (BYPASS / HOLD); **6 TAIL** (OFF / ON) |
| BBD | **1 RATE** (20–300 ms); **2 ECHO** (0–100); **3 INTENS** (0–100); **4 TAIL** (OFF / ON) |
| DELAY | **1 TIME** (1–500 ms); **2 REPEAT** (0–100); **3 MIX** (0–100) |
| TAPE | **1 TIME** (20–800 ms); **2 REPEAT** (0–100); **3 MIX** (0–100); **4 WOW** (0–100); **5 AGE** (0–100); **6 DRIVE** (0–100); **7 TAIL** (OFF / ON); **8 QUALITY** (HQ / STD) |
| PING | **1 TIME** (20–400 ms); **2 F.BACK** (0–100); **3 E.LEVEL** (0–100); **4 WIDTH** (0–100); **5 TAIL** (OFF / ON) |
| DUALECHO | **1 TIME A** (20–1000 ms); **2 TIME B** (20–1000 ms); **3 FBACK A** (0–100); **4 FBACK B** (0–100); **5 TONE** (0–100); **6 MIX** (0–100); **7 TAIL** (OFF / ON); **8 QUALITY** (STD / HQ) |
| PITCHDLY | **1 TIME** (0–100); **2 REGEN** (0–100); **3 FREQ** (0–100); **4 RESO** (0–100); **5 PITCH** (0–100); **6 MIX** (0–100) |

### Reverb

| Effect label | Controls in order (pedal range or choices) |
|---|---|
| SPACE | **1 MIX** (0–100); **2 TONE** (0–100); **3 TIME** (0–100); **4 MODE** (ROOM / HALL / PLATE / MOD); **5 TAIL** (OFF / ON) |
| SPRING | **1 DWELL** (0–100); **2 MIX** (0–100); **3 TONE** (0–100); **4 TAIL** (OFF / ON) |
| REVERB | **1 DECAY** (0–100); **2 TONE** (0–100); **3 MIX** (0–100); **4 QUALITY** (STD / HQ) |
| FREEZE | **1 HOLD** (OFF / ON); **2 RISE** (0–100); **3 FALL** (0–100); **4 TONE** (0–100); **5 LEVEL** (0–100); **6 FOOT** (BYPASS / LATCH / MOMENT); **7 STACK** (OFF / ON) |
| REVERSE | **1 TIME** (100–700 ms); **2 SHAPE** (0–100); **3 MIX** (0–100); **4 TONE** (0–100); **5 QUALITY** (STD / HQ) |
| LOFI | **1 DECAY** (0–100); **2 WEAR** (0–100); **3 TONE** (0–100); **4 MIX** (0–100); **5 SIZE** (0–100); **6 TAIL** (OFF / ON); **7 QUALITY** (STD / HQ) |
| VERBITY2 | **1 SIZE** (0–100); **2 DECAY** (0–100); **3 TONE** (0–100); **4 MIX** (0–100); **5 TAIL** (OFF / ON); **6 QUALITY** (HQ / STD) |
| DUCKVERB | **1 DECAY** (0–100); **2 TONE** (0–100); **3 DUCK** (0–100); **4 RELEASE** (0–100); **5 MIX** (0–100); **6 TAIL** (OFF / ON) |
| CLEARCOAT | **1 SELECT** (0–16: 96 ROOM, 107 CLUB, 135 CLUB, 143 CLUB, 166 CLUB, 189 CLUB, 225 CLUB, 252 CLUB, 255 CLUB, 323 CLUB, 427 THTR, 470 THTR, 606 THTR, 643 THTR, 809 HALL, 984 HALL, 1541 HALL); **2 MIX** (0–100); **3 TAIL** (OFF / ON); **4 QUALITY** (STD / HQ) |
| SHIMMER | **1 DECAY** (0–100); **2 SHIMMER** (0–100); **3 MIX** (0–100); **4 TONE** (0–100); **5 SIZE** (0–100); **6 TAIL** (OFF / ON); **7 QUALITY** (STD / HQ) |

### Modulation

| Effect label | Controls in order (pedal range or choices) |
|---|---|
| PHASE | **1 SPEED** (0.1–10 hz); **2 VOICE** (SCRIPT / BLOCK) |
| WARM | **1 RATE** (0.1–8 hz); **2 DEPTH** (0–100); **3 MIX** (0–100, 50 = the classic blend) |
| DOUBLER | **1 TIGHT** (0–100); **2 DETUNE** (0–100); **3 MIX** (0–100); **4 WIDTH** (0–100) |
| SLICER | **1 PATTERN** (HALF / QUARTER / EIGHTH / 16THS / GALLOP / REV GAL / OFFBEAT / TRESILLO / CLAVE / SYNCO / TRANCE / STUTTER); **2 RATE** (0.5–5 hz); **3 DEPTH** (0–100); **4 SHAPE** (0–100); **5 WIDTH** (0–100) |
| LADY | **1 RATE** (0.02–2 hz); **2 RANGE** (0–100); **3 COLOR** (0–100); **4 MATRIX** (OFF / ON) |
| JET | **1 MANUAL** (0–100); **2 WIDTH** (0–100); **3 SPEED** (0.05–5 hz); **4 REGEN** (0–100) |
| VIBE | **1 SPEED** (0.3–10 hz); **2 INTENS** (0–100); **3 MODE** (CHORUS / VIBRATO); **4 VOLUME** (0–100) |
| WARBLE | **1 RATE** (0.1–10 hz); **2 DEPTH** (0–100); **3 RISE** (150–5000 ms); **4 MODE** (LATCH / UNLATCH) |
| TREM | **1 RATE** (0.3–12 hz); **2 WAVE** (0–100); **3 DEPTH** (0–100) |
| H-TREM | **1 RATE** (0.3–12 hz); **2 DEPTH** (0–100); **3 LEVEL** (0–100) |
| ROTARY | **1 SPEED** (SLOW / FAST); **2 DEPTH** (0–100); **3 BALANCE** (0–100); **4 LEVEL** (0–100) |
| RING | **1 FREQ** (20–2000 hz); **2 MIX** (0–100) |
| CHORUS | **1 RATE** (0.05–5 hz); **2 DEPTH** (0–100); **3 MIX** (0–100) |
| FLANGE | **1 RATE** (0.05–5 hz); **2 DEPTH** (0–100); **3 RESO** (-100–100) |
| ENVWAH | **1 SENS** (0–100); **2 MANUAL** (0–100); **3 DECAY** (10–1000 ms); **4 MODE** (UP / DOWN / SHARP / HUMAN / TEMPO); **5 VOWEL 1** (A / E / I / O / U); **6 VOWEL 2** (A / E / I / O / U); **7 RATE** (0.25–5 hz); **8 MIX** (0–100) |
| BASSWAH | **1 SENS** (0–100); **2 FREQ** (80–600 hz); **3 RES** (0–100); **4 DECAY** (40–600 ms); **5 BLEND** (0–100) |
| WAH | **1 PEDAL** (0–100, heel to toe); **2 Q** (0–100); **3 LEVEL** (0–100); **4 EXP** (OFF, ON) |
| FOXY | **1 SPEED** (0.05–8 hz); **2 DEPTH** (0–100); **3 REGEN** (0–100); **4 STAGES** (6 STAGE / 10 STAGE); **5 MANUAL** (0–100); **6 MODE** (AUTO / MANUAL); **7 MIX** (0–100) |
| STUTTER | **1 HOLD** (OFF / ON); **2 RATE** (0–100); **3 DUTY** (0–100); **4 SLEW** (0–100); **5 MODE** (STEADY / RAMP UP / RAMP DN); **6 FOOT** (BYPASS / LATCH / MOMENT) |
| TAPESTOP | **1 HOLD** (OFF / ON); **2 STOP** (40–1200 ms); **3 START** (0–1000 ms); **4 TONE** (0–100); **5 CURVE** (VINYL / LINEAR); **6 FOOT** (BYPASS / LATCH / MOMENT) |
| GLITCH | **1 HOLD** (OFF / ON); **2 SIZE** (8–90 ms); **3 PITCH** (0–100); **4 SLIP** (0–100); **5 MIX** (0–100); **6 FOOT** (BYPASS / LATCH / MOMENT) |
| AUTOPAN | **1 RATE** (0.05–10 hz); **2 DEPTH** (0–100); **3 PHASE** (0–100); **4 DRIFT** (0–100) |
| RICOCHET | **1 PITCH** (-2 OCT / -1 OCT / -5TH / +1 OCT / +2 OCT); **2 RISE** (20–1500 ms); **3 FALL** (20–1500 ms); **4 MIX** (0–100); **5 HOLD** (OFF / ON); **6 FOOT** (BYPASS / LATCH / MOMENT) |
| FILTRAMP | **1 SWEEP** (0–100); **2 RES** (0–100); **3 SPEED** (25–1200 ms); **4 MODE** (WAH / LOWPASS / HIGHPASS); **5 HOLD** (OFF / ON); **6 FOOT** (BYPASS / LATCH / MOMENT) |
| HAVOC | **1 TIME** (20–90 ms); **2 CHAOS** (0–100); **3 TONE** (0–100); **4 TAIL** (0–100); **5 HOLD** (OFF / ON); **6 FOOT** (BYPASS / LATCH / MOMENT) |

### Dynamics / Eq

| Effect label | Controls in order (pedal range or choices) |
|---|---|
| SQUASH | **1 OUTPUT** (0–100); **2 SENS** (0–100) |
| BLEND | **1 SUSTAIN** (0–100); **2 LEVEL** (0–100); **3 BLEND** (0–100); **4 TONE** (0–100); **5 PICKUP** (SINGLE / HUMBKR) |
| EQ-9 | **1 62.5** (-15–15 dB); **2 125** (-15–15 dB); **3 250** (-15–15 dB); **4 500** (-15–15 dB); **5 1K** (-15–15 dB); **6 2K** (-15–15 dB); **7 4K** (-15–15 dB); **8 8K** (-15–15 dB); **9 16K** (-15–15 dB); **10 LEVEL** (-15–15 dB) |
| CALIEQ | **1 80** (-12–12 dB); **2 240** (-12–12 dB); **3 750** (-12–12 dB); **4 2.2K** (-12–12 dB); **5 6.6K** (-12–12 dB); **6 LEVEL** (-12–12 dB) |
| NOISE | **1 THRESH** (0–100); **2 DECAY** (0–100); **3 MODE** (REDUCE / MUTE) |
| NOISEX | **1 THRESH** (0–100); **2 DECAY** (0–100); **3 DAMP** (0–100); **4 MODE** (REDUCE / GATE / MUTE) |
| MB-CMP | **1 LOW THR** (-60–0 dB); **2 MID THR** (-60–0 dB); **3 HI THR** (-60–0 dB); **4 RATIO** (1–10); **5 ATTACK** (1–100 ms); **6 RELEASE** (20–1000 ms); **7 MIX** (0–100); **8 LEVEL** (0–100) |
| SWELL | **1 ATTACK** (50–3000 ms); **2 SENS** (0–100); **3 LEVEL** (0–100) |
| OPTO | **1 PEAK** (0–100); **2 GAIN** (-6–18 dB); **3 MIX** (0–100); **4 WARMTH** (0–100) |
| DEESS | **1 FREQ** (0–100); **2 THRESH** (0–100); **3 DEPTH** (0–100); **4 MODE** (SPLIT / WIDE) |
| EXCITER | **1 TUNE** (0–100); **2 DRIVE** (0–100); **3 MIX** (0–100); **4 MODE** (AIR / CRISP) |
| POINT | **1 POINT** (-100–100); **2 SPEED** (0–100); **3 LEVEL** (0–100) |
| GATELOPE | **1 THRESH** (0–100); **2 TREBLE** (0–100); **3 BASS** (0–100); **4 ATTACK** (0–100); **5 MIX** (0–100) |
| POWERSAG | **1 RANGE** (0–100); **2 SAG** (-100–100); **3 LEVEL** (0–100) |

### Utility / Cab

| Effect label | Controls in order (pedal range or choices) |
|---|---|
| GAIN | **1 GAIN** (-24–24 dB); **2 BRIGHT** (OFF / ON) |
| GATE | **1 THRESH** (0–100) |
| EQ | **1 BASS** (0–100); **2 MID** (0–100); **3 TREBLE** (0–100) |
| IR | **1 VOL** (0–100); **2 LOW CUT** (0–400 hz); **3 HIGH CUT** (1000–20000 hz) |
| HLPF | **1 HP FREQ** (20–18000 hz); **2 HP Q** (0.5–2); **3 LP FREQ** (20–18000 hz); **4 LP Q** (0.5–2); **5 HP SLOPE** (12 DB / 24 DB); **6 LP SLOPE** (12 DB / 24 DB) |
| LPF | **1 FREQ** (20–18000 hz); **2 Q** (0.5–2); **3 SLOPE** (12 DB / 24 DB) |
| ACOUST | **1 BODY** (0–100); **2 TOP** (0–100); **3 MODE** (STANDARD / JUMBO / PIEZO / ENHANCE); **4 MIX** (0–100); **5 LEVEL** (0–100) |
| LINESEL | **1 FX LEVEL** (0–150); **2 OUT LEVEL** (0–150) |
| RAINSEL | **1 DRY** (0–150); **2 WET** (0–150) |
| SPLIT | **1 AMP A** (0–150); **2 AMP B** (0–150); **3 WIDTH** (0–100) |

### Amp / Capture

| Effect label | Controls in order (pedal range or choices) |
|---|---|
| US-DLX | **1 GAIN** (0–100); **2 BASS** (0–100); **3 MID** (0–100); **4 TREBLE** (0–100); **5 BRIGHT** (0–100); **6 MASTER** (0–100); **7 LEVEL** (0–100) |
| US-DBL | **1 GAIN** (0–100); **2 BASS** (0–100); **3 MID** (0–100); **4 TREBLE** (0–100); **5 BRIGHT** (0–100); **6 MASTER** (0–100); **7 LEVEL** (0–100) |
| CHIME | **1 GAIN** (0–100); **2 BASS** (0–100); **3 MID** (0–100); **4 TREBLE** (0–100); **5 CUT** (0–100); **6 MASTER** (0–100); **7 LEVEL** (0–100) |
| JAZZ | **1 GAIN** (0–100); **2 BASS** (0–100); **3 MID** (0–100); **4 TREBLE** (0–100); **5 BRIGHT** (0–100); **6 MASTER** (0–100); **7 LEVEL** (0–100) |
| UK-800 | **1 GAIN** (0–100); **2 BASS** (0–100); **3 MID** (0–100); **4 TREBLE** (0–100); **5 PRESENCE** (0–100); **6 MASTER** (0–100); **7 LEVEL** (0–100) |
| CALI | **1 GAIN** (0–100); **2 BASS** (0–100); **3 MID** (0–100); **4 TREBLE** (0–100); **5 PRESENCE** (0–100); **6 MASTER** (0–100); **7 LEVEL** (0–100) |
| BROWN | **1 GAIN** (0–100); **2 BASS** (0–100); **3 MID** (0–100); **4 TREBLE** (0–100); **5 PRESENCE** (0–100); **6 MASTER** (0–100); **7 LEVEL** (0–100) |
| SL-100 | **1 MODE** (CLEAN / CLEAN BRT / CRUNCH / CRUNCH BRT / LEAD); **2 GAIN** (0–100); **3 BASS** (0–100); **4 MID** (0–100); **5 TREBLE** (0–100); **6 PRESENCE** (0–100); **7 MASTER** (0–100); **8 LEVEL** (0–100) |
| BASSAMP | **1 DRIVE** (0–100); **2 BLEND** (0–100); **3 BASS** (0–100); **4 MID** (0–100); **5 TREBLE** (0–100); **6 LEVEL** (0–100) |
| NAM | **1 MODEL** (0–63); **2 GAIN** (-12–12 dB); **3 LEVEL** (0–100); **4 BASS**, **5 MIDDLE**, **6 TREBLE** (-12–12 dB each); **7 QUALITY** (0 ENHANCED, 1 STANDARD) |

### Pitch

| Effect label | Controls in order (pedal range or choices) |
|---|---|
| DROP | **1 DROP** (1/2 STEP / 1 STEP / 3/2 STEP / 2 STEP / 5/2 STEP / 3 STEP); **2 MIX** (0–100) |
| OCTAVE | **1 DRY** (0–100); **2 SUB OCT** (0–100); **3 OCT UP** (0–100) |
| SUBOCT | **1 DIRECT** (0–100); **2 OCT 1** (0–100); **3 OCT 2** (0–100); **4 TONE** (0–100) |
| BASS | **1 SUB** (0–100); **2 DRY** (0–100); **3 TONE** (0–100); **4 LEVEL** (0–100) |
| FREQOUT | **1 GAIN** (0–100); **2 ONSET** (0–100); **3 TYPE** (SUB / 1ST / 2ND / 3RD / 5TH / NAT LO / NAT HI); **4 DRY** (ON / OFF) |

## Raw MIDI examples (advanced)

These are MIDI bytes (hex), not USB packets. MIDI routing tools and controller
editors normally construct USB packets themselves.

| Bytes | Meaning |
|---|---|
| `C0 00` | Load preset 01 |
| `B0 01 7F` / `B0 01 00` | Block 1 on / off |
| `B0 34 32` | Block 5 parameter 3 to 50 (CC 52, value 50) |
| `B0 64 7F` | Full overall volume |
| `B0 68 7F` | One tap-tempo press |
| `B0 69 7F` / `B0 69 00` | Tuner on / off |
| `B0 6A 7F` / `B0 6B 7F` | Next / previous preset |
| `B0 6C 2F` | Scene mask 47 |
| `B0 00 7F` / `B0 00 00` | Global bypass on / off |
| `B0 6E 7F`, then `F8` ticks | Enable and receive MIDI Clock |
| `B0 6F 7F` / `B0 6F 00` | Footswitch tap tempo on / off |
| `B0 70 01` | Tap note dotted 1/8 |
| `B0 71 7F` / `B0 71 00` | Footswitch tap target global / selected |

USB-MIDI examples on cable 0: PC 0 = `0C C0 00 00`, block 1 on =
`0B B0 01 7F`, clock = `0F F8 00 00`. Frost's website SysEx protocol remains
separate and works alongside these standard messages.

### Website protocol additions (developers)

These are payload bytes inside the existing GP-5 nibble/CRC SysEx framing,
not raw MIDI bytes to send directly. `web/pedal.js` builds the outer frame;
`web/live.js` implements recall and completion polling. Numbers below are hex.

| Payload | Reply payload |
|---|---|
| `7E 1C` | `7E 1C 01 current queued busy error bypass volume ready` |
| `7E 1D index` | `7E 1D accepted`; queue preset index 0–59, accepted = 0/1 |
| `7E 1E` | `7E 1E 01` followed by null-terminated `FROST_FW:` and semantic version |
| `7E 1F o0 … o8` | `7E 1F accepted`; reorders the live chain, `o[position]` = slot (a permutation of 0–8); settings stay with their blocks |
| `7E 20 index [name]` | `7E 20 accepted`; saves the live sound as preset index 0–59, with an optional name of 1–16 ASCII characters |
| `7E 20` | `7E 20 01 busy error current reason retries`; save status: poll until busy is zero; error non-zero means the save failed. Reason: 2 busy, 3 revision, 4 checksum (the sound changed while it was read back), 5 storage, 1 other; the read-back restarts up to 4 times before failing |
| `7E 22 i [w]` | Read-only. `7E 22 01 total(4) clock(4) kept first n w sysex(4) copied_at(4)`, then `n` entries of `ms(4) packet(4)`: the MIDI log (see below) |

The MIDI log is for the website's diagnostic report: the last 64 MIDI messages
that reached Frost before any filtering (USB from a computer or from a
controller on the USB HOST port, BLE), kept in RAM until the pedal is switched
off. `i` is the first entry to read (0 = the oldest kept); the reply carries up
to 8. `w` = 1 reads the copy the pedal keeps when the website sends its first
command after 10 seconds without one, i.e. what came before the website
connected; `w` = 0 or absent reads the live log. Multi-byte numbers are
little-endian: `total` counts every message logged so far, `kept` how many of
them can be read, `clock` the timing clock and other real-time bytes, which are
only counted, and `sysex` the SysEx packets, of which only the start of a
message that is not the website's is logged. `copied_at` is the time of the
copy in milliseconds, 0 before there is one. Each entry is the time in
milliseconds (bit 31 set: a footswitch action Frost ran itself) and the 4-byte
USB-MIDI packet as it arrived. The website's own command that made the copy is
not in it.

In status, current/queued are zero-based preset numbers; `FF` means none.
Busy covers preset recall and IR asset work. Error is the preset client's
error code (zero means no error); ready also requires the editor and global
settings to settle. Queue acceptance is not completion. Send a load once,
then poll until queued is `FF`, busy is zero, ready is one and current matches
the requested index. A lost reply does not authorize retrying a recall: the
first request may already have loaded the sound. The website does not retry it.

If a command has no effect, check channel 1, controller custom mode, USB host
routing, preset existence, block order and whether the pedal is busy. Stop
other routed MIDI sources before investigating unexpected changes.
