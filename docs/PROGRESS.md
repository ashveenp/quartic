# Quartic: progress

Last updated: 2026-12-15 (scaffold session).

## Scaffold: done

- Repository created (`ashveenp/quartic`, private for now) and laid out like Pirogue: `base/` (fm1-base pinned at 146c05c, bsp at eb01a61), `app/` (the template with the name and no-Bluetooth adaptations), `docs/`, `scripts/`.
- `app/fm1.toml` and `app/app.h` set for QUARTIC: `id_prefix = "FM-1_74"`, `ble = false`, `companion = true`, GPL-3.0-only, author Ashveen. The id prefix is a guess at an unused one: check it against the firmware hub's list before any release.
- Verified here: host simulator builds, `basic.txt`, `companion.txt` and `screens.txt` pass; firmware builds (`quartic.fwsc`, identity FM-1_7400); browser emulator builds. Nothing installed on hardware.
- `CLAUDE.md`, `LICENSE`, `LICENSING.md`, `README.md` and a first draft of `docs/SPEC.md` written.

## Next: milestone 0 (the spec)

Settle the open questions at the end of `docs/SPEC.md` with Ashveen, then plan milestone 1. Begin with a plan and wait for the go-ahead.

## Ashveen must do by hand

1. Make the repository public (GitHub: Settings, scroll to Danger Zone, Change visibility). The session cannot do this.
2. Then switch on GitHub Pages (Settings, Pages, deploy from branch `gh-pages`, folder `/ (root)`), and run `./scripts/publish_emulator.sh` once so the branch exists.
3. In the cloud environment: add `ashveenp/quartic` to its repositories if the settings offer it, and use `scripts/cloud_setup.sh` as the setup script (same tools as Pirogue). Keep `pkgman.jieliapp.com`, `jl-update.oss-cn-shenzhen.aliyuncs.com` and `gitee.com` in the allowed domains.
