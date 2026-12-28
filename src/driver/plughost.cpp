// plughost: loads the plug-in and plays CoreAudio's part, in real time, without installing anything. For test builds with emulated units:
//   make driver UNITS="ftu8r:cable c400" && ./build/plughost "build/OA FT MAUSB.driver" [BUFFER] [SECONDS] [modes|pro|real [sweep]]
// The 8R must have the cable (outputs wired to inputs): the host sends a counting signal and finds it again at the inputs.
#include <CoreAudio/AudioServerPlugIn.h>
#include <IOKit/IOKitLib.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_policy.h>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

static int gFailed = 0, gPassed = 0;
static void check(bool ok, const std::string& w) { (ok ? gPassed : gFailed)++; std::printf("  %s %s\n", ok ? "ok  " : "FAIL", w.c_str()); std::fflush(stdout); }
template <class... A> static std::string fmt(const char* f, A... a) { char s[2000]; std::snprintf(s, sizeof s, f, a...); return s; }
static std::string code(UInt32 v) { char c[5] = {char(v >> 24), char(v >> 16), char(v >> 8), char(v), 0}; return c; }

using Driver = AudioServerPlugInDriverInterface**;
static Driver d; static std::mutex gMutex; struct Change { AudioObjectID id; UInt64 action; }; static std::vector<Change> gChanges; static std::atomic<int> gNotes{0};

static OSStatus changed(AudioServerPlugInHostRef, AudioObjectID, UInt32 n, const AudioObjectPropertyAddress*) { gNotes += int(n); return 0; }
static CFMutableDictionaryRef gStore = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);   // CoreAudio's storage, in memory
static OSStatus load(AudioServerPlugInHostRef, CFStringRef k, CFPropertyListRef* v) { std::lock_guard<std::mutex> g(gMutex); auto x = CFDictionaryGetValue(gStore, k); *v = x ? CFPropertyListCreateDeepCopy(nullptr, x, 0) : nullptr; return 0; }
static OSStatus store(AudioServerPlugInHostRef, CFStringRef k, CFPropertyListRef v) { std::lock_guard<std::mutex> g(gMutex); auto c = CFPropertyListCreateDeepCopy(nullptr, v, 0); CFDictionarySetValue(gStore, k, c); CFRelease(c); return 0; }
static OSStatus erase(AudioServerPlugInHostRef, CFStringRef) { return 0; }
static OSStatus request(AudioServerPlugInHostRef, AudioObjectID id, UInt64 a, void*) { std::lock_guard<std::mutex> g(gMutex); gChanges.push_back({id, a}); return 0; }
static AudioServerPlugInHostInterface gHost = {changed, load, store, erase, request};

static AudioObjectPropertyAddress at(UInt32 s, UInt32 scope = kAudioObjectPropertyScopeGlobal, UInt32 e = 0) { return {s, scope, e}; }
static bool read(AudioObjectID id, AudioObjectPropertyAddress a, std::vector<uint8_t>& v, UInt32 qs = 0, const void* q = nullptr) {
    UInt32 n = 0, used = 0; if ((*d)->GetPropertyDataSize(d, id, 0, &a, qs, q, &n)) return false; v.assign(n, 0xAA); if ((*d)->GetPropertyData(d, id, 0, &a, qs, q, n, &used, v.data())) return false; return used == n;
}
template <class T> static T one(AudioObjectID id, AudioObjectPropertyAddress a, T missing = T()) { std::vector<uint8_t> v; if (!read(id, a, v) || v.size() != sizeof(T)) return missing; T t; std::memcpy(&t, v.data(), sizeof t); return t; }
static std::vector<AudioObjectID> ids(AudioObjectID id, AudioObjectPropertyAddress a) { std::vector<uint8_t> v; read(id, a, v); std::vector<AudioObjectID> r(v.size() / 4); std::memcpy(r.data(), v.data(), r.size() * 4); return r; }
static std::string text(AudioObjectID id, AudioObjectPropertyAddress a) { CFStringRef s = one<CFStringRef>(id, a); char c[200] = ""; if (s) { CFStringGetCString(s, c, sizeof c, kCFStringEncodingUTF8); CFRelease(s); } return c; }

static void need(AudioObjectID id, const char* what, std::vector<UInt32> global, std::vector<UInt32> sided = {}) {
    std::string bad; for (auto s : global) { std::vector<uint8_t> v; auto a = at(s); Boolean set; if (!(*d)->HasProperty(d, id, 0, &a) || !read(id, a, v) || (*d)->IsPropertySettable(d, id, 0, &a, &set)) bad += " " + code(s); }
    for (auto s : sided) for (UInt32 scope : {kAudioObjectPropertyScopeInput, kAudioObjectPropertyScopeOutput}) { std::vector<uint8_t> v; if (!read(id, at(s, scope), v)) bad += " " + code(s) + "/" + code(scope); }
    auto junk = at('zzzz'); UInt32 n; if ((*d)->HasProperty(d, id, 0, &junk) || (*d)->GetPropertyDataSize(d, id, 0, &junk, 0, nullptr, &n) != kAudioHardwareUnknownPropertyError) bad += " (accepts unknown)";
    check(bad.empty(), std::string(what) + ": every required property answers" + bad);
}

