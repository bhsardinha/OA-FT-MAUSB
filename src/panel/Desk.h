// The parts of the "desk" look (a trial, owner 2026-12-24): plates, grooves, knobs, faders, LED meters and buttons drawn like hardware. Our own drawings: the
// arrangement follows M-Audio's panel, no picture of theirs is used. Anything with a soft shadow is painted once into a picture and stamped after that; what
// changes with the mouse (arcs, pointers) is plain strokes. Flipped coordinates, as in Draw.h, which includes this file.
#pragma once

namespace ui { namespace desk {

inline NSColor* raw(unsigned v, CGFloat a = 1) { return rgb(v | 0x1000000u, a); }           // a colour the palette of the look does not touch
inline unsigned mixed(unsigned a, unsigned b, double t) { unsigned r = 0; for (int s : {16, 8, 0}) r |= unsigned(std::lround(((a >> s) & 255) * (1 - t) + ((b >> s) & 255) * t)) << s; return r; }
inline void paint(NSRect r, unsigned c, CGFloat a = 1, CGFloat radius = 0) { [raw(c, a) setFill]; if (radius > 0) [[NSBezierPath bezierPathWithRoundedRect:r xRadius:radius yRadius:radius] fill]; else NSRectFillUsingOperation(r, NSCompositingOperationSourceOver); }
inline void line(NSRect r, unsigned c, CGFloat a, CGFloat radius) { [raw(c, a) setStroke]; NSBezierPath* p = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(r, 0.5, 0.5) xRadius:radius yRadius:radius]; p.lineWidth = 1; [p stroke]; }
inline void shade(NSBezierPath* p, unsigned top, unsigned bottom, CGFloat angle = 90) { [[[NSGradient alloc] initWithStartingColor:raw(top) endingColor:raw(bottom)] drawInBezierPath:p angle:angle]; }
inline void shade(NSRect r, unsigned top, unsigned bottom, CGFloat radius = 0) { shade([NSBezierPath bezierPathWithRoundedRect:r xRadius:radius yRadius:radius], top, bottom); }
inline NSBezierPath* disc(NSPoint c, CGFloat r) { return [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(c.x - r, c.y - r, 2 * r, 2 * r)]; }
inline void stamp(NSImage* i, CGFloat x, CGFloat y, CGFloat alpha = 1) { [i drawInRect:NSMakeRect(x, y, i.size.width, i.size.height) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:alpha respectFlipped:YES hints:nil]; }
inline CGFloat& onceScale() { static CGFloat k = 1; return k; }
// A part drawn once, for both screen scales, into bitmaps of ours. Not [NSImage imageWithSize:flipped:drawingHandler:]: a shadow's direction follows the context's own
// axes, and on 10.13 those of its context point the other way, so the shadows fell upwards (seen on the build PC, 2026-12-24).
inline NSImage* once(NSString* key, NSSize s, void (^draw)(void)) {
    static NSMutableDictionary<NSString*, NSImage*>* made; if (!made) made = [NSMutableDictionary dictionary]; NSImage* i = made[key]; if (i) return i;
    s = NSMakeSize(std::ceil(s.width), std::ceil(s.height)); i = [[NSImage alloc] initWithSize:s]; CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    for (int k = 1; k <= 2; k++) {
        CGContextRef c = CGBitmapContextCreate(nullptr, size_t(s.width) * size_t(k), size_t(s.height) * size_t(k), 8, 0, space, uint32_t(kCGImageAlphaPremultipliedLast)); if (!c) continue;
        CGContextTranslateCTM(c, 0, s.height * k); CGContextScaleCTM(c, k, -k); onceScale() = k;
        [NSGraphicsContext saveGraphicsState]; NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:c flipped:YES]; draw(); [NSGraphicsContext restoreGraphicsState];
        CGImageRef g = CGBitmapContextCreateImage(c); NSBitmapImageRep* b = [[NSBitmapImageRep alloc] initWithCGImage:g]; b.size = s; [i addRepresentation:b]; CGImageRelease(g); CGContextRelease(c);
    }
    CGColorSpaceRelease(space); return made[key] = i;
}
// Only inside once(): the offset and the blur are in the bitmap's pixels, y upwards, whatever the drawing's own scale and direction.
inline void withShadow(CGFloat dy, CGFloat blur, CGFloat alpha, void (^draw)(void)) {
    CGContextRef c = NSGraphicsContext.currentContext.CGContext; const CGFloat k = onceScale();
    CGContextSaveGState(c); CGContextSetShadowWithColor(c, CGSizeMake(0, -dy * k), blur * k, raw(0, alpha).CGColor); draw(); CGContextRestoreGState(c);
}

