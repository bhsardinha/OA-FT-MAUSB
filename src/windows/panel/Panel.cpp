// OpenAudio FT MAUSB for Windows: the panel of the Fast Track Pro over M-Audio's driver (plan v6, D43, D44).
// One window, two pages, drawn with Direct2D; it repaints only when a setting or the mouse's target changes.
#include "Driver.h"
#include "Listener.h"
#include "version.h"
#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite_3.h>
#include <shellapi.h>
#include <wincodec.h>
#include <windowsx.h>
#include <wrl/client.h>
#include <cmath>
#include <functional>
using Microsoft::WRL::ComPtr;

// The colours of the OpenAudio panels (src/panel/Draw.h).
enum : unsigned { kGround = 0x16181b, kHeader = 0x1b1e22, kPanel = 0x1d2024, kWell = 0x121417, kControl = 0x24282d, kRaised = 0x2b3036, kLine = 0x2a2e34, kEdge = 0x363b42, kRule = 0x3a4048,
                  kText = 0xe6e8eb, kMuted = 0x9aa1a9, kDim = 0x565c64, kGreen = 0x5fd36a, kGreenDim = 0x35603b, kAmber = 0xf0b43c, kBlack = 0x0b0c0e };
constexpr float kWidth = 760, kHeight = 488; constexpr UINT kNews = WM_APP; constexpr wchar_t kClass[] = L"{5ADE9773-A38F-4109-9F8A-C76B5EA73CA7}_ControlPanel";      // the name M-Audio's ASIO part looks for: an audio program's "Control Panel" button brings this window forward
#define SITE L"https://github.com/bhsardinha/OA-FT-MAUSB"
enum Align { Left, Centre }; enum Weight { Regular = 400, Medium = 500, Semibold = 600 };
struct Box { float x, y, w, h; };
struct Hot { Box r; std::function<void()> act; };
struct Choice { std::wstring name; bool on, enabled; std::function<void()> act; };

static HWND window; static Driver driver; static Listener listener; static bool about = false; static std::vector<Hot> hot; static int over = -1;
static ComPtr<ID2D1Factory> d2d; static ComPtr<IDWriteFactory5> write; static ComPtr<IDWriteFontCollection1> fonts; static ComPtr<IDWriteTypography> digits; static ComPtr<IWICBitmapSource> icon;
static ComPtr<ID2D1HwndRenderTarget> target; static ComPtr<ID2D1SolidColorBrush> brush; static ComPtr<ID2D1Bitmap> iconBitmap;

// ---- drawing

static D2D1_RECT_F rect(const Box& b) { return {b.x, b.y, b.x + b.w, b.y + b.h}; }
static ID2D1Brush* ink(unsigned c) { brush->SetColor(D2D1::ColorF(c)); return brush.Get(); }
static void fill(const Box& b, unsigned c, float radius = 0) { if (radius > 0) target->FillRoundedRectangle({rect(b), radius, radius}, ink(c)); else target->FillRectangle(rect(b), ink(c)); }
static void stroke(const Box& b, unsigned c, float radius) { target->DrawRoundedRectangle({rect({b.x + .5f, b.y + .5f, b.w - 1, b.h - 1}), radius, radius}, ink(c)); }
static void box(const Box& b, unsigned c, unsigned edge, float radius) { fill(b, c, radius); stroke(b, edge, radius); }
static void dot(float x, float y, unsigned c) { target->FillEllipse({{x + 4, y + 4}, 4, 4}, ink(c)); }

