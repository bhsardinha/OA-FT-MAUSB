// The AudioServerPlugIn: one CoreAudio device per unit, each with an input stream, an output stream and a clock source control.
// Object ids: 1 = plug-in; a unit in slot n has 100(n+1) = device, +1 input stream, +2 output stream, +3 clock source, +10+c volume and
// +40+c mute of output channel c. Slots are not reused while the process lives, so an old id never means a new unit.
// A unit with plain streams (the Fast Track Pro) has only the channels that are switched on, so its streams and controls come and go with its mode; its
// output stream also takes AC-3 (kAudioFormat60958AC3), as M-Audio's did.
// Custom properties for the panel (CFPropertyList, no qualifier): 'ftIN' info, 'ftMX' mix (read; write a full or partial mix), 'ftMT' meters
// and lock, 'ftSC' scenes (read: names; write {"save"|"recall"|"delete": name}, {"rename": old, "to": new}, {"import": {name: mix}}, {"factory": true}),
// 'ftSX' the scenes themselves (read only: {name: mix}, for export), 'ftST' settings, 'ftDG' diagnostics. Format: driver/State.cpp.
#include "Manager.h"
#include <CoreAudio/AudioServerPlugIn.h>
#include <algorithm>
#include <cstring>
#include <os/log.h>

using namespace ft;

