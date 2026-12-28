// aggcheck MAIN OTHER RATE FRAMES SECONDS QUALITY [IN OUT [set|main]]: put two installed emulated units in one macOS aggregate device (private: only this process sees it), stream,
// and measure how well macOS keeps them together. QUALITY: off = no drift compensation, 0..127 = macOS's quality (the default is 127: Max).
// IN OUT: extra latency, in samples, declared for OTHER when the aggregate is made; with "set", written to the sub-device afterwards instead; with "main", for MAIN.
// QUALITY "made": measure the combined device the panel (or combinectl) has made, as it is, instead of making one.
// Units must be built with ":cable:room" (LiveEmu.h). For aggcheck.sh.
//   inputs:  one sound reaches input 3 of both units at the same instant; how far apart is it in the recording?
//   outputs: the same sound sent to output 1 of both units; the rest of the way round, less the inputs' part and the converters the cable skips
//   exact:   a digital ramp from output 2 to input 2, sample for sample
#include <CoreAudio/CoreAudio.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>
static AudioObjectPropertyAddress at(UInt32 s, UInt32 sc = kAudioObjectPropertyScopeGlobal) { return {s, sc, 0}; }
template <class T> static T get(AudioObjectID o, AudioObjectPropertyAddress a, T v = T()) { UInt32 n = sizeof v; AudioObjectGetPropertyData(o, &a, 0, nullptr, &n, &v); return v; }
template <class T> static OSStatus set(AudioObjectID o, AudioObjectPropertyAddress a, T v) { return AudioObjectSetPropertyData(o, &a, 0, nullptr, sizeof v, &v); }
static std::vector<AudioObjectID> list(AudioObjectID o, AudioObjectPropertyAddress a) { UInt32 n = 0; AudioObjectGetPropertyDataSize(o, &a, 0, nullptr, &n); std::vector<AudioObjectID> v(n / 4); AudioObjectGetPropertyData(o, &a, 0, nullptr, &n, v.data()); v.resize(n / 4); return v; }
static std::string text(CFStringRef s) { char c[200] = ""; if (s) CFStringGetCString(s, c, sizeof c, kCFStringEncodingUTF8); return c; }

static const double kSlow = 11.71875, kFast = 997;
static double gRate = 48000; static size_t gMost = 0; static std::atomic<size_t> gHave{0}; static std::atomic<int> gJumps{0}, gOver{0}, gShape{0}; static double gNext = -1;
static std::vector<float> gLoop[2], gRamp[2], gRoom[2];
static OSStatus io(AudioObjectID, const AudioTimeStamp*, const AudioBufferList* in, const AudioTimeStamp* ti, AudioBufferList* out, const AudioTimeStamp* to, void*) {
    if (in->mNumberBuffers != 2 || out->mNumberBuffers != 2) { gShape++; return 0; }
    for (int u = 0; u < 2; u++) { const UInt32 c = out->mBuffers[u].mNumberChannels, n = out->mBuffers[u].mDataByteSize / 4 / c; auto* o = static_cast<float*>(out->mBuffers[u].mData); if (!o) continue;
        for (UInt32 f = 0; f < n; f++) { const double t = (to->mSampleTime + f) / gRate; o[f * c] = float(.25 * std::sin(2 * M_PI * std::fmod(t * kSlow, 1)) + .25 * std::sin(2 * M_PI * std::fmod(t * kFast, 1))); o[f * c + 1] = float(std::fmod(to->mSampleTime + f, 4096) / 8192); } }
    const size_t k = gHave; const UInt32 n = in->mBuffers[0].mDataByteSize / 4 / in->mBuffers[0].mNumberChannels;
    if (gNext >= 0 && ti->mSampleTime != gNext) gJumps++;
    gNext = ti->mSampleTime + n;
    if (k + n > gMost) return 0;
    for (int u = 0; u < 2; u++) { const UInt32 c = in->mBuffers[u].mNumberChannels; auto* i = static_cast<const float*>(in->mBuffers[u].mData); for (UInt32 f = 0; f < n; f++) { gLoop[u][k + f] = i ? i[f * c] : 0; gRamp[u][k + f] = i ? i[f * c + 1] : 0; gRoom[u][k + f] = i ? i[f * c + 2] : 0; } }
    gHave = k + n; return 0;
}
static OSStatus over(AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void*) { gOver++; return 0; }

