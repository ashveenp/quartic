# Quartic: progress

Last updated: 2026-12-15 (milestone 0 session).

## Scaffold: done

- Repository created (`ashveenp/quartic`, private for now) and laid out like Pirogue: `base/` (fm1-base pinned at 146c05c, bsp at eb01a61), `app/` (the template with the name and no-Bluetooth adaptations), `docs/`, `scripts/`.
- `app/fm1.toml` and `app/app.h` set for QUARTIC: `id_prefix = "FM-1_74"`, `ble = false`, `companion = true`, GPL-3.0-only, author Ashveen. The id prefix is a guess at an unused one: check it against the firmware hub's list before any release.
- Verified here: host simulator builds, `basic.txt`, `companion.txt` and `screens.txt` pass; firmware builds (`quartic.fwsc`, identity FM-1_7400); browser emulator builds. Nothing installed on hardware.
- `CLAUDE.md`, `LICENSE`, `LICENSING.md`, `README.md` and a first draft of `docs/SPEC.md` written.

## Milestone 0 (the spec): decisions made, 2026-12-15

All eight open questions in `docs/SPEC.md` are decided: the human conducts the quartet; a ROOM screen on GLO (ROOM, DISTANCE, MATTER, ORBIT) and four knobs per screen; meters 4 and 6 first; modal harmony; a 10-module arc of 8 minutes; SAVE stores a room with a seed (0000-0000 rolls a new one on PLAY); Felucca voices, one shared reverb, nothing from Pirogue yet; a 2x2 HOME in an ECM look (black, white, gray, red).

## Milestone 1 (Skeleton): built, 2026-12-15, waiting for Ashveen to listen

- Six screens in the ECM look (black, white, gray, red): HOME (2x2 players, arc strip with the red dot, four knobs), ROOM (GLO), SETUP (SEL), FORM (SEQ), PLAYER (EDIT, SELECT chooses the player), SAVE. Each has four knob parameters shown as labels and numbers.
- A clock at the setup tempo walks the ten-module form (160 bars at LENGTH 8; PLAY starts from OPEN and loops). MODULE (HOME, K4) jumps to a module. Players' roles and activity bars are placeholders from a table (call and response and feature move the lead on their own); the melodist's quadrant flashes when you play a key.
- PLAY with the seed at 0000-0000 rolls a random seed (shown on FORM; rolled again each PLAY until you type one).
- Look revised after Ashveen's listen: bolder (thicker frames, a faint red glow on the leader, bold role words and knob values, the big face for key, seed and player names, a thicker arc, MATTER thickens the room's walls). The lead only changes hands while PLAY is running (every 2 bars in call and response).
- Sound: still the template's single voice from the keys (sine or triangle with PRESET). Nothing else makes sound; ROOM, TENSION, DENSITY (except the bars), the seed and all PLAYER knobs do nothing yet (the screens say SOON where it applies).
- SAVE still stores only the template's settings (octave, wave): rooms and the seed are saved in milestone 5. This kept `basic.txt` and `companion.txt` unchanged; both pass, as does `screens.txt`.
- New test script `app/tests/quartic.txt` (screens, knobs, buttons, clock, module jumps). All four scripts pass. Firmware (`quartic.fwsc`, 92,860 B, build checks ok) and the emulator build. Nothing installed on hardware.
- `words.tsv` has the new screen words.
- Needed `scripts/cloud_setup.sh` this session (the AC79 SDK files were missing on the fresh machine); it finished with `cloud_setup: done`.

## Next: milestone 2 (Four voices)

Drums, bass, keys and melodist each make sound with fixed test patterns, and a simple early reverb. Begin with a plan and wait for Ashveen's go-ahead. Still to do later: odd meters, successor probabilities, testing the default form on ambient and IDM material, the PLAYER knob names (milestone 4), HOME's final knob mapping (milestone 5).

## Ashveen must do by hand

Done: the repository is public and GitHub Pages is on (confirmed 2026-12-15; the emulator is used at https://ashveenp.github.io/quartic/emu/).

1. In the cloud environment: add `ashveenp/quartic` to its repositories if the settings offer it, and paste `scripts/cloud_setup.sh` into the environment's setup script (same tools as Pirogue). The milestone 1 session had to run it by hand because the firmware tools were missing on the fresh machine. Keep `pkgman.jieliapp.com`, `jl-update.oss-cn-shenzhen.aliyuncs.com` and `gitee.com` in the allowed domains.
2. Before any public release (not needed yet): check that the id prefix `FM-1_74` in `app/fm1.toml` is not used by another firmware on the firmware hub's list. Each firmware has an identity number the FM-1 and the update tools use to tell apps apart; ours is a guess.
