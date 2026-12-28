// scenarios: the driver's portable core (Unit, Engine) against emulated units, through the transport seam. EMULATOR_PLAN_v1 §4, 1 to 8.
// usage: scenarios [--hw DIR] [--long] [--pro]       --pro: section 12 only; --long runs the drift scenario for an hour of unit time
#include "../core/Unit.h"
#include "EmuTransport.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

using namespace ft; using namespace ft::emu;

static int gFailed = 0, gPassed = 0;
static void check(bool ok, const std::string& what) { (ok ? gPassed : gFailed)++; std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str()); std::fflush(stdout); }
static std::string fmt(const char* f, double a = 0, double b = 0, double c = 0) { char s[240]; std::snprintf(s, sizeof s, f, a, b, c); return s; }

// A unit, its transport, the driver core, and an audio client that counts: each DAW sample of channel 1 is one step above the last, so
// any lost, repeated or late sample shows at the unit's output. The unit's input 1 counts the same way towards the client.
struct Rig {
    static constexpr int kSteps = 4096; static constexpr double kStep = 1.0 / 8192;
    DeviceModel unit; EmuTransport usb; Unit driver; int client = 1;
    int64_t next = 0, nextOut = 0; uint64_t timeline = 0;
    double lastOut = 0, lastIn = 0; bool outRuns = false, inRuns = false; uint64_t outBreaks = 0, inBreaks = 0, outFrames = 0, inFrames = 0;
    explicit Rig(uint16_t pid, PowerOn p = PowerOn::Random, uint32_t seed = 1, bool usb1 = false) : unit(*findModel(pid), p, seed, usb1), usb(unit), driver(usb, unit.model()) {
        unit.source = [](uint64_t f, double* in) { in[0] = double(f % kSteps) * kStep; };
        unit.tap = [this](const double* out) { follow(out[0], lastOut, outRuns, outBreaks, outFrames); };
    }
    static void follow(double v, double& last, bool& runs, uint64_t& breaks, uint64_t& frames) {
        if (runs) { double d = v - last; bool ok = std::fabs(d - kStep) < kStep / 2 || std::fabs(d + (kSteps - 1) * kStep) < kStep / 2; if (!ok) breaks++; frames++; }
        else if (v > 0) runs = true;
        last = v;
    }
    void clear() { outRuns = inRuns = false; outBreaks = inBreaks = outFrames = inFrames = 0; }
    void io() {                                                             // what CoreAudio does, once per millisecond: reads what has come, writes up to 2 ms past the time the driver's clock gives
        Engine* e = driver.engine(); if (!e || e->state() != Engine::State::Running) return;
        e->service();
        if (driver.timeline() != timeline) { timeline = driver.timeline(); next = e->inputPosition(); nextOut = 0; clear(); }
        const int64_t have = e->inputPosition(), lead = int64_t(e->rate() / 500); int n = int(std::max<int64_t>(have - next, 0)); double zs = 0, zh = 0;
        const int64_t now = e->zeroTimestamp(zs, zh) ? int64_t(zs + (usb.hostNanos() - zh) * 1e-9 * e->rate()) : have; if (!nextOut) nextOut = now + lead;
        const int ci = driver.model().streamInputs(), co = driver.model().streamOutputs(); std::vector<float> in(size_t(n * ci));
        if (n) e->read(next, n, in.data()); if (ci) for (int f = 0; f < n; f++) follow(in[size_t(f * ci)], lastIn, inRuns, inBreaks, inFrames);
        next = std::max(next, have); const int64_t at = nextOut; n = int(now + lead - at); if (!co || n <= 0) return;
        std::vector<float> out(size_t(n * co));
        if (client == 1) for (int f = 0; f < n; f++) out[size_t(f * co)] = float(double((at + f) % kSteps) * kStep);
        if (client == 2) for (int f = 0; f < n; f++) out[size_t(f * co)] = float(0.25 * std::sin(2 * M_PI * std::fmod(1000.0 * double(at + f) / e->rate(), 1.0)));
        e->write(at, n, out.data()); nextOut = at + n;
    }
    void run(double seconds) { for (int ms = int(seconds * 1000); ms > 0; ms--) { usb.advanceMs(1); io(); } }
    void settle() { run(0.3); clear(); unit.resetPeaks(); }
    uint64_t xruns() const { auto& c = unit.counters(); return c.underruns + c.overruns + c.badPackets; }
    bool clean(double seconds, uint32_t rate, uint64_t xrunsBefore) const {
        double want = seconds * rate * 0.99; return outBreaks == 0 && inBreaks == 0 && double(outFrames) > want && double(inFrames) > want && xruns() == xrunsBefore;
    }
    std::string told() const { return fmt("(%.0f frames out, %.0f breaks; xruns %.0f", double(outFrames), double(outBreaks), double(xruns())) + fmt("; in %.0f breaks)", double(inBreaks)); }
};
static const uint16_t kMixerModels[] = {0x2081, 0x2080, 0x2030, 0x2031};

static bool onlyDiagonal(const DeviceModel& d) {
    const Model& m = d.model(); bool ok = true;
    for (int i = 0; i < m.mixerInputs; i++) for (int o = 0; o < m.mixerOutputs; o++) ok = ok && d.mixerLevel(i, o) == (i == m.sourceOfDaw(o) && o < m.dawChannels ? 0 : kSilence);
    for (int i = 0; i < m.sendInputs; i++) ok = ok && d.sendLevel(i) == kSilence;
    return ok;
}