namespace {

os_log_t gLog = os_log_create("com.openaudio.ftmausb", "driver");
constexpr UInt32 kRates[] = {44100, 48000, 88200, 96000}; constexpr UInt32 kInternal = 'int ', kSpdif = 'spdf';
enum Part : UInt32 { kDevice = 0, kInput, kOutput, kClock, kVolume = 10, kMute = 40, kNoPart = 99 };
constexpr UInt32 kInfo = 'ftIN', kMixProp = 'ftMX', kMeters = 'ftMT', kScenes = 'ftSC', kSceneData = 'ftSX', kSettingsProp = 'ftST', kDiag = 'ftDG';
constexpr UInt32 kCustom[] = {kInfo, kMixProp, kMeters, kScenes, kSceneData, kSettingsProp, kDiag};

struct Slot { std::shared_ptr<Device> device; };
AudioServerPlugInHostRef gHost = nullptr; Manager gManager; std::vector<Slot> gSlots; Lock gSlotLock; std::atomic<ULONG> gRefs{1};

AudioObjectID idOf(size_t slot, UInt32 p) { return AudioObjectID(100 * (slot + 1) + p); }
// p: the part; c: the output channel of a volume or mute control (1-based)
std::shared_ptr<Device> find(AudioObjectID id, Part& p, UInt32* c = nullptr) {
    p = kNoPart; if (id < 100) return nullptr; size_t s = id / 100 - 1; UInt32 r = id % 100; std::shared_ptr<Device> d; { Guard g(gSlotLock); if (s < gSlots.size()) d = gSlots[s].device; }
    if (!d) return nullptr; const Model& m = d->model(); const UInt32 n = UInt32(m.volumes());
    if (r <= kClock) { p = Part(r); if ((p == kInput && !m.streamInputs()) || (p == kOutput && !m.streamOutputs())) return nullptr; } else if (r > kVolume && r <= kVolume + n) p = kVolume; else if (r > kMute && r <= kMute + n) p = kMute; else return nullptr;
    if (c) *c = p == kVolume ? r - kVolume : p == kMute ? r - kMute : 0;
    return d;
}
void tell(AudioObjectID id, std::vector<AudioObjectPropertySelector> sel, AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal) {
    std::vector<AudioObjectPropertyAddress> a; for (auto s : sel) a.push_back({s, scope, kAudioObjectPropertyElementMaster});
    if (gHost) gHost->PropertiesChanged(gHost, id, UInt32(a.size()), a.data());
}

// ---- properties. A value is built once for both the size and the data call.

struct Value {
    std::vector<uint8_t> bytes; CFTypeRef object = nullptr;
    ~Value() { if (object) CFRelease(object); }
    template <class T> void add(T v) { auto* p = reinterpret_cast<const uint8_t*>(&v); bytes.insert(bytes.end(), p, p + sizeof v); }
    void text(const std::string& s) { object = CFStringCreateWithCString(nullptr, s.c_str(), kCFStringEncodingUTF8); add(object); }
};

AudioStreamBasicDescription format(UInt32 channels, Float64 rate) {
    return {rate, kAudioFormatLinearPCM, kAudioFormatFlagIsFloat | kAudioFormatFlagsNativeEndian | kAudioFormatFlagIsPacked, channels * 4, 1, channels * 4, channels, 32, 0};
}

AudioStreamBasicDescription encodedFormat(Float64 rate) { return {rate, kAudioFormat60958AC3, kAudioFormatFlagIsSignedInteger | kAudioFormatFlagsNativeEndian | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonMixable, 4, 1, 4, 2, 16, 0}; }
bool takesEncoded(const Model& m) { return m.isPlain() && m.mode.out[1]; }                          // S/PDIF out must be on (R38)
std::vector<AudioStreamBasicDescription> formats(const Device& d, bool input) {
    std::vector<AudioStreamBasicDescription> v; const Model& m = d.model();
    for (auto r : kRates) if (d.offers(r)) v.push_back(format(UInt32(input ? m.streamInputs() : m.pcmOutputs()), r));
    if (!input && takesEncoded(m)) for (auto r : kRates) if (r <= 48000) v.push_back(encodedFormat(r));
    return v;
}
AudioStreamBasicDescription currentFormat(const Device& d, bool input) { const Model& m = d.model(); return !input && m.mode.ac3 ? encodedFormat(d.rate()) : format(UInt32(input ? m.streamInputs() : m.pcmOutputs()), d.rate()); }

// What a configuration change asks for: a rate, or streams (with a rate, or 0 to keep it).
constexpr UInt64 kModeChange = 1ull << 40;
UInt64 modeAction(const StreamMode& m, UInt32 rate) { return kModeChange | UInt64(m.out[0] | m.out[1] << 1 | m.in[0] << 2 | m.in[1] << 3 | m.deep << 4 | m.ac3 << 5) << 24 | rate; }

std::vector<AudioObjectID> devices() { std::vector<AudioObjectID> v; Guard g(gSlotLock); for (size_t i = 0; i < gSlots.size(); i++) if (gSlots[i].device) v.push_back(idOf(i, kDevice)); return v; }

bool get(AudioObjectID id, const AudioObjectPropertyAddress& a, UInt32 qsize, const void* q, Value& v) {
    const bool in = a.mScope == kAudioObjectPropertyScopeInput || a.mScope == kAudioObjectPropertyScopeGlobal, out = a.mScope == kAudioObjectPropertyScopeOutput || a.mScope == kAudioObjectPropertyScopeGlobal;
    if (id == kAudioObjectPlugInObject) switch (a.mSelector) {
        case kAudioObjectPropertyBaseClass: v.add(AudioClassID(kAudioObjectClassID)); return true;
        case kAudioObjectPropertyClass: v.add(AudioClassID(kAudioPlugInClassID)); return true;
        case kAudioObjectPropertyOwner: v.add(AudioObjectID(kAudioObjectUnknown)); return true;
        case kAudioObjectPropertyManufacturer: v.text("OpenAudio"); return true;
        case kAudioObjectPropertyOwnedObjects: case kAudioPlugInPropertyDeviceList: for (auto d : devices()) v.add(d); return true;
        case kAudioPlugInPropertyTranslateUIDToDevice: {
            char c[128] = ""; if (qsize == sizeof(CFStringRef) && q) CFStringGetCString(*static_cast<const CFStringRef*>(q), c, sizeof c, kCFStringEncodingUTF8);
            AudioObjectID found = kAudioObjectUnknown; Part p; for (auto d : devices()) if (auto dev = find(d, p)) if (dev->uid() == c) found = d;
            v.add(found); return true; }
        case kAudioPlugInPropertyResourceBundle: v.text(""); return true;
        default: return false;
    }
    Part part; UInt32 channel = 0; auto d = find(id, part, &channel); if (!d) return false;
    const AudioObjectID base = id - id % 100; const Mix mix = d->mix(); auto side = [&](UInt32 c) -> std::pair<const Mix::Output&, bool> { return {mix.mixes[size_t(d->model().outputPair(int(c - 1) / 2))], (c - 1) % 2 == 0}; }; const Model& m = d->model(); const bool ins = in && m.streamInputs(), outs = out && m.streamOutputs(); const UInt32 volumes = UInt32(m.volumes()); const Float64 rate = d->rate();
    switch (part) {
        case kDevice: switch (a.mSelector) {
            case kAudioObjectPropertyBaseClass: v.add(AudioClassID(kAudioObjectClassID)); return true;
            case kAudioObjectPropertyClass: v.add(AudioClassID(kAudioDeviceClassID)); return true;
            case kAudioObjectPropertyOwner: v.add(AudioObjectID(kAudioObjectPlugInObject)); return true;
            case kAudioObjectPropertyName: v.text(d->name()); return true;
            case kAudioObjectPropertyManufacturer: v.text("M-Audio (OpenAudio driver)"); return true;
            case kAudioObjectPropertyOwnedObjects: if (ins) v.add(base + kInput); if (outs) v.add(base + kOutput); if (a.mScope == kAudioObjectPropertyScopeGlobal) v.add(base + kClock);
                if (out) for (UInt32 c = 1; c <= volumes; c++) { v.add(base + kVolume + c); v.add(base + kMute + c); } return true;
            case kAudioDevicePropertyStreams: if (ins) v.add(base + kInput); if (outs) v.add(base + kOutput); return true;
            case kAudioObjectPropertyControlList: v.add(base + kClock); for (UInt32 c = 1; c <= volumes; c++) { v.add(base + kVolume + c); v.add(base + kMute + c); } return true;
            case kAudioObjectPropertyCustomPropertyInfoList: for (auto s : kCustom) v.add(AudioServerPlugInCustomPropertyInfo{s, kAudioServerPlugInCustomPropertyDataTypeCFPropertyList, kAudioServerPlugInCustomPropertyDataTypeNone}); return true;
            case kInfo: v.object = d->copyInfo(); v.add(v.object); return true;
            case kMixProp: v.object = d->copyMix(); v.add(v.object); return true;
            case kMeters: v.object = d->copyMeters(); v.add(v.object); return true;
            case kScenes: v.object = d->copySceneNames(); v.add(v.object); return true;
            case kSceneData: v.object = d->copyScenes(); v.add(v.object); return true;
            case kSettingsProp: v.object = d->copySettings(); v.add(v.object); return true;
            case kDiag: v.object = d->copyDiagnostics(); v.add(v.object); return true;
            case kAudioDevicePropertyDeviceUID: v.text(d->uid()); return true;
            case kAudioDevicePropertyModelUID: v.text(std::string("OpenAudioFT:") + m.id); return true;
            case kAudioDevicePropertyTransportType: v.add(UInt32(kAudioDeviceTransportTypeUSB)); return true;
            case kAudioDevicePropertyRelatedDevices: v.add(base); return true;
            case kAudioDevicePropertyClockDomain: v.add(UInt32(0)); return true;
            case kAudioDevicePropertyDeviceIsAlive: v.add(UInt32(1)); return true;
            case kAudioDevicePropertyDeviceIsRunning: v.add(UInt32(d->running())); return true;
            case kAudioDevicePropertyIsHidden: v.add(UInt32(0)); return true;
            case kAudioDevicePropertyZeroTimeStampPeriod: v.add(UInt32(Engine::kZeroPeriod)); return true;
            case kAudioDevicePropertyNominalSampleRate: v.add(rate); return true;
            case kAudioDevicePropertyAvailableNominalSampleRates: for (auto r : kRates) if (d->offers(r)) v.add(AudioValueRange{Float64(r), Float64(r)}); return true;
            case kAudioDevicePropertyDeviceCanBeDefaultDevice: case kAudioDevicePropertyDeviceCanBeDefaultSystemDevice: if (a.mScope == kAudioObjectPropertyScopeGlobal) return false; v.add(UInt32(a.mScope == kAudioObjectPropertyScopeInput ? ins : outs)); return true;
            case kAudioDevicePropertyLatency: if (a.mScope == kAudioObjectPropertyScopeGlobal) return false; { auto& l = m.latencyAt(d->rate()); v.add(UInt32(a.mScope == kAudioObjectPropertyScopeInput ? l.input : l.output)); } return true;
            case kAudioDevicePropertySafetyOffset: if (a.mScope == kAudioObjectPropertyScopeGlobal) return false; v.add(UInt32(d->marginFrames(a.mScope == kAudioObjectPropertyScopeInput))); return true;
            case kAudioDevicePropertyPreferredChannelsForStereo: if (a.mScope == kAudioObjectPropertyScopeGlobal) return false; v.add(UInt32(1)); v.add(UInt32(2)); return true;
            case kAudioDevicePropertyPreferredChannelLayout: {
                if (a.mScope == kAudioObjectPropertyScopeGlobal) return false; const UInt32 n = UInt32(a.mScope == kAudioObjectPropertyScopeInput ? m.streamInputs() : m.streamOutputs());
                v.bytes.assign(offsetof(AudioChannelLayout, mChannelDescriptions) + n * sizeof(AudioChannelDescription), 0); auto* l = reinterpret_cast<AudioChannelLayout*>(v.bytes.data());
                l->mChannelLayoutTag = kAudioChannelLayoutTag_UseChannelDescriptions; l->mNumberChannelDescriptions = n;
                for (UInt32 i = 0; i < n; i++) l->mChannelDescriptions[i].mChannelLabel = i == 0 ? kAudioChannelLabel_Left : i == 1 ? kAudioChannelLabel_Right : kAudioChannelLabel_Discrete_0 + i;
                return true; }
            case kAudioObjectPropertyElementName: {
                const UInt32 e = a.mElement, n = UInt32(a.mScope == kAudioObjectPropertyScopeInput ? m.streamInputs() : a.mScope == kAudioObjectPropertyScopeOutput ? m.streamOutputs() : 0); if (!e || e > n) return false;
                if (m.isPlain()) {                                              // pairs that are off have no channels: the names say which ones these are
                    const bool input = a.mScope == kAudioObjectPropertyScopeInput, left = e % 2 == 1; const int pair = input ? (m.mode.in[0] ? int(e - 1) / 2 : 1) : m.mode.ac3 ? 1 : m.outputPair(int(e - 1) / 2);
                    v.text(input ? pair ? left ? "S/PDIF L" : "S/PDIF R" : "Input " + std::to_string(e) : "Output " + std::to_string(2 * pair + (left ? 1 : 2)) + (pair ? left ? " (S/PDIF L)" : " (S/PDIF R)" : "")); return true;
                }
                const bool digital = !m.usb1 && e > n - 2; v.text(digital ? (e == n - 1 ? "S/PDIF L" : "S/PDIF R") : (a.mScope == kAudioObjectPropertyScopeInput ? "Input " : "Output ") + std::to_string(e)); return true; }
            default: return false; }
        case kInput: case kOutput: { switch (a.mSelector) {
            case kAudioObjectPropertyBaseClass: v.add(AudioClassID(kAudioObjectClassID)); return true;
            case kAudioObjectPropertyClass: v.add(AudioClassID(kAudioStreamClassID)); return true;
            case kAudioObjectPropertyOwner: v.add(base); return true;
            case kAudioObjectPropertyOwnedObjects: return true;
            case kAudioObjectPropertyName: v.text(part == kInput ? "Inputs" : "Outputs"); return true;
            case kAudioStreamPropertyIsActive: v.add(UInt32(1)); return true;
            case kAudioStreamPropertyDirection: v.add(UInt32(part == kInput)); return true;
            case kAudioStreamPropertyTerminalType: v.add(UInt32(part == kInput ? kAudioStreamTerminalTypeLine : kAudioStreamTerminalTypeLine)); return true;
            case kAudioStreamPropertyStartingChannel: v.add(UInt32(1)); return true;
            case kAudioStreamPropertyLatency: v.add(UInt32(0)); return true;
            case kAudioStreamPropertyVirtualFormat: case kAudioStreamPropertyPhysicalFormat: v.add(currentFormat(*d, part == kInput)); return true;
            case kAudioStreamPropertyAvailableVirtualFormats: case kAudioStreamPropertyAvailablePhysicalFormats:
                for (auto& f : formats(*d, part == kInput)) v.add(AudioStreamRangedDescription{f, {f.mSampleRate, f.mSampleRate}}); return true;
            default: return false; } }
        case kClock: switch (a.mSelector) {
            case kAudioObjectPropertyBaseClass: v.add(AudioClassID(kAudioSelectorControlClassID)); return true;
            case kAudioObjectPropertyClass: v.add(AudioClassID(kAudioClockSourceControlClassID)); return true;
            case kAudioObjectPropertyOwner: v.add(base); return true;
            case kAudioObjectPropertyOwnedObjects: return true;
            case kAudioControlPropertyScope: v.add(AudioObjectPropertyScope(kAudioObjectPropertyScopeGlobal)); return true;
            case kAudioControlPropertyElement: v.add(AudioObjectPropertyElement(kAudioObjectPropertyElementMaster)); return true;
            case kAudioSelectorControlPropertyCurrentItem: v.add(d->externalClock() ? kSpdif : kInternal); return true;
            case kAudioSelectorControlPropertyAvailableItems: if (m.isPlain()) { v.add(d->externalClock() ? kSpdif : kInternal); return true; }      // S/PDIF in on or off decides
                v.add(kInternal); if (m.clockSelect != ClockSelect::None) v.add(kSpdif); return true;
            case kAudioSelectorControlPropertyItemName: { if (qsize < 4 || !q) return false; UInt32 i = *static_cast<const UInt32*>(q); if (i != kInternal && i != kSpdif) return false; v.text(i == kInternal ? "Internal" : "S/PDIF"); return true; }
            default: return false; }
        case kVolume: case kMute: {
            auto s = side(channel); const double db = s.second ? s.first.trimL : s.first.trimR; const bool muted = s.second ? s.first.muteL : s.first.muteR;
            switch (a.mSelector) {
            case kAudioObjectPropertyBaseClass: v.add(AudioClassID(part == kVolume ? kAudioLevelControlClassID : kAudioBooleanControlClassID)); return true;
            case kAudioObjectPropertyClass: v.add(AudioClassID(part == kVolume ? kAudioVolumeControlClassID : kAudioMuteControlClassID)); return true;
            case kAudioObjectPropertyOwner: v.add(base); return true;
            case kAudioObjectPropertyOwnedObjects: return true;
            case kAudioControlPropertyScope: v.add(AudioObjectPropertyScope(kAudioObjectPropertyScopeOutput)); return true;
            case kAudioControlPropertyElement: v.add(AudioObjectPropertyElement(channel)); return true;
            case kAudioBooleanControlPropertyValue: if (part != kMute) return false; v.add(UInt32(muted)); return true;
            case kAudioLevelControlPropertyDecibelRange: if (part != kVolume) return false; v.add(AudioValueRange{-96, 0}); return true;
            case kAudioLevelControlPropertyDecibelValue: if (part != kVolume) return false; v.add(Float32(std::max(-96.0, db))); return true;
            case kAudioLevelControlPropertyScalarValue: if (part != kVolume) return false; v.add(Float32(std::max(0.0, 1 + db / 96))); return true;
            case kAudioLevelControlPropertyConvertScalarToDecibels: case kAudioLevelControlPropertyConvertDecibelsToScalar: if (part != kVolume) return false; v.add(Float32(0)); return true;
            default: return false; } }
        case kNoPart: break;
    }
    return false;
}

bool settable(AudioObjectID id, AudioObjectPropertySelector s) {
    Part p; if (!find(id, p)) return false;
    return (p == kDevice && (s == kAudioDevicePropertyNominalSampleRate || s == kMixProp || s == kScenes || s == kSettingsProp)) ||
           (p == kVolume && (s == kAudioLevelControlPropertyScalarValue || s == kAudioLevelControlPropertyDecibelValue)) || (p == kMute && s == kAudioBooleanControlPropertyValue) || (p == kClock && s == kAudioSelectorControlPropertyCurrentItem) ||
           ((p == kInput || p == kOutput) && (s == kAudioStreamPropertyVirtualFormat || s == kAudioStreamPropertyPhysicalFormat));
}

// ---- units come and go

void arrive(std::unique_ptr<Device> d) {
    std::shared_ptr<Device> s(std::move(d)); size_t slot; { Guard g(gSlotLock); gSlots.push_back({s}); slot = gSlots.size() - 1; }
    const AudioObjectID id = idOf(slot, kDevice); Device::Events e;
    e.wantsRate = [id](uint32_t r) { dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{ gHost->RequestDeviceConfigurationChange(gHost, id, r, nullptr); }); };
    e.clockChanged = [id] { tell(id + kClock, {kAudioSelectorControlPropertyCurrentItem}); };
    e.wantsMode = [id](const StreamMode& m) { const UInt64 action = modeAction(m, 0); dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{ gHost->RequestDeviceConfigurationChange(gHost, id, action, nullptr); }); };
    std::weak_ptr<Device> weak = s;
    // Only the controls that moved: on macOS 14 each notice makes every client read again, across processes (T1).
    e.mixChanged = [id, weak](const Mix& was, const Mix& now) {
        tell(id, {kMixProp}); auto dev = weak.lock(); if (!dev) return; const Model& m = dev->model(); const UInt32 n = UInt32(m.volumes());
        for (UInt32 c = 1; c <= n; c++) {
            const size_t k = size_t(m.outputPair(int(c - 1) / 2)); if (k >= now.mixes.size() || k >= was.mixes.size()) break; const auto &a = was.mixes[k], &b = now.mixes[k]; const bool left = c % 2 == 1;
            if (left ? a.trimL != b.trimL : a.trimR != b.trimR) tell(id + kVolume + c, {kAudioLevelControlPropertyScalarValue, kAudioLevelControlPropertyDecibelValue});
            if (left ? a.muteL != b.muteL : a.muteR != b.muteR) tell(id + kMute + c, {kAudioBooleanControlPropertyValue});
        }
    };
    e.settingsChanged = [id] { tell(id, {kSettingsProp, kAudioDevicePropertySafetyOffset}); };
    e.load = [](CFStringRef k) { CFPropertyListRef p = nullptr; if (gHost) gHost->CopyFromStorage(gHost, k, &p); return p; };
    e.save = [](CFStringRef k, CFPropertyListRef p) { if (gHost) gHost->WriteToStorage(gHost, k, p); };
    s->open(e); tell(kAudioObjectPlugInObject, {kAudioPlugInPropertyDeviceList, kAudioObjectPropertyOwnedObjects});
}
void leave(const std::string& uid) {
    std::shared_ptr<Device> gone; { Guard g(gSlotLock); for (auto& s : gSlots) if (s.device && s.device->uid() == uid) std::swap(gone, s.device); }
    tell(kAudioObjectPlugInObject, {kAudioPlugInPropertyDeviceList, kAudioObjectPropertyOwnedObjects});
}

