// mixclient: the mixer of the installed test build, through the real sound system (trial.sh). About 15 s.
// usage: mixclient NAME [save FILE | load FILE | recall SCENE | sweep SECONDS]      sweep: only move the first Mac channel's fader 60 times a second, to see what the open panel costs. NAME: part of the device name; an emulated unit with the cable. Its mix is put back at the end.
#include <CoreAudio/CoreAudio.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>
static int gBad = 0;
static void check(bool ok, const char* what, double v = NAN) { if (std::isnan(v)) std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what); else std::printf("  %s %s (%.2f)\n", ok ? "ok  " : "FAIL", what, v); gBad += !ok; }
static AudioObjectPropertyAddress at(UInt32 s, UInt32 sc = kAudioObjectPropertyScopeGlobal, UInt32 el = 0) { return {s, sc, el}; }
template <class T> static T get(AudioObjectID o, AudioObjectPropertyAddress a, T v = T()) { UInt32 n = sizeof v; AudioObjectGetPropertyData(o, &a, 0, nullptr, &n, &v); return v; }
template <class T> static OSStatus set(AudioObjectID o, AudioObjectPropertyAddress a, T v) { return AudioObjectSetPropertyData(o, &a, 0, nullptr, sizeof v, &v); }
static std::string text(AudioObjectID o, UInt32 sel) { auto s = get<CFStringRef>(o, at(sel), nullptr); char c[200] = ""; if (s) { CFStringGetCString(s, c, sizeof c, kCFStringEncodingUTF8); CFRelease(s); } return c; }
static AudioObjectID find(UInt32 sel, const std::string& want) {
    auto a = at(kAudioHardwarePropertyDevices); UInt32 n = 0; AudioObjectGetPropertyDataSize(1, &a, 0, nullptr, &n); std::vector<AudioObjectID> v(n / 4); AudioObjectGetPropertyData(1, &a, 0, nullptr, &n, v.data());
    for (auto d : v) if (text(d, sel).find(want) != std::string::npos) return d; return 0;
}
static double num(CFTypeRef x, const char* path) {                                 // "mixes.0.level"
    char buf[200]; std::strcpy(buf, path);
    for (char* k = std::strtok(buf, "."); k && x; k = std::strtok(nullptr, ".")) {
        if (CFGetTypeID(x) == CFArrayGetTypeID()) { CFIndex i = std::atoi(k); x = i < CFArrayGetCount(CFArrayRef(x)) ? CFArrayGetValueAtIndex(CFArrayRef(x), i) : nullptr; }
        else if (CFGetTypeID(x) == CFDictionaryGetTypeID()) { CFStringRef s = CFStringCreateWithCString(nullptr, k, kCFStringEncodingUTF8); x = CFDictionaryGetValue(CFDictionaryRef(x), s); CFRelease(s); }
        else return -9999;
    }
    double v = -9999; if (x && CFGetTypeID(x) == CFNumberGetTypeID()) CFNumberGetValue(CFNumberRef(x), kCFNumberDoubleType, &v); else if (x && CFGetTypeID(x) == CFBooleanGetTypeID()) v = CFBooleanGetValue(CFBooleanRef(x)); return v;
}
static double read(AudioObjectID d, UInt32 sel, const char* path) { auto p = get<CFPropertyListRef>(d, at(sel), nullptr); double v = p ? num(p, path) : -9999; if (p) CFRelease(p); return v; }
static OSStatus put(AudioObjectID d, UInt32 sel, const std::string& body) {
    std::string x = "<plist><dict>" + body + "</dict></plist>"; auto data = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(x.data()), CFIndex(x.size()));
    auto p = CFPropertyListCreateWithData(nullptr, data, 0, nullptr, nullptr); CFRelease(data); if (!p) return -1; auto e = set(d, at(sel), p); CFRelease(p); return e;
}
static OSStatus tone(AudioObjectID, const AudioTimeStamp*, const AudioBufferList*, const AudioTimeStamp*, AudioBufferList* out, const AudioTimeStamp* t, void*) {
    if (!out->mNumberBuffers) return 0; const UInt32 c = out->mBuffers[0].mNumberChannels, n = out->mBuffers[0].mDataByteSize / 4 / c; auto* o = static_cast<float*>(out->mBuffers[0].mData);
    for (UInt32 f = 0; f < n; f++) for (UInt32 k = 0; k < c; k++) o[f * c + k] = float(0.25 * std::sin(2 * M_PI * 1000 * (t->mSampleTime + f) / 48000)); return 0;
}
static double db(double a, double b) { return 20 * std::log10(a / b); }
// the output 1 meter, once it is within 0.5 dB of `want` below `from`, or after 3 s
static double meter(AudioObjectID d, double from, double want) { double v = -1; for (int i = 0; i < 30; i++) { usleep(100000); v = read(d, 'ftMT', "outputs.0"); if (i >= 3 && std::fabs(db(v, from) - want) < 0.5) break; } return v; }