static void properties() {
    std::printf("Objects\n"); need(kAudioObjectPlugInObject, "plug-in", {kAudioObjectPropertyBaseClass, kAudioObjectPropertyClass, kAudioObjectPropertyOwner, kAudioObjectPropertyManufacturer, kAudioObjectPropertyOwnedObjects, kAudioPlugInPropertyDeviceList, kAudioPlugInPropertyTranslateUIDToDevice, kAudioPlugInPropertyResourceBundle});
    for (auto dev : ids(1, at(kAudioPlugInPropertyDeviceList))) {
        std::string n = text(dev, at(kAudioObjectPropertyName)); auto in = ids(dev, at(kAudioDevicePropertyStreams, kAudioObjectPropertyScopeInput)), out = ids(dev, at(kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput)), ctl = ids(dev, at(kAudioObjectPropertyControlList));
        need(dev, n.c_str(), {kAudioObjectPropertyBaseClass, kAudioObjectPropertyClass, kAudioObjectPropertyOwner, kAudioObjectPropertyName, kAudioObjectPropertyManufacturer, kAudioObjectPropertyOwnedObjects, kAudioDevicePropertyDeviceUID, kAudioDevicePropertyModelUID, kAudioDevicePropertyTransportType, kAudioDevicePropertyRelatedDevices, kAudioDevicePropertyClockDomain, kAudioDevicePropertyDeviceIsAlive, kAudioDevicePropertyDeviceIsRunning, kAudioDevicePropertyStreams, kAudioObjectPropertyControlList, kAudioDevicePropertyNominalSampleRate, kAudioDevicePropertyAvailableNominalSampleRates, kAudioDevicePropertyIsHidden, kAudioDevicePropertyZeroTimeStampPeriod},
             {kAudioDevicePropertyDeviceCanBeDefaultDevice, kAudioDevicePropertyDeviceCanBeDefaultSystemDevice, kAudioDevicePropertyLatency, kAudioDevicePropertySafetyOffset, kAudioDevicePropertyPreferredChannelsForStereo, kAudioDevicePropertyPreferredChannelLayout});
        for (auto s : {in[0], out[0]}) need(s, "  stream", {kAudioObjectPropertyBaseClass, kAudioObjectPropertyClass, kAudioObjectPropertyOwner, kAudioObjectPropertyOwnedObjects, kAudioStreamPropertyIsActive, kAudioStreamPropertyDirection, kAudioStreamPropertyTerminalType, kAudioStreamPropertyStartingChannel, kAudioStreamPropertyLatency, kAudioStreamPropertyVirtualFormat, kAudioStreamPropertyPhysicalFormat, kAudioStreamPropertyAvailableVirtualFormats, kAudioStreamPropertyAvailablePhysicalFormats});
        const UInt32 mi = one<UInt32>(dev, at(kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeInput)), mo = one<UInt32>(dev, at(kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput));
        if (n.find("C400") != std::string::npos || n.find("C600") != std::string::npos) check(mi == 165 && mo == 120, fmt("  safety margin: input %u, output %u frames", mi, mo)); else if (n.find("Pro") != std::string::npos) check(mi == 108 && mo == 75, fmt("  safety margin: input %u, output %u frames", mi, mo)); else check(mi == mo, fmt("  safety margin: %u frames both ways", mi));
        need(ctl[0], "  clock source", {kAudioObjectPropertyBaseClass, kAudioObjectPropertyClass, kAudioObjectPropertyOwner, kAudioControlPropertyScope, kAudioControlPropertyElement, kAudioSelectorControlPropertyCurrentItem, kAudioSelectorControlPropertyAvailableItems});
        auto fi = one<AudioStreamBasicDescription>(in[0], at(kAudioStreamPropertyVirtualFormat)), fo = one<AudioStreamBasicDescription>(out[0], at(kAudioStreamPropertyVirtualFormat));
        std::vector<uint8_t> v; UInt32 spdf = 'spdf'; CFStringRef name = nullptr; if (read(ctl[0], at(kAudioSelectorControlPropertyItemName), v, 4, &spdf)) std::memcpy(&name, v.data(), 8);
        check(name && CFEqual(name, CFSTR("S/PDIF")) && in.size() == 1 && out.size() == 1, fmt("  %u in / %u out at %.0f Hz, safety %u, latency %u, last input named \"%s\"", unsigned(fi.mChannelsPerFrame), unsigned(fo.mChannelsPerFrame), fi.mSampleRate, unsigned(one<UInt32>(dev, at(kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeInput))), unsigned(one<UInt32>(dev, at(kAudioDevicePropertyLatency, kAudioObjectPropertyScopeInput))), text(dev, at(kAudioObjectPropertyElementName, kAudioObjectPropertyScopeInput, fi.mChannelsPerFrame)).c_str()));
    }
}

static double gTicksPerNano = [] { mach_timebase_info_data_t i; mach_timebase_info(&i); return double(i.denom) / i.numer; }();

struct Result { bool started = false; uint64_t cycles = 0, breaks = 0, heard = 0, late = 0, holes = 0; double trip = -1, rate = 0; int seeds = 0; };

