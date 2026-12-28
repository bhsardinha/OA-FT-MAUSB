#import "SettingsView.h"
#include "Draw.h"
#include "Keys.h"
#include "../driver/State.h"
#include "../core/Unit.h"
#include <algorithm>
#include <cmath>
#include <vector>

using namespace ui;

// Choices drawn as segmented controls; every one is a value the driver takes as it is.
static const double kRates[] = {44100, 48000, 88200, 96000};
static const double kMargins[] = {0, 1.0, 1.5, 2.0, 3.0, 5.0};             // ms; 0 = the model's own margin
static const CGFloat kKeysTop = 520;                                       // the Buttons section, from the card's top: below both columns
static const CGFloat kChannelsHeight = 208;                                // the Channels section, units without a mixer
static const int kBuffer = 64;                                             // the round trip is shown at this buffer size

enum Choice { kSource, kRate, kMargin, kReport, kKnob, kKey, kClearKey, kChannel, kDepth };   // kKey: 0-7 the Multi button's steps, 8-12 the transport buttons
struct Seg { Choice kind; int index; NSRect r; };

static double numberIn(CFTypeRef d, CFStringRef k) {
    double x = 0; if (!d || CFGetTypeID(d) != CFDictionaryGetTypeID()) return 0;
    CFNumberRef v = CFNumberRef(CFDictionaryGetValue(CFDictionaryRef(d), k)); if (v && CFGetTypeID(v) == CFNumberGetTypeID()) CFNumberGetValue(v, kCFNumberDoubleType, &x); return x;
}

@implementation SettingsView {
    ft::Link* _link; uint32_t _unit; UnitInfo _info; MeterState _m;
    double _rate, _margin; bool _external; double _gaps, _clipped, _restarts, _corrections, _lateWrites, _lateReads;
    std::vector<Seg> _segs; NSString* _copied; ft::FrontPanel _front; ft::StreamMode _mode; int _alone; int _waiting; id _monitor; NSArray* _seen;      // _waiting: the key step to fill, -1 none
}

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }

- (void)showUnit:(uint32_t)unit info:(const UnitInfo&)info link:(ft::Link*)link { _link = link; _unit = unit; _info = info; _copied = nil; [self wait:-1]; _seen = nil; _segs.clear(); [self reload]; }
- (void)viewDidHide { [super viewDidHide]; [self wait:-1]; }

- (void)reload {
    if (!_link || !_unit) return;
    _rate = _link->rate(_unit); _external = _link->external(_unit);
    CFPropertyListRef s = _link->copy(_unit, ft::kSettingsSel); _margin = numberIn(s, CFSTR("marginMs"));
    ft::Settings set; if (s) ft::readPlist(CFDictionaryRef(s), set); _front = set.front; _mode = set.mode; _alone = set.alone;
    CFPropertyListRef d = _link->copy(_unit, ft::kDiagSel);
    _gaps = numberIn(d, CFSTR("gaps")); _clipped = numberIn(d, CFSTR("clipped")); _restarts = numberIn(d, CFSTR("restarts"));
    _corrections = numberIn(d, CFSTR("corrections")); _lateWrites = numberIn(d, CFSTR("lateWrites")); _lateReads = numberIn(d, CFSTR("lateReads"));
    NSArray* now = @[@(_unit), @(_rate), @(_external), s ? (__bridge id)s : NSNull.null, @[@(_gaps), @(_clipped), @(_restarts), @(_corrections), @(_lateWrites), @(_lateReads)]];
    if (s) CFRelease(s); if (d) CFRelease(d);
    if (![now isEqual:_seen]) { _seen = now; self.needsDisplay = YES; }     // read once a second, drawn only when something changed
}
- (void)setMeters:(const MeterState&)m { const bool changed = m.locked != _m.locked || m.external != _m.external || m.reachable != _m.reachable || m.power != _m.power; _m = m; if (changed) self.needsDisplay = YES; }