void wake() { Part p; for (auto id : devices()) if (auto d = find(id, p)) d->refresh(); }

#ifdef FT_EMULATED
} // namespace
extern "C" void OpenAudioFTMAUSB_Test(const char* uid, uint16_t productId);
namespace {
// Test builds only, 'ftST' {"testReplug": true}: the unit goes away and comes back 3 s later, asked for from outside coreaudiod.
void replug(std::string uid, uint16_t productId) {
    auto q = dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0);
    dispatch_async(q, ^{ OpenAudioFTMAUSB_Test(uid.c_str(), 0); });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * int64_t(NSEC_PER_SEC)), q, ^{ OpenAudioFTMAUSB_Test(uid.c_str(), productId); });
}
#endif

// ---- the interface CoreAudio calls

HRESULT query(void*, REFIID, LPVOID*); ULONG addRef(void*) { return ++gRefs; } ULONG releaseRef(void*) { return gRefs > 1 ? --gRefs : ULONG(1); }
OSStatus initialize(AudioServerPlugInDriverRef, AudioServerPlugInHostRef h) {
    gHost = h; gManager.start(CFBundleGetBundleWithIdentifier(CFSTR("com.openaudio.ftmausb.driver")), arrive, leave, wake); os_log(gLog, "started"); return noErr;
}
OSStatus createDevice(AudioServerPlugInDriverRef, CFDictionaryRef, const AudioServerPlugInClientInfo*, AudioObjectID*) { return kAudioHardwareUnsupportedOperationError; }
OSStatus destroyDevice(AudioServerPlugInDriverRef, AudioObjectID) { return kAudioHardwareUnsupportedOperationError; }
OSStatus client(AudioServerPlugInDriverRef, AudioObjectID id, const AudioServerPlugInClientInfo*) { Part p; return find(id, p) && p == kDevice ? noErr : kAudioHardwareBadObjectError; }

