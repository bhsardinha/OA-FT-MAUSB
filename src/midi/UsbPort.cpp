#include "UsbPort.h"
#include "../driver/Released.h"
#include "../core/ModelTable.h"
#include "../core/Usb.h"
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/IOMessage.h>
#include <IOKit/usb/IOUSBLib.h>
#include <future>
#include <mach/mach_time.h>
#include <os/log.h>
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

namespace ft { namespace midi {

static os_log_t gLog = os_log_create("com.openaudio.ftmausb", "midi");
static constexpr int kInterface = 3;                          // MIDI on every model we drive (F0002, F0121)

class UsbPort : public Port, public std::enable_shared_from_this<UsbPort> {
public:
    using Interface = IOUSBInterfaceInterface300**;
    static std::shared_ptr<UsbPort> open(io_service_t, const Model&, CFRunLoopRef);
    ~UsbPort() override {                                      // maybe inside one of our own callbacks: let that finish before its interface goes
        close(); auto f = f_; auto s = source_; auto l = loop_;
        CFRunLoopPerformBlock(l, kCFRunLoopDefaultMode, ^{ if (s) { CFRunLoopRemoveSource(l, s, kCFRunLoopDefaultMode); CFRelease(s); } (*f)->Release(f); CFRelease(l); }); CFRunLoopWakeUp(l);
    }
    void start(std::weak_ptr<Listener> l) override {
        std::lock_guard<std::mutex> g(lock_); if (closed_) return; listener_ = std::move(l);
        auto self = shared_from_this(); CFRunLoopPerformBlock(loop_, kCFRunLoopDefaultMode, ^{ self->read(); }); CFRunLoopWakeUp(loop_);
    }
    bool write(const uint8_t* p, size_t n) override {
        std::lock_guard<std::mutex> g(lock_); if (closed_) return false;
        out_.assign(p, p + n); auto* t = new Ticket{shared_from_this()};                       // the ticket keeps us alive until the callback
        IOReturn e = (*f_)->WritePipeAsync(f_, outPipe_, out_.data(), UInt32(n), wrote, t);
        if (e == kIOUSBPipeStalled) { (*f_)->ClearPipeStallBothEnds(f_, outPipe_); e = (*f_)->WritePipeAsync(f_, outPipe_, out_.data(), UInt32(n), wrote, t); }
        if (e) { delete t; os_log_error(gLog, "write: 0x%x", e); } return !e;
    }
    void stop() override { close(); }
    void close() { std::lock_guard<std::mutex> g(lock_); if (closed_) return; closed_ = true;
        if (inPipe_) (*f_)->AbortPipe(f_, inPipe_); if (outPipe_) (*f_)->AbortPipe(f_, outPipe_); (*f_)->USBInterfaceClose(f_); }      // what was under way comes back as aborted
private:
    struct Ticket { std::shared_ptr<UsbPort> port; };
    void read() {
        std::lock_guard<std::mutex> g(lock_); if (closed_) return; auto* t = new Ticket{shared_from_this()};
        // As long as macOS thinks a packet is, so that every packet of the unit ends a read: at once if shorter, by filling it if equal.
        const IOReturn e = (*f_)->ReadPipeAsync(f_, inPipe_, in_.data(), UInt32(in_.size()), got, t); if (e) { delete t; again(e); }
    }
    void again(IOReturn why) {                                 // after an error, sleep included: a little later, until the unit leaves
        os_log_error(gLog, "read: 0x%x", why); std::weak_ptr<UsbPort> w = shared_from_this();
        auto timer = CFRunLoopTimerCreateWithHandler(nullptr, CFAbsoluteTimeGetCurrent() + 0.25, 0, 0, 0, ^(CFRunLoopTimerRef) {
            auto s = w.lock(); if (!s) return; { std::lock_guard<std::mutex> g(s->lock_); if (s->closed_) return; (*s->f_)->ClearPipeStallBothEnds(s->f_, s->inPipe_); } s->read(); });
        CFRunLoopAddTimer(loop_, timer, kCFRunLoopDefaultMode); CFRelease(timer);
    }
    static void got(void* ref, IOReturn e, void* n) {
        std::unique_ptr<Ticket> t(static_cast<Ticket*>(ref)); auto& p = *t->port; const uint64_t now = mach_absolute_time();
        if (e) { std::lock_guard<std::mutex> g(p.lock_); if (!p.closed_) p.again(e); return; }
        const std::vector<uint8_t> d(p.in_.begin(), p.in_.begin() + long(std::min<size_t>(size_t(n), p.in_.size()))); p.read();         // listening again before anything else
        if (auto l = p.listener()) l->received(d.data(), d.size(), now);
    }
    static void wrote(void* ref, IOReturn e, void*) {
        std::unique_ptr<Ticket> t(static_cast<Ticket*>(ref)); auto& p = *t->port;
        if (e) { os_log_error(gLog, "written: 0x%x", e); std::lock_guard<std::mutex> g(p.lock_); if (!p.closed_) (*p.f_)->ClearPipeStallBothEnds(p.f_, p.outPipe_); }
        if (auto l = p.listener()) l->written(!e);
    }
    std::shared_ptr<Listener> listener() { std::lock_guard<std::mutex> g(lock_); return closed_ ? nullptr : listener_.lock(); }

