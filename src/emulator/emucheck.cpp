// emucheck: runs the emulated units against the captures from real units and the decoded behaviour.
// usage: emucheck [--provenance [MODEL]] [--hw DIR]      DIR = docs/re/hw (the captures)
#include "DeviceModel.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>

using namespace ft; using namespace ft::emu;

static int gFailed = 0, gPassed = 0;
static void check(bool ok, const std::string& what) { (ok ? gPassed : gFailed)++; std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str()); }
static std::string fmt(const char* f, double a, double b = 0, double c = 0) { char s[200]; std::snprintf(s, sizeof s, f, a, b, c); return s; }
static bool near(double a, double b, double tol = 0.1) { return std::fabs(a - b) <= tol; }

// ---------------------------------------------------------------- captures (usbmon text)

struct Exchange { Setup s; std::vector<uint8_t> out, in; int status = 0; bool done = false; };
static std::vector<uint8_t> hexBytes(std::istringstream& is) {
    std::vector<uint8_t> b; std::string w;
    while (is >> w) for (size_t i = 0; i + 1 < w.size(); i += 2) b.push_back(uint8_t(std::strtol(w.substr(i, 2).c_str(), nullptr, 16)));
    return b;
}
static std::vector<Exchange> readCapture(const std::string& path) {
    std::ifstream f(path); std::vector<Exchange> list; std::map<std::string, size_t> open; std::string line;
    while (std::getline(f, line)) {
        std::istringstream is(line); std::string tag, ts, ev, addr, t;
        if (!(is >> tag >> ts >> ev >> addr) || tag.size() != 16 || (addr.compare(0, 2, "Co") && addr.compare(0, 2, "Ci"))) continue;
        if (ev == "S") {
            is >> t; if (t != "s") continue;
            unsigned v[5]; std::string w; for (auto& x : v) { is >> w; x = unsigned(std::strtol(w.c_str(), nullptr, 16)); }
            Exchange e; e.s = {uint8_t(v[0]), uint8_t(v[1]), uint16_t(v[2]), uint16_t(v[3]), uint16_t(v[4])};
            std::string n, mark; is >> n >> mark; if (mark == "=") e.out = hexBytes(is);
            e.out.resize(std::min<size_t>(e.out.size(), e.s.length));      // captions follow some lines
            open[tag] = list.size(); list.push_back(e);
        } else if (ev == "C" && open.count(tag)) {
            Exchange& e = list[open[tag]]; std::string st, n, mark; is >> st >> n >> mark;
            e.status = std::atoi(st.c_str()); e.done = true; if (mark == "=") e.in = hexBytes(is);
            open.erase(tag);
        }
    }
    return list;
}

// ---------------------------------------------------------------- a small host: attach push and streaming as decoded (R07, R09)

static std::vector<uint8_t> le(uint32_t v, int n) { std::vector<uint8_t> b; for (int i = 0; i < n; i++) b.push_back(uint8_t(v >> (8 * i))); return b; }