static void attach(const std::string& hw) {
    std::printf("1 Attach\n");
    for (uint16_t pid : kMixerModels) {
        bool ok = true, heard = true; size_t requests = 0;
        for (PowerOn p : {PowerOn::Silent, PowerOn::PassThrough, PowerOn::AllOpen, PowerOn::Random}) {
            Rig r(pid, p); r.usb.logging = true; ok = ok && r.driver.attach(48000) == UsbStatus::Ok && onlyDiagonal(r.unit) && r.driver.pending() == 0; requests = r.usb.log.size();
            r.settle(); r.run(1); heard = heard && r.clean(1, 48000, r.xruns()) && r.unit.counters().unknownRequests == 0;
        }
        check(ok && heard, std::string(findModel(pid)->name) + fmt(": %.0f requests; the DAW is heard, sample for sample, from any power-on state", double(requests)));
    }
    // The same end state as M-Audio's own helper, recorded in R14.
    DeviceModel theirs(*findModel(0x2081), PowerOn::Random, 5); std::ifstream f(hw + "/official-panel/8r-panel.usbmon"); std::string line; int n = 0;
    while (std::getline(f, line)) {
        size_t s = line.find(" s "); if (line.find(" S Co") == std::string::npos || s == std::string::npos) continue;
        std::istringstream is(line.substr(s + 3)); unsigned v[5]; std::string w; for (auto& x : v) { is >> w; x = unsigned(std::strtol(w.c_str(), nullptr, 16)); }
        is >> w >> w; std::vector<uint8_t> d; while (is >> w) for (size_t i = 0; i + 1 < w.size(); i += 2) d.push_back(uint8_t(std::strtol(w.substr(i, 2).c_str(), nullptr, 16)));
        theirs.control({uint8_t(v[0]), uint8_t(v[1]), uint16_t(v[2]), uint16_t(v[3]), uint16_t(v[4])}, d); n++;
        if (v[0] == 0x21 && v[3] == 0x0600 && v[2] == 0x0200) break;
    }
    Rig ours(0x2081, PowerOn::Random, 9); ours.driver.attach(44100); bool same = n > 100;
    for (int i = 0; i < 16; i++) { for (int o = 0; o < 8; o++) same = same && theirs.mixerLevel(i, o) == ours.unit.mixerLevel(i, o); same = same && theirs.sendLevel(i) == ours.unit.sendLevel(i); }
    for (int i = 0; i < 4; i++) same = same && theirs.returnLevel(i) == ours.unit.returnLevel(i);
    auto fx = [](DeviceModel& d) { std::vector<uint8_t> b; for (Setup s : {Setup{0xa1, 0x81, 0x0100, 0x0600, 1}, Setup{0xa1, 0x81, 0x0200, 0x0600, 1}, Setup{0xa1, 0x81, 0x0300, 0x0600, 2}, Setup{0xa1, 0x81, 0x0400, 0x0600, 1}}) for (uint8_t v : d.control(s).data) b.push_back(v); return b; };
    check(same && fx(theirs) == fx(ours.unit), "8R: mixer, sends, returns and effects end exactly as M-Audio's own software leaves them");
}

static void rates() {
    std::printf("2 Rates\n");
    for (uint16_t pid : kMixerModels) {
        Rig r(pid); r.driver.attach(44100); bool ok = true; std::string why;
        for (uint32_t rate : {44100u, 48000u, 88200u, 96000u, 44100u}) {
            bool set = r.driver.setRate(rate) == UsbStatus::Ok; r.settle(); uint64_t x = r.xruns(); r.run(2);
            bool c = set && r.clean(2, rate, x) && r.unit.rate() == rate; if (!c) why += fmt(" %.0f ", rate) + r.told(); ok = ok && c;
        }
        check(ok, std::string(findModel(pid)->name) + ": changed while playing, 44.1 to 96 kHz and back, every sample in order" + why);
    }
}

static void drift(bool hour) {
    std::printf("3 Drift\n"); const double seconds = hour ? 3600 : 30;
    for (uint16_t pid : {uint16_t(0x2081), uint16_t(0x2031)}) for (double ppm : {200.0, -200.0}) {
        Rig r(pid, PowerOn::Silent); r.usb.jitterNanos = 60000; r.unit.setDrift(ppm); r.driver.attach(48000); r.settle(); uint64_t x = r.xruns(), startLate = r.driver.engine()->counters().lateWrites;
        double s0 = 0, h0 = 0, s1 = 0, h1 = 0; r.run(5); r.driver.engine()->zeroTimestamp(s0, h0); r.run(seconds - 5); r.driver.engine()->zeroTimestamp(s1, h1);
        double measured = ((s1 - s0) / (h1 - h0) * 1e9 / 48000 - 1) * 1e6; auto& c = r.driver.engine()->counters();
        check(r.clean(seconds, 48000, x) && c.lateWrites == startLate && c.restarts == 0, std::string(findModel(pid)->name) + fmt(" %+.0f ppm for %.0f s: every sample in order ", ppm, seconds) + r.told() + fmt(", late writes %.0f at start, %.0f after", double(startLate), double(c.lateWrites - startLate)));
        check(std::fabs(measured - ppm) < 3, fmt("  the clock given to CoreAudio follows the unit: %+.1f ppm, with 60 us of noise on the packet times", measured));
    }
    Rig r(0x2081, PowerOn::Silent); r.usb.jitterNanos = 60000; r.driver.attach(48000); r.run(10); double worst = 0, last = 0, lastS = 0, s, h;
    for (int i = 0; i < 20000; i++) { r.run(0.001); r.driver.engine()->zeroTimestamp(s, h); if (s != lastS) { if (last > 0) worst = std::max(worst, std::fabs((h - last) - (s - lastS) * 1e9 / 48000)); last = h; lastS = s; } }
    check(worst > 0 && worst < 15000, fmt("  zero timestamps move by %.1f us at most", worst / 1000));
}

