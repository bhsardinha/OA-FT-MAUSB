#import "AboutView.h"
#import "MixView.h"
#include "Draw.h"
#include "../core/ModelTable.h"

using namespace ui;

@implementation AboutView { ft::Link* _link; NSString* _panel; NSString* _driver; NSString* _midi; NSString* _system; NSArray<NSArray<NSString*>*>* _units; }

- (BOOL)isFlipped { return YES; }
- (void)useLink:(ft::Link*)link { _link = link; [self reload]; }

static NSString* version(NSString* bundle) {             // read from the file each time: NSBundle would keep an old one after an update
    NSString* v = [NSDictionary dictionaryWithContentsOfFile:[bundle stringByAppendingPathComponent:@"Contents/Info.plist"]][@"CFBundleShortVersionString"]; return [v isKindOfClass:NSString.class] ? v : nil;
}

- (void)reload {
    if (!_link) return; _panel = version(NSBundle.mainBundle.bundlePath); _driver = version(@(_link->driverPath().c_str())); _midi = version(@"/Library/Audio/MIDI Drivers/OA FT MAUSB MIDI.plugin");
    const NSOperatingSystemVersion o = NSProcessInfo.processInfo.operatingSystemVersion; _system = o.patchVersion ? [NSString stringWithFormat:@"%ld.%ld.%ld", long(o.majorVersion), long(o.minorVersion), long(o.patchVersion)] : [NSString stringWithFormat:@"%ld.%ld", long(o.majorVersion), long(o.minorVersion)];
    NSMutableArray* units = [NSMutableArray array];
    for (auto& u : _link->units()) { CFPropertyListRef p = _link->copy(u.id, ft::kInfoSel); if (!p) continue; const UnitInfo i = readInfo(CFDictionaryRef(p)); CFRelease(p); [units addObject:@[@(u.name.c_str()), [NSString stringWithFormat:@"Firmware %x.%02x", int(i.firmware) >> 8, int(i.firmware) & 255]]]; }
    _units = units; self.needsDisplay = YES;
}

- (void)drawRect:(NSRect)dirty {
    const NSSize b = self.bounds.size; fill(self.bounds, kGround); box(NSMakeRect(20, 20, b.width - 40, b.height - 30), kPanel, kLine, 10);
    const CGFloat w = 460, x = std::floor((b.width - w) / 2); CGFloat y = 40;
    [NSApp.applicationIconImage drawInRect:NSMakeRect(std::floor(b.width / 2) - 48, y, 96, 96) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil]; y += 104;
    text(@"OpenAudio FT MAUSB", NSMakeRect(x, y, w, 28), font(20, NSFontWeightSemibold), kText); y += 48;
    auto row = [&](NSString* label, NSString* value, bool there) { text(label, NSMakeRect(x, y, w * 0.6, 24), font(12), kMuted, 0); text(value, NSMakeRect(x + w * 0.5, y, w * 0.5, 24), digits(12), there ? kText : kAmber, 2); y += 24; };
    section(@"Versions", NSMakeRect(x, y, w, 14)); y += 24;
    row(@"Panel", _panel ?: @"–", true); row(@"Audio driver", _driver ?: @"Not installed", _driver != nil); row(@"MIDI driver", _midi ?: @"Not installed", _midi != nil); row(@"macOS", _system ?: @"–", true); y += 18;
    section(@"Connected", NSMakeRect(x, y, w, 14)); y += 24;
    if (!_units.count) { text(@"No unit connected", NSMakeRect(x, y, w, 24), font(12), kMuted); y += 24; }
    for (NSUInteger i = 0; i < _units.count && i < 4; i++) row(_units[i][0], _units[i][1], true);
    if (_units.count > 4) { text([NSString stringWithFormat:@"+ %lu", (unsigned long)_units.count - 4], NSMakeRect(x, y, w, 24), font(12), kMuted); y += 24; }
    y += 18; section(@"Supported", NSMakeRect(x, y, w, 14)); y += 24;
    NSMutableArray* names = [NSMutableArray array]; size_t n = 0; const ft::Model* t = ft::modelTable(n); for (size_t i = 0; i < n; i++) [names addObject:[@(t[i].name) stringByReplacingOccurrencesOfString:@"Fast Track " withString:@""]];
    text([@"Fast Track " stringByAppendingString:[names componentsJoinedByString:@" · "]], NSMakeRect(x, y, w, 24), font(12), kText);
    text(@"Independent project, not affiliated with M-Audio", NSMakeRect(x, b.height - 46, w, 20), font(11), kMuted);
}

@end
