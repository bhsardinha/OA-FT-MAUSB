// The CoreMIDI driver of the 8R, the Ultra (R28, D22) and the Fast Track Pro (R38): a CFPlugIn that macOS's MIDI server loads from /Library/Audio/MIDI Drivers.
// Only models with a midiPacket in the model table are ours; macOS's own driver keeps the rest.
#include "../core/ModelTable.h"
#include "UsbPort.h"
#ifdef FT_EMULATED
#include "EmuPort.h"
#endif
#include <CoreFoundation/CFPlugInCOM.h>
#include <CoreMIDI/CoreMIDI.h>
#include <CoreMIDI/MIDIDriver.h>
#include <algorithm>
#include <atomic>
#include <os/log.h>
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

using namespace ft; using namespace ft::midi;

namespace {

os_log_t gLog = os_log_create("com.openaudio.ftmausb", "midi");
#define FACTORY_ID CFUUIDGetConstantUUIDWithBytes(nullptr, 0x5E, 0x0C, 0x1F, 0x7B, 0x9A, 0x34, 0x4D, 0x62, 0xB1, 0x07, 0x3C, 0x8E, 0x55, 0xD2, 0x0A, 0x91)
const CFStringRef kProduct = CFSTR("OpenAudioFTProduct"), kLocation = CFSTR("OpenAudioFTLocation");

// One unit on the MIDI server's list. The server's thread owns everything but `link` and `source`, which any thread may use under gLock.
struct Unit { std::shared_ptr<Link> link; MIDIDeviceRef device = 0; MIDIEndpointRef source = 0; };
constexpr size_t kMost = 32;                                  // the reference the server hands back in Send is an index into this table, plus one
std::mutex gLock; Unit gUnits[kMost];

struct Driver {
    MIDIDriverInterface* face; std::atomic<ULONG> refs{1}; UsbWatch usb; CFRunLoopRef server = nullptr; bool started = false;
    std::vector<std::shared_ptr<Port>> early, emulated;       // early: ports taken before Start. Guarded by gLock
};
Driver* self(void* p) { return reinterpret_cast<Driver*>(p); }
MIDIDriverRef ref(Driver* d) { return reinterpret_cast<MIDIDriverRef>(d); }

int number(MIDIObjectRef o, CFStringRef key) { SInt32 v = 0; return MIDIObjectGetIntegerProperty(o, key, &v) == noErr ? v : 0; }

std::shared_ptr<Link> linkAt(void* r) { const size_t i = size_t(r) - 1; std::lock_guard<std::mutex> g(gLock); return i < kMost ? gUnits[i].link : nullptr; }

void deliver(size_t i, const std::vector<Event>& in, uint64_t at) {
    MIDIEndpointRef source; { std::lock_guard<std::mutex> g(gLock); source = gUnits[i].source; } if (!source) return;
    alignas(MIDIPacketList) Byte room[4096]; auto* list = reinterpret_cast<MIDIPacketList*>(room); MIDIPacket* p = MIDIPacketListInit(list);
    for (auto& e : in) {
        const size_t n = size_t(decodedLength(e)); MIDIPacket* q = MIDIPacketListAdd(list, sizeof room, p, at, n, &e[1]);
        if (!q) { MIDIReceived(source, list); p = MIDIPacketListInit(list); q = MIDIPacketListAdd(list, sizeof room, p, at, n, &e[1]); }
        p = q;
    }
    MIDIReceived(source, list);
}

// The server remembers a unit between connections: the same place first, else one of the same model that is not connected, else a new one.
MIDIDeviceRef deviceFor(Driver* d, const Port& p) {
    MIDIDeviceListRef l = MIDIGetDriverDeviceList(ref(d)); MIDIDeviceRef same = 0, idle = 0;
    for (ItemCount i = 0; i < MIDIDeviceListGetNumberOfDevices(l); i++) {
        const MIDIDeviceRef x = MIDIDeviceListGetDevice(l, i); if (number(x, kProduct) != p.product) continue;
        bool used = false; { std::lock_guard<std::mutex> g(gLock); for (auto& u : gUnits) used |= u.link && u.device == x; } if (used) continue;
        if (uint32_t(number(x, kLocation)) == p.location) same = x; else if (!idle) idle = x;
    }
    MIDIDeviceListDispose(l); MIDIDeviceRef x = same ? same : idle;
    if (!x) {
        auto name = CFStringCreateWithCString(nullptr, p.name.c_str(), kCFStringEncodingUTF8); MIDIEntityRef e = 0;
        const OSStatus made = MIDIDeviceCreate(ref(d), name, CFSTR("M-Audio"), name, &x);
        if (!made && !MIDIDeviceAddEntity(x, CFSTR("MIDI"), false, 1, 1, &e)) {
            for (auto o : {MIDIEntityGetSource(e, 0), MIDIEntityGetDestination(e, 0)}) { MIDIObjectSetIntegerProperty(o, kMIDIPropertyTransmitChannels, 0xffff); MIDIObjectSetIntegerProperty(o, kMIDIPropertyReceiveChannels, 0xffff); }
            MIDIObjectSetIntegerProperty(x, kProduct, p.product); MIDISetupAddDevice(x);
        } else { os_log_error(gLog, "cannot add %{public}s: %d", p.name.c_str(), int(made)); if (!made) MIDIDeviceDispose(x); x = 0; }
        CFRelease(name);
    }
    if (x) MIDIObjectSetIntegerProperty(x, kLocation, SInt32(p.location));
    return x;
}

void arrived(Driver* d, std::shared_ptr<Port> p) {            // on the server's thread
    if (!d->started) return; const MIDIDeviceRef x = deviceFor(d, *p); if (!x) return; const MIDIEntityRef e = MIDIDeviceGetEntity(x, 0); size_t i = 0; std::shared_ptr<Link> link;
    { std::lock_guard<std::mutex> g(gLock); while (i < kMost && gUnits[i].link) i++; if (i == kMost) return;
      const Model* m = findModel(p->product); link = std::make_shared<Link>(p, m ? m->midiPacket : 8, [i](const std::vector<Event>& in, uint64_t at) { deliver(i, in, at); });
      gUnits[i] = {link, x, MIDIEntityGetSource(e, 0)}; }
    MIDIEndpointSetRefCons(MIDIEntityGetDestination(e, 0), reinterpret_cast<void*>(i + 1), nullptr);
    MIDIObjectSetIntegerProperty(x, kMIDIPropertyOffline, 0); link->start(); os_log(gLog, "%{public}s: online", p->name.c_str());
}

void left(const std::shared_ptr<Port>& p) {                   // on the server's thread
    MIDIDeviceRef x = 0; { std::lock_guard<std::mutex> g(gLock); for (auto& u : gUnits) if (u.link && u.link->port == p) { x = u.device; u = Unit(); } }
    if (x) { MIDIObjectSetIntegerProperty(x, kMIDIPropertyOffline, 1); os_log(gLog, "%{public}s: offline", p->name.c_str()); }
}

void onServer(Driver* d, void (^work)()) { CFRunLoopPerformBlock(d->server, kCFRunLoopDefaultMode, work); CFRunLoopWakeUp(d->server); }

void watch(Driver* d) {
#ifdef FT_EMULATED
    (void)d; (void)left; return;                              // a test build leaves real units alone
#endif
    d->usb.start([d](std::shared_ptr<Port> p) { std::lock_guard<std::mutex> g(gLock); if (d->started) onServer(d, ^{ arrived(d, p); }); else d->early.push_back(p); },
                 [d](std::shared_ptr<Port> p) { std::lock_guard<std::mutex> g(gLock); if (d->started) onServer(d, ^{ left(p); }); else d->early.erase(std::remove(d->early.begin(), d->early.end(), p), d->early.end()); });
}

HRESULT query(void* p, REFIID id, LPVOID* out) {
    auto want = CFUUIDCreateFromUUIDBytes(nullptr, id); const bool ok = CFEqual(want, kMIDIDriverInterface2ID) || CFEqual(want, IUnknownUUID); CFRelease(want);
    *out = ok ? p : nullptr; if (ok) self(p)->refs++; return ok ? S_OK : E_NOINTERFACE;       // version 2 only: MIDI 1.0 packets, from 10.1 to today
}
ULONG retain(void* p) { return ++self(p)->refs; }
ULONG drop(void* p) { auto* d = self(p); const ULONG n = --d->refs; if (!n) { d->usb.stop(); delete d; CFPlugInRemoveInstanceForFactory(FACTORY_ID); } return n; }

OSStatus findDevices(MIDIDriverRef, MIDIDeviceListRef) { return noErr; }

OSStatus start(MIDIDriverRef r, MIDIDeviceListRef known) {
    auto* d = self(r); std::vector<std::shared_ptr<Port>> now;
    for (ItemCount i = 0; i < MIDIDeviceListGetNumberOfDevices(known); i++) MIDIObjectSetIntegerProperty(MIDIDeviceListGetDevice(known, i), kMIDIPropertyOffline, 1);
    watch(d);                                                  // running already, unless this is a start after a stop
    { std::lock_guard<std::mutex> g(gLock); d->server = CFRunLoopGetCurrent(); d->started = true; now.swap(d->early); }
#ifdef FT_EMULATED
    CFBundleRef b = CFBundleGetBundleWithIdentifier(CFSTR("com.openaudio.ftmausb.midi")); auto list = b ? CFArrayRef(CFBundleGetValueForInfoDictionaryKey(b, CFSTR("FTEmulatedUnits"))) : nullptr;
    for (CFIndex i = 0; list && i < CFArrayGetCount(list); i++) {
        char id[64] = ""; CFStringGetCString(CFStringRef(CFArrayGetValueAtIndex(list, i)), id, sizeof id, kCFStringEncodingUTF8); size_t n = 0; const Model* t = modelTable(n);
        for (size_t k = 0; k < n; k++) if (std::string(id).substr(0, std::string(id).find(':')) == t[k].id && t[k].midiPacket) {
            auto p = std::make_shared<EmuPort>(); p->product = t[k].productId; p->location = 0xE0000000u + uint32_t(i); p->name = std::string(t[k].name) + " (emulated)"; d->emulated.push_back(p); now.push_back(p);
        }
    }
#endif
    for (auto& p : now) arrived(d, p);
    return noErr;
}

OSStatus stop(MIDIDriverRef r) {
    auto* d = self(r); { std::lock_guard<std::mutex> g(gLock); d->started = false; }
    d->usb.stop(); for (auto& p : d->emulated) p->stop();
    std::vector<std::shared_ptr<Link>> gone; { std::lock_guard<std::mutex> g(gLock); for (auto& u : gUnits) { if (u.link) gone.push_back(u.link); u = Unit(); } d->emulated.clear(); d->early.clear(); }
    return noErr;
}

OSStatus configure(MIDIDriverRef, MIDIDeviceRef) { return noErr; }
OSStatus send(MIDIDriverRef, const MIDIPacketList* l, void* to, void*) {
    auto link = linkAt(to); if (!link) return noErr; const MIDIPacket* p = l->packet;
    for (UInt32 i = 0; i < l->numPackets; i++, p = MIDIPacketNext(p)) link->send(p->data, p->length);
    return noErr;
}
OSStatus enableSource(MIDIDriverRef, MIDIEndpointRef, Boolean) { return noErr; }
OSStatus flush(MIDIDriverRef, MIDIEndpointRef dest, void* to, void*) {
    if (dest) { if (auto l = linkAt(to)) l->flush(); return noErr; }
    for (size_t i = 1; i <= kMost; i++) if (auto l = linkAt(reinterpret_cast<void*>(i))) l->flush();
    return noErr;
}
OSStatus monitor(MIDIDriverRef, MIDIEndpointRef, const MIDIPacketList*) { return noErr; }

MIDIDriverInterface gFace = {nullptr, query, retain, drop, findDevices, start, stop, configure, send, enableSource, flush, monitor, nullptr, nullptr};

} // namespace

extern "C" __attribute__((visibility("default"))) void* OpenAudioFTMAUSBMIDI_Create(CFAllocatorRef, CFUUIDRef type) {
    if (!CFEqual(type, kMIDIDriverTypeID)) return nullptr;
    auto* d = new Driver; d->face = &gFace; CFPlugInAddInstanceForFactory(FACTORY_ID); watch(d); return d;
}
