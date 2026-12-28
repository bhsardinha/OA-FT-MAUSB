#!/bin/bash
# build-pkg.sh: wraps the release builds in build/ into one package and one disk image. Run by `make installer`; installs nothing.
# Output: build/installer/OA-FT-MAUSB-VERSION.dmg = Install OA FT MAUSB.pkg + Uninstall OA FT MAUSB.app
# Three component packages: main (driver, panel, our scripts), midi (MIDI driver), maudio (no files: a script that deletes M-Audio's drivers, offered
# only on a Mac that has them). Unsigned (plan D8).
set -euo pipefail
cd "$(dirname "$0")/.."; HERE=installer; OUT=build/installer; NAME="OA FT MAUSB"; SUPPORT="/Library/Application Support/OpenAudio/FT MAUSB"; PB=/usr/libexec/PlistBuddy
DRV="build/$NAME.driver"; APP="build/$NAME.app"; MIDI="build/$NAME MIDI.plugin"; UN="build/Uninstall $NAME.app"
VERSION=$(cat ../VERSION)
for b in "$DRV" "$APP" "$MIDI" "$UN"; do
  [ "$($PB -c 'Print :CFBundleShortVersionString' "$b/Contents/Info.plist")" = "$VERSION" ] || { echo "versions differ: $b"; exit 1; }
  codesign --verify "$b" || { echo "bad signature: $b"; exit 1; }
  X="$b/Contents/MacOS/$($PB -c 'Print :CFBundleExecutable' "$b/Contents/Info.plist")"
  [ "$(lipo -archs "$X" | tr ' ' '\n' | sort | xargs)" = "arm64 x86_64" ] || { echo "not universal: $b"; exit 1; }
  if $PB -c 'Print :FTEmulatedUnits' "$b/Contents/Info.plist" >/dev/null 2>&1 || nm -arch x86_64 "$X" | c++filt | grep -qE 'ft::emu::|LiveEmu|EmuPort'; then echo "a test build with emulated units: $b"; exit 1; fi
done
# the models of the build: the same list in both drivers, and in the script that deletes M-Audio's
ids() { plutil -extract FTModels json -o - "$1/Contents/Info.plist" | tr -d '[]"' | tr ',' ' '; }
MODELS=$(ids "$DRV"); [ -n "$MODELS" ] && [ "$MODELS" = "$(ids "$MIDI")" ] || { echo "the two drivers list other models: '$MODELS', '$(ids "$MIDI")'"; exit 1; }
rm -rf "$OUT"; R=$OUT/root; mkdir -p "$R/main/Library/Audio/Plug-Ins/HAL" "$R/main/Applications" "$R/main$SUPPORT" "$R/midi/Library/Audio/MIDI Drivers" $OUT/{s-main,s-midi,s-maudio,pages,dmg}
cp -R "$DRV" "$R/main/Library/Audio/Plug-Ins/HAL/"; cp -R "$APP" "$R/main/Applications/"; cp -R "$MIDI" "$R/midi/Library/Audio/MIDI Drivers/"
sed "s/^RELEASED=\"[^\"]*\"/RELEASED=\"$MODELS\"/" $HERE/maudio.sh > $OUT/maudio.sh; grep -q "^RELEASED=\"$MODELS\"" $OUT/maudio.sh; chmod 755 $OUT/maudio.sh
install -m 755 $HERE/uninstall.sh $OUT/maudio.sh build/giveback build/modeservice "$R/main$SUPPORT/"; install -m 644 $HERE/mode.plist "$R/main$SUPPORT/"
install -m 755 $HERE/preinstall $HERE/postinstall $HERE/uninstall.sh $OUT/maudio.sh $OUT/s-main/
install -m 755 $HERE/midi-postinstall $OUT/s-midi/postinstall
install -m 755 $HERE/maudio-postinstall $OUT/s-maudio/postinstall; install -m 755 $OUT/maudio.sh $OUT/s-maudio/
find $R -name .DS_Store -delete; chmod -R go-w $R; xattr -cr $R
for c in main midi; do      # pinned to their paths: by default the Installer would update another copy of the same bundle instead, or skip an equal version
  pkgbuild --analyze --root $R/$c $OUT/$c.plist >/dev/null
  for ((i = 0; i < $(grep -c RootRelativeBundlePath $OUT/$c.plist); i++)); do
    for kv in "BundleIsRelocatable bool false" "BundleIsVersionChecked bool false" "BundleOverwriteAction string overwrite"; do
      set -- $kv; $PB -c "Delete :$i:$1" $OUT/$c.plist 2>/dev/null || true; $PB -c "Add :$i:$1 $2 $3" $OUT/$c.plist; done; done
done
pkgbuild --root $R/main --component-plist $OUT/main.plist --identifier com.openaudio.ftmausb.pkg --version "$VERSION" --install-location / --ownership recommended --scripts $OUT/s-main $OUT/main.pkg >/dev/null
pkgbuild --root $R/midi --component-plist $OUT/midi.plist --identifier com.openaudio.ftmausb.midi.pkg --version "$VERSION" --install-location / --ownership recommended --scripts $OUT/s-midi $OUT/midi.pkg >/dev/null
pkgbuild --nopayload --identifier com.openaudio.ftmausb.maudio.pkg --version "$VERSION" --scripts $OUT/s-maudio $OUT/maudio.pkg >/dev/null
$OUT/maudio.sh --paths | sed 's/["\\]/\\&/g; s/.*/"&",/' | sed '$ s/,$//' > $OUT/paths.js
sed -e "/@PATHS@/{r $OUT/paths.js" -e 'd;}' -e "s/@VERSION@/$VERSION/g" $HERE/distribution.xml.in > $OUT/distribution.xml; xmllint --noout $OUT/distribution.xml
for f in $HERE/pages/*.html; do sed "s/@VERSION@/$VERSION/g" "$f" > "$OUT/pages/$(basename "$f")"; done
productbuild --distribution $OUT/distribution.xml --resources $OUT/pages --package-path $OUT "$OUT/dmg/Install $NAME.pkg" >/dev/null
cp -R "$UN" $OUT/dmg/
DMG="$OUT/OA-FT-MAUSB-$VERSION.dmg"; $HERE/oakit/python $HERE/oakit/dmg.py ../dmg.json --version "$VERSION" --icon panel/AppIcon.png --pkg "$OUT/dmg/Install $NAME.pkg" --uninstaller "$OUT/dmg/Uninstall $NAME.app" --out "$DMG" >/dev/null      # the OpenAudio window
echo "$DMG  $(stat -f %z "$DMG") bytes  sha256 $(shasum -a 256 "$DMG" | cut -d' ' -f1)"