OSStatus performChange(AudioServerPlugInDriverRef, AudioObjectID id, UInt64 rate, void*) {
    Part p; auto d = find(id, p); if (!d || p != kDevice) return kAudioHardwareBadObjectError;
    if (rate & kModeChange) {
        const UInt64 b = rate >> 24; StreamMode m; m.out[0] = b & 1; m.out[1] = b & 2; m.in[0] = b & 4; m.in[1] = b & 8; m.deep = b & 16; m.ac3 = b & 32;
        if (!d->model().isPlain()) return kAudioHardwareIllegalOperationError; d->changeMode(m, UInt32(rate & 0xffffff)); return noErr;
    }
    if (std::find(std::begin(kRates), std::end(kRates), rate) == std::end(kRates) || (d->model().isPlain() ? !d->model().mode.fits(UInt32(rate)) : rate > d->model().maxRate())) return kAudioHardwareIllegalOperationError;
    d->changeRate(UInt32(rate)); return noErr;                                                          // the host tells its clients itself
}
OSStatus abortChange(AudioServerPlugInDriverRef, AudioObjectID, UInt64, void*) { return noErr; }

Boolean has(AudioServerPlugInDriverRef, AudioObjectID id, pid_t, const AudioObjectPropertyAddress* a) {
    if (a->mSelector == kAudioSelectorControlPropertyItemName) { Part p; return find(id, p) && p == kClock; }
    Value v; return get(id, *a, 0, nullptr, v);
}
OSStatus isSettable(AudioServerPlugInDriverRef d, AudioObjectID id, pid_t c, const AudioObjectPropertyAddress* a, Boolean* out) {
    if (!has(d, id, c, a)) return kAudioHardwareUnknownPropertyError; *out = settable(id, a->mSelector); return noErr;
}
OSStatus getSize(AudioServerPlugInDriverRef, AudioObjectID id, pid_t, const AudioObjectPropertyAddress* a, UInt32 qs, const void* q, UInt32* out) {
    Value v; if (!get(id, *a, qs, q, v)) return kAudioHardwareUnknownPropertyError; *out = UInt32(v.bytes.size()); return noErr;
}
OSStatus getData(AudioServerPlugInDriverRef, AudioObjectID id, pid_t, const AudioObjectPropertyAddress* a, UInt32 qs, const void* q, UInt32 room, UInt32* used, void* out) {
    if (a->mSelector == kAudioLevelControlPropertyConvertScalarToDecibels || a->mSelector == kAudioLevelControlPropertyConvertDecibelsToScalar) {
        Part p; if (!find(id, p) || p != kVolume) return kAudioHardwareUnknownPropertyError; if (room < 4) return kAudioHardwareBadPropertySizeError;
        Float32& x = *static_cast<Float32*>(out); x = a->mSelector == kAudioLevelControlPropertyConvertScalarToDecibels ? Float32(96 * (std::max(0.f, std::min(1.f, x)) - 1)) : Float32(1 + std::max(-96.f, std::min(0.f, x)) / 96);
        *used = 4; return noErr;
    }
    Value v; if (!get(id, *a, qs, q, v)) return kAudioHardwareUnknownPropertyError;
    size_t n = v.bytes.size(); bool list = a->mSelector == kAudioObjectPropertyOwnedObjects || a->mSelector == kAudioPlugInPropertyDeviceList || a->mSelector == kAudioDevicePropertyStreams || a->mSelector == kAudioObjectPropertyControlList ||
        a->mSelector == kAudioDevicePropertyAvailableNominalSampleRates || a->mSelector == kAudioStreamPropertyAvailableVirtualFormats || a->mSelector == kAudioStreamPropertyAvailablePhysicalFormats || a->mSelector == kAudioSelectorControlPropertyAvailableItems;
    if (room < n) { if (!list) return kAudioHardwareBadPropertySizeError;                               // a list may be cut to whole items
        size_t item = a->mSelector == kAudioDevicePropertyAvailableNominalSampleRates ? sizeof(AudioValueRange) : a->mSelector == kAudioStreamPropertyAvailableVirtualFormats || a->mSelector == kAudioStreamPropertyAvailablePhysicalFormats ? sizeof(AudioStreamRangedDescription) : 4;
        n = room / item * item; }
    memcpy(out, v.bytes.data(), n); *used = UInt32(n); if (v.object) CFRetain(v.object);                 // the caller releases it
    return noErr;
}
OSStatus setData(AudioServerPlugInDriverRef, AudioObjectID id, pid_t, const AudioObjectPropertyAddress* a, UInt32, const void*, UInt32 n, const void* data) {
    Part p; UInt32 ch = 0; auto d = find(id, p, &ch); if (!d) return kAudioHardwareBadObjectError; if (!settable(id, a->mSelector)) return kAudioHardwareUnsupportedOperationError;
    auto plist = [&]() -> CFDictionaryRef { if (n != sizeof(CFPropertyListRef) || !data) return nullptr; auto x = *static_cast<const CFPropertyListRef*>(data); return x && CFGetTypeID(x) == CFDictionaryGetTypeID() ? CFDictionaryRef(x) : nullptr; };
    if (p == kDevice && a->mSelector == kMixProp) { auto x = plist(); if (!x) return kAudioHardwareBadPropertySizeError; d->setMix(x); return noErr; }
    if (p == kDevice && a->mSelector == kScenes) { auto x = plist(); return x && d->scene(x) ? noErr : kAudioHardwareIllegalOperationError; }
#ifdef FT_EMULATED
    if (p == kDevice && a->mSelector == kSettingsProp) if (auto x = plist()) if (CFDictionaryContainsKey(x, CFSTR("testReplug"))) { replug(d->uid(), d->model().productId); return noErr; }
#endif
    if (p == kDevice && a->mSelector == kSettingsProp) if (auto x = plist()) if (CFDictionaryContainsKey(x, CFSTR("quiet"))) { d->quiet(); return noErr; }      // installer/giveback.cpp --quiet
    if (p == kDevice && a->mSelector == kSettingsProp) { auto x = plist(); if (!x) return kAudioHardwareBadPropertySizeError; d->setSettings(x); return noErr; }
    if (p == kVolume || p == kMute) {
        if (n != 4) return kAudioHardwareBadPropertySizeError; Mix m = d->mix(); Mix::Output& o = m.mixes[size_t(d->model().outputPair(int(ch - 1) / 2))]; const bool left = (ch - 1) % 2 == 0;
        if (p == kMute) (left ? o.muteL : o.muteR) = *static_cast<const UInt32*>(data) != 0;
        else { Float32 x = *static_cast<const Float32*>(data); double db = a->mSelector == kAudioLevelControlPropertyScalarValue ? 96 * (std::max(0.f, std::min(1.f, x)) - 1) : std::max(-96.f, std::min(0.f, x)); if (db <= -96) db = Mix::kOff; (left ? o.trimL : o.trimR) = db; }
        d->setMix(m); return noErr;
    }
    if (p == kClock) { if (n != 4) return kAudioHardwareBadPropertySizeError; UInt32 s = *static_cast<const UInt32*>(data); if (d->model().isPlain()) return s == (d->externalClock() ? kSpdif : kInternal) ? noErr : kAudioHardwareIllegalOperationError; if (s != kInternal && (s != kSpdif || d->model().clockSelect == ClockSelect::None)) return kAudioHardwareIllegalOperationError; if ((s == kSpdif) != d->externalClock()) d->changeClock(s == kSpdif); return noErr; }
    Float64 rate;
    if (p == kDevice) { if (n != 8) return kAudioHardwareBadPropertySizeError; rate = *static_cast<const Float64*>(data); }
    else {
        if (n != sizeof(AudioStreamBasicDescription)) return kAudioHardwareBadPropertySizeError; auto& f = *static_cast<const AudioStreamBasicDescription*>(data);
        if (d->model().isPlain() && p == kOutput) {                                                 // a player picks AC-3, or sound again, through the format
            const bool encoded = f.mFormatID == kAudioFormat60958AC3; StreamMode m = d->model().mode; bool known = false;
            for (auto& x : formats(*d, false)) known = known || (x.mFormatID == f.mFormatID && x.mSampleRate == f.mSampleRate && x.mChannelsPerFrame == f.mChannelsPerFrame && x.mBitsPerChannel == f.mBitsPerChannel);
            if (!known && !(m.ac3 && !encoded && f.mFormatID == kAudioFormatLinearPCM)) return kAudioDeviceUnsupportedFormatError;
            if (encoded != m.ac3 || encoded) { if (encoded == m.ac3 && UInt32(f.mSampleRate) == d->rate()) return noErr; m.ac3 = encoded; gHost->RequestDeviceConfigurationChange(gHost, id - p, modeAction(m, UInt32(f.mSampleRate)), nullptr); return noErr; }
        }
        auto ours = format(UInt32(p == kInput ? d->model().streamInputs() : d->model().streamOutputs()), f.mSampleRate); if (f.mFormatID != ours.mFormatID || f.mChannelsPerFrame != ours.mChannelsPerFrame || f.mBitsPerChannel != 32) return kAudioDeviceUnsupportedFormatError; rate = f.mSampleRate;
    }
    if (std::find(std::begin(kRates), std::end(kRates), UInt32(rate)) == std::end(kRates) || rate != std::floor(rate) || !d->offers(UInt32(rate))) return kAudioDeviceUnsupportedFormatError;
    if (UInt32(rate) != d->rate()) gHost->RequestDeviceConfigurationChange(gHost, id - p, UInt64(rate), nullptr);
    return noErr;
}

