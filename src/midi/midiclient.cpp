// midiclient [NAME | forget]: through macOS's MIDI server, send to the unit whose name contains NAME (default "emulated") and compare what comes back
// through its cable; `forget` removes our emulated units from the MIDI setup. For trial.sh, with the test build installed.
#include <CoreMIDI/CoreMIDI.h>
#include <cstdio>
#include <mutex>
#include <string>
#include <unistd.h>
#include <vector>
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static std::mutex gLock; static std::vector<Byte> gBack;
static std::string name(MIDIObjectRef o) { CFStringRef s = nullptr; char c[200] = ""; if (!MIDIObjectGetStringProperty(o, kMIDIPropertyName, &s) && s) { CFStringGetCString(s, c, sizeof c, kCFStringEncodingUTF8); CFRelease(s); } return c; }
static SInt32 number(MIDIObjectRef o, CFStringRef k) { SInt32 v = 0; return MIDIObjectGetIntegerProperty(o, k, &v) ? 0 : v; }
static void got(const MIDIPacketList* l, void*, void*) { std::lock_guard<std::mutex> g(gLock); const MIDIPacket* p = l->packet; for (UInt32 i = 0; i < l->numPackets; i++, p = MIDIPacketNext(p)) gBack.insert(gBack.end(), p->data, p->data + p->length); }
int main(int argc, char** argv) {
    const std::string want = argc > 1 ? argv[1] : "emulated"; MIDIClientRef c = 0; MIDIPortRef in = 0, out = 0; if (MIDIClientCreate(CFSTR("midiclient"), nullptr, nullptr, &c)) { std::printf("no MIDI server\n"); return 1; }
    int bad = 0, seen = 0;
    if (want == "forget") {
        for (ItemCount i = MIDIGetNumberOfDevices(); i-- > 0;) { const MIDIDeviceRef d = MIDIGetDevice(i); if (number(d, CFSTR("OpenAudioFTProduct")) && name(d).find("(emulated)") != std::string::npos) { std::printf("forget %s: %d\n", name(d).c_str(), int(MIDISetupRemoveDevice(d))); } }
        return 0;
    }
    MIDIInputPortCreate(c, CFSTR("in"), got, nullptr, &in); MIDIOutputPortCreate(c, CFSTR("out"), &out);
    std::vector<Byte> song; for (int i = 0; i < 100; i++) for (int b : {0x90 + i % 16, 20 + i, 1 + i}) song.push_back(Byte(b)); std::vector<Byte> dump = {0xf0}; for (int i = 0; i < 1000; i++) dump.push_back(Byte(i * 7 & 127)); dump.push_back(0xf7);
    for (ItemCount i = 0; i < MIDIGetNumberOfDevices(); i++) {
        const MIDIDeviceRef d = MIDIGetDevice(i); std::printf("%-40s %s\n", name(d).c_str(), number(d, kMIDIPropertyOffline) ? "offline" : "online");
        if (name(d).find(want) == std::string::npos || number(d, kMIDIPropertyOffline) || !MIDIDeviceGetNumberOfEntities(d)) continue;
        const MIDIEntityRef e = MIDIDeviceGetEntity(d, 0); const MIDIEndpointRef s = MIDIEntityGetSource(e, 0), t = MIDIEntityGetDestination(e, 0); seen++; { std::lock_guard<std::mutex> g(gLock); gBack.clear(); } MIDIPortConnectSource(in, s, nullptr);
        std::vector<Byte> all; for (auto* part : {&song, &dump}) for (size_t k = 0; k < part->size();) {
            alignas(MIDIPacketList) Byte room[1024]; auto* l = reinterpret_cast<MIDIPacketList*>(room); const size_t n = std::min<size_t>(part == &song ? 3 : 200, part->size() - k); MIDIPacketListAdd(l, sizeof room, MIDIPacketListInit(l), 0, n, part->data() + k); MIDISend(out, t, l); all.insert(all.end(), part->begin() + long(k), part->begin() + long(k + n)); k += n; }
        for (int w = 0; w < 300; w++) { usleep(10000); std::lock_guard<std::mutex> g(gLock); if (gBack.size() >= all.size()) break; }
        usleep(50000); std::lock_guard<std::mutex> g(gLock); const bool ok = gBack == all; bad += !ok; std::printf("  %s 100 notes and 1 KB of SysEx: %zu of %zu bytes back%s\n", ok ? "ok  " : "FAIL", gBack.size(), all.size(), ok ? ", in order" : ""); MIDIPortDisconnectSource(in, s);
    }
    if (!seen) std::printf("FAIL no unit online with \"%s\" in its name\n", want.c_str()); return bad || !seen;
}
