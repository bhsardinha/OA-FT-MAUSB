// midicheck [BUNDLE]: the MIDI code against an emulated port with the Ultra's endpoint (8 bytes per transfer), then the built plug-in loaded as the
// MIDI server would, without starting it. Nothing is installed.
#include "../core/ModelTable.h"
#include "EmuPort.h"
#include <CoreFoundation/CFPlugInCOM.h>
#include <CoreMIDI/MIDIDriver.h>
#include <cstdio>
#include <random>
#pragma clang diagnostic ignored "-Wnonnull"                     // Flush with no destination is part of the interface

using namespace ft; using namespace ft::midi; using Bytes = std::vector<uint8_t>;
static int passed = 0, failed = 0;
static void check(bool ok, const std::string& what) { std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str()); ok ? passed++ : failed++; }
static Bytes encode(std::initializer_list<Bytes> pieces) { Encoder e; Bytes o; for (auto& p : pieces) e.feed(p.data(), p.size(), [&](const Event& v) { o.insert(o.end(), v.begin(), v.end()); }); return o; }

struct Rig {                                                   // a link on an emulated port; what comes back through the cable is kept as MIDI bytes
    std::shared_ptr<EmuPort> port; std::shared_ptr<Link> link; std::mutex lock; Bytes back;
    Rig(size_t limit, double speed) : port(std::make_shared<EmuPort>(8, speed)) {
        link = std::make_shared<Link>(port, limit, [this](const std::vector<Event>& in, uint64_t) { std::lock_guard<std::mutex> g(lock); for (auto& e : in) back.insert(back.end(), &e[1], &e[1] + decodedLength(e)); }); link->start();
    }
    ~Rig() { port->stop(); }
    size_t count() { std::lock_guard<std::mutex> g(lock); return back.size(); }
    Bytes wait(size_t n, double seconds) { for (int i = 0; i < seconds * 200 && count() < n; i++) usleep(5000); usleep(20000); std::lock_guard<std::mutex> g(lock); return back; }
};

