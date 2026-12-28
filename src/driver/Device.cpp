#include "Device.h"
#include "Time.h"
#include <algorithm>
#include <cstring>
#include <unistd.h>

namespace ft {

Device::Device(std::unique_ptr<Transport> t, std::string uid, std::string name) : usb_(std::move(t)), uid_(std::move(uid)), name_(std::move(name)) {
    unit_.reset(new Unit(*usb_, *findModel(usb_->productId()))); unit_->followRate = false; mix_ = unit_->mix();
    scenes_ = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    queue_ = dispatch_queue_create("com.openaudio.ftmausb.device", DISPATCH_QUEUE_SERIAL);
}

Device::~Device() {
    if (timer_) { dispatch_source_cancel(timer_); }
    *alive_ = false;                                                        // a delayed save still queued finds this and does nothing
    dispatch_sync(queue_, ^{ if (saving_) { saving_ = false; saveNow(); } unit_->detach(); });   // a change just before unplugging is kept
    if (timer_) dispatch_release(timer_);
    CFRelease(scenes_);
    dispatch_release(queue_);
}

void Device::open(Events e) {
    events_ = std::move(e);
    if (events_.load) {                                                     // this unit's mix, scenes and settings from last time (plan M6)
        CFStringRef key = CFStringCreateWithFormat(nullptr, nullptr, CFSTR("unit %s"), uid_.c_str()); CFPropertyListRef p = events_.load(key); CFRelease(key);
        if (p && CFGetTypeID(p) == CFDictionaryGetTypeID()) {                // state another model saved under this uid is not ours
            auto saved = CFDictionaryGetValue(CFDictionaryRef(p), CFSTR("model")); CFStringRef ours = CFStringCreateWithCString(nullptr, model().id, kCFStringEncodingUTF8);
            if (saved && (CFGetTypeID(saved) != CFStringGetTypeID() || CFStringCompare(CFStringRef(saved), ours, 0) != kCFCompareEqualTo)) { CFRelease(p); p = nullptr; }
            CFRelease(ours);
        }
        if (p && CFGetTypeID(p) == CFDictionaryGetTypeID()) {
            Guard g(state_); auto d = CFDictionaryRef(p);
            if (auto m = CFDictionaryGetValue(d, CFSTR("mix"))) readPlist(CFDictionaryRef(m), mix_);
            if (auto s = CFDictionaryGetValue(d, CFSTR("settings"))) readPlist(CFDictionaryRef(s), settings_);
            if (auto s = CFDictionaryGetValue(d, CFSTR("scenes")); s && CFGetTypeID(s) == CFDictionaryGetTypeID()) { CFRelease(scenes_); scenes_ = CFDictionaryCreateMutableCopy(nullptr, 0, CFDictionaryRef(s)); }
        }
        if (!p) { if (model().hasMixer()) addFactoryScenes(); store(); }                             // a unit seen for the first time starts with them
        if (p) CFRelease(p);
    }
    if (model().isPlain()) { StreamMode m; { Guard g(state_); m = settings_.mode; alone_ = settings_.alone; } unit_->setMode(m); external_ = unit_->externalClock(); }
    Mix start = mix(); FrontPanel front; { Guard g(state_); front = settings_.front; }
    dispatch_async(queue_, ^{ unit_->setFrontPanel(front); unit_->setMix(start); unit_->attach(rate_, false); opened_ = true; });
    timer_ = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, queue_);
    dispatch_source_set_timer(timer_, dispatch_time(DISPATCH_TIME_NOW, 0), NSEC_PER_MSEC * 80, NSEC_PER_MSEC * 8);
    dispatch_source_set_event_handler(timer_, ^{ poll(); });
    dispatch_resume(timer_);
}

void Device::poll() {
    if (!opened_) return;
    if (quietUntil_ && mach_absolute_time() > quietUntil_) { quietUntil_ = 0; if (clients_ > 0) unit_->startStream(); }      // the restart never came: play on
    if (tick_++ % 12 && !model().isPlain() && mach_absolute_time() > metersWanted_) return;         // a plain unit is not asked anything: looking is free, and finds a slip sooner. The others at M-Audio's pace: 12 a second while a panel reads the meters, else one (F0120, F0072)
    const auto s = unit_->poll(); { Guard g(state_); status_ = s; }
    // s.external too: external_ changes before the unit is told (changeClock), and until then the rate read is its own clock's, not the S/PDIF one's
    if (s.reachable && external_ && s.external && s.unitRate != rate_ && s.unitRate != asked_) { asked_ = s.unitRate; if (events_.wantsRate) events_.wantsRate(s.unitRate); }
}

