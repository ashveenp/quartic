# Quartic: instructions for every session

## What this is

Quartic is firmware for the M-VAVE FM-1 synthesizer: a generative, improvisational electronic quartet. Four players
(drums, bass, keys, melodist) listen to each other and respond, in the way the musicians of the ECM label interact
(space, restraint, call and response), but with an ambient, electronic, IDM sound. Everything is synthesized, with
no samples.

`docs/SPEC.md` is the plan. `docs/PROGRESS.md` is the current state. Read both at the start of a session.

Quartic is a sibling of Pirogue (github.com/ashveenp/pirogue), a groovebox on the same base. Same architecture,
different paradigm: Pirogue is sequencer-first, Quartic is player-first.

## Layout

- `base/`: fm1-base (github.com/charlesvestal/fm1-base), a git submodule pinned to one commit (146c05c). Its own submodule is `base/bsp`.
- `app/`: Quartic itself (started from `base/template/`): `app.c`, `app.h`, `fm1.toml`, `words.tsv`, `tests/`, `docs/`.
- `docs/`: `SPEC.md`, `PROGRESS.md`.
- `scripts/`: `cloud_setup.sh` (installs the tools on a fresh machine), `publish_emulator.sh`.
- `LICENSE` (GPL-3.0), `LICENSING.md` (third-party and ported code).

## Build and test

Run from the repository root. `source ~/.quartic_env` first in a fresh shell (it sets `JIELI_TOOLCHAIN`, `AC79_SDK` and
Emscripten; on a machine set up for Pirogue, `~/.pirogue_env` is the same file). If the tools are missing, run `bash scripts/cloud_setup.sh`.

```bash
python3 base/tools/build.py app                # firmware: app/build/quartic.fwsc (never installed by us)
python3 base/tools/build.py app --host         # host simulator: app/build/host/quartic_host
for t in app/tests/*.txt; do app/build/host/quartic_host $t app/build/host; done   # host tests; any "FAIL" line is a failure
python3 base/tools/build.py app --web          # browser emulator: app/build/emu/
./scripts/publish_emulator.sh                  # builds the emulator and pushes it to the gh-pages branch
```

The emulator is at https://ashveenp.github.io/quartic/emu/ once the repository is public and GitHub Pages is on.
Publish it at the end of every milestone.

## Rules

- Licence is GPL-3.0-only. Code ported from Pirogue or Felucca (github.com/hugelton/Felucca) keeps its original headers and is listed in `LICENSING.md`.
- Never edit files in `base/`. Update the submodule only when Ashveen asks.
- Never install anything on hardware. Development and checks happen in the host simulator and the browser emulator only.
- One milestone per session (see `docs/SPEC.md`, Milestones).
- Start every milestone with a plan and wait for Ashveen's go-ahead before writing code.
- The render must work on one core and on two (`plat_cpu2_set` can fail; `cpu2_fallback = true`).
- Save only on SAVE, never on knob turns.
- `app/tests/basic.txt` was adapted for Quartic (name, no Bluetooth), the same way as Pirogue's.
- Do not edit the template's tests or code to make something pass without asking, unless the change follows directly from a Quartic decision.
- Commit on `main` or the session's branch as Ashveen directs; push; do not open a pull request unless asked.

## Working with Ashveen

Ashveen is a beginner at programming and git. Explain in plain language and define each technical word the first time. Ask before
anything that is hard to undo. Describe sound changes in musical terms (darker, wobblier, rounder), not only in numbers.
At the end of every milestone, publish the emulator and ask Ashveen to listen to it, saying what to try and what to listen for.

## Saving quota

Do not read all of `base/`. Read only the files the task needs (start from `base/template/README.md` and
`base/README.md`'s tables; use search). Keep sessions short and focused on one milestone.
