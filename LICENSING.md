# Licensing

Quartic is **GPL-3.0-only** (`LICENSE`, and `licence = "GPL-3.0-only"` in `app/fm1.toml`).

## Third-party code

| Part | Licence | Where |
| --- | --- | --- |
| fm1-base (platform layer, simulator, emulator, tools) | MPL-2.0, file by file | `base/` (git submodule, pinned) |
| felucca-bsp (chip and board support) | see its own files | `base/bsp/` (nested submodule) |
| Barlow fonts | SIL OFL 1.1 | fetched by the build from `base/web/fonts` |
| JieLi AC79 SDK files used by the build | Apache-2.0 | downloaded at build time, never committed |

`app/` started as a copy of `base/template/` (MPL-2.0, Charles Vestal), with Pirogue's small adaptations (name, no Bluetooth). Those files keep their own headers.

## Code ported from Pirogue or Felucca

Pirogue (github.com/ashveenp/pirogue) is GPL-3.0-only, by the same author. Felucca (github.com/hugelton/Felucca) is GPL-3.0-only.
Every ported file keeps its copyright header and is listed here.

| Quartic file | Ported from | Copyright holder(s) | Notes |
| --- | --- | --- | --- |
| (none yet) | | | |

| File | From | Licence | Notes |
| --- | --- | --- | --- |
| `app/fm6_core.c` | Felucca `firmware/src/fm6_core.c` (commit f5b8b5d), by Leo Kuroshita and Hügelton Instruments: a C port of msfa (Google Inc. and Pascal Gauthier, from Dexed) in integer arithmetic | Apache-2.0 (the file's own header, kept as it is) | Copied unchanged. The six-operator FM synthesis that plays the keys and the melodist. |
| `scripts/gen_fm6_patches.py`, `app/fm6_patches.h` | Felucca `tools/gen_fm6_patches.py` | GPL-3.0-only | The script is copied unchanged; the header is its output. The eight factory patches are Felucca's own (no factory ROM data of any instrument). |
| `scripts/gen_fm6_tables.py`, `app/fm6_tables.h` | the FM6 tables and the sine from Felucca's `tools/gen_tables.py` and Felucca-Engines' `tools/gen_engine_tables.py` | GPL-3.0-only and MIT | A short script made from those; the header is its output (SINE, FM6_EXP2, FM6_DETUNE and the rest). |
| `app/voices.c` (`fm6_max`, `fm6_unpack`) | Felucca `firmware/src/eng_fm6.c` | GPL-3.0-only | Two small functions copied into Quartic's own file, marked in a comment there. |
| `app/voices.c` (`uv_on`, `uv_tick`: CHIP OST, GLASS, BOWED, CHOIR, BRASS, ORGAN, CELLO, LOFI KEY, TAPE PNO, WURLI, MUSIC BOX, KALIMBA, and the bass presets SUB, FM BASS, REESE) | the motif voices of Sillon's `firmware/src/dsp/sillon.c` (commit 86061d2), by gtredlink | GPL-3.0-only | The recipes only (each voice's oscillators and their ratios, the resonant low-pass swept by an envelope, the attack and decay shapes), written anew in Quartic's own file with its own settings for held chords and phrases; no lines copied. Credited in a comment there. |
