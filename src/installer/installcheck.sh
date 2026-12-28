#!/bin/bash
# installcheck.sh: the installer's scripts on a pretend Mac (a folder), and the finished package; installs nothing, needs no password.
#   make installer && installer/installcheck.sh [WORKDIR]       The pretend Mac holds the real files of M-Audio's packages (_extracted/).
set -u
cd "$(dirname "$0")/.."; W=${1:-build/installcheck}; X=../_extracted; OK=0; BAD=0
check() { if [ "$1" = 0 ]; then echo "  ok   $2"; OK=$((OK + 1)); else echo "  FAIL $2"; BAD=$((BAD + 1)); fi; }
is() { "$@" >/dev/null 2>&1; echo $?; }; not() { if "$@" >/dev/null 2>&1; then echo 1; else echo 0; fi; }
fresh() { rm -rf "$W"; mkdir -p "$W/Applications" "$W/Library/Extensions" "$W/Library/Audio/Plug-Ins/HAL" "$W/Library/Audio/MIDI Drivers" "$W/Library/Preferences" "$W/etc/mach_init_per_user.d" "$W/Library/StartupItems"; }
AVID="Library/Application Support/Avid"; M=installer/maudio.sh; U=installer/uninstall.sh

echo "A clean Mac"; fresh
check "$(not $M --list "$W")" "nothing found"; check "$(is $M --delete "$W")" "delete with nothing there: no error"
echo "M-Audio's packages, all of them"
for p in mac-2.3.3 mac-ftu-2.3.3/com* mac-c400-1.2.12/com* mac-c600-1.2.12/com* mac-ftpro-1.9.5/com* mac-ft-1.9.4/com*; do ditto "$X"/$p/Payload "$W"; done
G='{1F94A248-D939-4f99-8412-B9F75367A2FD}'; echo mix > "$W/$AVID/$G/saved.plist"; echo mix > "$W/Library/Preferences/com.avid.device.$G.plist"
mkdir -p "$W/Library/StartupItems/M-Audio Fast Track Ultra" "$W/Library/Extensions/M-AudioFireWire.kext/Contents" "$W/Library/Extensions/OpenAudioBeBoBMAFW.kext" "$W/$AVID/other product"
cp -R "$W/Library/Extensions/M-AudioFastTrackC600.kext" "$W/Library/Extensions/Renamed.kext"; ln -s /nowhere "$W/etc/mach_init_per_user.d/com.m-audio.fasttrackultra.helper.plist"
before=$(cd "$W" && find . \( -type f -o -type l \) | sort); L=$($M --list "$W"); echo "$L" | sed 's/^/       /'
check "$(is grep -qxF /Library/Extensions/Renamed.kext <<< "$L")" "a kext under another name is found by its id"
check "$(not grep -qiE 'FastTrack\.kext|FireWire|OpenAudio|saved' <<< "$L")" "the USB, FireWire, OpenAudio and saved settings are not in the list"
for n in "Ultra 8R" Ultra C400 C600; do check "$(is grep -qF "/Applications/M-Audio Fast Track $n Control Panel.app" <<< "$L")" "$n: found"; done
for f in Library/Extensions/M-AudioFastTrackPro.kext System/Library/Extensions/M-AudioFastTrackPro.kext Library/PreferencePanes/M-AudioFastTrackPro.prefPane Library/LaunchAgents/com.m-audio.fasttrackpro.helper.plist; do check "$(is grep -qxF "/$f" <<< "$L")" "Pro: found /$f"; done
$M --delete "$W" > "$W.log"; check $? "deleted without errors"
check "$(not $M --list "$W")" "nothing of the five models is left"
gone=$(comm -23 <(echo "$before") <(cd "$W" && find . \( -type f -o -type l \) | sort)); stray=$(sed 's/^\.//' <<< "$gone" | while IFS= read -r g; do while IFS= read -r l; do if [ "$g" = "$l" ] || [ "${g#"$l"/}" != "$g" ]; then continue 2; fi; done <<< "$L"; echo "$g"; done)
check "$(is [ -z "$stray" ])" "every deleted file was in the list shown ($(wc -l <<< "$gone" | xargs) files)"
check "$(is [ -f "$W/$AVID/$G/saved.plist" -a -f "$W/Library/Preferences/com.avid.device.$G.plist" ])" "M-Audio's saved settings are kept"
check "$(is [ ! -e "$W/Library/Extensions/M-AudioFastTrackPro.kext" -a -d "$W/System/Library/Extensions/M-AudioFastTrack.kext" -a -d "$W/Library/Extensions/M-AudioFireWire.kext" -a -d "$W/$AVID/other product" ])" "the Pro's driver is gone, other M-Audio products are kept"
check "$(not [ -e "$W/$AVID/{1813D6CE-7A49-496e-9D8E-D3DF9AF5D58C}" ])" "an emptied M-Audio folder goes"
echo "The build's own list: $(sed -n 's/^RELEASED="\([^"]*\)".*/\1/p' build/installer/maudio.sh)"; fresh; for p in mac-2.3.3 mac-ftu-2.3.3/com* mac-c400-1.2.12/com* mac-c600-1.2.12/com* mac-ftpro-1.9.5/com*; do ditto "$X"/$p/Payload "$W"; done
build/installer/maudio.sh --delete "$W" > "$W.log"; check $? "deleted without errors"
for m in ftu8r:Ultra8R ultra:Ultra c400:C400 c600:C600 pro:Pro; do k="$W/Library/Extensions/M-AudioFastTrack${m#*:}.kext"; case " $(sed -n 's/^RELEASED="\([^"]*\)".*/\1/p' build/installer/maudio.sh) " in *" ${m%%:*} "*) check "$(is [ ! -e "$k" ])" "${m#*:}: M-Audio's driver deleted";; *) check "$(is [ -d "$k" ])" "${m#*:}: not in this release, M-Audio's driver stays";; esac; done
echo "The 8R's older package, 2.3.2"; fresh; ditto $X/mac-2.3.2/Payload "$W"; left=$( $M --delete "$W" >/dev/null; find "$W" -type f | wc -l | xargs); check "$(is [ "$left" = 0 ])" "all of it deleted ($left files left)"
echo "A file that cannot be deleted"; fresh; ditto $X/mac-2.3.3/Payload "$W"; chmod a-w "$W/Library/Extensions"; $M --delete "$W" > "$W.log"; r=$?; chmod u+w "$W/Library/Extensions"
check "$(is [ $r = 1 -a -d "$W/Library/Extensions/M-AudioFastTrackUltra8R.kext" ])" "reported: $(grep 'could not' "$W.log")"; check "$(not [ -e "$W/Applications/M-Audio Fast Track Ultra 8R Control Panel.app" ])" "the rest is still deleted"

echo "Our own earlier version"; fresh; P=build/installer
ditto $P/root/main "$W"; ditto $P/root/midi "$W"; cp -R "$W/Applications/OA FT MAUSB.app" "$W/Applications/Old panel copy.app"; mkdir -p "$W/Library/LaunchDaemons"; touch "$W/Library/LaunchDaemons/com.openaudio.ftmausb.mode.plist"; mkdir -p "$W/Library/Audio/Plug-Ins/HAL/OpenAudio FTDream MAUSB.driver" "$W/Library/Audio/MIDI Drivers/OpenAudio FTDream MAUSB MIDI.plugin" "$W/Applications/OpenAudio FTDream MAUSB.app" "$W/Library/Application Support/OpenAudio FTDream MAUSB"; mkdir -p "$W/Library/Application Support/OpenAudio/DICE MAFW" "$W/Library/Audio/Plug-Ins/HAL/Other.driver"
check "$(not $U --check "$W")" "found, with a renamed copy of the panel"; $U --update "$W" > "$W.log"; check $? "removed before an update"; check "$(is $U --check "$W")" "nothing of it is left"; check "$(not ls -d "$W"/*/*FTDream* "$W"/Library/*/*FTDream* "$W"/Library/Audio/*/*FTDream* "$W"/Library/Audio/Plug-Ins/HAL/*FTDream*)" "nor of the version under the old name, FTDream"
check "$(is [ -d "$W/Library/Application Support/OpenAudio/DICE MAFW" -a ! -e "$W/Library/Application Support/OpenAudio/FT MAUSB" -a -d "$W/Library/Audio/Plug-Ins/HAL/Other.driver" ])" "the other OpenAudio products' folders and other drivers are kept"

for b in "build/OA FT MAUSB.driver" "build/OA FT MAUSB MIDI.plugin"; do check "$(is [ "$(build/releasedcheck "$b")" = "$(sed -n 's/^RELEASED="\([^"]*\)".*/\1/p' build/installer/maudio.sh)" ])" "$(basename "$b") runs: $(build/releasedcheck "$b")"; done
echo "The package"; K="$P/dmg/Install OA FT MAUSB.pkg"; choices() { installer -pkg "$1" -showChoicesXML -target / 2>/dev/null; }
state() { choices "$1" > "$W.xml"; python3 -I - "$W.xml" "$2" <<'E2'
import plistlib, sys
raw = open(sys.argv[1], 'rb').read(); raw = raw[raw.index(b'<?xml'):]
def walk(items):
    for i in items: yield i; yield from walk(i.get('childItems', []))
for i in walk(plistlib.loads(raw)):
    if i.get('choiceIdentifier') == sys.argv[2]: print(*(int(bool(i.get(k))) for k in ('choiceIsVisible', 'choiceIsSelected', 'choiceIsEnabled')))
E2
}
check "$(is [ "$(state "$K" main)" = "1 1 0" ])" "driver and panel: shown, always installed"; check "$(is [ "$(state "$K" midi)" = "1 1 1" ])" "MIDI driver: shown, ticked, can be unticked"
real=0; $M --list >/dev/null && real=1; s=$(state "$K" maudio); [ $real = 1 ] && want="1 1 1" || want="0 0 0"
check "$(is [ "$s" = "$want" ])" "deleting M-Audio's drivers: $([ $real = 1 ] && echo offered || echo 'not shown'), as this Mac has $([ $real = 1 ] && echo some || echo none)"
# the same package with one path that does exist here: the offer must appear
sed 's#^"/Library/Extensions/M-AudioFastTrackPro.kext",#"/bin/ls",#' $P/distribution.xml > $P/test.xml; productbuild --distribution $P/test.xml --resources $P/pages --package-path $P "$W-test.pkg" >/dev/null
check "$(is [ "$(state "$W-test.pkg" maudio)" = "1 1 1" ])" "on a Mac that has one of the files: offered, ticked, can be unticked"; rm -f "$W-test.pkg" $P/test.xml
rm -rf "$W-x"; pkgutil --expand-full "$K" "$W-x"
check "$(is diff -r -x '*.bom' $P/root/main "$W-x/main.pkg/Payload")" "the packed driver, panel and scripts equal the built ones"; check "$(is diff -r $P/root/midi "$W-x/midi.pkg/Payload")" "the packed MIDI driver too"
check "$(is grep -q 'com.openaudio.ftmausb.maudio.pkg.*RequireRestart' "$W-x/Distribution")" "a restart is asked for only after deleting M-Audio's drivers"
for b in "$W-x/main.pkg/Payload/Library/Audio/Plug-Ins/HAL/OA FT MAUSB.driver" "$W-x/main.pkg/Payload/Applications/OA FT MAUSB.app" "$W-x/midi.pkg/Payload/Library/Audio/MIDI Drivers/OA FT MAUSB MIDI.plugin"; do check "$(is codesign --verify --strict "$b")" "signature intact: $(basename "$b")"; done
check "$(is "$P/dmg/Uninstall OA FT MAUSB.app/Contents/MacOS/Uninstall OA FT MAUSB" --check)" "the uninstaller starts and has its script"
D="$W-x/main.pkg/Payload/Library/Application Support/OpenAudio/FT MAUSB"; check "$(is "$D/modeservice" --check)" "the mode service starts; its launchd file names it: $(is [ "$(/usr/libexec/PlistBuddy -c "Print :ProgramArguments:0" "$D/mode.plist")" = "/Library/Application Support/OpenAudio/FT MAUSB/modeservice" ])"
check "$(is "$P/dmg/Uninstall OA FT MAUSB.app/Contents/Resources/giveback" --check)" "and the tool that gives a Pro back to macOS, also in the installed folder: $(is "$W-x/main.pkg/Payload/Library/Application Support/OpenAudio/FT MAUSB/giveback" --check)"
rm -rf "$W" "$W-x" "$W.log" "$W.xml"; echo; echo "$OK passed, $BAD failed"; [ $BAD = 0 ]
