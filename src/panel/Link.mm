#include "Link.h"
#include <CoreAudio/AudioHardware.h>
#include <CoreAudio/AudioServerPlugIn.h>
#include <dispatch/dispatch.h>
#include <algorithm>
#include <cstring>
#include <mutex>
#include <unistd.h>

namespace ft {

static AudioObjectPropertyAddress at(UInt32 s, UInt32 scope = kAudioObjectPropertyScopeGlobal) { return {s, scope, kAudioObjectPropertyElementMain}; }
static constexpr UInt32 kInternal = 'int ', kSpdif = 'spdf';

// ---- the installed driver, through CoreAudio

namespace {
class CoreAudioLink : public Link {
public:
    CoreAudioLink() {
        auto a = at(kAudioHardwarePropertyDevices);
        AudioObjectAddPropertyListenerBlock(kAudioObjectSystemObject, &a, dispatch_get_main_queue(), ^(UInt32, const AudioObjectPropertyAddress*) { watch(); if (unitsChanged) unitsChanged(); });
        auto r = at(kAudioHardwarePropertyServiceRestarted);                  // coreaudiod came back: every listener is gone
        AudioObjectAddPropertyListenerBlock(kAudioObjectSystemObject, &r, dispatch_get_main_queue(), ^(UInt32, const AudioObjectPropertyAddress*) { watched_.clear(); watch(); if (unitsChanged) unitsChanged(); });
        watch();
    }
    std::vector<UnitRef> units() override {
        std::vector<UnitRef> r; auto a = at(kAudioHardwarePropertyDevices); UInt32 n = 0; AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &a, 0, nullptr, &n);
        std::vector<AudioObjectID> ids(n / 4); if (n && AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &n, ids.data())) return r;
        for (auto id : ids) { auto i = at(kInfoSel); if (!AudioObjectHasProperty(id, &i)) continue; r.push_back({id, text(id, kAudioDevicePropertyDeviceUID), text(id, kAudioObjectPropertyName)}); }
        return r;
    }
    CFPropertyListRef copy(uint32_t u, uint32_t s) override { auto a = at(s); CFPropertyListRef p = nullptr; UInt32 n = sizeof p; return AudioObjectGetPropertyData(u, &a, 0, nullptr, &n, &p) ? nullptr : p; }
    bool set(uint32_t u, uint32_t s, CFPropertyListRef p) override { auto a = at(s); return !AudioObjectSetPropertyData(u, &a, 0, nullptr, sizeof p, &p); }
    double rate(uint32_t u) override { auto a = at(kAudioDevicePropertyNominalSampleRate); Float64 r = 0; UInt32 n = 8; AudioObjectGetPropertyData(u, &a, 0, nullptr, &n, &r); return r; }
    bool setRate(uint32_t u, double r) override { auto a = at(kAudioDevicePropertyNominalSampleRate); Float64 v = r; return !AudioObjectSetPropertyData(u, &a, 0, nullptr, 8, &v); }
    // The clock source is a selector control of the device (CoreAudio gives it its own object id).
    AudioObjectID clock(uint32_t u) {
        auto a = at(kAudioObjectPropertyControlList); UInt32 n = 0; AudioObjectGetPropertyDataSize(u, &a, 0, nullptr, &n); std::vector<AudioObjectID> c(n / 4);
        if (n) AudioObjectGetPropertyData(u, &a, 0, nullptr, &n, c.data());
        for (auto id : c) { auto k = at(kAudioObjectPropertyClass); AudioClassID cls = 0; UInt32 m = 4; if (!AudioObjectGetPropertyData(id, &k, 0, nullptr, &m, &cls) && cls == kAudioClockSourceControlClassID) return id; }
        return 0;
    }
    bool external(uint32_t u) override { auto a = at(kAudioSelectorControlPropertyCurrentItem); UInt32 v = 0, n = 4; AudioObjectID c = clock(u); return c && !AudioObjectGetPropertyData(c, &a, 0, nullptr, &n, &v) && v == kSpdif; }
    bool setExternal(uint32_t u, bool e) override { auto a = at(kAudioSelectorControlPropertyCurrentItem); UInt32 v = e ? kSpdif : kInternal; AudioObjectID c = clock(u); return c && !AudioObjectSetPropertyData(c, &a, 0, nullptr, 4, &v); }
    CFDictionaryRef copyAggregate() override { auto a = at(kAudioAggregateDevicePropertyComposition); CFDictionaryRef d = nullptr; UInt32 n = sizeof d; AudioObjectID g = aggregate(); return g && !AudioObjectGetPropertyData(g, &a, 0, nullptr, &n, &d) ? d : nullptr; }
    // Its settings count only when it is made, so a change makes it anew; if it was the default device, it is again.
    bool setAggregate(CFDictionaryRef d) override {
        const UInt32 defaults[] = {kAudioHardwarePropertyDefaultInputDevice, kAudioHardwarePropertyDefaultOutputDevice, kAudioHardwarePropertyDefaultSystemOutputDevice}; bool was[3] = {};
        if (AudioObjectID old = aggregate()) {
            for (int i = 0; i < 3; i++) { auto a = at(defaults[i]); AudioObjectID v = 0; UInt32 n = 4; was[i] = !AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &n, &v) && v == old; }
            if (AudioHardwareDestroyAggregateDevice(old)) return false; for (int k = 0; k < 150 && aggregate(); k++) usleep(20000); if (aggregate()) return false;
        }
        if (!d) return true; AudioObjectID made = 0; if (AudioHardwareCreateAggregateDevice(d, &made)) return false;
        for (int k = 0; k < 150 && !aggregate(); k++) usleep(20000);
        for (int i = 0; i < 3; i++) if (was[i]) { auto a = at(defaults[i]); AudioObjectSetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, 4, &made); }
        return aggregate() != 0;
    }
    std::string driverPath() const override { return "/Library/Audio/Plug-Ins/HAL/OA FT MAUSB.driver"; }
    std::string describe() const override { return "CoreAudio"; }