int main(int argc, char** argv) {
    std::printf("USB-MIDI events (USB MIDI 1.0, table 4-1)\n");
    check(encode({{0x90, 60, 100}}) == Bytes({9, 0x90, 60, 100}) && encode({{0xc3, 7}}) == Bytes({0xc, 0xc3, 7, 0}) && encode({{0xe1, 0, 64}}) == Bytes({0xe, 0xe1, 0, 64}), "note, program change, pitch bend");
    check(encode({{0x90, 60, 100, 62, 101}}) == Bytes({9, 0x90, 60, 100, 9, 0x90, 62, 101}), "running status is written out");
    check(encode({{0xf1, 5}, {0xf2, 1, 2}, {0xf3, 9}, {0xf6}}) == Bytes({2, 0xf1, 5, 0, 3, 0xf2, 1, 2, 2, 0xf3, 9, 0, 5, 0xf6, 0, 0}), "system common");
    check(encode({{0xf0, 0xf7}}) == Bytes({6, 0xf0, 0xf7, 0}) && encode({{0xf0, 1, 0xf7}}) == Bytes({7, 0xf0, 1, 0xf7}) && encode({{0xf0, 1, 2, 0xf7}}) == Bytes({4, 0xf0, 1, 2, 5, 0xf7, 0, 0}), "SysEx ends of 1, 2 and 3 bytes");
    check(encode({{0xf0, 1}, {0xf8}, {2, 3, 0xf7}}) == Bytes({0xf, 0xf8, 0, 0, 4, 0xf0, 1, 2, 6, 3, 0xf7, 0}), "SysEx in pieces with a clock inside");
    check(encode({{0xf0, 1, 2, 3, 0x90, 60, 100}}) == Bytes({4, 0xf0, 1, 2, 9, 0x90, 60, 100}) && encode({{60, 100, 0xf4, 1}}).empty(), "a cut SysEx does not hurt what follows; stray data is dropped");

    std::printf("Model table\n"); size_t n = 0; const Model* t = modelTable(n); std::string ours; for (size_t i = 0; i < n; i++) if (t[i].midiPacket) ours += std::string(t[i].id) + ":" + std::to_string(t[i].midiPacket) + " ";
    check(ours == "ftu8r:8 ultra:8 pro:16 ", "ours: " + ours + "(the C400 and C600 stay with macOS)");

    std::printf("Emulated port: 8 bytes per transfer\n"); std::mt19937 rnd(1);
    Bytes song; for (int i = 0; i < 300; i++) { const uint8_t s = uint8_t(0x80 + (rnd() % 7 << 4) + rnd() % 16); song.push_back(s); song.push_back(rnd() & 127); if ((s & 0xe0) != 0xc0) song.push_back(rnd() & 127); }
    Bytes dump = {0xf0}; for (int i = 0; i < 4096; i++) dump.push_back(rnd() & 127); dump.push_back(0xf7);
    Bytes all = song; all.insert(all.end(), dump.begin(), dump.end()); all.insert(all.end(), song.begin(), song.end());
    { Rig r(8, 200000); r.link->send(all.data(), all.size()); const Bytes b = r.wait(all.size(), 5);
      check(b == all && r.port->longest == 8 && r.port->lost == 0, "300 messages, 4 KB of SysEx, 300 messages at once: " + std::to_string(b.size()) + " of " + std::to_string(all.size()) + " bytes back in order, longest transfer " + std::to_string(r.port->longest)); }
    { Rig r(512, 200000); r.link->send(all.data(), all.size()); const Bytes b = r.wait(all.size(), 1);
      check(r.port->lost > 0 && b.size() < all.size(), "the same with whole 512-byte packets, as macOS's driver sends them: " + std::to_string(b.size()) + " bytes back, " + std::to_string(r.port->lost) + " transfers lost (the check can fail)"); }
    { Rig r(8, 3125); const Bytes chord = {0x90, 60, 100, 0x90, 64, 100, 0x90, 67, 100, 0x90, 72, 100}; const auto t0 = std::chrono::steady_clock::now(); r.link->send(chord.data(), chord.size()); while (r.count() < 12 && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(1)) usleep(100);
      const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); check(r.count() == 12 && ms < 12, "a four-note chord at DIN speed: " + std::to_string(ms).substr(0, 4) + " ms (the cable alone needs 3.8)"); }
    { Rig r(8, 3125); r.link->send(dump.data(), dump.size()); usleep(50000); r.link->flush(); const size_t was = r.wait(1 << 30, 0.05).size(); usleep(50000); const Bytes note = {0x90, 60, 100}; r.link->send(note.data(), 3); const Bytes b = r.wait(was + 3, 1);
      check(r.link->waiting() == 0 && was < 400 && b.size() == was + 3 && Bytes(b.end() - 3, b.end()) == note, "flush stops a SysEx under way (" + std::to_string(was) + " bytes out); the next note is clean"); }
    { Rig r(8, 3125); r.link->send(dump.data(), dump.size()); usleep(20000); r.port->failing = true; usleep(30000); check(r.link->waiting() == 0, "unplugged while sending: nothing kept for later");
      r.port->failing = false; const size_t was = r.count(); const Bytes note = {0xf8}; r.link->send(note.data(), 1); check(r.wait(was + 1, 1).size() == was + 1, "and it sends again after"); }
    { auto r = std::make_unique<Rig>(8, 100000); std::vector<std::thread> many; for (int k = 0; k < 4; k++) many.emplace_back([&, k] { for (int i = 0; i < 250; i++) { const Bytes m = {uint8_t(0x90 + k), uint8_t(i & 127), 1}; r->link->send(m.data(), 3); } });
      for (auto& m : many) m.join(); const Bytes b = r->wait(3000, 3); int next[4] = {}; bool order = b.size() == 3000; for (size_t i = 0; order && i < b.size(); i += 3) { const int k = b[i] & 15; order = k < 4 && b[i + 1] == (next[k]++ & 127); } check(order, "four senders at once: every message whole and in its order"); }

    if (argc > 1) {
        std::printf("The built plug-in\n"); auto path = CFStringCreateWithCString(nullptr, argv[1], kCFStringEncodingUTF8); auto url = CFURLCreateWithFileSystemPath(nullptr, path, kCFURLPOSIXPathStyle, true);
        CFPlugInRef p = CFPlugInCreate(nullptr, url); CFArrayRef f = p ? CFPlugInFindFactoriesForPlugInTypeInPlugIn(kMIDIDriverTypeID, p) : nullptr; check(f && CFArrayGetCount(f) == 1, "one MIDI driver factory");
        void* o = f && CFArrayGetCount(f) ? CFPlugInInstanceCreate(nullptr, CFUUIDRef(CFArrayGetValueAtIndex(f, 0)), kMIDIDriverTypeID) : nullptr; check(o, "an instance is made");
        if (o) {
            auto d = static_cast<MIDIDriverInterface**>(o); void* two = nullptr; void* three = nullptr; (*d)->QueryInterface(o, CFUUIDGetUUIDBytes(kMIDIDriverInterface2ID), &two);
            const uint8_t v3[16] = {0x2F, 0xD9, 0x4D, 0x0F, 0x8C, 0x2A, 0x48, 0x2A, 0x8A, 0xD8, 0x7D, 0x9E, 0xA3, 0x81, 0xC9, 0xC1}; CFUUIDBytes b; memcpy(&b, v3, 16); (*d)->QueryInterface(o, b, &three);
            check(two == o && !three, "speaks version 2 of the driver interface, not 3"); MIDIPacketList none = {}; check((*d)->Send(MIDIDriverRef(o), &none, reinterpret_cast<void*>(999), nullptr) == 0 && (*d)->Flush(MIDIDriverRef(o), 0, nullptr, nullptr) == 0, "send and flush with no unit are harmless");
            const bool one = (*d)->Release(o) == 1, zero = (*d)->Release(o) == 0; check(one && zero, "released: its USB thread ended");
        }
    }
    std::printf("%d passed, %d failed\n", passed, failed); return failed ? 1 : 0;
}