bool Device::startIO() {
    if (quietUntil_) return false;
    if (clients_++ > 0) return true;
    { Guard g(usb_->lock); lastMach_ = 0; }
    __block bool ok = false;
    dispatch_sync(queue_, ^{ ok = unit_->startStream() == UsbStatus::Ok; });
    double s; uint64_t m, seed;
    for (int i = 0; ok && i < 250; i++) { if (zeroTimestamp(s, m, seed)) return true; usleep(2000); }
    clients_--; dispatch_sync(queue_, ^{ unit_->stopStream(); }); return false;
}

void Device::stopIO() { if (clients_ > 0 && --clients_ == 0) dispatch_sync(queue_, ^{ unit_->stopStream(); }); }

// Before the installer or the uninstaller restarts the sound system: on macOS 10.13 the whole Mac panics when coreaudiod is killed with packets still queued (R41). Returns once nothing is on its way.
void Device::quiet() { dispatch_sync(queue_, ^{ quietUntil_ = mach_absolute_time() + uint64_t(nanosToMach(10e9)); unit_->stopStream(); }); }

void Device::changeRate(uint32_t r) { dispatch_sync(queue_, ^{ if (unit_->setRate(r) == UsbStatus::Ok) rate_ = r; asked_ = 0; }); }

void Device::changeMode(const StreamMode& m, uint32_t r) {
    dispatch_sync(queue_, ^{
        if (unit_->setMode(m) != UsbStatus::Ok) return; if (r && r != unit_->rate()) unit_->setRate(r);
        rate_ = unit_->rate(); external_ = unit_->externalClock(); asked_ = 0;
    });
    if (events_.clockChanged) events_.clockChanged();
}

bool Device::offers(uint32_t r) const {
    const Model& m = model(); if (!m.isPlain()) return r <= m.maxRate();
    return m.mode.fits(r) && (!external_ || r == rate_);
}

void Device::changeClock(bool e) {
    if (e && model().clockSelect == ClockSelect::None) return;
    external_ = e;
    dispatch_async(queue_, ^{ unit_->setExternalClock(e); asked_ = 0; if (events_.clockChanged) events_.clockChanged(); });
}

void Device::refresh() { dispatch_async(queue_, ^{ if (opened_) unit_->attach(rate_, clients_ > 0); }); }

bool Device::zeroTimestamp(double& sample, uint64_t& mach, uint64_t& seed) {
    Guard g(usb_->lock); Engine* e = unit_->engine(); double s, h;
    if (e) e->service();
    if (e && e->zeroTimestamp(s, h)) { lastSample_ = s; lastMach_ = nanosToMach(h); lastSeed_ = unit_->timeline(); }
    else if (!lastMach_) return false;                   // while a stream restarts, the last timestamp stands
    sample = lastSample_; mach = lastMach_; seed = lastSeed_; return true;
}

static constexpr double kMostWait = 1.5e6, kWaitShare = 0.4;      // nanoseconds, and part of the program's buffer. Seen on the Fast Track Pro: 0.31 to 0.84 ms, 10 times in 50 s at 256 samples

void Device::read(double t, uint32_t n, float* out) {
    // Outside the kernel macOS now and then shows packets that have arrived up to 5 ms late (docs/re/notes/R38-latency.md): wait a moment for them, without the lock, rather than
    // give silence. Not for sound that is far away: a unit that left, or a timeline just started.
    auto lacks = [&] { Guard g(usb_->lock); Engine* e = unit_->engine(); return e ? e->missing(int64_t(t) + n) : 0; };
    if (int64_t m = lacks(); m > 0 && m < rate_ / 100) {
        const uint64_t began = mach_absolute_time(), until = began + nanosToMach(std::min(kMostWait, kWaitShare * 1e9 * n / rate_)); waitBy = int(m);
        do mach_wait_until(mach_absolute_time() + nanosToMach(5e4)); while (lacks() > 0 && mach_absolute_time() < until);
        waitTook = int(machToNanos(mach_absolute_time() - began) / 1000); waits++;
    }
    Guard g(usb_->lock); Engine* e = unit_->engine();
    if (e && e->inputs() == model().streamInputs()) { const auto was = e->counters().lateReads; e->read(int64_t(t), int(n), out); if (e->counters().lateReads != was) lateAge = int((machToNanos(mach_absolute_time()) - double(e->counters().newest)) / 1000); } else memset(out, 0, size_t(n) * size_t(model().streamInputs()) * sizeof(float));
    const int alone = alone_, ch = model().streamInputs(); if (alone && model().mode.in[0]) for (uint32_t f = 0; f < n; f++, out += ch) out[2 - alone] = out[alone - 1];
}