static void externalClock() {
    std::printf("4 External clock\n");
    for (uint16_t pid : kMixerModels) {
        Rig r(pid); const Model& m = r.unit.model(); r.unit.setSpdif(48000); r.driver.attach(96000); r.settle();
        bool ok = r.driver.setExternalClock(true) == UsbStatus::Ok && r.unit.externalClock(); r.run(0.1);
        auto s = r.driver.poll(); r.settle(); uint64_t x = r.xruns(); r.run(1); ok = ok && s.locked && s.rate == 48000 && r.clean(1, 48000, x);
        r.unit.setSpdif(0); r.run(0.1); s = r.driver.poll(); bool lost = !s.locked && s.rate == m.noLockRate; r.settle(); x = r.xruns(); r.run(1); lost = lost && r.clean(1, m.noLockRate, x);
        r.unit.setSpdif(88200); r.run(0.1); s = r.driver.poll(); r.settle(); x = r.xruns(); r.run(1); bool back = s.locked && s.rate == 88200 && r.clean(1, 88200, x);
        bool in = r.driver.setExternalClock(false) == UsbStatus::Ok && !r.unit.externalClock();
        check(ok && lost && back && in, std::string(m.name) + fmt(": 48 kHz followed, lock lost (plays on at %.0f), 88.2 kHz followed, back to Internal", m.noLockRate));
        // chosen with nothing playing: the 8R and Ultra get the choice only with the stream, so until then their own power-on rate must not be followed (2026-12-24)
        Rig q(pid); q.unit.setSpdif(48000); q.driver.attach(48000, false); bool idle = q.driver.setExternalClock(true) == UsbStatus::Ok; q.run(0.1); s = q.driver.poll(); idle = idle && s.locked && s.unitRate == 48000 && s.rate == 48000;
        idle = idle && q.driver.startStream() == UsbStatus::Ok && q.unit.externalClock(); q.settle(); x = q.xruns(); q.run(1); idle = idle && q.clean(1, 48000, x); s = q.driver.poll(); check(idle && s.rate == 48000, std::string(m.name) + ": S/PDIF chosen while idle: the rate stays, and playing starts on the external clock");
    }
}

static void faults() {
    std::printf("5 Faults\n");
    { Rig r(0x2081); r.driver.attach(48000); r.settle(); uint64_t x = r.xruns(); r.unit.zeroLengthNext(16); r.run(1);
      check(r.driver.engine()->counters().gaps == 16 && r.outBreaks == 0 && r.xruns() == x, "16 empty input packets: the output does not miss a sample"); }
    { Rig r(0x2030); r.driver.attach(48000); r.settle(); uint64_t x = r.xruns(); r.usb.failInput(80); r.run(1); bool ok = r.outBreaks == 0 && r.xruns() == x; r.settle(); r.run(1);
      check(ok && r.clean(1, 48000, x), "10 ms of damaged input: output whole, input clean again afterwards"); }
    { Rig r(0x2081); r.unit.stallNext(2); bool ok = r.driver.attach(48000) == UsbStatus::Ok; int left = r.driver.pending(); r.driver.poll(); check(ok && left == 2 && r.driver.pending() == 0 && onlyDiagonal(r.unit), "two requests refused during attach: sent again, state complete"); }
    { Rig r(0x2081); r.driver.attach(48000); r.run(0.1); r.unit.timeoutNext(1); r.driver.setMix(0, 0, -6); bool waits = r.driver.pending() == 1; r.driver.poll(); check(waits && r.driver.pending() == 0 && r.unit.mixerLevel(0, 0) == -1536, "a fader move that times out reaches the unit on the next poll"); }
    { Rig r(0x2081); r.driver.attach(48000); r.settle(); uint64_t x = r.xruns(); r.usb.hold(20 * 8); r.usb.advanceMs(20); r.io(); r.run(0.2); r.settle(); r.run(1);
      bool none = r.driver.engine()->counters().restarts == 0; r.usb.hold(80 * 8); r.usb.advanceMs(80); r.io(); r.run(0.3); r.settle(); x = r.xruns(); r.run(1);
      check(none && r.driver.engine()->counters().restarts == 1 && r.clean(1, 48000, x), "driver held up 20 ms: streams go on; 80 ms: one restart, then clean"); }
}

// How far ahead a stream starts (F0144), and what happens when the Mac wants more.
static void starts() {
    std::printf("5a Start\n");
    for (uint16_t pid : kMixerModels) {
        Rig r(pid); bool ok = r.driver.attach(48000) == UsbStatus::Ok && r.usb.refused == 0; r.settle(); uint64_t x = r.xruns(); r.run(1);
        check(ok && r.clean(1, 48000, x), std::string(findModel(pid)->name) + ": starts at the first attempt on a Mac that wants 40 ms");
    }
    { Rig r(0x2081); r.usb.startLeadMs = 60; bool ok = r.driver.attach(48000) == UsbStatus::Ok && r.usb.refused == 1; r.settle(); uint64_t x = r.xruns(); r.run(1);
      check(ok && r.clean(1, 48000, x), "a Mac that wants 60 ms: starts at the second attempt, every sample in order"); }
    { Rig r(0x2030); r.usb.startLeadMs = 1000; bool gaveUp = r.driver.attach(48000) != UsbStatus::Ok && r.usb.refused == 3 && r.driver.engine()->state() == Engine::State::Failed;
      r.driver.poll(); gaveUp = gaveUp && r.usb.refused == 6; r.usb.startLeadMs = 40; r.driver.poll(); r.settle(); uint64_t x = r.xruns(); r.run(1);
      check(gaveUp && r.clean(1, 48000, x), "a Mac that refuses every start: three attempts, then it waits for the next poll; plays once the Mac accepts"); }
    { Rig r(0x2081); r.driver.attach(48000); r.settle(); r.usb.startLeadMs = 1000; r.usb.hold(80 * 8); r.usb.advanceMs(80); bool ended = r.driver.engine()->state() == Engine::State::Failed;
      r.usb.startLeadMs = 40; r.driver.poll(); r.settle(); uint64_t x = r.xruns(); r.run(1); check(ended && r.clean(1, 48000, x), "held up while playing, and then refused: gives up the same way and comes back"); }
}