struct Host {
    DeviceModel& d; const Model& m; bool ok = true;
    uint8_t play = 1, cap = 2; std::vector<int> inFrames; double nominal = 0; uint64_t n = 0; long owed = 0; bool mirror = true;
    Tone daw[16]; uint64_t sent = 0, received = 0;
    explicit Host(DeviceModel& dm) : d(dm), m(dm.model()) {
        for (auto& a : d.configuration().alts) if (a.alt == 1 && a.data.address) (a.data.address & 0x80 ? cap : play) = a.interface;
    }
    Reply send(uint8_t type, uint8_t req, uint16_t value, uint16_t index, std::vector<uint8_t> data) { auto r = d.control({type, req, value, index, uint16_t(data.size())}, data); ok = ok && r.status == UsbStatus::Ok; return r; }
    Reply read(uint8_t type, uint8_t req, uint16_t value, uint16_t index, uint16_t len) { auto r = d.control({type, req, value, index, len}); ok = ok && r.status == UsbStatus::Ok; return r; }
    void node(int in, int out, int16_t v) { send(0x21, 1, m.nodeValue(in, out), m.unitIndex(m.mixerUnit), le(uint16_t(v), 2)); }
    void pushDefaults() {                                                      // DAW pair p to output pair p at 0 dB, the rest off
        for (int i = 0; i < m.mixerInputs; i++) for (int o = 0; o < m.mixerOutputs; o++) {
            bool on = false; for (int c = 0; c < m.dawChannels; c++) on = on || (i == m.sourceOfDaw(c) && o == c);
            node(i, o, on ? 0 : kSilence);
        }
        for (int i = 0; i < m.sendInputs; i++) sendLevel(i, kSilence);
        if (m.returnsUnit) for (int c = 1; c <= 4; c++) send(0x21, 1, uint16_t(0x200 | c), uint16_t(m.returnsUnit << 8), le(0x8000, 2));
        if (m.returnsUnit) for (int u = 8; u <= 9; u++) for (int c = 1; c <= 6; c++) send(0x21, 1, uint16_t(0x200 | c), uint16_t(u << 8), le(0, 2));
    }
    void sendLevel(int in, int16_t v) {
        if (m.sendUnit) send(0x21, 1, uint16_t(0x100 + in), m.unitIndex(m.sendUnit), le(uint16_t(v), 2));
        else send(0x21, 1, m.nodeValue(in, m.mixerOutputs), m.unitIndex(m.mixerUnit), le(uint16_t(v), 2));
    }
    void start(uint32_t rate, bool external = false) {
        send(1, 0x0b, 0, play, {}); send(1, 0x0b, 0, cap, {});
        if (m.clockSelect == ClockSelect::ClockSelector) { send(0x21, 1, 0x0100, 0x8001, {uint8_t(external ? 2 : 1)}); send(0x21, 1, 0x0100, 0x8101, le(rate, 4)); }
        send(1, 0x0b, 1, play, {}); send(1, 0x0b, uint16_t(external && m.clockSelect == ClockSelect::CaptureAlt2 ? 2 : 1), cap, {});
        if (m.clockSelect != ClockSelect::ClockSelector) for (uint8_t ep : {alt(play).data.address, alt(cap).data.address}) send(0x22, 1, 0x0100, ep, le(rate, 3));
        inFrames.clear(); nominal = 0; n = 0; owed = 0; sent = received = 0;
    }
    const AltSetting& alt(uint8_t i) const { return *d.configuration().find(i, d.altSetting(i)); }
    void run(double seconds, uint32_t rate) {
        const size_t lag = size_t(d.ticksPerSecond() * 48 / 1000);
        const AltSetting& a = alt(play); size_t inFrame = size_t(alt(cap).channels * alt(cap).bytesPerSample);
        std::vector<uint8_t> pkt;
        for (uint64_t end = n + uint64_t(seconds * d.ticksPerSecond()); n < end; n++) {
            nominal += double(rate) / d.ticksPerSecond(); int plain = int(nominal); nominal -= plain;
            int f = plain;
            if (mirror) {
                if (n < lag) owed -= plain; else f = inFrames[n - lag] ? inFrames[n - lag] : plain;
                if (n < lag && n < inFrames.size()) owed += inFrames[n];
                if (n >= lag && owed > 0) { f++; owed--; } else if (n >= lag && owed < 0) { f--; owed++; }
            }
            pkt.clear();
            for (int k = 0; k < f; k++, sent++) for (int c = 0; c < a.channels; c++) {
                double v = daw[c].amplitude == 0 ? 0 : daw[c].amplitude * std::sin(2 * M_PI * std::fmod(daw[c].hz * double(sent) / rate, 1.0));
                int32_t q = int32_t(std::lrint(v * 2147483392.0)); for (int b = 4 - a.bytesPerSample; b < 4; b++) pkt.push_back(uint8_t(uint32_t(q) >> (8 * b)));
            }
            d.isoOut(a.data.address, pkt.data(), pkt.size());
            d.tick();
            int got = int(d.isoIn(alt(cap).data.address).size() / inFrame); inFrames.push_back(got); received += uint64_t(got);
            if (n < lag) owed += got;
        }
    }
};
static double amp(double db) { return std::pow(10, db / 20); }
static uint64_t xruns(const DeviceModel& d) { return d.counters().underruns + d.counters().overruns + d.counters().badPackets; }