void Device::write(double t, uint32_t n, const float* in) { Guard g(usb_->lock); if (Engine* e = unit_->engine()) e->write(int64_t(t), int(n), in); }

void Device::writeEncoded(double t, uint32_t n, const int16_t* in) {
    float f[512]; for (uint32_t at = 0; at < n;) { const uint32_t k = std::min<uint32_t>(n - at, 256); for (uint32_t i = 0; i < 2 * k; i++) f[i] = in[2 * at + i] / 32768.f; write(t + at, k, f); at += k; }
}

Engine::Counters Device::counters() { Guard g(usb_->lock); Engine* e = unit_->engine(); return e ? e->counters() : Engine::Counters(); }

// ---- mix, scenes, settings

void Device::setMix(const Mix& x) {
    Mix m = x, was; m.clamp(model()); { Guard g(state_); if (m == mix_) return; was = mix_; mix_ = m; }   // macOS sets every volume again after a rate change (T1)
    dispatch_async(queue_, ^{ unit_->setMix(m); }); store();
    if (events_.mixChanged) events_.mixChanged(was, m);
}

// Saves 1 s after the last change (one save for a burst). The delayed block holds `alive`, not the device: if the unit went
// away meanwhile it does nothing, and the destructor has already written the pending save.
void Device::store() {
    auto alive = alive_;
    dispatch_async(queue_, ^{
        if (!*alive || saving_ || !events_.save) return; saving_ = true;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), queue_, ^{ if (!*alive || !saving_) return; saving_ = false; saveNow(); });
    });
}
void Device::saveNow() {                                                    // on queue_
    if (!events_.save) return;
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    { Guard g(state_); CFDictionaryRef m = copyPlist(mix_), s = copyPlist(settings_); CFDictionarySetValue(d, CFSTR("mix"), m); CFDictionarySetValue(d, CFSTR("settings"), s); CFDictionarySetValue(d, CFSTR("scenes"), scenes_); CFRelease(m); CFRelease(s); }
    CFStringRef id = CFStringCreateWithCString(nullptr, model().id, kCFStringEncodingUTF8); CFDictionarySetValue(d, CFSTR("model"), id); CFRelease(id);
    CFStringRef key = CFStringCreateWithFormat(nullptr, nullptr, CFSTR("unit %s"), uid_.c_str()); events_.save(key, d); CFRelease(key); CFRelease(d);
}

CFArrayRef Device::copySceneNames() const {
    Guard g(state_); CFIndex n = CFDictionaryGetCount(scenes_); std::vector<const void*> k((size_t(n))); CFDictionaryGetKeysAndValues(scenes_, k.data(), nullptr);
    CFMutableArrayRef a = CFArrayCreateMutable(nullptr, n, &kCFTypeArrayCallBacks); for (auto x : k) CFArrayAppendValue(a, x);
    CFArraySortValues(a, CFRangeMake(0, n), CFComparatorFunction(CFStringCompare), nullptr); return a;
}