// One client with a buffer of `frames`, for `seconds`, on a real-time thread; timing as CoreAudio's: wake, read what is `safety` old,
// write what plays one buffer plus `safety` later.
static Result play(AudioObjectID dev, UInt32 frames, double seconds, bool cable) {
    Result r; const double rate = one<Float64>(dev, at(kAudioDevicePropertyNominalSampleRate)); const UInt32 si = one<UInt32>(dev, at(kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeInput)), so = one<UInt32>(dev, at(kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput));
    const UInt32 ci = one<AudioStreamBasicDescription>(ids(dev, at(kAudioDevicePropertyStreams, kAudioObjectPropertyScopeInput))[0], at(kAudioStreamPropertyVirtualFormat)).mChannelsPerFrame, co = one<AudioStreamBasicDescription>(ids(dev, at(kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput))[0], at(kAudioStreamPropertyVirtualFormat)).mChannelsPerFrame;
    r.started = (*d)->StartIO(d, dev, 1) == noErr; if (!r.started) return r;
    std::thread t([&] {
        const double ms = 1e6 * gTicksPerNano; thread_time_constraint_policy_data_t p = {uint32_t(ms), uint32_t(ms / 5), uint32_t(ms / 2), TRUE}; thread_policy_set(mach_thread_self(), THREAD_TIME_CONSTRAINT_POLICY, thread_policy_t(&p), THREAD_TIME_CONSTRAINT_POLICY_COUNT);
        std::vector<float> in(frames * ci), out(frames * co); double zs = 0, firstS = -1, perFrame = 1e9 / rate * gTicksPerNano, firstH = 0; UInt64 zh = 0, seed = 0; (*d)->GetZeroTimeStamp(d, dev, 1, &zs, &zh, &seed);
        double n = std::floor((zs + (double(mach_absolute_time()) - double(zh)) / perFrame) / frames + 2) * frames, last = -1, trip = -1; const double start = n; float lastV = -1; double lastBreak = -1e9;
        while (n - start < seconds * rate) {
            mach_wait_until(uint64_t(double(zh) + (n - zs) * perFrame));
            if ((double(mach_absolute_time()) - (double(zh) + (n - zs) * perFrame)) / perFrame > frames) r.late++;
            AudioServerPlugInIOCycleInfo c = {}; c.mInputTime.mSampleTime = n - si - frames; c.mOutputTime.mSampleTime = n + so + frames; c.mNominalIOBufferFrameSize = frames;
            (*d)->DoIOOperation(d, dev, 0, 1, kAudioServerPlugInIOOperationReadInput, frames, &c, in.data(), nullptr);
            for (UInt32 f = 0; f < frames; f++) {
                const float v = in[f * ci]; const double ts = c.mInputTime.mSampleTime + f;
                if (cable && n - start > rate / 2) {                       // the signal counts sample times: 0 to 4095, /8192
                    if (lastV >= 0) { double step = (v - lastV) * 8192; if (std::fabs(step - 1) > 0.25 && std::fabs(step + 4095) > 0.25) { r.breaks++; if (n - lastBreak > std::max(rate / 100, 2.0 * frames)) { r.holes++; if (r.holes <= 4) std::printf("       hole at %.3f s (read %.0f, expected %.0f)\n", (n - start) / rate, v * 8192.0, lastV * 8192.0 + 1); } lastBreak = n; } }
                    r.heard++; double sent = std::round(v * 8192), was = std::fmod(ts - sent, 4096); if (was < 0) was += 4096; trip = was; (void)last;
                    lastV = v;
                }
            }
            for (UInt32 f = 0; f < frames; f++) for (UInt32 k = 0; k < co; k++) out[f * co + k] = float(std::fmod(c.mOutputTime.mSampleTime + f, 4096) / 8192);
            (*d)->DoIOOperation(d, dev, 0, 1, kAudioServerPlugInIOOperationWriteMix, frames, &c, out.data(), nullptr);
            Float64 s; UInt64 h, e;
            if ((*d)->GetZeroTimeStamp(d, dev, 1, &s, &h, &e) == noErr) {
                if (e != seed) { seed = e; r.seeds++; zs = s; zh = h; perFrame = 1e9 / rate * gTicksPerNano; firstS = -1; n = std::floor((s + (double(mach_absolute_time()) - double(h)) / perFrame) / frames + 2) * frames; lastV = -1; continue; }
                if (s > zs) { perFrame = (double(h) - double(zh)) / (s - zs); if (firstS < 0) { firstS = s; firstH = double(h); } else r.rate = (s - firstS) / (double(h) - firstH) * 1e9 * gTicksPerNano; zs = s; zh = h; }
            }
            r.cycles++; n += frames;
        }
        r.trip = trip;                                                      // sample time read minus sample time written: what the unit adds
    });
    t.join(); (*d)->StopIO(d, dev, 1); return r;
}
static void applyChanges();
// The Ultra's limited modes, when the build has such units: UNITS="… ultra:bus ultra:cable:usb1"
static double entry(AudioObjectID dev, UInt32 sel, CFStringRef key) {
    auto p = one<CFPropertyListRef>(dev, at(sel)); double v = -1; if (!p) return v;
    if (auto n = CFDictionaryGetValue(CFDictionaryRef(p), key)) CFNumberGetValue(CFNumberRef(n), kCFNumberDoubleType, &v); CFRelease(p); return v;
}
static void modes(UInt32 frames, double seconds) {
    std::printf("Bus power and USB 1.1\n");
    for (auto dev : ids(1, at(kAudioPlugInPropertyDeviceList))) {
        const double power = entry(dev, 'ftMT', CFSTR("power")), off = entry(dev, 'ftMT', CFSTR("inputsOff"));
        auto streams = ids(dev, at(kAudioDevicePropertyStreams, kAudioObjectPropertyScopeInput)); const UInt32 ch = one<AudioStreamBasicDescription>(streams[0], at(kAudioStreamPropertyVirtualFormat)).mChannelsPerFrame;
        if (power == 2) check(off == (ch == 8 ? 0x3c : 0x0c) && (ch == 8 || ch == 6), fmt("on bus power: inputs 3-%d reported lost, still %u channels for macOS", ch == 8 ? 6 : 4, unsigned(ch)));
        if (power == 2 && ch == 6) {                                        // the C600: its button keys as the panel writes them
            const char* xml = "<plist><dict><key>knob</key><integer>5</integer><key>transport</key><array><integer>8</integer><integer>21</integer><integer>0</integer><integer>300</integer><integer>0</integer><integer>44</integer><integer>0</integer><integer>44</integer><integer>31</integer><integer>91</integer></array></dict></plist>";
            CFDataRef data = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(xml), CFIndex(strlen(xml))); auto in = CFPropertyListCreateWithData(nullptr, data, 0, nullptr, nullptr); auto sel = at('ftST'); (*d)->SetPropertyData(d, dev, 0, &sel, 0, nullptr, sizeof in, &in);
            auto out = CFDictionaryRef(one<CFPropertyListRef>(dev, sel)); auto keys = out ? CFArrayRef(CFDictionaryGetValue(out, CFSTR("transport"))) : nullptr; std::vector<int> v; for (CFIndex i = 0; keys && i < CFArrayGetCount(keys); i++) { int k = -1; CFNumberGetValue(CFNumberRef(CFArrayGetValueAtIndex(keys, i)), kCFNumberIntType, &k); v.push_back(k); }
            check(v == std::vector<int>({8, 21, 0, 0, 0, 44, 0, 44, 15, 91}) && entry(dev, 'ftST', CFSTR("knob")) == 5, "  C600 front panel: knob and keys written and read back; a key that does not exist becomes empty");
        }
        if (entry(dev, 'ftIN', CFSTR("usb1")) != 1) continue;
        std::vector<uint8_t> rates, items; read(dev, at(kAudioDevicePropertyAvailableNominalSampleRates), rates); auto ctl = ids(dev, at(kAudioObjectPropertyControlList));
        auto cur = at(kAudioSelectorControlPropertyCurrentItem), nominal = at(kAudioDevicePropertyNominalSampleRate); UInt32 spdf = 'spdf'; double fast = 96000, slow = 44100;
        const bool no = (*d)->SetPropertyData(d, ctl[0], 0, &cur, 0, nullptr, 4, &spdf) != noErr && (*d)->SetPropertyData(d, dev, 0, &nominal, 0, nullptr, 8, &fast) != noErr;
        check(ch == 2 && rates.size() == 2 * sizeof(AudioValueRange) && ctl.size() == 5 && ids(ctl[0], at(kAudioSelectorControlPropertyAvailableItems)).size() == 1 && no && off == 0xfc,
              fmt("on USB 1.1: %u channels, %zu rates, %zu controls, only the internal clock; 96 kHz and S/PDIF refused", unsigned(ch), rates.size() / sizeof(AudioValueRange), ctl.size()));
        Result x = play(dev, frames, seconds, true); (*d)->SetPropertyData(d, dev, 0, &nominal, 0, nullptr, 8, &slow); applyChanges(); Result y = play(dev, frames, seconds, true);
        check(x.started && y.started && !x.breaks && !y.breaks && x.heard && y.heard && one<Float64>(dev, nominal) == slow, fmt("  48 and 44.1 kHz through the cable: %llu and %llu bad samples, %llu and %llu late wake-ups; the emulated unit adds %.0f and %.0f samples; driver: %.0f late writes, %.0f late reads, %.0f gaps",
              x.breaks, y.breaks, x.late, y.late, x.trip, y.trip, entry(dev, 'ftDG', CFSTR("lateWrites")), entry(dev, 'ftDG', CFSTR("lateReads")), entry(dev, 'ftDG', CFSTR("gaps"))));
    }
}
static void applyChanges() { std::vector<Change> c; { std::lock_guard<std::mutex> g(gMutex); c.swap(gChanges); } for (auto& x : c) (*d)->PerformDeviceConfigurationChange(d, x.id, x.action, nullptr); }