- (const ft::Model*)model {                                                // the row as the unit is connected now
    size_t n = 0; const ft::Model* t = ft::modelTable(n); static ft::Model row = t[0];
    for (size_t i = 0; i < n; i++) if (_info.model == t[i].id) { row = t[i].atSpeed(!_info.usb1); return &row; }
    return nullptr;
}
- (NSString*)connection { return _info.usb1 || _info.plain ? @"USB 1.1" : @"USB 2.0"; }
- (NSString*)power { return _m.power == int(ft::Unit::Power::Adapter) ? @"Adapter" : _m.power == int(ft::Unit::Power::Bus) ? @"USB" : _m.power == int(ft::Unit::Power::Restart) ? @"Adapter, started on USB" : nil; }

// What CoreAudio adds up for a round trip: each direction's fixed delay, safety margin and buffer (F0064, F0107).
- (double)roundTripMs {
    const ft::Model* m = [self model]; if (!m || _rate <= 0) return 0; const auto& l = m->latencyAt(uint32_t(_rate));
    const double margins = _margin > 0 ? 2 * _margin * _rate / 1000 : l.marginIn + l.marginOut;
    return 1000.0 * (l.input + l.output + margins + 2 * kBuffer) / _rate;
}
- (NSString*)marginText {                                                    // one figure when both directions have the same
    const ft::Model* m = [self model]; if (_margin > 0) return [NSString stringWithFormat:@"%.1f ms", _margin]; if (!m || _rate <= 0) return @"?";
    const auto& l = m->latencyAt(uint32_t(_rate)); const double in = 1000 * l.marginIn / _rate, out = 1000 * l.marginOut / _rate;
    return l.marginIn == l.marginOut ? [NSString stringWithFormat:@"%.1f ms", in] : [NSString stringWithFormat:@"in %.1f, out %.1f ms", in, out];
}

// ---- drawing

static NSString* msText(double ms) { return [NSString stringWithFormat:@"%.1f ms", ms]; }

- (void)segments:(NSArray<NSString*>*)titles kind:(Choice)k selected:(int)sel at:(NSPoint)p enabled:(bool)all upTo:(size_t)count {
    CGFloat x = p.x; std::vector<NSRect> rs;
    for (NSString* t in titles) { const CGFloat w = width(t, font(12, NSFontWeightSemibold)) + 18; rs.push_back(NSMakeRect(x, p.y, w, 26)); x += w; }
    box(NSInsetRect(NSUnionRect(rs.front(), rs.back()), -3, -3), kWell, kLine, 8);
    for (size_t i = 0; i < rs.size(); i++) {
        const bool s = int(i) == sel, on = all && i < count; if (s) fill(rs[i], on ? kRaised : kControl, 6);
        text(titles[i], rs[i], font(12, s ? NSFontWeightSemibold : NSFontWeightRegular), !on ? kEdge : s ? kText : kMuted);
        if (on) _segs.push_back({k, int(i), rs[i]});
    }
}

- (void)row:(NSString*)label y:(CGFloat)y x:(CGFloat)x { text(label, NSMakeRect(x, y, 124, 26), font(12), kMuted, 0); }
- (void)row:(NSString*)label value:(NSString*)v y:(CGFloat)y x:(CGFloat)x colour:(unsigned)c { [self row:label y:y x:x]; text(v, NSMakeRect(x + 130, y, 300, 26), digits(12), c, 0); }