private:
    std::vector<AudioObjectID> watched_;
    AudioObjectID aggregate() {
        auto a = at(kAudioHardwarePropertyDevices); UInt32 n = 0; AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &a, 0, nullptr, &n); std::vector<AudioObjectID> ids(n / 4);
        if (n && AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &n, ids.data())) return 0;
        for (auto id : ids) if (text(id, kAudioDevicePropertyDeviceUID) == kCombinedUid) return id; return 0;
    }
    static std::string text(AudioObjectID id, UInt32 s) { auto a = at(s); CFStringRef v = nullptr; UInt32 n = sizeof v; char c[256] = ""; if (!AudioObjectGetPropertyData(id, &a, 0, nullptr, &n, &v) && v) { CFStringGetCString(v, c, sizeof c, kCFStringEncodingUTF8); CFRelease(v); } return c; }
    void watch() {
        const auto now = units();                                              // forget the units that left: macOS may give their number to another
        watched_.erase(std::remove_if(watched_.begin(), watched_.end(), [&](AudioObjectID id) { for (auto& u : now) if (u.id == id) return false; return true; }), watched_.end());
        for (auto& u : now) {
            if (std::find(watched_.begin(), watched_.end(), u.id) != watched_.end()) continue; watched_.push_back(u.id); const uint32_t id = u.id;
            for (UInt32 s : {kMixSel, kSettingsSel, UInt32(kAudioDevicePropertyNominalSampleRate)}) {
                auto a = at(s); AudioObjectAddPropertyListenerBlock(id, &a, dispatch_get_main_queue(), ^(UInt32, const AudioObjectPropertyAddress*) { if (changed) changed(id); });
            }
            if (AudioObjectID c = clock(id)) { auto a = at(kAudioSelectorControlPropertyCurrentItem); AudioObjectAddPropertyListenerBlock(c, &a, dispatch_get_main_queue(), ^(UInt32, const AudioObjectPropertyAddress*) { if (changed) changed(id); }); }
        }
    }
};
} // namespace

std::unique_ptr<Link> Link::coreAudio() { return std::unique_ptr<Link>(new CoreAudioLink); }

// ---- the driver bundle loaded here, with the panel as its host (demo mode)

