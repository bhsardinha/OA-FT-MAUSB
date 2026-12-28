// OA FT MAUSB panel. Usage:
//   "OA FT MAUSB.app"                         the installed driver, through CoreAudio
//   … --demo "path/OA FT MAUSB.driver"        the driver bundle loaded here, with its emulated units (nothing installed)
//   … --snapshot out.png [--view N] [--unit N]          draw the window once into a PNG and quit
//   … --scene NAME (repeatable, with --demo)           save the current mix as a scene first (to picture the Scenes view)
//   … --recall NAME (with --demo)                      recall a scene first
//   … --signal (with --snapshot)                       sound in the meters
//   … --look desk|flat                                 this time only; else what View > Desk Look (Command-L) was left at. A snapshot is flat unless told
#import <AppKit/AppKit.h>
#import "MixView.h"
#import "MeterView.h"
#import "SettingsView.h"
#import "MatrixView.h"
#import "ScenesView.h"
#import "CombineView.h"
#import "AboutView.h"
#include "Draw.h"
#include "Link.h"
#include "../core/ModelTable.h"
#include <memory>

using namespace ui;

static NSArray* kViews = @[@"Mix", @"Matrix", @"Settings", @"Scenes", @"Combine", @"About"];

static bool savedLook() { return [NSUserDefaults.standardUserDefaults boolForKey:@"deskLook"]; }
static bool gOffScreen = false;                                             // panelcheck: the window is never shown, and counts as seen

@interface RootView : NSView
@property (nonatomic) MixView* mix;
@property (nonatomic) SettingsView* settings;
@property (nonatomic) MatrixView* matrix;
@property (nonatomic) ScenesView* scenes;
@property (nonatomic) CombineView* combine;
@property (nonatomic) AboutView* about;
@property (nonatomic) BOOL combineTrouble;                  // a unit of the combined device is not in sync: a dot on its tab
@property (nonatomic) NSPopUpButton* unitMenu;
@property (nonatomic) NSButton* monitorOnly;
@property (nonatomic) int view;
@property (nonatomic) UnitInfo info;
- (BOOL)has:(int)view;
@property (nonatomic) MeterState meters;
@property (nonatomic) double rate;
@property (nonatomic, copy) void (^pickView)(int);
@property (nonatomic, copy) void (^monitorChanged)(BOOL);
@end

@implementation RootView
- (BOOL)isFlipped { return YES; }

- (instancetype)initWithFrame:(NSRect)f {
    if (!(self = [super initWithFrame:f])) return nil;
    _unitMenu = [NSPopUpButton new]; _unitMenu.bordered = NO; _unitMenu.font = font(15, NSFontWeightSemibold); [self addSubview:_unitMenu];   // the unit's name is its picker
    _mix = [[MixView alloc] initWithFrame:NSZeroRect]; [self addSubview:_mix];
    _settings = [[SettingsView alloc] initWithFrame:NSZeroRect]; [self addSubview:_settings];
    _matrix = [[MatrixView alloc] initWithFrame:NSZeroRect]; _matrix.mix = _mix; [self addSubview:_matrix];
    _scenes = [[ScenesView alloc] initWithFrame:NSZeroRect]; _scenes.mix = _mix; [self addSubview:_scenes];
    _combine = [[CombineView alloc] initWithFrame:NSZeroRect]; [self addSubview:_combine];
    _about = [[AboutView alloc] initWithFrame:NSZeroRect]; [self addSubview:_about];
    __weak MatrixView* mw = _matrix; _mix.onChange = ^{ [mw mixChanged]; };
    _monitorOnly = [NSButton checkboxWithTitle:@"DAW Monitoring" target:self action:@selector(monitorToggled:)];
    _monitorOnly.attributedTitle = [[NSAttributedString alloc] initWithString:_monitorOnly.title attributes:@{NSForegroundColorAttributeName: rgb(kText), NSFontAttributeName: font(12)}];
    [self addSubview:_monitorOnly]; return self;
}
- (void)monitorToggled:(NSButton*)b { if (_monitorChanged) _monitorChanged(b.state == NSControlStateValueOn); }