// Input packets seen 3 ms late: M-Audio's input margin for macOS 10.11 and later (F0145) covers that, the older one does not.
static void lateInput() {
    std::printf("5b Late input\n");
    for (uint16_t pid : {uint16_t(0x2030), uint16_t(0x2031)}) for (bool old : {false, true}) {
        bool ok = true; std::string told;
        for (uint32_t rate : {44100u, 48000u, 88200u, 96000u}) {
            Rig r(pid, PowerOn::Silent); r.client = 0; r.usb.inputDelay = 3 * 8; r.driver.attach(rate); r.usb.advanceMs(500); Engine* e = r.driver.engine();
            const auto& l = r.driver.model().latencyAt(rate); const int64_t margin = old ? l.marginOut : l.marginIn; const int n = int(rate / 1000); const uint64_t before = e->counters().lateReads;
            std::vector<float> in(size_t(n * r.driver.model().streamInputs())); double s = 0, h = 0;
            for (int ms = 0; ms < 1000; ms++) { r.usb.advanceMs(1); if (e->zeroTimestamp(s, h)) e->read(int64_t(s + (r.usb.hostNanos() - h) * 1e-9 * rate) - margin - n, n, in.data()); }
            const uint64_t late = e->counters().lateReads - before; ok = ok && h > 0 && (old ? late > 900 : late == 0); told += fmt(" %.0f", double(late));
        }
        check(ok, std::string(findModel(pid)->name) + (old ? ": with the older margin the same reads come too early:" : ": input seen 3 ms late, every rate, no read too early:") + told);
    }
    // Packets show when their transfer is done, and here 1 ms after that: more than the real Pro on macOS 14 (docs/feasibility/pro-packet-times-14.8.9.log).
    for (uint16_t pid : {uint16_t(0x2081), uint16_t(0x2080), uint16_t(0x2012)}) {
        bool ok = true; std::string told;
        for (uint32_t rate : {44100u, 48000u}) {
            Rig r(pid, PowerOn::Silent); r.client = 0; r.usb.inputDelay = r.usb.packetsPerSecond() / 1000; r.driver.attach(rate); r.usb.advanceMs(500); Engine* e = r.driver.engine();
            const int64_t margin = r.driver.model().latencyAt(rate).marginIn; const int n = int(rate / 1000); const uint64_t before = e->counters().lateReads; std::vector<float> in(size_t(n * r.driver.model().streamInputs())); double s = 0, h = 0;
            for (int ms = 0; ms < 1000; ms++) { r.usb.advanceMs(1); if (e->zeroTimestamp(s, h)) e->read(int64_t(s + (r.usb.hostNanos() - h) * 1e-9 * rate) - margin - n, n, in.data()); }
            const uint64_t late = e->counters().lateReads - before; ok = ok && h > 0 && late == 0; told += fmt(" %.0f", double(late));
        }
        check(ok, std::string(findModel(pid)->name) + ": input seen 1 ms late, no read too early at its own margin:" + told);
    }
}

static void unplug() {
    std::printf("6 Unplug, replug, two units\n");
    Rig a(0x2081), b(0x2030); a.driver.attach(48000); b.driver.attach(96000); a.unit.setDrift(150); b.unit.setDrift(-150); a.settle(); b.settle();
    a.run(1); b.run(1); uint64_t xb = b.xruns(); bool both = a.outBreaks + b.outBreaks + a.inBreaks + b.inBreaks == 0;
    a.unit.unplug(); a.run(0.1); b.clear(); b.run(1); bool gone = a.driver.engine()->state() == Engine::State::Gone && !a.driver.poll().reachable && a.driver.setRate(44100) == UsbStatus::NoDevice;
    check(both, "8R and C400 at once, different rates and clocks: both whole"); check(gone, "8R unplugged while playing: noticed, no hang"); check(b.clean(1, 96000, xb), "  the C400 plays on");
    a.driver.setMix(0, 5, -12); a.unit.replug(PowerOn::AllOpen); a.run(0.01); bool ok = a.driver.attach(48000) == UsbStatus::Ok; a.settle(); uint64_t x = a.xruns(); a.run(1);
    check(ok && a.unit.mixerLevel(0, 5) == -3072 && a.unit.mixerLevel(3, 3) == kSilence && a.clean(1, 48000, x), "  plugged in again: the mix is restored, including a change made while it was away");
}

static void controls() {
    std::printf("7 Controls and meters\n");
    for (uint16_t pid : kMixerModels) {
        Rig r(pid); const Model& m = r.unit.model(); r.unit.source = nullptr; r.client = 0; r.unit.setInput(1, {500, 0.5}); r.driver.attach(48000); r.run(0.1);
        r.usb.logging = true; r.usb.log.clear(); r.driver.setMix(m.sourceOfHardware(1), 2, -6); r.driver.setMix(m.sourceOfHardware(1), 2, -6); size_t sent = r.usb.log.size();
        r.driver.setSend(m.sourceOfHardware(1), 0); r.driver.setEffect(4, 1, 0.5, 0.5); r.driver.setReturn(0, 0); r.run(0.1); r.driver.poll(); r.unit.resetPeaks(); r.run(0.2); auto s = r.driver.poll();
        auto db = [](double v) { return 20 * std::log10(v); };
        check(sent == 1 && std::fabs(r.unit.outputPeakDb(2) + 12.04) < 0.1 && std::fabs(r.unit.outputPeakDb(0) + 6.02) < 0.1 && r.unit.outputPeakDb(3) < -200 && r.unit.counters().unknownRequests == 0,
              std::string(m.name) + ": input 2 at -6 dB to output 3, by effect send and return to output 1; an equal value is not sent twice");
        check(std::fabs(db(s.inputs[1]) + 6.02) < 0.1 && std::fabs(db(s.outputs[2]) + 12.04) < 0.1 && std::fabs(db(s.outputs[0]) + 6.02) < 0.1 && s.inputs[0] == 0 && s.fxReturn.size() == 2 && std::fabs(db(s.fxReturn[0]) + 6.02) < 0.1, "  the meters agree, the effect return's too");
    }
}

