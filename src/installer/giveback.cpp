// giveback: hands every unit our sound driver had taken from macOS's own (the Fast Track Pro) back to it, as if just plugged in. Run by uninstall.sh once
// the sound system runs without our driver: until then the unit would stay in our configuration, where macOS keeps its driver off. Prints what it did.
// usage: giveback [--check | --quiet]       --check: starts, does nothing (for the build)
// --quiet: every unit of ours stops its streams, whatever is playing. Run before each restart of the sound system: macOS 10.13 panics when that is killed while packets are queued (R41).
#include "../core/ModelTable.h"
#include "../driver/UsbTransport.h"
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace ft;

static int number(io_service_t s, CFStringRef k) {
    int v = 0; if (auto n = CFNumberRef(IORegistryEntryCreateCFProperty(s, k, nullptr, 0))) { CFNumberGetValue(n, kCFNumberIntType, &v); CFRelease(n); }
    return v;
}

static int quiet() {
    auto at = [](AudioObjectPropertySelector s) { return AudioObjectPropertyAddress{s, kAudioObjectPropertyScopeGlobal, 0}; };
    auto list = at(kAudioHardwarePropertyDevices), name = at(kAudioDevicePropertyDeviceUID), settings = at('ftST'); UInt32 n = 0; int bad = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &list, 0, nullptr, &n) != noErr) return 1;
    std::vector<AudioObjectID> all(n / sizeof(AudioObjectID)); if (all.empty()) return 0;
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &list, 0, nullptr, &n, all.data()) != noErr) return 1;
    const void *k[] = {CFSTR("quiet")}, *v[] = {kCFBooleanTrue}; CFPropertyListRef ask = CFDictionaryCreate(nullptr, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    for (auto d : all) {
        CFStringRef uid = nullptr; UInt32 z = sizeof uid; if (AudioObjectGetPropertyData(d, &name, 0, nullptr, &z, &uid) != noErr || !uid) continue;
        if (CFStringHasPrefix(uid, CFSTR("OpenAudioFT:")) && AudioObjectHasProperty(d, &settings)) bad += AudioObjectSetPropertyData(d, &settings, 0, nullptr, sizeof ask, &ask) != noErr;
        CFRelease(uid);
    }
    CFRelease(ask); return bad != 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "--check")) return 0;
    if (argc > 1 && !std::strcmp(argv[1], "--quiet")) return quiet();
    io_iterator_t it = 0; int bad = 0; if (IOServiceGetMatchingServices(kIOMasterPortDefault, IOServiceMatching("IOUSBHostDevice"), &it) != KERN_SUCCESS) return 1;
    while (io_service_t s = IOIteratorNext(it)) {
        const Model* m = number(s, CFSTR("idVendor")) == kVendorId ? findModel(uint16_t(number(s, CFSTR("idProduct")))) : nullptr;
        if (m && m->isPlain() && number(s, CFSTR("kUSBCurrentConfiguration")) == m->plain.configuration) {
            std::string why; auto t = UsbTransport::open(s, why); const bool ok = t && t->reset(0) == UsbStatus::Ok; bad += !ok;
            std::printf("%s: %s\n", m->name, ok ? "back with macOS's own driver" : "unplug it and plug it in again");
        }
        IOObjectRelease(s);
    }
    IOObjectRelease(it); return bad != 0;
}