- (NSString*)chipText {
    const bool ok = _meters.locked && _meters.reachable;
    return [NSString stringWithFormat:@"%g kHz · %@ · %@", (_meters.rate > 0 ? _meters.rate : _rate) / 1000, _meters.external ? @"S/PDIF" : @"Internal", ok ? @"locked" : (_meters.reachable ? @"searching" : @"not answering")];
}
- (void)redrawHeader { [self setNeedsDisplayInRect:NSMakeRect(0, 0, self.bounds.size.width, 56)]; }
- (void)setMeters:(MeterState)m { NSString* was = [self chipText]; _meters = m; if (![was isEqual:[self chipText]]) [self redrawHeader]; }
- (void)setCombineTrouble:(BOOL)t { if (t != _combineTrouble) { _combineTrouble = t; [self redrawHeader]; } }
- (CGFloat)chipWidth { return width([self chipText], font(12)) + 40; }

// The view switcher sits in the middle, slid aside when the window is narrow so it clears the unit name and the clock chip.
- (BOOL)has:(int)i { return !_info.plain || i == 2 || i > 3; }                    // a unit without a mixer: Settings, Combine and About
- (CGFloat)tabWidth:(int)i { return [self has:i] ? width(kViews[NSUInteger(i)], font(12, NSFontWeightSemibold)) + 32 : 0; }
- (CGFloat)tabsWidth { CGFloat t = 0; for (int i = 0; i < int(kViews.count); i++) t += [self tabWidth:i]; return t; }
- (CGFloat)headerWidth { const CGFloat t = [self tabsWidth]; return NSMaxX(_unitMenu.frame) + 20 + t + 20 + [self chipWidth] + 20; }
- (NSRect)segmentRect:(int)i {
    const CGFloat total = [self tabsWidth];
    const CGFloat w = self.bounds.size.width, left = NSMaxX(_unitMenu.frame) + 20, right = w - 20 - [self chipWidth] - 20 - total;
    CGFloat x = std::max(left, std::min(right, (w - total) / 2)); for (int k = 0; k < i; k++) x += [self tabWidth:k];
    return NSMakeRect(x, 13, [self tabWidth:i], 30);
}

- (void)resizeSubviewsWithOldSize:(NSSize)old {
    const NSSize s = self.bounds.size; const BOOL none = _info.name.empty(); _unitMenu.hidden = none; [_unitMenu sizeToFit]; NSRect u = _unitMenu.frame; _unitMenu.frame = NSMakeRect(12, 15, std::min<CGFloat>(u.size.width, 280), 26);
    _mix.frame = NSMakeRect(0, 56, s.width, s.height - 56); _mix.hidden = none || _view != 0; _mix.needsDisplay = YES;
    _settings.frame = NSMakeRect(0, 56, s.width, s.height - 56); _settings.hidden = none || _view != 2; _settings.needsDisplay = YES;
    _matrix.frame = NSMakeRect(0, 56, s.width, s.height - 56); _matrix.hidden = none || _view != 1; _matrix.needsDisplay = YES;
    _scenes.frame = NSMakeRect(0, 56, s.width, s.height - 56); _scenes.hidden = none || _view != 3; _scenes.needsDisplay = YES; self.needsDisplay = YES;
    _combine.frame = NSMakeRect(0, 56, s.width, s.height - 56); _combine.hidden = _view != 4; _combine.needsDisplay = YES;
    _about.frame = NSMakeRect(0, 56, s.width, s.height - 56); _about.hidden = _view != 5; _about.needsDisplay = YES;
    [_monitorOnly sizeToFit]; const CGFloat mw = _monitorOnly.frame.size.width; _monitorOnly.frame = NSMakeRect(s.width - (deskLook() ? 12 : 20) - mw, 56 + (deskLook() ? 9 : 14), mw, 22);   // in the mixer's tab row, on the right
    _monitorOnly.hidden = none || _view != 0;
}

