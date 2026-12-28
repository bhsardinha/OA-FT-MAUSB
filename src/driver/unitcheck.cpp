// unitcheck: the driver's own core and USB code with a real plain unit (Fast Track Pro), nothing installed, no CoreAudio. Clicks at -20 dB on each output
// in turn; prints where each input hears them, on the driver's own timeline, the noise of each input, and the engine's counters.
// usage: unitcheck [--quick]       --quick: the default mode only. With a cable from output 1 to input 1: Mix knob at PB, input 1 on Line (the unit's manual).
// Takes the unit from Apple's driver while it runs; at the end the unit enumerates again and Apple's driver has it back.
#include "../core/Unit.h"
#include "Time.h"
#include "UsbTransport.h"
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <cstring>
#include <mach/mach_time.h>
#include <unistd.h>
using namespace ft;

static io_service_t findPlain() {
    size_t n; const Model* t = modelTable(n);
    for (size_t k = 0; k < n; k++) if (t[k].isPlain()) {
        CFMutableDictionaryRef d = IOServiceMatching("IOUSBHostDevice"); int v = kVendorId, p = t[k].productId; CFNumberRef a = CFNumberCreate(nullptr, kCFNumberIntType, &v), b = CFNumberCreate(nullptr, kCFNumberIntType, &p);
        CFDictionarySetValue(d, CFSTR("idVendor"), a); CFDictionarySetValue(d, CFSTR("idProduct"), b); CFRelease(a); CFRelease(b); if (io_service_t s = IOServiceGetMatchingService(kIOMasterPortDefault, d)) return s;
    }
    return 0;
}
static double db(double v) { return 20 * std::log10(v + 1e-9); }

// Streams for `seconds`, writing 20 ms ahead. Returns false when no stream runs.
static bool listen(Unit& u, UsbTransport& t, double seconds, bool clicks) {
    const int ci = u.model().streamInputs(), co = u.model().streamOutputs(); const uint32_t rate = u.rate(); const int gap = int(rate / 5), length = 8;
    std::vector<std::vector<float>> rec(size_t(std::max(ci, 1))); int64_t from = -1, read = 0, wrote = 0, origin = 0; uint64_t line = u.timeline(); int restarts = 0; Unit::Status s;
    const double begin = machToNanos(mach_absolute_time());
    for (int tick = 0; machToNanos(mach_absolute_time()) - begin < seconds * 1e9; tick++) {
        if (tick % 20 == 0) { s = u.poll(); if (u.timeline() != line) { line = u.timeline(); restarts++; from = -1; for (auto& r : rec) r.clear(); } }
        { Guard g(t.lock); Engine* e = u.engine(); if (!e || e->state() != Engine::State::Running) { usleep(5000); continue; }
          e->service(); const int64_t have = e->inputPosition();
          if (from < 0) { from = read = have; wrote = have; origin = have + rate / 2; }
          const int n = int(have - read); std::vector<float> in(size_t(std::max(n, 0) * ci));
          if (n > 0 && ci) { e->read(read, n, in.data()); for (int f = 0; f < n; f++) for (int c = 0; c < ci; c++) rec[size_t(c)].push_back(in[size_t(f * ci + c)]); } read = have;
          const int64_t until = have + rate / 50; const int m = int(until - wrote);
          if (m > 0 && co) { std::vector<float> out(size_t(m * co)); for (int f = 0; f < m; f++) { const int64_t p = wrote + f - origin; if (clicks && p >= 0 && p % gap < length && p / gap < co) out[size_t(f * co + p / gap)] = .1f; } e->write(wrote, m, out.data()); } wrote = until; }
        usleep(5000);
    }
    Engine::Counters c; Engine::State state; { Guard g(t.lock); if (!u.engine()) { std::puts("    no stream"); return false; } c = u.engine()->counters(); state = u.engine()->state(); }
    std::printf("    %s; gaps %llu, late writes %llu, restarts %d+%llu, corrections %llu%s\n", state == Engine::State::Running ? "running" : "NOT RUNNING", c.gaps, c.lateWrites, restarts, c.restarts, c.corrections, s.external ? s.locked ? ", S/PDIF clock locked" : ", S/PDIF clock NOT locked" : "");
    bool good = state == Engine::State::Running && c.gaps < 20 && !restarts && !c.restarts;
    for (int i = 0; i < ci; i++) {
        auto& r = rec[size_t(i)]; const int64_t o = origin - from; double e = 0; int64_t n = 0; for (int64_t p = o - rate / 4; p < o; p++) if (p >= 0 && p < int64_t(r.size())) { e += r[size_t(p)] * r[size_t(p)]; n++; }
        const double noise = n ? std::sqrt(e / double(n)) : 0; std::printf("    in %d: noise %.1f dB", i + 1, db(noise)); if (i < 2 && u.mode().in[0] && (noise < 1e-7 || noise > 1e-3)) good = false;      // an open converter input is never silent, nor loud
        for (int k = 0; clicks && k < co; k++) {
            const int64_t b = o + int64_t(k) * gap; double best = 0; int64_t at = 0; for (int64_t p = b; p < b + gap - 200 && p < int64_t(r.size()); p++) if (p >= 0 && std::fabs(r[size_t(p)]) > best) { best = std::fabs(r[size_t(p)]); at = p; }
            while (at > b && std::fabs(r[size_t(at - 1)]) > best / 4) at--; if (best > noise * 8 + 1e-5) std::printf(", out %d at %.1f dB after %lld", k + 1, db(best), at - b);
        }
        std::puts("");
    }
    if (!good) std::puts("    NOT GOOD");
    return good;
}