static void firmware() {
    std::printf("8 Firmware versions\n");
    Rig r(0x2081); r.unit.setFirmware(0x0120); bool ok = !r.driver.firmwareKnown() && r.driver.attach(48000) == UsbStatus::Ok; r.settle(); uint64_t x = r.xruns(); r.run(1);
    check(ok && r.clean(1, 48000, x) && r.unit.counters().firmwareAttempts == 0, "an older version is reported, works, and is never written to");
}

static void mixer() {
    std::printf("9 The mix\n");
    for (uint16_t pid : kMixerModels) {
        Rig r(pid); const Model& m = r.unit.model(); r.unit.source = nullptr; r.client = 2; r.unit.setInput(0, {500, 0.25}); r.driver.attach(48000);
        const int daw = m.sourceOfDaw(0), hw = m.sourceOfHardware(0); std::string bad;
        auto measure = [&](Mix x) { r.driver.setMix(x); r.run(0.05); r.unit.resetPeaks(); r.run(0.1); };
        auto expect = [&](const char* what, std::vector<double> want) {
            for (size_t o = 0; o < want.size(); o++) { double got = r.unit.outputPeakDb(int(o)); if (want[o] < -200 ? got > -200 : std::fabs(got - want[o]) > 0.15) bad += fmt(" %s: output %.0f", 0, 0) .substr(0, 0) + " " + what + fmt(" out%.0f=%.2f", double(o + 1), got); }
        };
        const double t = 20 * std::log10(0.25), c = t - 3.01; Mix base = Mix::defaults(m); measure(base); expect("default", {t, -999, -999});
        Mix x = base; x.mixes[0].sources[size_t(daw)].level = 6; measure(x); expect("DAW at +6 dB", {t + 6, -999});
        bool node0 = r.unit.mixerLevel(daw, 0) == 0; if (!node0) bad += " (+6 dB not carried by the samples)";
        x = base; x.mixes[0].sources[size_t(daw)].pan = 0; measure(x); expect("centre", {c, c});
        x.mixes[0].sources[size_t(daw)].mute = true; measure(x); expect("mute", {-999, -999});
        x = base; x.mixes[0].sources[size_t(daw + 1)].solo = true; measure(x); expect("other solo", {-999, -999});
        x = base; x.mixes[0].level = -6; measure(x); expect("master -6", {t - 6, -999});
        x = base; x.mixes[0].balance = 1; measure(x); expect("balance right", {-999, -999});
        x = base; x.mixes[0].swap = true; measure(x); expect("swap", {-999, t});
        x = base; x.mixes[0].width = 0; measure(x); expect("mono", {t, t});
        x = base; x.mixes[0].sources[size_t(hw)].level = 0; x.mixes[0].sources[size_t(hw)].pan = -1; r.client = 0; measure(x); expect("input 1", {t, -999});
        x.inputsOff = true; measure(x); expect("DAW monitors", {-999, -999}); r.client = 2;
        x = base; x.mixes[0].sources[size_t(hw)].level = 9; x.clamp(m); bool capped = x.mixes[0].sources[size_t(hw)].level == 0;
        check(bad.empty() && capped && r.unit.counters().unknownRequests == 0, std::string(m.name) + ": boost, pan, mute, solo, master, balance, swap, width, input monitoring" + bad);
    }
}

static void modes() {
    std::printf("10 Bus power and USB 1.1\n"); using P = Unit::Power;
    Rig r(0x2080); r.driver.attach(48000); r.settle(); r.clear(); const uint64_t x = r.xruns();
    auto is = [&](P p, uint16_t off) { r.run(0.1); auto& s = r.driver.poll(); return s.power == p && s.inputsOff == off && s.outputsOff == off && s.dawOff == 0; };
    bool full = is(P::Adapter, 0); r.unit.setAdapter(false); bool bus = is(P::Bus, 0x3c); r.run(0.01); r.driver.setMix(8, 2, 0); r.run(0.1); r.unit.resetPeaks(); r.run(1);
    bool quiet = r.unit.outputPeakDb(2) < -200 && r.unit.outputPeakDb(0) > -10; r.unit.setAdapter(true); bool back = is(P::Adapter, 0);
    check(full && bus && back && quiet && r.clean(1.2, 48000, x), "Ultra: adapter out and in while playing: inputs and outputs 3-6 reported lost, then back; the audio never stops " + r.told());
    Rig b(0x2080); b.unit.setAdapter(false); b.driver.detach(); b.unit.unplug(); b.unit.replug(); b.driver.attach(48000); b.run(0.1); bool started = b.driver.poll().power == P::Bus;
    b.unit.setAdapter(true); b.run(0.1); auto s = b.driver.poll(); bool restart = s.power == P::Restart && s.inputsOff == 0x3c;
    b.driver.detach(); b.unit.unplug(); b.unit.replug(); b.driver.attach(48000); b.run(0.1); s = b.driver.poll();
    check(started && restart && s.power == P::Adapter && !s.inputsOff, "Ultra: started on bus power it stays limited on the adapter until it is power cycled");
    Rig e(0x2081); e.unit.setAdapter(false); e.driver.attach(48000); e.run(0.1); check(e.driver.poll().power == P::Unknown && !e.driver.poll().inputsOff, "8R: no power mode, nothing lost");

    Rig u(0x2080, PowerOn::Random, 1, true); u.usb.logging = true; const Model& m = u.driver.model(); bool ok = true; std::string why; u.driver.attach(48000);
    for (uint32_t rate : {48000u, 44100u, 48000u}) for (double ppm : {200.0, -200.0}) {
        u.unit.setDrift(ppm); bool set = u.driver.setRate(rate) == UsbStatus::Ok; u.settle(); uint64_t y = u.xruns(); u.run(5); u.driver.poll(); bool c = set && u.clean(5, rate, y); if (!c) why += u.told(); ok = ok && c;
    }
    check(ok && m.streamInputs() == 2 && m.streamOutputs() == 2 && onlyDiagonal(u.unit) && u.driver.pending() == 0, "Ultra on USB 1.1: 2 in / 2 out at 44.1 and 48 kHz, +-200 ppm, every sample in order; the mixer is set as usual" + why);
    bool refused = u.driver.setRate(96000) != UsbStatus::Ok && u.driver.setExternalClock(true) != UsbStatus::Ok && u.driver.rate() == 48000 && !u.driver.externalClock(), asked = false;
    u.run(1); for (auto& q : u.usb.log) asked = asked || q.request == 0x85 || (q.request == 0x0b && q.value == 2); auto& t = u.driver.poll();
    check(refused && !asked && u.unit.counters().unknownRequests == 0 && t.reachable && t.locked && t.inputsOff == 0xfc && t.dawOff == 0xfc && t.outputsOff == 0xfc, "  96 kHz and S/PDIF are refused, the status block is never asked for, channels 3-8 are reported lost");
    check(m.latencyAt(48000).marginIn == 120 && m.latencyAt(48000).marginOut == 120 && m.latencyAt(48000).input == 109 && m.latencyAt(44100).marginIn == 110 && m.latencyAt(44100).output == 105, "  it reports M-Audio's USB 1.1 latency");
}

