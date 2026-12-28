// Drawing helpers for the panel: the colours of the approved design (docs/re/notes/R22-panel-study.md) and the few shapes it uses.
// All views are flipped (y grows downwards).
#pragma once
#import <AppKit/AppKit.h>
#include "../core/Mix.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <utility>

namespace ui {

inline bool& deskLook() { static bool on = std::getenv("FT_LOOK") && !std::strcmp(std::getenv("FT_LOOK"), "desk"); return on; }   // the desk look (Desk.h): View > Desk Look, --look desk, or FT_LOOK=desk for the checks
// The palette of the desk look: the same names in warmer greys and the green of the original's rings. Bit 24 set: a colour to be left alone.
inline unsigned deskColour(unsigned v) {
    switch (v) { case 0x16181b: return 0x141516; case 0x1b1e22: return 0x3a3c3e; case 0x1d2024: return 0x3b3d3f; case 0x21252a: return 0x343638; case 0x121417: return 0x0c0d0e; case 0x24282d: return 0x4a4d50; case 0x2b3036: return 0x55585b;
                 case 0x2a2e34: return 0x0a0b0c; case 0x363b42: return 0x0a0b0c; case 0x3a4048: return 0x1b1c1e; case 0x9aa1a9: return 0xa9acaf; case 0x5fd36a: return 0x4fd326; case 0x7fb4ff: return 0x7ee65a; default: return v & 0xffffff; }
}
// Colours are made once (main thread only, like all drawing here).
inline NSColor* rgb(unsigned v, CGFloat a = 1) {
    v = deskLook() ? deskColour(v) : v & 0xffffff;
    static std::map<std::pair<unsigned, int>, NSColor*> made; const int k = int(std::lround(a * 1000)); NSColor* __strong& c = made[{v, k}];
    if (!c) c = [NSColor colorWithSRGBRed:((v >> 16) & 255) / 255.0 green:((v >> 8) & 255) / 255.0 blue:(v & 255) / 255.0 alpha:k / 1000.0]; return c;
}
enum : unsigned { kGround = 0x16181b, kHeader = 0x1b1e22, kPanel = 0x1d2024, kStrip = 0x21252a, kWell = 0x121417, kControl = 0x24282d,
                  kRaised = 0x2b3036, kLine = 0x2a2e34, kEdge = 0x363b42, kRule = 0x3a4048, kText = 0xe6e8eb, kMuted = 0x9aa1a9,
                  kGreen = 0x5fd36a, kGreenDark = 0x3fae4c, kAmber = 0xf0b43c, kRed = 0xff5a52, kBlue = 0x7fb4ff, kMuteColour = 0xff8a5c, kSoloColour = 0xf0d04c,
                  kBlack = 0x0b0c0e };

inline NSFont* font(CGFloat size, NSFontWeight w = NSFontWeightRegular) { return [NSFont systemFontOfSize:size weight:w]; }
inline NSFont* digits(CGFloat size, NSFontWeight w = NSFontWeightRegular) { return [NSFont monospacedDigitSystemFontOfSize:size weight:w]; }

namespace desk { inline void plate(NSRect, CGFloat, unsigned, unsigned); inline void recess(NSRect, unsigned, CGFloat); inline void shade(NSRect, unsigned, unsigned, CGFloat); inline void paint(NSRect, unsigned, CGFloat, CGFloat); }
inline void fill(NSRect r, unsigned c, CGFloat radius = 0, CGFloat alpha = 1) {
    if (deskLook() && radius > 0 && alpha == 1 && (c == 0x24282d || c == 0x2b3036)) { desk::shade(r, c == 0x24282d ? 0x5f6265 : 0x7a7d80, c == 0x24282d ? 0x35373a : 0x45484b, radius); desk::paint(NSMakeRect(r.origin.x + radius, r.origin.y + 1, r.size.width - 2 * radius, 1), 0xffffff, 0.22, 0); return; }   // a raised key
    [rgb(c, alpha) setFill]; if (radius > 0) [[NSBezierPath bezierPathWithRoundedRect:r xRadius:radius yRadius:radius] fill]; else NSRectFillUsingOperation(r, NSCompositingOperationSourceOver);
}
inline void stroke(NSRect r, unsigned c, CGFloat radius = 0) {
    [rgb(c) setStroke]; NSBezierPath* p = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(r, 0.5, 0.5) xRadius:radius yRadius:radius]; p.lineWidth = 1; [p stroke];
}
inline void box(NSRect r, unsigned bg, unsigned edge, CGFloat radius) {
    if (deskLook() && bg == 0x1d2024) { desk::plate(r, 5, 0x47494b, 0x343638); return; } if (deskLook() && bg == 0x121417) { desk::recess(r, 0x0c0d0e, std::min<CGFloat>(radius, 5)); return; }
    fill(r, bg, radius); stroke(r, edge, radius); }

// Text in a rect: align 0 left, 1 centre, 2 right; vertically centred.
inline NSSize text(NSString* s, NSRect r, NSFont* f, unsigned c, int align = 1, CGFloat kern = 0) {
    NSMutableParagraphStyle* p = [NSMutableParagraphStyle new]; p.alignment = align == 0 ? NSTextAlignmentLeft : align == 1 ? NSTextAlignmentCenter : NSTextAlignmentRight;
    p.lineBreakMode = NSLineBreakByTruncatingTail;
    NSDictionary* a = @{NSFontAttributeName: f, NSForegroundColorAttributeName: rgb(c), NSParagraphStyleAttributeName: p, NSKernAttributeName: @(kern)};
    NSSize z = [s sizeWithAttributes:a]; NSRect t = r; t.origin.y = r.origin.y + (r.size.height - z.height) / 2; t.size.height = z.height;
    [s drawInRect:t withAttributes:a]; return z;
}
inline CGFloat width(NSString* s, NSFont* f) { return [s sizeWithAttributes:@{NSFontAttributeName: f}].width; }