- (void)drawRect:(NSRect)dirty {
    fill(self.bounds, kGround); _segs.clear(); if (!_unit) return;
    const NSRect card = NSMakeRect(20, 20, self.bounds.size.width - 40, self.bounds.size.height - 30); box(card, kPanel, kLine, 10);
    const CGFloat colW = (card.size.width - 3 * 24) / 2, lx = card.origin.x + 24, rx = lx + colW + 24, top = card.origin.y + 20;

    // clock
    CGFloat y = top; if (_info.plain) { [self drawChannelsAt:NSMakePoint(lx, y) width:colW]; y += kChannelsHeight; }
    section(@"Clock", NSMakeRect(lx, y, colW, 14)); y += 30;
    if (_info.plain) [self row:@"Source" value:_external ? @"S/PDIF" : @"Internal" y:y x:lx colour:kText];      // follows the S/PDIF input
    else { [self row:@"Source" y:y x:lx]; [self segments:@[@"Internal", @"S/PDIF"] kind:kSource selected:_external ? 1 : 0 at:NSMakePoint(lx + 133, y) enabled:true upTo:_info.spdifClock ? 2 : 1]; } y += 40;
    const bool locked = _m.locked && _m.reachable;
    [self row:@"Status" y:y x:lx]; fill(NSMakeRect(lx + 130, y + 9, 8, 8), locked ? kGreen : kAmber, 4);
    text(locked ? @"Locked" : _m.reachable ? @"Searching" : @"Not answering", NSMakeRect(lx + 146, y, 200, 26), font(12), locked ? kText : kAmber, 0); y += 40;
    int rsel = -1; for (int i = 0; i < 4; i++) if (std::fabs(_rate - kRates[i]) < 1) rsel = i;
    [self row:@"Sample rate" y:y x:lx]; [self segments:@[@"44.1", @"48", @"88.2", @"96"] kind:kRate selected:rsel at:NSMakePoint(lx + 133, y) enabled:!_external upTo:(_info.plain ? _mode.fits(96000) : _info.maxRate > 48000) ? 4 : 2];
    text(@"kHz", NSMakeRect(lx + 133 + [self segWidth:@[@"44.1", @"48", @"88.2", @"96"]] + 12, y, 40, 26), font(12), kMuted, 0); y += 60;

    // latency
    section(@"Latency", NSMakeRect(lx, y, colW, 14)); y += 30;
    int msel = 0; for (int i = 1; i < 6; i++) if (std::fabs(_margin - kMargins[i]) < 0.01) msel = i;
    NSMutableArray* mt = [NSMutableArray arrayWithObject:@"Default"]; for (int i = 1; i < 6; i++) [mt addObject:[NSString stringWithFormat:@"%.1f", kMargins[i]]];
    [self row:@"Safety margin" y:y x:lx]; [self segments:mt kind:kMargin selected:msel at:NSMakePoint(lx + 133, y) enabled:true upTo:6]; y += 40;
    [self row:@"Margin in use" value:[self marginText] y:y x:lx colour:kText]; y += 30;
    [self row:@"Round trip" value:[NSString stringWithFormat:@"%@ at %d samples", msText([self roundTripMs]), kBuffer] y:y x:lx colour:kText]; y += 60;

    // the C-series' own controls: the unit does the work, these are the tables it keeps
    const ft::Model* fm = [self model]; const int pairs = fm ? fm->knobPairs() : 0;
    if (pairs) {
        section(@"Master knob", NSMakeRect(lx, y, colW, 14)); y += 30; [self row:@"Controls" y:y x:lx]; CGFloat x = lx + 130;
        for (int p = 0; p < pairs; p++) { const NSRect r = NSMakeRect(x, y, 70, 26); [self toggle:[NSString stringWithFormat:@"Out %d/%d", 2 * p + 1, 2 * p + 2] rect:r on:_front.knob >> p & 1]; _segs.push_back({kKnob, p, r}); x += 76; }
        CGFloat ky = card.origin.y + kKeysTop; const CGFloat all = card.size.width - 48;
        section(@"Buttons", NSMakeRect(lx, ky, all, 14)); ky += 28;
        [self keys:@[@"1", @"2", @"3", @"4", @"5", @"6", @"7", @"8"] label:@"Multi" from:0 y:ky x:lx width:all]; ky += 56;
        if (fm->regTransportTable != ft::kNone) [self keys:@[@"Rewind", @"Forward", @"Stop", @"Play", @"Record"] label:@"Transport" from:8 y:ky x:lx width:all];
    }

    // unit
    y = top; section(@"Unit", NSMakeRect(rx, y, colW, 14)); y += 30;
    const ft::Model* m = [self model];
    [self row:@"Name in macOS" value:@(_info.name.c_str()) y:y x:rx colour:kText]; y += 30;
    [self row:@"Model" value:m ? @(m->name) : @(_info.model.c_str()) y:y x:rx colour:kText]; y += 30;
    [self row:@"Connection" value:[self connection] y:y x:rx colour:_info.usb1 && !_info.plain ? kAmber : kText]; y += 30;
    if (NSString* p = [self power]) { [self row:@"Power" value:p y:y x:rx colour:_m.power == int(ft::Unit::Power::Adapter) ? kText : kAmber]; y += 30; }
    [self row:@"Firmware" value:[NSString stringWithFormat:@"%x.%02x", int(_info.firmware) >> 8, int(_info.firmware) & 255] y:y x:rx colour:kText]; y += 60;

    // since connected
    section(@"Since connected", NSMakeRect(rx, y, colW, 14)); y += 30;
    auto count = [&](NSString* label, double v, bool bad) { [self row:label value:[NSString stringWithFormat:@"%.0f", v] y:y x:rx colour:v > 0 && bad ? kAmber : kText]; y += 30; };
    count(@"Dropouts", _gaps, true); count(@"Clipped samples", _clipped, true); count(@"Restarts", _restarts, true);
    count(@"Clock corrections", _corrections, false); count(@"Late writes", _lateWrites, true); count(@"Late reads", _lateReads, true);
    y += 10; NSRect b = NSMakeRect(rx + 130, y, 130, 26); fill(b, kControl, 6); stroke(b, kEdge, 6); text(_copied ?: @"Copy report", b, font(12, NSFontWeightMedium), kText);
    _segs.push_back({kReport, 0, b});
}