// ---- surfaces

// Fine horizontal brushing, one small tile for every plate.
inline NSColor* grain() {
    static NSColor* c; if (c) return c; const int n = 160; NSBitmapImageRep* b = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:n pixelsHigh:n bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:4 * n bitsPerPixel:32];
    unsigned seed = 7; auto rnd = [&] { seed = seed * 1103515245u + 12345u; return double((seed >> 16) & 0x7fff) / 0x7fff; };
    for (int y = 0; y < n; y++) { const double row = rnd(); double run = rnd(); for (int x = 0; x < n; x++) { if (rnd() < 0.08) run = rnd(); const double v = 0.45 * row + 0.4 * run + 0.15 * rnd() - 0.5; unsigned char* p = b.bitmapData + 4 * (y * n + x); const int a = int(std::fabs(v) * 26), w = v > 0 ? a : 0; p[0] = p[1] = p[2] = (unsigned char)(w); p[3] = (unsigned char)(a); } }
    NSImage* i = [[NSImage alloc] initWithSize:NSMakeSize(n, n)]; [i addRepresentation:b]; return c = [NSColor colorWithPatternImage:i];
}
inline void plate(NSRect r, CGFloat radius = 4, unsigned top = 0x47494b, unsigned bottom = 0x343638) {
    NSBezierPath* p = [NSBezierPath bezierPathWithRoundedRect:r xRadius:radius yRadius:radius]; shade(p, top, bottom); [grain() setFill]; [p fill];
    line(NSInsetRect(r, 1, 1), 0xffffff, 0.09, radius - 1); paint(NSMakeRect(r.origin.x + radius, r.origin.y + 1, r.size.width - 2 * radius, 1), 0xffffff, 0.13); line(r, 0x050505, 1, radius);
}
inline void groove(CGFloat x, CGFloat y0, CGFloat y1, CGFloat strength = 1) { paint(NSMakeRect(x, y0, 1, y1 - y0), 0, 0.6 * strength); paint(NSMakeRect(x + 1, y0, 1, y1 - y0), 0xffffff, 0.10 * strength); }
inline void ledge(CGFloat x0, CGFloat x1, CGFloat y) { paint(NSMakeRect(x0, y, x1 - x0, 1), 0, 0.6); paint(NSMakeRect(x0, y + 1, x1 - x0, 1), 0xffffff, 0.10); }
inline void pillar(CGFloat cx, CGFloat y0, CGFloat y1) {                              // the dark bar between two sections of the desk
    const NSRect r = NSMakeRect(std::round(cx) - 4, y0, 8, y1 - y0); paint(NSOffsetRect(r, 1, 1), 0xffffff, 0.12, 4); shade([NSBezierPath bezierPathWithRoundedRect:r xRadius:4 yRadius:4], 0x08090a, 0x26282a, 0); line(r, 0, 0.9, 4);
}
inline void recess(NSRect r, unsigned bg = 0x0c0d0e, CGFloat radius = 3) {            // a window sunk into the plate: shadow inside at the top, light on the lower lip
    paint(NSOffsetRect(r, 0, 1), 0xffffff, 0.14, radius); paint(r, bg, 1, radius); const CGFloat a[] = {0.75, 0.42, 0.2, 0.08};
    [NSGraphicsContext saveGraphicsState]; [[NSBezierPath bezierPathWithRoundedRect:r xRadius:radius yRadius:radius] addClip];      // the shadow keeps to the rounded shape
    for (int k = 0; k < 4; k++) paint(NSMakeRect(r.origin.x, r.origin.y + k, r.size.width, 1), 0, a[k]); [NSGraphicsContext restoreGraphicsState]; line(r, 0, 0.9, radius);
}
inline void titleBar(NSRect r, NSString* t) { shade(r, 0x5d5f61, 0x4a4c4e, 2); line(r, 0x101112, 1, 2); paint(NSMakeRect(r.origin.x + 1, r.origin.y + 1, r.size.width - 2, 1), 0xffffff, 0.16); text(t.uppercaseString, NSOffsetRect(r, 0, 1), font(10, NSFontWeightSemibold), 0x1000000, 1, 0.8); text(t.uppercaseString, r, font(10, NSFontWeightSemibold), 0x1e2e4e6, 1, 0.8); }
inline void engraved(NSString* t, NSRect r, NSFont* f, unsigned c = 0x1d4d6d8, int align = 1, CGFloat kern = 0) { text(t, NSOffsetRect(r, 0, -1), f, 0x1000000, align, kern); text(t, r, f, c, align, kern); }

