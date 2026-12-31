# Recorded drum kits

Four kits recorded on real drums and two from the Hydrogen drum machine, for the Drums page (Kit menu). One is read when it is chosen and one is kept in memory at a time.

| Kit | Files | Drums | Author | License | Source and commit |
|---|---|---|---|---|---|
| Real rock | `rock` | Naked Drums: Yamaha Recording Custom, Ayotte snare, Sabian cymbals | **Wilkinson Audio**; SFZ version by kinwie | CC BY 4.0 | [WilkinsonAudio.NakedDrums](https://github.com/sfzinstruments/WilkinsonAudio.NakedDrums) `407732a` |
| Real natural | `natural` | DRSKit 1.0: handmade by Jes Eiler, Paiste cymbals | Lars Muldjord, Bent Bisballe Nyeng and the DrumGizmo team, with Jes Eiler (DRSDrums); SFZ version by kinwie | CC BY 4.0 | [DrumGizmo.DRSKit](https://github.com/sfzinstruments/DrumGizmo.DRSKit) `b014489` |
| Real metal | `metal` | MuldjordKit 1.0: Tama Superstar | Lars Muldjord and the DrumGizmo team; SFZ version by kinwie | CC BY 4.0 | [DrumGizmo.MuldjordKit](https://github.com/sfzinstruments/DrumGizmo.MuldjordKit) `fc16571` |
| Real jazz, and the rim of Real metal | `jazz` | Virtuosity Drums, played by Austin McMahon | Versilian Studios with Austin McMahon | CC0 1.0 | [virtuosity_drums](https://github.com/sfzinstruments/virtuosity_drums) `9f04cf9` |
| Claps of the four kits above | | VCSL | Versilian Studios | CC0 1.0 | [VCSL](https://github.com/sgossner/VCSL) `7f9e4b5` |
| Real GM rock | `gmrock` | GMRockKit: a rock kit, five layers a piece | Glen MacArthur and Sebastian Moors | **GPL-3.0 or later** | [hydrogen](https://github.com/hydrogen-music/hydrogen/tree/37f04a83c27ea17f66bb5fbede012acb3dc74ba1/data/drumkits/GMRockKit) `37f04a8` |
| 808 style | `ochocho` | TR808EmulationKit: drum machine sounds synthesized from scratch in that style | ArtemioLabs | **GPL-3.0 or later** | [hydrogen](https://github.com/hydrogen-music/hydrogen/tree/37f04a83c27ea17f66bb5fbede012acb3dc74ba1/data/drumkits/TR808EmulationKit) `37f04a8` |

Licenses: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/). No author endorses Frost.

**The two GPL kits** (`gmrock.flac`, `gmrock.kit`, `ochocho.flac`, `ochocho.kit`) are under the [GNU GPL, version 3](GPL-3.txt) or, at your option, any later version, without any warranty. Frost's MIT license does not cover them. Their sources are the original sounds at the commits above and [build_hydrogen.py](build_hydrogen.py), which makes these files from them. Changed on 2026-12-31: brought to 48 kHz stereo, with the hi-hat to the right, the crash to the left and the toms apart; high-passed, levelled, trimmed and faded. The sounds that came with one layer (all of 808 style, and the claps of Real GM rock) got three softer and duller ones.

**What was changed in the recorded kits.** Each hit is a stereo mix of the close, overhead and room microphones, equalized, with only the highest peaks rounded, at 48 kHz and 16 bits, with the silence before it removed and its tail faded. Each piece keeps 6 to 28 hits, from soft to loud. Real rock also has its drum room compressed.

A `.kit` file is text: piece, level (dB under the piece's loudest hit), gain, start and length in frames of the `.flac`. `#@ mezcla` turns on drummer accents and a parallel compressor for that kit.