- (CGFloat)minimumHeight { const ft::Model* m = [self model]; if (_info.plain) return 420 + kChannelsHeight; return m && m->knobPairs() ? 30 + kKeysTop + 28 + (m->regTransportTable != ft::kNone ? 112 : 56) : 540; }

- (void)toggle:(NSString*)t rect:(NSRect)r on:(bool)on { [self toggle:t rect:r on:on fixed:false]; }
- (void)toggle:(NSString*)t rect:(NSRect)r on:(bool)on fixed:(bool)fixed { fill(r, fixed ? kRaised : on ? kGreen : kControl, 4); stroke(r, on && !fixed ? kGreen : kEdge, 4); text(t, r, font(11, NSFontWeightSemibold), fixed ? kText : on ? kWell : kMuted); }

// A row of key cells: its number or button above, the key inside, a cross to empty it. Click one, then press the keys.
- (void)keys:(NSArray<NSString*>*)titles label:(NSString*)label from:(int)first y:(CGFloat)y x:(CGFloat)x width:(CGFloat)w {
    [self row:label y:y + 16 x:x]; const CGFloat step = (w - 130 + 6) / 8;
    for (int i = 0; i < int(titles.count); i++) {
        const NSRect r = NSMakeRect(x + 130 + step * i, y + 16, step - 6, 28); const int k = first + i; const bool waiting = k == _waiting; NSString* name = keyName(*[self key:k]);
        text(titles[NSUInteger(i)], NSMakeRect(r.origin.x, y, r.size.width, 13), font(10), kMuted);
        fill(r, waiting ? kRaised : kControl, 5); stroke(r, waiting ? kAmber : kEdge, 5);
        const NSRect cross = NSMakeRect(NSMaxX(r) - 16, r.origin.y, 14, r.size.height);
        text(waiting ? @"Press keys" : name ?: @"·", name && !waiting ? NSMakeRect(r.origin.x + 4, r.origin.y, r.size.width - 20, r.size.height) : r, font(11, NSFontWeightMedium), waiting ? kAmber : name ? kText : kEdge);
        if (name && !waiting) { text(@"×", cross, font(12), kMuted); _segs.push_back({kClearKey, k, cross}); }
        _segs.push_back({kKey, k, r});
    }
}
- (ft::FrontPanel::Key*)key:(int)k { return k < ft::FrontPanel::kSteps ? &_front.multi[k] : &_front.transport[k - ft::FrontPanel::kSteps]; }

