#include "State.h"
#include <string>
#include <vector>

namespace ft {

namespace {
struct Dict {
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    void put(const char* k, CFTypeRef v) { CFStringRef s = CFStringCreateWithCString(nullptr, k, kCFStringEncodingUTF8); CFDictionarySetValue(d, s, v); CFRelease(s); CFRelease(v); }
    void num(const char* k, double v) { put(k, CFNumberCreate(nullptr, kCFNumberDoubleType, &v)); }
    void flag(const char* k, bool v) { CFRetain(v ? kCFBooleanTrue : kCFBooleanFalse); put(k, v ? kCFBooleanTrue : kCFBooleanFalse); }
    void text(const char* k, const std::string& v) { put(k, CFStringCreateWithCString(nullptr, v.c_str(), kCFStringEncodingUTF8)); }
};
CFTypeRef value(CFDictionaryRef d, const char* k) { CFStringRef s = CFStringCreateWithCString(nullptr, k, kCFStringEncodingUTF8); CFTypeRef v = CFDictionaryGetValue(d, s); CFRelease(s); return v; }
void num(CFDictionaryRef d, const char* k, double& v) { auto n = value(d, k); if (n && CFGetTypeID(n) == CFNumberGetTypeID()) CFNumberGetValue(CFNumberRef(n), kCFNumberDoubleType, &v); }
void flag(CFDictionaryRef d, const char* k, bool& v) { auto n = value(d, k); if (n && CFGetTypeID(n) == CFBooleanGetTypeID()) v = CFBooleanGetValue(CFBooleanRef(n)); else if (n && CFGetTypeID(n) == CFNumberGetTypeID()) { double x = 0; CFNumberGetValue(CFNumberRef(n), kCFNumberDoubleType, &x); v = x != 0; } }
void text(CFDictionaryRef d, const char* k, std::string& v) { auto n = value(d, k); char c[256]; if (n && CFGetTypeID(n) == CFStringGetTypeID() && CFStringGetCString(CFStringRef(n), c, sizeof c, kCFStringEncodingUTF8)) v = c; }
CFArrayRef array(CFDictionaryRef d, const char* k) { auto n = value(d, k); return n && CFGetTypeID(n) == CFArrayGetTypeID() ? CFArrayRef(n) : nullptr; }
CFDictionaryRef at(CFArrayRef a, CFIndex i) { if (!a || i >= CFArrayGetCount(a)) return nullptr; auto v = CFArrayGetValueAtIndex(a, i); return CFGetTypeID(v) == CFDictionaryGetTypeID() ? CFDictionaryRef(v) : nullptr; }
} // namespace

CFDictionaryRef copyPlist(const Mix& x) {
    Dict top; CFMutableArrayRef outs = CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks);
    for (auto& o : x.mixes) {
        Dict d; CFMutableArrayRef src = CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks);
        for (auto& s : o.sources) { Dict e; e.num("level", s.level); e.num("pan", s.pan); e.num("send", s.send); e.flag("mute", s.mute); e.flag("solo", s.solo); e.flag("linked", s.linked); e.text("name", s.name); CFArrayAppendValue(src, e.d); CFRelease(e.d); }
        d.put("sources", src); d.num("level", o.level); d.num("balance", o.balance); d.num("width", o.width); d.num("return", o.returnLevel);
        d.num("trimL", o.trimL); d.num("trimR", o.trimR); d.flag("muteL", o.muteL); d.flag("muteR", o.muteR); d.flag("swap", o.swap); d.text("name", o.name);
        CFArrayAppendValue(outs, d.d); CFRelease(d.d);
    }
    top.put("mixes", outs); top.num("program", x.program); top.num("fxVolume", x.fxVolume); top.num("fxDuration", x.fxDuration); top.num("fxFeedback", x.fxFeedback);
    top.flag("sendsAfterFader", x.sendsAfterFader); top.flag("inputsOff", x.inputsOff); top.num("version", 1);
    return top.d;
}