// Least squares of both tones and a constant over a window; the clock's error is found from the fast tone's phase in the two halves.
struct Fit { double slow = 0, fast = 0, rms = 0, peak = 0; };
static void solve(const float* s, size_t n, double e, double* x, double from = 0) {
    double a[5][6] = {}; for (size_t i = 0; i < n; i++) { const double p = 2 * M_PI * (from + double(i)) / gRate * (1 + e), b[5] = {std::sin(p * kSlow), std::cos(p * kSlow), std::sin(p * kFast), std::cos(p * kFast), 1}; for (int r = 0; r < 5; r++) { for (int c = 0; c < 5; c++) a[r][c] += b[r] * b[c]; a[r][5] += b[r] * double(s[i]); } }
    for (int c = 0; c < 5; c++) { int m = c; for (int r = c + 1; r < 5; r++) if (std::fabs(a[r][c]) > std::fabs(a[m][c])) m = r; std::swap(a[c], a[m]); for (int r = 0; r < 5; r++) if (r != c) { const double q = a[r][c] / a[c][c]; for (int k = c; k < 6; k++) a[r][k] -= q * a[c][k]; } }
    for (int c = 0; c < 5; c++) x[c] = a[c][5] / a[c][c];
}
static double turn(double p) { return p - 2 * M_PI * std::round(p / (2 * M_PI)); }
static Fit fit(const float* s, size_t n) {
    double e = 0, x[5], y[5]; for (int k = 0; k < 4; k++) { solve(s, n / 2, e, x); solve(s + n / 2, n / 2, e, y, double(n / 2)); e += turn(std::atan2(y[3], y[2]) - std::atan2(x[3], x[2])) / (2 * M_PI * kFast * double(n / 2) / gRate); }
    solve(s, n, e, x); Fit f; f.slow = std::atan2(x[1], x[0]); f.fast = std::atan2(x[3], x[2]);
    for (size_t i = 0; i < n; i++) { const double p = 2 * M_PI * double(i) / gRate * (1 + e), d = double(s[i]) - (x[0] * std::sin(p * kSlow) + x[1] * std::cos(p * kSlow) + x[2] * std::sin(p * kFast) + x[3] * std::cos(p * kFast) + x[4]); f.rms += d * d; f.peak = std::max(f.peak, std::fabs(d)); }
    f.rms = std::sqrt(f.rms / double(n)); return f;
}
// how many samples b is later than a: the slow tone tells which cycle, the fast one the fraction
static double later(const Fit& a, const Fit& b) { const double coarse = turn(a.slow - b.slow) / (2 * M_PI * kSlow) * gRate, fine = turn(a.fast - b.fast) / (2 * M_PI * kFast) * gRate, cycle = gRate / kFast; return fine + cycle * std::round((coarse - fine) / cycle); }
static double db(double v) { return v > 0 ? 20 * std::log10(v) : -200; }
static size_t wrong(const std::vector<float>& r, size_t from, size_t to) { size_t bad = 0; for (size_t i = from + 1; i < to; i++) { const double d = double(r[i] - r[i - 1]) * 8192; bad += std::fabs(d - 1) > .001 && std::fabs(d + 4095) > .001; } return bad; }