// The Fast Track Pro as CoreAudio sees it, when the build has one: UNITS="… pro:cable"
static void plain(UInt32 frames, void (*hook)(const char*, uint16_t)) {
    AudioObjectID u = 0; for (auto x : ids(1, at(kAudioPlugInPropertyDeviceList))) if (text(x, at(kAudioDevicePropertyModelUID)) == "OpenAudioFT:pro") u = x; if (!u) return;
    std::printf("Fast Track Pro: streams that come and go\n");
    const auto in = kAudioObjectPropertyScopeInput, out = kAudioObjectPropertyScopeOutput;
    auto streams = [&](UInt32 scope) { return ids(u, at(kAudioDevicePropertyStreams, scope)); };
    auto channels = [&](UInt32 scope) { auto l = streams(scope); return l.empty() ? 0 : int(one<AudioStreamBasicDescription>(l[0], at(kAudioStreamPropertyVirtualFormat)).mChannelsPerFrame); };
    auto rates = [&] { std::vector<uint8_t> v; read(u, at(kAudioDevicePropertyAvailableNominalSampleRates), v); std::string t; for (size_t i = 0; i + sizeof(AudioValueRange) <= v.size(); i += sizeof(AudioValueRange)) { AudioValueRange x; std::memcpy(&x, &v[i], sizeof x); t += fmt("%.0f ", x.mMinimum); } return t; };
    auto set = [&](const char* keys) { const std::string xml = std::string("<plist><dict>") + keys + "</dict></plist>"; CFDataRef b = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(xml.data()), CFIndex(xml.size())); CFPropertyListRef p = CFPropertyListCreateWithData(nullptr, b, 0, nullptr, nullptr); auto a = at('ftST'); (*d)->SetPropertyData(d, u, 0, &a, 0, nullptr, sizeof p, &p); CFRelease(p); CFRelease(b); usleep(50000); applyChanges(); };
    auto is = [&](int i, int o, const char* want) { return channels(in) == i && channels(out) == o && rates() == want && ids(u, at(kAudioObjectPropertyControlList)).size() == size_t(1 + 2 * o) && streams(in).size() == size_t(i > 0) && streams(out).size() == size_t(o > 0); };
    auto rate = at(kAudioDevicePropertyNominalSampleRate); auto name = [&](UInt32 scope, UInt32 e) { return text(u, at(kAudioObjectPropertyElementName, scope, e)); };
    auto setRate = [&](double v) { const bool ok = (*d)->SetPropertyData(d, u, 0, &rate, 0, nullptr, 8, &v) == noErr; applyChanges(); return ok && one<Float64>(u, rate) == v; };
    { const bool shape = is(2, 4, "44100 48000 ") && name(out, 4) == "Output 4 (S/PDIF R)" && name(in, 2) == "Input 2"; const bool no = !setRate(96000); Result a = play(u, frames, 2, true); const bool r44 = setRate(44100); Result b = play(u, frames, 2, true);
      check(shape && no && r44 && a.started && b.started && a.heard && b.heard && !a.breaks && !b.breaks, fmt("24-bit, 2 in / 4 out: only 44.1 and 48 kHz offered, 96 refused; both play through the cable: %llu and %llu bad samples, %llu and %llu late wake-ups", a.breaks, b.breaks, a.late, b.late)); setRate(48000); }
    { set("<key>out34</key><false/><key>in1</key><false/><key>in2</key><false/>"); const bool one2 = is(0, 2, "44100 48000 88200 96000 ") && setRate(96000); AudioObjectID ctl = ids(u, at(kAudioObjectPropertyControlList))[0]; (void)ctl;
      const bool ran = (*d)->StartIO(d, u, 1) == noErr; if (ran) { usleep(300000); (*d)->StopIO(d, u, 1); }
      set("<key>out12</key><false/>"); const bool refused = is(0, 2, "44100 48000 88200 96000 "); set("<key>out12</key><false/><key>in1</key><true/><key>in2</key><true/>"); const bool input = is(2, 0, "44100 48000 88200 96000 ") && one<Float64>(u, rate) == 96000;
      set("<key>out12</key><true/><key>out34</key><true/>"); check(one2 && ran && refused && input && is(2, 4, "44100 48000 ") && one<Float64>(u, rate) == 48000, "one pair alone goes to 96 kHz, output or input; nothing at all is refused; back to 2 in / 4 out it falls to 48 kHz"); }
    { set("<key>spdifIn</key><true/>"); const bool four24 = is(2, 4, "44100 48000 "); set("<key>spdifIn</key><true/><key>deep</key><false/>"); auto clk = ids(u, at(kAudioObjectPropertyControlList))[0];
      const bool shape = is(4, 4, "48000 ") && name(in, 3) == "S/PDIF L" && one<UInt32>(clk, at(kAudioSelectorControlPropertyCurrentItem)) == 'spdf'; Result a = play(u, frames, 2, true);
      set("<key>spdifIn</key><false/><key>deep</key><true/>"); check(four24 && shape && a.started && a.heard && !a.breaks && one<UInt32>(clk, at(kAudioSelectorControlPropertyCurrentItem)) == 'int ', fmt("S/PDIF in: refused as a fourth 24-bit pair; in 16-bit 4 in / 4 out, it is the clock and sets the rate; %llu bad samples through the cable", a.breaks)); }
    { auto o = streams(out)[0]; std::vector<uint8_t> v; read(o, at(kAudioStreamPropertyAvailablePhysicalFormats), v); int coded = 0; AudioStreamBasicDescription ac3 = {}, sound = one<AudioStreamBasicDescription>(o, at(kAudioStreamPropertyPhysicalFormat));
      for (size_t i = 0; i + sizeof(AudioStreamRangedDescription) <= v.size(); i += sizeof(AudioStreamRangedDescription)) { AudioStreamRangedDescription x; std::memcpy(&x, &v[i], sizeof x); if (x.mFormat.mFormatID == kAudioFormat60958AC3) { coded++; ac3 = x.mFormat; } }
      auto phys = at(kAudioStreamPropertyPhysicalFormat); const bool took = (*d)->SetPropertyData(d, o, 0, &phys, 0, nullptr, sizeof ac3, &ac3) == noErr; applyChanges(); auto now = one<AudioStreamBasicDescription>(o, at(kAudioStreamPropertyVirtualFormat));
      const bool ran = (*d)->StartIO(d, u, 1) == noErr; std::vector<int16_t> burst(2 * 512, 0x1234); double zs = 0; UInt64 zh = 0, seed = 0; bool wrote = ran && (*d)->GetZeroTimeStamp(d, u, 1, &zs, &zh, &seed) == noErr;
      AudioServerPlugInIOCycleInfo c = {}; c.mOutputTime.mSampleTime = zs + 9600; wrote = wrote && (*d)->DoIOOperation(d, u, o, 1, kAudioServerPlugInIOOperationWriteMix, 512, &c, burst.data(), nullptr) == noErr; usleep(100000); if (ran) (*d)->StopIO(d, u, 1);
      const size_t controls = ids(u, at(kAudioObjectPropertyControlList)).size(); const bool back = (*d)->SetPropertyData(d, o, 0, &phys, 0, nullptr, sizeof sound, &sound) == noErr; applyChanges(); Result a = play(u, frames, 2, true);
      check(coded == 2 && took && now.mFormatID == kAudioFormat60958AC3 && now.mChannelsPerFrame == 2 && now.mBitsPerChannel == 16 && controls == 1 && wrote && back && is(2, 4, "44100 48000 ") && a.heard && !a.breaks, fmt("AC-3: %d formats offered; chosen, played, then sound again with %llu bad samples", coded, a.breaks)); }
    if (hook) { set("<key>out34</key><false/>"); usleep(1500000); const std::string uid = text(u, at(kAudioDevicePropertyDeviceUID)); hook(uid.c_str(), 0); hook(uid.c_str(), 0x2012); usleep(600000); u = ids(1, at(kAudioPlugInPropertyDeviceList)).back();
      check(is(2, 2, "44100 48000 "), "unplugged and plugged in again: the streams chosen come back from storage"); }
}

