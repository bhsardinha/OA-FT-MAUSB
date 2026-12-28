#import "MixView.h"
#import "MeterView.h"
#include "Draw.h"
#include "../driver/State.h"
#include <algorithm>
#include <cmath>

using namespace ui;

// ---- reading the driver's property lists

static double num(CFDictionaryRef d, const char* k, double dflt = 0) {
    CFStringRef s = CFStringCreateWithCString(nullptr, k, kCFStringEncodingUTF8); CFTypeRef v = CFDictionaryGetValue(d, s); CFRelease(s); double x = dflt;
    if (v && CFGetTypeID(v) == CFNumberGetTypeID()) CFNumberGetValue(CFNumberRef(v), kCFNumberDoubleType, &x); else if (v && CFGetTypeID(v) == CFBooleanGetTypeID()) x = CFBooleanGetValue(CFBooleanRef(v));
    return x;
}
static std::string str(CFDictionaryRef d, const char* k) {
    CFStringRef s = CFStringCreateWithCString(nullptr, k, kCFStringEncodingUTF8); CFTypeRef v = CFDictionaryGetValue(d, s); CFRelease(s); char c[256] = "";
    if (v && CFGetTypeID(v) == CFStringGetTypeID()) CFStringGetCString(CFStringRef(v), c, sizeof c, kCFStringEncodingUTF8); return c;
}
static std::vector<float> floats(CFDictionaryRef d, CFStringRef k) {
    std::vector<float> r; CFTypeRef v = CFDictionaryGetValue(d, k); if (!v || CFGetTypeID(v) != CFArrayGetTypeID()) return r;
    for (CFIndex i = 0; i < CFArrayGetCount(CFArrayRef(v)); i++) { double x = 0; CFTypeRef n = CFArrayGetValueAtIndex(CFArrayRef(v), i); if (CFGetTypeID(n) == CFNumberGetTypeID()) CFNumberGetValue(CFNumberRef(n), kCFNumberDoubleType, &x); r.push_back(float(x)); }
    return r;
}

UnitInfo readInfo(CFDictionaryRef d) {
    UnitInfo i; if (!d) return i;
    i.model = str(d, "model"); i.name = str(d, "name"); i.inputs = int(num(d, "inputs")); i.daw = int(num(d, "dawChannels")); i.streamIn = int(num(d, "streamIn")); i.streamOut = int(num(d, "streamOut")); i.mixes = int(num(d, "mixes"));
    i.firstDaw = int(num(d, "firstDaw")); i.firstInput = int(num(d, "firstInput")); i.returnMixes = int(num(d, "returnMixes")); i.maxBoost = num(d, "maxBoost");
    i.firmware = num(d, "firmware"); i.firmwareKnown = num(d, "firmwareKnown") != 0;
    i.usb1 = num(d, "usb1") != 0; i.maxRate = num(d, "maxRate", 96000); i.spdifClock = num(d, "spdifClock", 1) != 0; i.plain = num(d, "plain") != 0; return i;
}
MeterState readMeters(CFDictionaryRef d) {
    MeterState m; if (!d) return m;
    m.inputs = floats(d, CFSTR("inputs")); m.daw = floats(d, CFSTR("daw")); m.outputs = floats(d, CFSTR("outputs")); m.fxReturn = floats(d, CFSTR("fxReturn"));
    m.locked = num(d, "locked", 1) != 0; m.external = num(d, "external") != 0; m.reachable = num(d, "reachable", 1) != 0; m.rate = num(d, "rate");
    m.power = int(num(d, "power")); m.inputsOff = int(num(d, "inputsOff")); m.dawOff = int(num(d, "dawOff")); m.outputsOff = int(num(d, "outputsOff")); return m;
}
bool readMix(CFDictionaryRef d, ft::Mix& x) {
    if (!d || CFGetTypeID(d) != CFDictionaryGetTypeID()) return false;
    CFTypeRef outs = CFDictionaryGetValue(d, CFSTR("mixes")); if (!outs || CFGetTypeID(outs) != CFArrayGetTypeID()) return false;
    x.mixes.resize(size_t(CFArrayGetCount(CFArrayRef(outs))));
    for (CFIndex i = 0; i < CFArrayGetCount(CFArrayRef(outs)); i++) {
        CFTypeRef o = CFArrayGetValueAtIndex(CFArrayRef(outs), i); CFTypeRef s = CFGetTypeID(o) == CFDictionaryGetTypeID() ? CFDictionaryGetValue(CFDictionaryRef(o), CFSTR("sources")) : nullptr;
        x.mixes[size_t(i)].sources.resize(s && CFGetTypeID(s) == CFArrayGetTypeID() ? size_t(CFArrayGetCount(CFArrayRef(s))) : 0);
    }
    ft::readPlist(d, x); return true;
}


enum Kind { kTab, kFader, kPan, kSend, kSolo, kMute, kLevelBox, kMaster, kBalance, kWidth, kMuteL, kMuteR, kSwap, kReturn, kPeak, kLink, kMuteBoth,
            kFxDuration, kFxFeedback, kFxVolume, kSendPos };
struct Ctl { Kind kind; int index; NSRect r; };

// Geometry: worked out from the view's size on every draw. Strips widen between kMinStripW and kMaxStripW (centred beyond
// that), and the faders take all the height the fixed rows leave. Rows of a strip count from its top down to the fader,
// then from the fader's bottom (kBelowFader: level box, send value, send knob, link).
static const CGFloat kMinStripW = 52, kNaturalStripW = 58, kMaxStripW = 76, kRightW = 220, kMinFader = 150, kFxH = 176;
static const CGFloat kYMeter = 36, kMeterH = 120, kYPan = 178, kYPanText = 194, kYSoloMute = 212, kYFader = 238, kBelowFader = 110;
static const CGFloat kStripFixed = 34 + kYFader + kBelowFader + 12;      // above the strips + the fixed rows + the card's bottom margin
static const CGFloat kMasterFixed = 176 + 32;                             // the master card's rows above and below its fader

@implementation MixView {
    ft::Link* _link; uint32_t _unit; UnitInfo _info; ft::Mix _mix; int _pair; MeterState _m;
    std::vector<float> _hold; std::vector<double> _holdUntil; std::vector<int> _clips;
    std::vector<Ctl> _ctls; Ctl _drag; bool _dragging; NSPoint _start; double _startValue; ft::Mix _before; bool _moved;
    double _scrollCarry; Kind _scrollKind; int _scrollIndex;            // scroll movement not yet worth a whole dB
    NSPopUpButton* _program; NSTimer* _send; NSTextField* _typing;       // _typing: a level being typed in
    MeterView* _moving;                                                // everything that moves with the sound
    NSRect _panel, _master, _fx, _sends, _return; NSImage* _still; NSString* _stillKey; CGFloat _st, _sw, _x0, _faderH;       // the geometry of the last layout
}

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }

- (instancetype)initWithFrame:(NSRect)f {
    if (!(self = [super initWithFrame:f])) return nil;
    _moving = [[MeterView alloc] initWithFrame:self.bounds]; [self addSubview:_moving];
    _program = [NSPopUpButton new]; [_program addItemsWithTitles:@[@"Room 1", @"Room 2", @"Room 3", @"Hall 1", @"Hall 2", @"Plate", @"Delay", @"Echo"]];
    _program.target = self; _program.action = @selector(effectChanged:); [self addSubview:_program];
    return self;
}

- (void)lookChanged { if (_typing) [self typed:_typing]; [self endDrag]; _still = nil; [_moving restyle]; [self resizeSubviewsWithOldSize:self.bounds.size]; [self redraw]; }
- (ft::Mix)mix { return _mix; }
- (const UnitInfo&)info { return _info; }

- (void)showUnit:(uint32_t)unit info:(const UnitInfo&)info link:(ft::Link*)link {
    if (_send) { [_send invalidate]; _send = nil; [self push]; }              // an edit on its way belongs to the unit shown until now (gone: nothing happens)
    _dragging = false; _moved = false; [_typing removeFromSuperview]; _typing = nil; _ctls.clear(); [_program.menu cancelTracking];
    _link = link; _unit = unit; _info = info; _pair = 0; _m = MeterState();
    const size_t n = size_t(info.inputs + info.daw + 2); _hold.assign(n, 0); _holdUntil.assign(n, 0); _clips.assign(n, 0);
    _mix = ft::Mix(); [self reload]; [self redraw];
}

- (void)reload {
    if (_dragging || _send || !_link) return;                                // an edit not sent yet is newer than what the driver has
    const ft::Mix old = _mix; CFPropertyListRef p = _link->copy(_unit, ft::kMixSel);
    if (p) { ft::Mix x; if (readMix(CFDictionaryRef(p), x)) _mix = x; CFRelease(p); }
    if (_pair >= int(_mix.mixes.size())) _pair = 0;
    if (old == _mix) return;
    [_program selectItemAtIndex:_mix.program]; [self redrawChangesFrom:old]; if (_onChange) _onChange();
}

- (void)effectChanged:(id)sender {
    ft::Mix x = _mix; x.program = uint8_t(std::max<NSInteger>(0, _program.indexOfSelectedItem)); [self changeMix:x undoName:@"Effect"];
}

- (void)changeMix:(const ft::Mix&)x undoName:(NSString*)name {
    if (!_unit || x.mixes.size() != _mix.mixes.size()) return;               // no unit, or a mix of another one
    ft::Mix old = _mix; _mix = x; [self redrawChangesFrom:old]; if (_onChange) _onChange();
    if (!_dragging && name) { NSUndoManager* u = self.window.undoManager; __weak MixView* w = self; [u registerUndoWithTarget:self handler:^(id) { [w changeMix:old undoName:name]; }]; [u setActionName:name]; }
    if (!_send) _send = [NSTimer scheduledTimerWithTimeInterval:name ? 0.03 : 1.0 / 60 repeats:NO block:^(NSTimer*) { self->_send = nil; [self push]; }];   // one write per moment, not per event; during a drag (no undo name) at the screen's pace
}
- (void)registerUndoFrom:(const ft::Mix&)before name:(NSString*)name {
    ft::Mix b = before; NSUndoManager* u = self.window.undoManager; __weak MixView* w = self;
    [u registerUndoWithTarget:self handler:^(id) { [w changeMix:b undoName:name]; }]; [u setActionName:name];
}
- (void)push { if (!_link || !_unit || _mix.mixes.empty()) return; CFDictionaryRef p = ft::copyPlist(_mix); _link->set(_unit, ft::kMixSel, p); CFRelease(p); }

- (BOOL)setMeters:(const MeterState&)m {
    const bool modes = m.inputsOff != _m.inputsOff || m.dawOff != _m.dawOff || m.outputsOff != _m.outputsOff; _m = m; const double now = [NSDate timeIntervalSinceReferenceDate];
    auto track = [&](size_t i, float v) { if (i >= _hold.size()) return; if (v >= _hold[i] || now > _holdUntil[i]) { _hold[i] = v; _holdUntil[i] = now + 1.5; } if (v >= 1.f) _clips[i]++; };
    for (int i = 0; i < _info.inputs; i++) track(size_t(i), i < int(m.inputs.size()) ? m.inputs[size_t(i)] : 0);
    for (int c = 0; c < _info.daw; c++) track(size_t(_info.inputs + c), c < int(m.daw.size()) ? m.daw[size_t(c)] : 0);
    if (modes) { [self redraw]; if (_onChange) _onChange(); return YES; }
    return self.hidden ? NO : [self showMeters];
}

// ---- layout

- (int)sourceOfStrip:(int)i { return i < _info.inputs ? _info.firstInput + i : _info.firstDaw + i - _info.inputs; }
- (BOOL)isDaw:(int)i { return i >= _info.inputs; }
- (BOOL)stripLost:(int)i { return [self isDaw:i] ? _m.dawOff >> (i - _info.inputs) & 1 : _m.inputsOff >> i & 1; }
- (BOOL)pairLost:(int)p { return _m.outputsOff >> (2 * p) & 1; }

- (int)strips { return _info.inputs + _info.daw; }
- (CGFloat)gapBefore:(int)k { if (k == _info.inputs) return 16; if (deskLook()) return 0; return (k - (k >= _info.inputs ? _info.inputs : 0)) % 2 == 0 ? 4 : 0; }   // inputs | Mac, and between pairs
- (CGFloat)gaps { CGFloat g = 0; for (int k = 1; k < [self strips]; k++) g += [self gapBefore:k]; return g; }
- (CGFloat)stripX:(int)i { CGFloat x = _x0; for (int k = 0; k < i; k++) x += _sw + [self gapBefore:k + 1]; return x; }

#include "DeskMix.h"

