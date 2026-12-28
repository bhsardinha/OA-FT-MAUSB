#!/bin/bash
# sleepcheck.sh [SECONDS]: with the emulated 8R installed (trial.sh), put THIS Mac to sleep while it streams, wake it after SECONDS (45), and check
# that the units, the stream and the mix survive. The 8R's mix is set aside and put back. Needs sudo. Ask the owner before every run.
cd "$(dirname "$0")/.."; S=${1:-45}; U="Ultra 8R"; T=$(mktemp -d); M=./build/mixclient; I=./build/ioclient
pids() { echo "coreaudiod $(pgrep -x coreaudiod), driver $(pgrep -f 'Core Audio Driver.*OA FT MAUSB' | head -1), panel $(pgrep -f 'MacOS/OA FT MAUSB' | head -1)"; }
$M "$U" save "$T/owner.plist" || { echo "cannot read the mix"; exit 1; }
trap '$M "$U" load "$T/owner.plist" && echo "first mix put back"; echo FINISHED' EXIT
$M "$U" recall Factory; sleep 1; $M "$U" save "$T/before.plist"; echo "before: $(pids)"; $I "$U" 48000 64 3
$I "$U" 48000 64 45 > "$T/through.txt" & sleep 4;   # long enough to be still playing after the wake: macOS may take 20 s to fall asleep
sudo pmset relative wake "$S"; t0=$(date +%s); echo "asleep at $(date +%T)"; pmset sleepnow >/dev/null
last=$(date +%s); woke=0; for _ in $(seq 1 120); do sleep 1; n=$(date +%s); [ $((n - last)) -gt 8 ] && { woke=1; echo "awake at $(date +%T), after $((n - t0)) s"; break; }; last=$n; done; [ $woke = 1 ] || echo "FAIL the Mac did not sleep"
sleep 3; wait; echo "stream running through the sleep (one jump and a gap are expected, sound must come back): $(cat "$T/through.txt")"; echo "after: $(pids)"; $I list
for f in 64 64; do $I "$U" 48000 $f 4; done; $M "$U" save "$T/after.plist"; cmp -s "$T/before.plist" "$T/after.plist" && echo "ok   the mix is the same after the sleep" || echo "FAIL the mix changed"
