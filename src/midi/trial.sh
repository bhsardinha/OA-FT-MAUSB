#!/bin/bash
# trial.sh: put the test build of the MIDI driver on THIS Mac for a few seconds, talk to it through macOS's MIDI server, then remove it. Restarts the MIDI
# server twice (open MIDI apps lose their connection). Needs sudo. Ask the owner before every run. Build first: make midi UNITS="ftu8r ultra" && make build/midiclient
set -uo pipefail
cd "$(dirname "$0")/.."; SRC="build/OA FT MAUSB MIDI.plugin"; DST="/Library/Audio/MIDI Drivers/OA FT MAUSB MIDI.plugin"
[ -d "$SRC" ] && [ -x build/midiclient ] || { echo "build first"; exit 1; }; [ -e "$DST" ] && { echo "already installed: $DST"; exit 1; }
grep -q FTEmulatedUnits "$SRC/Contents/Info.plist" || { echo "not a test build"; exit 1; }
cleanup() { trap - EXIT INT TERM; ./build/midiclient forget; sudo rm -rf "$DST"; killall MIDIServer 2>/dev/null; [ -e "$DST" ] && echo "STILL INSTALLED: $DST" || echo "removed"; }
trap cleanup EXIT INT TERM
sudo cp -R "$SRC" "$DST" && sudo chown -R root:wheel "$DST" || exit 1; killall MIDIServer 2>/dev/null; sleep 1; ./build/midiclient emulated
/usr/bin/log show --last 1m --style compact --predicate 'subsystem == "com.openaudio.ftmausb" AND category == "midi"' | tail -12 | cut -c1-160
