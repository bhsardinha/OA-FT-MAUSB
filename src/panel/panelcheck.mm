// panelcheck: the whole panel (App.mm as it is) with its window never shown, while emulated units are pulled out and plugged in at bad moments. Nothing installed, the mouse is not touched.
// usage: panelcheck --demo DRIVER_BUNDLE OUTDIR      a test build made with UNITS="ftu8r:cable c600:cable"; FT_LOOK=desk for the desk look.
// Two at once need copies of the program under different names: it saves the look under its own name (~/Library/Preferences/NAME.plist, left empty; delete it).
#define main panelMain
#import "App.mm"
#undef main
#import <objc/runtime.h>
static int failed = 0; static NSString* gOut;
static void check(bool ok, const char* what) { printf("  %s %s\n", ok ? "ok  " : "FAIL", what); fflush(stdout); if (!ok) failed++; }
static void spin(double s) { NSDate* end = [NSDate dateWithTimeIntervalSinceNow:s]; while (end.timeIntervalSinceNow > 0) [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.01]]; }
// waits until something is so, at most 3 s: a loaded Mac needs longer than an idle one (10.13.6, four checks at once, 2026-12-24)
template <class F> static bool until(F f) { for (int i = 0; i < 60 && !f(); i++) spin(.05); return f(); }
static void (*gTest)(const char*, uint16_t);
struct U { const char* uid; uint16_t pid; }; static std::vector<U> gU;
static void out(int i) { gTest(gU[size_t(i)].uid, 0); } static void in(int i) { gTest(gU[size_t(i)].uid, gU[size_t(i)].pid); }
static NSEvent* mouse(NSView* v, NSEventType t, NSPoint p) { return [NSEvent mouseEventWithType:t location:[v convertPoint:p toView:nil] modifierFlags:0 timestamp:0 windowNumber:v.window.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1]; }
static void click(NSView* v, NSPoint p) { [v mouseDown:mouse(v, NSEventTypeLeftMouseDown, p)]; [v mouseUp:mouse(v, NSEventTypeLeftMouseUp, p)]; }

