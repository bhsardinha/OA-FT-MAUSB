// The ASIO driver audio programs open: M-Audio's own, beside this file and unmodified, with two things added.
// One buffer size for the program and the panel (docs/re/notes/R40-buffer-size.md):
//   The program opens with a size: the panel gets that number. The number changes in the panel: the program is asked to start again, and for that start only the new size is on offer.
// The clock on S/PDIF (docs/re/notes/R40-spdif-clock.md): while it plays, the true rate is measured; the driver is set to it, which tells the program, and other rates are refused.
// Every other call goes straight through. The calls and their order are those of the ASIO interface.
#include "../panel/Driver.h"
#include "AsioDriver.h"
#include <atomic>
#include <memory>

// What this program does with the unit. Lives as long as the program: its thread may still be waiting for the helper when the program lets the driver go.
struct Shared {
    std::mutex lock; Driver unit; decltype(Callbacks::message) host = nullptr; int size = 0, number = 0, only = 0, opened = 0;       // size: what the program runs at (0 = closed); number: the panel's; only: the one size on offer after a change in the panel

    void news() {
        const int n = unit.state().buffer; decltype(host) tell = nullptr; int turn = 0;
        {
            std::lock_guard<std::mutex> l(lock); if (n == number) return;
            const bool first = number == 0; number = n; if (!n || !size || n == size) return;
            if (first) { unit.set(Driver::kBuffer, size); return; }       // the helper has only just come: the program was first
            only = n; tell = host; turn = opened;
        }
        if (tell) tell(kReset, 0, nullptr, nullptr);
        std::thread([this, turn] { Sleep(4000); std::lock_guard<std::mutex> l(lock); if (opened == turn && size) { only = 0; unit.set(Driver::kBuffer, size); } }).detach();       // the program stayed as it was: the panel shows what is true
    }
    void open(int n, Callbacks* c) { std::lock_guard<std::mutex> l(lock); host = c ? c->message : nullptr; size = n; only = 0; opened++; if (number && number != n) unit.set(Driver::kBuffer, n); }
    void close() { std::lock_guard<std::mutex> l(lock); size = 0; host = nullptr; opened++; }
};
static DigitalClock& digital() { static DigitalClock c; return c; }
static Shared& shared() { static Shared* s = [] { auto* x = new Shared; x->unit.start([x] { x->news(); }, false); return x; }(); return *s; }

// Follows the clock on S/PDIF while the program plays, on a thread of its own. The program may stop, or let the driver go, at any moment and from any thread, also while it is being told.
struct Follow { std::atomic<bool> run{true}, busy{false}; std::atomic<DWORD> thread{0}; };
static void follow(Asio* o, std::shared_ptr<Follow> f) {
    f->thread = GetCurrentThreadId(); Meter m;
    for (; f->run; Sleep(20)) {
        if (!shared().unit.state().spdifIn) { m.clear(); continue; }
        Wide at, when; if (o->getSamplePosition(&at, &when)) continue; const double r = m.add(at.value(), when.value() / 1e9); if (!r) continue;
        digital().saw(r); double now = 0; if (o->getSampleRate(&now) || now == r) continue;
        f->busy = true; if (f->run) o->setSampleRate(r); f->busy = false; m.clear();       // M-Audio's part tells the program
    }
    o->Release();
}