- (CGFloat)widthForStrips:(CGFloat)w { return 20 + 24 + [self strips] * w + [self gaps] + 12 + kRightW + 20; }
- (CGFloat)naturalWidth { if (deskLook()) return [self deskWidth:kDStripW]; return [self widthForStrips:kNaturalStripW]; }
- (NSSize)minimumSize { if (deskLook()) return NSMakeSize([self deskWidth:kMinStripW], kDFixed + kMinFader); return NSMakeSize([self widthForStrips:kMinStripW], 60 + kStripFixed + kMinFader); }

- (void)computeGeometry {
    if (deskLook()) { [self deskGeometry]; return; }
    const NSSize b = self.bounds.size; const CGFloat h = std::max(b.height - 60, kStripFixed + kMinFader), rx = b.width - 20 - kRightW;
    _panel = NSMakeRect(20, 50, std::max<CGFloat>(0, rx - 12 - 20), h);
    _master = NSMakeRect(rx, 50, kRightW, h - 10 - kFxH); _fx = NSMakeRect(rx, NSMaxY(_master) + 10, kRightW, kFxH);
    _faderH = h - kStripFixed; _st = _panel.origin.y + 34;
    const int n = [self strips]; const CGFloat room = _panel.size.width - 24 - [self gaps];
    _sw = n ? std::max(kMinStripW, std::min(kMaxStripW, std::floor(room / n))) : kNaturalStripW;
    _x0 = _panel.origin.x + 12 + std::max<CGFloat>(0, std::floor((room - n * _sw) / 2));
}

- (void)resizeSubviewsWithOldSize:(NSSize)old {
    [super resizeSubviewsWithOldSize:old]; [self computeGeometry]; [self placeMeters];
    _program.bordered = !deskLook(); if (deskLook()) { _program.font = font(12, NSFontWeightMedium); _program.frame = NSInsetRect([self deskMenu], 4, 2); return; }
    _program.font = [NSFont systemFontOfSize:NSFont.systemFontSize]; _program.frame = NSMakeRect(_fx.origin.x + 14, _fx.origin.y + 30, _fx.size.width - 28, 26);
}

- (std::vector<Kind>)effectPots { std::vector<Kind> k{kFxDuration, kFxFeedback, kFxVolume}; if (_pair < _info.returnMixes) k.push_back(kReturn); return k; }

- (void)layoutControls {
    _ctls.clear(); if (deskLook()) { [self deskControls]; return; } const CGFloat st = _st, sw = _sw;
    CGFloat tx = 20; for (int p = 0; p < int(_mix.mixes.size()); p++) { NSString* t = [self pairName:p]; CGFloat w = width(t, font(12, NSFontWeightSemibold)) + 28; _ctls.push_back({kTab, p, NSMakeRect(tx, 10, w, 30)}); tx += w + 4; }
    for (int i = 0; i < [self strips]; i++) {
        const CGFloat x = [self stripX:i], cx = x + sw / 2, fb = st + kYFader + _faderH;
        _ctls.push_back({kPeak, i, NSMakeRect(x, st + 18, sw, 14)});
        _ctls.push_back({kPan, i, NSMakeRect(cx - 17, st + kYPan - 17, 34, 34)});
        _ctls.push_back({kSolo, i, NSMakeRect(cx - 25, st + kYSoloMute, 22, 20)});
        _ctls.push_back({kMute, i, NSMakeRect(cx + 3, st + kYSoloMute, 22, 20)});
        _ctls.push_back({kFader, i, NSMakeRect(cx - 16, st + kYFader, 32, _faderH)});
        _ctls.push_back({kLevelBox, i, NSMakeRect(cx - 25, fb + 6, 50, 21)});
        _ctls.push_back({kSend, i, NSMakeRect(cx - 17, fb + 46, 34, 34)});
        if ([self firstOfPair:i] == i && [self hasPartner:i]) _ctls.push_back({kLink, i, NSMakeRect(x + 8, fb + 85, 2 * sw - 16, 20)});
    }
    const CGFloat mx = _master.origin.x, mw = _master.size.width, my = _master.origin.y;
    _ctls.push_back({kBalance, 0, NSMakeRect(mx + 30, my + 34, 44, 44)});
    _ctls.push_back({kWidth, 0, NSMakeRect(mx + mw - 74, my + 34, 44, 44)});
    const CGFloat bw = (mw - 28 - 8) / 3, by = my + 112;
    _ctls.push_back({kMuteL, 0, NSMakeRect(mx + 14, by, bw, 24)}); _ctls.push_back({kMuteR, 0, NSMakeRect(mx + 14 + bw + 4, by, bw, 24)}); _ctls.push_back({kSwap, 0, NSMakeRect(mx + 14 + 2 * (bw + 4), by, bw, 24)});
    _ctls.push_back({kMuteBoth, 0, NSMakeRect(mx + 14, by + 28, mw - 28, 24)});
    _ctls.push_back({kMaster, 0, [self masterFader]});
    const CGFloat fx = _fx.origin.x + 14, fy = _fx.origin.y, fw = _fx.size.width - 28; const auto pots = [self effectPots]; const CGFloat cw = fw / pots.size();
    for (size_t k = 0; k < pots.size(); k++) { const CGFloat cx = fx + cw * (k + 0.5); _ctls.push_back({pots[k], 0, NSMakeRect(cx - 18, fy + 82 - 18, 36, 36)}); }
    _ctls.push_back({kSendPos, 0, NSMakeRect(fx, fy + 140, fw, 24)});                       // one switch: PRE ( ● ) POST
}

- (int)firstOfPair:(int)i { const int base = [self isDaw:i] ? _info.inputs : 0; return i - (i - base) % 2; }
- (BOOL)hasPartner:(int)i { const int f = [self firstOfPair:i]; return f + 1 < ([self isDaw:i] ? _info.inputs + _info.daw : _info.inputs); }
- (BOOL)isLinked:(int)i in:(const ft::Mix&)x { return [self hasPartner:i] && x.mixes[0].sources[size_t([self sourceOfStrip:[self firstOfPair:i]])].linked; }

// A linked pair moves as one: level, mute, solo and send follow the strip that was touched; each keeps its own pan.
- (void)follow:(int)i in:(ft::Mix&)x { [self follow:i pair:_pair in:x]; }
- (void)follow:(int)i pair:(int)pair in:(ft::Mix&)x {
    if (![self isLinked:i in:x]) return; const int f = [self firstOfPair:i], j = i == f ? f + 1 : f;
    const size_t a = size_t([self sourceOfStrip:i]), b = size_t([self sourceOfStrip:j]); auto& o = x.mixes[size_t(pair)];
    o.sources[b].level = o.sources[a].level; o.sources[b].mute = o.sources[a].mute; o.sources[b].solo = o.sources[a].solo;
    x.mixes[0].sources[b].send = x.mixes[0].sources[a].send;
}