OSStatus startIO(AudioServerPlugInDriverRef, AudioObjectID id, UInt32) {
    Part p; auto d = find(id, p); if (!d || p != kDevice) return kAudioHardwareBadObjectError;
    if (!d->startIO()) { os_log_error(gLog, "%{public}s did not start", d->name().c_str()); return kAudioHardwareNotRunningError; } return noErr;
}
OSStatus stopIO(AudioServerPlugInDriverRef, AudioObjectID id, UInt32) { Part p; auto d = find(id, p); if (!d || p != kDevice) return kAudioHardwareBadObjectError; d->stopIO(); return noErr; }
OSStatus zeroStamp(AudioServerPlugInDriverRef, AudioObjectID id, UInt32, Float64* s, UInt64* h, UInt64* seed) {
    Part p; auto d = find(id, p); if (!d || p != kDevice) return kAudioHardwareBadObjectError; double v; uint64_t m, e;
    if (!d->zeroTimestamp(v, m, e)) return kAudioHardwareNotRunningError; *s = v; *h = m; *seed = e; return noErr;
}
OSStatus will(AudioServerPlugInDriverRef, AudioObjectID, UInt32, UInt32 op, Boolean* does, Boolean* inPlace) { *does = op == kAudioServerPlugInIOOperationReadInput || op == kAudioServerPlugInIOOperationWriteMix; *inPlace = true; return noErr; }
OSStatus begin(AudioServerPlugInDriverRef, AudioObjectID, UInt32, UInt32, UInt32, const AudioServerPlugInIOCycleInfo*) { return noErr; }
OSStatus io(AudioServerPlugInDriverRef, AudioObjectID id, AudioObjectID, UInt32, UInt32 op, UInt32 n, const AudioServerPlugInIOCycleInfo* c, void* main, void*) {
    Part p; auto d = find(id, p); if (!d || p != kDevice) return kAudioHardwareBadObjectError;
    if (op == kAudioServerPlugInIOOperationReadInput) d->read(c->mInputTime.mSampleTime, n, static_cast<float*>(main)); else if (op == kAudioServerPlugInIOOperationWriteMix) { if (d->model().mode.ac3) d->writeEncoded(c->mOutputTime.mSampleTime, n, static_cast<const int16_t*>(main)); else d->write(c->mOutputTime.mSampleTime, n, static_cast<const float*>(main)); }
    return noErr;
}
OSStatus end(AudioServerPlugInDriverRef, AudioObjectID, UInt32, UInt32, UInt32, const AudioServerPlugInIOCycleInfo*) { return noErr; }