// The factory scenes (Mix::factoryScenes), built from the model's defaults. Stored without names, so recalling one keeps the
// names given to channels and outputs. Same names are replaced.
void Device::addFactoryScenes() {
    for (auto& [name, what] : Mix::factoryScenes()) {
        Mix x = Mix::defaults(model()); x.setup(model(), what); x.clamp(model());
        CFDictionaryRef plain = copyPlist(x); auto m = CFMutableDictionaryRef(CFPropertyListCreateDeepCopy(nullptr, plain, kCFPropertyListMutableContainers)); CFRelease(plain);
        if (auto mixes = CFArrayRef(CFDictionaryGetValue(m, CFSTR("mixes")))) for (CFIndex i = 0; i < CFArrayGetCount(mixes); i++) {
            auto o = CFMutableDictionaryRef(CFArrayGetValueAtIndex(mixes, i)); CFDictionaryRemoveValue(o, CFSTR("name"));
            if (auto src = CFArrayRef(CFDictionaryGetValue(o, CFSTR("sources")))) for (CFIndex k = 0; k < CFArrayGetCount(src); k++) CFDictionaryRemoveValue(CFMutableDictionaryRef(CFArrayGetValueAtIndex(src, k)), CFSTR("name"));
        }
        CFStringRef n = CFStringCreateWithCString(nullptr, name.c_str(), kCFStringEncodingUTF8);
        { Guard g(state_); CFDictionarySetValue(scenes_, n, m); } CFRelease(n); CFRelease(m);
    }
}

CFDictionaryRef Device::copyScenes() const { Guard g(state_); return CFDictionaryCreateCopy(nullptr, scenes_); }

bool Device::scene(CFDictionaryRef c) {
    if (!c || CFGetTypeID(c) != CFDictionaryGetTypeID()) return false;
    auto name = [&](CFStringRef k) { auto v = CFDictionaryGetValue(c, k); return v && CFGetTypeID(v) == CFStringGetTypeID() && CFStringGetLength(CFStringRef(v)) ? CFStringRef(v) : nullptr; };
    if (auto n = name(CFSTR("save"))) { { Guard g(state_); CFDictionaryRef m = copyPlist(mix_); CFDictionarySetValue(scenes_, n, m); CFRelease(m); } store(); return true; }
    if (auto n = name(CFSTR("delete"))) { { Guard g(state_); CFDictionaryRemoveValue(scenes_, n); } store(); return true; }
    if (auto n = name(CFSTR("rename"))) {
        auto to = name(CFSTR("to")); if (!to) return false;
        { Guard g(state_); auto m = CFDictionaryGetValue(scenes_, n); if (!m || CFDictionaryContainsKey(scenes_, to)) return false;
          CFRetain(m); CFDictionaryRemoveValue(scenes_, n); CFDictionarySetValue(scenes_, to, m); CFRelease(m); }
        store(); return true;
    }
    if (CFDictionaryGetValue(c, CFSTR("factory")) == kCFBooleanTrue) { addFactoryScenes(); store(); return true; }
    if (auto v = CFDictionaryGetValue(c, CFSTR("import")); v && CFGetTypeID(v) == CFDictionaryGetTypeID()) {   // adds, replacing same names
        const CFIndex n = CFDictionaryGetCount(CFDictionaryRef(v)); std::vector<const void*> k((size_t(n))), m((size_t(n)));
        CFDictionaryGetKeysAndValues(CFDictionaryRef(v), k.data(), m.data()); int taken = 0;
        { Guard g(state_);
          for (CFIndex i = 0; i < n; i++)
              if (CFGetTypeID(k[size_t(i)]) == CFStringGetTypeID() && CFStringGetLength(CFStringRef(k[size_t(i)])) && CFGetTypeID(m[size_t(i)]) == CFDictionaryGetTypeID()) { CFDictionarySetValue(scenes_, k[size_t(i)], m[size_t(i)]); taken++; } }
        if (taken) store(); return taken > 0;
    }
    if (auto n = name(CFSTR("recall"))) {
        Mix x = mix(); { Guard g(state_); auto m = CFDictionaryGetValue(scenes_, n); if (!m) return false; readPlist(CFDictionaryRef(m), x); }
        setMix(x); return true;
    }
    return false;
}

void Device::setSettings(CFDictionaryRef d) {
    FrontPanel f; StreamMode was, now; { Guard g(state_); was = settings_.mode; readPlist(d, settings_); f = settings_.front; now = settings_.mode; alone_ = settings_.alone; }
    if (model().isPlain() && !(was == now) && events_.wantsMode) events_.wantsMode(now);
    dispatch_async(queue_, ^{ unit_->setFrontPanel(f); }); store(); if (events_.settingsChanged) events_.settingsChanged();
}

uint32_t Device::marginFrames(bool input) const {
    double ms; { Guard g(state_); ms = settings_.marginMs; }
    const auto& l = model().latencyAt(rate_); return ms > 0 ? uint32_t(ms * rate_ / 1000 + 0.5) : input ? l.marginIn : l.marginOut;
}