// Link is a property of the source pair, so it switches in every mix; switching it on sets the pair hard left / hard right
// and the right strip to the left one's level, mute, solo and send (a starting point: the pans can be changed after); off centres both pans.
- (void)toggleLink:(int)f in:(ft::Mix&)x {
    const size_t a = size_t([self sourceOfStrip:f]), b = size_t([self sourceOfStrip:f + 1]); const bool on = ![self isLinked:f in:x];
    for (auto& o : x.mixes) {
        o.sources[a].linked = on; if (!on) { o.sources[a].pan = o.sources[b].pan = 0; continue; }
        o.sources[a].pan = -1; o.sources[b].pan = 1; o.sources[b].level = o.sources[a].level; o.sources[b].mute = o.sources[a].mute; o.sources[b].solo = o.sources[a].solo;
    }
    if (on) x.mixes[0].sources[b].send = x.mixes[0].sources[a].send;
}

- (NSString*)pairName:(int)p {
    const ft::Mix::Output& o = _mix.mixes[size_t(p)]; if (!o.name.empty()) return @(o.name.c_str());
    if (p == int(_mix.mixes.size()) - 1) return [NSString stringWithFormat:@"Out %d/%d · S/PDIF", 2 * p + 1, 2 * p + 2];
    return [NSString stringWithFormat:@"Out %d/%d", 2 * p + 1, 2 * p + 2];
}
- (NSString*)stripName:(int)i {
    const auto& s = _mix.mixes[size_t(_pair)].sources[size_t([self sourceOfStrip:i])]; if (!s.name.empty()) return @(s.name.c_str());
    return i < _info.inputs ? [NSString stringWithFormat:@"In %d", i + 1] : [NSString stringWithFormat:@"DAW %d", i - _info.inputs + 1];
}

// ---- drawing

static double lit(float x) { return std::max(0.0, std::min(1.0, (toDb(x) + 60) / 60)); }   // a level as a part of its meter: -60 to 0 dB