int main(int argc, char** argv) {
    AudioObjectID d = argc > 1 ? find(kAudioObjectPropertyName, argv[1]) : 0; if (!d) { std::printf("no such device\n"); return 1; }
    const std::string uid = text(d, kAudioDevicePropertyDeviceUID); if (uid.find(":emulated") == std::string::npos) { std::printf("not an emulated unit: %s\n", uid.c_str()); return 1; }
    if (argc > 3 && !std::strcmp(argv[2], "save")) {                                 // the mix to a file, and back
        auto p = get<CFPropertyListRef>(d, at('ftMX'), nullptr); if (!p) return 1; auto x = CFPropertyListCreateData(nullptr, p, kCFPropertyListXMLFormat_v1_0, 0, nullptr); FILE* f = std::fopen(argv[3], "wb"); if (!f || !x) return 1;
        std::fwrite(CFDataGetBytePtr(x), 1, size_t(CFDataGetLength(x)), f); std::fclose(f); return 0;
    }
    if (argc > 3 && !std::strcmp(argv[2], "load")) {
        FILE* f = std::fopen(argv[3], "rb"); if (!f) return 1; std::string s; char c[4096]; size_t n; while ((n = std::fread(c, 1, sizeof c, f)) > 0) s.append(c, n); std::fclose(f);
        auto x = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(s.data()), CFIndex(s.size())); auto p = CFPropertyListCreateWithData(nullptr, x, 0, nullptr, nullptr); return p && !set(d, at('ftMX'), p) ? 0 : 1;
    }
    if (argc > 3 && !std::strcmp(argv[2], "recall")) return put(d, 'ftSC', "<key>recall</key><string>" + std::string(argv[3]) + "</string>") ? 1 : 0;
    if (argc > 3 && !std::strcmp(argv[2], "sweep")) {
        auto was = get<CFPropertyListRef>(d, at('ftMX'), nullptr); const int first = int(read(d, 'ftIN', "firstDaw")), n = atoi(argv[3]) * 60; if (!was || first < 0) return 1;
        for (int i = 0; i < n; i++) { std::string s; for (int k = 0; k < first; k++) s += "<dict/>"; put(d, 'ftMX', "<key>mixes</key><array><dict><key>sources</key><array>" + s + "<dict><key>level</key><real>" + std::to_string(-(i % 60)) + "</real></dict></array></dict></array>"); usleep(16000); }
        set(d, at('ftMX'), was); return 0;
    }
    auto original = get<CFPropertyListRef>(d, at('ftMX'), nullptr); check(original && read(d, 'ftIN', "mixes") > 0, "panel properties answer through CoreAudio"); if (!original) return 1;
    set(d, at(kAudioDevicePropertyNominalSampleRate), Float64(48000)); usleep(800000);
    AudioDeviceIOProcID p = nullptr; OSStatus e = AudioDeviceCreateIOProcID(d, tone, nullptr, &p); e = e ? e : AudioDeviceStart(d, p); check(!e, "tone playing"); usleep(1500000);
    const double before = read(d, 'ftMT', "outputs.0"); check(before > 0, "output meter shows the tone", before);
    put(d, 'ftMX', "<key>mixes</key><array><dict><key>level</key><real>-6</real></dict></array>"); double m = db(meter(d, before, -6), before);
    check(std::fabs(m + 6) < 0.5 && read(d, 'ftMX', "mixes.0.level") == -6, "master 1/2 to -6 dB moves the meter, dB", m);
    const auto out = kAudioObjectPropertyScopeOutput; e = set(d, at(kAudioDevicePropertyVolumeScalar, out, 2), Float32(0.5)); usleep(300000);
    check(!e && read(d, 'ftMX', "mixes.0.trimR") == -48, "macOS volume of output 2 at half lands in the mix, dB", read(d, 'ftMX', "mixes.0.trimR"));
    e = set(d, at(kAudioDevicePropertyMute, out, 1), UInt32(1)); usleep(800000); check(!e && read(d, 'ftMX', "mixes.0.muteL") == 1, "macOS mute of output 1 lands in the mix");
    m = read(d, 'ftMT', "outputs.0"); check(m >= 0 && m < before / 1000, "the muted output's meter is silent", m);
    usleep(1500000);                                                                // the driver saves 1 s after a change
    e = put(d, 'ftST', "<key>testReplug</key><true/>"); check(!e, "unplugged while playing"); usleep(1500000); check(!find(kAudioDevicePropertyDeviceUID, uid), "gone from macOS's list");
    AudioObjectID back = 0; for (int i = 0; i < 60 && !back; i++) { usleep(100000); back = find(kAudioDevicePropertyDeviceUID, uid); } check(back != 0, "plugged in again: back in the list");
    if (back) {
        usleep(500000); check(read(back, 'ftMX', "mixes.0.level") == -6 && read(back, 'ftMX', "mixes.0.muteL") == 1, "its mix came back from storage");
        e = set(back, at('ftMX'), original); usleep(1500000); check(!e && read(back, 'ftMX', "mixes.0.level") == num(original, "mixes.0.level"), "first mix put back");
    }
    std::printf("%s\n", gBad ? "FAILED" : "all passed"); return gBad ? 1 : 0;
}
