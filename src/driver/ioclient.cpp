// ioclient: an ordinary CoreAudio client, to try the installed plug-in through the real sound system.
// usage: ioclient list | ioclient NAME RATE FRAMES SECONDS      NAME: part of the device name; its outputs must be wired to its inputs
#include <CoreAudio/CoreAudio.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>
static AudioObjectPropertyAddress at(UInt32 s, UInt32 sc = kAudioObjectPropertyScopeGlobal) { return {s, sc, 0}; }
template <class T> static T get(AudioObjectID o, AudioObjectPropertyAddress a, T v = T()) { UInt32 n = sizeof v; AudioObjectGetPropertyData(o, &a, 0, nullptr, &n, &v); return v; }
template <class T> static OSStatus set(AudioObjectID o, AudioObjectPropertyAddress a, T v) { return AudioObjectSetPropertyData(o, &a, 0, nullptr, sizeof v, &v); }
static std::string name(AudioObjectID o) { CFStringRef s = get<CFStringRef>(o, at(kAudioObjectPropertyName), nullptr); char c[200] = ""; if (s) { CFStringGetCString(s, c, sizeof c, kCFStringEncodingUTF8); CFRelease(s); } return c; }
struct S { double next = -1, trip = -1; float last = -1; uint64_t cycles = 0, heard = 0, bad = 0, jumps = 0, over = 0; double skip = 0; } st;
static OSStatus io(AudioObjectID, const AudioTimeStamp*, const AudioBufferList* in, const AudioTimeStamp* ti, AudioBufferList* out, const AudioTimeStamp* to, void*) {
    const UInt32 ci = in->mBuffers[0].mNumberChannels, co = out->mBuffers[0].mNumberChannels, n = out->mBuffers[0].mDataByteSize / 4 / co; auto* o = static_cast<float*>(out->mBuffers[0].mData); auto* i = static_cast<const float*>(in->mBuffers[0].mData);
    for (UInt32 f = 0; f < n; f++) for (UInt32 c = 0; c < co; c++) o[f * co + c] = float(std::fmod(to->mSampleTime + f, 4096) / 8192);
    if (st.next >= 0 && ti->mSampleTime != st.next) st.jumps++; st.next = ti->mSampleTime + n;
    if (++st.cycles * n > st.skip) for (UInt32 f = 0; f < n; f++) { float v = i[f * ci]; if (st.last >= 0) { double d = (v - st.last) * 8192; if (std::fabs(d - 1) > .25 && std::fabs(d + 4095) > .25) st.bad++; } st.last = v; st.heard++; st.trip = std::fmod(ti->mSampleTime + f - std::round(v * 8192) + 8192e6, 4096); }
    return 0;
}
static OSStatus over(AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void*) { st.over++; return 0; }
int main(int argc, char** argv) {
    auto a = at(kAudioHardwarePropertyDevices); UInt32 n = 0; AudioObjectGetPropertyDataSize(1, &a, 0, nullptr, &n); std::vector<AudioObjectID> v(n / 4); AudioObjectGetPropertyData(1, &a, 0, nullptr, &n, v.data());
    auto def = get<AudioObjectID>(1, at(kAudioHardwarePropertyDefaultOutputDevice)), defi = get<AudioObjectID>(1, at(kAudioHardwarePropertyDefaultInputDevice));
    if (argc < 5) { for (auto d : v) std::printf("%-44s %6.0f Hz%s%s%s\n", name(d).c_str(), get<Float64>(d, at(kAudioDevicePropertyNominalSampleRate)), d == def ? "  default output" : "", d == defi ? "  default input" : "", get<UInt32>(d, at(kAudioDevicePropertyDeviceIsRunningSomewhere)) ? "  IN USE" : ""); return 0; }
    AudioObjectID d = 0; for (auto x : v) if (name(x).find(argv[1]) != std::string::npos) d = x; if (!d) { std::printf("no such device\n"); return 1; }
    double rate = atof(argv[2]), sec = atof(argv[4]); UInt32 frames = UInt32(atoi(argv[3])); set(d, at(kAudioDevicePropertyNominalSampleRate), rate); for (int k = 0; k < 50 && get<Float64>(d, at(kAudioDevicePropertyNominalSampleRate)) != rate; k++) usleep(50000);
    set(d, at(kAudioDevicePropertyBufferFrameSize), frames); frames = get<UInt32>(d, at(kAudioDevicePropertyBufferFrameSize)); st.skip = rate / 2; auto ov = at(kAudioDeviceProcessorOverload); AudioObjectAddPropertyListener(d, &ov, over, nullptr);
    AudioDeviceIOProcID p; OSStatus e = AudioDeviceCreateIOProcID(d, io, nullptr, &p); e = e ? e : AudioDeviceStart(d, p); usleep(useconds_t(sec * 1e6)); double actual = get<Float64>(d, at(kAudioDevicePropertyActualSampleRate)); AudioDeviceStop(d, p); AudioDeviceDestroyIOProcID(d, p);
    UInt32 fixed = 0; for (UInt32 s : {kAudioDevicePropertyScopeInput, kAudioDevicePropertyScopeOutput}) fixed += get<UInt32>(d, at(kAudioDevicePropertySafetyOffset, s));
    bool ok = !e && get<Float64>(d, at(kAudioDevicePropertyNominalSampleRate)) == rate && double(st.heard) > (sec - 1.5) * rate && !st.bad && !st.jumps && !st.over;
    std::printf("%s %s %.0f Hz (actual %.2f) buffer %u: %llu samples back, %llu bad, %llu jumps, %llu overloads; unit adds %.0f, margins %u, round trip %.2f ms%s\n", ok ? "ok  " : "FAIL", name(d).c_str(), rate, actual, unsigned(frames), st.heard, st.bad, st.jumps, st.over, st.trip, unsigned(fixed), (st.trip + 2 * frames + fixed) / rate * 1000, e ? " (did not start)" : "");
    return ok ? 0 : 1;
}