@implementation AppDelegate (Check)
- (NSString*)driverHas:(int)i sel:(uint32_t)s { for (auto& u : _link->units()) if (u.uid == gU[size_t(i)].uid) { CFPropertyListRef p = _link->copy(u.id, s); NSString* d = [(__bridge id)p description]; if (p) CFRelease(p); return d; } return nil; }
- (bool)shows:(int)i { return i < 0 ? !_unit && _uid.empty() : _unit && _uid == gU[size_t(i)].uid && _root.info.name.find(i ? "C600" : "Ultra 8R") != std::string::npos; }
- (void)shot:(NSString*)n { NSBitmapImageRep* b = picture(_root); [[b representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[gOut stringByAppendingFormat:@"/%@.png", n] atomically:YES]; }
- (void)pick:(int)i { for (size_t k = 0; k < _units.size(); k++) if (_units[k].uid == gU[size_t(i)].uid) { [_root.unitMenu selectItemAtIndex:NSInteger(k)]; [self unitPicked:_root.unitMenu]; } }
- (NSPoint)grab:(NSView*)v y:(CGFloat)y {                                     // press and move the first control from the left that answers; it stays held
    for (CGFloat x = 30; x < v.bounds.size.width; x += 6) { const ft::Mix a = _root.mix.mix; [v mouseDown:mouse(v, NSEventTypeLeftMouseDown, NSMakePoint(x, y))]; [v mouseDragged:mouse(v, NSEventTypeLeftMouseDragged, NSMakePoint(x, y + 30))]; if (!(a == _root.mix.mix)) return NSMakePoint(x, y); [v mouseUp:mouse(v, NSEventTypeLeftMouseUp, NSMakePoint(x, y + 30))]; }
    return NSZeroPoint;
}
- (bool)bare { return _root.unitMenu.hidden && _root.mix.hidden && _root.matrix.hidden && _root.settings.hidden && _root.scenes.hidden && _root.monitorOnly.hidden && !_meters; }

- (void)run {
    spin(1); check([self shows:0], "starts on the first unit"); [self pick:0];
    for (int view : {0, 1}) {
        [self showView:view]; picture(_root); spin(.1); NSView* v = view ? (NSView*)_root.matrix : _root.mix; const NSPoint p = [self grab:v y:420]; const bool held = !NSEqualPoints(p, NSZeroPoint);
        NSString* other = [self driverHas:1 sel:ft::kMixSel]; out(0); const bool moved = until([&] { return [self shows:1]; });
        for (int i = 0; i < 20; i++) [v mouseDragged:mouse(v, NSEventTypeLeftMouseDragged, NSMakePoint(p.x, p.y + 40 + i))]; [v mouseUp:mouse(v, NSEventTypeLeftMouseUp, p)]; spin(.2);
        const bool same = [other isEqual:[self driverHas:1 sel:ft::kMixSel]]; in(0);
        check(held && moved && same && until([&] { return [self shows:0]; }), view ? "Matrix: unplugged during a drag: the other unit is shown and its mix untouched; the first comes back" : "Mix: unplugged during a drag: the other unit is shown and its mix untouched; the first comes back");
    }
    [self showView:0]; picture(_root); NSString* other = [self driverHas:1 sel:ft::kMixSel]; ft::Mix x = _root.mix.mix; x.mixes[0].level = -7; [_root.mix changeMix:x undoName:@"Level"]; out(0); until([&] { return [self shows:1]; }); spin(.1);
    check([self shows:1], "unplugged with an edit on its way: the other unit is shown"); check([other isEqual:[self driverHas:1 sel:ft::kMixSel]], "  and its mix is untouched"); in(0); spin(.3);
    x = _root.mix.mix; x.mixes[0].level = -9; [_root.mix changeMix:x undoName:@"Level"]; [self pick:1]; [self pick:0]; spin(.1); check(_root.mix.mix.mixes[0].level == -9, "an edit just before picking another unit is not lost");
    out(0); spin(.2); x = _root.mix.mix; x.mixes[0].level = -3; [_root.mix changeMix:x undoName:@"Level"]; spin(.1); in(0); spin(.3); check([self shows:1], "the first unit comes back while the other is being edited: the panel stays"); [self pick:0];

    // the look switched at bad moments: a fader held, a level being typed
    {
        const bool first = deskLook(); NSMenuItem* it = [[NSApp.mainMenu itemWithTitle:@"View"] ?: [NSApp.mainMenu itemAtIndex:2] submenu].itemArray.firstObject; bool ok = it.action == @selector(switchLook:) && [it.keyEquivalent isEqual:@"l"];
        [self showView:0]; picture(_root); const NSPoint p = [self grab:_root.mix y:420]; const ft::Mix held = _root.mix.mix; auto turn = [&] { [NSApp sendAction:it.action to:it.target from:it]; };
        turn(); picture(_root); ok = ok && !NSEqualPoints(p, NSZeroPoint) && deskLook() != first && savedLook() == deskLook() && (it.state == NSControlStateValueOn) == deskLook() && _root.mix.mix == held;
        [_root.mix mouseDragged:mouse(_root.mix, NSEventTypeLeftMouseDragged, NSMakePoint(p.x, p.y + 90))]; ok = ok && _root.mix.mix == held; [_root.mix mouseUp:mouse(_root.mix, NSEventTypeLeftMouseUp, p)];
        NSTextField* f = nil; auto field = [&] { for (NSView* s in _root.mix.subviews) if ([s isKindOfClass:NSTextField.class]) f = (NSTextField*)s; };
        for (CGFloat y = 440; y < _root.mix.bounds.size.height && !f; y += 6) { const NSPoint q = NSMakePoint([_root.mix stripX:0] + 28, y); NSEvent* two = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:[_root.mix convertPoint:q toView:nil] modifierFlags:0 timestamp:0 windowNumber:_window.windowNumber context:nil eventNumber:0 clickCount:2 pressure:1]; [_root.mix mouseDown:two]; [_root.mix mouseUp:two]; field(); }
        f.stringValue = @"-13"; turn(); picture(_root);
        ok = ok && f && !f.superview && _root.mix.mix.mixes[0].sources[size_t([_root.mix sourceOfStrip:0])].level == -13 && deskLook() == first && savedLook() == first;
        for (int i = 0; i < 12; i++) { [self showView:i % 6]; turn(); picture(_root); } ok = ok && deskLook() == first; [self showView:0]; [NSUserDefaults.standardUserDefaults removeObjectForKey:@"deskLook"];
        check(ok, "View > Desk Look: switched with a fader held and with a level half typed: both are finished, nothing jumps; the choice is kept; all six views draw in both");
    }

    // a question open while its unit leaves
    [self showView:3]; picture(_root); __block int asked = 0;
    class_replaceMethod([NSAlert class], @selector(runModal), imp_implementationWithBlock(^NSModalResponse(NSAlert*) { asked++; out(0); spin(.2); return NSAlertFirstButtonReturn; }), "q@:");
    NSString* scenes = [self driverHas:1 sel:ft::kScenesSel]; const CGFloat right = _root.scenes.bounds.size.width - 20 - 240 - 12 - 20 - 10; click(_root.scenes, NSMakePoint(right - 40, 104 + 22)); spin(.2);
    check(asked == 1 && [self shows:1] && [scenes isEqual:[self driverHas:1 sel:ft::kScenesSel]], "\"Delete scene?\" answered yes after its unit left: nothing is deleted on the other"); in(0); spin(.3);

    // none left, one after the other, in every view
    bool ok = true; for (int view = 0; view < 6; view++) {
        [self showView:view]; spin(.05); out(0); out(1); spin(.25); ok = ok && [self shows:-1] && [self bare]; [self shot:[NSString stringWithFormat:@"none-%d", view]];
        for (CGFloat y = 10; y < _root.bounds.size.height; y += 60) for (CGFloat a = 10; a < _root.bounds.size.width; a += 60) { const NSPoint p = NSMakePoint(a, y); NSView* v = [_root hitTest:p]; if (v && ([v isKindOfClass:CombineView.class] || [v isKindOfClass:AboutView.class] || v == _root) && y > 56) click(v, [v convertPoint:p fromView:_root]); }
        [_window.undoManager undo]; [_root.mix changeMix:ft::Mix() undoName:@"x"]; [self tick]; spin(.05); in(0); in(1); spin(.35); ok = ok && [self shows:0] && !_root.unitMenu.hidden && (_root.view != 0 || !_root.mix.hidden) && _meters;
    }
    check(ok, "no unit left: no controls, no lock claimed, no polling; clicks do nothing; everything returns with the units, in all six views");

    // a combined device whose unit leaves
    [self showView:4]; ft::Combined c; for (auto& u : gU) c.units.push_back(u.uid); const bool made = ft::makeCombined(*_link, c); [_root.combine reload]; [self checkCombined]; const bool fine = !_root.combineTrouble; out(1); until([&] { return bool(_root.combineTrouble); });
    [self shot:@"combined-gone"]; const bool warned = _root.combineTrouble; [self showView:0]; spin(.1); [self shot:@"combined-gone-mix"]; in(1); check(made && fine && warned && until([&] { return !_root.combineTrouble; }), "a unit of the combined device leaves: the tab warns, and stops when it is back"); ft::removeCombined(*_link);

    NSString* mix = [self driverHas:0 sel:ft::kMixSel]; for (int i = 0; i < 40; i++) { [self showView:i % 6]; out(i % 2); if (i % 3) spin(.02); picture(_root); in(i % 2); if (i % 4) spin(.03); } spin(.5);
    check([self driverHas:0 sel:ft::kMixSel] && _unit && [mix isEqual:[self driverHas:0 sel:ft::kMixSel]] && _units.size() == 2, "40 quick unplugs across all views: both units there, the mix as it was");

    [self showView:0]; spin(.2); [_window close]; for (int i = 0; i < 20; i++) { @autoreleasepool { spin(.02); } } check(!_meters, "the window closed: no timer left behind, no crash (2026-12-24)");
}
@end

int main(int n, char** a) { @autoreleasepool {
    if (n < 4) { printf("usage: panelcheck --demo DRIVER_BUNDLE OUTDIR\n"); return 2; }
    gOut = @(a[3]); gOffScreen = true; [NSApplication sharedApplication]; AppDelegate* d = [AppDelegate new]; [d applicationDidFinishLaunching:[NSNotification notificationWithName:@"x" object:nil]];
    gU = {{"OpenAudioFT:ftu8r:emulated0", 0x2081}, {"OpenAudioFT:c600:emulated1", 0x2031}};
    CFBundleRef b = CFBundleGetBundleWithIdentifier(CFSTR("com.openaudio.ftmausb.driver")); gTest = b ? reinterpret_cast<decltype(gTest)>(CFBundleGetFunctionPointerForName(b, CFSTR("OpenAudioFTMAUSB_Test"))) : nullptr; if (!gTest) { printf("not a test build\n"); return 2; }
    [d run]; printf("%s\n", failed ? "FAILED" : "all ok"); fflush(stdout); _exit(failed ? 1 : 0);
} }