    std::mutex lock_; Interface f_ = nullptr; CFRunLoopRef loop_ = nullptr; CFRunLoopSourceRef source_ = nullptr; UInt8 inPipe_ = 0, outPipe_ = 0;
    std::vector<uint8_t> in_, out_; std::weak_ptr<Listener> listener_; bool closed_ = false;
};

std::shared_ptr<UsbPort> UsbPort::open(io_service_t s, const Model& m, CFRunLoopRef loop) {
    IOCFPlugInInterface** p = nullptr; SInt32 score = 0; void* o = nullptr;
    if (IOCreatePlugInInterfaceForService(s, kIOUSBInterfaceUserClientTypeID, kIOCFPlugInInterfaceID, &p, &score) != KERN_SUCCESS || !p) return nullptr;
    (*p)->QueryInterface(p, CFUUIDGetUUIDBytes(kIOUSBInterfaceInterfaceID300), &o); (*p)->Release(p); auto f = static_cast<Interface>(o); if (!f) return nullptr;
    UInt8 cls = 0, sub = 0, n = 0; (*f)->GetInterfaceClass(f, &cls); (*f)->GetInterfaceSubClass(f, &sub);
    const IOReturn e = cls == 1 && sub == 3 ? (*f)->USBInterfaceOpen(f) : kIOReturnUnsupported;
    if (e) { os_log(gLog, "%{public}s: MIDI port not taken, 0x%x%{public}s", m.name, e, e == kIOReturnExclusiveAccess ? " (in use by another driver)" : ""); (*f)->Release(f); return nullptr; }
    auto u = std::make_shared<UsbPort>(); u->f_ = f; u->loop_ = CFRunLoopRef(CFRetain(loop)); u->product = m.productId; u->name = m.name; UInt32 where = 0; (*f)->GetLocationID(f, &where); u->location = where;
    (*f)->GetNumEndpoints(f, &n); size_t most = 0;
    for (UInt8 i = 1; i <= n; i++) {
        UInt8 direction, number, type, interval; UInt16 size;
        if ((*f)->GetPipeProperties(f, i, &direction, &number, &type, &size, &interval) != kIOReturnSuccess || type != kUSBBulk) continue;
        if (direction == kUSBIn) { u->inPipe_ = i; most = size; } else if (direction == kUSBOut) u->outPipe_ = i;
    }
    if (!u->inPipe_ || !u->outPipe_ || !most || (*f)->CreateInterfaceAsyncEventSource(f, &u->source_) != kIOReturnSuccess) { os_log_error(gLog, "%{public}s: unexpected MIDI interface", m.name); return nullptr; }
    u->in_.resize(most); CFRunLoopAddSource(loop, u->source_, kCFRunLoopDefaultMode);
    os_log(gLog, "%{public}s: MIDI port taken; macOS packet %zu, ours %d", m.name, most, int(m.midiPacket)); return u;
}

void UsbWatch::start(Arrive a, Leave l) {
    if (thread_.joinable()) return;
    arrive_ = std::move(a); leave_ = std::move(l); std::promise<void> ready; auto looked = ready.get_future();
    thread_ = std::thread([this, &ready] {
        pthread_setname_np("OA FT MAUSB MIDI"); thread_precedence_policy_data_t up = {40}; thread_policy_set(mach_thread_self(), THREAD_PRECEDENCE_POLICY, thread_policy_t(&up), THREAD_PRECEDENCE_POLICY_COUNT);
        loop_ = CFRunLoopGetCurrent(); notes_ = IONotificationPortCreate(kIOMasterPortDefault); CFRunLoopAddSource(loop_, IONotificationPortGetRunLoopSource(notes_), kCFRunLoopDefaultMode);
        size_t count = 0; const Model* t = modelTable(count); CFBundleRef b = CFBundleGetBundleWithIdentifier(CFSTR("com.openaudio.ftmausb.midi"));
        for (size_t i = 0; i < count; i++) if (released(b, t[i]) && t[i].midiPacket && t[i].isPlain()) {
            CFMutableDictionaryRef d = IOServiceMatching("IOUSBHostDevice"); io_iterator_t it = 0;
            for (auto& k : std::initializer_list<std::pair<CFStringRef, int>>{{CFSTR(kUSBVendorID), kVendorId}, {CFSTR(kUSBProductID), t[i].productId}}) { auto v = CFNumberCreate(nullptr, kCFNumberIntType, &k.second); CFDictionarySetValue(d, k.first, v); CFRelease(v); }
            if (IOServiceAddMatchingNotification(notes_, kIOFirstMatchNotification, d, deviceMatched, this, &it) == KERN_SUCCESS) { iterators_.push_back(it); takeDevice(it); }
        }
        for (size_t i = 0; i < count; i++) if (released(b, t[i]) && t[i].midiPacket && !t[i].isPlain()) {
            CFMutableDictionaryRef d = IOServiceMatching(kIOUSBInterfaceClassName); io_iterator_t it = 0;                       // the keys M-Audio's kext matches this interface by
            for (auto& k : std::initializer_list<std::pair<CFStringRef, int>>{{CFSTR(kUSBVendorID), kVendorId}, {CFSTR(kUSBProductID), t[i].productId}, {CFSTR(kUSBConfigurationValue), 1}, {CFSTR(kUSBInterfaceNumber), kInterface}}) {
                auto v = CFNumberCreate(nullptr, kCFNumberIntType, &k.second); CFDictionarySetValue(d, k.first, v); CFRelease(v);
            }
            if (IOServiceAddMatchingNotification(notes_, kIOFirstMatchNotification, d, matched, this, &it) == KERN_SUCCESS) { iterators_.push_back(it); take(it); }
        }
        ready.set_value(); CFRunLoopRun();
    });
    looked.wait();
}

void UsbWatch::matched(void* self, io_iterator_t it) { static_cast<UsbWatch*>(self)->take(it); }

void UsbWatch::take(io_iterator_t it) {
    while (io_service_t s = IOIteratorNext(it)) {
        int pid = 0; if (auto v = CFNumberRef(IORegistryEntrySearchCFProperty(s, kIOServicePlane, CFSTR(kUSBProductID), nullptr, kIORegistryIterateRecursively | kIORegistryIterateParents))) { CFNumberGetValue(v, kCFNumberIntType, &pid); CFRelease(v); }
        const Model* m = findModel(uint16_t(pid)); uint64_t id = 0; IORegistryEntryGetRegistryEntryID(s, &id);
        if (auto p = m && m->midiPacket && !ports_.count(id) ? UsbPort::open(s, *m, loop_) : nullptr) {
            adopt(s, p);
        }
        IOObjectRelease(s);
    }
}

void UsbWatch::adopt(io_service_t s, const std::shared_ptr<UsbPort>& p) {
    uint64_t id = 0; IORegistryEntryGetRegistryEntryID(s, &id); Watched w; w.port = p; IOServiceAddInterestNotification(notes_, s, kIOGeneralInterest, changed, this, &w.note); ports_[id] = w; arrive_(p);
}

void UsbWatch::deviceMatched(void* self, io_iterator_t it) { static_cast<UsbWatch*>(self)->takeDevice(it); }
void UsbWatch::takeDevice(io_iterator_t it) { while (io_service_t s = IOIteratorNext(it)) { uint64_t id = 0; IORegistryEntryGetRegistryEntryID(s, &id); IOObjectRelease(s); look(id, 100); } }

void UsbWatch::look(uint64_t device, int triesLeft) {
    io_service_t s = IOServiceGetMatchingService(kIOMasterPortDefault, IORegistryEntryIDMatching(device)); if (!s) return;                                  // reset again: the next arrival looks
    auto number = [&](CFStringRef k) { int v = 0; if (auto n = CFNumberRef(IORegistryEntryCreateCFProperty(s, k, nullptr, 0))) { CFNumberGetValue(n, kCFNumberIntType, &v); CFRelease(n); } return v; };
    const Model* m = findModel(uint16_t(number(CFSTR("idProduct")))); bool found = false;
    if (m && number(CFSTR("kUSBCurrentConfiguration")) == m->plain.configuration) {
        IOCFPlugInInterface** p = nullptr; SInt32 score = 0; void* o = nullptr;
        if (IOCreatePlugInInterfaceForService(s, kIOUSBDeviceUserClientTypeID, kIOCFPlugInInterfaceID, &p, &score) == KERN_SUCCESS && p) { (*p)->QueryInterface(p, CFUUIDGetUUIDBytes(kIOUSBDeviceInterfaceID300), &o); (*p)->Release(p); }
        if (auto d = static_cast<IOUSBDeviceInterface300**>(o)) {
            IOUSBFindInterfaceRequest want = {1, 3, kIOUSBFindInterfaceDontCare, kIOUSBFindInterfaceDontCare}; io_iterator_t it = 0; (*d)->CreateInterfaceIterator(d, &want, &it);
            while (io_service_t f = it ? IOIteratorNext(it) : 0) { if (!found) if (auto port = UsbPort::open(f, *m, loop_)) { found = true; adopt(f, port); } IOObjectRelease(f); }
            if (it) IOObjectRelease(it); (*d)->Release(d);
        }
    }
    IOObjectRelease(s); if (found || !m || triesLeft <= 0) return;
    auto timer = CFRunLoopTimerCreateWithHandler(nullptr, CFAbsoluteTimeGetCurrent() + 0.1, 0, 0, 0, ^(CFRunLoopTimerRef) { look(device, triesLeft - 1); }); CFRunLoopAddTimer(loop_, timer, kCFRunLoopDefaultMode); CFRelease(timer);
}

void UsbWatch::changed(void* ref, io_service_t s, natural_t type, void*) {
    if (type != kIOMessageServiceIsTerminated) return;
    auto* self = static_cast<UsbWatch*>(ref); uint64_t id = 0; IORegistryEntryGetRegistryEntryID(s, &id); auto i = self->ports_.find(id); if (i == self->ports_.end()) return;
    auto w = i->second; self->ports_.erase(i); IOObjectRelease(w.note); w.port->stop(); self->leave_(w.port);
}

void UsbWatch::stop() {
    if (!thread_.joinable()) return;
    CFRunLoopPerformBlock(loop_, kCFRunLoopDefaultMode, ^{
        for (auto& p : ports_) { p.second.port->stop(); IOObjectRelease(p.second.note); } ports_.clear();
        for (auto i : iterators_) IOObjectRelease(i); iterators_.clear(); IONotificationPortDestroy(notes_); notes_ = nullptr; CFRunLoopStop(CFRunLoopGetCurrent());
    });
    CFRunLoopWakeUp(loop_); thread_.join(); loop_ = nullptr;
}

}} // namespace ft::midi