static CFNumberRef number(double v) { return CFNumberCreate(nullptr, kCFNumberDoubleType, &v); }
static void put(CFMutableDictionaryRef d, CFStringRef k, CFTypeRef v) { CFDictionarySetValue(d, k, v); CFRelease(v); }
static CFArrayRef numbers(const std::vector<float>& v) { CFMutableArrayRef a = CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks); for (float x : v) { CFNumberRef n = number(x); CFArrayAppendValue(a, n); CFRelease(n); } return a; }
static CFMutableDictionaryRef dict() { return CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks); }
static CFStringRef text(const std::string& s) { return CFStringCreateWithCString(nullptr, s.c_str(), kCFStringEncodingUTF8); }

CFDictionaryRef Device::copyMeters() {
    metersWanted_ = mach_absolute_time() + nanosToMach(1e9);
    Unit::Status s; { Guard g(state_); s = status_; }
    auto d = dict(); put(d, CFSTR("inputs"), numbers(s.inputs)); put(d, CFSTR("daw"), numbers(s.daw)); put(d, CFSTR("outputs"), numbers(s.outputs)); put(d, CFSTR("fxReturn"), numbers(s.fxReturn));
    put(d, CFSTR("locked"), number(s.locked)); put(d, CFSTR("external"), number(s.external)); put(d, CFSTR("rate"), number(s.external && s.unitRate ? double(s.unitRate) : double(rate_))); put(d, CFSTR("reachable"), number(s.reachable));
    put(d, CFSTR("power"), number(int(s.power))); put(d, CFSTR("inputsOff"), number(s.inputsOff)); put(d, CFSTR("dawOff"), number(s.dawOff)); put(d, CFSTR("outputsOff"), number(s.outputsOff));
    return d;
}

CFDictionaryRef Device::copyInfo() const {
    const Model& m = model(); auto d = dict();
    put(d, CFSTR("model"), text(m.id)); put(d, CFSTR("name"), text(m.name)); put(d, CFSTR("uid"), text(uid_));
    put(d, CFSTR("firmware"), number(usb_->bcdDevice())); put(d, CFSTR("firmwareKnown"), number(usb_->bcdDevice() == m.bcdDevice));
    put(d, CFSTR("inputs"), number(m.hardwareInputs)); put(d, CFSTR("dawChannels"), number(m.dawChannels)); put(d, CFSTR("mixes"), number(m.mixerOutputs / 2));
    put(d, CFSTR("firstDaw"), number(m.sourceOfDaw(0))); put(d, CFSTR("firstInput"), number(m.sourceOfHardware(0)));
    put(d, CFSTR("returnsPerMix"), number(m.returnsUnit ? 0 : 1)); put(d, CFSTR("returnMixes"), number(m.returnsUnit ? 2 : m.mixerOutputs / 2));
    put(d, CFSTR("usb1"), number(m.usb1)); put(d, CFSTR("maxRate"), number(m.maxRate())); put(d, CFSTR("spdifClock"), number(m.clockSelect != ClockSelect::None));
    put(d, CFSTR("plain"), number(m.isPlain())); put(d, CFSTR("streamIn"), number(m.streamInputs())); put(d, CFSTR("streamOut"), number(m.streamOutputs()));      // what macOS shows now
    put(d, CFSTR("maxBoost"), number(Mix::kMaxBoost)); 
    return d;
}

CFDictionaryRef Device::copyDiagnostics() {
    auto c = counters(); auto d = dict();
    put(d, CFSTR("gaps"), number(c.gaps)); put(d, CFSTR("clipped"), number(c.clipped)); put(d, CFSTR("lateWrites"), number(c.lateWrites)); put(d, CFSTR("lateReads"), number(c.lateReads)); put(d, CFSTR("lateBy"), number(c.lateBy)); put(d, CFSTR("lateAge"), number(lateAge.load())); put(d, CFSTR("waits"), number(waits.load())); put(d, CFSTR("waitBy"), number(waitBy.load())); put(d, CFSTR("waitTook"), number(waitTook.load()));
    put(d, CFSTR("restarts"), number(c.restarts)); put(d, CFSTR("corrections"), number(c.corrections)); put(d, CFSTR("rate"), number(rate_)); put(d, CFSTR("running"), number(clients_ > 0));
    return d;
}

} // namespace ft