// ---- LED meters: the unlit segments belong to the still picture, the lit ones are MeterView's picture. `up`: y grows upwards (MeterView).
inline void leds(NSRect r, bool on, bool up) {
    const int n = int(r.size.height / 3);
    for (int k = 0; k < n; k++) {
        const double f = (k + 0.5) / n; const unsigned c = f > 0.9 ? (on ? 0xff3b24 : 0x431410) : f > 0.7 ? (on ? 0xffb91c : 0x43300a) : (on ? 0x38d321 : 0x0f3409);
        const NSRect s = NSMakeRect(r.origin.x, up ? r.origin.y + 3 * k : NSMaxY(r) - 3 * k - 2, r.size.width, 2); paint(s, c); if (on) paint(NSInsetRect(s, r.size.width * 0.28, 0), 0xffffff, 0.28);
    }
}
inline void ledsAcross(NSRect r, bool on) {
    const int n = int(r.size.width / 3);
    for (int k = 0; k < n; k++) { const double f = (k + 0.5) / n; const unsigned c = f > 0.9 ? (on ? 0xff3b24 : 0x431410) : f > 0.7 ? (on ? 0xffb91c : 0x43300a) : (on ? 0x38d321 : 0x0f3409); const NSRect s = NSMakeRect(r.origin.x + 3 * k, r.origin.y, 2, r.size.height); paint(s, c); if (on) paint(NSInsetRect(s, 0, r.size.height * 0.28), 0xffffff, 0.28); }
}
inline void meterWell(NSRect r) { recess(NSInsetRect(r, -3, -3), 0x060707, 3); leds(r, false, false); paint(NSMakeRect(r.origin.x, r.origin.y, r.size.width * 0.4, r.size.height), 0xffffff, 0.035); }