static ComPtr<IDWriteTextLayout> layout(const std::wstring& s, float w, float h, float size, Weight weight, float spacing = 0) {
    ComPtr<IDWriteTextFormat> f; ComPtr<IDWriteTextLayout> l; ComPtr<IDWriteTextLayout1> l1;
    write->CreateTextFormat(fonts ? L"Inter" : L"Segoe UI", fonts.Get(), DWRITE_FONT_WEIGHT(weight), DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en", &f);
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP); f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    write->CreateTextLayout(s.c_str(), UINT32(s.size()), f.Get(), w, h, &l); const DWRITE_TEXT_RANGE all = {0, UINT32(s.size())}; 
    for (UINT32 i = 0; i < s.size(); i++) if (iswdigit(s[i])) l->SetTypography(digits.Get(), {i, 1});     // figures of one width; not the hyphen, which would get wider
   
    if (spacing && SUCCEEDED(l.As(&l1))) l1->SetCharacterSpacing(0, spacing, 0, all); return l;
}
static float width(const std::wstring& s, float size, Weight weight, float spacing = 0) { DWRITE_TEXT_METRICS m = {}; layout(s, 2000, 40, size, weight, spacing)->GetMetrics(&m); return m.widthIncludingTrailingWhitespace; }
static void text(const std::wstring& s, const Box& b, unsigned c, Align a = Left, float size = 12, Weight weight = Regular, float spacing = 0) {
    auto l = layout(s, b.w, b.h, size, weight, spacing); if (a == Centre) l->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER); target->DrawTextLayout({b.x, b.y}, l.Get(), ink(c));
}
static void section(const wchar_t* title, float x, float y, float w) {               // ──── SECTION ────
    const float half = width(title, 11, Semibold, .9f) / 2 + 10, mid = x + w / 2; text(title, {x, y, w, 14}, kMuted, Centre, 11, Semibold, .9f);
    fill({x, y + 7, w / 2 - half, 1}, kRule); fill({mid + half, y + 7, w / 2 - half, 1}, kRule);
}
static bool aim(const Box& b, std::function<void()> act) { hot.push_back({b, std::move(act)}); return over == int(hot.size()) - 1; }      // true: the mouse is over it

static void button(const Box& b, const std::wstring& s, bool enabled, std::function<void()> act, float size = 12) {
    const bool lit = enabled && aim(b, std::move(act)); box(b, lit ? kRaised : kControl, kEdge, 6); text(s, b, enabled ? kText : kDim, Centre, size, Medium);
}
static void toggle(const Box& b, const Choice& c) {
    const bool lit = c.enabled && aim(b, c.act);
    if (c.on) fill(b, c.enabled ? kGreen : kGreenDim, 5); else box(b, lit ? kRaised : kControl, kEdge, 5);
    text(c.name, b, c.on ? kBlack : c.enabled ? kMuted : kDim, Centre, 11, Semibold);
}
static float segmentsWidth(const std::vector<Choice>& cs, float pad, float inset) { float w = 2 * inset; for (auto& c : cs) w += width(c.name, 12, Semibold) + 2 * pad; return w; }
static float segments(float x, float y, float h, float pad, float inset, const std::vector<Choice>& cs) {       // returns the right edge
    const float w = segmentsWidth(cs, pad, inset); box({x, y, w, h}, kWell, kLine, inset + 5); x += inset;
    for (auto& c : cs) {
        const Box b = {x, y + inset, width(c.name, 12, Semibold) + 2 * pad, h - 2 * inset}; const bool lit = c.enabled && !c.on && aim(b, c.act);
        if (c.on) fill(b, c.enabled ? kRaised : kControl, 5); text(c.name, b, !c.enabled ? c.on ? kMuted : kDim : c.on || lit ? kText : kMuted, Centre, 12, c.on ? Semibold : Regular); x += b.w;
    }
    return x + inset;
}

// ---- the pages

