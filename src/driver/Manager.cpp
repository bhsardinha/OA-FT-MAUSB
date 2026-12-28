#include "Manager.h"
#include "Released.h"
#ifdef FT_EMULATED
#include "LiveEmu.h"
#endif
#include "UsbTransport.h"
#include <IOKit/IOMessage.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <os/log.h>

namespace ft {

static os_log_t gLog = os_log_create("com.openaudio.ftmausb", "driver");

static uint64_t entryId(io_service_t s) { uint64_t id = 0; IORegistryEntryGetRegistryEntryID(s, &id); return id; }

static uint64_t entryAt(uint32_t location) {
    io_iterator_t it = 0; uint64_t id = 0; if (IOServiceGetMatchingServices(kIOMasterPortDefault, IOServiceMatching("IOUSBHostDevice"), &it) != KERN_SUCCESS) return 0;
    while (io_service_t s = IOIteratorNext(it)) {
        uint32_t at = 0; if (CFTypeRef n = IORegistryEntryCreateCFProperty(s, CFSTR("locationID"), nullptr, 0)) { if (CFGetTypeID(n) == CFNumberGetTypeID()) CFNumberGetValue(CFNumberRef(n), kCFNumberSInt32Type, &at); CFRelease(n); }
        if (at == location) id = entryId(s); IOObjectRelease(s);
    }
    IOObjectRelease(it); return id;
}

void Manager::add(io_service_t s) {
    uint32_t location = 0, pid = 0;
    auto number = [&](CFStringRef k, uint32_t& v) { if (CFTypeRef n = IORegistryEntryCreateCFProperty(s, k, nullptr, 0)) { if (CFGetTypeID(n) == CFNumberGetTypeID()) CFNumberGetValue(CFNumberRef(n), kCFNumberSInt32Type, &v); CFRelease(n); } };
    number(CFSTR("locationID"), location); number(CFSTR("idProduct"), pid);
    const Model* m = findModel(uint16_t(pid)); if (!m || !released(CFBundleGetBundleWithIdentifier(CFSTR("com.openaudio.ftmausb.driver")), *m)) return;
    for (auto& p : present_) if (p.second.plain && p.second.location == location) return;             // back from a reset of ours, or plugged in again at once: gone() looks again
    std::string why; auto t = UsbTransport::open(s, why);
    if (!t) { os_log_error(gLog, "%{public}s at 0x%08x: %{public}s", m->name, location, why.c_str()); return; }
    if (m->isPlain()) {                                                                               // shown only once it is ours: until then macOS shows it with its own driver, and two at a time would be one too many
        if (refused_[location] == entryId(s)) return;                                                 // tried already; plugged in again it is another entry
        const UsbStatus r = t->reset(m->plain.configuration); t->taken = r == UsbStatus::Ok;
        if (!t->taken) { os_log_error(gLog, "%{public}s at 0x%08x stays with macOS: %d", m->name, location, int(r)); t.reset(); refused_[location] = entryAt(location); return; }
    }
    char uid[64]; snprintf(uid, sizeof uid, "OpenAudioFT:%s:%08x", m->id, location);                  // the units carry no serial number
    present_[entryId(s)] = {uid, location, m->isPlain()}; os_log(gLog, "%{public}s at 0x%08x", m->name, location);
    arrive_(std::unique_ptr<Device>(new Device(std::move(t), uid, m->name)));
}

void Manager::matched(void* me, io_iterator_t it) { while (io_service_t s = IOIteratorNext(it)) { static_cast<Manager*>(me)->add(s); IOObjectRelease(s); } }

// A plain unit leaves the bus and returns, as a new registry entry, at every reset of ours. The transport knows which entry it holds, so the end of any
// other entry is our own doing, as M-Audio's kext knows it (F0160): no waiting, no guessing. A unit that does not return is reported by the transport.
void Manager::terminated(void* me, io_iterator_t it) {
    auto* m = static_cast<Manager*>(me);
    while (io_service_t s = IOIteratorNext(it)) {
        const uint64_t e = entryId(s); IOObjectRelease(s); uint64_t key = 0;
        for (auto& p : m->present_) if (p.second.plain ? UsbTransport::heldAt(p.second.location) == e : p.first == e) key = p.first;
        if (key) m->gone(key);
    }
}

void Manager::gone(uint64_t key) {
    auto p = present_.find(key); if (p == present_.end()) return; const Present was = p->second; present_.erase(p); leave_(was.uid); if (!was.plain) return;
    io_iterator_t it = 0; if (IOServiceGetMatchingServices(kIOMasterPortDefault, IOServiceMatching("IOUSBHostDevice"), &it) != KERN_SUCCESS) return;     // plugged in again meanwhile: add() had passed it over
    while (io_service_t s = IOIteratorNext(it)) {
        uint32_t at = 0; if (CFTypeRef n = IORegistryEntryCreateCFProperty(s, CFSTR("locationID"), nullptr, 0)) { if (CFGetTypeID(n) == CFNumberGetTypeID()) CFNumberGetValue(CFNumberRef(n), kCFNumberSInt32Type, &at); CFRelease(n); }
        if (at == was.location) add(s); IOObjectRelease(s);
    }
    IOObjectRelease(it);
}

void Manager::power(void* me, io_service_t, natural_t type, void* arg) {
    auto* m = static_cast<Manager*>(me);
    if (type == kIOMessageCanSystemSleep || type == kIOMessageSystemWillSleep) IOAllowPowerChange(m->root_, long(arg));      // never hold up sleep
    else if (type == kIOMessageSystemHasPoweredOn) { os_log(gLog, "awake: sending the units their state again"); m->wake_(); }
}

void Manager::start(CFBundleRef bundle, Arrive a, Leave l, Wake w) {
    arrive_ = std::move(a); leave_ = std::move(l); wake_ = std::move(w); queue_ = dispatch_queue_create("com.openaudio.ftmausb.manager", DISPATCH_QUEUE_SERIAL);
#ifdef FT_EMULATED
    auto list = bundle ? CFArrayRef(CFBundleGetValueForInfoDictionaryKey(bundle, CFSTR("FTEmulatedUnits"))) : nullptr;
    for (CFIndex i = 0; list && CFGetTypeID(list) == CFArrayGetTypeID() && i < CFArrayGetCount(list); i++) {
        char c[64] = ""; CFStringGetCString(CFStringRef(CFArrayGetValueAtIndex(list, i)), c, sizeof c, kCFStringEncodingUTF8);
        std::string id = c, options; const size_t colon = id.find(':'); if (colon != std::string::npos) { options = id.substr(colon); id.resize(colon); }
        size_t n; const Model* t = modelTable(n);
        for (size_t k = 0; k < n; k++) if (id == t[k].id)
            arrive_(std::unique_ptr<Device>(new Device(std::unique_ptr<Transport>(new LiveEmu(t[k], options)), "OpenAudioFT:" + id + ":emulated" + std::to_string(i), std::string(t[k].name) + " (emulated)")));
    }
#else
    (void)bundle;
#endif
    UsbTransport::lost() = [this](uint32_t location) { dispatch_async(queue_, ^{ uint64_t key = 0; for (auto& p : present_) if (p.second.plain && p.second.location == location) key = p.first; if (key) gone(key); }); };
    dispatch_async(queue_, ^{
        root_ = IORegisterForSystemPower(this, &powerPort_, power, &powerNote_); if (root_) IONotificationPortSetDispatchQueue(powerPort_, queue_);
#ifndef FT_EMULATED                                                         // a test build never touches a real unit: its checks play loud signals meant for the emulated cable
        port_ = IONotificationPortCreate(kIOMasterPortDefault); IONotificationPortSetDispatchQueue(port_, queue_);
        size_t n; const Model* t = modelTable(n);
        for (size_t k = 0; k < n; k++) for (bool gone : {false, true}) {
            CFMutableDictionaryRef d = IOServiceMatching("IOUSBHostDevice"); int v = kVendorId, p = t[k].productId;
            CFNumberRef nv = CFNumberCreate(nullptr, kCFNumberIntType, &v), np = CFNumberCreate(nullptr, kCFNumberIntType, &p);
            CFDictionarySetValue(d, CFSTR("idVendor"), nv); CFDictionarySetValue(d, CFSTR("idProduct"), np); CFRelease(nv); CFRelease(np);
            io_iterator_t it = 0;
            if (IOServiceAddMatchingNotification(port_, gone ? kIOTerminatedNotification : kIOFirstMatchNotification, d, gone ? terminated : matched, this, &it) == KERN_SUCCESS) (gone ? terminated : matched)(this, it);
        }
#endif
    });
}

} // namespace ft