- (void)drawRect:(NSRect)dirty {
    const NSSize s = self.bounds.size; fill(dirty, kGround);
    if (_info.name.empty() && _view < 4) text(@"No unit connected", NSMakeRect(0, 56, s.width, s.height - 56), font(15), kMuted);
    if (!NSIntersectsRect(dirty, NSMakeRect(0, 0, s.width, 56))) return;
    if (deskLook()) { desk::shade(NSMakeRect(0, 0, s.width, 56), 0x505254, 0x343638); [desk::grain() setFill]; NSRectFillUsingOperation(NSMakeRect(0, 0, s.width, 56), NSCompositingOperationSourceOver); desk::ledge(0, s.width, 54); }
    else { fill(NSMakeRect(0, 0, s.width, 56), kHeader); fill(NSMakeRect(0, 55, s.width, 1), kLine); }
    if (_info.name.empty()) text(@"No unit", NSMakeRect(20, 15, 220, 26), font(15, NSFontWeightSemibold), kMuted, 0);
    // view switcher
    NSRect all = [self segmentRect:0]; all.size.width = [self tabsWidth]; box(NSInsetRect(all, -3, -3), kWell, kLine, 8);
    for (int i = 0; i < int(kViews.count); i++) { if (![self has:i]) continue; NSRect r = [self segmentRect:i]; if (deskLook()) { desk::key(NSInsetRect(r, 1, 0), kViews[NSUInteger(i)], i == _view, 0xc9862a, font(12, NSFontWeightSemibold), 4); continue; } if (i == _view) fill(r, kRaised, 6); text(kViews[NSUInteger(i)], r, font(12, i == _view ? NSFontWeightSemibold : NSFontWeightRegular), i == _view ? kText : kMuted); }
    if (_combineTrouble) { const NSRect r = [self segmentRect:4]; fill(NSMakeRect(NSMaxX(r) - 12, r.origin.y + 6, 6, 6), kAmber, 3); }
    if (_info.name.empty()) return;
    // clock chip
    const bool lockOk = _meters.locked && _meters.reachable;
    NSString* chip = [self chipText]; const CGFloat cw = [self chipWidth]; NSRect c = NSMakeRect(s.width - 20 - cw, 13, cw, 30);
    if (deskLook()) { desk::lcd(c); const unsigned ink = lockOk ? 0x18fe83c : 0x1ffb02e; fill(NSMakeRect(c.origin.x + 12, NSMidY(c) - 4, 8, 8), ink, 4); text(chip, NSMakeRect(c.origin.x + 26, c.origin.y, cw - 32, 30), digits(12, NSFontWeightMedium), ink, 0); return; }
    box(c, lockOk ? kWell : 0x2a1f10, lockOk ? kLine : 0x6b5520, 8); fill(NSMakeRect(c.origin.x + 12, NSMidY(c) - 4, 8, 8), lockOk ? kGreen : kAmber, 4);
    text(chip, NSMakeRect(c.origin.x + 26, c.origin.y, cw - 32, 30), font(12), lockOk ? kText : 0xffd58a, 0);
}

- (void)mouseDown:(NSEvent*)ev {
    NSPoint p = [self convertPoint:ev.locationInWindow fromView:nil];
    for (int i = 0; i < int(kViews.count); i++) if ([self has:i] && NSPointInRect(p, [self segmentRect:i])) { if (_pickView) _pickView(i); return; }
}
@end

@interface AppDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@end

@implementation AppDelegate {
    std::unique_ptr<ft::Link> _link; NSWindow* _window; RootView* _root; std::vector<ft::UnitRef> _units; uint32_t _unit; std::string _uid, _picked; NSTimer* _meters; double _pace, _checked; int _still;
    NSString* _snapshot; NSString* _recall; int _startView, _startUnit; NSMutableArray<NSString*>* _saveScenes;
}