static std::wstring wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }
static std::wstring kHz(double rate) { wchar_t b[32]; swprintf_s(b, rate == std::floor(rate / 1000) * 1000 ? L"%.0f" : L"%.1f", rate / 1000); return b; }
static std::wstring driverName(const Driver::State& s) { return s.version.empty() ? L"\u2013" : s.version == "5.10.0.5142" ? L"6.1.11" : wide(s.version); }    // M-Audio's package 6.1.11 holds driver 5.10.0.5142
// Measured with a cable, in and out together: two buffers and a fixed part (docs/re/notes/R40-official-win11.md). Not measured above 48 kHz, where the unit only plays or only records.
static std::wstring roundTrip(const Driver::State& s) {
    if (!s.connected || !(s.in12 || s.spdifIn) || !(s.out12 || s.out34) || s.rate <= 0 || s.rate > 48000) return L"\u2013";
    wchar_t b[32]; swprintf_s(b, L"%.1f ms", (2 * s.buffer + (s.rate == 48000 ? 253 : 238)) * 1000 / s.rate); return b;
}
static void go(const wchar_t* url) { ShellExecuteW(window, L"open", url, nullptr, nullptr, SW_SHOWNORMAL); }

static void settings(const Driver::State& s) {
    const float l = 45, r = 396, w = 319; float y = 101; const std::wstring none = L"\u2013";
    auto row = [&](const wchar_t* label, float x, float h = 26) { text(label, {x, y, 110, h}, kMuted); };
    auto value = [&](const std::wstring& v, float x, unsigned c = kText) { text(v, {x, y, 220, 26}, c); };
    auto channel = [&](const wchar_t* name, Driver::Setting id, bool on, bool flag) {       // the last one stays on; none changes while audio plays (as M-Audio's panel)
        return Choice{name, s.connected && on, s.connected && !s.playing && !(on && s.channels() == 1), [=] { if (!listener.rest(driver)) return; if (flag) driver.set(id, !on); else driver.set(id, on ? 0 : 1); }}; };

    section(L"CHANNELS", l, y, w); y += 30;
    row(L"Inputs", l);  toggle({l + 106, y, 92, 26}, channel(L"In 1/2", Driver::kIn12, s.in12, true));   toggle({l + 204, y, 92, 26}, channel(L"S/PDIF in", Driver::kSpdifIn, s.spdifIn, false)); y += 36;
    row(L"Outputs", l); toggle({l + 106, y, 92, 26}, channel(L"Out 1/2", Driver::kOut12, s.out12, true)); toggle({l + 204, y, 92, 26}, channel(L"Out 3/4", Driver::kOut34, s.out34, false)); y += 36;
    row(L"Sample depth", l); value(s.connected && s.depth ? std::to_wstring(s.depth) + L"-bit" : none, l + 106); y += 58;
    section(L"CLOCK", l, y, w); y += 30;
    row(L"Source", l); value(!s.connected ? none : s.follows() ? L"S/PDIF" : L"Internal", l + 106); y += 36;
    std::vector<Choice> rates; for (double k : {44100., 48000., 88200., 96000.}) rates.push_back({kHz(k), s.connected && s.rate == k, s.connected && s.offers(k) && !s.follows(), [k] { listener.rest(driver); driver.set(Driver::kRate, k); }});
    row(L"Sample rate", l, 32); text(L"kHz", {segments(l + 106, y, 32, 9, 3, rates) + 10, y, 40, 32}, kMuted);

    y = 101; section(L"LATENCY", r, y, w); y += 30;
    std::vector<Choice> buffers; for (int b : {64, 128, 256, 512, 1024}) buffers.push_back({std::to_wstring(b), s.connected && s.buffer == b, s.connected && b >= s.bufferMin && b <= s.bufferMax, [b] { listener.rest(driver); driver.set(Driver::kBuffer, b); }});
    row(L"Buffer size", r, 32); segments(r + 90, y, 32, 8, 3, buffers); y += 42;
    const int less = s.buffer - s.bufferStep, more = s.buffer + s.bufferStep; row(L"Fine step", r);
    button({r + 90, y, 28, 26}, L"\u2212", s.connected && less >= s.bufferMin, [less] { listener.rest(driver); driver.set(Driver::kBuffer, less); }, 14); text(s.connected ? std::to_wstring(s.buffer) : none, {r + 118, y, 56, 26}, kText, Centre, 12, Semibold);
    button({r + 174, y, 28, 26}, L"+", s.connected && more <= s.bufferMax, [more] { listener.rest(driver); driver.set(Driver::kBuffer, more); }, 14); text(L"samples", {r + 212, y, 80, 26}, kMuted); y += 36;
    row(L"Round trip", r); value(roundTrip(s), r + 90); y += 58;
    section(L"UNIT", r, y, w); y += 30;
    row(L"Status", r); dot(r + 90, y + 9, s.connected ? kGreen : kAmber); value(s.connected ? L"Connected" : L"Not connected", r + 106, s.connected ? kText : kAmber); y += 30;
    row(L"Audio", r); value(!s.connected ? none : s.playing ? L"Streaming" : L"Not streaming", r + 90); y += 30;
    row(L"Firmware", r); value(s.firmware.empty() ? none : wide(s.firmware), r + 90); y += 30;
    row(L"Driver", r); value(s.version.empty() ? none : L"M-Audio " + driverName(s), r + 90);
}