// ---------------------------------------------------------------- checks

static void descriptors() {
    std::printf("Descriptors\n"); size_t n; const Model* t = modelTable(n);
    for (size_t i = 0; i < n; i++) {
        DeviceModel d(t[i]); const auto& dd = d.deviceDescriptor(); bool ok = true;
        for (auto& c : d.configurations()) { UsbConfiguration u; ok = ok && u.parse(c.data(), c.size()); }
        ok = ok && le16(&dd[8]) == kVendorId && le16(&dd[10]) == t[i].productId && le16(&dd[12]) == t[i].bcdDevice;
        check(ok, std::string(t[i].name) + ": parse, IDs and firmware version match the model table");
        if (!t[i].hasMixer()) continue;
        Host h(d); const AltSetting &p = *d.configuration().find(h.play, 1), &c = *d.configuration().find(h.cap, 1);
        check(p.channels == t[i].dawChannels && c.channels == t[i].hardwareInputs && p.bits == 24 && p.cls == 0xff, fmt("  %.0f in / %.0f out, 24-bit, vendor class", c.channels, p.channels));
    }
}

// Plays a capture's control requests into a unit; compares the result and every byte read with the real unit's answer.
static void replay(DeviceModel& d, const std::string& path, const std::vector<uint16_t>& hostDependent = {}) {
    int sent = 0, answered = 0, refused = 0, reads = 0, differ = 0;
    for (auto& e : readCapture(path)) {
        auto r = d.control(e.s, e.out); sent++; answered += e.done;
        bool accepted = r.status == UsbStatus::Ok, expected = !e.done || e.status == 0;
        if (accepted != expected) { refused++; std::printf("    differs: %s (real status %d)\n", d.lastUnknown().c_str(), e.status); }
        if (!(e.s.type & 0x80) || !e.done || std::count(hostDependent.begin(), hostDependent.end(), e.s.index)) continue;
        reads++; size_t k = e.in.size();
        if (r.data.size() < k || (k < 32 && r.data.size() != k) || !std::equal(e.in.begin(), e.in.end(), r.data.begin())) {
            differ++; std::printf("    read differs: %02x %02x %04x %04x: real", e.s.type, e.s.request, e.s.value, e.s.index);
            for (auto b : e.in) std::printf(" %02x", b);
            std::printf(", emulated"); for (auto b : r.data) std::printf(" %02x", b); std::printf("\n");
        }
    }
    check(sent > 0 && refused == 0, fmt("%.0f requests, same result as the real unit (%.0f answers recorded)", sent, answered));
    if (reads) check(differ == 0, fmt("%.0f reads, same bytes as the real unit", reads));
}

