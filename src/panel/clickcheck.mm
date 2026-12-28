// clickcheck: real click events sent to the Scenes view off-screen (nothing installed, the mouse is not touched); writes s0 (idle), s1 (held),
// s2 (just recalled) and s3 (1.6 s later) as PNG. usage: make clickcheck && build/clickcheck "build/OA FT MAUSB.driver" OUTDIR   (a test build: make driver UNITS="ftu8r:cable c600:bus ultra:spdif")
// The C600 without its adapter: dimmed strips take no clicks; Settings' buttons, knob and keys reach the driver. The Ultra with an S/PDIF signal: the Combine page. All three units: 24 checks.
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#import "MeterView.h"
#import "MatrixView.h"
#import "ScenesView.h"
#include "Draw.h"
#import "SettingsView.h"
#import "CombineView.h"
#include "../driver/State.h"
#import <objc/runtime.h>
static void (^answer)(NSModalResponse);                      // the alert sheet is not shown: the test answers it
static int failed = 0;
static void check(bool ok, const char* what) { printf("  %s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) failed++; }
static NSEvent* mouse(NSView* v, NSEventType t, NSPoint p) { return [NSEvent mouseEventWithType:t location:[v convertPoint:p toView:nil] modifierFlags:0 timestamp:0 windowNumber:v.window.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1]; }
static void shot(NSView* v, NSString* f);
static void c600(ft::Link& l, uint32_t u, NSString* dir) {
    CFPropertyListRef p = l.copy(u, ft::kInfoSel); const UnitInfo info = readInfo(CFDictionaryRef(p)); CFRelease(p); p = l.copy(u, ft::kMetersSel); const MeterState m = readMeters(CFDictionaryRef(p)); CFRelease(p);
    NSWindow* w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1144, 764) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
    auto click = [](NSView* v, NSPoint at) { [v mouseDown:mouse(v, NSEventTypeLeftMouseDown, at)]; [v mouseUp:mouse(v, NSEventTypeLeftMouseUp, at)]; };
    MixView* mix = [[MixView alloc] initWithFrame:NSMakeRect(0, 0, 1144, 764)]; w.contentView = mix; [mix showUnit:u info:info link:&l]; [mix setMeters:m]; shot(mix, [dir stringByAppendingString:@"/c600-mix.png"]);
    auto mutes = [&] { const ft::Mix now = mix.mix; int n = 0; for (auto& x : now.mixes[0].sources) n += x.mute; return n; };
    const CGFloat row = ui::deskLook() ? 58 + 196 + 10 : 50 + 34 + 212 + 10; int lost = 0, live = 0; for (CGFloat x = 20; x < 880; x += 4) { const int before = mutes(); click(mix, NSMakePoint(x, row)); if (mutes() != before) live++; }      // along the solo and mute row
    for (int i = 0; i < [mix strips]; i++) lost += [mix stripLost:i];
    std::vector<bool> hit; for (int i = 0; i < [mix strips]; i++) hit.push_back(false);
    for (CGFloat x = 20; x < 880; x += 4) { ft::Mix a = mix.mix; click(mix, NSMakePoint(x, row)); const ft::Mix after = mix.mix; for (int i = 0; i < [mix strips]; i++) { const size_t k = size_t([mix sourceOfStrip:i]); if (a.mixes[0].sources[k].mute != after.mixes[0].sources[k].mute) hit[size_t(i)] = true; } }
    bool right = lost == 2 && live > 0; for (int i = 0; i < [mix strips]; i++) right = right && hit[size_t(i)] == !(i == 2 || i == 3);
    check(right, "C600 on bus power: every strip's mute answers a click, except the dimmed 3 and 4");

    SettingsView* v = [[SettingsView alloc] initWithFrame:NSMakeRect(0, 0, 1144, 764)]; w.contentView = v; [v showUnit:u info:info link:&l]; [v setMeters:m]; shot(v, [dir stringByAppendingString:@"/c600-settings.png"]);
    auto front = [&] { ft::Settings s; CFPropertyListRef q = l.copy(u, ft::kSettingsSel); ft::readPlist(CFDictionaryRef(q), s); CFRelease(q); return s.front; };
    auto key = [&](unsigned short code, NSEventModifierFlags f) { return [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:f timestamp:0 windowNumber:w.windowNumber context:nil characters:@"" charactersIgnoringModifiers:@"" isARepeat:NO keyCode:code]; };
    const CGFloat x0 = 20 + 24 + 130, step = (1144 - 40 - 48 - 130 + 6) / 8.0, y = 20 + 520 + 28 + 16 + 14, knobRow = 40 + 170 + 160 + 30 + 13;
    check(![v takeKey:key(15, 0)], "no step waits: a key press is left alone");
    click(v, NSMakePoint(x0 + 2 * step + 20, y)); shot(v, [dir stringByAppendingString:@"/c600-waiting.png"]); const bool took = [v takeKey:key(15, NSEventModifierFlagCommand | NSEventModifierFlagShift)]; shot(v, [dir stringByAppendingString:@"/c600-key.png"]);
    check(took && front().multi[2].modifiers == 10 && front().multi[2].code == 0x15, "click step 3, press Shift-Command-R: the driver has it");
    click(v, NSMakePoint(x0 + step - 6 - 9, y)); check(!front().multi[0].code && front().multi[1].code == 0x2c, "the cross empties step 1 only");
    click(v, NSMakePoint(x0 + 4 * step + 20, y + 56)); [v takeKey:key(53, 0)]; check(front().transport[4].code == 0x29, "Record set to Esc");
    click(v, NSMakePoint(x0 + 20, y)); click(v, NSMakePoint(600, 30)); check(![v takeKey:key(15, 0)] && !front().multi[0].code, "a click elsewhere ends the wait, nothing changes");
    class_replaceMethod([NSAlert class], @selector(beginSheetModalForWindow:completionHandler:), imp_implementationWithBlock(^(NSAlert*, NSWindow*, void (^h)(NSModalResponse)) { answer = [h copy]; }), "v@:@@?");
    auto find = [&](int pair) { return NSMakePoint(x0 + 76 * pair + 35, knobRow); };
    click(v, find(1)); const bool asked = answer && (front().knob & 7) == 7; if (answer) answer(NSAlertFirstButtonReturn); const bool kept = (front().knob & 7) == 7;
    answer = nil; click(v, find(1)); if (answer) answer(NSAlertSecondButtonReturn); const int off = (front().knob & 7); answer = nil; click(v, find(1));
    printf("  knob: asked %d kept %d then %d\n", asked, kept, off); check(asked && kept && off == 5 && !answer && (front().knob & 7) == 7, "taking Out 3/4 off the knob asks first: Cancel keeps it, yes takes it off; putting it back does not ask");
}
// The channel switches of a unit without a mixer, by the rules of M-Audio's own panel. Run on a test build with that unit alone (UNITS="pro:cable").
static void plain(ft::Link& l, uint32_t u, NSString* dir) {
    CFPropertyListRef p = l.copy(u, ft::kInfoSel); const UnitInfo info = readInfo(CFDictionaryRef(p)); CFRelease(p); p = l.copy(u, ft::kMetersSel); const MeterState m = readMeters(CFDictionaryRef(p)); CFRelease(p);
    NSWindow* w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 840, 650) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO]; SettingsView* v = [[SettingsView alloc] initWithFrame:NSMakeRect(0, 0, 840, 650)]; w.contentView = v; [v showUnit:u info:info link:&l]; [v setMeters:m];
    enum { In1, In2, Spdif, Out12, Out34, Bits16, Bits24, Rate48, Rate96 }; static const NSPoint at[] = {{211, 83}, {291, 83}, {371, 83}, {211, 119}, {291, 119}, {200, 161}, {255, 161}, {237, 371}, {316, 371}};
    auto click = [&](int i) { picture(v); [v mouseDown:mouse(v, NSEventTypeLeftMouseDown, at[i])]; [v mouseUp:mouse(v, NSEventTypeLeftMouseUp, at[i])]; [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.7]]; [v reload]; };
    auto is = [&](const char* want, int bits, double rate) { ft::Settings s; CFPropertyListRef q = l.copy(u, ft::kSettingsSel); ft::readPlist(CFDictionaryRef(q), s); CFRelease(q); const ft::StreamMode& x = s.mode; std::string now;
        if (x.in[0] && s.alone != 2) now += "1"; if (x.in[0] && s.alone != 1) now += "2"; if (x.in[1]) now += "s"; if (x.out[0]) now += "a"; if (x.out[1]) now += "b"; const bool ok = now == want && x.deep == (bits == 24) && (!rate || l.rate(u) == rate);
        if (!ok) printf("       has %s, %d-bit, %.0f Hz\n", now.c_str(), x.deep ? 24 : 16, l.rate(u)); return ok; };
    auto streams = [&](int i, int o) { CFPropertyListRef q = l.copy(u, ft::kInfoSel); const UnitInfo x = readInfo(CFDictionaryRef(q)); CFRelease(q); return x.streamIn == i && x.streamOut == o; };      // what the Combine page counts
    check(info.plain && is("12ab", 24, 48000) && streams(2, 4), "Pro: starts with M-Audio's channels, 24-bit; 2 in and 4 out"); shot(v, [dir stringByAppendingString:@"/pro-settings.png"]);
    click(Spdif); const bool four = is("12sab", 16, 0) && streams(4, 4); shot(v, [dir stringByAppendingString:@"/pro-all.png"]); click(Bits24); check(four && is("12sab", 16, 0), "the fourth stream turns 24-bit into 16-bit; 24-bit cannot be chosen");
    click(Spdif); const bool stays = is("12ab", 16, 0); click(Bits24); check(stays && is("12ab", 24, 0), "S/PDIF off again: 24-bit can be chosen"); click(Rate48);
    click(In2); const bool one = is("1ab", 24, 48000); click(In2); click(In1); check(one && is("2ab", 24, 48000), "inputs 1 and 2 one at a time"); click(Rate96); check(is("2ab", 24, 48000), "96 kHz cannot be chosen with two streams on");
    click(In2); click(Out34); check(is("a", 24, 48000), "outputs 1/2 alone"); click(Out12); shot(v, [dir stringByAppendingString:@"/pro-one.png"]); check(is("a", 24, 48000), "the last channel cannot be switched off");
    click(Rate96); const bool fast = is("a", 24, 96000); click(In1); check(fast && is("1a", 24, 48000), "96 kHz with one stream; a second one brings it back to 48 kHz");
    click(In2); click(Out34); check(is("12ab", 24, 48000), "back to the start");
}
static void shot(NSView* v, NSString* f){ NSBitmapImageRep* b=picture(v); [[b representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:f atomically:YES]; }
// the fader's cap sits on its value, and a drag draws one strip or one cell, not the view. An off-screen window is never drawn, so these
// views note what they are asked to draw again and the test draws exactly that.
static NSRect asked; static bool all;
#define WATCHED(N, B) @interface N : B @end @implementation N \
- (void)setNeedsDisplayInRect:(NSRect)r { asked = NSIsEmptyRect(asked) ? r : NSUnionRect(asked, r); [super setNeedsDisplayInRect:r]; } \
- (void)setNeedsDisplay:(BOOL)y { all = all || y; [super setNeedsDisplay:y]; } @end
WATCHED(WatchedMix, MixView)
WATCHED(WatchedMatrix, MatrixView)
static double drawn(NSView* v, NSRect r) { NSBitmapImageRep* b = [v bitmapImageRepForCachingDisplayInRect:r]; auto cpu = [] { return double(clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID)) / 1e6; }; const double t = cpu(); [v cacheDisplayInRect:r toBitmapImageRep:b]; return cpu() - t; }   // ms of processor time: a busy Mac does not change it
static void faders(ft::Link& l, uint32_t u) {
    bool ok = true; for (CGFloat h : {150.0, 260.0, 331.0}) { const ui::FaderScale s(NSMakeRect(0, 100, 32, h)); ok = ok && s.y(0) == 100 + 16 + 28 && s.y(12) == 100 + 16 && s.y(ft::Mix::kOff) == 100 + h - 16 && s.y(0) - s.y(1) < 4 && s.y(1) < s.y(0); }
    check(ok, "fader scale: 0 dB, +12 dB and off are the cap's middle; no jump above 0 dB");
    CFPropertyListRef p = l.copy(u, ft::kInfoSel); const UnitInfo info = readInfo(CFDictionaryRef(p)); CFRelease(p); const NSRect f = NSMakeRect(0, 0, 1280, 764);
    NSWindow* w = [[NSWindow alloc] initWithContentRect:f styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO]; NSView* root = [[NSView alloc] initWithFrame:f]; w.contentView = root;
    MixView* mix = [[WatchedMix alloc] initWithFrame:f]; MatrixView* mat = [[WatchedMatrix alloc] initWithFrame:f]; mat.mix = mix; [root addSubview:mix]; [root addSubview:mat]; __weak MatrixView* mw = mat; mix.onChange = ^{ [mw mixChanged]; };
    [mix resizeSubviewsWithOldSize:f.size]; [mix showUnit:u info:info link:&l];
    auto drag = [&](NSView* v, NSView* off, CGFloat x0, CGFloat y, const char* name) {      // the first control from x0 on that moves
        off.hidden = YES; v.hidden = NO; const double whole = std::min(drawn(v, v.bounds), drawn(v, v.bounds)); const ft::Mix before = mix.mix; double worst = 0, sum = 0; int steps = 0; bool partial = true; CGFloat area = 0;
        for (CGFloat x = x0; x < 1000 && !steps; x += 6) {
            [v mouseDown:mouse(v, NSEventTypeLeftMouseDown, NSMakePoint(x, y))];
            for (int i = 1; i <= 60; i++) { asked = NSZeroRect; all = false; [v mouseDragged:mouse(v, NSEventTypeLeftMouseDragged, NSMakePoint(x, y + 2 * i))]; if (NSIsEmptyRect(asked) && !all) continue;
                partial = partial && !all; area = std::max(area, asked.size.width * asked.size.height); const double ms = drawn(v, all ? v.bounds : asked); worst = std::max(worst, ms); sum += ms; steps++; }
            [v mouseUp:mouse(v, NSEventTypeLeftMouseUp, NSMakePoint(x, y))];
        }
        char b[300]; snprintf(b, 300, "%s drag: %d redraws of %.1f%% of the view, %.2f ms of CPU each, worst %.2f (whole view %.2f; a 60 Hz frame is 16.7)", name, steps, 100 * area / (f.size.width * f.size.height), steps ? sum / steps : 0, worst, whole);
        check(steps > 5 && partial && sum / steps < 6, b); [mix changeMix:before undoName:nil];
    };
    drag(mix, mat, 536, 420, "Mix fader"); drag(mat, mix, 330, 420, "Matrix cell");
    // a click that changes a button must have the whole button drawn again (the LINK button spans two strips and only half was, 2026-12-24)
    {
        mix.hidden = NO; mat.hidden = YES; int clicks = 0, wrong = 0;
        for (CGFloat y : {306.0, 262.0, 736.0}) for (CGFloat k = 40; k < 1000; k += 30) for (int twice = 0; twice < 2; twice++) {
            const ft::Mix a = mix.mix; asked = NSZeroRect; all = false; [mix mouseDown:mouse(mix, NSEventTypeLeftMouseDown, NSMakePoint(k, y))]; [mix mouseUp:mouse(mix, NSEventTypeLeftMouseUp, NSMakePoint(k, y))];
            const ft::Mix b = mix.mix; if (a == b) break; clicks++; if (all) continue;
            for (int i = 0; i < [mix strips]; i++) if ([mix isLinked:i in:a] != [mix isLinked:i in:b]) { const NSRect r = NSMakeRect([mix stripX:i], 717, 40, 20); if (!NSContainsRect(asked, r)) wrong++; }
        }
        char t[120]; snprintf(t, 120, "%d solo, mute and link clicks: both halves of a LINK button are drawn again (%d missed)", clicks, wrong); check(clicks > 40 && !wrong, t);
    }
    {   // the first pair's link button is wherever this look puts it: on, pans moved, off again
        bool found = false, centred = true, drawnToo = false; const size_t s0 = size_t([mix sourceOfStrip:0]), s1 = size_t([mix sourceOfStrip:1]); const CGFloat x = [mix stripX:1];
        auto press = [&](CGFloat y) { [mix mouseDown:mouse(mix, NSEventTypeLeftMouseDown, NSMakePoint(x, y))]; [mix mouseUp:mouse(mix, NSEventTypeLeftMouseUp, NSMakePoint(x, y))]; };
        for (CGFloat y = 500; y < 760 && !found; y += 4) {
            const ft::Mix a = mix.mix; if ([mix isLinked:0 in:a]) break; press(y); ft::Mix b = mix.mix; if (![mix isLinked:0 in:b]) { [mix changeMix:a undoName:nil]; continue; }
            found = true; for (auto& o : b.mixes) { centred = centred && o.sources[s0].pan == -1 && o.sources[s1].pan == 1; o.sources[s0].pan = -0.4; o.sources[s1].pan = 0.7; }
            [mix changeMix:b undoName:nil]; asked = NSZeroRect; all = false; press(y); const ft::Mix c = mix.mix; centred = centred && ![mix isLinked:0 in:c]; for (auto& o : c.mixes) centred = centred && o.sources[s0].pan == 0 && o.sources[s1].pan == 0;
            drawnToo = all || NSContainsRect(asked, NSMakeRect([mix stripX:0], 200, 2 * ([mix stripX:1] - [mix stripX:0]) - 8, 40)); [mix changeMix:a undoName:nil];
        }
        check(found && centred && drawnToo, "link: hard left and right in every mix; unlink: both pans at the centre in every mix, and drawn");
    }
    MeterState m; m.daw.assign(size_t(info.daw), 0.3f); m.inputs.assign(size_t(info.inputs), 0.2f); m.outputs.assign(size_t(2 * info.mixes), 0.1f); mix.hidden = NO; [mix setMeters:m]; asked = NSZeroRect; all = false; int moves = 0;
    for (int i = 0; i < 100; i++) { for (auto& v : m.daw) v = float(i % 10) / 10; moves += [mix setMeters:m]; } const bool still = NSIsEmptyRect(asked) && !all; int idle = 0; for (int i = 0; i < 100; i++) idle += [mix setMeters:m];
    char b[200]; snprintf(b, 200, "meters: %d of 100 updates moved a bar, the view was not drawn once; the same levels again: %d", moves, idle); check(still && moves > 80 && !idle, b);
}
// the Combine page, with an 8R (":cable"), a C600 without an S/PDIF signal and an Ultra with one (":spdif"), in that order
static void combine(ft::Link& l, NSString* dir) {
    using ft::UnitState; const auto us = l.units(); NSWindow* w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1144, 764) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
    CombineView* v = [[CombineView alloc] initWithFrame:NSMakeRect(0, 0, 1144, 764)]; w.contentView = v; [v resizeSubviewsWithOldSize:v.bounds.size]; [v useLink:&l]; auto png = [&](const char* n) { shot(v, [dir stringByAppendingFormat:@"/combine-%s.png", n]); };
    auto click = [&](CGFloat x, CGFloat y) { picture(v); [v mouseDown:mouse(v, NSEventTypeLeftMouseDown, NSMakePoint(x, y))]; [v mouseUp:mouse(v, NSEventTypeLeftMouseUp, NSMakePoint(x, y))]; };
    auto wait = [] { [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:1.5]]; };
    auto done = [&] { for (int k = 0; k < 200 && [[v valueForKey:@"_busy"] boolValue]; k++) [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]]; };      // the page takes no clicks while macOS works
    auto make = [&](int units) { click(584 + 145, 186 + 26 * units); done(); }; auto apply = [&](int units) { make(units); wait(); }; auto sync = [&](bool cable) { click(cable ? 160 : 75, 265); }; auto unit = [&](int i) { click(100, 90 + 46 * i); }; auto clock = [&](int i) { click(522, 90 + 46 * i); };
    auto raw = [&] { CFDictionaryRef d = l.copyAggregate(); NSDictionary* r = CFBridgingRelease(d); return r; };
    for (int k = 0; k < 400; k++) { CFPropertyListRef p = l.copy(us[2].id, ft::kMetersSel); if (p) CFRelease(p); l.setExternal(us[2].id, !(k & 1)); usleep(useconds_t(5000 + 37 * (k % 83))); }      // the driver asks the unit while the clock changes
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.3]]; check(l.rate(us[2].id) == 48000 && !l.external(us[2].id), "a unit put on S/PDIF at 48 kHz and back 200 times stays at 48 kHz");
    png("new"); make(3); ft::Combined m = ft::madeCombined(l); NSArray* s = raw()[@"subdevices"]; png("free");
    bool ok = m.units.size() == 3 && !m.joined && m.whole && [raw()[@"master"] isEqual:@(us[0].uid.c_str())] && [s[0][@"latency-in"] intValue] == 48 && [s[0][@"latency-out"] intValue] == 48 && ![s[0][@"drift"] intValue];
    for (NSUInteger i = 1; i < 3; i++) ok = ok && [s[i][@"drift"] intValue] == 1 && !s[i][@"latency-in"]; check(ok && [v check], "Combine: Create makes the device: macOS resamples all but the clock unit, which is held back 48 samples");
    check([[v valueForKey:@"_doneWord"] isEqual:@"Done"], "the button says Done"); sync(true); apply(3); m = ft::madeCombined(l);      // clicked while it still says so
    s = raw()[@"subdevices"]; ok = m.joined && m.whole; for (NSDictionary* x in s) ok = ok && ![x[@"drift"] intValue] && !x[@"latency-in"]; ok = ok && !l.external(us[0].id) && l.external(us[1].id) && l.external(us[2].id);
    ok = ok && ft::stateOf(l, m, 0) == UnitState::Fine && ft::stateOf(l, m, 1) == UnitState::Searching && ft::stateOf(l, m, 2) == UnitState::Fine && ![v check]; png("cable"); check(ok, "S/PDIF cable: the others go to S/PDIF clock, no resampling, no delay; the one without a signal is reported");
    unit(1); apply(2); m = ft::madeCombined(l); check(m.units.size() == 2 && !l.external(us[1].id) && l.external(us[2].id) && [v check], "a unit taken out goes back to its own clock; the rest is in sync");
    l.setExternal(us[2].id, false); wait(); check(ft::stateOf(l, m, 1) == UnitState::InternalClock && ![v check], "its clock changed elsewhere: reported"); l.setExternal(us[2].id, true); wait();
    clock(2); apply(2); m = ft::madeCombined(l); check(m.units[0] == us[2].uid && l.external(us[0].id), "another clock unit: it comes first, the first unit follows");
    unit(0); picture(v); ft::Combined was = ft::madeCombined(l); apply(1); check(ft::madeCombined(l) == was, "one unit alone cannot be combined"); unit(0);
    click(584 + 265, 186 + 52); done(); wait(); check(!ft::madeCombined(l).exists() && !l.external(us[0].id), "Remove: gone, the follower on its own clock again");
    NSMutableDictionary* d = [NSMutableDictionary dictionary]; ft::Combined c; for (auto& u : us) c.units.push_back(u.uid); d = [CFBridgingRelease(ft::copyDescription(c)) mutableCopy]; check(ft::readDescription((__bridge CFTypeRef)d) == c, "a description reads back as it was made");
    NSMutableArray* subs = [d[@"subdevices"] mutableCopy]; NSMutableDictionary* one = [subs[1] mutableCopy]; one[@"drift"] = @0; subs[1] = one; d[@"subdevices"] = subs; l.setAggregate((__bridge CFDictionaryRef)d); [v reload]; check(![v check], "edited in Audio MIDI Setup: reported"); png("edited"); l.setAggregate(nullptr); [v reload];
}
int main(int n, char** a){ @autoreleasepool{ if(n<3){printf("usage: clickcheck DRIVER_BUNDLE OUTDIR\n");return 1;} [NSApplication sharedApplication]; std::string e; auto l=ft::Link::plugIn(a[1],e); if(!l){printf("%s\n",e.c_str());return 1;}
 [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:2]]; auto us=l->units(); if(us.empty())return 2; NSString* d=@(a[2]);
 { CFPropertyListRef q=l->copy(us[0].id, ft::kInfoSel); const bool simple=readInfo(CFDictionaryRef(q)).plain; CFRelease(q); if(simple){ plain(*l, us[0].id, d); fflush(stdout); _exit(failed ? 1 : 0); } }
 NSWindow* w=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,900,560) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO]; ScenesView* v=[[ScenesView alloc] initWithFrame:NSMakeRect(0,0,900,560)]; w.contentView=v;
 UnitInfo i; [v showUnit:us[0].id info:i link:l.get()]; [v resizeSubviewsWithOldSize:v.bounds.size]; shot(v,[d stringByAppendingString:@"/s0.png"]);
 auto ev=[&](NSEventType t,NSPoint p){ return [NSEvent mouseEventWithType:t location:[v convertPoint:p toView:nil] modifierFlags:0 timestamp:0 windowNumber:w.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1]; };
 NSPoint p=NSMakePoint(376,126); [v mouseDown:ev(NSEventTypeLeftMouseDown,p)]; shot(v,[d stringByAppendingString:@"/s1.png"]); [v mouseUp:ev(NSEventTypeLeftMouseUp,p)]; shot(v,[d stringByAppendingString:@"/s2.png"]);
 [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:1.6]]; shot(v,[d stringByAppendingString:@"/s3.png"]); printf("done\n");
 faders(*l, us[0].id); for (auto& x : us) if (x.name.find("C600") != std::string::npos) c600(*l, x.id, d);
 if (us.size() > 2 && us[2].name.find("Ultra") != std::string::npos) combine(*l, d);
 fflush(stdout); _exit(failed ? 1 : 0);} }