static std::wstring windowsName() {
    wchar_t build[16] = L"0", name[16] = L""; DWORD n = sizeof build; const wchar_t* k = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"; RegGetValueW(HKEY_LOCAL_MACHINE, k, L"CurrentBuild", RRF_RT_REG_SZ, nullptr, build, &n);
    n = sizeof name; RegGetValueW(HKEY_LOCAL_MACHINE, k, L"DisplayVersion", RRF_RT_REG_SZ, nullptr, name, &n); return std::wstring(_wtoi(build) >= 22000 ? L"11 " : L"10 ") + name;
}
static void aboutPage(const Driver::State& s) {
    const float l = 45, r = 396, w = 319; static const std::wstring system = windowsName();
    if (!iconBitmap && icon) target->CreateBitmapFromWicBitmap(icon.Get(), nullptr, &iconBitmap);
    if (iconBitmap) target->DrawBitmap(iconBitmap.Get(), rect({l, 101, 88, 88}), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    text(L"OpenAudio FT MAUSB", {l + 108, 117, 500, 28}, kText, Left, 20, Semibold); text(L"Control panel for the M-Audio Fast Track Pro", {l + 108, 149, 500, 18}, kMuted);
    float y = 215; section(L"VERSIONS", l, y, w); section(L"LINKS", r, y, w); y += 30;
    const std::pair<const wchar_t*, std::wstring> rows[] = {{L"Panel", VERSION_TEXT}, {L"M-Audio driver", driverName(s)}, {L"Firmware", s.firmware.empty() ? L"\u2013" : wide(s.firmware)}, {L"Windows", system}};
    for (int i = 0; i < 4; i++) { text(rows[i].first, {l, y + 32 * i, 120, 28}, kMuted); text(rows[i].second, {l + 120, y + 32 * i, 190, 28}, kText); }
    const float bw = (w - 8) / 2;
    button({r, y, bw, 34}, L"Website", true, [] { go(L"https://bhsardinha.github.io/openaudio/"); }); button({r + bw + 8, y, bw, 34}, L"GitHub", true, [] { go(SITE); }); y += 42;
    button({r, y, bw, 34}, L"Updates", true, [] { go(SITE L"/releases/latest"); });                    button({r + bw + 8, y, bw, 34}, L"Support", true, [] { go(SITE L"/issues"); }); y += 42;
    button({r, y, w, 34}, L"Manual", true, [] { go(SITE L"/blob/main/docs/WINDOWS.md"); });
    fill({l, 389, 670, 1}, kLine);
    text(L"\u00a9 2026 OpenAudio. Executed by Claude, Imagined and Supervised by Bernardo Sardinha.", {l, 406, 670, 16}, kMuted, Left, 11);
    text(L"Independent project, not affiliated with M-Audio. M-Audio and Fast Track are trademarks of their owners.", {l, 427, 670, 16}, kMuted, Left, 11);
}

static void paint() {
    if (!target) {
        RECT c; GetClientRect(window, &c); const float dpi = float(GetDpiForWindow(window));
        if (FAILED(d2d->CreateHwndRenderTarget(D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(), dpi, dpi), D2D1::HwndRenderTargetProperties(window, D2D1::SizeU(c.right, c.bottom)), &target))) return;
        target->CreateSolidColorBrush(D2D1::ColorF(0), &brush); target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE); iconBitmap.Reset();
    }
    Driver::State s = driver.state(); if (listener.listening()) s.playing = false; hot.clear(); target->BeginDraw(); target->Clear(D2D1::ColorF(kGround));
    fill({0, 0, kWidth, 56}, kHeader); fill({0, 55, kWidth, 1}, kLine); text(L"Fast Track Pro", {20, 0, 240, 55}, kText, Left, 15, Semibold);
    const std::vector<Choice> tabs = {{L"Settings", !about, true, [] { about = false; }}, {L"About", about, true, [] { about = true; }}};
    segments((kWidth - segmentsWidth(tabs, 16, 4)) / 2, 10, 36, 16, 4, tabs);
    const std::wstring chip = s.connected ? kHz(s.rate) + L" kHz \u00b7 " + (s.follows() ? L"S/PDIF" : L"Internal") : L"Not connected"; const float cw = width(chip, 12, Regular) + 40;
    box({kWidth - 20 - cw, 13, cw, 30}, kWell, kLine, 8); dot(kWidth - 20 - cw + 12, 24, s.connected ? kGreen : kAmber); text(chip, {kWidth - 20 - cw + 27, 13, cw, 30}, kText);
    box({20, 76, 720, 392}, kPanel, kLine, 10); if (about) aboutPage(s); else settings(s);
    if (target->EndDraw() == D2DERR_RECREATE_TARGET) { target.Reset(); InvalidateRect(window, nullptr, FALSE); }
}