// While a step waits, every key press in the panel is its key, menu shortcuts and Esc included; a click anywhere ends the wait.
- (void)wait:(int)k {
    _waiting = k; self.needsDisplay = YES; __weak SettingsView* w = self;
    if (k >= 0 && !_monitor) _monitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent*(NSEvent* e) { return [w takeKey:e] ? nil : e; }];
    if (k < 0 && _monitor) { [NSEvent removeMonitor:_monitor]; _monitor = nil; }
}
- (BOOL)takeKey:(NSEvent*)e {
    if (_waiting < 0) return NO; const auto k = keyFrom(e); if (!k.code) return YES;
    *[self key:_waiting] = k; [self wait:-1]; [self pushFront]; return YES;
}
- (void)pushFront { ft::Settings s; s.marginMs = _margin; s.front = _front; s.mode = _mode; s.alone = _alone; CFDictionaryRef d = ft::copyPlist(s); _link->set(_unit, ft::kSettingsSel, d); CFRelease(d); [self reload]; }

// The channels of a unit without a mixer, by M-Audio's rules: one is always on; the fourth stream turns 24-bit into 16-bit, USB 1.1 carries no more.
- (std::vector<bool>)channels { return {_mode.in[0] && _alone != 2, _mode.in[0] && _alone != 1, _mode.in[1], _mode.out[0], _mode.out[1]}; }
- (void)channel:(int)i {
    auto on = [self channels]; on[size_t(i)] = !on[size_t(i)]; if (std::count(on.begin(), on.end(), true) == 0) return;
    _mode.in[0] = on[0] || on[1]; _alone = on[0] == on[1] ? 0 : on[0] ? 1 : 2; _mode.in[1] = on[2]; _mode.out[0] = on[3]; _mode.out[1] = on[4];
    if (!_mode.fits(44100)) _mode.deep = false; [self pushFront];
}
- (void)drawChannelsAt:(NSPoint)p width:(CGFloat)w {
    static NSString* const names[] = {@"In 1", @"In 2", @"S/PDIF in", @"Out 1/2", @"Out 3/4"}; const auto on = [self channels]; const bool last = std::count(on.begin(), on.end(), true) == 1; CGFloat y = p.y;
    section(@"Channels", NSMakeRect(p.x, y, w, 14)); y += 30; [self row:@"Inputs" y:y x:p.x]; [self row:@"Outputs" y:y + 36 x:p.x];
    for (int i = 0; i < 5; i++) { const NSRect r = NSMakeRect(p.x + 130 + 80 * (i < 3 ? i : i - 3), y + (i < 3 ? 0 : 36), 74, 26); const bool fixed = last && on[size_t(i)];
        [self toggle:names[i] rect:r on:on[size_t(i)] fixed:fixed]; if (!fixed) _segs.push_back({kChannel, i, r}); }
    y += 78; ft::StreamMode deep = _mode; deep.deep = true;
    [self row:@"Sample depth" y:y x:p.x]; [self segments:@[@"16-bit", @"24-bit"] kind:kDepth selected:_mode.deep ? 1 : 0 at:NSMakePoint(p.x + 133, y) enabled:true upTo:deep.fits(44100) ? 2 : 1]; y += 40;
    [self row:@"Highest rate" value:_mode.fits(96000) ? @"96 kHz" : @"48 kHz" y:y x:p.x colour:kText];
}

