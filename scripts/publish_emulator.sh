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
# a version token on every file the page loads, and on the page's title, so a browser never shows an older copy
VER="$SHA-$(date +%H%M%S)"
sed -i -e "s#fetch(\"app.wasm\")#fetch(\"app.wasm?v=$VER\")#" \
       -e "s#addModule(\"app_worklet.js\")#addModule(\"app_worklet.js?v=$VER\")#" \
       -e "s#addModule(\"worklet.js\")#addModule(\"worklet.js?v=$VER\")#" \
       -e "s#import(\"./app.js\")#import(\"./app.js?v=$VER\")#" \
       -e "s#<title>\([^<]*\)</title>#<title>\1 ($SHA)</title>#" "$OUT/emu/index.html"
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
echo "Published. After Pages is switched on, open exactly this (the ?v= part makes the browser fetch the new version):"
echo "https://${REPO%%/*}.github.io/${REPO##*/}/emu/?v=$VER"
