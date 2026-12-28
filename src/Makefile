# OA FT MAUSB: driver core and emulated units. Universal, macOS 10.13+.
# make check    run everything: emucheck (units against the captures) and scenarios (driver core against the units)
# make long     the drift scenario for an hour of unit time
CXXFLAGS = -std=c++17 -O2 -Wall -Wextra -Wshadow -arch x86_64 -arch arm64 -mmacosx-version-min=10.13
# The models a release build runs with real units (plan D38); all of them: MODELS="ftu8r ultra c400 c600 pro". Test builds (UNITS) take no real unit.
MODELS = pro
COMMA := ,
EMPTY :=
SPACE := $(EMPTY) $(EMPTY)
CORE = core/Usb.cpp core/ModelTable.cpp core/Engine.cpp core/Unit.cpp core/Mix.cpp core/MixApply.cpp
EMU = emulator/DeviceModel.cpp emulator/EmuTransport.cpp
HDR = $(wildcard core/*.h emulator/*.h midi/*.h) emulator/Descriptors.inc Makefile
# Every source is compiled once and shared: build/o for all targets, build/o-emu for the driver sources of a test build. `make -j2` helps.
OBJ = $(patsubst %,build/o/%.o,$(1))
all: build/emucheck build/scenarios
build/o/%.cpp.o: %.cpp $(HDR) $(wildcard driver/*.h)
	@mkdir -p $(@D)
	clang++ $(CXXFLAGS) -fvisibility=hidden -c -o $@ $<
build/o-emu/%.cpp.o: %.cpp $(HDR) $(wildcard driver/*.h)
	@mkdir -p $(@D)
	clang++ $(CXXFLAGS) -fvisibility=hidden -DFT_EMULATED -c -o $@ $<
build/o/%.mm.o: %.mm $(HDR) $(wildcard driver/*.h panel/*.h)
	@mkdir -p $(@D)
	clang++ -std=c++17 -O2 -Wall -Wextra -fobjc-arc -arch x86_64 -arch arm64 -mmacosx-version-min=10.13 -c -o $@ $<
.SECONDARY:
build/emucheck build/scenarios: build/%: build/o/emulator/%.cpp.o $(call OBJ,$(CORE) $(EMU))
	clang++ $(CXXFLAGS) -o $@ $^
check: all
	./build/emucheck --hw ../docs/re/hw
	./build/scenarios --hw ../docs/re/hw
long: all
	./build/scenarios --hw ../docs/re/hw --long
DRV = driver/PlugIn.cpp driver/Manager.cpp driver/Device.cpp driver/UsbTransport.cpp driver/State.cpp
BUNDLE = build/OA FT MAUSB.driver
# make driver [UNITS="ftu8r:cable c400"]   the CoreAudio plug-in; with UNITS a test build with emulated units,
#                                          without it a release build that contains no emulator
driver: $(if $(UNITS),$(patsubst %,build/o-emu/%.o,$(DRV)) $(call OBJ,$(EMU)),$(call OBJ,$(DRV))) $(call OBJ,$(CORE)) driver/Info.plist
	rm -rf "$(BUNDLE)" && mkdir -p "$(BUNDLE)/Contents/MacOS" && cp driver/Info.plist "$(BUNDLE)/Contents/"
	clang++ $(CXXFLAGS) -bundle -o "$(BUNDLE)/Contents/MacOS/OA FT MAUSB" $(filter %.o,$^) -framework CoreFoundation -framework IOKit -framework CoreAudio
	@[ -n "$(UNITS)" ] || plutil -insert FTModels -json '["$(subst $(SPACE),"$(COMMA)",$(strip $(MODELS)))"]' "$(BUNDLE)/Contents/Info.plist"
	@[ -z "$(UNITS)" ] || { plutil -insert FTEmulatedUnits -json '[]' "$(BUNDLE)/Contents/Info.plist"; i=0; for u in $(UNITS); do plutil -insert FTEmulatedUnits.$$i -string $$u "$(BUNDLE)/Contents/Info.plist"; i=$$((i+1)); done; }
	codesign --force --sign - "$(BUNDLE)"
build/plughost: driver/plughost.cpp Makefile
	clang++ $(CXXFLAGS) -o $@ $< -framework CoreAudio -framework CoreFoundation -framework IOKit
# clients of the installed plug-in, for a trial (trial.sh): streaming, and the mixer, controls and replug
clients: build/ioclient build/mixclient build/aggcheck
build/ioclient build/mixclient build/aggcheck: build/%: driver/%.cpp Makefile
	@mkdir -p build
	clang++ $(CXXFLAGS) -o $@ $< -framework CoreAudio -framework CoreFoundation
# plug-in checks in real time, nothing installed
plugcheck: build/plughost
	$(MAKE) driver UNITS="ftu8r:cable c400 ultra:bus ultra:cable:usb1 c600:bus ultra:restart pro:cable"
	./build/plughost "$(BUNDLE)" 64 5
	./build/plughost "$(BUNDLE)" 64 5 pro
# the driver's core and USB code with a real Fast Track Pro, nothing installed
unitcheck: build/unitcheck
build/unitcheck: $(call OBJ,driver/unitcheck.cpp driver/UsbTransport.cpp $(CORE))
	clang++ $(CXXFLAGS) -o $@ $^ -framework IOKit -framework CoreFoundation
descriptors:
	python3 -I ../tools/lsusb2bin.py
clean:
	rm -rf build
.PHONY: all check long clean descriptors driver plugcheck clients unitcheck

# The panel (R22): AppKit, Objective-C++, universal, 10.13+. Shares the mix model and the plist format with the driver.
PANEL = panel/App.mm panel/MixView.mm panel/MeterView.mm panel/SettingsView.mm panel/MatrixView.mm panel/ScenesView.mm panel/CombineView.mm panel/Combined.mm panel/AboutView.mm panel/Link.mm core/Mix.cpp core/ModelTable.cpp core/Usb.cpp driver/State.cpp
APP = build/OA FT MAUSB.app
# the icon: panel/AppIcon.png (1024 x 1024, cleaned by tools/make_icon.py) in every size macOS asks for
build/AppIcon.icns: panel/AppIcon.png
	rm -rf build/AppIcon.iconset && mkdir -p build/AppIcon.iconset
	for s in 16 32 128 256 512; do sips -z $$s $$s $< --out build/AppIcon.iconset/icon_$${s}x$$s.png >/dev/null && sips -z $$((s*2)) $$((s*2)) $< --out build/AppIcon.iconset/icon_$${s}x$${s}@2x.png >/dev/null || exit 1; done
	iconutil -c icns -o $@ build/AppIcon.iconset
panel: $(call OBJ,$(PANEL)) panel/Info.plist build/AppIcon.icns
	mkdir -p "$(APP)/Contents/MacOS" "$(APP)/Contents/Resources"
	cp panel/Info.plist "$(APP)/Contents/" && cp build/AppIcon.icns "$(APP)/Contents/Resources/"
	clang++ -fobjc-arc -arch x86_64 -arch arm64 -mmacosx-version-min=10.13 -o "$(APP)/Contents/MacOS/OA FT MAUSB" $(filter %.o,$^) -framework AppKit -framework QuartzCore -framework Carbon -framework CoreAudio -framework CoreFoundation
	codesign --force -s - "$(APP)" 2>/dev/null || true
.PHONY: panel

clickcheck: $(call OBJ,panel/clickcheck.mm $(filter-out panel/App.mm,$(PANEL)))
	clang++ -fobjc-arc -arch x86_64 -arch arm64 -mmacosx-version-min=10.13 -o build/clickcheck $^ -framework AppKit -framework QuartzCore -framework Carbon -framework CoreAudio -framework CoreFoundation
# panelcheck: the whole panel app, never shown, while units come and go at bad moments. make panelcheck && build/panelcheck --demo "build/OA FT MAUSB.driver" OUTDIR
panelcheck: $(call OBJ,panel/panelcheck.mm $(filter-out panel/App.mm,$(PANEL)))
	clang++ -fobjc-arc -arch x86_64 -arch arm64 -mmacosx-version-min=10.13 -o build/panelcheck $^ -framework AppKit -framework QuartzCore -framework Carbon -framework CoreAudio -framework CoreFoundation
build/o/panel/panelcheck.mm.o: panel/App.mm
.PHONY: panelcheck
build/combinectl: $(call OBJ,panel/combinectl.mm $(filter-out panel/App.mm,$(PANEL)))
	clang++ -fobjc-arc -arch x86_64 -arch arm64 -mmacosx-version-min=10.13 -o $@ $^ -framework AppKit -framework QuartzCore -framework Carbon -framework CoreAudio -framework CoreFoundation
.PHONY: clickcheck

# The CoreMIDI driver of the 8R and the Ultra (R28). make midi [UNITS="ftu8r ultra"]: with UNITS a test build with emulated ports; without, a release build
# that contains no emulator. make midicheck: everything that can be checked with nothing installed.
MIDI = midi/Driver.cpp midi/UsbPort.cpp midi/Link.cpp midi/Codec.cpp core/ModelTable.cpp
MIDIBUNDLE = build/OA FT MAUSB MIDI.plugin
midi: $(if $(UNITS),$(patsubst %,build/o-emu/%.o,$(MIDI)),$(call OBJ,$(MIDI))) midi/Info.plist
	rm -rf "$(MIDIBUNDLE)" && mkdir -p "$(MIDIBUNDLE)/Contents/MacOS" && cp midi/Info.plist "$(MIDIBUNDLE)/Contents/"
	clang++ $(CXXFLAGS) -bundle -o "$(MIDIBUNDLE)/Contents/MacOS/OA FT MAUSB MIDI" $(filter %.o,$^) -framework CoreFoundation -framework IOKit -framework CoreMIDI
	@[ -n "$(UNITS)" ] || plutil -insert FTModels -json '["$(subst $(SPACE),"$(COMMA)",$(strip $(MODELS)))"]' "$(MIDIBUNDLE)/Contents/Info.plist"
	@[ -z "$(UNITS)" ] || { plutil -insert FTEmulatedUnits -json '[]' "$(MIDIBUNDLE)/Contents/Info.plist"; i=0; for u in $(UNITS); do plutil -insert FTEmulatedUnits.$$i -string $$u "$(MIDIBUNDLE)/Contents/Info.plist"; i=$$((i+1)); done; }
	codesign --force --sign - "$(MIDIBUNDLE)"
build/midicheck: $(call OBJ,midi/midicheck.cpp midi/Link.cpp midi/Codec.cpp core/ModelTable.cpp)
	clang++ $(CXXFLAGS) -o $@ $^ -framework CoreFoundation
midicheck: build/midicheck midi
	./build/midicheck "$(MIDIBUNDLE)"
build/midiwatch: $(call OBJ,midi/midiwatch.cpp midi/UsbPort.cpp midi/Link.cpp midi/Codec.cpp core/ModelTable.cpp)
	clang++ $(CXXFLAGS) -o $@ $^ -framework CoreFoundation -framework IOKit
build/midiclient: midi/midiclient.cpp Makefile
	clang++ $(CXXFLAGS) -o $@ $< -framework CoreMIDI -framework CoreFoundation
.PHONY: midi midicheck

# The installer (R27). make installer: release builds (no emulator), one package, one disk image in build/installer; installs nothing. make installcheck: its scripts
# on a pretend Mac holding M-Audio's own files, and the finished package.
UNAPP = build/Uninstall OA FT MAUSB.app
build/giveback: $(call OBJ,installer/giveback.cpp driver/UsbTransport.cpp $(CORE))
	clang++ $(CXXFLAGS) -o $@ $^ -framework IOKit -framework CoreFoundation -framework CoreAudio
build/icons/UninstallIcon.icns: panel/AppIcon.png installer/oakit/icon.py
	mkdir -p build/icons && ./installer/oakit/python installer/oakit/icon.py badge panel/AppIcon.png build/icons
build/modeservice: $(call OBJ,driver/modeservice.cpp core/ModelTable.cpp)
	clang++ $(CXXFLAGS) -o $@ $^ -framework IOKit -framework CoreFoundation
	codesign --force --sign - $@
uninstaller: build/giveback installer/Uninstaller.mm installer/Uninstaller-Info.plist installer/uninstall.sh build/icons/UninstallIcon.icns
	rm -rf "$(UNAPP)" && mkdir -p "$(UNAPP)/Contents/MacOS" "$(UNAPP)/Contents/Resources"
	cp installer/Uninstaller-Info.plist "$(UNAPP)/Contents/Info.plist" && cp build/icons/UninstallIcon.icns "$(UNAPP)/Contents/Resources/AppIcon.icns" && install -m 755 installer/uninstall.sh build/giveback "$(UNAPP)/Contents/Resources/"
	clang++ -fobjc-arc -Wall -Wextra -arch x86_64 -arch arm64 -mmacosx-version-min=10.13 -o "$(UNAPP)/Contents/MacOS/Uninstall OA FT MAUSB" installer/Uninstaller.mm -framework AppKit
	codesign --force --sign - "$(UNAPP)/Contents/Resources/giveback"
	codesign --force --sign - "$(UNAPP)"
installer: uninstaller build/modeservice
	$(MAKE) -j2 driver midi panel UNITS=
	./installer/build-pkg.sh
build/releasedcheck: $(call OBJ,driver/releasedcheck.cpp core/ModelTable.cpp)
	clang++ $(CXXFLAGS) -o $@ $^ -framework CoreFoundation
installcheck: installer build/releasedcheck
	./installer/installcheck.sh
.PHONY: uninstaller installer installcheck