// ──── SECTION LABEL ────: every section label of the panel (owner's decision, 2026-12-21).
inline void section(NSString* title, NSRect r) {
    NSString* t = title.uppercaseString; NSFont* f = font(11, NSFontWeightSemibold); const CGFloat w = width(t, f) + t.length * 0.9, mid = NSMidY(r);
    text(t, r, f, kMuted, 1, 0.9);
    const CGFloat gap = 10, half = w / 2 + gap;
    fill(NSMakeRect(r.origin.x, std::round(mid), std::max<CGFloat>(0, r.size.width / 2 - half), 1), kRule);
    fill(NSMakeRect(NSMidX(r) + half, std::round(mid), std::max<CGFloat>(0, r.size.width / 2 - half), 1), kRule);
}

// A knob: dark cap, a 270-degree track, and the value as an arc from `from` to `to` (degrees, 0 = up, clockwise; -135 to 135).
inline void arc(NSPoint c, CGFloat r, CGFloat a0, CGFloat a1, unsigned colour, CGFloat w) {
    if (std::fabs(a1 - a0) < 1) a1 = a0 + 1; if (a1 < a0) std::swap(a0, a1);
    NSBezierPath* p = [NSBezierPath bezierPath]; const int n = std::max(2, int((a1 - a0) / 6));
    for (int i = 0; i <= n; i++) { CGFloat a = (a0 + (a1 - a0) * i / n) * M_PI / 180; NSPoint q = NSMakePoint(c.x + r * std::sin(a), c.y - r * std::cos(a)); if (i) [p lineToPoint:q]; else [p moveToPoint:q]; }
    p.lineWidth = w; p.lineCapStyle = NSLineCapStyleRound; [rgb(colour) setStroke]; [p stroke];
}
inline void knob(NSPoint c, CGFloat r, CGFloat from, CGFloat to, unsigned colour, bool enabled = true) {
    fill(NSMakeRect(c.x - r + 2, c.y - r + 2, 2 * r - 4, 2 * r - 4), kRaised, r - 2);
    arc(c, r + 1, -135, 135, kEdge, 3);
    if (enabled) arc(c, r + 1, from, to, colour, 3);
}

// ---- fader law: M-Audio's (F0098): 0 dB at the top of the normal range, -20 dB at 0.375, -75 dB near the bottom; above 0 dB (Mac
// channels, our boost) a linear extension. The bottom kOffZone of every fader and dB pot is -inf: no sound at all (the unit
// gets 0x8000, USB audio's silence, F0051), one step below -75 dB.

inline const double kOffZone = 0.05;
inline double posOf(double db) {
    if (db <= -127) return 0; db = std::max(-75.0, db);
    if (db >= -20) return 0.375 + (db + 20) / 20 * 0.625; return kOffZone + (0.375 - kOffZone) * (db + 75) / 55;
}
inline double dbOf(double p) {
    if (p < kOffZone) return ft::Mix::kOff; if (p >= 0.375) return -20 + (p - 0.375) / 0.625 * 20; return (p - kOffZone) / (0.375 - kOffZone) * 55 - 75;
}
inline double whole(double db) { return db <= -127 ? db : std::round(db); }   // every level the panel sets is a whole dB; off stays off

// Where a level sits on a fader drawn in r: the one scale for the cap's middle line, the marks, the 0 dB line and the mouse. The top of the
// normal range (0 dB) is always at the same height, with or without the boost above it, so neighbouring faders line up.
struct FaderScale {
    static constexpr CGFloat kHalf = 16, kBoost = 28;            // half a cap; the +12 dB above 0
    NSRect r; explicit FaderScale(NSRect x) : r(x) {}
    CGFloat travel() const { return r.size.height - 2 * kHalf - kBoost; }    // 0 dB down to -inf
    CGFloat y(double db) const { const CGFloat zero = r.origin.y + kHalf + kBoost; return std::round(db > 0 ? zero - kBoost * std::min(1.0, db / 12) : zero + travel() * (1 - posOf(db))); }
};

// A drag of dy points on a fader whose 0..0 dB travel is `range` points, with a boost band of `boostPx` points above 0 dB
// worth +12 dB (Mac channels; maxBoost 0 = none). Starts from the level at the press; lands on a whole dB.
inline double dragDb(double start, double dy, double range, double boostPx, double maxBoost) {
    const double pos = (start > 0 ? 1 + start / 12 * (boostPx / range) : posOf(start)) + dy / range;
    return whole(pos > 1 ? (maxBoost > 0 ? std::min(maxBoost, (pos - 1) * range / boostPx * 12) : 0) : dbOf(std::max(0.0, pos)));
}
// Whole-dB steps (scroll, keys): one step below -75 dB is -inf, one above -inf is -75 dB.
inline double stepDb(double v, double steps, double top) {
    const double nv = whole(v <= -127 ? -76 : v) + steps; return nv < -75 ? ft::Mix::kOff : std::min(top, nv);
}

// dB helpers shared by meters and readouts.
inline double toDb(double linear) { return linear > 0 ? 20 * std::log10(linear) : -200; }
inline NSString* dbText(double db, bool plus = true, int places = 0) {    // levels in whole dB; places = 1 for measurements
    if (db <= -127) return @"−∞"; const double k = places ? 10 : 1, r = std::round(db * k) / k;
    NSString* s = [NSString stringWithFormat:@"%.*f", places, std::fabs(r)];
    return r < 0 ? [@"−" stringByAppendingString:s] : plus && r > 0 ? [@"+" stringByAppendingString:s] : s;
}

} // namespace ui

#include "Desk.h"