// ---- knobs. `from` to `to`: the lit part of the ring, in degrees (0 = up); `at`: where the pointer stands.
inline void ring(NSPoint c, CGFloat r, CGFloat a0, CGFloat a1, unsigned colour, CGFloat w, CGFloat alpha) {
    if (a1 < a0) std::swap(a0, a1); NSBezierPath* p = [NSBezierPath bezierPath]; const int n = std::max(2, int((a1 - a0) / 6));
    for (int i = 0; i <= n; i++) { const CGFloat a = (a0 + (a1 - a0) * i / n) * M_PI / 180; const NSPoint q = NSMakePoint(c.x + r * std::sin(a), c.y - r * std::cos(a)); if (i) [p lineToPoint:q]; else [p moveToPoint:q]; }
    p.lineWidth = w; p.lineCapStyle = NSLineCapStyleButt; [raw(colour, alpha) setStroke]; [p stroke];
}
inline void knob(NSPoint c, CGFloat r, CGFloat from, CGFloat to, CGFloat at, bool on) {
    const CGFloat pad = 12, w = 2 * (r + pad), z = r + pad;
    stamp(once([NSString stringWithFormat:@"base%.0f", r], NSMakeSize(w, w), ^{                                                  // the collar in the plate
        const NSPoint o = NSMakePoint(z, z); [raw(0xffffff, 0.13) setFill]; [disc(NSMakePoint(z, z + 1.2), r + 6) fill]; shade(disc(o, r + 6), 0x0b0c0d, 0x292b2d);
        [raw(0, 0.9) setStroke]; NSBezierPath* e = disc(o, r + 5.5); e.lineWidth = 1; [e stroke]; ring(o, r + 3.2, -135, 135, 0x000000, 3.4, 0.85); }), c.x - z, c.y - z);
    if (on) { if (std::fabs(to - from) < 4) { from = at - 3; to = at + 3; } ring(c, r + 3.2, from, to, 0x58ff24, 6.5, 0.16); ring(c, r + 3.2, from, to, 0x4fe31f, 2.8, 1); ring(c, r + 3.2, from, to, 0xc9ffb0, 1, 0.75); }
    stamp(once([NSString stringWithFormat:@"cap%.0f", r], NSMakeSize(w, w), ^{
        const NSPoint o = NSMakePoint(z, z); withShadow(r * 0.28, r * 0.42, 0.95, ^{ [raw(0x161718) setFill]; [disc(o, r) fill]; });
        shade(disc(o, r), 0x7b7e81, 0x17181a);                                                                                     // the skirt, lit from above
        for (int k = 0; k < 40; k++) { const CGFloat a = k * M_PI / 20, x = std::sin(a), y = -std::cos(a); NSBezierPath* p = [NSBezierPath bezierPath]; [p moveToPoint:NSMakePoint(z + x * r * 0.84, z + y * r * 0.84)]; [p lineToPoint:NSMakePoint(z + x * (r - 0.6), z + y * (r - 0.6))]; p.lineWidth = 0.8; [raw(0, 0.38) setStroke]; [p stroke]; }
        [raw(0, 0.55) setFill]; [disc(NSMakePoint(z, z + 0.6), r * 0.82) fill]; shade(disc(o, r * 0.78), 0x5c5f62, 0x26282a);        // the top face
        [[[NSGradient alloc] initWithStartingColor:raw(0xffffff, 0.22) endingColor:raw(0xffffff, 0)] drawInBezierPath:disc(o, r * 0.78) relativeCenterPosition:NSMakePoint(-0.25, -0.75)];
        [raw(0xffffff, 0.2) setStroke]; NSBezierPath* e = disc(o, r * 0.76); e.lineWidth = 0.7; [e stroke]; }), c.x - z, c.y - z);
    const CGFloat a = at * M_PI / 180, x = std::sin(a), y = -std::cos(a); NSBezierPath* p = [NSBezierPath bezierPath]; [p moveToPoint:NSMakePoint(c.x + x * r * 0.3, c.y + y * r * 0.3)]; [p lineToPoint:NSMakePoint(c.x + x * r * 0.92, c.y + y * r * 0.92)];
    p.lineCapStyle = NSLineCapStyleRound; p.lineWidth = 3.4; [raw(0, 0.6) setStroke]; [p stroke]; p.lineWidth = 1.8; [raw(on ? 0xf4f6f2 : 0x9a9c9e) setStroke]; [p stroke];
}

