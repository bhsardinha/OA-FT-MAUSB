#!/bin/bash
# maudio.sh: finds M-Audio's own drivers for the units this release runs, and deletes them on request. A model this release does not run keeps M-Audio's driver.
# They cannot stay beside ours: both would try to own the unit, and M-Audio's background helper would write its own mix into it.
#   maudio.sh --list  [ROOT]    print what is there, one path per line; exit 0 = something found, 1 = nothing
#   maudio.sh --delete [ROOT]   delete it (needs root); prints each path; exit 1 = something could not be deleted
#   maudio.sh --paths           every path looked for (build-pkg.sh makes the installer's detection from this)
# ROOT: another folder instead of / (for installcheck.sh; no process and no cache is touched then).
# The paths are those of M-Audio's packages 2.3.2, 2.3.3 (8R, Ultra) and 1.2.12 (C400, C600), and the older ones their own scripts remove
# (docs/re/notes/R27-installer.md); the Pro's are those of package 1.9.5, its scripts and its uninstaller. NOT touched: the Fast Track USB and every other M-Audio product (other units, no conflict), and
# the settings M-Audio's software saved (preference files, and the files in its Avid folder that are not listed here).
set -u
MODE=${1:-}; ROOT=${2:-}; ROOT=${ROOT%/}
# our id | name | kext, new name | folder of its helper (none: the helper is inside the preference pane) | launch agent | kext's bundle id | uninstaller's helper | receipt
MODELS=(
"ftu8r|Ultra 8R|M-AudioFastTrackUltra8R|{1F94A248-D939-4f99-8412-B9F75367A2FD}|com.m-audio.fasttrackultra8r.helper|com.maudio.usb.fasttrackultra8r.driver||com.avid.fasttrackultra8r.macos.installer_0"
"ultra|Ultra|M-AudioFastTrackUltra|{1813D6CE-7A49-496e-9D8E-D3DF9AF5D58C}|com.m-audio.fasttrackultra.helper|com.maudio.usb.fasttrackultra.driver||com.avid.fasttrackultra.macos.installer_0"
"c400|C400|M-AudioFastTrackC400|{23BEC70F-73BD-468a-B845-ABEDCC6CF712}|com.avid.fasttrackc400.helper|com.avid.usb.fasttrackc400.driver|com.avid.fasttrackc400.uninstaller.helpertool|com.avid.fasttrackc400.macos.installer_0"
"c600|C600|M-AudioFastTrackC600|{D4625471-DE74-400f-93D2-5E71BB706A64}|com.avid.fasttrackc600.helper|com.avid.usb.fasttrackC600.driver|com.avid.fasttrackc600.uninstaller.helpertool|com.avid.fasttrackc600.macos.installer_0"
"pro|Pro|M-AudioFastTrackPro||com.m-audio.fasttrackpro.helper|com.maudio.usb.fasttrackpro.driver||com.m-audio.fasttrackpro.macos.installer_0"
)
RELEASED="ftu8r ultra c400 c600 pro"      # build-pkg.sh writes the models of the build here (FTModels, plan D38)
for i in "${!MODELS[@]}"; do case " $RELEASED " in *" ${MODELS[$i]%%|*} "*) MODELS[$i]=${MODELS[$i]#*|};; *) unset "MODELS[$i]";; esac; done; MODELS=("${MODELS[@]}")
paths() {
  local m name kext guid agent id tool receipt f
  for m in "${MODELS[@]}"; do
    IFS='|' read -r name kext guid agent id tool receipt <<< "$m"
    printf '%s\n' "/Library/Extensions/$kext.kext" "/System/Library/Extensions/$kext.kext" "/System/Library/Extensions/M-Audio Fast Track $name.kext" \
      "/Applications/M-Audio Fast Track $name Control Panel.app" "/Library/PreferencePanes/M-Audio Fast Track $name.prefPane" \
      "/Library/LaunchAgents/$agent.plist" "/etc/mach_init_per_user.d/$agent.plist" "/Library/StartupItems/M-Audio Fast Track $name"
    [ -z "$guid" ] && printf '%s\n' "/Library/PreferencePanes/$kext.prefPane" "/Library/StartupItems/$kext"
    [ -n "$guid" ] && for f in LaunchdDaemon DeviceInterface.dylib firmware.dfu; do printf '%s\n' "/Library/Application Support/Avid/$guid/$f"; done
    [ -n "$tool" ] && printf '%s\n' "/Library/LaunchDaemons/$tool.plist" "/Library/PrivilegedHelperTools/$tool"
  done
  return 0
}
ids() { local m; for m in "${MODELS[@]}"; do m=${m%|*}; m=${m%|*}; printf '%s\n' "${m##*|}"; done; }
found() {      # the listed paths, and any kext with one of these ids under another name
  { paths | while IFS= read -r p; do if [ -e "$ROOT$p" ] || [ -L "$ROOT$p" ]; then printf '%s\n' "$p"; fi; done
    local k id
    for k in "$ROOT/Library/Extensions"/*.kext "$ROOT/System/Library/Extensions"/M-Audio*.kext; do
      [ -f "$k/Contents/Info.plist" ] || continue
      id=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$k/Contents/Info.plist" 2>/dev/null) || continue
      ids | grep -qxF "$id" && printf '%s\n' "${k#"$ROOT"}"
    done; } | awk '!seen[$0]++'
}
case $MODE in
  --paths) paths;;
  --list) L=$(found); [ -n "$L" ] || exit 1; printf '%s\n' "$L";;
  --delete)
    L=$(found); [ -n "$L" ] || { echo "nothing of M-Audio's Fast Track drivers found"; exit 0; }
    LOADED=
    if [ -z "$ROOT" ]; then
      [ "$(id -u)" = 0 ] || { echo "needs root: sudo $0 --delete" >&2; exit 1; }
      # the helper first: launchd starts it again for as long as its agent is loaded
      CU=$(stat -f %Su /dev/console 2>/dev/null)
      if [ -n "$CU" ] && [ "$CU" != root ] && [ "$CU" != loginwindow ]; then
        while IFS= read -r p; do case $p in /Library/LaunchAgents/*) launchctl asuser "$(id -u "$CU")" sudo -u "$CU" launchctl unload "$p" 2>/dev/null;; esac; done <<< "$L"
      fi
      while IFS= read -r p; do case $p in /Library/LaunchDaemons/*) launchctl unload "$p" 2>/dev/null;; esac; done <<< "$L"
      while IFS= read -r p; do case $p in *.app|*.prefPane|*/LaunchdDaemon) pkill -f "$(printf '%s' "$p" | sed 's/[][{}.*^$()+?|\\]/\\&/g')" 2>/dev/null;; esac; done <<< "$L"
      LOADED=$( { if [ -x /usr/bin/kmutil ]; then kmutil showloaded; else kextstat; fi; } 2>/dev/null | grep -F "$(ids)")
    fi
    BAD=0
    while IFS= read -r p; do
      rm -rf "$ROOT$p" 2>/dev/null
      if [ -e "$ROOT$p" ] || [ -L "$ROOT$p" ]; then echo "could not delete: $p"; BAD=1; else echo "deleted: $p"; fi
    done <<< "$L"
    for m in "${MODELS[@]}"; do IFS='|' read -r _ _ guid _ _ _ receipt <<< "$m"
      [ -n "$guid" ] && rmdir "$ROOT/Library/Application Support/Avid/$guid" 2>/dev/null      # stays when saved settings are inside
      [ -z "$ROOT" ] && pkgutil --forget "$receipt" >/dev/null 2>&1
    done
    rmdir "$ROOT/Library/Application Support/Avid" 2>/dev/null
    if [ -z "$ROOT" ] && printf '%s\n' "$L" | grep -q '\.kext$'; then
      # never unload a running kext: it leaves memory at the restart the installer asks for
      # macOS sees the change and renews its driver cache by itself. Not kextcache -i /: it checks every driver on the Mac and took over 6 minutes (10.13.6)
      touch /Library/Extensions
      [ -x /usr/bin/kmutil ] && [ -n "$LOADED" ] && echo "M-Audio's kext is in macOS's kernel collection: macOS may ask to allow the change before the restart"
    fi
    exit $BAD;;
  *) sed -n '2,6p' "$0" >&2; exit 2;;
esac