AudioServerPlugInDriverInterface gInterface = {nullptr, query, addRef, releaseRef, initialize, createDevice, destroyDevice, client, client, performChange, abortChange, has, isSettable, getSize, getData, setData, startIO, stopIO, zeroStamp, will, begin, io, end};
AudioServerPlugInDriverInterface* gPointer = &gInterface;

HRESULT query(void*, REFIID id, LPVOID* out) {
    CFUUIDRef u = CFUUIDCreateFromUUIDBytes(nullptr, id); bool ok = CFEqual(u, IUnknownUUID) || CFEqual(u, kAudioServerPlugInDriverInterfaceUUID); CFRelease(u);
    *out = ok ? &gPointer : nullptr; if (ok) addRef(nullptr); return ok ? S_OK : E_NOINTERFACE;
}

} // namespace

extern "C" __attribute__((visibility("default"))) void* OpenAudioFTMAUSB_Create(CFAllocatorRef, CFUUIDRef type) { return CFEqual(type, kAudioServerPlugInTypeUUID) ? &gPointer : nullptr; }

#ifdef FT_EMULATED
// For plughost: pull an emulated unit out, or plug another one in.
#include "LiveEmu.h"
extern "C" __attribute__((visibility("default"))) void OpenAudioFTMAUSB_Test(const char* uid, uint16_t productId) {
    if (!std::strcmp(uid, "wake")) { wake(); return; }
    if (!std::strncmp(uid, "hold", 4)) { Part p; if (auto d = find(devices().front(), p)) static_cast<LiveEmu&>(d->transport()).hold(productId); return; }
    if (!productId) { leave(uid); return; }
    const Model* m = findModel(productId); if (m) arrive(std::unique_ptr<Device>(new Device(std::unique_ptr<Transport>(new LiveEmu(*m, ":cable")), uid, std::string(m->name) + " (emulated)")));
}
#endif
