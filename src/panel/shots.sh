#!/bin/bash
# shots.sh: the README's pictures of the panel, drawn by the panel itself in its demo mode. Nothing is installed; no window opens.
# usage: panel/shots.sh [OUTDIR]      from src/; default ../docs/images. Builds the panel and a test driver with one emulated unit of each model. About 15 s.
# Unit order in the demo: 0 = Ultra 8R, 1 = Ultra, 2 = C400, 3 = C600, 4 = Pro. Views: 0 Mix, 1 Matrix, 2 Settings, 3 Scenes.
set -e
cd "$(dirname "$0")/.."; OUT=${1:-../docs/images}; mkdir -p "$OUT"; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
make -j2 panel driver UNITS="ftu8r:cable ultra:cable c400:cable c600:cable pro:cable" BUNDLE=build/demo.driver > "$T/make.log" 2>&1 || { cat "$T/make.log"; exit 1; }
cp -R build/demo.driver "$T/demo.driver"
shot() { local f=$1; shift; "build/OA FT MAUSB.app/Contents/MacOS/OA FT MAUSB" --demo "$T/demo.driver" --snapshot "$PWD/$OUT/$f.png" "$@" 2>/dev/null; [ -s "$OUT/$f.png" ] && echo "$OUT/$f.png"; }
shot panel-8r-mix --unit 0 --view 0 --recall "Tracking with reverb" &
shot panel-8r-matrix --unit 0 --view 1 --recall "Tracking with reverb" &
shot panel-8r-scenes --unit 0 --view 3 --scene "Vocals" --scene "Drums" --scene "Mixdown" &
shot panel-ultra-mix --unit 1 --view 0 --recall "Tracking" &
shot panel-c400-mix --unit 2 --view 0 &
shot panel-8r-desk --unit 0 --view 0 --look desk --signal --recall "Tracking with reverb" &
shot panel-c600-settings --unit 3 --view 2 &
shot panel-pro-settings --unit 4 --view 2 &
wait; [ "$(ls "$OUT"/panel-*.png | wc -l)" -ge 8 ]