static void frontPanel() {
    std::printf("11 C-series: front panel and C600 power\n");
    for (uint16_t pid : {uint16_t(0x2030), uint16_t(0x2031)}) {
        Rig r(pid); const Model& m = r.driver.model(); const std::string name = m.name; const bool keys5 = m.regTransportTable != kNone; r.driver.attach(48000); r.settle();
        auto reg = [&](int which, uint16_t n) { return r.unit.control({0xa1, 3, uint16_t(which), 0x2001, n}).data; };
        auto pressed = [&] { std::vector<uint8_t> rep, got; while (r.unit.interruptIn(rep)) if (rep[2]) { got.push_back(rep[0]); got.push_back(rep[2]); } return got; };
        const uint8_t all = pid == 0x2030 ? 3 : 7; using B = std::vector<uint8_t>;
        bool start = reg(m.regMasterKnob, 1)[0] == all && reg(m.regButtonTable, 16) == B({0, 0x5b, 0, 0x2c, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}) && (!keys5 || reg(m.regTransportTable, 10) == B({0, 0x59, 0, 0x5a, 0, 0x2c, 0, 0x2c, 0, 0x5b}));
        check(start && r.driver.pending() == 0, name + ": at attach, every analog pair on the knob and M-Audio's own keys, as its helper sends them");
        r.unit.pressMulti(); pressed(); FrontPanel f; f.knob = 1; f.multi[0] = {FrontPanel::kCommand | FrontPanel::kShift, 0x15}; f.multi[1] = {0, 0}; f.multi[2] = {0, 0x3e}; f.transport[4] = {FrontPanel::kCommand, 0x2c};
        r.unit.stallNext(3); r.driver.setFrontPanel(f); bool waits = r.driver.pending() == 3; r.run(0.02); r.driver.poll();
        for (int i = 0; i < 3; i++) r.unit.pressMulti(); if (keys5) r.unit.pressTransport(4);
        B want = {10, 0x15, 0, 0x3e, 10, 0x15}; if (keys5) want.insert(want.end(), {8, 0x2c});
        check(waits && r.driver.pending() == 0 && pressed() == want && reg(m.regMasterKnob, 1)[0] == 1, "  new keys after three failed writes: sent again, the sequence starts at step 1, the empty step is skipped");
        r.driver.detach(); r.unit.unplug(); r.unit.replug(); r.driver.attach(48000); check(reg(m.regMasterKnob, 1)[0] == 1 && reg(m.regButtonTable, 16)[1] == 0x15 && r.unit.counters().unknownRequests == 0, "  plugged in again: knob and keys are back");
    }
    using P = Unit::Power; Rig r(0x2031); r.usb.controlPackets = 4; r.driver.attach(48000);     // 0.5 ms a request: this client stands still during poll()'s two, CoreAudio's does not
    r.settle(); const uint64_t x = r.xruns();
    auto is = [&](P p, uint16_t in, uint16_t out) { r.run(0.1); auto s = r.driver.poll(); r.run(0.01); return s.power == p && s.inputsOff == in && s.outputsOff == out && !s.dawOff; };
    bool a = is(P::Adapter, 0, 0); r.unit.setAdapter(false); bool b = is(P::Bus, 0x0c, 0x30); r.unit.setAdapter(true); bool c = is(P::Adapter, 0, 0);
    check(a && b && c && r.clean(0.3, 48000, x), "C600: adapter out and in while playing: inputs 3-4 and outputs 5-6 lost, then back; the audio never stops " + r.told());
    Rig q(0x2030); q.unit.setAdapter(false); q.driver.attach(48000); q.run(0.1); auto s = q.driver.poll(); check(s.power == P::Unknown && !s.inputsOff && !s.outputsOff, "C400: always on USB power, nothing lost");
}

