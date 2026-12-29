// What our ASIO file and the panel share: the ASIO interface of M-Audio's driver, and the clock on S/PDIF (docs/re/notes/R40-spdif-clock.md).
// With S/PDIF in on the unit runs on the source's clock and M-Audio's driver does not notice. The true rate is measured from the position of the running stream.
#pragma once
#include <windows.h>
#include <unknwn.h>
#include <cmath>
#include <deque>
#include <string>
#include <utility>

constexpr GUID kId = {0x5ade9773, 0xa38f, 0x4109, {0x9f, 0x8a, 0xc7, 0x6b, 0x5e, 0xa7, 0x3c, 0xa7}};
constexpr long kReset = 3, kNoClock = -995;       // the message "please start again"; the answer "not at the rate of the clock that rules"

struct Wide { unsigned long hi = 0, lo = 0; double value() const { return hi * 4294967296.0 + lo; } };
struct BufferInfo { long isInput, channel; void* buffers[2]; };
struct Callbacks { void (*swap)(long, long); void (*rate)(double); long (*message)(long, long, void*, double*); void* (*swapTime)(void*, long, long); };
struct Asio : IUnknown {
    virtual long init(void*) = 0;                       virtual void getDriverName(char*) = 0;              virtual long getDriverVersion() = 0;            virtual void getErrorMessage(char*) = 0;
    virtual long start() = 0;                           virtual long stop() = 0;                            virtual long getChannels(long*, long*) = 0;     virtual long getLatencies(long*, long*) = 0;
    virtual long getBufferSize(long*, long*, long*, long*) = 0;                                             virtual long canSampleRate(double) = 0;         virtual long getSampleRate(double*) = 0;
    virtual long setSampleRate(double) = 0;             virtual long getClockSources(void*, long*) = 0;     virtual long setClockSource(long) = 0;          virtual long getSamplePosition(Wide*, Wide*) = 0;
    virtual long getChannelInfo(void*) = 0;             virtual long createBuffers(BufferInfo*, long, long, Callbacks*) = 0;                                virtual long disposeBuffers() = 0;
    virtual long controlPanel() = 0;                    virtual long future(long, void*) = 0;               virtual long outputReady() = 0;
};

// The object inside M-Audio's own file in this folder; nullptr when it cannot be had.
inline Asio* originalAsio(const std::wstring& folder, HRESULT& r) {
    using GetClass = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
    HMODULE m = LoadLibraryExW((folder + (sizeof(void*) == 8 ? L"MAudioFastTrackPro_Asio64.dll" : L"MAudioFastTrackPro_Asio.dll")).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    const GetClass get = m ? reinterpret_cast<GetClass>(reinterpret_cast<void*>(GetProcAddress(m, "DllGetClassObject"))) : nullptr; r = HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND); if (!get) return nullptr;
    IClassFactory* f = nullptr; void* o = nullptr; r = get(kId, __uuidof(IClassFactory), reinterpret_cast<void**>(&f)); if (FAILED(r)) return nullptr;
    r = f->CreateInstance(nullptr, kId, &o); f->Release(); return SUCCEEDED(r) ? static_cast<Asio*>(o) : nullptr;
}

// The true rate of a running stream: samples per second over the last 0.6 s, as the nearest rate there is; 0 until three readings in a row agree. About a second after a start.
class Meter {
public:
    void clear() { _q.clear(); _from = _last = 0; _same = 0; }
    double add(double samples, double seconds) {
        if (!_from) _from = seconds; if (seconds < _from + 0.15) return 0;       // the first positions are uneven
        if (!_q.empty() && samples <= _q.back().first) { if (samples < _q.back().first) clear(); return 0; }
        _q.push_back({samples, seconds}); while (seconds - _q.front().second > 0.6) _q.pop_front();
        const double span = seconds - _q.front().second; if (_q.size() < 4 || span < 0.35) return 0;
        const double r = (samples - _q.front().first) / span; double best = 0; for (double k : {44100., 48000., 88200., 96000.}) if (std::fabs(r / k - 1) < 0.03) best = k;
        _same = best && best == _last ? _same + 1 : 1; _last = best; return best && _same >= 3 ? best : 0;
    }
private:
    std::deque<std::pair<double, double>> _q; double _from = 0, _last = 0; int _same = 0;
};

// Between the programs of this desktop: who is there, and the rate that was measured last.
constexpr wchar_t kProgram[] = L"Local\\OA FT MAUSB program", kListening[] = L"Local\\OA FT MAUSB listening";
struct Everyone { SECURITY_DESCRIPTOR d; SECURITY_ATTRIBUTES a; Everyone() { InitializeSecurityDescriptor(&d, SECURITY_DESCRIPTOR_REVISION); SetSecurityDescriptorDacl(&d, TRUE, nullptr, FALSE); a = {sizeof a, &d, FALSE}; } };
inline HANDLE raiseSign(const wchar_t* name) { Everyone e; return CreateEventW(&e.a, TRUE, FALSE, name); }
inline bool signSeen(const wchar_t* name) { HANDLE h = OpenEventW(SYNCHRONIZE, FALSE, name); if (h) { CloseHandle(h); return true; } return GetLastError() == ERROR_ACCESS_DENIED; }

class DigitalClock {
public:
    DigitalClock() { Everyone e; if (HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, &e.a, PAGE_READWRITE, 0, sizeof(Note), L"Local\\OA FT MAUSB clock")) _n = static_cast<Note*>(MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Note))); }
    void saw(double rate) { if (_n) { _n->tick = LONG(GetTickCount()); _n->rate = LONG(rate); } }
    double rate() const { return _n && _n->rate && GetTickCount() - DWORD(_n->tick) < 5000 ? _n->rate : 0; }       // 0: not known now
private:
    struct Note { volatile LONG rate, tick; }; Note* _n = nullptr;
};