void readPlist(CFDictionaryRef d, Mix& x) {
    if (!d || CFGetTypeID(d) != CFDictionaryGetTypeID()) return;
    CFArrayRef outs = array(d, "mixes");
    for (CFIndex i = 0; outs && i < CFIndex(x.mixes.size()); i++) if (auto o = at(outs, i)) {
        Mix::Output& m = x.mixes[size_t(i)]; CFArrayRef src = array(o, "sources");
        for (CFIndex k = 0; src && k < CFIndex(m.sources.size()); k++) if (auto s = at(src, k)) {
            Mix::Source& e = m.sources[size_t(k)]; num(s, "level", e.level); num(s, "pan", e.pan); num(s, "send", e.send); flag(s, "mute", e.mute); flag(s, "solo", e.solo); flag(s, "linked", e.linked); text(s, "name", e.name);
        }
        num(o, "level", m.level); num(o, "balance", m.balance); num(o, "width", m.width); num(o, "return", m.returnLevel); num(o, "trimL", m.trimL); num(o, "trimR", m.trimR);
        flag(o, "muteL", m.muteL); flag(o, "muteR", m.muteR); flag(o, "swap", m.swap); text(o, "name", m.name);
    }
    double p = x.program; num(d, "program", p); x.program = uint8_t(p >= 0 && p <= 7 ? p : 0);
    num(d, "fxVolume", x.fxVolume); num(d, "fxDuration", x.fxDuration); num(d, "fxFeedback", x.fxFeedback); flag(d, "sendsAfterFader", x.sendsAfterFader); flag(d, "inputsOff", x.inputsOff);
}

// Button tables travel as numbers in the unit's own order: modifiers, key code, modifiers, key code …
static CFArrayRef copyKeys(const FrontPanel::Key* k, int n) {
    CFMutableArrayRef a = CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks);
    for (int i = 0; i < 2 * n; i++) { const int v = i % 2 ? k[i / 2].code : k[i / 2].modifiers; CFNumberRef x = CFNumberCreate(nullptr, kCFNumberIntType, &v); CFArrayAppendValue(a, x); CFRelease(x); }
    return a;
}
static void readKeys(CFArrayRef a, FrontPanel::Key* k, int n) {
    if (!a || CFArrayGetCount(a) != 2 * n) return; std::vector<int> v(size_t(2 * n), 0);
    for (int i = 0; i < 2 * n; i++) { auto x = CFArrayGetValueAtIndex(a, i); if (CFGetTypeID(x) != CFNumberGetTypeID()) return; CFNumberGetValue(CFNumberRef(x), kCFNumberIntType, &v[size_t(i)]); }
    for (int i = 0; i < n; i++) k[i] = FrontPanel::valid(v[size_t(2 * i)], v[size_t(2 * i + 1)]);
}

CFDictionaryRef copyPlist(const Settings& s) {
    Dict d; d.num("marginMs", s.marginMs); d.num("knob", s.front.knob); d.put("multi", copyKeys(s.front.multi, FrontPanel::kSteps)); d.put("transport", copyKeys(s.front.transport, FrontPanel::kTransport));
    d.flag("out12", s.mode.out[0]); d.flag("out34", s.mode.out[1]); d.flag("in1", s.mode.in[0] && s.alone != 2); d.flag("in2", s.mode.in[0] && s.alone != 1); d.flag("spdifIn", s.mode.in[1]); d.flag("deep", s.mode.deep); return d.d;
}
void readPlist(CFDictionaryRef d, Settings& s) {
    if (!d || CFGetTypeID(d) != CFDictionaryGetTypeID()) return;
    num(d, "marginMs", s.marginMs); if (!(s.marginMs >= 0.5 && s.marginMs <= 5)) s.marginMs = 0;
    double k = s.front.knob; num(d, "knob", k); if (k >= 0 && k <= 255) s.front.knob = uint8_t(k);
    readKeys(array(d, "multi"), s.front.multi, FrontPanel::kSteps); readKeys(array(d, "transport"), s.front.transport, FrontPanel::kTransport);
    StreamMode m = s.mode; flag(d, "out12", m.out[0]); flag(d, "out34", m.out[1]); bool one = m.in[0] && s.alone != 2, two = m.in[0] && s.alone != 1; flag(d, "in1", one); flag(d, "in2", two); m.in[0] = one || two; flag(d, "spdifIn", m.in[1]); flag(d, "deep", m.deep);
    if (m.fits(44100)) { s.mode = m; s.alone = one == two ? 0 : one ? 1 : 2; }                                          // a combination the unit cannot carry changes nothing
}

} // namespace ft