class Front final : public Asio {
public:
    explicit Front(Asio* original) : _o(original) { shared(); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** p) override { if (id != kId && id != __uuidof(IUnknown)) { *p = nullptr; return E_NOINTERFACE; } *p = static_cast<Asio*>(this); AddRef(); return S_OK; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&_count)); }
    ULONG STDMETHODCALLTYPE Release() override { const LONG n = InterlockedDecrement(&_count); if (!n) { quit(); if (_open) shared().close(); _o->Release(); if (_sign) CloseHandle(_sign); delete this; } return ULONG(n); }

    long getBufferSize(long* a, long* b, long* preferred, long* step) override {
        const long r = _o->getBufferSize(a, b, preferred, step); Shared& s = shared(); std::lock_guard<std::mutex> l(s.lock);
        if (!r && s.only) { *a = *b = *preferred = s.only; *step = 0; } return r;
    }
    long createBuffers(BufferInfo* info, long n, long size, Callbacks* c) override { const long r = _o->createBuffers(info, n, size, c); if (!r) { _open = true; shared().open(int(size), c); } return r; }
    long disposeBuffers() override { quit(); if (_open) { _open = false; shared().close(); } return _o->disposeBuffers(); }

    long init(void* w) override {       // the panel stops listening to the clock when it sees the sign; its stream would hold the buffer size
        if (!_sign) _sign = raiseSign(kProgram); for (int i = 0; i < 60 && signSeen(kListening); i++) Sleep(10); return _o->init(w);
    }
    long start() override { const long r = _o->start(); if (!r && !_follow) { _follow = std::make_shared<Follow>(); _o->AddRef(); std::thread(follow, _o, _follow).detach(); } return r; }
    long stop() override { quit(); return _o->stop(); }
    long canSampleRate(double r) override { return ruled(r) ? kNoClock : _o->canSampleRate(r); }
    long setSampleRate(double r) override { return ruled(r) ? kNoClock : _o->setSampleRate(r); }

    void getDriverName(char* s) override { _o->getDriverName(s); }
    long getDriverVersion() override { return _o->getDriverVersion(); }              void getErrorMessage(char* s) override { _o->getErrorMessage(s); }
    long getChannels(long* a, long* b) override { return _o->getChannels(a, b); }    long getLatencies(long* a, long* b) override { return _o->getLatencies(a, b); }
    long getSampleRate(double* r) override { return _o->getSampleRate(r); }
    long getClockSources(void* c, long* n) override { return _o->getClockSources(c, n); }
    long setClockSource(long i) override { return _o->setClockSource(i); }           long getSamplePosition(Wide* p, Wide* t) override { return _o->getSamplePosition(p, t); }
    long getChannelInfo(void* i) override { return _o->getChannelInfo(i); }          long controlPanel() override { return _o->controlPanel(); }
    long future(long s, void* p) override { return _o->future(s, p); }               long outputReady() override { return _o->outputReady(); }
private:
    ~Front() = default;
    static bool ruled(double r) { if (!shared().unit.state().spdifIn) return false; const double k = digital().rate(); return k && k != r; }
    void quit() { if (!_follow) return; const auto f = std::move(_follow); _follow = nullptr; f->run = false; if (f->thread != GetCurrentThreadId()) for (int i = 0; i < 20 && f->busy; i++) Sleep(10); }       // never for long: the thread may be telling the one that waits here
    Asio* _o; LONG _count = 1; bool _open = false; HANDLE _sign = nullptr; std::shared_ptr<Follow> _follow;
};

static const std::wstring& folder() {
    static const std::wstring f = [] {
        HMODULE self = nullptr; wchar_t path[MAX_PATH] = L""; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&folder), &self);       // stays loaded: the threads are ours
        const DWORD n = GetModuleFileNameW(self, path, MAX_PATH); std::wstring p(path, n < MAX_PATH ? n : 0); p.resize(p.rfind(L'\\') + 1); return p;
    }();
    return f;
}

class Factory final : public IClassFactory {       // one, for as long as the program runs
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** p) override { if (id != __uuidof(IUnknown) && id != __uuidof(IClassFactory)) { *p = nullptr; return E_NOINTERFACE; } *p = this; return S_OK; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID id, void** p) override {
        *p = nullptr; if (outer) return CLASS_E_NOAGGREGATION; HRESULT r; Asio* o = originalAsio(folder(), r); if (!o) return r;
        Front* x = new Front(o); r = x->QueryInterface(id, p); x->Release(); return r;
    }
};

STDAPI DllGetClassObject(REFCLSID c, REFIID id, void** p) { static Factory f; *p = nullptr; return c == kId ? f.QueryInterface(id, p) : CLASS_E_CLASSNOTAVAILABLE; }
STDAPI DllCanUnloadNow() { return S_FALSE; }