static void replays(const std::string& dir) {
    std::printf("Replay: Windows starting a real 8R\n");
    DeviceModel d(*findModel(0x2081), PowerOn::Random); replay(d, dir + "/8r-2081-windows-startup.usbmon");
    check(d.mixerLevel(0, 0) == int16_t(0xfcfc) && d.mixerLevel(9, 1) == 0 && d.sendLevel(0) == int16_t(0xcde7), "mixer state lands on the decoded cross-points");
    for (int i = 0; i < 100; i++) d.tick();
    check(d.rate() == 48000 && d.isoIn(0x81).size() == 144, "streams 144-byte packets at 48 kHz, like the capture");
    check(d.isoIn(0x82) == std::vector<uint8_t>({0x00, 0x80, 0x01}), "feedback endpoint gives 00 80 01, like the capture");
    std::printf("Replay: mixer moves on a real Ultra\n");
    DeviceModel u(*findModel(0x2080)); replay(u, dir + "/ultra-2080-control.usbmon");
    check(u.mixerLevel(0, 0) == int16_t(0xfcfe) && u.mixerLevel(0, 1) == int16_t(0xfcfe), "input 1 lands on outputs 1 and 2, as the sender says");
    std::printf("Replay: control panel and Linux driving a real C400\n");
    DeviceModel c(*findModel(0x2030)); replay(c, dir + "/c400-2030-control.usbmon");

    // M-Audio's own helper and panel, recorded while they drove the emulated units (R14-official-panel.md). Guards against regressions.
    struct { uint16_t pid; const char* file; } runs[] = {{0x2081, "8r-panel"}, {0x2030, "c400-panel-session1-owner"}, {0x2030, "c400-panel-session2"}, {0x2031, "c600-panel"}};
    for (auto& run : runs) {
        std::printf("Replay: M-Audio's software, %s\n", run.file); DeviceModel o(*findModel(run.pid), PowerOn::Random); const Model& m = o.model();
        auto all = readCapture(dir + "/official-panel/" + run.file + ".usbmon"); int refused = 0;
        for (auto& e : all) if (o.control(e.s, e.out).status != UsbStatus::Ok) { refused++; std::printf("    refused: %s\n", o.lastUnknown().c_str()); }
        check(all.size() > 500 && refused == 0, fmt("%.0f requests, none refused", double(all.size())));
        if (run.pid != 0x2081) continue;
        DeviceModel d8(m, PowerOn::Random); bool mix = true; size_t k = 0;                     // the start-up push ends with the effect volume
        for (; k < all.size(); k++) { d8.control(all[k].s, all[k].out); if (all[k].s.type == 0x21 && all[k].s.index == 0x0600 && all[k].s.value == 0x0200) break; }
        for (int i = 0; i < 16; i++) for (int out = 0; out < 8; out++) mix = mix && d8.mixerLevel(i, out) == (i == out + 8 ? 0 : kSilence);
        check(mix, "its start-up leaves each DAW channel on its own output at 0 dB, the rest silent (F0066)");
    }
}

static void mixers() {
    std::printf("Mixer, effects bus and meters\n");
    for (uint16_t pid : {0x2081, 0x2080, 0x2030, 0x2031}) {
        DeviceModel d(*findModel(pid), PowerOn::Random); const Model& m = d.model(); Host h(d);
        h.pushDefaults(); h.start(48000);
        h.daw[2] = {1000, amp(-6)}; d.setInput(1, {500, amp(-12)});
        h.run(0.2, 48000); d.resetPeaks(); h.run(0.2, 48000);
        bool quiet = true; for (int o = 0; o < m.hardwareOutputs; o++) if (o != 2) quiet = quiet && d.outputPeakDb(o) < -200;
        check(h.ok && near(d.outputPeakDb(2), -6) && quiet, std::string(m.name) + ": any power-on state, after the push DAW 3 at -6 dB is on output 3 only");
        h.node(m.sourceOfHardware(1), 0, levelFromDb(-3, 0)); h.run(0.05, 48000); d.resetPeaks(); h.run(0.2, 48000);
        check(near(d.outputPeakDb(0), -15), "  input 2 at -12 dB through a -3 dB cross-point: -15 dB on output 1");
        auto st = m.control == ControlStyle::Audio1Units ? h.read(0xa1, 0x85, 0x0100, 0x0504, 54) : h.read(0xa1, 3, uint16_t(m.regMeters), 0x2001, m.statusBytes);
        auto word = [&](int w) { return 20 * std::log10(int16_t(le16(&st.data[size_t(2 * w)])) / 32768.0); };
        int hw = m.hardwareInputs, dw = m.dawChannels;
        check(st.data.size() == m.statusBytes && near(word(1), -12) && near(word(hw + 2), -6) && near(word(hw + dw + 2), -6) && near(word(hw + dw), -15), "  meter words: input 2, DAW 3, outputs 1 and 3");
        h.sendLevel(m.sourceOfHardware(1), 0);
        if (m.returnsUnit) { h.send(0x21, 1, 0x0200, 0x0600, {127}); h.send(0x21, 1, 0x0201, uint16_t(m.returnsUnit << 8), le(0, 2)); }
        else { h.send(0x21, 1, 0x0300, 0x4301, {255}); h.node(m.sourceOfReturn(0), 0, 0); }
        h.node(m.sourceOfHardware(1), 0, kSilence); h.run(0.05, 48000); d.resetPeaks(); h.run(0.2, 48000);
        check(h.ok && near(d.outputPeakDb(0), -12), "  send and return carry input 2 to output 1");
        check(xruns(d) == 0, "  no gaps in the audio");
    }
}