// ---- the window

static int hit(LPARAM l) {
    const float k = 96.f / GetDpiForWindow(window), x = GET_X_LPARAM(l) * k, y = GET_Y_LPARAM(l) * k;
    for (int i = 0; i < int(hot.size()); i++) { const Box& b = hot[size_t(i)].r; if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) return i; } return -1;
}
static LRESULT CALLBACK handle(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_PAINT: { PAINTSTRUCT p; BeginPaint(h, &p); paint(); EndPaint(h, &p); return 0; }
        case WM_ERASEBKGND: return 1;
        case kNews: InvalidateRect(h, nullptr, FALSE); return 0;
        case WM_MOUSEMOVE: { const int i = hit(l); if (i != over) { over = i; InvalidateRect(h, nullptr, FALSE); } TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); return 0; }
        case WM_MOUSELEAVE: if (over >= 0) { over = -1; InvalidateRect(h, nullptr, FALSE); } return 0;
        case WM_SETCURSOR: if (LOWORD(l) == HTCLIENT) { SetCursor(LoadCursorW(nullptr, over >= 0 ? IDC_HAND : IDC_ARROW)); return 1; } break;
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: { const int i = hit(l); if (i >= 0) { auto act = hot[size_t(i)].act; act(); InvalidateRect(h, nullptr, FALSE); } return 0; }
        case WM_DPICHANGED: { const RECT* r = reinterpret_cast<RECT*>(l); target.Reset(); SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); InvalidateRect(h, nullptr, FALSE); return 0; }
        case WM_ACTIVATE: if (LOWORD(w) != WA_INACTIVE && HIWORD(w)) PostMessageW(h, WM_SYSCOMMAND, SC_RESTORE, 0); break;      // that button only activates it: come back from the task bar
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static std::pair<const void*, UINT32> resource(int id) { HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA); return {LockResource(LoadResource(nullptr, r)), SizeofResource(nullptr, r)}; }
static void loadLooks() {
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&d2d)); DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5), reinterpret_cast<IUnknown**>(write.GetAddressOf()));
    write->CreateTypography(&digits); for (auto t : {DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, DWRITE_FONT_FEATURE_TAG_KERNING}) digits->AddFontFeature({t, 1});
    ComPtr<IDWriteInMemoryFontFileLoader> memory; ComPtr<IDWriteFontSetBuilder1> builder; ComPtr<IDWriteFontSet> set;
    if (SUCCEEDED(write->CreateInMemoryFontFileLoader(&memory)) && SUCCEEDED(write->RegisterFontFileLoader(memory.Get())) && SUCCEEDED(write->CreateFontSetBuilder(&builder))) {
        for (int id = 101; id <= 103; id++) { ComPtr<IDWriteFontFile> f; auto d = resource(id); if (SUCCEEDED(memory->CreateInMemoryFontFileReference(write.Get(), d.first, d.second, nullptr, &f))) builder->AddFontFile(f.Get()); }
        UINT32 at; BOOL there = FALSE; if (FAILED(builder->CreateFontSet(&set)) || FAILED(write->CreateFontCollectionFromFontSet(set.Get(), &fonts)) || FAILED(fonts->FindFamilyName(L"Inter", &at, &there)) || !there) fonts.Reset();
    }
    ComPtr<IWICImagingFactory> wic; ComPtr<IWICStream> stream; ComPtr<IWICBitmapDecoder> decoder; ComPtr<IWICBitmapFrameDecode> frame; ComPtr<IWICFormatConverter> pixels; auto d = resource(104);
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) && SUCCEEDED(wic->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromMemory(static_cast<BYTE*>(const_cast<void*>(d.first)), d.second))
        && SUCCEEDED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) && SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(wic->CreateFormatConverter(&pixels))
        && SUCCEEDED(pixels->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) icon = pixels;
}