int main(int argc, char** argv) {
    if (argc < 7) { std::printf("usage: aggcheck MAIN OTHER RATE FRAMES SECONDS off|0..127 [IN OUT [set|main]]\n"); return 2; }
    const int extra[2] = {argc > 8 ? atoi(argv[7]) : 0, argc > 8 ? atoi(argv[8]) : 0}; const bool onMain = argc > 9 && !std::strcmp(argv[9], "main"), later1 = argc > 9 && !onMain, made = !std::strcmp(argv[6], "made");
    AudioObjectID unit[2] = {}; CFStringRef uid[2] = {};
    for (auto d : list(1, at(kAudioHardwarePropertyDevices))) { const std::string n = text(get<CFStringRef>(d, at(kAudioObjectPropertyName), nullptr)); for (int u = 0; u < 2; u++) if (n == std::string(argv[1 + u]) + " (emulated)") { unit[u] = d; uid[u] = get<CFStringRef>(d, at(kAudioDevicePropertyDeviceUID), nullptr); } }
    if (!uid[0] || !uid[1]) { std::printf("FAIL units not found\n"); return 1; }
    gRate = atof(argv[3]); const double sec = atof(argv[5]); const bool comp = std::strcmp(argv[6], "off") != 0;
    auto num = [](int v) { return CFNumberCreate(nullptr, kCFNumberIntType, &v); };
    auto subs = CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks);
    for (int u = 0; u < 2; u++) { auto s = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks); CFDictionarySetValue(s, CFSTR(kAudioSubDeviceUIDKey), uid[u]); if (u && comp) { CFDictionarySetValue(s, CFSTR(kAudioSubDeviceDriftCompensationKey), num(1)); CFDictionarySetValue(s, CFSTR(kAudioSubDeviceDriftCompensationQualityKey), num(atoi(argv[6]))); } if (u == (onMain ? 0 : 1) && argc > 8 && !later1) { CFDictionarySetValue(s, CFSTR(kAudioSubDeviceExtraInputLatencyKey), num(extra[0])); CFDictionarySetValue(s, CFSTR(kAudioSubDeviceExtraOutputLatencyKey), num(extra[1])); } CFArrayAppendValue(subs, s); }
    auto d = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(d, CFSTR(kAudioAggregateDeviceUIDKey), CFStringCreateWithFormat(nullptr, nullptr, CFSTR("ft-aggcheck-%d"), getpid())); CFDictionarySetValue(d, CFSTR(kAudioAggregateDeviceNameKey), CFSTR("aggcheck")); CFDictionarySetValue(d, CFSTR("private"), num(1)); CFDictionarySetValue(d, CFSTR("master"), uid[0]); CFDictionarySetValue(d, CFSTR(kAudioAggregateDeviceSubDeviceListKey), subs);
    if (!made) for (auto u : unit) { set(u, at(kAudioDevicePropertyNominalSampleRate), gRate); for (int k = 0; k < 40 && get<Float64>(u, at(kAudioDevicePropertyNominalSampleRate)) != gRate; k++) usleep(50000); }
    AudioObjectID agg = 0; OSStatus e = 0; if (made) { for (auto x : list(1, at(kAudioHardwarePropertyDevices))) if (text(get<CFStringRef>(x, at(kAudioDevicePropertyDeviceUID), nullptr)) == "com.openaudio.ftmausb.combined") agg = x; e = agg ? 0 : -1; } else e = AudioHardwareCreateAggregateDevice(d, &agg); if (e) { std::printf("FAIL no aggregate: %d\n", int(e)); return 1; }
    auto si = at(kAudioDevicePropertyStreams, kAudioObjectPropertyScopeInput), so = at(kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput); for (int k = 0; k < 60 && (list(agg, si).size() < 2 || list(agg, so).size() < 2); k++) usleep(50000);
    if (!made) { set(agg, at(kAudioDevicePropertyNominalSampleRate), gRate); usleep(300000); } set(agg, at(kAudioDevicePropertyBufferFrameSize), UInt32(atoi(argv[4]))); const UInt32 frames = get<UInt32>(agg, at(kAudioDevicePropertyBufferFrameSize));
    std::string subsTold; for (auto s : list(agg, at(kAudioObjectPropertyOwnedObjects))) if (get<AudioClassID>(s, at(kAudioObjectPropertyClass)) == kAudioSubDeviceClassID) {
        const bool other = CFEqual(get<CFStringRef>(s, at(kAudioDevicePropertyDeviceUID), CFSTR("")), uid[1]); OSStatus w[2] = {};
        if (other && later1) for (int k = 0; k < 2; k++) w[k] = set(s, at(kAudioSubDevicePropertyExtraLatency, k ? kAudioObjectPropertyScopeOutput : kAudioObjectPropertyScopeInput), Float64(extra[k]));
        char c[160]; std::snprintf(c, sizeof c, " [%s extra in %.0f out %.0f, compensation %u%s]", other ? "other" : "main", get<Float64>(s, at(kAudioSubDevicePropertyExtraLatency, kAudioObjectPropertyScopeInput)), get<Float64>(s, at(kAudioSubDevicePropertyExtraLatency, kAudioObjectPropertyScopeOutput)), unsigned(get<UInt32>(s, at(kAudioSubDevicePropertyDriftCompensation))), w[0] || w[1] ? ", set refused" : ""); subsTold += c; }
    gMost = size_t((sec + 1) * gRate); for (int u = 0; u < 2; u++) { gLoop[u].assign(gMost, 0); gRamp[u].assign(gMost, 0); gRoom[u].assign(gMost, 0); }
    auto ov = at(kAudioDeviceProcessorOverload); AudioObjectAddPropertyListener(agg, &ov, over, nullptr);
    AudioDeviceIOProcID p = nullptr; e = AudioDeviceCreateIOProcID(agg, io, nullptr, &p); e = e ? e : AudioDeviceStart(agg, p); usleep(useconds_t(sec * 1e6)); const double actual = get<Float64>(agg, at(kAudioDevicePropertyActualSampleRate)), nominal = get<Float64>(agg, at(kAudioDevicePropertyNominalSampleRate));
    AudioDeviceStop(agg, p); AudioDeviceDestroyIOProcID(agg, p);
    double declared[2] = {}; for (int u = 0; u < 2; u++) for (UInt32 s : {kAudioObjectPropertyScopeInput, kAudioObjectPropertyScopeOutput}) declared[u] += get<UInt32>(unit[u], at(kAudioDevicePropertyLatency, s));
    std::string told; for (auto sc : {si, so}) { told += sc.mScope == si.mScope ? " in " : ", out "; told += std::to_string(get<UInt32>(agg, at(kAudioDevicePropertyLatency, sc.mScope))) + "+" + std::to_string(get<UInt32>(agg, at(kAudioDevicePropertySafetyOffset, sc.mScope))) + " streams"; for (auto s : list(agg, sc)) told += " " + std::to_string(get<UInt32>(s, at(kAudioStreamPropertyLatency))); }
    if (!made) AudioHardwareDestroyAggregateDevice(agg);
    std::printf("== %s + %s, %.0f Hz, buffer %u, compensation %s, extra %d %d%s; macOS says:%s\n", argv[1], argv[2], gRate, unsigned(frames), argv[6], extra[0], extra[1], onMain ? " on main" : later1 ? " (set)" : "", subsTold.c_str());
    const size_t have = gHave, w = size_t(gRate / 2), from = size_t(gRate); if (e || gShape || nominal != gRate || have < from + 4 * w) { std::printf("FAIL start %d, odd shape %d, rate %.0f, %zu frames\n", int(e), gShape.load(), nominal, have); return 1; }
    std::vector<double> in, out; std::vector<double> noise[2], peak[2];
    for (size_t k = 0; k + w <= have; k += w) { const Fit a = fit(&gRoom[0][k], w), b = fit(&gRoom[1][k], w), c = fit(&gLoop[0][k], w), g = fit(&gLoop[1][k], w); in.push_back(later(a, b)); out.push_back(later(c, g) - later(a, b) + declared[1] - declared[0]); if (k >= from) { noise[0].push_back(a.rms); noise[1].push_back(b.rms); peak[0].push_back(a.peak); peak[1].push_back(b.peak); } }
    auto line = [&](const char* n, const std::vector<double>& v) { auto r = std::minmax_element(v.begin() + 2, v.end()); std::printf("  %s: other later by %+.3f samples (after 1 s: %+.3f .. %+.3f); each half second:", n, v.back(), *r.first, *r.second); for (size_t i = 0; i < v.size(); i += std::max<size_t>(1, v.size() / 12)) std::printf(" %+.2f", v[i]); std::printf("\n"); };
    line("inputs ", in); line("outputs", out);
    for (int u = 0; u < 2; u++) { std::sort(noise[u].begin(), noise[u].end()); std::printf("  %-22s error below the sound: %.0f dB typical, %.0f dB worst; largest single error %.1f dBFS; ramp wrong %zu of %zu\n", argv[1 + u], db(noise[u][noise[u].size() / 2] / .25), db(noise[u].back() / .25), db(*std::max_element(peak[u].begin(), peak[u].end())), wrong(gRamp[u], from, have), have - from); }
    std::printf("  jumps %d, overloads %d, actual rate %.3f; latency+safety told to apps:%s\n", gJumps.load(), gOver.load(), actual, told.c_str());
    return 0;
}