// ---- faders: a slot, the printed scale and a tall cap; the white line across the cap is the value (FaderScale, as in the flat look).
inline void faderScale(NSRect r, bool boost, CGFloat labels) {
    const FaderScale s(r); const CGFloat cx = std::round(NSMidX(r)), zero = s.y(0), top = boost ? s.y(12) : zero, bottom = s.y(ft::Mix::kOff);
    auto mark = [&](double db, NSString* t, unsigned c) { const CGFloat y = s.y(db); for (CGFloat k : {cx - 14, cx + 7}) { paint(NSMakeRect(k, y, 7, 1), 0x0a0b0c, 0.9); paint(NSMakeRect(k, y + 1, 7, 1), 0xffffff, 0.13); } text(t, NSMakeRect(cx + 9, y - 6, labels, 12), digits(8, NSFontWeightMedium), c, 2); };
    if (boost) for (double t : {12.0, 6.0}) mark(t, [NSString stringWithFormat:@"+%.0f", t], 0x1d9a13a);
    for (double t : {0.0, -5.0, -10.0, -20.0, -40.0, -70.0}) mark(t, t < 0 ? [NSString stringWithFormat:@"−%.0f", -t] : @"0", 0x1a4a7aa); mark(ft::Mix::kOff, @"∞", 0x1a4a7aa);
    const NSRect slot = NSMakeRect(cx - 3, top - 8, 6, bottom - top + 16); recess(slot, 0x050506, 3); paint(NSMakeRect(cx, slot.origin.y + 4, 1, slot.size.height - 8), 0xffffff, 0.06);
}
inline void faderCap(NSRect r, double db, bool held) {
    const CGFloat w = 24, h = 42, pad = 12; const CGFloat cx = std::round(NSMidX(r)), y = FaderScale(r).y(db);
    stamp(once(held ? @"fader1" : @"fader0", NSMakeSize(w + 2 * pad, h + 2 * pad), ^{
        const NSRect c = NSMakeRect(pad, pad, w, h); const double k = held ? 0.16 : 0; auto t = [&](unsigned v) { return mixed(v, 0xffffff, k); }; const CGFloat m = NSMidY(c);
        NSBezierPath* body = [NSBezierPath bezierPathWithRoundedRect:c xRadius:3.5 yRadius:3.5]; withShadow(5, 6, 0.95, ^{ [raw(0x111213) setFill]; [body fill]; });
        [[[NSGradient alloc] initWithColorsAndLocations:raw(t(0x8a8d90)), 0.0, raw(t(0x5b5e61)), 0.08, raw(t(0x3c3e41)), 0.24, raw(t(0x1b1c1e)), 0.46, raw(t(0x2b2d2f)), 0.54, raw(t(0x55585b)), 0.78, raw(t(0x3a3c3f)), 0.92, raw(t(0x1c1d1f)), 1.0, nil] drawInBezierPath:body angle:90];
        for (CGFloat d : {5.0, 8.5, 12.0, 15.5}) for (CGFloat s : {-d, d}) { paint(NSMakeRect(pad + 3, m + s, w - 6, 1), 0, 0.5); paint(NSMakeRect(pad + 3, m + s + 1, w - 6, 1), 0xffffff, 0.12); }   // the finger grooves
        paint(NSMakeRect(pad + 1, pad + 3, 1, h - 6), 0xffffff, 0.18); paint(NSMakeRect(pad + w - 2, pad + 3, 1, h - 6), 0, 0.35); line(c, 0x040404, 1, 3.5);
        paint(NSMakeRect(pad + 1, m - 2, w - 2, 4), 0, 0.65); paint(NSMakeRect(pad + 1, m - 1, w - 2, 2), 0xf6f7f4); }), cx - pad - w / 2, y - pad - h / 2 + 0.5);
}

