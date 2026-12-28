#!/bin/bash
# uninstall.sh: removes everything any release of OA FT MAUSB has installed. Needs root.
#   uninstall.sh [ROOT]            full uninstall; the sound system and the MIDI server start again
#   uninstall.sh --update [ROOT]   the same files, before the installer puts the new ones: no restart of anything (postinstall does it)
#   uninstall.sh --check [ROOT]    print what is still installed; exit 1 = something is
# This is the one list of everything ever installed. When a release renames or drops a path, the old path STAYS here, so any later package cleans any
# earlier install. Saved mixes and scenes are kept: the driver's are in macOS's own sound settings, the panel's in the user's preferences.
set -u
MODE=; case ${1:-} in --update|--check) MODE=$1; shift;; esac
ROOT=${1:-}; ROOT=${ROOT%/}
HAL="/Library/Audio/Plug-Ins/HAL/OA FT MAUSB.driver"; MIDI="/Library/Audio/MIDI Drivers/OA FT MAUSB MIDI.plugin"
FILES=("$HAL" "$MIDI" "/Applications/OA FT MAUSB.app" "/Library/Application Support/OpenAudio/FT MAUSB")      # 0.1.0-
FILES+=("/Library/LaunchDaemons/com.openaudio.ftmausb.mode.plist")      # 0.1.1-, macOS before 14
FILES+=("/Library/Audio/Plug-Ins/HAL/OpenAudio FTDream MAUSB.driver" "/Library/Audio/MIDI Drivers/OpenAudio FTDream MAUSB MIDI.plugin" "/Applications/OpenAudio FTDream MAUSB.app" "/Library/Application Support/OpenAudio FTDream MAUSB")      # until 2026-12-27, never published
RECEIPTS=(com.openaudio.ftmausb.pkg com.openaudio.ftmausb.midi.pkg com.openaudio.ftdreammausb.pkg com.openaudio.ftdreammausb.midi.pkg)
strays() {      # copies of the panel under other names
  local a
  for a in "$ROOT/Applications"/*.app "$ROOT/Applications/Utilities"/*.app "$ROOT"/Users/*/Applications/*.app; do
    [ -f "$a/Contents/Info.plist" ] || continue
    case $(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$a/Contents/Info.plist" 2>/dev/null) in com.openaudio.ftmausb.panel|com.openaudio.ftdreammausb.panel) printf '%s\n' "${a#"$ROOT"}";; esac
  done
  return 0
}
all() { { printf '%s\n' "${FILES[@]}"; strays; } | awk '!seen[$0]++' | while IFS= read -r p; do if [ -e "$ROOT$p" ]; then printf '%s\n' "$p"; fi; done; }
L=$(all)
# a copy: this script may be running from the folder it removes
GIVE=; [ -z "$ROOT" ] && [ -z "$MODE" ] && [ -x "$(dirname "$0")/giveback" ] && { GIVE=$(mktemp -d) && cp "$(dirname "$0")/giveback" "$GIVE/"; }
if [ "$MODE" = --check ]; then [ -z "$L" ] && exit 0; printf '%s\n' "$L"; exit 1; fi
[ -n "$ROOT" ] || [ "$(id -u)" = 0 ] || { echo "needs root: sudo \"$0\"" >&2; exit 1; }
[ -z "$ROOT" ] && launchctl bootout system/com.openaudio.ftmausb.mode 2>/dev/null
[ -n "$L" ] && while IFS= read -r p; do
  [ -z "$ROOT" ] && case $p in *.app) pkill -f "^$p/Contents/MacOS/" 2>/dev/null;; esac
  rm -rf "$ROOT$p"; [ -e "$ROOT$p" ] && echo "could not remove: $p" || echo "removed: $p"
done <<< "$L"
rmdir "$ROOT/Library/Application Support/OpenAudio" 2>/dev/null       # shared with the other OpenAudio products: goes only when empty
if [ -z "$ROOT" ]; then
  for r in "${RECEIPTS[@]}"; do pkgutil --forget "$r" >/dev/null 2>&1; done
  if [ "$MODE" != --update ] && [ -n "$L" ]; then
    [ -n "$GIVE" ] && "$GIVE/giveback" --quiet       # what plays stops first: macOS 10.13 panics otherwise (R41)
    # 10.13: kickstart, because coreaudiod told to quit can crash there; 14: killall (src/driver/trial.sh)
    if [ "$(sw_vers -productVersion | cut -d. -f1)" -ge 14 ]; then killall coreaudiod || launchctl kickstart -k system/com.apple.audio.coreaudiod; else launchctl kickstart -k system/com.apple.audio.coreaudiod || killall coreaudiod; fi 2>/dev/null
    killall MIDIServer 2>/dev/null
    if [ -n "$GIVE" ]; then sleep 2; "$GIVE/giveback"; fi       # the sound system runs without our driver now: a Fast Track Pro goes back to macOS's
  fi
fi
[ -n "$GIVE" ] && rm -rf "$GIVE"
[ -z "$(all)" ]
