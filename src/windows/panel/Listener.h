// The panel follows the clock on S/PDIF (docs/re/notes/R40-spdif-clock.md): with S/PDIF in on, and nobody playing, it records the S/PDIF input through M-Audio's ASIO file, keeps nothing, measures the true rate and sets the driver to it.
// It also makes the unit ready for Windows' own sound (docs/re/notes/R40-windows-speed.md): after a change of channels, or when it is plugged in, the unit starts at 44.1 kHz, and M-Audio's driver sends it the set rate again only when an
// ASIO stream starts. Music from Windows would play slowly at 48. So a short silent ASIO stream runs first.
// It lets go when an audio program opens the driver (our ASIO file does the same work there), before a setting is changed, and while the panel is minimised.
#pragma once
#include "../asio/AsioDriver.h"
#include "Driver.h"
#include <atomic>

class Listener {
public:
    void start(Driver& driver, HWND window, UINT news) { std::thread([this, &driver, window, news] { run(driver, window, news); }).detach(); }
    bool listening() const { return _open; }       // what the driver calls playing is then only this
    // Before a setting changes: the driver takes sizes and channels only at rest. False: somebody else plays.
    bool rest(Driver& driver) {
        const bool mine = _open; _until = GetTickCount64() + 500; if (!mine) return !driver.state().playing;
        for (int i = 0; i < 50 && (_open || driver.state().playing); i++) Sleep(10); return !driver.state().playing;
    }

private:
    static int mode(const Driver::State& s) { return s.connected ? 16 + s.in12 + 2 * s.spdifIn + 4 * s.out12 + 8 * s.out34 : 0; }       // a unit that comes back, or gets other channels, has forgotten its rate
    bool free() const { return GetTickCount64() > _until && !signSeen(kProgram); }
    bool wanted(const Driver::State& s, HWND window) const { return s.connected && s.spdifIn && !IsIconic(window) && free(); }
    void run(Driver& driver, HWND window, UINT news) {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); wchar_t path[MAX_PATH] = L""; const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH); std::wstring folder(path, n < MAX_PATH ? n : 0); folder.resize(folder.rfind(L'\\') + 1);
        for (int ready = 0;; Sleep(100)) {
            const Driver::State s = driver.state(); const int now = mode(s); if (!now || signSeen(kProgram)) ready = now;       // an audio program makes it ready itself
            const bool follow = wanted(s, window); if (s.playing || !s.rate || !(follow || (now != ready && free()))) continue;
            HRESULT r; Asio* o = originalAsio(folder, r); if (!o) return; HANDLE sign = raiseSign(kListening); _open = true;
            const bool well = listen(o, driver, window, follow); if (well && mode(driver.state()) == now) ready = now; o->Release(); _open = false; if (sign) CloseHandle(sign); PostMessageW(window, news, 0, 0); if (!well) Sleep(2000);
        }
    }
    bool listen(Asio* o, Driver& driver, HWND window, bool follow) {
        long ins = 0, outs = 0, least = 0, most = 0, size = 0, step = 0; if (!o->init(nullptr) || o->getChannels(&ins, &outs) || ins + outs < 2 || o->getBufferSize(&least, &most, &size, &step)) return false;
        const long in = ins >= 2, last = in ? ins : outs; BufferInfo b[2] = {{in, last - 2, {}}, {in, last - 1, {}}};       // S/PDIF comes last
        Callbacks none = {[](long, long) {}, [](double) {}, [](long what, long value, void*, double*) -> long { return what == 1 ? value == 7 : what == 2 ? 2 : what == 7; }, [](void* time, long, long) { return time; }};
        if (o->createBuffers(b, 2, size, &none)) return false;
        if (!in) for (auto& x : b) for (void* half : x.buffers) memset(half, 0, size * 4);       // only outputs on: silence
        const bool runs = !o->start(); DigitalClock digital; Meter m;
        for (int i = 0; runs && !follow && i < 15 && free(); i++) Sleep(20);
        for (; runs && follow && wanted(driver.state(), window); Sleep(20)) {
            Wide at, when; if (o->getSamplePosition(&at, &when)) continue; const double r = m.add(at.value(), when.value() / 1e9); if (!r) continue;
            digital.saw(r); double now = 0; if (!o->getSampleRate(&now) && now != r) { o->setSampleRate(r); m.clear(); }
        }
        o->stop(); o->disposeBuffers(); return runs;
    }
    std::atomic<bool> _open{false}; std::atomic<ULONGLONG> _until{0};
};
