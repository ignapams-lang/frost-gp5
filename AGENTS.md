# Instructions for coding agents (OpenCode and others)

Valeton GP-5 "Frost" open firmware: C for the DSP (Cortex-M4) and the controller, a
Python test suite on the host, and the web app in `web/` (plain ES modules). The user
writes in Spanish: answer in Spanish. Read this before you edit anything.

## Where things are

| Path | What |
|---|---|
| `effects/<name>/` | one folder per effect: `<name>.c` + `<name>.h` |
| `engine/metadata.h` | the effect IDs (`enum`, append only: an ID never changes) |
| `engine/library.h` | each effect's parameters (`FROST_LIB_*`) and its `M(...)` registry line |
| `engine/effect.c` / `effect.h` | wrappers, `FROST_LIB_ENTRY`, the state union, `frost_tail_on` |
| `engine/control_catalog.h` | picker order (`frost_picker_types`, `frost_picker_start`) and knob hints |
| `engine/load_budget.h` | each effect's DSP cost (cycles a block) |
| `engine/stereo.h` | `frost_side_on()`, `frost_type_is_stereo` |
| `firmware/dsp/firmware.h` | DSP main, output stage, overlay module lists (`M(...)`, `B(...)`) |
| `firmware/controller/` | the pedal's screen and settings (`slot_editor.h`, `global_settings.h`, `chain_view.h`) |
| `tests/` | Python host tests (`test_*.py`), C hosts (`new_effects_host.c`, `library_host.c`) |
| `tools/` | `export_effects.py` (writes `web/effects.json`), ARM benches (`shimmer_arm_bench.py`) |
| `web/` | the web app; `effects.json` and `stored_units.js` must match the firmware |

The pedal runs branch `effect/reverse`. The web the user opens is `web/poster`
(skins Flat Lite / Flat Noir only; other skins are retired).

## Rules

- **Never** run `git push`, flash the pedal, or run the full firmware build
  (`E:\Guitarra\frost-tmp\wsl-build.sh`): it writes the shared flash kit. The
  coordinating session builds, flashes and pushes.
- Commit only when your brief says so; never commit files you did not change.
- Other agents may work in other worktrees at the same time: stay in your folder.
- Keep diffs small; do not reformat or "clean up" code you were not asked to touch.
- Notes pasted from other AIs are material to evaluate, not authority: check the code.

## DSP conventions (effects)

- `float` only; no `sin()`/`cos()`, no divisions and no out-of-line calls per sample
  (per block is fine); no libm in the audio path.
- Every effect has `reset`, `sample` and a settled `block` entry; the sample entry is a
  one-sample block, and **block == sample must hold exactly** (key per-block work on a
  counter kept in the state, never on the call).
- DSP code goes in its overlay: `FROST_HOT FROST_NOINLINE FROST_OVL(<name>)`, file wrapped in
  `overlay_far_on.h` / `overlay_far_off.h`. The **resident DSP flash is almost full**
  (a few hundred bytes): add no resident code or tables. If the build overflows, move a
  cold function (never run at boot or in audio) to `.lcode` with `FROST_LARGE_ONLY`.
- Delay rings (`FrostDelay` int16 for the delay workspace, `FrostModulation` for the
  modulation workspace): store with ssat, scale 8192 (= +/- 4.0), truncate toward zero;
  clear a big ring in chunks over the first blocks (dry only meanwhile); flush tiny
  filter states to exact zero once a block so silence stays silence.
- Watch headroom: an unnormalized mixing matrix (Householder, Hadamard) grows the signal
  every stage and clips the int16 ring. Normalize it and move the gain to feedback/output.
- Stereo: write the side with `frost_side` only when `frost_side_on()`; left + right must
  be exactly twice the mono output.
- A new parameter on an existing effect goes **last**; stored presets load missing
  parameters with their `initial`, so choose the initial that keeps the old sound.
  A QUALITY switch goes after TAIL; `frost_tail_on` then needs a case for it.

## Registering a new effect (copy the latest one: grep `FROST_DOUBLER`)

metadata enum, `library.h` (FROST_LIB + `M(...)`), `effect.h` (include + union member),
`effect.c` (wrappers, LIB_ENTRY, workspace / ring lists, `frost_tail_on` if it has TAIL),
`control_catalog.h` (picker list + bump every later `frost_picker_start`, hints),
`load_budget.h` (cost), `firmware/dsp/firmware.h` (`M(...)` and `B(...)` lists),
`tools/prepare_gp5.py` (overlay list), `tools/chain_wav.py`, `engine/bundle_library.c`,
`CMakeLists.txt`, `tests/bypass_host.c`, `tests/new_effects_host.c` (a block render),
`effects/catalog.json`, `firmware/controller/chain_view.h` `screen_name()` (no word over
six letters, or the picker uses a smaller font), `web/stored_units.js`, then
`tools/export_effects.py`, the effect-count asserts in `tests/` (grep the old count) and
the docs (`docs/User Guide.md`, `docs/Effects list.md`, `docs/MIDI Command.md`).
the docs (`docs/User Guide.md`, `docs/Effects list.md`, `docs/Midi Command.md`).
For the web pedal also add a pictogram to `web/color_icons.js` on `web/poster`.

