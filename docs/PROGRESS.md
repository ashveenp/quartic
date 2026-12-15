# Quartic: progress

Last updated: 2026-12-15 (milestone 2 session).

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

## Milestone 2 (Four voices): done, 2026-12-15 (Ashveen listened and approved: "It plays beautifully")

- New file `app/voices.c` (GPL-3.0-only, written fresh, nothing ported from Felucca or Pirogue), included by `app.c`. It holds the four voices, the fixed patterns, a sample-counting clock and the early reverb. `app_render` and `app_panic` moved into it.
- PLAY starts a render clock (sixteenth-note steps: 16 a bar in 4/4, 24 in 6/4) that loops a 4-bar pattern for each player. The chord changes every 4 bars through the roots 0, 3, 0, 4 of the mode; in the third bar one note of the keys moves a step. The form clock and the patterns are independent for now: the patterns ignore the modules (milestone 3).
- Drums: soft sine kick with a fast pitch drop, rim (noise click over a short tone), closed hats (accented and soft), ghost taps. Bass: a warm sine with a little third harmonic, roots, a fifth, a fourth below. Keys: four notes stacked in fourths (open voicing), pairs of slightly detuned triangles left and right, darkened, slow swell, released a beat before the next chord. Melodist: an FM bell (modulator an octave up) in short phrases with gaps. The template's keys voice still plays from the keys.
- Reverb: four short delay lines feeding each other, fixed settings. ROOM (GLO, K1) turns its size and amount; DISTANCE, MATTER and ORBIT still do nothing (milestone 4).
- PLAYER screen: LEVEL (K4) works for each player; TALK, LOOSE, TONE do nothing yet. HOME's quadrants flash when that player plays a note.
- Output is soft-limited. Measured here (host simulator, one voice at a time, default levels): drums peak -12 dBFS, bass -20, keys -16, melodist -17, all four together -12 with the room at its largest. Pitches checked by spectrum (bass D2 at 73 Hz, keys D G C F, melodist A5).
- New test `app/tests/milestone2.txt` (each voice alone is audible and under -3 dBFS, all four never clip in 4/4 and 6/4 with the room up, silence before PLAY and after the tail). All five scripts pass. Firmware builds (RAM .data+.bss 58,740 B of 98,304); emulator builds. Nothing installed on hardware.
- Not verified: the real chip's processing load. The simulator reports about 0.7 % of real time on this machine, which says little about the FM-1. The second core is not built in at all (`cpu2` is off), so the render runs on one core by construction; if the load is too high on the device, milestone 4 will need cheaper reverb or `cpu2`.

### Milestone 2, rounds 2 to 4: from guessed synth voices to Felucca's FM6 patches (2026-12-15)

