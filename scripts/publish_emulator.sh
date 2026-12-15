#!/bin/bash
# Build the browser emulator and publish it to the gh-pages branch (GitHub Pages).
# The branch holds only the emulator, replaced each time. Run from anywhere.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
for f in "$HOME/.quartic_env" "$HOME/.pirogue_env"; do [ -f "$f" ] && { . "$f"; break; }; done

python3 "$ROOT/base/tools/build.py" "$ROOT/app" --web

REMOTE="$(git -C "$ROOT" remote get-url origin)"
SHA="$(git -C "$ROOT" rev-parse --short HEAD)"
OUT="$(mktemp -d)"
mkdir "$OUT/emu"
cp -r "$ROOT/app/build/emu/." "$OUT/emu/"
cp -r "$ROOT/base/web/fonts" "$OUT/fonts"      # the page loads ../fonts/fonts.css (Barlow, SIL OFL)
printf '<!doctype html><meta charset="utf-8"><meta http-equiv="refresh" content="0; url=emu/"><a href="emu/">QUARTIC emulator</a>\n' > "$OUT/index.html"
touch "$OUT/.nojekyll"
cd "$OUT"
git init -q -b gh-pages
git add -A
git -c user.name="Quartic build" -c user.email="noreply@example.invalid" commit -q -m "Emulator from $SHA"
git push -q -f "$REMOTE" gh-pages
rm -rf "$OUT"

REPO="$(printf %s "$REMOTE" | sed -E 's#(git@github.com:|https://github.com/)##; s#\.git$##')"
echo "Published. After Pages is switched on: https://${REPO%%/*}.github.io/${REPO##*/}/emu/"