- (void)applicationDidFinishLaunching:(NSNotification*)n {
    NSArray* args = NSProcessInfo.processInfo.arguments; NSString *demo = nil, *look = nil;
    for (NSUInteger i = 1; i + 1 < args.count; i++) {
        if ([args[i] isEqual:@"--demo"]) demo = args[i + 1]; if ([args[i] isEqual:@"--snapshot"]) _snapshot = args[i + 1];
        if ([args[i] isEqual:@"--scene"]) { if (!_saveScenes) _saveScenes = [NSMutableArray array]; [_saveScenes addObject:args[i + 1]]; }
        if ([args[i] isEqual:@"--look"]) look = args[i + 1];
        if ([args[i] isEqual:@"--recall"]) _recall = args[i + 1];
        if ([args[i] isEqual:@"--view"]) _startView = [args[i + 1] intValue]; if ([args[i] isEqual:@"--unit"]) _startUnit = [args[i + 1] intValue];
    }
    if (look) deskLook() = [look isEqual:@"desk"]; else if (!_snapshot && !gOffScreen) deskLook() = savedLook();
    if (demo) { std::string err; _link = ft::Link::plugIn(demo.fileSystemRepresentation, err); if (!_link) { NSLog(@"demo: %s", err.c_str()); [NSApp terminate:nil]; return; } }
    else _link = ft::Link::coreAudio();

    _window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1280, 820) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
    _window.title = demo ? @"OA FT MAUSB · Demo" : @"OA FT MAUSB"; _window.contentMinSize = NSMakeSize(840, 660); _window.delegate = self; _window.releasedWhenClosed = NO;   // ours to release: AppKit would free it under the timer
    if (@available(macOS 10.14, *)) _window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua]; else _window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameVibrantDark];
    _root = [[RootView alloc] initWithFrame:NSMakeRect(0, 0, 1280, 820)]; _root.autoresizesSubviews = YES; _window.contentView = _root; _root.wantsLayer = YES;
    for (NSView* v in @[_root, _root.mix, _root.settings, _root.matrix, _root.scenes, _root.combine, _root.about]) v.layerContentsRedrawPolicy = NSViewLayerContentsRedrawOnSetNeedsDisplay;   // still pictures, kept by the GPU
    [_root resizeSubviewsWithOldSize:NSZeroSize];
    _root.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    _root.unitMenu.target = self; _root.unitMenu.action = @selector(unitPicked:);
    __weak AppDelegate* w = self;
    _root.pickView = ^(int v) { [w showView:v]; };
    _root.monitorChanged = ^(BOOL on) { AppDelegate* s = w; if (!s) return; ft::Mix x = s->_root.mix.mix; x.inputsOff = on; [s->_root.mix changeMix:x undoName:@"DAW Monitoring"]; };
    [_root.combine useLink:_link.get()]; [_root.about useLink:_link.get()]; _root.combine.onChange = ^{ [w checkCombined]; };
    _link->unitsChanged = [w] { [w refreshUnits]; AppDelegate* s = w; if (s) { [s->_root.combine reload]; [s->_root.about reload]; [s checkCombined]; } };
    _link->changed = [w](uint32_t u) { AppDelegate* s = w; if (s && u == s->_unit) { [s->_root.mix reload]; if (s->_root.view == 2) [s->_root.settings reload]; if (s->_root.view == 3) [s->_root.scenes reload]; [s refreshStatus]; } };
    [self buildMenu]; if (demo) [self buildDemoMenu]; [self refreshUnits]; [self showView:_startView];
    if (_startUnit > 0 && _startUnit < int(_units.size())) { [_root.unitMenu selectItemAtIndex:_startUnit]; [self unitPicked:_root.unitMenu]; }
    if (demo && _unit) for (NSString* n in _saveScenes) _link->set(_unit, ft::kScenesSel, (__bridge CFDictionaryRef)@{@"save": n});
    if (_saveScenes.count) [_root.scenes reload];
    if (demo && _unit && _recall) { _link->set(_unit, ft::kScenesSel, (__bridge CFDictionaryRef)@{@"recall": _recall}); [_root.mix reload]; if (_startView == 1) [self showView:1]; }
    [self tick];
    if (_snapshot) { dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [self snap]; }); return; }
    if (gOffScreen) return;
    [_window center]; [_window makeKeyAndOrderFront:nil]; [NSApp activateIgnoringOtherApps:YES];
}