static void streaming() {
    std::printf("Streaming: output paced by the input packet sizes\n");
    for (uint16_t pid : {0x2081, 0x2030, 0x2031}) for (uint32_t rate : {44100u, 48000u, 88200u, 96000u}) {
        DeviceModel d(*findModel(pid)); Host h(d); h.start(rate); d.setDrift(pid == 0x2081 ? 200 : -200); h.run(60, rate);
        check(h.ok && d.rate() == rate && xruns(d) == 0, std::string(d.model().name) + fmt(" %.0f Hz, %+.0f ppm, 60 s: 0 xruns", rate, pid == 0x2081 ? 200 : -200));
    }
    DeviceModel d(*findModel(0x2081)); Host h(d); h.mirror = false; h.start(48000); d.setDrift(200); h.run(60, 48000);
    check(xruns(d) > 0, fmt("control: the same run without pacing does fail (%.0f xruns), so the check can see the problem", double(xruns(d))));
}

static void clocks() {
    std::printf("External clock\n");
    for (uint16_t pid : {0x2081, 0x2080, 0x2030, 0x2031}) {
        DeviceModel d(*findModel(pid)); const Model& m = d.model(); Host h(d); h.start(96000, true);
        check(h.ok && d.externalClock() && d.rate() == m.noLockRate, std::string(m.name) + fmt(": S/PDIF selected, no signal: %.0f Hz", m.noLockRate));
        d.setSpdif(88200); h.run(0.1, 88200); bool seen;
        if (m.control == ControlStyle::Audio1Units) { auto w = le16(&h.read(0xa1, 0x85, 0x0100, 0x0504, 54).data[52]); seen = (w >> 8 & 3) == 2 && !(w & 0x1000); }
        else seen = h.read(0xa1, 1, 0x0200, 0x8201, 1).data[0] == 1 && h.read(0xa1, 1, 0x0100, 0x8201, 4).data == le(88200, 4);
        check(seen && d.rate() == 88200, "  signal at 88.2 kHz: the unit follows and reports lock and rate");
        h.start(48000, false); check(!d.externalClock() && d.rate() == 48000, "  back to Internal at 48 kHz");
    }
}

static void faults() {
    std::printf("Faults, power, buttons, safety\n");
    DeviceModel d(*findModel(0x2081)); Host h(d); h.start(48000); h.run(0.2, 48000);
    d.zeroLengthNext(40); h.run(1, 48000); check(xruns(d) == 0, "40 empty input packets: output keeps its nominal size, no xrun");
    d.stallNext(1); check(d.control({0xa1, 0x85, 0x0100, 0x0504, 54}).status == UsbStatus::Stall && d.control({0xa1, 0x85, 0x0100, 0x0504, 54}).status == UsbStatus::Ok, "a stalled request, then recovery");
    d.timeoutNext(1); check(d.control({0xa1, 0x85, 0x0100, 0x0504, 54}).status == UsbStatus::Timeout, "a request that times out");
    d.unplug(); d.tick(); check(d.control({0x80, 6, 0x0100, 0, 18}).status == UsbStatus::NoDevice, "unplugged while streaming");
    d.replug(PowerOn::AllOpen); check(d.altSetting(1) == 0 && d.mixerLevel(3, 3) == 0, "replugged: idle, power-on mixer state again");
    check(d.control({0x21, 1, 4, 0, 2}, {1, 2}).status == UsbStatus::Stall, "an unknown request stalls: " + d.lastUnknown());
    d.control({0x21, 1, 0, 4, 4}, {0, 0, 0, 0}); check(d.counters().firmwareAttempts == 1, "a firmware write is refused and counted");

    DeviceModel c(*findModel(0x2031)); Host k(c); k.pushDefaults(); k.start(48000); k.daw[4] = {1000, 0.5}; c.setInput(3, {1000, 0.5});
    c.setAdapter(false); k.run(0.2, 48000);
    auto st = k.read(0xa1, 3, 0x10, 0x2001, 50);
    check(c.outputPeakDb(4) < -200 && le16(&st.data[6]) == 0 && k.read(0xa1, 3, 0x0a, 0x2001, 1).data[0] == 1, "C600 on bus power: output 5 and input 4 are silent");
    std::vector<uint8_t> keys(16, 0), rep; keys[1] = 0x5b; keys[5] = 0x2c;       // step 2 is empty
    k.send(0x21, 3, 6, 0x2001, keys); c.pressMulti(); c.pressMulti(); std::vector<int> got; while (c.interruptIn(rep)) if (rep[2]) got.push_back(rep[2]);
    check(k.ok && got == std::vector<int>({0x5b, 0x2c}), "C600 Multi button: steps 1 and 3 sent, the empty step skipped");
}