// A mixing desk's fader cap: tall, concave, with finger grooves; the line across its middle is the value. One picture for all of them.
static NSImage* cap(bool active) {
    static NSImage* made[2]; NSImage* __strong& i = made[active]; const CGFloat h = FaderScale::kHalf;
    if (!i) i = [NSImage imageWithSize:NSMakeSize(28, 2 * h + 5) flipped:YES drawingHandler:^BOOL(NSRect) {
        const CGFloat y = h + 1; const NSRect c = NSMakeRect(2, 1, 24, 2 * h + 1); fill(NSOffsetRect(NSInsetRect(c, -1, 0), 0, 2), kBlack, 4, 0.45);      // its shadow
        NSGradient* g = active ? [[NSGradient alloc] initWithColorsAndLocations:rgb(0xffffff), 0.0, rgb(0xd6dade), 0.16, rgb(0xa4aab1), 0.48, rgb(0xc3c8cd), 0.54, rgb(0xeef0f2), 0.86, rgb(0x9ba1a8), 1.0, nil]
                               : [[NSGradient alloc] initWithColorsAndLocations:rgb(0xeef0f2), 0.0, rgb(0xc3c8cd), 0.16, rgb(0x8d949c), 0.48, rgb(0xaeb4ba), 0.54, rgb(0xdadde1), 0.86, rgb(0x868d95), 1.0, nil];
        [g drawInBezierPath:[NSBezierPath bezierPathWithRoundedRect:c xRadius:3 yRadius:3] angle:90]; stroke(c, kBlack, 3);
        for (CGFloat d : {4.0, 7.0, 10.0}) for (CGFloat k : {-d, d}) { fill(NSMakeRect(5, y + k, 18, 1), kBlack, 0, 0.28); fill(NSMakeRect(5, y + k + 1, 18, 1), 0xffffff, 0, 0.22); }
        fill(NSMakeRect(2, y, 24, 1), kBlack); return YES;                                               // the value
    }];
    return i;
}
// The fader: a slot, dB marks and the cap. The cap, the marks, the 0 dB line and the mouse all use FaderScale.
static void fader(NSRect r, double db, bool boost, bool active) {
    const FaderScale s(r); const CGFloat cx = std::round(NSMidX(r)), zero = s.y(0), top = boost ? s.y(12) : zero;
    if (boost) { fill(NSMakeRect(r.origin.x - 4, top, r.size.width + 8, zero - top), kAmber, 0, 0.08); fill(NSMakeRect(r.origin.x - 4, zero, r.size.width + 8, 1), kAmber, 0, 0.5); }
    fill(NSMakeRect(cx - 2, top - 6, 4, s.y(ft::Mix::kOff) - top + 12), kBlack, 2);
    for (double t : {0.0, -10.0, -20.0, -40.0}) fill(NSMakeRect(cx + 9, s.y(t), 6, 1), kEdge);
    NSImage* c = cap(active); [c drawInRect:NSMakeRect(cx - 14, s.y(db) - FaderScale::kHalf - 1, c.size.width, c.size.height) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
}

// ---- what is drawn when. The view is a still picture kept by the GPU; it is drawn again only where the mix changed. What moves with the
// sound is in MeterView.

- (NSRect)stripRect:(int)i { if (deskLook()) return NSMakeRect([self stripX:i], _st, _sw, kDFaderY + _faderH + kDStripB); return NSMakeRect([self stripX:i], _st, _sw, kYFader + _faderH + kBelowFader); }
// a strip's three bands, so that moving one control draws only its own: name to mute, the fader with its level, the send with the link
- (NSRect)strip:(int)i band:(int)b { NSRect r = [self stripRect:i]; const bool d = deskLook(); const CGFloat y1 = d ? kDFaderY - 4 : kYFader - 3, y2 = d ? kDFaderY + _faderH + kDLevelB + 20 : kYFader + _faderH + 30, y[] = {0, y1, y2, r.size.height}; r.origin.y += y[b]; r.size.height = y[b + 1] - y[b]; return r; }
- (void)redraw { self.needsDisplay = YES; [self placeMeters]; }
- (void)redrawEffect { [self setNeedsDisplayInRect:_fx]; if (deskLook()) [self setNeedsDisplayInRect:_return]; }
- (void)redrawControl:(const Ctl&)c {                                       // the part of the picture a control belongs to
    switch (c.kind) {
    case kPeak: case kPan: case kSolo: case kMute: case kFader: case kLevelBox: case kSend: case kLink: [self setNeedsDisplayInRect:[self stripRect:c.index]]; break;
    case kFxDuration: case kFxFeedback: case kFxVolume: case kSendPos: case kReturn: [self redrawEffect]; break;
    case kTab: [self redraw]; break;
    default: [self setNeedsDisplayInRect:_master];
    }
}
- (BOOL)names:(const ft::Mix::Output&)a differ:(const ft::Mix::Output&)b { for (size_t s = 0; s < a.sources.size() && s < b.sources.size(); s++) if (a.sources[s].name != b.sources[s].name) return YES; return NO; }
- (void)redrawChangesFrom:(const ft::Mix&)a {
    const ft::Mix& b = _mix; const size_t p = size_t(_pair); bool all = a.mixes.size() != b.mixes.size() || p >= b.mixes.size() || a.inputsOff != b.inputsOff || !_sw;
    for (size_t k = 0; !all && k < b.mixes.size(); k++) all = a.mixes[k].name != b.mixes[k].name || (k == p && [self names:a.mixes[k] differ:b.mixes[k]]) || a.mixes[k].sources.size() != b.mixes[k].sources.size();
    auto solo = [&](const ft::Mix& m) { for (auto& s : m.mixes[p].sources) if (s.solo) return true; return false; };
    if (all || solo(a) != solo(b)) { [self redraw]; return; }               // a first solo dims every other strip
    for (int i = 0; i < [self strips]; i++) {
        const size_t s = size_t([self sourceOfStrip:i]);
        const auto &x = a.mixes[p].sources[s], &y = b.mixes[p].sources[s]; const int f = [self firstOfPair:i];
        if (x.mute != y.mute || x.solo != y.solo) { [self setNeedsDisplayInRect:[self stripRect:i]]; continue; }
        if (x.pan != y.pan) [self setNeedsDisplayInRect:[self strip:i band:0]];
        if (x.level != y.level) [self setNeedsDisplayInRect:[self strip:i band:1]];
        if (a.mixes[0].sources[s].send != b.mixes[0].sources[s].send) [self setNeedsDisplayInRect:[self strip:i band:2]];
        if ([self isLinked:f in:a] != [self isLinked:f in:b]) [self setNeedsDisplayInRect:[self strip:i band:2]];     // the button spans both strips, the state is the left one's
    }
    ft::Mix::Output x = a.mixes[p], y = b.mixes[p]; if (x.returnLevel != y.returnLevel) [self redrawEffect];
    x.sources.clear(); y.sources.clear(); x.returnLevel = y.returnLevel; if (!(x == y)) [self setNeedsDisplayInRect:_master];
    if (a.program != b.program || a.fxVolume != b.fxVolume || a.fxDuration != b.fxDuration || a.fxFeedback != b.fxFeedback || a.sendsAfterFader != b.sendsAfterFader) [self redrawEffect];
}

- (NSRect)masterFader { if (deskLook()) return [self deskMasterFader]; return NSMakeRect(_master.origin.x + _master.size.width / 2 - 40, _master.origin.y + 176, 32, _master.size.height - kMasterFixed); }
- (NSRect)stripMeter:(int)i { if (deskLook()) return NSMakeRect(std::round([self stripX:i] + _sw / 2) - 7, _st + kDMeterY, 14, kDMeterH); return NSMakeRect(std::round([self stripX:i] + _sw / 2 - 5), _st + kYMeter, 10, kMeterH); }
- (NSRect)masterMeter:(int)ch { const NSRect r = [self masterFader]; const FaderScale s(r); if (deskLook()) return NSMakeRect(NSMaxX(_master) - 62 + 17 * ch, r.origin.y + 6, 14, std::floor((r.size.height - 10) / 3) * 3); return NSMakeRect(NSMaxX(r) + 16 + 13 * ch, s.y(0), 9, s.y(ft::Mix::kOff) - s.y(0)); }
- (void)placeMeters {
    if (_mix.mixes.empty()) { [_moving place:{}]; return; }
    [self computeGeometry]; _moving.frame = self.bounds; std::vector<MeterSlot> v; const bool off = [self pairLost:_pair];
    for (int i = 0; i < [self strips]; i++) { MeterSlot s; if (!off && ![self stripLost:i]) { s.bar = [self stripMeter:i]; s.label = NSMakeRect([self stripX:i], _st + (deskLook() ? 2 : 18), _sw, 14); } v.push_back(s); }
    for (int ch = 0; ch < 2; ch++) { MeterSlot s; if (!off) s.bar = [self masterMeter:ch]; v.push_back(s); }
    if (deskLook()) for (int ch = 0; ch < 2; ch++) { MeterSlot s; s.across = true; if (!off && _pair < _info.returnMixes) s.bar = [self deskReturnMeter:ch]; v.push_back(s); }
    [_moving place:v]; [self showMeters];
}
- (BOOL)showMeters {
    BOOL moved = NO; const int n = [self strips];
    for (int i = 0; i < n; i++) {
        const auto& v = [self isDaw:i] ? _m.daw : _m.inputs; const size_t k = size_t([self isDaw:i] ? i - _info.inputs : i), at = size_t(i); if (at >= _hold.size()) break;
        const float hold = _hold[at]; const int clips = _clips[at];
        moved |= [_moving show:at level:lit(k < v.size() ? v[k] : 0) peak:hold > 0 ? lit(hold) : -1 text:clips ? [NSString stringWithFormat:@"CLIP %d", clips] : dbText(toDb(hold), false, 1) clipped:clips > 0];
    }
    for (int ch = 0; ch < 2; ch++) { const size_t k = size_t(2 * _pair + ch); moved |= [_moving show:size_t(n + ch) level:lit(k < _m.outputs.size() ? _m.outputs[k] : 0) peak:-1 text:nil clipped:NO]; }
    if (deskLook()) for (size_t ch = 0; ch < 2; ch++) moved |= [_moving show:size_t(n) + 2 + ch level:lit(ch < _m.fxReturn.size() ? _m.fxReturn[ch] : 0) peak:-1 text:nil clipped:NO];
    return moved;
}

- (void)drawRect:(NSRect)dirty {
    if (_mix.mixes.empty()) { fill(self.bounds, kGround); return; }
    [self computeGeometry]; [self layoutControls]; if (deskLook()) { [self deskDraw:dirty]; return; } fill(self.bounds, kGround);
    const NSRect panel = _panel; const CGFloat st = _st, sw = _sw;
    const ft::Mix::Output& o = _mix.mixes[size_t(_pair)];
    bool anySolo = false; for (auto& s : o.sources) anySolo = anySolo || s.solo;
    auto button = [](NSRect r, NSString* t, bool on, unsigned c, NSFont* f, unsigned off) { fill(r, on ? c : kControl, 4); stroke(r, on ? c : kEdge, 4); text(t, r, f, on ? kWell : off); };

    // tabs
    auto wanted = [&](NSRect r) { return bool([self needsToDrawRect:r]); };   // a partial redraw skips the parts that did not change
    for (auto& c : _ctls) if (c.kind == kTab && wanted(c.r)) {
        const bool on = c.index == _pair; if (on) { fill(c.r, kRaised, 6); stroke(c.r, kEdge, 6); }
        text([self pairName:c.index], c.r, font(12, NSFontWeightSemibold), [self pairLost:c.index] ? kEdge : on ? kAmber : kMuted);
    }

    // channel strips
    box(panel, kPanel, kLine, 10);
    const int n = [self strips];
    const CGFloat x0 = [self stripX:0], xd = [self stripX:_info.inputs], xe = [self stripX:n - 1] + sw;
    if (wanted(NSMakeRect(panel.origin.x, panel.origin.y, panel.size.width, 28))) {
    section(@"Inputs", NSMakeRect(x0 + 6, panel.origin.y + 10, xd - 16 - x0 - 12, 14));
    section(@"From the Mac", NSMakeRect(xd + 6, panel.origin.y + 10, xe - xd - 12, 14));
    }
    const CGFloat stripH = kYFader + _faderH + kBelowFader;
    for (int i = 0; i < n; i++) {
        if (!wanted([self stripRect:i])) continue;
        const CGFloat x = [self stripX:i], cx = x + sw / 2, fb = st + kYFader + _faderH; const auto& src = o.sources[size_t([self sourceOfStrip:i])]; const bool daw = [self isDaw:i];
        fill(NSMakeRect(x, st, sw, stripH), kStrip, 0); if ([self firstOfPair:i] == i) fill(NSMakeRect(x, st, 6, stripH), kStrip, 6);
        const bool silent = _mix.inputsOff && !daw;
        if (wanted([self strip:i band:0])) {
        text([self stripName:i], NSMakeRect(x, st + 4, sw, 14), font(11, NSFontWeightSemibold), silent ? kMuted : kText);
        fill([self stripMeter:i], kBlack, 2); if ([self pairLost:_pair] || [self stripLost:i]) text(@"−∞", NSMakeRect(x, st + 18, sw, 14), digits(10), kMuted);   // the rest: MeterView
        const CGFloat pa = src.pan * 135; knob(NSMakePoint(cx, st + kYPan), 11, std::min(0.0, pa), std::max(0.0, pa), kGreen);
        text(std::fabs(src.pan) < 0.005 ? @"C" : [NSString stringWithFormat:@"%@%.0f", src.pan < 0 ? @"L" : @"R", std::fabs(src.pan) * 100], NSMakeRect(x, st + kYPanText, sw, 14), digits(10), kMuted);
        button(NSMakeRect(cx - 25, st + kYSoloMute, 22, 20), @"S", src.solo, kSoloColour, font(10, NSFontWeightBold), kMuted);
        button(NSMakeRect(cx + 3, st + kYSoloMute, 22, 20), @"M", src.mute, kMuteColour, font(10, NSFontWeightBold), kMuted);
        }
        if (wanted([self strip:i band:1])) {
        fader(NSMakeRect(cx - 16, st + kYFader, 32, _faderH), src.level, daw, _dragging && _drag.kind == kFader && _drag.index == i);
        NSRect lb = NSMakeRect(cx - 25, fb + 6, 50, 21); box(lb, kWell, kLine, 4);
        const bool audible = !src.mute && !(anySolo && !src.solo) && !silent;
        text(dbText(src.level), lb, digits(11), src.level > 0.04 ? kAmber : audible ? kText : kMuted);
        }
        if (!wanted([self strip:i band:2])) continue;
        const double send = _mix.mixes[0].sources[size_t([self sourceOfStrip:i])].send;          // one send per source
        text(dbText(send), NSMakeRect(x, fb + 33, sw, 12), digits(10), send > -127 ? kBlue : kMuted);
        knob(NSMakePoint(cx, fb + 63), 14, -135, -135 + 270 * posOf(send), kBlue, send > -127);
    }
    for (auto& c : _ctls) if (c.kind == kLink && wanted(c.r)) button(c.r, @"LINK", [self isLinked:c.index in:_mix], kGreen, font(10, NSFontWeightBold), kMuted);
    for (int i = 0; i < n; i++) if ([self pairLost:_pair] || [self stripLost:i]) fill(NSMakeRect([self stripX:i], st, sw, stripH), kStrip, 0, 0.72);

    if (wanted(_master)) {
    const CGFloat mx = _master.origin.x, mw = _master.size.width, my = _master.origin.y;
    box(_master, kPanel, kLine, 10);
    section([NSString stringWithFormat:@"Master · %@", [self pairName:_pair]], NSMakeRect(mx + 14, my + 10, mw - 28, 14));
    const CGFloat ba = o.balance * 135; knob(NSMakePoint(mx + 52, my + 56), 13, std::min(0.0, ba), std::max(0.0, ba), kGreen);
    knob(NSMakePoint(mx + mw - 52, my + 56), 13, -135, -135 + 270 * o.width, kGreen);
    text(@"Balance", NSMakeRect(mx + 12, my + 80, 80, 14), font(11), kText); text(@"Width", NSMakeRect(mx + mw - 92, my + 80, 80, 14), font(11), kText);
    text(std::fabs(o.balance) < 0.005 ? @"C" : [NSString stringWithFormat:@"%@%.0f", o.balance < 0 ? @"L" : @"R", std::fabs(o.balance) * 100], NSMakeRect(mx + 12, my + 94, 80, 12), digits(10), kMuted);
    text([NSString stringWithFormat:@"%.0f%%", o.width * 100], NSMakeRect(mx + mw - 92, my + 94, 80, 12), digits(10), kMuted);
    for (auto& c : _ctls) {
        if (c.kind == kMuteL) button(c.r, @"Mute L", o.muteL, kMuteColour, font(11, NSFontWeightMedium), kText);
        if (c.kind == kMuteR) button(c.r, @"Mute R", o.muteR, kMuteColour, font(11, NSFontWeightMedium), kText);
        if (c.kind == kSwap) button(c.r, @"Swap", o.swap, kAmber, font(11, NSFontWeightMedium), kText);
        if (c.kind == kMuteBoth) button(c.r, @"MUTE", o.muteL && o.muteR, kMuteColour, font(11, NSFontWeightBold), kText);
        if (c.kind != kMaster) continue;
        fader(c.r, o.level, false, _dragging && _drag.kind == kMaster);
        for (int ch = 0; ch < 2; ch++) fill([self masterMeter:ch], kBlack, 2);
        text([NSString stringWithFormat:@"%@ dB", dbText(o.level)], NSMakeRect(mx, NSMaxY(c.r) + 6, mw, 16), digits(12), kText);
    }

    if ([self pairLost:_pair]) fill(NSInsetRect(_master, 1, 28), kPanel, 0, 0.72);
    }

    // effect
    if (!wanted(_fx)) return;
    box(_fx, kPanel, kLine, 10); section(@"Effect", NSMakeRect(_fx.origin.x + 14, _fx.origin.y + 10, _fx.size.width - 28, 14));
    for (auto& c : _ctls) {
        const NSPoint cc = NSMakePoint(NSMidX(c.r), NSMidY(c.r)); const NSRect col = NSMakeRect(cc.x - 30, NSMaxY(c.r) + 4, 60, 14);
        auto pot = [&](NSString* name, double frac, bool on, NSString* value) {
            knob(cc, 14, -135, -135 + 270 * frac, kBlue, on); text(name, col, font(10), kText); text(value, NSOffsetRect(col, 0, 14), digits(10), kMuted);
        };
        if (c.kind == kFxDuration) pot(@"Duration", _mix.fxDuration, true, [NSString stringWithFormat:@"%.0f%%", _mix.fxDuration * 100]);
        if (c.kind == kFxFeedback) pot(@"Feedback", _mix.fxFeedback, true, [NSString stringWithFormat:@"%.0f%%", _mix.fxFeedback * 100]);
        if (c.kind == kFxVolume) pot(@"Volume", _mix.fxVolume, true, [NSString stringWithFormat:@"%.0f%%", _mix.fxVolume * 100]);
        if (c.kind == kReturn) pot(@"Return", posOf(o.returnLevel), o.returnLevel > -127 && ![self pairLost:_pair], dbText(o.returnLevel));
        if (c.kind == kSendPos) {
            const bool post = _mix.sendsAfterFader; const NSRect sw = NSMakeRect(NSMidX(c.r) - 20, NSMidY(c.r) - 10, 40, 20);
            fill(sw, kWell, 10); stroke(sw, kEdge, 10);
            const NSRect thumb = NSMakeRect(post ? NSMaxX(sw) - 18 : sw.origin.x + 2, sw.origin.y + 2, 16, 16); fill(thumb, kBlue, 8);
            text(@"PRE FADER", NSMakeRect(c.r.origin.x, c.r.origin.y, NSMinX(sw) - 10 - c.r.origin.x, c.r.size.height), font(10, NSFontWeightBold), post ? kMuted : kText, 2);
            text(@"POST FADER", NSMakeRect(NSMaxX(sw) + 10, c.r.origin.y, NSMaxX(c.r) - NSMaxX(sw) - 10, c.r.size.height), font(10, NSFontWeightBold), post ? kText : kMuted, 0);
        }
    }
}

// ---- mouse

- (BOOL)isFx:(Kind)k { return k == kFxDuration || k == kFxFeedback || k == kFxVolume; }
- (const Ctl*)hit:(NSPoint)p { for (auto& c : _ctls) if (NSPointInRect(p, NSInsetRect(c.r, -2, -2))) return [self lost:c] ? nullptr : &c; return nullptr; }
- (BOOL)lost:(const Ctl&)c {
    switch (c.kind) {
    case kTab: case kFxDuration: case kFxFeedback: case kFxVolume: case kSendPos: return NO;
    case kPeak: case kPan: case kSolo: case kMute: case kFader: case kLevelBox: case kSend: case kLink: return [self pairLost:_pair] || [self stripLost:c.index];
    default: return [self pairLost:_pair];
    }
}

- (double*)valueFor:(const Ctl&)c in:(ft::Mix&)x {
    auto& o = x.mixes[size_t(_pair)];
    switch (c.kind) {
    case kFader: case kLevelBox: return &o.sources[size_t([self sourceOfStrip:c.index])].level;
    case kPan: return &o.sources[size_t([self sourceOfStrip:c.index])].pan;
    case kSend: return &x.mixes[0].sources[size_t([self sourceOfStrip:c.index])].send;      // sends are one per source (mix 1's), as on the unit
    case kMaster: return &o.level; case kBalance: return &o.balance; case kWidth: return &o.width; case kReturn: return &o.returnLevel;
    case kFxDuration: return &x.fxDuration; case kFxFeedback: return &x.fxFeedback; case kFxVolume: return &x.fxVolume;
    default: return nullptr;
    }
}

- (void)mouseDown:(NSEvent*)ev {
    NSPoint p = [self convertPoint:ev.locationInWindow fromView:nil]; const Ctl* c = [self hit:p]; if (!c) return;
    ft::Mix x = _mix; auto& o = x.mixes[size_t(_pair)];
    if (c->kind == kTab) { _pair = c->index; [self redraw]; return; }
    if (c->kind == kPeak) { if (size_t(c->index) < _clips.size()) { _clips[size_t(c->index)] = 0; _hold[size_t(c->index)] = 0; } [self showMeters]; return; }
    if (c->kind == kSolo || c->kind == kMute) { auto& s = o.sources[size_t([self sourceOfStrip:c->index])]; (c->kind == kSolo ? s.solo : s.mute) ^= true; [self follow:c->index in:x]; [self changeMix:x undoName:c->kind == kSolo ? @"Solo" : @"Mute"]; return; }
    if (c->kind == kLink) { [self toggleLink:c->index in:x]; [self changeMix:x undoName:@"Link"]; return; }
    if (c->kind == kMuteBoth) { const bool on = !(o.muteL && o.muteR); o.muteL = o.muteR = on; [self changeMix:x undoName:@"Mute"]; return; }
    if (c->kind == kMuteL || c->kind == kMuteR || c->kind == kSwap) { bool& b = c->kind == kMuteL ? o.muteL : c->kind == kMuteR ? o.muteR : o.swap; b = !b; [self changeMix:x undoName:@"Master"]; return; }
    if (c->kind == kSendPos) { x.sendsAfterFader = !x.sendsAfterFader; [self changeMix:x undoName:@"Sends"]; return; }
    double* v = [self valueFor:*c in:x]; if (!v) return;
    if (ev.modifierFlags & NSEventModifierFlagOption) {                       // Option-click: the default
        *v = (c->kind == kPan || c->kind == kBalance) ? 0 : c->kind == kWidth ? 1 : [self isFx:c->kind] ? 0.25 : 0; [self follow:c->index in:x]; [self changeMix:x undoName:@"Reset"]; return;
    }
    if (c->kind == kLevelBox && ev.clickCount == 2) { [self typeValue:*c]; return; }
    if (ev.clickCount == 2 && (c->kind == kFader || c->kind == kMaster || c->kind == kPan || c->kind == kBalance)) {
        if (c->kind == kPan) *v = std::fabs(*v) < 0.005 ? -1 : *v <= -0.995 ? 1 : 0;   // C → hard L → hard R → C (anywhere else: C)
        else if (c->kind == kBalance) *v = 0;
        else *v = *v == 0 ? ft::Mix::kOff : 0;                                          // 0 dB ↔ −∞ (anywhere else: 0 dB)
        if (c->kind == kFader) [self follow:c->index in:x];
        [self changeMix:x undoName:c->kind == kPan ? @"Pan" : c->kind == kBalance ? @"Balance" : @"Level"]; return;
    }
    _drag = *c; _dragging = YES; _moved = NO; _start = p; _before = _mix; _startValue = *v; [self redrawControl:_drag];
}

- (void)mouseDragged:(NSEvent*)ev {
    if (!_dragging) return; NSPoint p = [self convertPoint:ev.locationInWindow fromView:nil]; ft::Mix x = _mix; double* v = [self valueFor:_drag in:x]; if (!v) return;
    const double fine = (ev.modifierFlags & NSEventModifierFlagShift) ? 0.2 : 1, dy = (_start.y - p.y) * fine;
    switch (_drag.kind) {
    case kFader: case kMaster: case kLevelBox: {
        const bool boost = _drag.kind != kMaster && [self isDaw:_drag.index]; const double range = FaderScale(_drag.kind == kLevelBox ? NSMakeRect(0, 0, 32, _faderH) : _drag.r).travel();
        *v = dragDb(_startValue, dy, range, FaderScale::kBoost, boost ? _info.maxBoost : 0); break; }
    case kPan: case kBalance: *v = std::max(-1.0, std::min(1.0, _startValue + dy / 100)); break;
    case kWidth: case kFxDuration: case kFxFeedback: case kFxVolume: *v = std::max(0.0, std::min(1.0, _startValue + dy / 150)); break;
    case kSend: case kReturn: *v = whole(dbOf(std::max(0.0, std::min(1.0, posOf(_startValue) + dy / 120)))); break;
    default: break;
    }
    if (_drag.kind == kFader || _drag.kind == kLevelBox || _drag.kind == kSend) [self follow:_drag.index in:x];
    _moved = YES; [self changeMix:x undoName:nil];
}

- (void)mouseUp:(NSEvent*)ev { [self endDrag]; }
- (void)endDrag {
    if (!_dragging) return; _dragging = NO; ft::Mix before = _before; [self redrawControl:_drag]; if (!_moved) return;   // a click without a move changes nothing: no undo step
    NSUndoManager* u = self.window.undoManager; __weak MixView* w = self; [u registerUndoWithTarget:self handler:^(id) { [w changeMix:before undoName:@"Change"]; }]; [u setActionName:@"Change"];
}

- (void)scrollWheel:(NSEvent*)ev {                                         // trackpad and wheel: fine changes under the pointer
    NSPoint p = [self convertPoint:ev.locationInWindow fromView:nil]; const Ctl* c = [self hit:p]; if (!c) return; ft::Mix x = _mix; double* v = [self valueFor:*c in:x]; if (!v) return;
    // macOS hands over the delta already flipped for "natural" scrolling (content follows the fingers); a control should
    // follow the fingers themselves, so undo the flip: fingers or wheel up = value up, whatever the system setting.
    const double dir = ev.isDirectionInvertedFromDevice ? -1 : 1;
    const double d = dir * ev.scrollingDeltaY * (ev.hasPreciseScrollingDeltas ? 0.05 : 0.5);
    if (c->kind == kPan || c->kind == kBalance) *v = std::max(-1.0, std::min(1.0, *v + d / 10)); else if (c->kind == kWidth || [self isFx:c->kind]) *v = std::max(0.0, std::min(1.0, *v + d / 10));
    else {                                                               // levels move in whole dB: small scrolls add up until they make one
        if (c->kind != _scrollKind || c->index != _scrollIndex) { _scrollCarry = 0; _scrollKind = c->kind; _scrollIndex = c->index; }
        _scrollCarry += d; const double steps = std::trunc(_scrollCarry); if (steps == 0) return; _scrollCarry -= steps;
        double top = (c->kind == kFader || c->kind == kLevelBox) && [self isDaw:c->index] ? _info.maxBoost : 0;
        *v = stepDb(*v, steps, top); }
    if (c->kind == kFader || c->kind == kLevelBox || c->kind == kSend) [self follow:c->index in:x];
    [self changeMix:x undoName:@"Change"];
}

- (void)typeValue:(Ctl)c {
    [_typing removeFromSuperview]; NSTextField* f = _typing = [[NSTextField alloc] initWithFrame:NSInsetRect(c.r, -6, -2)]; f.font = digits(12); f.alignment = NSTextAlignmentCenter;
    double* v = [self valueFor:c in:_mix]; f.stringValue = v && *v > -127 ? [NSString stringWithFormat:@"%.0f", *v] : @"";
    f.target = self; f.action = @selector(typed:); f.tag = c.index; [self addSubview:f]; [self.window makeFirstResponder:f];
}
- (void)typed:(NSTextField*)f {
    if (f != _typing) return; _typing = nil;                                  // its unit is gone, or it was replaced
    NSString* s = [f.stringValue stringByReplacingOccurrencesOfString:@"−" withString:@"-"]; ft::Mix x = _mix; Ctl c{kFader, int(f.tag), NSZeroRect}; double* v = [self valueFor:c in:x];
    if (v && s.length) { double top = [self isDaw:c.index] ? _info.maxBoost : 0; const double t = std::round(s.doubleValue);
        *v = [s.lowercaseString hasPrefix:@"-inf"] || [s isEqual:@"-"] || t < -75 ? ft::Mix::kOff : std::min(top, t); [self follow:c.index in:x]; [self changeMix:x undoName:@"Level"]; }
    [f removeFromSuperview];
}

@end
