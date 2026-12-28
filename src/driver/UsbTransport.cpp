#include "UsbTransport.h"
#include "../core/ModelTable.h"
#include <CoreFoundation/CoreFoundation.h>
#include <future>
#include <unistd.h>
#include <mach/mach_time.h>
#include <mach/thread_policy.h>
#include <mach/mach.h>
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

namespace ft {

static constexpr IOReturn kWaiting = IOReturn(0x7fffffff);          // our mark in a frame list entry the hardware has not filled yet. macOS 14 puts its own
static bool waiting(IOReturn r) { return r == kWaiting || r == IOReturn(kUSBLowLatencyIsochTransferKey); }     // over it when the transfer is queued ('llit', F0175)

static uint64_t nanos(AbsoluteTime t) {
    static mach_timebase_info_data_t b = [] { mach_timebase_info_data_t i; mach_timebase_info(&i); return i; }();
    uint64_t v; memcpy(&v, &t, 8); return uint64_t(double(v) * b.numer / b.denom);
}

UsbStatus UsbTransport::statusOf(IOReturn r) {
    switch (r) {
        case kIOReturnSuccess: case kIOReturnUnderrun: return UsbStatus::Ok;
        case kIOReturnNoDevice: case kIOReturnNotAttached: case kIOReturnNotOpen: case kIOReturnNotResponding: return UsbStatus::NoDevice;
        case kIOUSBTransactionTimeout: case kIOReturnTimeout: return UsbStatus::Timeout;
        case kIOReturnAborted: return UsbStatus::Aborted;
        case kIOReturnIsoTooOld: case kIOReturnIsoTooNew: return UsbStatus::TooLate;
        case kIOReturnNoBandwidth: return UsbStatus::NoBandwidth;
        default: return UsbStatus::Stall;
    }
}

static IUnknownVTbl** plugIn(io_service_t s, CFUUIDRef type, CFUUIDRef face) {
    IOCFPlugInInterface** p = nullptr; SInt32 score = 0; void* out = nullptr;
    if (IOCreatePlugInInterfaceForService(s, type, kIOCFPlugInInterfaceID, &p, &score) != KERN_SUCCESS || !p) return nullptr;
    (*p)->QueryInterface(p, CFUUIDGetUUIDBytes(face), &out); (*p)->Release(p);
    return reinterpret_cast<IUnknownVTbl**>(out);
}

static uint32_t numberOf(io_service_t s, CFStringRef key) {
    uint32_t v = 0; if (CFTypeRef n = IORegistryEntryCreateCFProperty(s, key, nullptr, 0)) { if (CFGetTypeID(n) == CFNumberGetTypeID()) CFNumberGetValue(CFNumberRef(n), kCFNumberSInt32Type, &v); CFRelease(n); } return v;
}

// The registry entries of plain units we hold, by USB location; 0 while one is on its way back.
static Lock& gHeldLock = *new Lock; static std::map<uint32_t, uint64_t>& gHeld = *new std::map<uint32_t, uint64_t>;      // never destroyed: when the process ends, units go after them
static void hold(uint32_t location, uint64_t entry) { Guard g(gHeldLock); gHeld[location] = entry; }
static void forget(uint32_t location) { Guard g(gHeldLock); gHeld.erase(location); }
uint64_t UsbTransport::heldAt(uint32_t location) { Guard g(gHeldLock); auto h = gHeld.find(location); return h == gHeld.end() ? 0 : h->second; }
std::function<void(uint32_t)>& UsbTransport::lost() { static auto& f = *new std::function<void(uint32_t)>; return f; }

std::unique_ptr<UsbTransport> UsbTransport::open(io_service_t service, std::string& why) {
    auto fail = [&](const char* w) { why = w; return std::unique_ptr<UsbTransport>(); };
    auto device = reinterpret_cast<DeviceFace>(plugIn(service, kIOUSBDeviceUserClientTypeID, kIOUSBDeviceInterfaceID650));
    if (!device) return fail("no USB access to the device");
    std::unique_ptr<UsbTransport> t(new UsbTransport); UInt8 speed = 0, current = 0, count = 0;
    (*device)->GetDeviceProduct(device, &t->product_); (*device)->GetDeviceReleaseNumber(device, &t->bcd_); (*device)->GetDeviceSpeed(device, &speed); (*device)->GetNumberOfConfigurations(device, &count);
    t->highSpeed_ = speed >= kUSBDeviceSpeedHigh; t->location_ = numberOf(service, CFSTR("locationID"));
    const Model* m = findModel(t->product_); const bool plain = m && m->isPlain(); bool ok = false;
    for (UInt8 i = 0; i < count && !ok; i++) {                                                        // the first configuration, or the one a plain unit is used in
        IOUSBConfigurationDescriptorPtr d = nullptr; if ((*device)->GetConfigurationDescriptorPtr(device, i, &d) != kIOReturnSuccess || !d) continue;
        auto b = reinterpret_cast<const uint8_t*>(d); if (!plain || b[5] == m->plain.configuration) ok = t->config_.parse(b, le16(b + 2));
        if (!plain) break;
    }
    if (ok && !plain) {
        if ((*device)->GetConfiguration(device, &current) == kIOReturnSuccess && !current && (*device)->USBDeviceOpen(device) == kIOReturnSuccess) { (*device)->SetConfiguration(device, t->config_.value); (*device)->USBDeviceClose(device); }   // macOS normally has configured it already
        t->claim(device);
    }
    (*device)->Release(device);
    if (!ok) return fail("unreadable configuration");
    if (plain) { uint64_t entry = 0; IORegistryEntryGetRegistryEntryID(service, &entry); hold(t->location_, entry); }      // its interfaces are claimed by the first reset()
    else for (auto& a : t->config_.alts) if (a.data.address && !t->ownerOf(a.data.address)) return fail("audio interfaces not available (another driver holds them?)");
    t->startThread(); return t;
}

// Audio control and streaming; MIDI, HID and DFU are left alone.
void UsbTransport::claim(DeviceFace device) {
    io_iterator_t it = 0; IOUSBFindInterfaceRequest any = {kIOUSBFindInterfaceDontCare, kIOUSBFindInterfaceDontCare, kIOUSBFindInterfaceDontCare, kIOUSBFindInterfaceDontCare};
    (*device)->CreateInterfaceIterator(device, &any, &it);
    while (io_service_t s = it ? IOIteratorNext(it) : 0) {
        auto f = reinterpret_cast<Interface>(plugIn(s, kIOUSBInterfaceUserClientTypeID, kIOUSBInterfaceInterfaceID300)); IOObjectRelease(s); if (!f) continue;
        UInt8 number = 0, cls = 0, sub = 0; (*f)->GetInterfaceNumber(f, &number); (*f)->GetInterfaceClass(f, &cls); (*f)->GetInterfaceSubClass(f, &sub);
        if (!((cls == 0xff || cls == 1) && (sub == 1 || sub == 2)) || (*f)->USBInterfaceOpen(f) != kIOReturnSuccess) { (*f)->Release(f); continue; }
        interfaces_[number] = f; CFRunLoopSourceRef src = nullptr;
        if ((*f)->CreateInterfaceAsyncEventSource(f, &src) == kIOReturnSuccess && src) { sources_.push_back(src); if (loop_) CFRunLoopAddSource(loop_, src, kCFRunLoopDefaultMode); }
    }
    if (it) IOObjectRelease(it);
    if (loop_) CFRunLoopWakeUp(loop_);
}

void UsbTransport::startThread() {
    std::promise<CFRunLoopRef> ready; auto loop = ready.get_future(); UsbTransport* self = this;
    thread_ = std::thread([self, &ready] {
        double ms = 1e6; mach_timebase_info_data_t b; mach_timebase_info(&b); ms = ms * b.denom / b.numer;
        thread_time_constraint_policy_data_t p = {uint32_t(ms), uint32_t(ms / 10), uint32_t(ms / 2), TRUE};
        thread_policy_set(mach_thread_self(), THREAD_TIME_CONSTRAINT_POLICY, thread_policy_t(&p), THREAD_TIME_CONSTRAINT_POLICY_COUNT);
        CFRunLoopSourceContext none = {}; CFRunLoopSourceRef keep = CFRunLoopSourceCreate(nullptr, 0, &none); CFRunLoopAddSource(CFRunLoopGetCurrent(), keep, kCFRunLoopDefaultMode);   // runs on while no interface is held
        for (auto s : self->sources_) CFRunLoopAddSource(CFRunLoopGetCurrent(), s, kCFRunLoopDefaultMode);
        ready.set_value(CFRunLoopGetCurrent()); CFRunLoopRun(); CFRelease(keep);
    });
    loop_ = loop.get();
}

// Gives up every interface. No completion is running, or can come, once the sources are off the loop and the loop has taken one more turn.
void UsbTransport::letGo() {
    { Guard g(lock); live_.clear(); }
    if (thread_.joinable()) {
        for (auto s : sources_) CFRunLoopRemoveSource(loop_, s, kCFRunLoopDefaultMode);
        dispatch_semaphore_t turn = dispatch_semaphore_create(0); CFRunLoopPerformBlock(loop_, kCFRunLoopDefaultMode, ^{ dispatch_semaphore_signal(turn); }); CFRunLoopWakeUp(loop_);
        dispatch_semaphore_wait(turn, DISPATCH_TIME_FOREVER); dispatch_release(turn);
    }
    Guard g(lock);
    while (!blocks_.empty()) release(blocks_.begin()->first);
    for (auto s : sources_) CFRelease(s); sources_.clear();
    for (auto& i : interfaces_) { (*i.second)->USBInterfaceClose(i.second); (*i.second)->Release(i.second); } interfaces_.clear();
}

// Re-enumeration: the unit comes back as a new registry entry at the same location, in configuration 1, 0.2 to 0.9 s later (F0164).
UsbStatus UsbTransport::reset(uint8_t configuration) {
    if (gone_) return UsbStatus::NoDevice;
    letGo(); hold(location_, 0); uint64_t before = 0;
    auto find = [&](uint64_t& id) -> io_service_t {
        CFMutableDictionaryRef m = IOServiceMatching("IOUSBHostDevice"); int v = kVendorId, p = product_; CFNumberRef nv = CFNumberCreate(nullptr, kCFNumberIntType, &v), np = CFNumberCreate(nullptr, kCFNumberIntType, &p);
        CFDictionarySetValue(m, CFSTR("idVendor"), nv); CFDictionarySetValue(m, CFSTR("idProduct"), np); CFRelease(nv); CFRelease(np);
        io_iterator_t it = 0; io_service_t found = 0; if (IOServiceGetMatchingServices(kIOMasterPortDefault, m, &it) != KERN_SUCCESS) return 0;
        while (io_service_t s = IOIteratorNext(it)) { if (!found && numberOf(s, CFSTR("locationID")) == location_) { found = s; IORegistryEntryGetRegistryEntryID(s, &id); } else IOObjectRelease(s); }
        IOObjectRelease(it); return found;
    };
    auto face = [](io_service_t s) { return reinterpret_cast<DeviceFace>(plugIn(s, kIOUSBDeviceUserClientTypeID, kIOUSBDeviceInterfaceID650)); };
    auto lost = [&](UsbStatus r) { { Guard g(lock); gone_ = true; } forget(location_); if (UsbTransport::lost()) UsbTransport::lost()(location_); return r; };
    io_service_t s = find(before); if (!s) return lost(UsbStatus::NoDevice);
    DeviceFace d = face(s); IOObjectRelease(s); if (!d) return lost(UsbStatus::NoDevice);
    IOReturn r = (*d)->USBDeviceOpenSeize(d); for (int i = 0; i < 100 && r == kIOReturnExclusiveAccess; i++) { usleep(10000); r = (*d)->USBDeviceOpenSeize(d); }      // modeservice has it for a moment
    if (r == kIOReturnSuccess) { r = (*d)->USBDeviceReEnumerate(d, 0); (*d)->USBDeviceClose(d); }
    (*d)->Release(d); d = nullptr; if (r != kIOReturnSuccess) { hold(location_, before); return statusOf(r) == UsbStatus::Ok ? UsbStatus::Stall : statusOf(r); }
    if (!configuration) { forget(location_); return UsbStatus::Ok; }                                  // given back: macOS sets it up as if just plugged in
    uint64_t entry = 0;
    for (int i = 0; i < 300 && !d; i++) {                                                             // 3 s at most
        usleep(10000); s = find(entry); if (!s) continue; if (entry != before) d = face(s); IOObjectRelease(s);
        if (d && (*d)->USBDeviceOpen(d) != kIOReturnSuccess && (*d)->USBDeviceOpenSeize(d) != kIOReturnSuccess) { (*d)->Release(d); d = nullptr; }
    }
    if (!d) return lost(UsbStatus::NoDevice);
    r = (*d)->SetConfigurationV2(d, configuration, false, false); (*d)->USBDeviceClose(d);
    if (r == kIOReturnNotPermitted)                                                                   // macOS before 14 (F0189): modeservice does it as administrator; 3 s at most
        for (int i = 0; i < 300 && r != kIOReturnSuccess; i++) { usleep(10000); uint64_t e = 0; s = find(e); if (!s) continue; if (e == entry && numberOf(s, CFSTR("kUSBCurrentConfiguration")) == configuration) r = kIOReturnSuccess; IOObjectRelease(s); }
    std::map<uint8_t, int> wanted; for (auto& a : config_.alts) if (a.data.address) wanted[a.interface] = 1;
    auto all = [&] { for (auto& w : wanted) if (!interfaces_.count(w.first)) return false; return true; };
    for (int i = 0; r == kIOReturnSuccess && i < 100 && !all(); i++) { if (i) usleep(10000); claim(d); }
    (*d)->Release(d); entry_ = entry; hold(location_, entry);
    return r != kIOReturnSuccess ? statusOf(r) : all() ? UsbStatus::Ok : UsbStatus::Stall;
}

UsbTransport::~UsbTransport() {
    letGo();
    if (thread_.joinable()) { CFRunLoopPerformBlock(loop_, kCFRunLoopDefaultMode, ^{ CFRunLoopStop(CFRunLoopGetCurrent()); }); CFRunLoopWakeUp(loop_); thread_.join(); }
    const Model* m = findModel(product_); if (m && m->isPlain()) forget(location_);
}

UsbTransport::Interface UsbTransport::ownerOf(uint8_t ep) const {
    for (auto& a : config_.alts) if (a.data.address == ep) { auto i = interfaces_.find(a.interface); return i == interfaces_.end() ? nullptr : i->second; }
    return nullptr;
}

Reply UsbTransport::control(const Setup& s, const std::vector<uint8_t>& out) {
    Reply r; if (gone_) { r.status = UsbStatus::NoDevice; return r; }
    if (s.type == 1 && s.request == 0x0b) {
        auto i = interfaces_.find(uint8_t(s.index)); r.status = i == interfaces_.end() ? UsbStatus::Stall : statusOf((*i->second)->SetAlternateInterface(i->second, UInt8(s.value))); return r;
    }
    if (interfaces_.empty()) { r.status = UsbStatus::Stall; return r; }
    Interface f = interfaces_.begin()->second;                                                        // the audio control interface has the lowest number
    if ((s.type & 0x1f) == 2) f = ownerOf(uint8_t(s.index)); if (!f) { r.status = UsbStatus::Stall; return r; }
    std::vector<uint8_t> data = out; data.resize(s.length);
    IOUSBDevRequestTO q = {}; q.bmRequestType = s.type; q.bRequest = s.request; q.wValue = s.value; q.wIndex = s.index; q.wLength = s.length; q.pData = data.data();
    q.noDataTimeout = 250; q.completionTimeout = 500;
    r.status = statusOf((*f)->ControlRequestTO(f, 0, &q));
    if (r.status == UsbStatus::Ok && (s.type & 0x80)) { data.resize(std::min<size_t>(q.wLenDone, data.size())); r.data = data; }
    return r;
}

uint64_t UsbTransport::frameNow() {
    UInt64 n = 0; AbsoluteTime at; if (interfaces_.empty()) return 0; Interface f = interfaces_.rbegin()->second;
    if (highSpeed_) (*f)->GetBusMicroFrameNumber(f, &n, &at); else (*f)->GetBusFrameNumber(f, &n, &at);
    return n;
}

uint8_t* UsbTransport::allocate(size_t n, uint8_t ep) {
    const bool output = !(ep & 0x80); Interface f = ownerOf(ep); void* p = nullptr;
    if (!f || (*f)->LowLatencyCreateBuffer(f, &p, n, output ? kUSBLowLatencyWriteBuffer : kUSBLowLatencyReadBuffer) != kIOReturnSuccess || !p) return nullptr;
    blocks_[static_cast<uint8_t*>(p)] = {f, nullptr, 0}; return static_cast<uint8_t*>(p);
}

void UsbTransport::release(uint8_t* p) {
    auto b = blocks_.find(p); if (b == blocks_.end()) return;
    if (b->second.frames) (*b->second.owner)->LowLatencyDestroyBuffer(b->second.owner, b->second.frames);
    (*b->second.owner)->LowLatencyDestroyBuffer(b->second.owner, p); blocks_.erase(b);
}

UInt8 UsbTransport::pipeFor(uint8_t ep, Interface& f) {
    f = ownerOf(ep); UInt8 n = 0; if (!f) return 0; (*f)->GetNumEndpoints(f, &n);
    for (UInt8 i = 1; i <= n; i++) {
        UInt8 direction, number, type, interval; UInt16 most;
        if ((*f)->GetPipeProperties(f, i, &direction, &number, &type, &most, &interval) == kIOReturnSuccess && number == (ep & 15) && (direction == kUSBIn) == bool(ep & 0x80)) return i;
    }
    return 0;
}

UsbStatus UsbTransport::submit(IsoTransfer& t) {
    if (gone_) return UsbStatus::NoDevice;
    auto b = blocks_.find(t.buffer); Interface f; UInt8 pipe = pipeFor(t.endpoint, f); if (b == blocks_.end() || !pipe) return UsbStatus::Stall;
    Block& k = b->second; const size_t n = t.packets.size();
    if (!k.frames) { void* p = nullptr; if ((*f)->LowLatencyCreateBuffer(f, &p, n * sizeof(IOUSBLowLatencyIsocFrame), kUSBLowLatencyFrameListBuffer) != kIOReturnSuccess) return UsbStatus::Stall; k.frames = static_cast<IOUSBLowLatencyIsocFrame*>(p); k.count = n; }
    for (size_t i = 0; i < n; i++) { k.frames[i].frStatus = kWaiting; k.frames[i].frReqCount = t.packets[i].requested; k.frames[i].frActCount = 0; k.frames[i].frTimeStamp = AbsoluteTime(); }
    auto* ticket = new Ticket{this, &t, ++serial_}; live_[&t] = serial_; const UInt64 ms = t.firstPacket / uint64_t(packetsPerSecond() / 1000);
    IOReturn r = t.endpoint & 0x80 ? (*f)->LowLatencyReadIsochPipeAsync(f, pipe, t.buffer, ms, UInt32(n), 1, k.frames, finished, ticket)
                                   : (*f)->LowLatencyWriteIsochPipeAsync(f, pipe, t.buffer, ms, UInt32(n), 1, k.frames, finished, ticket);
    if (r != kIOReturnSuccess) { live_.erase(&t); delete ticket; }
    return statusOf(r);
}

void UsbTransport::update(IsoTransfer& t) {
    auto b = blocks_.find(t.buffer); if (b == blocks_.end() || !b->second.frames) return;
    for (size_t i = 0; i < t.packets.size(); i++) {
        IsoPacket& p = t.packets[i]; const volatile IOUSBLowLatencyIsocFrame& f = b->second.frames[i];
        if (p.done) continue; AbsoluteTime at = const_cast<const IOUSBLowLatencyIsocFrame&>(b->second.frames[i]).frTimeStamp; uint64_t when; memcpy(&when, &at, 8);
        if (waiting(f.frStatus) || !when) break;                    // the time may be written last
        p.status = statusOf(f.frStatus); p.actual = f.frActCount; p.hostTime = nanos(at); p.done = true;
    }
}

void UsbTransport::abort(uint8_t ep) {
    for (auto i = live_.begin(); i != live_.end();) i = i->first->endpoint == ep ? live_.erase(i) : std::next(i);      // their callbacks will find no ticket holder
    Interface f; UInt8 pipe = pipeFor(ep, f); if (pipe && !gone_) (*f)->AbortPipe(f, pipe);
}

void UsbTransport::finished(void* ref, IOReturn result, void*) {
    std::unique_ptr<Ticket> k(static_cast<Ticket*>(ref)); UsbTransport* self = k->self; Guard g(self->lock);
    auto l = self->live_.find(k->transfer); if (l == self->live_.end() || l->second != k->serial) return;
    self->live_.erase(l); self->update(*k->transfer);
    for (auto& p : k->transfer->packets) if (!p.done) { p.status = UsbStatus::Stall; p.done = true; }     // over, and never filled
    auto call = k->transfer->completed; if (call) call(*k->transfer, self->gone_ ? UsbStatus::NoDevice : statusOf(result));
}

} // namespace ft
