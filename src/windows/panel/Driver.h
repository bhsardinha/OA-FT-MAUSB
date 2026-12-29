// The unit's settings through M-Audio's helper, DriverInterface.exe: the two named pipes its own panel uses (docs/re/notes/R40-windows-panel.md).
// Pipe S takes {size, command, setting [, value]}: command 0 sets, 1 reports the settings from first up to, not including, last, 2 asks for one (answered on S).
// Pipe N brings {size, 0, setting, value} for every change. A value is {size, 0, type, data}; type 10 is a list of values.
#pragma once
#include "WindowsSound.h"
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class Driver {
public:
    enum Setting : uint32_t { kVersion = 0, kFirmware = 1, kBufferRange = 2, kBuffer = 3, kRates = 4, kRate = 5, kClock = 6, kPlaying = 9, kOut12 = 11, kOut34 = 12, kSpdifIn = 13, kIn12 = 14, kDepth = 15, kAttached = 0xfffffffe };
    struct State {
        bool connected = false, playing = false, in12 = false, spdifIn = false, out12 = false, out34 = false;
        int buffer = 0, bufferMin = 64, bufferMax = 4096, bufferStep = 32, depth = 0, clock = 0; double rate = 0; std::vector<double> rates; std::string version, firmware;
        int channels() const { return in12 + spdifIn + out12 + out34; }
        bool follows() const { return clock || spdifIn; }       // with S/PDIF in on the unit runs on the source's clock; M-Audio's driver does not say so (F0219)
        bool offers(double r) const { for (double x : rates) if (x == r) return true; return false; }
    };

    // news is called on a thread of its own after every change. panel: also starts the helper when it is not there and keeps Windows' own sound at the unit's rate.
    void start(std::function<void()> news, bool panel) { std::thread([this, news, panel] { run(news, panel); }).detach(); }
    State state() { std::lock_guard<std::mutex> l(_lock); return _state; }
    void set(Setting id, bool v)   { const uint8_t b = v; put(id, 1, &b, 1); }
    void set(Setting id, int v)    { put(id, 2, &v, 4); }
    void set(Setting id, double v) { put(id, 5, &v, 8); }

private:
    struct Value { uint32_t type = 0; const uint8_t* data = nullptr; uint32_t size = 0;
        double number() const { double d = 0; int32_t i = 0; if (type == 1 && size) return data[0] != 0; if (type == 2 && size >= 4) { memcpy(&i, data, 4); return i; } if (type == 5 && size >= 8) memcpy(&d, data, 8); return d; }
        std::string text() const { std::string s(reinterpret_cast<const char*>(data), type == 9 ? size : 0); return s.c_str(); }
    };
    static uint32_t word(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }
    // Reads one value from p; returns how many bytes it took, 0 when it does not fit.
    static uint32_t value(const uint8_t* p, uint32_t left, Value& v) { if (left < 12) return 0; const uint32_t n = word(p); if (n < 12 || n > left) return 0; v = {word(p + 8), p + 12, n - 12}; return n; }
    static std::vector<Value> list(const Value& v) { std::vector<Value> r; Value x; for (uint32_t at = 0, n; v.type == 10 && (n = value(v.data + at, v.size - at, x)) != 0; at += n) r.push_back(x); return r; }

    static bool send(HANDLE h, uint32_t command, uint32_t id, const void* more, uint32_t size) {
        std::vector<uint8_t> m(12 + size); const uint32_t head[3] = {12 + size, command, id}; memcpy(m.data(), head, 12); if (size) memcpy(m.data() + 12, more, size);
        DWORD n = 0; return WriteFile(h, m.data(), DWORD(m.size()), &n, nullptr) && n == m.size();
    }
    void put(uint32_t id, uint32_t type, const void* data, uint32_t size) {
        uint8_t v[20]; const uint32_t head[3] = {12 + size, 0, type}; memcpy(v, head, 12); memcpy(v + 12, data, size);
        std::lock_guard<std::mutex> l(_lock); if (_ask != INVALID_HANDLE_VALUE) send(_ask, 0, id, v, 12 + size);
    }
    void take(uint32_t id, const Value& v) {
        std::lock_guard<std::mutex> l(_lock); State& s = _state; const double x = v.number();
        switch (id) {
            case kVersion: s.version = v.text(); break;      case kFirmware: s.firmware = v.text(); break;    case kBuffer: s.buffer = int(x); break;
            case kRate: s.rate = x; break;case kClock: s.clock = int(x); break;            case kPlaying: s.playing = x != 0; break;
            case kOut12: s.out12 = x != 0; break;            case kOut34: s.out34 = x != 0; break;            case kSpdifIn: s.spdifIn = x != 0; break;
            case kIn12: s.in12 = x != 0; break;              case kDepth: s.depth = int(x); break;            case kAttached: s.connected = x != 0; break;
            case kRates: s.rates.clear(); for (auto& r : list(v)) if (r.type == 5) s.rates.push_back(r.number()); break;
            case kBufferRange: { auto r = list(v); if (r.size() >= 3 && r[2].number() > 0) { s.bufferMin = int(r[0].number()); s.bufferMax = int(r[1].number()); s.bufferStep = int(r[2].number()); } break; }
        }
    }

    static std::wstring findPipe() {
        WIN32_FIND_DATAW f; std::wstring name; HANDLE h = FindFirstFileW(L"\\\\.\\pipe\\*", &f); if (h == INVALID_HANDLE_VALUE) return name;
        do if (!wcsncmp(f.cFileName, L"SDeviceID", 9)) { name = f.cFileName + 1; break; } while (FindNextFileW(h, &f));
        FindClose(h); return name;
    }
    static HANDLE open(const std::wstring& name) {           // busy or not there yet: wait, as M-Audio's library does
        const std::wstring path = L"\\\\.\\pipe\\" + name;
        for (int i = 0; i < 100; i++) {
            HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (h != INVALID_HANDLE_VALUE) { DWORD mode = PIPE_READMODE_MESSAGE; SetNamedPipeHandleState(h, &mode, nullptr, nullptr); return h; }
            const DWORD e = GetLastError(); if (e == ERROR_PIPE_BUSY) WaitNamedPipeW(path.c_str(), 2000); else if (e == ERROR_FILE_NOT_FOUND) Sleep(50); else break;
        }
        return INVALID_HANDLE_VALUE;
    }
    // Starts the helper the way M-Audio's library does: the program and the unit's number from the registry.
    static void startHelper() {
        const std::wstring key = L"SOFTWARE\\AVID\\Audio\\Drivers\\{5ADE9773-A38F-4109-9F8A-C76B5EA73CA7}", family = L"010203046307000012200000DECAFBAD";
        wchar_t path[MAX_PATH] = L"", program[64] = L"", unit[64] = L""; DWORD n = sizeof path; if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"SoftwarePath", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY, nullptr, path, &n)) return;
        n = sizeof program; if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"DriverInterface", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY, nullptr, program, &n)) return;
        HKEY k; if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, (key + L"\\" + family + L"\\Instances").c_str(), 0, KEY_READ | KEY_WOW64_32KEY, &k)) return;
        n = 64; const LSTATUS found = RegEnumKeyExW(k, 0, unit, &n, nullptr, nullptr, nullptr, nullptr); RegCloseKey(k); if (found) return;
        std::wstring exe = path; if (!exe.empty() && exe.back() != L'\\') exe += L'\\'; exe += program;
        std::wstring line = L"\"" + exe + L"\" DeviceID=\"DeviceID" + family + unit + L"\""; STARTUPINFOW si = {sizeof si}; PROCESS_INFORMATION pi;
        if (CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, path, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    }

    void run(const std::function<void()>& changed, bool panel) {
        std::vector<uint8_t> b(65536); bool started = false; double told = 0; CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        for (;; Sleep(1000)) {
            const std::wstring name = findPipe(); if (name.empty()) { if (panel && !started) { started = true; startHelper(); } continue; }
            HANDLE ask = open(L"S" + name), news = ask == INVALID_HANDLE_VALUE ? ask : open(L"N" + name);
            if (news != INVALID_HANDLE_VALUE) {
                DWORD n = 0; Value v; const uint32_t end = kDepth + 1; started = false;       // the helper outlives the unit: whether it is plugged in is a setting of its own, told on every change and asked for once here
                if (send(ask, 2, kAttached, nullptr, 0) && ReadFile(ask, b.data(), DWORD(b.size()), &n, nullptr) && n >= 24 && value(&b[12], n - 12, v)) take(kAttached, v);
                { std::lock_guard<std::mutex> l(_lock); _ask = ask; send(ask, 1, 0, &end, 4); }       // only the settings that exist: the helper answers every number it is asked for
                while (ReadFile(news, b.data(), DWORD(b.size()), &n, nullptr)) {
                    for (uint32_t at = 0, size; n - at >= 12 && (size = word(&b[at])) >= 12 && size <= n - at; at += size) if (word(&b[at + 4]) == 0 && value(&b[at + 12], size - 12, v)) take(word(&b[at + 8]), v);
                    changed(); const State s = state(); if (!panel || !s.connected) told = 0; else if (s.rate != told) windowsSoundFollows(DWORD(told = s.rate));
                }
                { std::lock_guard<std::mutex> l(_lock); _ask = INVALID_HANDLE_VALUE; _state = State(); }
                CloseHandle(news); changed();
            }
            if (ask != INVALID_HANDLE_VALUE) CloseHandle(ask);
        }
    }

    std::mutex _lock; State _state; HANDLE _ask = INVALID_HANDLE_VALUE;
};
