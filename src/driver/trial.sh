#!/bin/bash
# trial.sh MINUTES | trial.sh 0 COMMAND...: install the test build of the plug-in on THIS Mac, let CoreAudio run it for a while (or while COMMAND runs), then remove it.
# Restarts coreaudiod twice (sound drops for a few seconds each time). Needs sudo. Ask the owner before every run.
# Build first: make driver UNITS="ftu8r:cable c400"
set -uo pipefail
# 10.13: kickstart, not killall: told to quit, coreaudiod on 10.13.6 can crash in its own device settings code (seen before this project too).
# 14: killall (launchd starts it again), as OpenAudio's installer does on the dev Mac; if one way is refused, the other is tried.
cd "$(dirname "$0")/.."; SRC="build/OA FT MAUSB.driver"; DST="/Library/Audio/Plug-Ins/HAL/OA FT MAUSB.driver"; MIN=${1:?minutes}
[ -d "$SRC" ] || { echo "build first"; exit 1; }; [ -e "$DST" ] && { echo "already installed: $DST"; exit 1; }
kick() { sudo launchctl kickstart -k system/com.apple.audio.coreaudiod; }
restart() { local old; old=$(pgrep -x coreaudiod); if [ "$(sw_vers -productVersion | cut -d. -f1)" -ge 14 ]; then sudo killall coreaudiod || kick; else kick || sudo killall coreaudiod; fi
    for _ in 1 2 3 4 5 6 7 8 9 10; do sleep 1; local new; new=$(pgrep -x coreaudiod); [ -n "$new" ] && [ "$new" != "$old" ] && { echo "coreaudiod restarted ($old -> $new)"; return 0; }; done; echo "coreaudiod NOT restarted (was $old, now ${new:-none})"; return 1; }
cleanup() { trap - EXIT INT TERM; if [ -e "$DST" ]; then sudo rm -rf "$DST"; restart; fi; sleep 3; [ -e "$DST" ] && echo "STILL INSTALLED: $DST" || echo "removed"; pgrep -x coreaudiod >/dev/null && echo "sound system running"; }
trap cleanup EXIT INT TERM
sudo cp -R "$SRC" "$DST" && sudo chown -R root:wheel "$DST" && restart || exit 1; sleep 5
system_profiler SPAudioDataType | grep -B1 -A9 -i 'emulated' || echo "no emulated unit listed"
shift; [ $# -gt 0 ] && { "$@"; exit; }
echo "running for $MIN minutes; Ctrl-C ends it earlier"; sleep $((MIN * 60))