int WINAPI wWinMain(HINSTANCE app, HINSTANCE, PWSTR, int) {
    CreateMutexW(nullptr, FALSE, kClass); if (GetLastError() == ERROR_ALREADY_EXISTS) { if (HWND h = FindWindowW(kClass, nullptr)) { ShowWindow(h, SW_RESTORE); SetForegroundWindow(h); } return 0; }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1; loadLooks();
    WNDCLASSEXW c = {sizeof c}; c.lpfnWndProc = handle; c.hInstance = app; c.lpszClassName = kClass; c.hIcon = LoadIconW(app, MAKEINTRESOURCEW(1)); c.hIconSm = c.hIcon; RegisterClassExW(&c);
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX; window = CreateWindowExW(0, kClass, L"OA FT MAUSB", style, CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, nullptr, nullptr, app, nullptr);
    const BOOL dark = TRUE; const COLORREF bar = RGB(0x1b, 0x1e, 0x22); DwmSetWindowAttribute(window, 20, &dark, sizeof dark); DwmSetWindowAttribute(window, 35, &bar, sizeof bar);      // 20 dark title bar, 35 its colour (Windows 11)
    const UINT dpi = GetDpiForWindow(window); RECT r = {0, 0, MulDiv(int(kWidth), int(dpi), 96), MulDiv(int(kHeight), int(dpi), 96)}; AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
    MONITORINFO mi = {sizeof mi}; GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &mi); const int w = r.right - r.left, h = r.bottom - r.top;
    SetWindowPos(window, nullptr, (mi.rcWork.left + mi.rcWork.right - w) / 2, (mi.rcWork.top + mi.rcWork.bottom - h) / 2, w, h, SWP_NOZORDER); driver.start([] { PostMessageW(window, kNews, 0, 0); }, true); listener.start(driver, window, kNews); ShowWindow(window, SW_SHOWNORMAL);
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); } ExitProcess(0);
}