- Ashveen judged the first synth lead and pad, then a set of physical-model sounds I tuned blind, then a jazz-combo imitation (acoustic drums, walking bass, piano, vibes, swing) as unsatisfying ("off-tune MIDI madness"). Those experiments are in git history (commits 6e0b62a and 52004c5) and are gone from the code. Lesson: sounds tuned without hearing them do not work; use authored presets and let Ashveen choose by ear.
- Now: the drums (as at commit 8f6ea94: Ashveen said they were good) and the bass (plucked sine with overtones, "ok") are as before. KEYS and MELODIST are played by Felucca's FM6 engine: `app/fm6_core.c` (msfa in integer C, Apache-2.0), its eight factory patches (TINE EP, BELL, FM BASS, BRASS, PAD, MARIMBA, ORGAN, PLUCK; `app/fm6_patches.h`, from `scripts/gen_fm6_patches.py`) and its tables (`app/fm6_tables.h`, from `scripts/gen_fm6_tables.py`). Licences in `LICENSING.md`.
- TONE (PLAYER, K3) picks the patch for KEYS (default PAD) and MELODIST (default TINE EP), 0..7, shown by name. Four voices for the keys, two (alternating) for the melodist. The melody still uses only the chord's own notes. Pitches checked by spectrum (the keys' chord is D, G, C, F in D Dorian).
- Levels matched by measurement (peaks below the -12 dBFS ceiling), not by ear. Percussive patches (MARIMBA, PLUCK, BELL) are quieter than sustained ones (PAD, ORGAN, BRASS) at the same setting.
- Not verified: how the patches sound to Ashveen, and the load on the FM-1 (the simulator says about 1 % of real time on this machine). FM6 is integer-only, so the chip should suit it better than the float drums, bass and reverb, which are the likelier load risk.
- Round 5 (Ashveen: "PAD for the keys. Still not convinced by the lead. Tine EP is the best sounding, but still not great"): the keys are locked to PAD (TONE does nothing there). The melodist's TONE now steps through TINE EP and four variants made by editing that patch: SOFT TINE and MELLOW TINE lower the modulators (rounder, less glassy; centroid about 1330 Hz down to 860 and 640), LONG TINE adds slower carrier decay, DEEP TINE plays an octave lower. Ashveen's verdict: SOFT TINE sounds best so far, so it is now the melodist's default (the others stay for auditioning).
- Round 6 (Ashveen: it is the melody and how the instruments mesh; maybe the bass is too sustained): everything held too long, so the parts blurred. Bass is now short plucks that land with the kick (about 0.8 s, then silence); the keys chord lets go halfway through bar 2, comes back softer with one note moved in bar 3, and stops before the bar ends (bar 4 has no keys); the melodist's notes are about 40 % shorter. Patterns only; no new sounds.
- Round 7 (Ashveen: "much better", asked for the lead to answer the bass, or sit an octave higher): the lead's pattern is rewritten to play only in the gaps between the bass plucks (measured: 5 % of its energy falls while the bass sounds). Also a sixth melodist TONE, SOFT HIGH (SOFT TINE an octave up), to hear the register. Ashveen's verdict: SOFT HIGH is too high, so it was removed and SOFT TINE stays (the register is unchanged).
- Round 8 (Ashveen: the exchange works "a bit"; wants some longer lead notes and short phrases): the lead is now phrases of two or three notes leading into a longer note (up to about 1.1 s in 4/4), with rests between; the long notes may ring into the next bass pluck. Still chord tones only.
- Round 9 (Ashveen: drop the EP sound; aim for a mellow electronic koto-like lead in the manner of Aphex Twin, Boards of Canada or Bola): the melodist's TONE is now KOTO, KOTO LONG, KOTO LOFI (a plucked-string model, Karplus-Strong, written fresh in `voices.c`; LOFI drops the sample rate to a third and softens it), then Felucca's PLUCK as authored, then SOFT TINE as a fallback. Measured: pitch correct (G4 on the first note), fundamental strongest, under 2 % of the energy above 2 kHz while a note rings, notes ring about 1.5 s (KOTO) and longer (LONG). The first blind-tuned voice since round 4, so Ashveen's ear decides.
- Round 10 (Ashveen likes KOTO; wants a softer pluck, a rounder sound and a tail): the pluck fades in over about 7 ms from a softer noise burst, the string loop and a final filter are darker (centroid about 3900 Hz down to about 1500 Hz), and a note that is let go now fades over about half a second instead of stopping at once. A third string keeps a new note from cutting off a ring still sounding.
- Round 11 (Ashveen: "starting to sound like something"; lead too loud; wants a delay to blend it): the lead is about 5 dB quieter (`VGAIN[3]` 1.00 to 0.50, including the delay's added energy) and has a stereo delay: left echo a dotted eighth later, right an eighth later, each repeat darker. The echoes are stored at an eighth of the sample rate (10 kB), so they are soft and dark by design. Measured: the echo correlation peaks at 0.5625 s (left) and 0.375 s (right) at 80 BPM. RAM now 78,788 B of 98,304 B, so milestone 3 has about 19 kB to work with.
- Round 12 (Ashveen: a metallic, bit-crushed trail in the delay echoes, "not jarring but I can hear it"): the delay stored its echoes as plain 16-bit values at a coarse scale, so a repeat fading below about -50 dB was rounded to a few steps (grain), and the rate drop had only a crude filter. Now the echoes are stored companded (square root of the level: about 50 times finer steps for quiet repeats), with two soft filters before the rate drop and two after. Energy above 4 kHz fell by about 15 to 55 % on the three string tones. Same 10 kB of memory.

## Next: milestone 3 (Listening)

The players' state and the interplay rules: the first piece that evolves on its own. Begin with a plan and wait for Ashveen's go-ahead. Still to do later: odd meters, successor probabilities, testing the default form on ambient and IDM material, the PLAYER knob names (milestone 4), HOME's final knob mapping (milestone 5), DISTANCE, MATTER and ORBIT with the full reverb (milestone 4).

## Ashveen must do by hand

Done: the repository is public and GitHub Pages is on (confirmed 2026-12-15; the emulator is used at https://ashveenp.github.io/quartic/emu/).

1. In the cloud environment: add `ashveenp/quartic` to its repositories if the settings offer it, and paste `scripts/cloud_setup.sh` into the environment's setup script (same tools as Pirogue). The milestone 1 session had to run it by hand because the firmware tools were missing on the fresh machine. Keep `pkgman.jieliapp.com`, `jl-update.oss-cn-shenzhen.aliyuncs.com` and `gitee.com` in the allowed domains.
2. Before any public release (not needed yet): check that the id prefix `FM-1_74` in `app/fm1.toml` is not used by another firmware on the firmware hub's list. Each firmware has an identity number the FM-1 and the update tools use to tell apps apart; ours is a guess.
