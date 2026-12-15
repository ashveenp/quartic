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
| `app/phys_dsp.c` | Felucca `firmware/src/phys_dsp.c` (commit f5b8b5d), by Leo Kuroshita and Hügelton Instruments, which ports DaisySP's physical models (Electrosmith, Emilie Gillet) to integer C | MIT (the file's own header, kept as it is) | Copied unchanged. Used by `app/voices.c` for the lead's and the pad's physical-model sounds. The preset settings in `voices.c` (KALIMBA, MARIMBA, BOWED METAL) are taken from Felucca's PHYS presets. |