// A real plain unit through the release plug-in, nothing installed. The only sound: clicks of 8 samples at -20 dB on output 1, never the ramp.
struct Quiet { bool started = false; int sent = 0, heard = 0; long differ = 0; double least = 1e9, most = -1, peak = 0, second = 0, late = 0, gaps = 0, restarts = 0, slow = 0; std::string when; };
static UInt32 gFrames = 256;                      // the client's buffer size, first number on the command line
static Quiet clicks(AudioObjectID dev, double seconds) {
    Quiet q; const double rate = one<Float64>(dev, at(kAudioDevicePropertyNominalSampleRate)); auto chans = [&](UInt32 scope) { auto l = ids(dev, at(kAudioDevicePropertyStreams, scope)); return l.empty() ? UInt32(0) : one<AudioStreamBasicDescription>(l[0], at(kAudioStreamPropertyVirtualFormat)).mChannelsPerFrame; };
    const UInt32 ci = chans(kAudioObjectPropertyScopeInput), co = chans(kAudioObjectPropertyScopeOutput), frames = gFrames; const UInt32 si = one<UInt32>(dev, at(kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeInput)), so = one<UInt32>(dev, at(kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput));
    q.started = (*d)->StartIO(d, dev, 1) == noErr; if (!q.started) return q; const int64_t gap = int64_t(rate / 5);
    const double late = entry(dev, 'ftDG', CFSTR("lateWrites")) + entry(dev, 'ftDG', CFSTR("lateReads")), gaps = entry(dev, 'ftDG', CFSTR("gaps")), again = entry(dev, 'ftDG', CFSTR("restarts"));      // every start counts from 0 again
    double waits = entry(dev, 'ftDG', CFSTR("waits"));
    std::thread t([&] {
        const double ms = 1e6 * gTicksPerNano; thread_time_constraint_policy_data_t p = {uint32_t(5 * ms), uint32_t(ms), uint32_t(3 * ms), TRUE}; thread_policy_set(mach_thread_self(), THREAD_TIME_CONSTRAINT_POLICY, thread_policy_t(&p), THREAD_TIME_CONSTRAINT_POLICY_COUNT);
        double zs = 0, perFrame = 1e9 / rate * gTicksPerNano; UInt64 zh = 0, seed = 0; (*d)->GetZeroTimeStamp(d, dev, 1, &zs, &zh, &seed); std::vector<float> in(frames * ci), out(frames * co);
        double n = std::floor((zs + (double(mach_absolute_time()) - double(zh)) / perFrame) / frames + 2) * frames; const double start = n; int64_t lastHeard = -1; double before[2] = {};
        while (n - start < seconds * rate) {
            const double due = double(zh) + (n - zs) * perFrame; mach_wait_until(uint64_t(due)); q.slow = std::max(q.slow, (double(mach_absolute_time()) - due) / gTicksPerNano / 1e6); AudioServerPlugInIOCycleInfo c = {}; c.mInputTime.mSampleTime = n - si - frames; c.mOutputTime.mSampleTime = n + so + frames;
            if (ci) { (*d)->DoIOOperation(d, dev, 0, 1, kAudioServerPlugInIOOperationReadInput, frames, &c, in.data(), nullptr);
                for (UInt32 f = 0; f < frames; f++) { const double v = std::fabs(in[f * ci]); const int64_t ts = int64_t(c.mInputTime.mSampleTime) + f; if (n - start < rate / 2) continue; q.peak = std::max(q.peak, v); if (ci > 1) { q.second = std::max(q.second, double(std::fabs(in[f * ci + 1]))); q.differ += in[f * ci] != in[f * ci + 1]; } if (v > 0.01 && ts / gap != lastHeard) { lastHeard = ts / gap; q.heard++; q.least = std::min(q.least, double(ts % gap)); q.most = std::max(q.most, double(ts % gap)); } } }
            std::fill(out.begin(), out.end(), 0.f);
            for (UInt32 f = 0; co && f < frames; f++) { const int64_t ts = int64_t(c.mOutputTime.mSampleTime) + f; if (n - start > rate / 2 && ts % gap < 8) { out[f * co] = .1f; q.sent += ts % gap == 0; } }
            if (co) (*d)->DoIOOperation(d, dev, 0, 1, kAudioServerPlugInIOOperationWriteMix, frames, &c, out.data(), nullptr);
            Float64 z; UInt64 h, e; if ((*d)->GetZeroTimeStamp(d, dev, 1, &z, &h, &e) == noErr) { if (z > zs && e == seed) perFrame = (double(h) - double(zh)) / (z - zs); if (e != seed) n = std::floor((z + (double(mach_absolute_time()) - double(h)) / perFrame) / frames + 2) * frames; zs = z; zh = h; seed = e; }
            { static const CFStringRef k[] = {CFSTR("lateReads"), CFSTR("lateWrites")}; for (int i = 0; i < 2; i++) { const double v = entry(dev, 'ftDG', k[i]); if (n > start && v > before[i] && q.when.size() < 1500) q.when += i ? fmt(" write at %.3f s", (n - start) / rate) : fmt("\n         read at %.3f s: %.0f frames missing, newest packet %.2f ms old, zero time %.3f s", (n - start) / rate, entry(dev, 'ftDG', CFSTR("lateBy")), entry(dev, 'ftDG', CFSTR("lateAge")) / 1000, (zs - start) / rate); before[i] = v; } }
            if (const double w = entry(dev, 'ftDG', CFSTR("waits")); w > waits) { waits = w; if (n > start && q.when.size() < 1500) q.when += fmt("\n         waited at %.3f s: %.0f frames missing, took %.2f ms", (n - start) / rate, entry(dev, 'ftDG', CFSTR("waitBy")), entry(dev, 'ftDG', CFSTR("waitTook")) / 1000); }
            n += frames;
        }
    });
    t.join(); q.late = entry(dev, 'ftDG', CFSTR("lateWrites")) + entry(dev, 'ftDG', CFSTR("lateReads")) - late; q.gaps = entry(dev, 'ftDG', CFSTR("gaps")) - gaps; q.restarts = entry(dev, 'ftDG', CFSTR("restarts")) - again; (*d)->StopIO(d, dev, 1); return q;
}
static void choose(AudioObjectID u, const char* keys) {      // some of the unit's settings, as the panel sends them
    const std::string xml = std::string("<plist><dict>") + keys + "</dict></plist>"; CFDataRef b = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(xml.data()), CFIndex(xml.size())); CFPropertyListRef p = CFPropertyListCreateWithData(nullptr, b, 0, nullptr, nullptr);
    auto a = at('ftST'); (*d)->SetPropertyData(d, u, 0, &a, 0, nullptr, sizeof p, &p); CFRelease(p); CFRelease(b); usleep(100000); applyChanges();
}
// The two analog inputs apart, as M-Audio's driver: one alone is heard on both channels. Needs a cable from output 1 to input 1 and nothing on input 2.
static void inputs(AudioObjectID u) {
    struct { const char *what, *keys; bool heard, same; } c[] = {{"both inputs", "<key>in1</key><true/><key>in2</key><true/>", true, false}, {"input 1 alone", "<key>in1</key><true/><key>in2</key><false/>", true, true},
        {"input 2 alone", "<key>in1</key><false/><key>in2</key><true/>", false, true}, {"both inputs again", "<key>in1</key><true/><key>in2</key><true/>", true, false}};
    for (auto& x : c) { choose(u, x.keys); const Quiet q = clicks(u, 3); const double a = 20 * std::log10(q.peak + 1e-9), b = 20 * std::log10(q.second + 1e-9);
        check(q.started && (x.heard ? q.heard >= q.sent - 1 && q.sent > 5 : q.heard == 0) && (q.differ == 0) == x.same && q.peak > 0 && q.second > 0 && !q.late && !q.gaps,
              fmt("%s: %d of %d clicks on channel 1, peaks %.1f and %.1f dB, %ld samples differ between the channels, late %.0f", x.what, q.heard, q.sent, a, b, q.differ, q.late)); }
}
static void real(bool sweep, double hold, bool apart) {      // hold: only the first case, this many seconds
    AudioObjectID u = 0; for (auto x : ids(1, at(kAudioPlugInPropertyDeviceList))) if (text(x, at(kAudioDevicePropertyModelUID)) == "OpenAudioFT:pro") u = x; check(u != 0, "a real Fast Track Pro is connected"); if (!u) return;
    {   // On arrival, before any program uses it, the unit is ours alone: in the driver's configuration, macOS's own sound driver gone.
        auto alone = [] { bool ours = false, apple = false; io_iterator_t it = 0; IORegistryCreateIterator(kIOMasterPortDefault, kIOServicePlane, kIORegistryIterateRecursively, &it);
            while (io_service_t s = IOIteratorNext(it)) { int pid = 0, conf = 0; io_name_t cls = ""; IOObjectGetClass(s, cls); const bool sound = !std::strcmp(cls, "AppleUSBAudioDevice");
                if (sound || !std::strcmp(cls, "IOUSBHostDevice")) { auto n = [&](CFStringRef k, int& v) { if (auto c = CFNumberRef(IORegistryEntrySearchCFProperty(s, kIOServicePlane, k, nullptr, kIORegistryIterateRecursively | kIORegistryIterateParents))) { CFNumberGetValue(c, kCFNumberIntType, &v); CFRelease(c); } };
                    n(CFSTR("idProduct"), pid); n(CFSTR("kUSBCurrentConfiguration"), conf); if (pid == 0x2012) { if (sound) apple = true; else ours = conf == 2; } }
                IOObjectRelease(s); }
            IOObjectRelease(it); return ours && !apple; };
        const uint64_t t0 = mach_absolute_time(); bool ok = false; for (int i = 0; i < 100 && !ok; i++) { ok = alone(); if (!ok) usleep(50000); }
        check(ok, fmt("taken from macOS's own driver on arrival, before any use (%.1f s)", double(mach_absolute_time() - t0) / gTicksPerNano / 1e9)); if (!ok) return;
    }
    {   // While sound runs a rate change resets the unit, away for 80 ms: two changes about 4 s apart, nine times. A driver that looked 4 s after a reset whether the unit had left
        // lost the device in this test (2026-12-27); ours does as M-Audio's now and does not look. Silent.
        auto rate = at(kAudioDevicePropertyNominalSampleRate); int done = 0, all = 0; bool stays = true; auto to = [&](double v) { (*d)->SetPropertyData(d, u, 0, &rate, 0, nullptr, 8, &v); applyChanges(); };
        if (sweep) { (*d)->StartIO(d, u, 1); sleep(1); }
        for (int g = 3900; sweep && g <= 4020 && stays; g += 15) { all++; const uint64_t t0 = mach_absolute_time(); to(44100); mach_wait_until(t0 + uint64_t(g * 1e6 * gTicksPerNano)); to(48000); sleep(2); auto l = ids(1, at(kAudioPlugInPropertyDeviceList)); stays = l.size() == 1 && l[0] == u; done += stays; }
        if (sweep && stays) (*d)->StopIO(d, u, 1); if (sweep) check(stays, fmt("rate changed twice, about 4 s apart, while playing: %d of %d times still the same device", done, all)); if (!stays) return;
    }
    if (apart) return inputs(u);
    struct Case { const char *what, *keys; double rate; bool loop; }; static const Case cases[] = {
        {"24-bit, 2 in / 4 out", "", 48000, true}, {"24-bit, 2 in / 4 out", "", 44100, true}, {"24-bit, outputs 1/2 only", "<key>out34</key><false/><key>in1</key><false/><key>in2</key><false/>", 96000, false}, {"24-bit, inputs only", "<key>out12</key><false/><key>in1</key><true/><key>in2</key><true/>", 96000, false},
        {"16-bit, 4 in / 4 out, S/PDIF clock", "<key>out12</key><true/><key>out34</key><true/><key>spdifIn</key><true/><key>deep</key><false/>", 0, true}, {"24-bit, 2 in / 4 out again", "<key>spdifIn</key><false/><key>deep</key><true/>", 48000, true}};
    if (const char* m = getenv("MARGIN")) {          // MARGIN=ms: both safety margins, as the panel's setting; prints what a program waits from its input to its output
        const double ms = atof(m); CFNumberRef v = CFNumberCreate(nullptr, kCFNumberDoubleType, &ms); const void *k[] = {CFSTR("marginMs")}, *w[] = {v}; CFPropertyListRef p = CFDictionaryCreate(nullptr, k, w, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        auto a = at('ftST'); (*d)->SetPropertyData(d, u, 0, &a, 0, nullptr, sizeof p, &p); CFRelease(p); CFRelease(v); usleep(200000); applyChanges();
        const UInt32 si = one<UInt32>(u, at(kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeInput)), so = one<UInt32>(u, at(kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput)); const double r = one<Float64>(u, at(kAudioDevicePropertyNominalSampleRate));
        std::printf("margins %u in, %u out at %.0f Hz; two buffers and both margins %.2f ms, before the unit's own delay\n", unsigned(si), unsigned(so), r, (2 * gFrames + si + so) / r * 1000);
    }
    for (auto& c : cases) {
        if (*c.keys) { choose(u, c.keys); applyChanges(); }
        auto rate = at(kAudioDevicePropertyNominalSampleRate); if (c.rate > 0 && one<Float64>(u, rate) != c.rate) { (*d)->SetPropertyData(d, u, 0, &rate, 0, nullptr, 8, &c.rate); applyChanges(); }
        if (!c.rate) { clicks(u, 1.5); usleep(300000); applyChanges(); }                              // the source's rate is only known once it plays
        Quiet q = clicks(u, hold > 0 ? hold : 3); const double now = one<Float64>(u, rate);
        check(q.started && !q.gaps && !q.late && !q.restarts && (!c.rate || now == c.rate) && (!c.loop || (q.sent > 5 && q.heard >= q.sent - 1 && q.most - q.least <= 2)),
              fmt("%s, %.0f Hz, %u samples: %d clicks sent, %d heard after %.0f-%.0f samples, input peak %.1f dB; gaps %.0f, late %.0f, restarts %.0f, locked %.0f; this program woke at most %.2f ms late%s", c.what, now, unsigned(gFrames), q.sent, q.heard, q.heard ? q.least : 0, q.heard ? q.most : 0, 20 * std::log10(q.peak + 1e-9), q.gaps, q.late, q.restarts, entry(u, 'ftMT', CFSTR("locked")), q.slow, q.when.c_str())); std::fflush(stdout); if (hold > 0) break;
    }
}

int main(int argc, char** argv) {
    if (argc < 2) return 2; const UInt32 frames = argc > 2 ? UInt32(std::atoi(argv[2])) : 64; const double seconds = argc > 3 ? std::atof(argv[3]) : 5;
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(argv[1]), CFIndex(strlen(argv[1])), true); CFBundleRef b = CFBundleCreate(nullptr, url); if (!b || !CFBundleLoadExecutable(b)) { std::printf("cannot load\n"); return 2; }
    auto create = reinterpret_cast<void* (*)(CFAllocatorRef, CFUUIDRef)>(CFBundleGetFunctionPointerForName(b, CFSTR("OpenAudioFTMAUSB_Create"))); d = create ? static_cast<Driver>(create(nullptr, kAudioServerPlugInTypeUUID)) : nullptr;
    void* same = nullptr; check(d && (*d)->QueryInterface(d, CFUUIDGetUUIDBytes(kAudioServerPlugInDriverInterfaceUUID), &same) == S_OK && same == d, "factory and interface"); if (!d) return 1;
    check((*d)->Initialize(d, &gHost) == noErr, "initialize"); usleep(1200000); auto list = ids(1, at(kAudioPlugInPropertyDeviceList)); check(list.size() >= (argc > 4 && !std::strcmp(argv[4], "real") ? 1u : 2u) && gNotes > 0, fmt("%zu units announced", list.size()));
    if (argc > 4 && !std::strcmp(argv[4], "real")) { gFrames = UInt32(std::max(16, atoi(argv[2]))); real(argc > 5 && !std::strcmp(argv[5], "sweep"), argc > 6 && !std::strcmp(argv[5], "hold") ? atof(argv[6]) : 0, argc > 5 && !std::strcmp(argv[5], "inputs")); std::printf("\n%d passed, %d failed\n", gPassed, gFailed); return gFailed ? 1 : 0; }     // the real unit, quiet clicks only
    if (list.size() < 2) return 1;
    for (auto x : list) { const std::string u = text(x, at(kAudioDevicePropertyDeviceUID)); if (u.size() < 11 || u.find(":emulated") == std::string::npos) { std::printf("STOP: %s is not an emulated unit; these checks play loud signals\n", u.c_str()); return 2; } }
    if (argc > 4 && !std::strcmp(argv[4], "pro")) { plain(frames, reinterpret_cast<void (*)(const char*, uint16_t)>(CFBundleGetFunctionPointerForName(b, CFSTR("OpenAudioFTMAUSB_Test")))); std::printf("\n%d passed, %d failed\n", gPassed, gFailed); return gFailed ? 1 : 0; }     // only the Fast Track Pro
    if (argc > 4 && !std::strcmp(argv[4], "modes")) { modes(frames, seconds); return gFailed ? 1 : 0; }     // only the Ultra's limited modes
    properties();
    std::printf("Audio in real time\n"); const AudioObjectID a = list[0], c = list[1];
    for (double rate : {48000., 96000., 44100.}) {
        auto p = at(kAudioDevicePropertyNominalSampleRate); if (rate != one<Float64>(a, p)) { (*d)->SetPropertyData(d, a, 0, &p, 0, nullptr, 8, &rate); applyChanges(); }
        Result r = play(a, frames, seconds, true); const UInt32 si = one<UInt32>(a, at(kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeInput));
        check(r.started && r.breaks == 0 && double(r.heard) > (seconds - 1) * rate && one<Float64>(a, p) == rate, fmt("%.0f Hz, %u samples, %.0f s: %llu samples came back through the cable, %llu bad samples in %llu holes, %llu late wake-ups, %d restarts", rate, unsigned(frames), seconds, r.heard, r.breaks, r.holes, r.late, r.seeds));
        std::printf("       measured rate %.2f Hz; the emulated unit adds %.0f samples; client round trip %.0f samples = %.2f ms\n", r.rate, r.trip, r.trip + 2 * frames + 2 * si, (r.trip + 2 * frames + 2 * si) / rate * 1000);
    }
    { Result x, y; std::thread t([&] { y = play(c, 128, seconds, false); }); x = play(a, frames, seconds, true); t.join(); check(x.started && y.started && x.breaks == 0, fmt("both units at once: %llu breaks, the second ran %llu cycles", x.breaks, y.cycles)); }
    { auto clk = ids(a, at(kAudioObjectPropertyControlList))[0]; auto cur = at(kAudioSelectorControlPropertyCurrentItem); UInt32 v = 'spdf'; Result r; std::thread t([&] { r = play(a, frames, 4, true); });
      usleep(1500000); (*d)->SetPropertyData(d, clk, 0, &cur, 0, nullptr, 4, &v); usleep(1000000); bool ext = one<UInt32>(clk, cur) == 'spdf'; v = 'int '; (*d)->SetPropertyData(d, clk, 0, &cur, 0, nullptr, 4, &v); t.join();
      check(ext && one<UInt32>(clk, cur) == 'int ' && r.seeds >= 2, fmt("clock source changed twice while playing: %d new timelines, IO went on (%llu cycles)", r.seeds, r.cycles)); applyChanges(); }
    for (int i = 0; i < 20; i++) { play(a, frames, 0.02, false); } Result q = play(a, frames, 2, true); check(q.started && q.breaks == 0, "20 quick starts and stops, then clean audio");
    modes(frames, seconds);
    auto hook = reinterpret_cast<void (*)(const char*, uint16_t)>(CFBundleGetFunctionPointerForName(b, CFSTR("OpenAudioFTMAUSB_Test")));
    plain(frames, nullptr);
    if (hook) {
        Result h; std::thread s([&] { h = play(a, frames, 6, true); }); usleep(1500000); hook("hold", 20); usleep(1000000); hook("hold", 80); usleep(1500000); hook("wake", 1); s.join();
        check(h.started && h.seeds == 2 && h.holes <= 4, fmt("USB thread frozen 20 ms, then 80 ms, then a wake from sleep: %d new timelines, %llu holes, IO went on (%llu cycles)", h.seeds, h.holes, h.cycles));
        Result c2 = play(a, frames, 2, true); check(c2.started && c2.breaks == 0, "  and clean audio afterwards");
        std::string uid = text(a, at(kAudioDevicePropertyDeviceUID)); Result r; std::thread t([&] { r = play(a, frames, 3, false); }); usleep(1000000); int before = gNotes; hook(uid.c_str(), 0); t.join();
        auto now = ids(1, at(kAudioPlugInPropertyDeviceList)); auto p = at(kAudioObjectPropertyName); check(now.size() == list.size() - 1 && gNotes > before && !(*d)->HasProperty(d, a, 0, &p) && (*d)->StartIO(d, a, 1) != noErr, "unit pulled out while playing: gone from the list, its old id refused, no crash");
        hook(uid.c_str(), 0x2031); usleep(800000); now = ids(1, at(kAudioPlugInPropertyDeviceList)); Result z = now.empty() ? Result() : play(now.back(), frames, 2, true);
        check(now.size() == list.size() && now.back() != a && z.started && z.breaks == 0, fmt("a C600 plugged in: new id, clean audio (%zu of %zu devices, started %d, %d breaks)", now.size(), list.size(), int(z.started), int(z.breaks)));
        for (int i = 0; i < 30; i++) { hook("flap", 0x2081); hook("flap", 0); } check(ids(1, at(kAudioPlugInPropertyDeviceList)).size() == list.size(), "30 quick arrivals and departures");
    }
    std::printf("The mix, through CoreAudio\n");
    {
        if (hook) { hook("OpenAudioFT:ftu8r:mixtest", 0x2081); usleep(800000); }     // a fresh 8R with the cable
        AudioObjectID u = 0; for (auto x : ids(1, at(kAudioPlugInPropertyDeviceList))) if (text(x, at(kAudioDevicePropertyDeviceUID)) == "OpenAudioFT:ftu8r:mixtest") u = x;
        if (!u) { check(false, "no 8R to try the mix on"); return 1; } std::vector<uint8_t> raw;
        auto plist = [&](UInt32 sel) { CFPropertyListRef p = one<CFPropertyListRef>(u, at(sel)); return p; };
        auto put = [&](UInt32 sel, CFPropertyListRef p) { auto a2 = at(sel); return (*d)->SetPropertyData(d, u, 0, &a2, 0, nullptr, sizeof p, &p); };
        auto num = [](CFDictionaryRef dd, const char* path) {                     // "mixes.0.level"
            CFTypeRef x = dd; char buf[200]; std::strcpy(buf, path);
            for (char* k = std::strtok(buf, "."); k && x; k = std::strtok(nullptr, ".")) {
                if (CFGetTypeID(x) == CFArrayGetTypeID()) { CFIndex i = std::atoi(k); x = i < CFArrayGetCount(CFArrayRef(x)) ? CFArrayGetValueAtIndex(CFArrayRef(x), i) : nullptr; }
                else { CFStringRef s = CFStringCreateWithCString(nullptr, k, kCFStringEncodingUTF8); x = CFDictionaryGetValue(CFDictionaryRef(x), s); CFRelease(s); }
            }
            double v = -9999; if (x && CFGetTypeID(x) == CFNumberGetTypeID()) CFNumberGetValue(CFNumberRef(x), kCFNumberDoubleType, &v); else if (x && CFGetTypeID(x) == CFBooleanGetTypeID()) v = CFBooleanGetValue(CFBooleanRef(x)); return v;
        };
        auto patch = [](const char* json) { CFDataRef dd = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(json), CFIndex(strlen(json))); auto p = CFPropertyListCreateWithData(nullptr, dd, 0, nullptr, nullptr); CFRelease(dd); return p; };
        read(u, at(kAudioObjectPropertyCustomPropertyInfoList), raw); auto info = CFDictionaryRef(plist('ftIN'));
        check(raw.size() == 7 * sizeof(AudioServerPlugInCustomPropertyInfo) && info && num(info, "mixes") == 4 && num(info, "firstDaw") == 8, fmt("7 panel properties; info: %.0f mixes, DAW sources from %.0f", num(info, "mixes"), num(info, "firstDaw")));
        Result r; std::thread t([&] { r = play(u, frames, 6, true); }); usleep(1500000);
        auto m0 = CFDictionaryRef(plist('ftMT')); double before = m0 ? num(m0, "outputs.0") : -1;
        int notes = gNotes; put('ftMX', patch("<plist><dict><key>mixes</key><array><dict><key>level</key><real>-6</real></dict></array></dict></plist>"));
        double after = -1;                                        // the meter settles over a few polls; a loaded machine is slower
        for (int i = 0; i < 30; i++) { usleep(100000); auto m1 = CFDictionaryRef(plist('ftMT')); after = m1 ? num(m1, "outputs.0") : -1; if (i >= 3 && std::fabs(20 * std::log10(after / before) + 6) < 0.3) break; }
        t.join();
        check(std::fabs(20 * std::log10(after / before) + 6) < 0.3 && gNotes > notes && num(CFDictionaryRef(plist('ftMX')), "mixes.0.level") == -6, fmt("mix 1 master to -6 dB: the output meter moves %.2f dB; listeners told", 20 * std::log10(after / before)));
        auto factory = CFArrayRef(plist('ftSC')); const CFIndex given = factory ? CFArrayGetCount(factory) : -1; auto tr = CFDictionaryRef(plist('ftSX'));
        auto trk = tr ? CFDictionaryRef(CFDictionaryGetValue(tr, CFSTR("Tracking with reverb"))) : nullptr;
        check(given == 5 && trk && num(trk, "mixes.0.sources.0.level") == 0 && num(trk, "mixes.0.sources.0.send") == -12 && num(trk, "mixes.0.return") == -6 && num(trk, "mixes.1.sources.8.level") == 0,
              fmt("a new unit starts with the %ld factory scenes (Tracking with reverb: In 1 at 0 dB, send -12, return -6; DAW 1 in mix 2)", long(given)));
        put('ftSC', patch("<plist><dict><key>save</key><string>Mine</string></dict></plist>")); put('ftMX', patch("<plist><dict><key>mixes</key><array><dict><key>level</key><real>-20</real></dict></array></dict></plist>"));
        put('ftSC', patch("<plist><dict><key>recall</key><string>Mine</string></dict></plist>")); auto names = CFArrayRef(plist('ftSC'));
        check(num(CFDictionaryRef(plist('ftMX')), "mixes.0.level") == -6 && names && CFArrayGetCount(names) == given + 1, "scene saved, mix changed, scene recalled: back at -6 dB");
        {   // rename, then export (ftSX) and import under another name
            const bool renamed = put('ftSC', patch("<plist><dict><key>rename</key><string>Mine</string><key>to</key><string>Live</string></dict></plist>")) == noErr;
            auto all = CFDictionaryRef(plist('ftSX')); auto live = all ? CFDictionaryGetValue(all, CFSTR("Live")) : nullptr;
            bool imported = false;
            if (live) { CFMutableDictionaryRef set = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks), cmd = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
                        CFDictionarySetValue(set, CFSTR("Copy"), live); CFDictionarySetValue(cmd, CFSTR("import"), set); imported = put('ftSC', cmd) == noErr; CFRelease(set); CFRelease(cmd); }
            auto after = CFDictionaryRef(plist('ftSX'));
            check(renamed && live && imported && after && CFDictionaryGetCount(after) == given + 2 && CFDictionaryContainsKey(after, CFSTR("Copy")) && !CFDictionaryContainsKey(after, CFSTR("Mine"))
                  && num(CFDictionaryRef(CFDictionaryGetValue(after, CFSTR("Copy"))), "mixes.0.level") == -6, "scene renamed, read back whole, imported under a new name");
            put('ftSC', patch("<plist><dict><key>delete</key><string>Copy</string></dict></plist>"));
        }
        auto vol = at(kAudioLevelControlPropertyScalarValue); Float32 half = 0.5f; (*d)->SetPropertyData(d, u + 10 + 2, 0, &vol, 0, nullptr, 4, &half);
        auto mute = at(kAudioBooleanControlPropertyValue); UInt32 on = 1; (*d)->SetPropertyData(d, u + 40 + 1, 0, &mute, 0, nullptr, 4, &on);
        auto mx = CFDictionaryRef(plist('ftMX')); check(num(mx, "mixes.0.trimR") == -48 && num(mx, "mixes.0.muteL") == 1 && one<Float32>(u + 12, vol) == 0.5f && one<UInt32>(u + 41, mute) == 1, "macOS volume (output 2 at half) and mute (output 1) controls land in the mix");
        {   // only real changes are announced: macOS sets every volume again after a rate change (T1)
            int was = gNotes; for (UInt32 c = 1; c <= 8; c++) { UInt32 m = c == 1; (*d)->SetPropertyData(d, u + 40 + c, 0, &mute, 0, nullptr, 4, &m); } (*d)->SetPropertyData(d, u + 12, 0, &vol, 0, nullptr, 4, &half); const int same = gNotes - was;
            UInt32 m = 1; was = gNotes; (*d)->SetPropertyData(d, u + 40 + 4, 0, &mute, 0, nullptr, 4, &m); const int oneMute = gNotes - was; m = 0; (*d)->SetPropertyData(d, u + 40 + 4, 0, &mute, 0, nullptr, 4, &m);
            check(same == 0 && oneMute == 2, fmt("same volumes and mutes set again: %d notices; one mute changed: %d (the mix and that mute)", same, oneMute));
        }
        put('ftST', patch("<plist><dict><key>marginMs</key><real>1</real></dict></plist>")); auto so = at(kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput);
        check(one<UInt32>(u, so) == 48, fmt("safety margin set to 1 ms: %u frames at 48 kHz", unsigned(one<UInt32>(u, so))));
        usleep(1500000); std::string uid = text(u, at(kAudioDevicePropertyDeviceUID));
        if (hook) { hook(uid.c_str(), 0); hook(uid.c_str(), 0x2081); usleep(600000); auto l3 = ids(1, at(kAudioPlugInPropertyDeviceList)); AudioObjectID nu = l3.back(); auto x = CFDictionaryRef(one<CFPropertyListRef>(nu, at('ftMX')));
            check(nu != u && x && num(x, "mixes.0.level") == -6 && num(x, "mixes.0.muteL") == 1 && one<UInt32>(nu, so) == 48, "unit unplugged and plugged in again: its mix, scene list and margin come back from storage"); }
    }
    std::printf("\n%d passed, %d failed\n", gPassed, gFailed); return gFailed ? 1 : 0;
}