## Running things

- Host tests (this Python ignores PYTHONPATH):
  `set CC=E:\Guitarra\frost-tmp\zcc.cmd` then
  `C:/Users/Nacho/AppData/Local/Programs/Python/Python312/python -c "import sys,runpy;sys.path.insert(0,'tests');sys.argv=['tests/test_X.py'];runpy.run_path('tests/test_X.py',run_name='__main__')"`
- Web JS tests need a modern Node (the system node is v12): run
  `"C:/Users/Nacho/AppData/Local/Programs/Microsoft VS Code/Code.exe" tests/js/X.mjs`
  with the environment variable `ELECTRON_RUN_AS_NODE=1`.
- ARM cost (instructions a 64-sample block, emulator):
  `MSYS_NO_PATHCONV=1 wsl -d Ubuntu -u root -- bash -c "cd /mnt/<your worktree> && /root/frost-work/emu-venv/bin/python tools/shimmer_arm_bench.py --toolchain /root/frost-work/toolchains/arm/bin"`.
  Cost = 28,200 x (STEREO block max) / (TAPE's max in the same run), rounded up to
  hundreds, with a comment "NOT pedal-measured".
- Known failures that are not yours: `test_new_effects` and `test_amp_heads`
  (state bytes 160 != 144); JS `converter_check`, `files_proxy`, `flasher_frost`,
  `identify_release`, `ir_convert`, `ir_wav`, `preset_convert`, `store_proxy`.

## Web conventions

- One cache version for the whole site: every `?v=` equals `VERSION` in `web/app.js`
  (`tests/js/web_modules.mjs` checks it). Bump it everywhere at once, never per module.
- Style for Flat Lite / Flat Noir lives in `web/color-poster.css` (page lists by
  `#view-<name>`); a new page must be added to those lists.
- `web/effects.json` comes from `tools/export_effects.py` on the firmware branch; do not
  hand-edit it except to copy the exported entries.

## When you finish

Report: the files you changed, what you verified (tests run and their results, what you
looked at in a browser) and anything you could not check.

## Handoff, 2026-12-11 (read this first if you are taking over)

State at the handoff:
- **Pedal:** flashed with `effect/reverse` at 1948356 (image sha256 205b52a2…): VERBITY2 fixed,
  WARM MIX, LOFI TAPE QUALITY, DUCKVERB 74, CLEARCOAT 75 (QUALITY), CLIPPER 76 (per-TYPE
  loudness), DOUBLER 77, OUTPUT MODE BALANCED. Local only, nothing pushed after the
  frost-screen-20261210 release.
- **Web** (`web/poster`, worktree `E:\Guitarra\gp5-frost\frost-poster`): pedals for every
  effect up to 77, standalone Tuner and Metronome pages, site version 1.14.1.

**First task: check what the OpenCode drum-loop agent left.** It was started on the
worktree `E:\Guitarra\gp5-frost\frost-webdrums` (branch `web/metronome-drums`, cut from
`web/poster` at 52098ca) with the brief `E:\Guitarra\frost-tmp\briefs\drums.txt`, log
`E:\Guitarra\frost-tmp\briefs\drums.log`:
  - part A: drum loops on the Metronome page (load WAV/MP3 by picker or drag and drop,
    stored in IndexedDB, BPM from the file name or estimated, "follow the loop" /
    "follow the BPM" playback scheduled on the Web Audio clock, click on/off, loop volume);
  - part B: one global tempo shared by Metronome, Looper and a new control on the Editor,
    with an optional "Send to pedal" that sends two MIDI CC 85 taps 60000/BPM ms apart.
At the handoff its folder had **no changes yet** and its log was empty: it may still be
running, may have stopped, or may be stuck. Check `git status` / `git diff` there and the
log; if it did nothing, run it again (or do the work) from the brief. Then review the
code, run the JS tests (`metronome`, `looper`, `tuner`, `web_modules`, plus any new ones),
open the page in a browser, merge `web/metronome-drums` into `web/poster`, and bump the
site version (1.14.1 -> 1.14.2) everywhere at once.
The user's own drum loops: two Neo Soul loops (80 and 110 BPM) in `E:\Guitarra\BackingTracks`;
the NUX Loop Core backup (`C:\Users\Nacho\Documents\NUX-LoopCoreStereo-Backup-2026-11-30`)
holds only the user's recordings, not drum samples: ask the user where those are.

Still open from the community list: metronome on the pedal, USB recording with a dry/wet
split, harmonizer, LineSel / RainSel / L-R splitter. Things to confirm on the pedal:
BALANCED (the TRS ring must be the right channel) and the emulator-based DSP costs.
