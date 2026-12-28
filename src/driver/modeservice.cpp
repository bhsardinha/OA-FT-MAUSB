// modeservice: on macOS before 14 only an administrator may select the Fast Track Pro's full USB configuration with macOS's own driver kept off (F0189). This does that one thing, for every unit of a
// plain model that arrives, and nothing else: no audio, no settings, no contact with other programs. Our driver, which macOS runs as an ordinary user, waits for it (UsbTransport::reset).
// Started by launchd (installer/mode.plist), which postinstall sets up only where it is needed. usage: modeservice [--check]      --check: starts, does nothing (for the build)
#include "../core/ModelTable.h"
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/usb/IOUSBLib.h>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
using namespace ft;
using Face = IOUSBDeviceInterface650**;

static Face face(io_service_t s) {
    IOCFPlugInInterface** p = nullptr; SInt32 score = 0; Face d = nullptr;
    if (IOCreatePlugInInterfaceForService(s, kIOUSBDeviceUserClientTypeID, kIOCFPlugInInterfaceID, &p, &score) != KERN_SUCCESS || !p) return nullptr;
    (*p)->QueryInterface(p, CFUUIDGetUUIDBytes(kIOUSBDeviceInterfaceID650), reinterpret_cast<void**>(&d)); (*p)->Release(p); return d;
}

// Our driver may hold the unit for a moment while it looks: 2 s at most. Whoever has the unit open is the only one who can change its configuration, so what is read then is certain.
static void select(io_service_t s, const Model& m) {
    for (int i = 0; i < 400; i++, usleep(5000)) {
        Face d = face(s); if (!d) return;                                                             // gone again: its next arrival counts
        if ((*d)->USBDeviceOpen(d) != kIOReturnSuccess) { (*d)->Release(d); continue; }
        UInt8 now = 0; IOReturn r = (*d)->GetConfiguration(d, &now); const bool change = r == kIOReturnSuccess && now != m.plain.configuration;
        if (change) r = (*d)->SetConfigurationV2(d, UInt8(m.plain.configuration), false, false);
        (*d)->USBDeviceClose(d); (*d)->Release(d); if (r != kIOReturnSuccess) { std::fprintf(stderr, "%s: 0x%08x\n", m.name, r); continue; }
        return;
    }
}
static void arrived(void* model, io_iterator_t it) { while (io_service_t s = IOIteratorNext(it)) { select(s, *static_cast<const Model*>(model)); IOObjectRelease(s); } }

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "--check")) return 0;
    IONotificationPortRef port = IONotificationPortCreate(kIOMasterPortDefault); CFRunLoopAddSource(CFRunLoopGetCurrent(), IONotificationPortGetRunLoopSource(port), kCFRunLoopDefaultMode);
    size_t n = 0; const Model* t = modelTable(n);
    for (size_t k = 0; k < n; k++) if (t[k].isPlain()) {
        CFMutableDictionaryRef d = IOServiceMatching("IOUSBHostDevice"); int v = kVendorId, p = t[k].productId; CFNumberRef a = CFNumberCreate(nullptr, kCFNumberIntType, &v), b = CFNumberCreate(nullptr, kCFNumberIntType, &p);
        CFDictionarySetValue(d, CFSTR("idVendor"), a); CFDictionarySetValue(d, CFSTR("idProduct"), b); CFRelease(a); CFRelease(b); io_iterator_t it = 0; void* model = const_cast<Model*>(&t[k]);
        if (IOServiceAddMatchingNotification(port, kIOFirstMatchNotification, d, arrived, model, &it) == KERN_SUCCESS) arrived(model, it);
    }
    CFRunLoopRun(); return 0;
}