namespace {
using Driver = AudioServerPlugInDriverInterface**;
class PlugInLink;
PlugInLink* gLink = nullptr;

class PlugInLink : public Link {
public:
    Driver d = nullptr; std::string path; std::mutex mutex; CFDictionaryRef aggregate = nullptr; CFMutableDictionaryRef store = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    AudioServerPlugInHostInterface host = {
        [](AudioServerPlugInHostRef, AudioObjectID id, UInt32 n, const AudioObjectPropertyAddress* a) -> OSStatus {
            bool list = false; for (UInt32 i = 0; i < n; i++) list = list || a[i].mSelector == kAudioPlugInPropertyDeviceList;
            const AudioObjectID unit = id - id % 100;
            dispatch_async(dispatch_get_main_queue(), ^{ if (!gLink) return; if (list) { if (gLink->unitsChanged) gLink->unitsChanged(); } else if (gLink->changed) gLink->changed(unit); });
            return 0;
        },
        [](AudioServerPlugInHostRef, CFStringRef k, CFPropertyListRef* v) -> OSStatus { std::lock_guard<std::mutex> g(gLink->mutex); auto x = CFDictionaryGetValue(gLink->store, k); *v = x ? CFPropertyListCreateDeepCopy(nullptr, x, 0) : nullptr; return 0; },
        [](AudioServerPlugInHostRef, CFStringRef k, CFPropertyListRef v) -> OSStatus { std::lock_guard<std::mutex> g(gLink->mutex); auto c = CFPropertyListCreateDeepCopy(nullptr, v, 0); CFDictionarySetValue(gLink->store, k, c); CFRelease(c); return 0; },
        [](AudioServerPlugInHostRef, CFStringRef) -> OSStatus { return 0; },
        [](AudioServerPlugInHostRef, AudioObjectID id, UInt64 action, void*) -> OSStatus {     // as CoreAudio does: apply the change soon after
            dispatch_async(dispatch_get_main_queue(), ^{ if (gLink) { (*gLink->d)->PerformDeviceConfigurationChange(gLink->d, id, action, nullptr); if (gLink->changed) gLink->changed(id); } });
            return 0;
        }};
    ~PlugInLink() override { gLink = nullptr; }
    bool read(AudioObjectID id, UInt32 s, void* out, UInt32 size, UInt32 scope = kAudioObjectPropertyScopeGlobal) { auto a = at(s, scope); UInt32 used = 0; return !(*d)->GetPropertyData(d, id, 0, &a, 0, nullptr, size, &used, out) && used == size; }
    std::vector<UnitRef> units() override {
        auto a = at(kAudioPlugInPropertyDeviceList); UInt32 n = 0; (*d)->GetPropertyDataSize(d, kAudioObjectPlugInObject, 0, &a, 0, nullptr, &n);
        std::vector<AudioObjectID> ids(n / 4); UInt32 used = 0; if (n) (*d)->GetPropertyData(d, kAudioObjectPlugInObject, 0, &a, 0, nullptr, n, &used, ids.data());
        std::vector<UnitRef> r; for (auto id : ids) r.push_back({id, text(id, kAudioDevicePropertyDeviceUID), text(id, kAudioObjectPropertyName)}); return r;
    }
    std::string text(AudioObjectID id, UInt32 s) { CFStringRef v = nullptr; char c[256] = ""; if (read(id, s, &v, sizeof v) && v) { CFStringGetCString(v, c, sizeof c, kCFStringEncodingUTF8); CFRelease(v); } return c; }
    CFPropertyListRef copy(uint32_t u, uint32_t s) override { CFPropertyListRef p = nullptr; return read(u, s, &p, sizeof p) ? p : nullptr; }
    bool set(uint32_t u, uint32_t s, CFPropertyListRef p) override { auto a = at(s); return !(*d)->SetPropertyData(d, u, 0, &a, 0, nullptr, sizeof p, &p); }
    double rate(uint32_t u) override { Float64 r = 0; read(u, kAudioDevicePropertyNominalSampleRate, &r, 8); return r; }
    bool setRate(uint32_t u, double r) override { auto a = at(kAudioDevicePropertyNominalSampleRate); Float64 v = r; return !(*d)->SetPropertyData(d, u, 0, &a, 0, nullptr, 8, &v); }
    bool external(uint32_t u) override { UInt32 v = 0; read(u + 3, kAudioSelectorControlPropertyCurrentItem, &v, 4); return v == kSpdif; }
    bool setExternal(uint32_t u, bool e) override { auto a = at(kAudioSelectorControlPropertyCurrentItem); UInt32 v = e ? kSpdif : kInternal; return !(*d)->SetPropertyData(d, u + 3, 0, &a, 0, nullptr, 4, &v); }
    CFDictionaryRef copyAggregate() override { std::lock_guard<std::mutex> g(mutex); return aggregate ? CFDictionaryRef(CFRetain(aggregate)) : nullptr; }     // demo: only remembered
    bool setAggregate(CFDictionaryRef a) override { std::lock_guard<std::mutex> g(mutex); if (aggregate) CFRelease(aggregate); aggregate = a ? CFDictionaryRef(CFRetain(a)) : nullptr; return true; }
    std::string driverPath() const override { return path; }
    std::string describe() const override { return "demo: " + path; }
};
} // namespace

std::unique_ptr<Link> Link::plugIn(const char* bundlePath, std::string& error) {
    if (gLink) { error = "already loaded"; return nullptr; }
    std::unique_ptr<PlugInLink> l(new PlugInLink); l->path = bundlePath; gLink = l.get();
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(bundlePath), CFIndex(std::strlen(bundlePath)), true);
    CFBundleRef b = url ? CFBundleCreate(nullptr, url) : nullptr; if (url) CFRelease(url);
    if (!b || !CFBundleLoadExecutable(b)) { error = "cannot load the driver bundle"; gLink = nullptr; return nullptr; }
    auto create = reinterpret_cast<void* (*)(CFAllocatorRef, CFUUIDRef)>(CFBundleGetFunctionPointerForName(b, CFSTR("OpenAudioFTMAUSB_Create")));
    l->d = create ? static_cast<Driver>(create(nullptr, kAudioServerPlugInTypeUUID)) : nullptr;
    if (!l->d || (*l->d)->Initialize(l->d, &l->host)) { error = "the driver did not start"; gLink = nullptr; return nullptr; }
    return std::unique_ptr<Link>(l.release());
}

} // namespace ft
