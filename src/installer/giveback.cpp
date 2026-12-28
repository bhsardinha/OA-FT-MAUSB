// giveback: hands every unit our sound driver had taken from macOS's own (the Fast Track Pro) back to it, as if just plugged in. Run by uninstall.sh once
// the sound system runs without our driver: until then the unit would stay in our configuration, where macOS keeps its driver off. Prints what it did.
// usage: giveback [--check]       --check: starts, does nothing (for the build)
#include "../core/ModelTable.h"
#include "../driver/UsbTransport.h"
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <cstdio>
#include <cstring>
using namespace ft;

static int number(io_service_t s, CFStringRef k) {
    int v = 0; if (auto n = CFNumberRef(IORegistryEntryCreateCFProperty(s, k, nullptr, 0))) { CFNumberGetValue(n, kCFNumberIntType, &v); CFRelease(n); }
    return v;
}

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "--check")) return 0;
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