static void pro() {
    std::printf("Fast Track Pro: bandwidth configurations\n");
    const Model& m = *findModel(0x2012);
    auto tryAlts = [&](std::vector<std::pair<int, int>> set) {
        DeviceModel d(m); d.control({0, 9, 2, 0, 0}); for (auto& a : set) if (d.control({1, 0x0b, uint16_t(a.second), uint16_t(a.first), 0}).status != UsbStatus::Ok) return false; return true; };
    check(tryAlts({{2, 1}, {3, 1}, {4, 1}, {5, 1}}), "16-bit, 4 in and 4 out");
    check(tryAlts({{2, 2}, {3, 2}, {4, 2}}) && tryAlts({{2, 2}, {4, 2}, {5, 2}}), "24-bit, 2 in and 4 out, or 4 in and 2 out");
    check(!tryAlts({{2, 2}, {3, 2}, {4, 2}, {5, 2}}), "24-bit, 4 in and 4 out: refused");
    check(tryAlts({{2, 3}}) && !tryAlts({{2, 3}, {4, 3}}), "24-bit at 96 kHz: one direction only");
    DeviceModel d(m); d.control({1, 0x0b, 1, 2, 0});
    check(d.control({0x22, 1, 0x0100, 3, 3}, le(48000, 3)).status == UsbStatus::Stall && d.control({0x22, 1, 0x0100, 3, 3}, le(44100, 3)).status == UsbStatus::Ok, "default configuration: output at 44.1 kHz only");
    d.control({0, 9, 2, 0, 0}); Host h(d); h.play = 2; h.cap = 4; h.mirror = false;
    d.control({1, 0x0b, 1, 2, 0}); d.control({1, 0x0b, 1, 4, 0}); h.send(0x22, 1, 0x0100, 3, le(48000, 3)); h.daw[1] = {1000, amp(-6)}; h.run(1, 48000);
    check(h.ok && near(d.outputPeakDb(1), -6) && xruns(d) == 0, "16-bit 48 kHz: output 2 plays at -6 dB");
}

int main(int argc, char** argv) {
    std::string hw = "../docs/re/hw";
    for (int i = 1; i < argc; i++) {
        if (!std::strcmp(argv[i], "--hw") && i + 1 < argc) hw = argv[++i];
        else if (!std::strcmp(argv[i], "--provenance")) {
            size_t n; const Model* t = modelTable(n);
            for (size_t k = 0; k < n; k++) if (i + 1 >= argc || !std::strcmp(argv[i + 1], t[k].id)) {
                std::printf("%s\n", t[k].name); for (auto& b : DeviceModel(t[k]).provenance()) std::printf("  %-9s %s  [%s]\n", labelName(b.label), b.what, b.evidence);
            }
            return 0;
        }
    }
    descriptors(); replays(hw); mixers(); streaming(); clocks(); pro(); faults();
    std::printf("\n%d passed, %d failed\n", gPassed, gFailed); return gFailed ? 1 : 0;
}