int main(int argc, char** argv) {
    const bool quick = argc > 1 && !std::strcmp(argv[1], "--quick"); io_service_t s = findPlain(); if (!s) { std::puts("no unit"); return 1; }
    std::string why; auto t = UsbTransport::open(s, why); IOObjectRelease(s); if (!t) { std::printf("open: %s\n", why.c_str()); return 1; }
    int bad = 0;
    { Unit u(*t, *findModel(t->productId())); std::printf("%s, firmware 0x%04x\n", u.model().name, t->bcdDevice()); std::fflush(stdout);
      struct Case { const char* what; bool o1, o2, i1, i2, deep; uint32_t rate; }; static const Case cases[] = {
          {"24-bit, 2 in / 4 out", 1, 1, 1, 0, 1, 48000}, {"24-bit, 2 in / 4 out", 1, 1, 1, 0, 1, 44100}, {"16-bit, 2 in / 4 out", 1, 1, 1, 0, 0, 48000},
          {"16-bit, 4 in / 4 out, S/PDIF clock", 1, 1, 1, 1, 0, 44100}, {"24-bit, 4 in / 2 out, S/PDIF clock", 1, 0, 1, 1, 1, 44100}, {"24-bit, 2 in", 0, 0, 1, 0, 1, 96000}, {"24-bit, 2 out", 1, 0, 0, 0, 1, 88200}, {"24-bit, 2 in / 4 out", 1, 1, 1, 0, 1, 48000}};
      bool attached = false;
      for (auto& c : cases) {
          StreamMode m; m.out[0] = c.o1; m.out[1] = c.o2; m.in[0] = c.i1; m.in[1] = c.i2; m.deep = c.deep; std::printf("%s, %u Hz\n", c.what, c.rate);
          if (attached) u.stopStream(); const double a = machToNanos(mach_absolute_time()); UsbStatus r = u.setMode(m); if (r == UsbStatus::Ok && attached) r = u.setRate(c.rate);
          if (r == UsbStatus::Ok) r = attached ? u.startStream() : u.attach(c.rate); attached = true; std::printf("    started in %.0f ms: %s\n", (machToNanos(mach_absolute_time()) - a) / 1e6, r == UsbStatus::Ok ? "ok" : "FAILED"); std::fflush(stdout);
          if (r != UsbStatus::Ok || !listen(u, *t, 2, true)) bad++; std::fflush(stdout); if (quick) break;
      }
      u.stopStream(); std::puts("stop and start again, 5 times"); for (int i = 0; i < 5; i++) { if (u.startStream() != UsbStatus::Ok || !listen(u, *t, 1.2, true)) bad++; u.stopStream(); }
      u.detach(); }
    t->reset(0); t.reset(); std::printf("%s; the unit is back with macOS\n", bad ? "FAILED" : "ok"); return bad != 0;
}
