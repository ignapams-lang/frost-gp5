# Frost website source

The user-facing guide is [Website Guide](../docs/Website%20Guide.md).
Serve this directory over localhost or HTTPS; opening index.html as a file
does not provide a supported Web MIDI connection.

| Files | Responsibility |
|---|---|
| manifest.webmanifest, icon-*.png, pwa.js, pwa-worker.js | Installed app metadata, update UI and generated service worker template |
| index.html, style.css | Page structure and approved Frost appearance |
| studio.css | Default Frost workbench: horizontal navigation, compact chain cards and selected-block controls; reuses shared theme tokens |
| app.js | Navigation, connection state and serialized transfers |
| model_library.js | Combined model/IR routing, file detection, search and explicit block selection |
| live.js | Live chain, selected-block workbench, drawn-gear skins and preset recall/status |
| pedal.js, store.js | USB-MIDI transport and packed pedal storage |
| ble.js | The same editor protocol over Bluetooth LE MIDI (Web Bluetooth) |
| value_bubble.js | The value floating over a knob or slider dragged by touch |
| phone_menu.js, phone_sections.js, phone_keyboard.js, mobile.css, studio-phone.css | Phone layout: menu, page sections and room for the on-screen keyboard |
| setlist.js, setlist_view.js | Song library, performance order and browser drafts |
| ir.js | WAV cabinet import and conversion |
| convert_worker.js, converter/ | Browser-local capture conversion |
| native.html, native/ | Captures and cabinets for the experimental native NAM firmware; `convert.js` and `library.js` also serve the editor with the 48 kHz Frost build |
| firmware.js, flasher/ | Image recognition and USB firmware installation |
| sim.js | Demo pedal; no real device writes |
| looper_*.js, metronome*.js, drums_*.js, tempo.js, tuner_view.js | Looper, Drums page (MX5 drum machine, click and loops), one shared tempo and the tuner |
| drums_engine.js, drums_worklet.js, drums_patterns.js, drums_played.js | The drum machine engine (a port of the MX5 Bateria), its AudioWorklet, its 109 written rhythms and the 28 played by drummers |
| drums_files.js, drums_mine.js | The user's own kits and MIDI rhythms: reading and building them, and their dialog |
| midi_clock.js | The external MIDI clock the Drums page can follow |
| drumkits/ | The six kits made of samples, with their credits. Two of them (`gmrock`, `ochocho`) are GPL-3.0 or later, not MIT |
| drum_patterns.js | Built-in drum patterns of the Looper, written for Frost and rendered with the looper's synthesized kit (no samples) |
| dsp_cost.js, effect_usage.js, usage_view.js | DSP load estimate and effect usage counts kept in this browser only |
| effects.json, effects-48k.json | Generated effect/control catalogs: regular Frost and the experimental 48 kHz build |

After changing effect metadata, regenerate effects.json with
`python tools/export_effects.py` from the repository root. After changing
shared JavaScript, keep entry/import cache versions aligned. Browser tests
under tests/js/ check the storage, conversion and flasher behavior.

Documentation images in assets/docs/ are optimized browser screenshots of the
current source. Populated examples use a local documentation fixture with
synthetic names; the normal demo still has no storage. Keep original captures,
fixtures and image-processing tools outside Frost, and update screenshot
captions when a workflow changes. Never use private captures or pedal data.

No firmware, capture or cabinet file is bundled in this directory. The
firmware manifest's file field stays empty for separate beta delivery. The
uploader recognizes registered release hashes after package validation;
custom source builds can have different hashes and identification strings.

The GitHub Pages workflow is manual. Publishing this directory does not
publish the rest of the repository, build output or private assets.

The manual Pages staging command generates sw.js and version.json with an
editor-only content fingerprint. The existing web VERSION remains the source
version; staging appends the fingerprint to versioned resource URLs and embeds
it in the main HTML. The worker verifies each shell asset before activation;
firmware manifests/images and external requests bypass its cache. To exercise
the PWA locally, serve the staged output on localhost (not the raw source).
