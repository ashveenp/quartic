# Quartic: progress

Last updated: 2026-12-15 (milestone 0 session).

## Scaffold: done

- Repository created (`ashveenp/quartic`, private for now) and laid out like Pirogue: `base/` (fm1-base pinned at 146c05c, bsp at eb01a61), `app/` (the template with the name and no-Bluetooth adaptations), `docs/`, `scripts/`.
- `app/fm1.toml` and `app/app.h` set for QUARTIC: `id_prefix = "FM-1_74"`, `ble = false`, `companion = true`, GPL-3.0-only, author Ashveen. The id prefix is a guess at an unused one: check it against the firmware hub's list before any release.
- Verified here: host simulator builds, `basic.txt`, `companion.txt` and `screens.txt` pass; firmware builds (`quartic.fwsc`, identity FM-1_7400); browser emulator builds. Nothing installed on hardware.
- `CLAUDE.md`, `LICENSE`, `LICENSING.md`, `README.md` and a first draft of `docs/SPEC.md` written.

## Milestone 0 (the spec): decisions made, 2026-12-15

All eight open questions in `docs/SPEC.md` are decided: the human conducts the quartet; a ROOM screen on GLO (ROOM, DISTANCE, MATTER, ORBIT) and four knobs per screen; meters 4 and 6 first; modal harmony; a 10-module arc of 8 minutes; SAVE stores a room with a seed (0000-0000 rolls a new one on PLAY); Felucca voices, one shared reverb, nothing from Pirogue yet; a 2x2 HOME in an ECM look (black, white, gray, red).

## Next: milestone 1 (Skeleton)

The plan is at the end of `docs/SPEC.md`. Wait for Ashveen's go-ahead before writing code. Still to do later: odd meters, successor probabilities, testing the default form on ambient and IDM material.

## Ashveen must do by hand

1. Make the repository public (GitHub: Settings, scroll to Danger Zone, Change visibility). The session cannot do this.
2. Then switch on GitHub Pages (Settings, Pages, deploy from branch `gh-pages`, folder `/ (root)`), and run `./scripts/publish_emulator.sh` once so the branch exists.
3. In the cloud environment: add `ashveenp/quartic` to its repositories if the settings offer it, and use `scripts/cloud_setup.sh` as the setup script (same tools as Pirogue). Keep `pkgman.jieliapp.com`, `jl-update.oss-cn-shenzhen.aliyuncs.com` and `gitee.com` in the allowed domains.