// ---- buttons
inline void key(NSRect r, NSString* t, bool on, unsigned lit, NSFont* f, CGFloat radius = 3) {      // a bevelled push button; on: lit from inside and pressed in
    paint(NSOffsetRect(r, 0, 1), 0xffffff, 0.12, radius); paint(r, 0x060707, 1, radius); const NSRect b = NSInsetRect(r, 1, 1);
    if (on) { shade(b, mixed(lit, 0, 0.28), mixed(lit, 0xffffff, 0.22), radius - 0.5); paint(NSMakeRect(b.origin.x, b.origin.y, b.size.width, 2), 0, 0.3); }
    else { shade(b, 0x65686b, 0x333537, radius - 0.5); paint(NSMakeRect(b.origin.x + 1, b.origin.y, b.size.width - 2, 1), 0xffffff, 0.28); paint(NSMakeRect(b.origin.x + 1, NSMaxY(b) - 1, b.size.width - 2, 1), 0, 0.35); }
    if (on) text(t, NSOffsetRect(r, 0, 1), f, 0x1101010); else engraved(t, r, f, 0x1e4e6e8);
}
inline void roundKey(NSPoint c, CGFloat r, bool on, unsigned lit) {
    const CGFloat pad = 7, z = r + pad;
    stamp(once([NSString stringWithFormat:@"round%.1f-%d-%x", r, on, on ? lit : 0], NSMakeSize(2 * z, 2 * z), ^{
        const NSPoint o = NSMakePoint(z, z); if (on) for (CGFloat g : {6.0, 4.0, 2.5}) { [raw(lit, 0.13) setFill]; [disc(o, r + g) fill]; }
        [raw(0xffffff, 0.14) setFill]; [disc(NSMakePoint(z, z + 1), r + 1) fill]; [raw(0x070808) setFill]; [disc(o, r + 1) fill];
        withShadow(1.5, 2, 0.8, ^{ [raw(0x202122) setFill]; [disc(o, r - 1) fill]; });
        if (on) [[[NSGradient alloc] initWithStartingColor:raw(mixed(lit, 0xffffff, 0.45)) endingColor:raw(mixed(lit, 0, 0.18))] drawInBezierPath:disc(o, r - 1) relativeCenterPosition:NSMakePoint(0, -0.1)]; else shade(disc(o, r - 1), 0x6a6d70, 0x2b2d2f);
        [raw(0xffffff, on ? 0.35 : 0.2) setStroke]; NSBezierPath* e = disc(o, r - 1.6); e.lineWidth = 0.7; [e stroke]; }), c.x - z, c.y - z);
}
inline void letterKey(NSRect r, NSString* t, bool on, unsigned lit) { const NSPoint c = NSMakePoint(NSMidX(r), NSMidY(r)); roundKey(c, 9.5, on, lit); if (on) text(t, r, font(9.5, NSFontWeightHeavy), 0x1141414); else engraved(t, r, font(9.5, NSFontWeightBold), 0x1dcdee0); }
inline void linkKey(NSRect r, bool on, CGFloat reach) {                                                // the chain between two strips, with its arms
    const NSPoint c = NSMakePoint(NSMidX(r), NSMidY(r)); const unsigned arm = on ? 0x4fc42a : 0x0c0d0e;
    for (CGFloat s : {-1.0, 1.0}) { const CGFloat x = s < 0 ? c.x - reach : c.x + 12; paint(NSMakeRect(x, std::round(c.y), reach - 12, 1), arm, 0.9); paint(NSMakeRect(x, std::round(c.y) + 1, reach - 12, 1), 0xffffff, 0.1); paint(NSMakeRect(s < 0 ? x : x + reach - 12, std::round(c.y) - 4, 1, 9), arm, 0.9); }
    roundKey(c, 10, on, 0x4fc42a); [raw(on ? 0xf4fff0 : 0xb9bcbf) setStroke];
    for (CGFloat s : {-1.0, 1.0}) { NSBezierPath* p = [NSBezierPath bezierPathWithRoundedRect:NSMakeRect(c.x + (s < 0 ? -6.5 : -0.5), c.y - 2.5, 7, 5) xRadius:2.5 yRadius:2.5]; p.lineWidth = 1.5; [p stroke]; }
}
inline void scribble(NSRect r, NSString* t, bool dim) {                                              // the writing strip under the faders
    shade(r, dim ? 0x77797b : 0xd3d5d2, dim ? 0x606264 : 0xa9aba8); paint(NSMakeRect(r.origin.x, r.origin.y, r.size.width, 1), 0, 0.55); paint(NSMakeRect(r.origin.x, r.origin.y + 1, r.size.width, 1), 0, 0.12); paint(NSMakeRect(r.origin.x, NSMaxY(r) - 1, r.size.width, 1), 0, 0.5); paint(NSMakeRect(NSMaxX(r) - 1, r.origin.y, 1, r.size.height), 0, 0.55);
    text(t, NSInsetRect(r, 2, 0), font(10.5, NSFontWeightSemibold), 0x1161718);
}
inline void lcd(NSRect r) { recess(r, 0x0a1206, 3); paint(NSMakeRect(r.origin.x + 1, r.origin.y + 1, r.size.width - 2, r.size.height / 2 - 1), 0xffffff, 0.035); }
inline void toggle(NSRect r, bool right) {                                                          // a slide switch
    recess(r, 0x0a0b0c, r.size.height / 2); const CGFloat k = r.size.height / 2; const NSPoint c = NSMakePoint(right ? NSMaxX(r) - k : r.origin.x + k, NSMidY(r));
    stamp(once(@"lever", NSMakeSize(36, 36), ^{ const NSPoint o = NSMakePoint(18, 18); withShadow(3, 4, 0.9, ^{ [raw(0x222426) setFill]; [disc(o, 10) fill]; }); shade(disc(o, 10), 0xc9ccce, 0x4a4d50); shade(disc(o, 7.5), 0x6d7073, 0xb4b7ba); [raw(0, 0.7) setStroke]; NSBezierPath* e = disc(o, 10); e.lineWidth = 0.8; [e stroke]; }), c.x - 18, c.y - 18);
}
inline void tab(NSRect r, NSString* t, bool on, bool lost) {                                          // a folder tab; the open one runs into the plate below it
    const CGFloat k = 5; NSBezierPath* p = [NSBezierPath bezierPath]; const CGFloat x0 = r.origin.x, x1 = NSMaxX(r), y0 = r.origin.y + (on ? 0 : 2), y1 = NSMaxY(r) + (on ? 2 : 0);
    [p moveToPoint:NSMakePoint(x0, y1)]; [p lineToPoint:NSMakePoint(x0, y0 + k)]; [p curveToPoint:NSMakePoint(x0 + k, y0) controlPoint1:NSMakePoint(x0, y0) controlPoint2:NSMakePoint(x0, y0)]; [p lineToPoint:NSMakePoint(x1 - k, y0)]; [p curveToPoint:NSMakePoint(x1, y0 + k) controlPoint1:NSMakePoint(x1, y0) controlPoint2:NSMakePoint(x1, y0)]; [p lineToPoint:NSMakePoint(x1, y1)];
    if (on) shade(p, 0x5a5c5e, 0x47494b); else shade(p, 0x303234, 0x222425); [grain() setFill]; [p fill]; [raw(0x050505) setStroke]; p.lineWidth = 1; [p stroke]; paint(NSMakeRect(x0 + k, y0 + 1, x1 - x0 - 2 * k, 1), 0xffffff, on ? 0.2 : 0.08);
    if (on) paint(NSMakeRect(x0 + 0.5, NSMaxY(r), r.size.width - 1, 2), 0x47494b); engraved(t, r, font(12, NSFontWeightSemibold), lost ? 0x1505254 : on ? 0x1ffb93a : 0x18f9294);
}

} } // namespace ui::desk