- (void)buildMenu {
    NSMenu* bar = [NSMenu new]; NSMenuItem* app = [NSMenuItem new]; [bar addItem:app]; NSMenu* am = [NSMenu new];
    [am addItemWithTitle:@"About OA FT MAUSB" action:@selector(showAbout:) keyEquivalent:@""].target = self; [am addItem:NSMenuItem.separatorItem];
    [am addItemWithTitle:@"Quit OA FT MAUSB" action:@selector(terminate:) keyEquivalent:@"q"]; app.submenu = am;
    NSMenuItem* edit = [NSMenuItem new]; [bar addItem:edit]; NSMenu* em = [[NSMenu alloc] initWithTitle:@"Edit"];
    [em addItemWithTitle:@"Undo" action:@selector(undo:) keyEquivalent:@"z"]; [em addItemWithTitle:@"Redo" action:@selector(redo:) keyEquivalent:@"Z"];
    [em addItem:NSMenuItem.separatorItem]; [em addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"]; [em addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
    [em addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"]; edit.submenu = em;
    NSMenuItem* view = [NSMenuItem new]; [bar addItem:view]; NSMenu* vm = [[NSMenu alloc] initWithTitle:@"View"]; view.submenu = vm; NSWindow.allowsAutomaticWindowTabbing = NO;      // one window: no tab items in this menu
    NSMenuItem* look = [vm addItemWithTitle:@"Desk Look" action:@selector(switchLook:) keyEquivalent:@"l"]; look.target = self; look.state = deskLook() ? NSControlStateValueOn : NSControlStateValueOff; NSApp.mainMenu = bar;
}

// Demo only: every emulated unit in a menu, to pull its plug and put it back.
static void (*gPlug)(const char*, uint16_t) = nullptr;
- (void)buildDemoMenu {
    CFBundleRef b = CFBundleGetBundleWithIdentifier(CFSTR("com.openaudio.ftmausb.driver")); gPlug = b ? reinterpret_cast<decltype(gPlug)>(CFBundleGetFunctionPointerForName(b, CFSTR("OpenAudioFTMAUSB_Test"))) : nullptr; if (!gPlug) return;
    NSMenuItem* top = [NSMenuItem new]; NSMenu* m = [[NSMenu alloc] initWithTitle:@"Demo"]; top.submenu = m; [NSApp.mainMenu addItem:top]; int k = 1; size_t n = 0; const ft::Model* t = ft::modelTable(n);
    for (auto& u : _link->units()) for (size_t i = 0; i < n; i++) if (u.uid.find(std::string(":") + t[i].id + ":") != std::string::npos) {
        NSMenuItem* it = [m addItemWithTitle:[NSString stringWithFormat:@"%s plugged in", t[i].name] action:@selector(plug:) keyEquivalent:[NSString stringWithFormat:@"%d", k++]]; it.target = self; it.state = NSControlStateValueOn; it.tag = t[i].productId; it.representedObject = @(u.uid.c_str());
    }
}
- (void)switchLook:(NSMenuItem*)it { deskLook() = !deskLook(); [NSUserDefaults.standardUserDefaults setBool:deskLook() forKey:@"deskLook"]; it.state = deskLook() ? NSControlStateValueOn : NSControlStateValueOff; [_root.mix lookChanged]; [self fitWindow]; for (NSView* v in _root.subviews) v.needsDisplay = YES; }
- (void)plug:(NSMenuItem*)it { const BOOL in = it.state != NSControlStateValueOn; it.state = in ? NSControlStateValueOn : NSControlStateValueOff; gPlug([it.representedObject UTF8String], in ? uint16_t(it.tag) : 0); }

- (void)refreshUnits {
    _units = _link->units(); [_root.unitMenu removeAllItems];
    for (auto& u : _units) [_root.unitMenu.menu addItem:[[NSMenuItem alloc] initWithTitle:_snapshot ? [@(u.name.c_str()) stringByReplacingOccurrencesOfString:@" (emulated)" withString:@""] : @(u.name.c_str()) action:nil keyEquivalent:@""]];   // not addItemWithTitle: it drops a second unit of the same name
    // The unit shown stays while it is there. If it leaves, the first other one is shown; when the one the user picked comes back it is shown again,
    // unless something was changed on the other meanwhile (its undo list says so) or the mouse is busy.
    const ft::UnitRef *now = nullptr, *picked = nullptr; for (auto& u : _units) { if (u.id == _unit && u.uid == _uid) now = &u; if (u.uid == _picked) picked = &u; }
    const ft::UnitRef* next = !now ? (picked ? picked : _units.empty() ? nullptr : &_units[0]) : picked && !_window.undoManager.canUndo && !NSEvent.pressedMouseButtons ? picked : now;
    if (!now || next != now) { _unit = next ? next->id : 0; _uid = next ? next->uid : ""; if (_picked.empty()) _picked = _uid; [self loadUnit]; }
    for (size_t i = 0; i < _units.size(); i++) if (_units[i].id == _unit) [_root.unitMenu selectItemAtIndex:NSInteger(i)];
    [_root resizeSubviewsWithOldSize:_root.bounds.size];
}
- (void)unitPicked:(NSPopUpButton*)m { NSInteger i = m.indexOfSelectedItem; if (i >= 0 && size_t(i) < _units.size() && _units[size_t(i)].id != _unit) { _unit = _units[size_t(i)].id; _uid = _picked = _units[size_t(i)].uid; [self loadUnit]; } }

- (void)loadUnit {
    UnitInfo info; if (_unit) { CFPropertyListRef p = _link->copy(_unit, ft::kInfoSel); info = readInfo(CFDictionaryRef(p)); if (p) CFRelease(p); }
    const uint32_t mixer = info.plain ? 0 : _unit; const UnitInfo desk = info.plain ? UnitInfo() : info;      // a unit without a mixer has nothing for these pages
    _root.info = info; if (![_root has:_root.view]) _root.view = 2; [_root.mix showUnit:mixer info:desk link:_link.get()]; [_root.settings showUnit:_unit info:info link:_link.get()]; [_root.scenes showUnit:mixer info:desk link:_link.get()]; [_root.matrix unitChanged]; [_window.undoManager removeAllActions]; [self refreshStatus];
    [self fitWindow]; [_root resizeSubviewsWithOldSize:_root.bounds.size]; _still = 0; [self tick];
}

// Each unit has its own size: the window's minimum follows its strips, and picking a unit sets the width to its natural
// one (the C400 comes out compact), keeping the height and the window's top edge where they are.
- (void)fitWindow {
    if (!_unit || !_window) return; const CGFloat chrome = 56; const BOOL plain = _root.info.plain; const NSSize mn = plain ? NSMakeSize(840, 0) : _root.mix.minimumSize;
    _window.contentMinSize = NSMakeSize(std::max<CGFloat>({840, mn.width, std::ceil([_root headerWidth])}), std::max(mn.height, _root.settings.minimumHeight) + chrome);
    NSRect f = _window.frame, c = [_window contentRectForFrameRect:f]; const CGFloat top = NSMaxY(f);
    c.size = NSMakeSize(std::max<CGFloat>(_window.contentMinSize.width, plain ? 0 : _root.mix.naturalWidth), std::max(c.size.height, _window.contentMinSize.height));
    NSRect nf = [_window frameRectForContentRect:c]; nf.origin.y = top - nf.size.height; [_window setFrame:nf display:YES animate:_window.visible];
    [_root resizeSubviewsWithOldSize:_root.bounds.size]; _root.needsDisplay = YES;
}

- (void)refreshStatus {
    if (!_unit) return; NSString* was = [_root chipText]; _root.rate = _link->rate(_unit); _root.monitorOnly.state = _root.mix.mix.inputsOff ? NSControlStateValueOn : NSControlStateValueOff;
    if (![was isEqual:[_root chipText]]) [_root redrawHeader];               // called after every edit: most change nothing up there
}

// How often the driver is asked, the slowest that still looks right: 12 times a second while meters move (the pace of
// M-Audio's panel, and of our driver's readings: F0120; the bars slide in between), 5 while nothing on screen does,
// once a second in the other views (clock and power state), never while the window cannot be seen.
- (BOOL)seen { return _snapshot || gOffScreen || (_window.occlusionState & NSWindowOcclusionStateVisible); }
- (void)setPace:(double)s {
    if (s == _pace && (_meters || !s)) return; _pace = s; [_meters invalidate]; _meters = nil; if (!s) return;
    _meters = [NSTimer scheduledTimerWithTimeInterval:s target:self selector:@selector(tick) userInfo:nil repeats:YES]; _meters.tolerance = s / 5;   // lets macOS group wake-ups
}
- (void)windowWillClose:(NSNotification*)n { [self setPace:0]; }
- (void)windowDidChangeOcclusionState:(NSNotification*)n { if ([self seen]) [self tick]; else [self setPace:0]; }

- (void)tick {
    if (!_unit || ![self seen]) { [self setPace:0]; return; } CFPropertyListRef p = _link->copy(_unit, ft::kMetersSel); if (!p) return; MeterState m = readMeters(CFDictionaryRef(p)); CFRelease(p);   // none: it is just leaving
    const BOOL moved = !_root.info.plain && [_root.mix setMeters:m]; [_root.settings setMeters:m]; _root.meters = m; _still = moved ? 0 : _still + 1;
    if (_root.view == 2) [_root.settings reload];                           // its counters; it draws only if one changed
    if (NSProcessInfo.processInfo.systemUptime - _checked > 0.9) [self checkCombined];     // in every view: a unit that loses lock must show
    [self setPace:_root.view ? 1 : _still > 25 ? 0.2 : 0.08];
}

- (void)showAbout:(id)sender { [self showView:5]; }
- (void)checkCombined { _checked = NSProcessInfo.processInfo.systemUptime; _root.combineTrouble = ![_root.combine check]; }

- (void)showView:(int)v {
    if (![_root has:v]) return;
    _root.view = v; [_root resizeSubviewsWithOldSize:_root.bounds.size]; if (v == 2) [_root.settings reload]; if (v == 3) [_root.scenes reload]; if (v == 4) [_root.combine reload]; if (v == 5) [_root.about reload]; _still = 0; [self tick];
}

- (void)snap {
    if ([NSProcessInfo.processInfo.arguments containsObject:@"--signal"]) {          // a still picture with sound in it
        MeterState m = _root.meters; auto fake = [](size_t n, double top) { std::vector<float> v; for (size_t i = 0; i < n; i++) v.push_back(float(std::pow(10, (top - 5.0 * ((i * 7) % 5)) / 20))); return v; };
        m.inputs = fake(size_t(_root.info.inputs), -6); m.daw = fake(size_t(_root.info.daw), -9); for (size_t i = 2; i < m.daw.size(); i++) m.daw[i] = 0; m.outputs = fake(m.outputs.size() ? m.outputs.size() : 8, -5); m.fxReturn = {0.32f, 0.2f}; [_root.mix setMeters:m];
    }
    [_root layoutSubtreeIfNeeded]; NSBitmapImageRep* rep = picture(_root);
    [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:_snapshot atomically:YES]; [NSApp terminate:nil];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)a { return YES; }
- (NSUndoManager*)windowWillReturnUndoManager:(NSWindow*)w { static NSUndoManager* u = [NSUndoManager new]; return u; }
@end

int main() {
    @autoreleasepool {
        NSApplication* app = NSApplication.sharedApplication; app.activationPolicy = NSApplicationActivationPolicyRegular;
        AppDelegate* d = [AppDelegate new]; app.delegate = d; [app run];
    }
    return 0;
}