// The Pro: no mixer, stereo interfaces, and a unit that slips unless it is started afresh at each change of mode (R37).
static void pro() {
    std::printf("12 Fast Track Pro\n");
    struct Case { StreamMode m; uint32_t rate; bool in1, out1; };             // the counted channels are the first input and output of the unit
    auto mode = [](int o1, int o2, int i1, int i2, bool deep) { StreamMode m; m.out[0] = o1; m.out[1] = o2; m.in[0] = i1; m.in[1] = i2; m.deep = deep; return m; };
    int good = 0, tried = 0; uint64_t unknown = 0; std::string bad;
    for (uint32_t rate : {44100u, 48000u, 88200u, 96000u}) for (int bits = 1; bits < 32; bits++) {
        const StreamMode m = mode(bits & 1, bits >> 1 & 1, bits >> 2 & 1, bits >> 3 & 1, bits >> 4 & 1); if (!m.fits(rate)) continue;
        Rig r(0x2012); r.unit.setSpdif(m.in[1] ? rate : 0); r.driver.setMode(m); bool ok = r.driver.attach(rate) == UsbStatus::Ok; r.settle(); const uint64_t x = r.xruns(); r.run(0.5);
        const double want = 0.5 * rate * 0.98; ok = ok && r.outBreaks == 0 && r.inBreaks == 0 && r.xruns() == x && r.usb.resets == 1;
        if (m.out[0]) ok = ok && double(r.outFrames) > want;
        if (m.in[0]) ok = ok && double(r.inFrames) > want;
        tried++; good += ok; unknown += r.unit.counters().unknownRequests; if (!ok) bad += fmt(" %.0f/%.0f", rate, bits) + r.told();
    }
    check(good == tried && !unknown, fmt("%.0f of %.0f modes play and record, sample for sample, each after one fresh start", good, tried) + bad);
    { Rig r(0x2012); StreamMode m; m.in[1] = true; bool refused = r.driver.setMode(mode(0, 0, 0, 0, true)) != UsbStatus::Ok && r.driver.setMode(m) != UsbStatus::Ok; r.driver.attach(48000);
      refused = refused && r.driver.setRate(96000) != UsbStatus::Ok; r.driver.setMode(mode(0, 0, 1, 0, true)); r.driver.setRate(96000); r.driver.setMode(StreamMode()); r.settle(); const uint64_t x = r.xruns(); r.run(0.5);
      check(refused && r.driver.rate() == 48000 && r.clean(0.5, 48000, x), "four 24-bit pairs, nothing at all, and 96 kHz both ways are refused; back from 96 kHz in to the default: 48 kHz " + r.told()); }
    { Rig r(0x2012); r.driver.attach(48000); r.run(0.2); r.usb.logging = true; bool ok = true;
      for (int i = 0; i < 20; i++) { r.driver.stopStream(); r.run(0.02); ok = ok && r.driver.startStream() == UsbStatus::Ok; r.settle(); r.run(0.1); ok = ok && r.outBreaks + r.inBreaks == 0 && r.inFrames > 4000; }
      check(ok && r.usb.resets == 1 && r.usb.log.empty(), "20 stops and starts: no request to the unit, no slip, every one clean"); }
    { Rig r(0x2012); const bool took = r.driver.attach(48000, false) == UsbStatus::Ok && r.usb.resets == 1 && r.unit.configuration().value == r.driver.model().plain.configuration; r.run(0.2);
      const bool plays = r.driver.startStream() == UsbStatus::Ok && r.usb.resets == 1; r.settle(); uint64_t x = r.xruns(); r.run(0.5); const bool first = r.clean(0.5, 48000, x); r.driver.stopStream();
      const bool woke = r.driver.attach(48000, false) == UsbStatus::Ok && r.usb.resets == 1, again = r.driver.startStream() == UsbStatus::Ok && r.usb.resets == 2; r.settle(); x = r.xruns(); r.run(0.5);
      check(took && plays && first && woke && again && r.clean(0.5, 48000, x), "taken from macOS on arrival; the first stream starts on that, without a second reset; after a sleep the next stream starts afresh " + r.told()); }
    { Rig r(0x2012); std::mt19937 g{3}; r.unit.source = [&](uint64_t, double* in) { for (int c = 0; c < 4; c++) in[c] = (double(g() % 200) - 100) / 8388608.0; };
      r.driver.attach(48000); r.run(1); const bool calm = r.usb.resets == 1; r.unit.slip(); int ms = 0; for (; ms < 1000 && r.usb.resets == 1; ms += 50) { r.run(0.05); r.driver.poll(); }
      r.run(0.3); r.driver.poll(); r.run(1); std::vector<float> in(4800 * 2); double peak = 0; { Guard l(r.usb.lock); r.driver.engine()->read(r.driver.engine()->inputPosition() - 4800, 4800, in.data()); } for (float v : in) peak = std::max(peak, double(std::fabs(v)));
      check(calm && r.usb.resets == 2 && peak > 0 && peak < 2e-5, fmt("a slip in the middle of open-input noise: seen and cured %.0f ms later, no false alarm before or after", ms)); }
    { Rig r(0x2012); r.unit.source = [](uint64_t f, double* in) { in[0] = in[1] = (double(f * 7919 % 8192) * 256 + 255) / 8388608.0; };         // made to look like a slip: the lowest byte never moves
      r.driver.attach(48000); for (int i = 0; i < 100; i++) { r.run(0.05); r.driver.poll(); } const int n = r.usb.resets; for (int i = 0; i < 40; i++) { r.run(0.05); r.driver.poll(); }
      check(n == 4 && r.usb.resets == 4 && r.driver.engine()->state() == Engine::State::Running, "sound that looks like a slip: started afresh three times, then left alone and it plays on"); }
    { Rig r(0x2012); r.unit.setSpdif(44100); r.driver.setMode(mode(1, 1, 1, 1, false)); r.driver.attach(48000); auto wait = [&](uint32_t want) { int ms = 0; for (; ms < 3000 && r.driver.rate() != want; ms += 50) { r.run(0.05); r.driver.poll(); } r.run(0.2); r.driver.poll(); r.run(0.1); r.driver.poll(); r.settle(); return ms; };
      const int a = wait(44100); bool ok = r.driver.poll().locked; r.unit.setSpdif(48000); const int b = wait(48000); const uint64_t x = r.xruns(); r.run(0.5); ok = ok && r.clean(0.5, 48000, x);
      check(ok && a < 1000 && b < 1000, fmt("S/PDIF in is the clock: 44.1 kHz followed after %.0f ms, 48 after %.0f, then clean ", a, b) + r.told());
      r.unit.setSpdif(0); r.run(0.5); r.driver.poll(); r.clear(); const uint64_t y = r.xruns(); r.run(0.5); check(r.driver.rate() == 48000 && r.clean(0.5, 48000, y), "its cable pulled: the unit runs on at the last rate, and so do we " + r.told()); }
    { Rig r(0x2012); r.client = 0; StreamMode m; m.ac3 = true; int64_t want = -1; uint64_t same = 0, other = 0; auto word = [](int64_t t) { return int16_t(uint32_t(t * 40503) >> 3); };      // every value, full scale included
      r.unit.encoded = [&](int16_t a, int16_t b) { if (want < 0) { if (b != 0x7fff || a != 0x1234) return; want = 0; } else { (a == word(want) && b == int16_t(~word(want)) ? same : other)++; want++; } };
      const bool ok = r.driver.setMode(m) == UsbStatus::Ok && r.driver.attach(48000) == UsbStatus::Ok; Mix quiet = r.driver.mix(); quiet.mixes[1].trimL = -20; r.driver.setMix(quiet); int64_t next = -1, mark = 0;
      for (int ms = 0; ms < 1500; ms++) { r.usb.advanceMs(1); Engine* e = r.driver.engine(); const int64_t have = e->inputPosition() + 480; if (next < 0) { next = have; mark = have + 4800; } std::vector<float> f;
        for (; next < have; next++) { const int64_t k = next - mark - 1; const int16_t a = k == -1 ? 0x1234 : k < 0 ? int16_t(0) : word(k), b = k == -1 ? 0x7fff : k < 0 ? int16_t(0) : int16_t(~word(k)); f.push_back(a / 32768.f); f.push_back(b / 32768.f); }
        if (!f.empty()) e->write(next - int64_t(f.size() / 2), int(f.size() / 2), f.data()); }
      r.unit.encoded = nullptr; m.ac3 = false; const bool back = r.driver.setMode(m) == UsbStatus::Ok; r.client = 1; r.settle(); const uint64_t x = r.xruns(); r.run(0.5);
      check(ok && !other && same > 48000 && back && r.clean(0.5, 48000, x), fmt("AC-3: %.0f frames leave S/PDIF out bit for bit whatever the volume (%.0f wrong); then sound again ", double(same), double(other)) + r.told()); }
    { Rig r(0x2012); r.client = 2; r.driver.attach(48000); Mix q = r.driver.mix(); q.mixes[0].trimL = -20; r.driver.setMix(q); r.settle(); r.run(0.3); const double low = r.unit.outputPeakDb(0); r.driver.poll(); r.run(0.1); const auto st = r.driver.poll(); q.mixes[0].muteL = true; r.driver.setMix(q); r.run(0.1); r.unit.resetPeaks(); r.run(0.2);
      check(std::fabs(low + 32.04) < 0.1 && std::isinf(r.unit.outputPeakDb(0)) && st.outputs.size() == 4 && std::fabs(20 * std::log10(st.outputs[0]) + 32.04) < 0.1 && st.inputs.size() == 2 && st.inputs[0] > 0.4f, fmt("volume in the driver: -20 dB on a -12 dB tone gives %.1f dB, mute silences it, the meters show it", low)); }
    { bool ok = true; std::string why; for (uint32_t rate : {48000u, 44100u}) { Rig r(0x2012); r.driver.attach(rate); r.settle(); r.unit.outSizes.clear(); const uint64_t x = r.xruns(); r.run(20);
        ok = ok && r.clean(20, rate, x) && r.unit.outSizes == (rate == 48000 ? std::set<size_t>{48} : std::set<size_t>{44, 45}); why += r.told(); }
      check(ok, "the Mac is the clock: output packets of one size (48; 44 and 45) for 20 s, whatever the input's do " + why); }
    { Rig r(0x2012); r.unit.setSpdif(48000); r.unit.setDrift(80); r.driver.setMode(mode(1, 1, 1, 1, false)); r.driver.attach(48000); r.settle(); r.unit.outSizes.clear(); const uint64_t x = r.xruns(); r.run(20);
      check(r.clean(20, 48000, x) && r.unit.outSizes.size() > 1, "S/PDIF is the clock, 80 ppm off for 20 s: the outputs follow the input's packets " + r.told()); }
    { Rig r(0x2012); r.driver.attach(48000); r.settle(); const auto g = r.driver.engine()->counters().gaps; const int64_t p = r.driver.engine()->inputPosition(); r.usb.cutInput(5); r.run(1); const int64_t n = r.driver.engine()->inputPosition() - p;
      check(r.driver.engine()->counters().gaps == g + 5 && std::llabs(n - 48000) <= 2, fmt("five input packets cut in half: filled up with silence, the timeline does not move (%.0f frames in a second)", double(n)));
    }
    { Rig o(0x2012); o.driver.setMode(mode(1, 0, 0, 0, true)); o.driver.attach(96000); o.run(1); double s0 = 0, h0 = 0, s1 = 0, h1 = 0; const bool z = o.driver.engine()->zeroTimestamp(s0, h0); o.run(1); o.driver.engine()->zeroTimestamp(s1, h1);
      check(z && std::fabs((s1 - s0) / (h1 - h0) * 1e9 - 96000) < 20, fmt("output alone keeps its own time: %.1f frames a second at 96 kHz", (s1 - s0) / (h1 - h0) * 1e9)); }
    { Rig r(0x2012); r.driver.attach(48000); r.settle(); r.unit.unplug(); r.run(0.1); const bool gone = r.driver.engine()->state() == Engine::State::Gone; r.driver.detach(); r.unit.replug(); const bool back = r.driver.attach(48000) == UsbStatus::Ok; r.settle(); const uint64_t x = r.xruns(); r.run(0.5);
      check(gone && back && r.clean(0.5, 48000, x), "unplugged and plugged in again " + r.told()); }
}

int main(int argc, char** argv) {
    std::string hw = "../docs/re/hw"; bool hour = false, only = false;
    for (int i = 1; i < argc; i++) { if (!std::strcmp(argv[i], "--hw") && i + 1 < argc) hw = argv[++i]; else if (!std::strcmp(argv[i], "--long")) hour = true; else if (!std::strcmp(argv[i], "--pro")) only = true; }
    if (!only) { attach(hw); rates(); drift(hour); externalClock(); faults(); starts(); lateInput(); unplug(); controls(); firmware(); mixer(); modes(); frontPanel(); }
    pro();
    std::printf("\n%d passed, %d failed\n", gPassed, gFailed); return gFailed ? 1 : 0;
}