// A pair taken off the knob plays at full level: ask first, it is loud.
- (void)knob:(int)p {
    if (!(_front.knob >> p & 1)) { _front.knob |= uint8_t(1 << p); [self pushFront]; return; }
    NSAlert* a = [NSAlert new]; a.alertStyle = NSAlertStyleWarning; a.messageText = [NSString stringWithFormat:@"Out %d/%d will play at full level.", 2 * p + 1, 2 * p + 2];
    [a addButtonWithTitle:@"Cancel"]; [a addButtonWithTitle:@"Take off the knob"]; __weak SettingsView* w = self; const uint32_t unit = _unit;
    [a beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse r) { SettingsView* v = w; if (r == NSAlertSecondButtonReturn && v && v->_unit == unit) { v->_front.knob &= uint8_t(~(1 << p)); [v pushFront]; } }];
}

- (CGFloat)segWidth:(NSArray<NSString*>*)titles { CGFloat w = 0; for (NSString* t in titles) w += width(t, font(12, NSFontWeightSemibold)) + 18; return w; }

// ---- clicks

- (NSString*)report {
    const ft::Model* m = [self model]; NSMutableString* r = [NSMutableString string];
    [r appendFormat:@"OpenAudio FT MAUSB\n%@ (%s), firmware %x.%02x\n", m ? @(m->name) : @"?", _info.model.c_str(), int(_info.firmware) >> 8, int(_info.firmware) & 255];
    [r appendFormat:@"Connection %@%@\n", [self connection], [self power] ? [@", power: " stringByAppendingString:[self power]] : @""];
    if (_info.plain) { const auto on = [self channels]; [r appendFormat:@"Inputs%s%s%s, outputs%s%s, %d-bit\n", on[0] ? " 1" : "", on[1] ? " 2" : "", on[2] ? " S/PDIF" : "", on[3] ? " 1/2" : "", on[4] ? " 3/4" : "", _mode.deep ? 24 : 16]; }
    [r appendFormat:@"Rate %.0f Hz, clock %@, %@\n", _rate, _external ? @"S/PDIF" : @"internal", _m.locked ? @"locked" : @"not locked"];
    [r appendFormat:@"Safety margin %@%@, round trip at %d samples %.2f ms\n", [self marginText], _margin > 0 ? @"" : @" (model default)", kBuffer, [self roundTripMs]];
    [r appendFormat:@"Dropouts %.0f, clipped %.0f, restarts %.0f, corrections %.0f, late writes %.0f, late reads %.0f\n", _gaps, _clipped, _restarts, _corrections, _lateWrites, _lateReads];
    return r;
}

- (void)mouseDown:(NSEvent*)ev {
    const NSPoint p = [self convertPoint:ev.locationInWindow fromView:nil]; const int was = _waiting; [self wait:-1];
    for (auto& s : _segs) {
        if (!NSPointInRect(p, s.r)) continue;
        switch (s.kind) {
        case kKnob: [self knob:s.index]; return;
        case kChannel: [self channel:s.index]; return;
        case kDepth: _mode.deep = s.index == 1; [self pushFront]; return;
        case kKey: if (s.index != was) [self wait:s.index]; return;
        case kClearKey: *[self key:s.index] = {0, 0}; [self pushFront]; return;
        case kSource: _link->setExternal(_unit, s.index == 1); break;
        case kRate: _link->setRate(_unit, kRates[s.index]); break;
        case kMargin: {
            const void* k[] = {CFSTR("marginMs")}; const double ms = kMargins[s.index]; CFNumberRef n = CFNumberCreate(nullptr, kCFNumberDoubleType, &ms);
            const void* v[] = {n}; CFDictionaryRef d = CFDictionaryCreate(nullptr, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
            _link->set(_unit, ft::kSettingsSel, d); CFRelease(d); CFRelease(n); break; }
        case kReport: {
            [NSPasteboard.generalPasteboard clearContents]; [NSPasteboard.generalPasteboard setString:[self report] forType:NSPasteboardTypeString];
            _copied = @"Copied"; __weak SettingsView* w = self;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ SettingsView* s2 = w; if (s2) { s2->_copied = nil; s2.needsDisplay = YES; } });
            break; }
        }
        [self reload]; return;
    }
}

@end
